# 项目三 · ROCK 4D 任务 10 + 任务 11 复用验证（2026-12-15）

## 分工与边界

- 任务 2 由 Lead 继续收口：PR #24 仍 open、Draft，来源分支 `fix/so-linger-rk3576` 已更新为 `4323da05`，等 #41 合并后还要 rebase 成只含测试的 diff。任务 2 的固件已写入板端 SD 卡并通过 Linux/QEMU/ROCK 4D 预验证。
- 新增只读侦察队友 `task10-11-scout`：核对可复用 PR、测试路线与缺口。没有写入、构建、切换分支或碰板卡。
- 旧任务 10/11 工作树 `~/starry-work/tgoskits-task10-11` 和分支 `project3/rock4d-tasks10-11-validate-linux` 未动。侦察结论：旧分支 `170a8ef9` 基于旧版 PR #9（18 文件、+2588）再叠 #8，已经落后于 PR #9 当前 head，不能拿它构建。
- 新独立验证工作树：`~/starry-work/tgoskits-task10-pr9`，从最新 `upstream/pr-9` 创建，不改任务 2 主工作树内容。构建共用 `~/starry-work/tgoskits/target`，任务 2 镜像 `af049b...` 已备份到 `~/starry-work/logs/linger-final/rock4d-build-4323da05/starryos.bin`。

## 侦察事实（2026-12-15 17:10）

- 任务 11：Issue #7 已关闭完成。老师评论确认 PR #8 已合入 `rk3576/integration`（合并提交 `2bbf3fea`），上层 USB 口 Suyin `1e45:8022` 以 1280×720 MJPEG 冷启动三次首帧 `268.16 / 268.72 / 260.78 ms`，满足 <2s。UVC 抓帧走用户态 libusb/libuvc，不需要 `/dev/video*`，基础验收不需再等内核 UVC 驱动或 PR #40。
- 任务 10：Issue #6 仍 open。候选 PR #9 当前 head `3686402aee02e4a20187fba72ce027c2428b71ea`，父提交和 merge-base 都是当前 integration `4cfe8669`，只有 1 个提交、19 文件 +3266/-7；`mergeable=true`，评审仍有 CHANGES_REQUESTED，作者称已逐条修改并补充回归测试/实板全套复验（1000M/100M、拔插、双向 100×512B、100M 全双工 30s 50M UDP；板->PC 0% 丢包，PC->板 49.9Mbits/s 0.071%，板端需 `iperf3 -s -A 0` 同核）。PR #9 尚未合入，不建议等它；可直接拿 `3686402a` 做本地验证。
- PR #38（网络测试）基于旧基线且未同步 integration，只作参考；PR #39 是 UVC 抓帧/换景工具，可单取 `benchmarks/starry/rock-4d-validation/task11`；PR #40（下游 hub）先不用。PR #33/#31 不是 PC 端实时图传/遥控现成方案；目前没有可直接用的“PC 遥控 + 摄像头实时画面”仓库示例，网络/UVC 打通后需要自己加一层薄的 UDP/HTTP 链路。

## 已构建镜像

1. 纯任务 10 候选：分支 `task10/pr9-validation`，HEAD `3686402a`；`cargo xtask starry build --preset rock-4d` 退出 0（429.94s）。`starryos.bin` SHA-256 `a944fcd3d597b2602fe1e6338e3c1ecdb4517fef3ce1ac5c3286f86de6888b09`，保存于 `~/starry-work/logs/task10-pr9-validation/starryos-pr9-3686402a.bin`。这个镜像带 #9 网卡驱动和 integration 的 #8，但**不带任务 2 的 SO_LINGER**。
2. 合并验证镜像：分支 `task10/pr9-plus-pr41-validation`，HEAD `75de8e2f`，在 #9 的 `3686402a` 上 cherry-pick #41 的 5 个提交（`62ecd851..6b26e834`）及我们的任务 2 测试提交 `4323da05`，无冲突。`cargo xtask starry build --preset rock-4d` 退出 0（425.58s）。`starryos.bin` SHA-256 `79e83e902dba000b2a0ea25b89d9d210f701007364fafa2b4f90fa16ca1aa16e`，保存于 `~/starry-work/logs/task10-pr9-plus-pr41-validation/starryos-combined.bin`。这个镜像同时包含任务 2 的 #41 内核、任务 2 两个回归测试源码、#9 网卡驱动、integration #8 USB 时钟，是下一步上板对象。

## 2026-12-15 晚间板端验证结果

