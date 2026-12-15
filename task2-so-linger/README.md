# 任务 2：SO_LINGER 与 ros2 daemon

> **2026-12-15 方向更新**：老师要求 TCP `SO_LINGER` 内核实现采用 PR #41，PR #24 改为 TCP 关闭行为的系统级回归测试并保留原板端探针。最新进度、验证记录与阻塞以 [项目交接文档](../../HANDOFF-project3-ROCK4D-task2-20261214.md) 顶部为准；2026-12-15 基于 #41 当前 head 的板端预验证见 [board-validation-2026-12-15.md](board-validation-2026-12-15.md)，现有旧内核基线见 [board-baseline-2026-12-15.md](board-baseline-2026-12-15.md)，写入与回滚记录见 [flashing-2026-12-15.md](flashing-2026-12-15.md)。下方 2026-12-08/14 的实现说明和板端记录作为历史材料保留。

## 结论（代码完成，SO_LINGER 板测通过，daemon 验收待做）

2026-12-08：实现完成并提交，提交号 `2aa784d`，分支 `fix/so-linger`。宿主测试 172 项通过，ax-net 宿主与 aarch64 两个组合 clippy 干净，仓库测试入口 `all std tests passed`，ROCK 4D 构建通过（199.49s）。

2026-12-14：在 ROCK 4D 上通过 COM5（1500000 波特率）运行 aarch64 探针。设置与读回、两组零等待关闭和普通关闭均符合验收标准，完整结果见[板上记录](board-validation-2026-12-14.md)。

ROS 2 daemon 验收仍待做：当前插卡系统未提供 Python、ros2 CLI 或标准 talker。核心发现：零等待关闭在 Linux 上无论发送队列是否为空，对端都收到 `ECONNRESET`；实现必须走 RST（smoltcp `abort()`），不能依赖正常 `close()` 的 FIN。

## 官方任务口径

任务 2「修复 ROS 2 后台服务所需的 TCP SO_LINGER」，ROS 2 一级。

现象：在原卡带 Python 和 ros2cli 的 ARM64 Humble 环境中，`ros2 daemon start` 创建 XML-RPC 服务时设置 TCP `SO_LINGER`，内核返回 Errno 92（`ENOPROTOOPT`），后台服务启动失败。

验收方式：

1. 在 Linux 和板上分别建立一对 TCP 连接，用 setsockopt 设置、getsockopt 读回 `SO_LINGER`，核对启用标志和等待时间；在连接状态和数据相同的条件下启用零等待并关闭一端，对照另一端的读写结果。
2. 在板上启动一个名称已知的 ROS 2 节点，依次执行 `ros2 daemon start`、`ros2 node list`、`ros2 daemon stop`，确认能列出该节点，停止并重新启动后台服务后仍可查询。

## 目标

补齐 `SO_LINGER` 的设置、读回和零等待关闭行为，让默认的 ROS 2 命令能使用后台服务。当前代码中该选项在 `os/StarryOS/kernel/src/syscall/net/opt.rs` 被注释为 TODO，调用落到 `ENOPROTOOPT`。

## 环境

| 项 | 值 |
|---|---|
| 目标板 | Radxa ROCK 4D（RK3576，aarch64，6 TOPS NPU） |
| 板上 ROS 2 | 原卡带 Python 和 ros2cli 的 ARM64 Humble 环境 |
| 构建 | `cargo xtask starry build --preset rock-4d` |
| 构建前置 | `aarch64-linux-musl-cross/bin` 必须在 PATH（`lwprintf-rs` 的 build.rs 依赖） |
| 构建产物 | `target/aarch64-unknown-none-softfloat/release/starryos{,.bin}` |
| 板端启动 | U-Boot + 串口 `/dev/ttyUSB0`，1500000 波特率，提示符 `root@starry:~#` |
| 交叉编译探针 | `aarch64-linux-musl-gcc -static` |
| QEMU | ROCK 4D 无专用配置，不作为验收路径 |

## Linux 对照输出

```text
CASE default get=ok onoff=0 linger=0
CASE set_1_5 set=ok
CASE set_1_5 get=ok onoff=1 linger=5
CASE set_1_0 set=ok
CASE set_1_0 get=ok onoff=1 linger=0
CASE set_0_0 set=ok
CASE set_0_0 get=ok onoff=0 linger=0
CASE set_1_neg1 set=ok
CASE set_1_neg1 get=ok onoff=1 linger=-1752346657
CASE zero_close_pending sent=12288
CASE zero_close_pending set=ok
CASE zero_close_pending get=ok onoff=1 linger=0
CASE zero_close_pending peer_bytes=12288 peer_errno=104 (Connection reset by peer)
CASE zero_close_clean set=ok
CASE zero_close_clean get=ok onoff=1 linger=0
CASE zero_close_clean peer_bytes=0 peer_errno=104 (Connection reset by peer)
CASE normal_close peer_bytes=5 peer_eof=1
```

