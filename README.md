# StarryOS ROS2 Port

个人进展记录：在 StarryOS（aarch64 ROCK 4D 实板 + riscv64 QEMU 验证）上打通 ROS2 应用运行所需的最小系统能力，并逐步做 DDS、传感器、上层应用与内核兼容修复。

> 本仓库是训练营项目三（StarryOS 应用生态）的个人进展记录，不是 StarryOS 官方仓库。当前主攻任务 2（SO_LINGER / ros2 daemon），任务 5（YOLO 驱动真实小车）排队中。

## 当前进度

2026-12-08：任务 2 前期基线完成。目标板确认为 Radxa ROCK 4D（RK3576，aarch64），替代原 RK3588；aarch64 musl 工具链就绪，`cargo xtask starry build --preset rock-4d` 构建通过；Linux 侧 SO_LINGER 对照探针已跑出基线，等待板子做板上对照。

2026-12-04：任务 1（UDP `SO_RCVBUF` 按 socket 生效）完成，修复提交在 tgoskits 个人仓库 `fix/udp-rcvbuf` 分支，172 项宿主单测通过。

2026-12-02：1A 最小链路验收通过，覆盖从系统启动到跨进程话题发布/订阅的 6 组探针。C++ iostream 启动段错误仍是高优先级阻塞点。

| 任务 | 状态 | 记录 |
|---|---|---|
| 任务 1：UDP `SO_RCVBUF` | 已完成 | [task1-udp-rcvbuf/README.md](task1-udp-rcvbuf/README.md) |
| 任务 2：`SO_LINGER` / ros2 daemon | 进行中，基线完成待板 | [task2-so-linger/README.md](task2-so-linger/README.md) |
| 任务 5：YOLO 驱动真实小车 | 未开始，小车主控同步换 ROCK 4D | 待补 |

| 层级 | 能力 | 结果 |
|---|---|---|
| L0 | StarryOS 启动到 shell | 通过 |
| L1 | 静态 / 动态链接 C 程序 | 通过 |
| L2 | 最小 C++（cstdio）、C pthread | 通过 |
| L2 | C++ iostream | 失败，启动即段错误 |
| L3 | UDP 回环、`SO_RCVTIMEO` 到期 | 通过，超时 errno 为 `ETIMEDOUT` |
| L4 | 跨进程话题发布/订阅（自研最小协议） | 通过，5/5 条消息 |

完整结果与问题记录见 [docs/compatibility-matrix.md](docs/compatibility-matrix.md)，当次验收日志见 [logs/2026-12-02-1a-acceptance.log](logs/2026-12-02-1a-acceptance.log)。

## 环境

| 项 | 版本 |
|---|---|
| 宿主 | Windows 11 + WSL2 Ubuntu 22.04 |
| 目标板 | Radxa ROCK 4D（RK3576，4×A72 + 4×A53，aarch64，6 TOPS NPU） |
| QEMU | 6.2.0；riscv64 virt 用于 1A，ROCK 4D 无专用 QEMU 配置，实板验证走 U-Boot + 串口（`/dev/ttyUSB0`，1500000） |
| StarryOS | `2e075accf4fb0aefdd1d252ebd9ccf29727d9923`（1A）；任务 1/2 基于 `chenlong-rk3588-ros2-series`（`ee5248c`） |
| Rust | nightly-2026-02-25（1A）；任务 1/2 仓库指定 nightly-2026-11-13 |
| rootfs | 20260214（Alpine 3.23, musl） |
| 交叉工具链 | riscv64-linux-musl-gcc 11.2.1（1A）、aarch64-linux-musl-gcc 11.2.1（ROCK 4D） |

## 目录

```
probes/            逐层验证的 C/C++ 探针与一键验收脚本
tools/             自动拉起 QEMU、执行验收并落日志的脚本
docs/              兼容性清单与验收记录
logs/              验收日志
task1-udp-rcvbuf/  任务 1：UDP SO_RCVBUF 修复记录
task2-so-linger/   任务 2：SO_LINGER 基线与实现记录
```

## 复现

在 WSL 中准备好 StarryOS 与工具链后：

```sh
source tools/starry-env.sh
cd ~/starry-work/StarryOS
make ARCH=riscv64 run
```

进入 `starry:~#` 后执行 `sh /bin/run-1a.sh`，看到 `===== 1A ACCEPTANCE END =====` 即结束。探针需按 `docs/` 中的方式注入 `disk.img`；自动化执行用 `python3 tools/run_1a_acceptance.py`。

## 已知兼容性问题

- 静态链接的 `std::iostream` 启动即段错误，是 rclcpp 的前置阻塞点。
- 未 `connect` 的 UDP socket 调用 `recv` 返回 `Socket not connected`，需改用 `recvfrom`。
- `SO_RCVTIMEO` 到期返回 `ETIMEDOUT(110)`，Linux 为 `EAGAIN(11)`，超时处理需兼容。
- `SO_RCVBUF` 曾为固定 64 KiB 常量且 setsockopt 无效，已在任务 1 修复为按 socket 生效，读回规则对齐 Linux（翻倍 / 下限 2304 / 上限 262144）。
- `SO_LINGER` 尚未实现，`opt.rs` 中仍是 TODO，`ros2 daemon` 因此返回 `ENOPROTOOPT`；任务 2 正在补。
- 零等待关闭在 Linux 上无论有无未发数据，对端都收到 `ECONNRESET`，实现必须走 RST 而非 FIN。

## 下一步

1. 等 ROCK 4D 到板：串口进 `root@starry`，确认镜像里有 `ros2 node list --no-daemon` 基线。
2. 板上跑 `so_linger_probe_aarch64`，与 Linux 基线对照。
3. 实现 `SO_LINGER`：ax-net 选项存储 + syscall 分发 + `TcpSocket` 零等待 `abort()`。
4. 任务 2 收口后排队任务 5，小车主控同步换 ROCK 4D，先确认装的是 ChenlongOS 还是 Radxa Debian（决定 NPU 走 rknpu 还是 RKNN）。
5. iostream 段错误定位作为 rclcpp 前置项，随真实 ROS 2 基线一起推进。
