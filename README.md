# StarryOS ROS2 Port

训练营项目三（StarryOS 应用生态）的个人完整过程记录：从进群前基于选题说明自建的 1A 最小链路验证，到进群后按官方任务书完成 UDP 接收缓冲区修复，再到当前 ROCK 4D 实板任务阶段。

> 本仓库是个人进展记录，不是 StarryOS 官方仓库。三个阶段的编号体系不同，记录时严格区分：1A 是选题说明里的入门子任务，任务一/任务 2/任务 5 是进群后的官方编号。

## 阶段划分

### 阶段 0：进群前的 1A 自建验证（2026-12-02）

背景：尚未进群，手上只有项目三选题说明。说明里方向一按 1A 最小运行链路 → 1C DDS / 1D 传感器 → 1B SLAM 分层，1A 的目标是编译 talker/listener、适配 libc/pthread/动态链接/系统调用、打通话题收发、整理兼容问题清单。

做法与限制：按 1A 的目标先建本仓库，在 riscv64 QEMU 上逐层验证运行时能力。当时拿不到 riscv64 的 rclcpp/DDS 基线，话题收发用自研最小 UDP 协议模拟，属于「最小等价链路」，不是真实 ROS 2。

| 层级 | 能力 | 结果 |
|---|---|---|
| L0 | StarryOS 启动到 shell | 通过 |
| L1 | 静态 / 动态链接 C 程序 | 通过 |
| L2 | 最小 C++（cstdio）、C pthread | 通过 |
| L2 | C++ iostream | 失败，启动即段错误 |
| L3 | UDP 回环、`SO_RCVTIMEO` 到期 | 通过，超时 errno 为 `ETIMEDOUT` |
| L4 | 跨进程话题发布/订阅（自研最小协议） | 通过，5/5 条消息 |

产出：`probes/` 逐层探针、`tools/run_1a_acceptance.py` 自动验收、`docs/compatibility-matrix.md` 兼容性清单、`logs/2026-12-02-1a-acceptance.log` 验收日志。

### 阶段 1：进群后的官方任务一（2026-12-04，已完成）

官方任务书要点：ChenlongOS 已能通过 UDP 运行 ROS 2；普通 IPv4 UDP 套接字设置 `SO_RCVBUF` 时，申请 8 KiB 和 128 KiB 都返回成功，两次读回却都是 64 KiB。要求让 setsockopt 能调整单个套接字的实际接收容量，getsockopt 读回生效值。基线为 MF-B/tgoskits `ee5248cdf`，交付代码与回归测试、复现记录、实现说明，截止 12 月 4 日 23:59。

验收三项：①两个套接字分别申请 8 KiB 和 128 KiB，各自读回生效值且互不影响；②发送带序号报文，大档一次排队的有效载荷能超过 64 KiB；③从大档缩到小档，已入队报文按原序原内容读出。

结果：定位到两层根因——`GeneralOptions` 对 `ReceiveBuffer` 空 TODO 却返回成功（set 假成功、get 死值），以及 smoltcp `PacketBuffer` 创建时固定 64 KiB 无 resize 接口。在 `PacketBuffer` 增加 `payload_limit` 逻辑预算，ax-net 按 Linux 规则计算生效值（翻倍 / 下限 2304 / 上限 262144），缩容只降闸门不丢已排队报文。172 项宿主单测通过，修复提交在 tgoskits 个人仓库 `fix/udp-rcvbuf` 分支，开会分享讲稿见本地 `task1-udp-rcvbuf-share/`。

### 阶段 2：ROCK 4D 实板任务阶段（2026-12-08 起，进行中）

官方通知：本轮实板开发板从 RK3588 换为 RK3576（Radxa ROCK 4D），任务目录更新为 12 项；每套设备是一辆已装好 RK3576 主控板的小车加一个 USB 摄像头，押金 500 元，预计周二或周三寄出。