- 合并镜像已按用户确认写入 SD 卡：写入前后回读 SHA-256 均为 `79e83e902dba000b2a0ea25b89d9d210f701007364fafa2b4f90fa16ca1aa16e`，大小 10,981,376 字节；其余 8 个启动文件未变；写入记录 `starryos-ros2-port/task2-so-linger/flashing-20261215/write-combined-transcript.txt`（这个写卡记录归档在 task2 目录，但对象是 task10 合并镜像）。写前任务 2 镜像的 9 个启动文件备份在 `E:\ROCK4D-Backups\20261215-before-task10-combined\boot-files\`（`starryos.bin` 为 `af049b...`）。
- 重新上电后 COM5 正常，`uptime` 约 60s，`uname` 仍为 Linux starry 10.0.0 aarch64；`ip a` 出现 `eth0: <BROADCAST,MULTICAST,UP,LOWER_UP> state UP`，MAC `0a:13:88:9c:03:d3`。板端添加 `169.254.38.73/16`，PC 以太网 Realtek 1Gbps 已是 APIPA `169.254.38.72/16`。PC ping 板端 2/2 回复，2ms；板 ping PC 0/2（Windows 公共配置文件拦截 ICMP 入站，但 ARP 正常解析为 `08:bf:b8:c4:0a:32`）。
- 双向 100×512B 带序号 UDP 都通过：PC(WSL `udp_seq_test_host`) → 板端 `/tmp/t10udp/udp_seq_test recv 9002 15`，板端输出 `RECV distinct=100/100 dup=0 bad_len=0 bad_data=0`；板端 `send 169.254.38.72 9001 1000` → Windows Python `udp_seq_test_win.py recv 9001 15`，输出 `RECV distinct=100/100 dup=0 bad_len=0 bad_data=0`，且以太网 RX 单播计数 107→207（+100）。首次 board→PC 用 1ms 间隔/隐藏窗口 Python 未收到，第二次显式 `E:\anaconda3\python.exe`、10ms 间隔后 100/100 成功；记录保留两次结果。
- UVC：PR #39 的 `snap-arm64` 构建脚本需要 `aarch64-linux-gnu-gcc`，本机没有；用同一 libuvc/libusb 源码和我们改写的无 TurboJPEG 最小捕获工具 `snap_musl.c`，以 aarch64-linux-musl-gcc 编译成功，SHA-256 `a236bebbfd2c9955f87aac45d2562c34cbfb23a88792fe35ab0dd660775583c2`，已上传板端 `/tmp/t11snap/snap-musl` 并回读一致。运行 `snap-musl 1e45 8022 1280 720 30 /tmp/t11snap/frame1.jpg` 时 `find: No such device (-4)`，未抓到帧。板端 `/sys/bus/usb/devices` 只有根集线器 `usb1`（idVendor 1d6b、idProduct 0003），`/dev/bus/usb/001/001` 只有根 hub 节点，没有任何外接 USB 设备。
- 当前判断：镜像已包含 integration 的 #8 USB 时钟支持，但摄像头没有枚举；最可能是摄像头仍插在小车底盘/扩展板的下层 USB hub（需要额外 hub 驱动，PR #40 未合入），或未插紧。需要用户断电后把摄像头插到 ROCK 4D 板子上层 USB 3.0 口再冷启动；该内核未合入热插拔恢复，#11/#34 也仍未合入。未证明摄像头故障。

## 下一步

1. 用户明早把摄像头换到 ROCK 4D 板子上层 USB 3.0 口并冷启动后，先查看 `/sys/bus/usb/devices` 是否出现外设、再运行 `/tmp/t11snap/snap-musl 1e45 8022 1280 720 30 /tmp/t11snap/frame1.jpg`；成功后用 base64 取回 JPEG，在 PC 确认能打开。
2. 任务 10 已完成基础链路和双向 100 包 UDP；若需正式验收还差 100 Mbps 全双工 30 秒 50M iperf3（PR #9 作者用板端 `iperf3 -s -A 0`）和拔插协商记录。无需先追 PR #9 合并。
3. 摄像头单帧跑通后，再写薄的 PC 端遥控 + MJPEG 拉流程序（现有仓库无现成方案），把底盘控制通道和摄像头画面打通；不要碰原任务 10/11 工作树。
4. 任务 2 的最终独立验证仍只使用 `af049b...` 镜像记录；合并镜像的验证结果作为任务 10/11 复用体验记录单独存放，避免混淆。

## 2026-12-16 上午续查

- 10:34 用户重新接上板子，COM5 正常，uptime 19s，`eth0` 仍 `UP,LOWER_UP`，但 `/tmp` 已清空（重新上电）。`/sys/bus/usb/devices` 仍只有根 hub `usb1`（speed 480，idVendor 1d6b/idProduct 0003），`/dev/bus/usb/001` 只有 `001`，仍没有摄像头 `1e45:8022`。
- 10:39 左右通过串口发 `reboot` 只触发了给 PID 1 发 SIGTERM，busybox 退出后回到 `~ #`，没有真正重启，捕获 781 字节，不是启动日志。需要人工断电/上电或物理确认上层 USB 口后重新抓日志。

