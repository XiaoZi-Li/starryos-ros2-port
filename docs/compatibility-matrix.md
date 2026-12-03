# StarryOS rostopic 兼容性清单（1A 预研）

日期：2026-12-02
环境：WSL2 Ubuntu 22.04 / QEMU 6.2.0 / StarryOS 2e075acc / rootfs 20260214（Alpine 3.23, musl）
工具链：riscv64-linux-musl-gcc 11.2.1
验收日志：`logs/2026-12-02-1a-acceptance.log`
一键验收：QEMU 内执行 `sh /bin/run-1a.sh`（脚本源码见 `probes/run-1a.sh`）；宿主可用 `python3 tools/run_1a_acceptance.py` 自动跑完并落日志

## 探针矩阵

| 层级 | 探针 | 结果 | 说明 |
|---|---|---|---|
| L0 | StarryOS 启动 | 通过 | OpenSBI 0.9 → 内核 → `starry:~#` |
| L1 | 静态 C | 通过 | `hello_static` → `static-c-ok` |
| L1 | 动态 C | 通过 | `hello_dynamic` → `dynamic-c-ok`，musl loader 正常 |
| L2 | 最小 C++（cstdio） | 通过 | `cpp_minimal` → `cpp-minimal-ok` |
| L2 | C++ iostream | 失败 | `cpp_hello` 启动即 Segmentation fault |
| L2 | C pthread | 通过 | 线程创建 + join 正常 |
| L3 | UDP 回环 | 通过 | 双 socket 请求/响应，收发包正常 |
| L3 | `SO_RCVTIMEO` 到期 | 通过（errno 与 Linux 不同） | 2 秒超时在 2003ms 返回，`errno=110 (ETIMEDOUT)`；Linux 为 `EAGAIN(11)` |
| L4 | 跨进程话题发布/订阅 | 通过（自研最小协议） | talker/listener 经 UDP 7400，5/5 消息完整送达 |

## 已确认的兼容性问题

### 1. `std::iostream` 在静态链接下段错误

- 复现：`riscv64-linux-musl-g++ -static -O2 cpp_hello.cpp`，运行即段错误。
- 对照：同一工具链下只用 `<cstdio>` 的 C++ 程序正常，C 程序、pthread 均正常。
- 影响：rclcpp 依赖 iostream 的地方可能直接启动失败；这是 1A 的高优先级阻塞点。
- 下一步：定位是 locale 初始化、静态构造顺序还是 libstdc++ 与 musl 的已知差异；尝试动态链接版本、`-fno-exceptions` 等对照。

### 2. 未 connect 的 UDP socket 不支持 `recv`

- 复现：UDP socket 只 `bind` 不 `connect`，调用 `recv` 返回错误 `Socket not connected`。
- Linux 行为：同样写法在 Linux 上可正常收包。
- 影响：任何按 Linux 习惯写 `recv` 的中间件代码（含部分 DDS 实现）会直接失败。
- 规避：改用 `recvfrom`，已验证可正常收发。

### 3. `SO_RCVTIMEO` 超时返回 `ETIMEDOUT`，Linux 返回 `EAGAIN`

- 探针：`rcvtimeo_probe`，UDP 只 `bind` 不 `connect`，设置 2 秒 `SO_RCVTIMEO` 后调用 `recvfrom`。
- 结果：2003ms 后返回，`errno=110 (ETIMEDOUT)`，超时时间本身准确。
- Linux 行为：同场景返回 `EAGAIN(11)` / `EWOULDBLOCK`。
- 影响：只判断 `EAGAIN` 的超时处理会把这种超时当成硬错误；中间件和 DDS 的收包循环需要兼容 `ETIMEDOUT`。
- 规避：超时判断同时接受 `EAGAIN`、`EWOULDBLOCK`、`ETIMEDOUT`。
- 历史：该问题最初被误判为「`SO_RCVTIMEO` 完全不可用」，实际根因是上一条「未 connect 的 socket 调用 `recv`」；教训是一次只改一个变量。


## 已打通的最小链路（可用于报名材料）

```
QEMU(riscv64)
  └─ StarryOS
       ├─ 静态 C / 动态 C / 最小 C++
       ├─ pthread 线程
       ├─ UDP 回环
       └─ 两个进程：talker --topic /demo/chatter--> listener（5/5 消息）
```

说明：L4 目前是自研最小发布/订阅协议，模拟 ROS2 的 topic 语义，不是真实 ROS2/DDS。
真实 rclcpp + rmw 需要项目组提供 riscv64 基线或构建方案，这是报名前要向导师确认的问题。

## 复现与验收

- 宿主启动：`source tools/starry-env.sh && cd ~/starry-work/StarryOS && make ARCH=riscv64 run`
- 客户机执行：`sh /bin/run-1a.sh`，输出以 `===== 1A ACCEPTANCE END =====` 结束
- 全自动（宿主）：`python3 tools/run_1a_acceptance.py`，日志写到 `~/starry-work/logs/`

## 待确认问题（问导师）

1. 训练营是否已有 riscv64 + musl 的 ROS2 构建产物或 Docker 镜像？
2. 1A 的验收是否接受“最小等价链路 + 兼容性清单”，还是必须真实 rclcpp 节点？
3. `std::iostream` 段错误是否已在项目组已知问题列表中？