已报名：第一志愿任务 2（一级，修复 ROS 2 后台服务所需的 TCP `SO_LINGER`），第二志愿任务 5（二级，让 YOLO 识别结果驱动真实小车）。

任务 2 进展：2026-12-15 按老师最新要求，内核实现采用 #41，PR #24 转为系统级回归测试。本地基于 #41 当前 head `6b26e834` 的测试提交 `4323da05` 已通过 Linux 对照 3 次、aarch64 QEMU 和 ROCK 4D 板端预验证；新版回归测试和原板端探针在板端均退出 0。当前板端系统仍没有 Python 3、`ros2` CLI 或标准 talker，真实 ROS 2 daemon 集成验收未执行；#41 尚未合并，PR #24 来源分支待同步。代码与复现步骤见 [任务 2 当前成果复现说明](task2-so-linger/reproduction-2026-12-15.md)，板端结果见 [任务 2 板端验证记录](task2-so-linger/board-validation-2026-12-15.md)。此前 2026-12-14 的旧内核记录保留在 [任务 2 实板记录](task2-so-linger/board-validation-2026-12-14.md)。

任务 5 状态：前置任务 11 的首帧验收已由合入的 PR #8 完成（见 Issue #7 回复）；后续可推进板端视觉与小车主控，接车前仍需确认底盘通信协议、供电和控制接口。

任务 10/11 复用进展（2026-12-16 上午）：2026-12-15 在独立工作树把任务 10 候选 PR #9（`3686402a`）与 #41 的 5 个提交及任务 2 测试提交合并为 `75de8e2f`，构建出同时含网卡驱动、`SO_LINGER` 与 USB 时钟支持的合并镜像（`starryos.bin` SHA-256 `79e83e90…a16e`），已按确认写入 SD 卡并上板。板端成功识别 `eth0`（`UP,LOWER_UP`，MAC `0a:13:88:9c:03:d3`），PC 与板端双向各 100 个 512B 带序号 UDP 均 `100/100 dup=0 bad_len=0 bad_data=0`。2026-12-16 把摄像头确认插到板子上层 USB 3.0 口并断电重启后，系统成功枚举 `1e45:8022`；最小工具抓到 1280×720 MJPEG 首帧（159,482 字节，取流到完整帧 68 ms，退出 0），并实现板端 TCP `8080` 实时 MJPEG 流与 PC 查看器，电脑连续收到 10 帧（约 8.1 fps）并保存可解码预览 `frame1.jpg` / `stream-preview.jpg`。底盘控制仍需下层 USB hub/ESP32-C3 枚举，候选 PR #40 尚未合入；PR #9 已于 2026-12-16 合入 integration。详见 [任务 10/11 验证记录](task10-task11-validation-20261215/README.md)。

PR #40 与网页上位机进展（2026-12-16 中午）：把 PR #40（`24b80220`）合并到最新 integration（含 #9/#31）再叠 #41 与任务 2 测试，分支 `task10/pr40-plus-pr41-validation`，HEAD `5845c71b`，构建镜像 SHA-256 `87c3adf8…5a35` 并已写入 SD 卡。启动后双 USB 根 hub 均出现：上层相机 `1e45:8022`、下层 Hub `1a40:0101`、Wi-Fi 模块 `a69c:8d80`；底盘 ESP32-C3 `303a:1001` 仍未枚举。已实现板端 `board-agent`（8081 返回主板/网口/USB JSON）和 PC 端 Flask 网页上位机（`http://127.0.0.1:8000`），页面展示 1280×720 MJPEG 实时画面（约 30 fps）、主板温度/内存/负载、eth0 状态/速率/错误计数和 USB 设备列表，已用无头浏览器截图验证，见 [PR #40 验证与网页上位机](task10-task11-validation-20261216-pr40/README.md) 及 `console-screenshot.png`。

