# 2026-12-02 1A 最小链路验收记录

## 目标

验证 StarryOS 在 riscv64 / QEMU 下具备运行 ROS2 应用所需的基础能力：进程启动、动态链接、C++ 运行时、线程、UDP 通信和跨进程发布订阅。

## 执行方式

- 宿主：`python3 tools/run_1a_acceptance.py`，自动启动 QEMU、等待 shell、执行验收脚本、退出并保存日志。
- 客户机：`sh /bin/run-1a.sh`，逐个执行探针并打印退出码，脚本源码见 `probes/run-1a.sh`。
- 环境：WSL2 Ubuntu 22.04 / QEMU 6.2.0 / StarryOS `2e075acc` / rootfs 20260214 / riscv64-linux-musl-gcc 11.2.1。

## 构建与注入

探针在宿主交叉编译后用 `debugfs` 写入 `disk.img`，修改镜像前先退出 QEMU。以静态 C 和 iostream 探针为例：

```sh
riscv64-linux-musl-gcc -static -O2 -o hello_static hello_static.c
riscv64-linux-musl-g++ -static -O2 -o cpp_hello cpp_hello.cpp
debugfs -w -R "write hello_static /bin/hello_static" disk.img
debugfs -w -R "sif /bin/hello_static mode 0100755" disk.img
debugfs -w -R "write run-1a.sh /bin/run-1a.sh" disk.img
debugfs -w -R "sif /bin/run-1a.sh mode 0100755" disk.img
```

其余探针同理，C 用 `riscv64-linux-musl-gcc`，C++ 用 `riscv64-linux-musl-g++`，统一加 `-static -O2`。

## 结果

| 探针 | 结果 | 关键输出 |
|---|---|---|
| L1 静态 C | 通过 | `starry-probe: static-c-ok` |
| L1 动态 C | 通过 | `starry-probe: dynamic-c-ok` |
| L2 最小 C++（cstdio） | 通过 | `starry-probe: cpp-minimal-ok` |
| L2 C++ iostream | 失败（已知） | `Segmentation fault (core dumped)`，退出码 139 |
| L2 C pthread | 通过 | `pthread-worker-ok` / `pthread-join-ok` |
| L3 UDP 回环 | 通过 | `udp-recv=ping` / `udp-send=pong` / `udp-reply=pong` |
| L3 `SO_RCVTIMEO` 到期 | 通过（errno 差异） | `recvfrom-errno=110 elapsed_ms=2003` |
| L4 跨进程发布/订阅 | 通过 | 5/5 条消息，`talker-exit=0 listener-exit=0` |

完整控制台输出见 `logs/2026-12-02-1a-acceptance.log`。

## 新发现

`SO_RCVTIMEO` 本身可用，2 秒超时在 2003ms 准时返回，但 errno 是 110（`ETIMEDOUT`），Linux 同场景返回 `EAGAIN(11)`。只判断 `EAGAIN` 的收包循环会把它当成硬错误，后续 DDS 适配需要兼容。

## 结论与遗留

- 1A 最小等价链路成立，但 L4 是自研 UDP 发布/订阅协议，不是真实 ROS2/DDS。
- 真实 rclcpp + rmw 需要项目组提供 riscv64 基线或构建方案。
- iostream 段错误是下一项高优先级排查目标。