## 2026-12-16 上午 UVC 实时流结果

- 用户确认摄像头插上层 USB 3.0 口并人工断电重启；uptime 26s 时 `/sys/bus/usb/devices` 出现 `1-2 usb1`，`/dev/bus/usb/001` 出现 `001 002`，摄像头成功枚举。
- 复用 PR #39 的 libuvc/libusb 源并用 musl 编译的最小抓帧工具 `/tmp/t11snap/snap-musl` 运行 `1e45 8022 1280 720 30 /tmp/t11snap/frame1.jpg`，退出 0：`bus=1 device=2 VID:PID=1e45:8022 manufacturer=Suyin product=HD Camera`；`FRAME ... format=MJPEG size=1280x720 bytes=159482 since_open_ms=243 since_stream_ms=68`，结束 `UVC_SNAP_OK`。取回并解码确认是 1280×720 RGB JPEG，SHA-256 `6d007bd988548f67aa9817961d91e4e8bc4a544466dcbcbaa88ea83f13eb74ff`，文件 `starryos-ros2-port/task10-task11-validation-20261215/frame1.jpg`。
- 编写并编译最小实时 MJPEG TCP 流服务 `mjpeg-stream-arm64`（SHA-256 `105244891ecd343883c31fa742973e02244e8a5729c9e2bce0cdbf1fac88052a`）：libuvc 取 1280×720 MJPEG，监听板端 `0.0.0.0:8080`，每帧为 4 字节大端长度 + JPEG。串口上传板端并回读哈希一致；板端添加 IP `169.254.38.73/16`，后台启动 `/tmp/t11stream/mjpeg-stream 1e45 8022 1280 720 30 8080`，日志 `STREAM_LISTEN port=8080 format=MJPEG size=1280x720 fps=30`。
- PC 用 `E:\anaconda3\python.exe .tmp-board/task11/pc_viewer.py 169.254.38.73 --port 8080 --frames 10 --output ...\stream-preview.jpg` 实测连续收到 10 帧，`elapsed_s=1.238 avg_fps=8.1`，最后帧 155,610 字节；预览 `stream-preview.jpg` 80,688 字节，SHA-256 `482542b1cc1a0158b2b211a94a1751629ede1610dcf445bde6f747928b5d0d6b`，可解码为 1280×720。流服务日志出现 `CLIENT_CONNECTED`、`CLIENT_DISCONNECTED`。GUI 查看器源码同目录 `pc_viewer.py`（tkinter+Pillow），尚未在桌面长期打开。
- 底盘控制：板端 `/dev/ttyUSB0` 节点存在但打开返回 `No such device`；当前 `/sys/bus/usb/devices` 只有相机 `1-2` 和根 hub，下层 hub/ESP32-C3 没枚举。参考 PR #33 的 `drive.c`/`wheels.c`，底盘走 USB CDC/批量端点，帧头 AA 55，初始化 `AA 55 01 00 01`，配置 `AA 55 02 04 12 48 00 C8 94`，停车 `AA 55 11 01 02 12`，驱动命令 `AA 55 13 04 <speed_x_hi> <speed_x_lo> <speed_y_hi> <speed_y_lo> <xor>`；但需先让下层 hub/ESP32-C3 枚举（候选 PR #40 尚未合入），目前不能真实控车。
- 2026-12-16 GitHub 状态更新：PR #9 已合入 integration（合并提交 `a91ea67c`，integration 最新 `fabcd4d7`，另含 #31）；PR #40 仍 open，最新 head `24b80220`，基于旧基线 `4cfe8669`，包含双 USB/下层 hub 支持。

## 下一步（2026-12-16 上午起）

1. 保存并推送当前 UVC 流服务的日志、源码和抓到的首帧/预览；把本地任务 10 分支同步到最新 integration `fabcd4d7`（PR #9 已合入，不再需要 cherry-pick #9）。
2. 为控车，下一候选是把 PR #40 的 USB hub/双控制器支持与 #41 合并到最新 integration 之上构建新镜像，板端验证相机 + `/dev/ttyUSB0`/ESP32-C3 枚举；确认后再实现 PC 键盘遥控（按 PR #33 协议）和实时画面整合到同一控制台。不要在其他任务分支上直接改。
