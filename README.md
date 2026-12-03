# StarryOS ROS2 Port

个人进展记录：在 StarryOS（riscv64 / QEMU）上打通 ROS2 应用运行所需的最小系统能力，并逐步做 DDS、传感器与上层应用的兼容适配。

> 本仓库是训练营项目三（StarryOS 应用生态）的个人进展记录，不是 StarryOS 官方仓库。当前阶段是 1A 最小等价链路，尚未接入真实 rclcpp / DDS。

## 当前进度

2026-12-02：1A 最小链路验收通过，覆盖从系统启动到跨进程话题发布/订阅的 6 组探针。C++ iostream 启动段错误仍是高优先级阻塞点。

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
| QEMU | 6.2.0，riscv64 virt，1 GB 内存，单核 |
| StarryOS | `2e075accf4fb0aefdd1d252ebd9ccf29727d9923` |
| Rust | nightly-2026-02-25（由 `rust-toolchain.toml` 指定） |
| rootfs | 20260214（Alpine 3.23, musl） |
| 交叉工具链 | riscv64-linux-musl-gcc 11.2.1 |

## 目录

```
probes/   逐层验证的 C/C++ 探针与一键验收脚本
tools/    自动拉起 QEMU、执行验收并落日志的脚本
docs/     兼容性清单与验收记录
logs/     验收日志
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

## 下一步

1. 定位 iostream 段错误：动态链接对照、locale 排除、手工 `std::ios_base::Init`、gdb 抓栈，每次只改一个变量。
2. 向导师确认 riscv64 ROS2 基线与 1A 验收口径。
3. 根据答复推进 1C DDS 适配，或转 AI 推理链路。