## 关键行为

1. 新连接的 socket 默认 `{onoff=0, linger=0}`。
2. `{1,5}`、`{1,0}`、`{0,0}` 三组设置都能原样读回。
3. 负等待值 `{1,-1}`：setsockopt 成功，但读回是 `-1752346657`，Linux 不校验符号也不保证读回值。**这项不对齐**，板上返回原值或 `EINVAL` 都应在报告里注明为已知差异。
4. 零等待关闭 + 有未发数据（非阻塞发到 EAGAIN，12288 字节）：对端先读到 12288 字节，最后收到 `ECONNRESET(104)`。
5. 零等待关闭 + 无数据：对端**不读 EOF，直接 `ECONNRESET(104)`**。这是任务 2 的核心语义。
6. 普通关闭 + 5 字节：对端读到数据后正常 EOF。

## 板上预期

- `SO_LINGER` 能设置、能读回，字段与 Linux 一致。
- 零等待关闭一律走 `abort()` 发 RST，不判断发送队列是否为空。
- 普通关闭保持 `close()` + orphan，对端看到数据 + EOF。
- 负等待值不对齐，报告注明。

## 板上验收清单

- [x] 板上运行 `so_linger_probe_aarch64` 并核对 Linux 基线。
- [ ] 在板上启动已知节点，验证 daemon start/list/stop 和重启后查询。

## 基线构建记录

2026-12-08 构建通过，耗时 3m38s，features 含 `rknpu`、`rockchip-soc`、`rockchip-dwc-xhci`、`rockchip-sdmmc`、`realtek-rtl8125`。

| 文件 | 大小 | sha256 |
|---|---|---|
| `starryos` | 207M | `4ee3a912cf60366a43cde1d14de34272efdb54337b074b1984cc35c67a0c1ac5` |
| `starryos.bin` | 11M | `15c15180f21ff880b7a10d4afa32396329dacbb77bbc4331be3d5ec0e5969d7c` |

ELF：ELF64、DYN、Machine AArch64、入口 `0xffffffff80000000`。

第一次构建失败原因：`lwprintf-rs` build.rs 需要 `aarch64-linux-musl-gcc -print-sysroot`，工具链已下载但未进 PATH。

## 复跑命令

```sh
# Linux 基线
gcc -O2 -Wall -Wextra -o so_linger_probe so_linger_probe.c
./so_linger_probe

# aarch64 交叉编译
~/starry-work/toolchains/aarch64-linux-musl-cross/bin/aarch64-linux-musl-gcc \
  -static -O2 -o so_linger_probe_aarch64 so_linger_probe.c

# 基线构建
export PATH="$HOME/starry-work/toolchains/aarch64-linux-musl-cross/bin:$PATH"
cargo xtask starry build --preset rock-4d
```

## 实现清单

- [x] `net/ax-net/src/options.rs`：新增 `Linger` 载荷与分发项。
- [x] `net/ax-net/src/general.rs`：存储 onoff/秒数，处理 set/get，负值返回 `EINVAL`。
- [x] `net/ax-net/src/tcp.rs`：`Drop` 中零等待走 `abort()` 发 RST，handle 留在 orphan 池一个 poll 周期；新增 3 个单元测试。
- [x] `os/StarryOS/kernel/src/syscall/net/opt.rs`：`LingerConv` 与 `(SOL_SOCKET, SO_LINGER)` 分发。
- [x] `net/ax-net/src/router.rs`：顺带修掉基线的 `collapsible_if` lint。
- [x] 板上：跑 `so_linger_probe_aarch64` 对照 Linux。
- [ ] 板上：确认 `ros2 node list --no-daemon`，完成 daemon 三条命令与重启复测。

## 实现要点

零等待分支不能 `abort()` 后立刻把 socket 从集合里移除：smoltcp 的 `abort()` 只标记 Closed，RST 要等下一次 poll 才发。实现让 abortive 路径也进入 orphan 池，协议执行器先 `iface.poll()` 发 RST、再 `reap_orphans()` 回收 Closed 的 socket，正好覆盖这个窗口。