底盘通道与串口排查进展（2026-12-16 下午）：给 ESP32-C3 小板接上 USB-C 数据线到 ROCK 4D 下层 USB-A 口并冷启动后，`303a:1001` 枚举为 `/dev/bus/usb/002/003`，网页上位机 `controller_present` 为 true。新增板端 `chassis-agent`（8082，USBFS CDC）与网页底盘控制卡片，`INIT`/`CONFIG`/`GET_STATUS`/`STOP` 已验证，初始化后为 READY，带 500 ms 无指令自动停车；未经确认未记录实车运动测试。串口方面原版 ESP32 固件同时写 USB CDC 与硬件 UART0（GPIO20/21，115200），但当前 StarryOS 只启用 `ttyS0`；已准备打开 UART2/3/4/7/10 的探针内核与 DTB（补丁和配置见 `task10-task11-validation-20261216-pr40/uart-probe/`），待写卡上板确认扩展板是否存在 ESP32 UART0 到主板的直连通道。板载 Wi-Fi 经查为 USB AIC8800，现有 tgoskits 只有 SG2002 SDIO 驱动，暂无可用无线方案。

## 任务总表

| 阶段 | 任务 | 状态 | 记录 |
|---|---|---|---|
| 阶段 0 | 1A 最小运行链路（自建，非官方编号） | 完成 | [docs/compatibility-matrix.md](docs/compatibility-matrix.md) |
| 阶段 1 | 官方任务一：UDP `SO_RCVBUF` 按套接字生效 | 完成 | [task1-udp-rcvbuf/README.md](task1-udp-rcvbuf/README.md) |
| 阶段 2 | 任务 2：TCP `SO_LINGER` | #41 基线上的回归测试和板端预验证通过；上游待合并，真实 daemon 验收待做 | [task2-so-linger/README.md](task2-so-linger/README.md) |
| 阶段 2 | 任务 10：板载千兆网口 | 候选 PR #9 未合入；本机合并镜像预验证 `eth0` 链路与双向各 100×512B UDP 通过 | [task10-task11-validation-20261215/README.md](task10-task11-validation-20261215/README.md) |
| 阶段 2 | 任务 11：USB Host 与 UVC 首帧 | 上游 #8 已合入且老师确认首帧验收完成；本机合并镜像只看到根 hub，待确认上层 USB 口并冷启动复测 | [task10-task11-validation-20261215/README.md](task10-task11-validation-20261215/README.md) |
| 阶段 2 | 任务 5：YOLO 驱动真实小车 | 已报名；任务 11 首帧已确认，尚需打通摄像头与底盘控制链路 | 见上方阶段 2 说明 |

## 环境

| 项 | 版本 |
|---|---|
| 宿主 | Windows 11 + WSL2 Ubuntu 22.04 |
| 目标板 | Radxa ROCK 4D（RK3576，4×A72 + 4×A53，aarch64，6 TOPS NPU，双 NPU 核） |
| 板上 ROS 2 | 原卡带 Python 和 ros2cli 的 ARM64 Humble 环境 |
| 实板设备 | 已装 RK3576 主控板的小车一辆 + USB 摄像头，押金 500 元 |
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
task1-udp-rcvbuf/  官方任务一：UDP SO_RCVBUF 修复记录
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
- `SO_LINGER` 已实现并通过板上 socket 验收；ROS 2 daemon 实测仍待有 Python、ros2 CLI 和 talker 的 ARM64 环境。
- 零等待关闭在 Linux 上无论有无未发数据，对端都收到 `ECONNRESET`，实现必须走 RST 而非 FIN。

## 下一步

1. 为 ROCK 4D 准备带 Python、ros2 CLI 和标准 talker 的 ARM64 Humble 环境，再完成 daemon start/list/stop 与重启复测。
2. 任务 2 daemon 验收完成后，再推进任务 5；其前置任务 11（USB Host + UVC 首帧）尚未完成，需要组内分工或兼领。
3. iostream 段错误定位作为 rclcpp 前置项，随真实 ROS 2 基线一起推进。
