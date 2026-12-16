# ROCK 4D PR #40 验证与网页上位机（2026-12-16）

## 镜像与启动

- 分支：`task10/pr40-plus-pr41-validation`，本地 HEAD `5845c71b026071677681f71ec6d3ebc0bdce9be8`，已推送到 `XiaoZi-Li/tgoskits`。
- 组成：最新 `upstream/rk3576/integration` `fabcd4d7`（含已合入的 PR #9 网卡驱动与 PR #31）+ PR #40 双 USB/下层 hub 支持（`24b80220`）+ #41 的 5 个提交 + 任务 2 测试提交（cherry-pick 后的等价提交），合并/移植无冲突。
- 构建：`cargo xtask starry build --preset rock-4d`，退出 0。`starryos.bin` SHA-256 `87c3adf8f5f2217ead9d21c903c8a4767e3150a03b8471a6b3b95374cab75a35`，10,973,184 字节，日志 `~/starry-work/logs/task10-pr40-plus-pr41-validation/rock4d-build.log`。
- 已按用户确认写入 SD 卡 FAT p1，回读哈希 `87c3adf8...`；原 `79e83e90...` 启动文件备份在 `E:\ROCK4D-Backups\20261216-before-pr40-combined\boot-files\`。写卡记录见同目录 `flashing-pr40-write-transcript.txt`。
- 重启后 COM5 uptime 约 23–66 s；`ip a` 显示 `eth0` 为 `UP,LOWER_UP`、MAC `0a:13:88:9c:03:d3`，默认未配 IPv4；手动执行 `ip addr add 169.254.38.73/16 dev eth0` 后与 PC 以太网 `169.254.38.72/16` 直接通信正常。

## USB 枚举（PR #40 生效）

- `/sys/bus/usb/devices`：`usb1 usb2 1-2 2-2 2-3`。
- `/dev/bus/usb` 设备描述符：`001/001=1d6b:0003`（USB3 根 hub）、`001/002=1e45:8022`（Suyin HD Camera，上层口，UVC 正常取流）、`002/001=1d6b:0002`（USB2 根 hub）、`002/002=1a40:0101`（TERMINUS USB 2.0 Hub）、`002/003=a69c:8d80`（AICSemi AIC8800 Wi-Fi 模块）。
- **底盘控制器 ESP32-C3 `303a:1001` 仍未出现**。`/dev/ttyUSB0` 节点存在但打开报 `No such device`。PR #33 的底盘协议（CDC 数据接口，`AA 55` 命令）因此尚未实际发送；需要确认底盘控制器供电/USB 线，或者排查该车版本的底盘控制器硬件。
- 注意：用 libusb 对 `a69c:8d80` 做字符串/配置控制请求时，xHCI 报 `BabbleDetectedError`，随后整机串口不响应，只能人工断电重启。该芯片是 Wi-Fi 模块不是底盘控制器；后续不要对它做 vendor/control 探测。仅通过 `/dev/bus/usb` 读 18 字节设备描述符是安全的。

## 摄像头与实时 MJPEG

- 板端最小 libuvc 抓帧工具 `snap-musl` 与 MJPEG TCP 流服务 `mjpeg-stream` 见 `../task10-task11-validation-20261215/tools/`。
- 当前 PR #40 镜像重启后需重新上传到 `/tmp/t11stream`（本次已持久化安装到板端 rootfs `/root/rock4d-tools/`，见下）。
- 启动命令：`/tmp/t11stream/mjpeg-stream 1e45 8022 1280 720 30 8080 >/tmp/t11stream/stream.log 2>&1 &`。
- PC 用 Flask 上位机接收后稳定约 30.0 fps、1280×720、每帧约 108–160 KB；Web 端 `/video` 为 `multipart/x-mixed-replace`，`/snapshot.jpg` 可取当前帧。

## 网页上位机

页面地址：`http://127.0.0.1:8000`（后端当前已在本机后台运行）。截图见 [console-screenshot.png](console-screenshot.png)。

页面内容：

- 实时摄像头 MJPEG 画面（全屏、保存快照）；
- 主板状态：内核、运行时长、负载、SoC 温度 `thermal_zone0`、内存使用率；
- 网口 eth0：UP 状态、MTU、IP、MAC、收发总字节/速率、包计数、错误与丢弃计数；
- USB 总线与设备列表：相机、两个根 hub、下层 Hub、AIC8800 Wi-Fi，并明确提示底盘 ESP32-C3 未枚举；
- 视频链路诊断：分辨率、实时 fps、帧大小、最近帧年龄、累计帧数、流地址与状态；
- 车辆能力状态：任务 2 SO_LINGER 已验证、任务 10 网口在线、任务 11 UVC 实时画面、底盘控制器未枚举。

架构：

- 板端 `board-agent`（`tools/board_agent.c`，静态 aarch64，端口 8081）：读取 `/proc/uptime`、`/proc/meminfo`、`/proc/net/dev`、`/sys/class/thermal/thermal_zone0/temp`、`uname`、`ip a show dev eth0`、USB 设备描述符，返回 JSON。
- PC 端 `web_console.py`（Flask，见 `tools/`）：后台线程从板端 `169.254.38.73:8081/status` 获取状态并计算收发速率；后台线程从板端 `169.254.38.73:8080` 接收长度前缀 MJPEG 帧，通过 `/video` 分发给浏览器；`/api/status` 返回整个页面数据模型；`/snapshot.jpg` 返回最新帧。
- `tools/dashboard.html`：深色边缘设备控制台 UI，1 秒刷新遥测，原生 HTML/CSS/JS，无外部 CDN 依赖。

### 启动与复现

板端 rootfs 已安装 `/root/rock4d-tools/{mjpeg-stream,board-agent,start.sh}`（SHA-256 分别为 `10524489...`、`2dc29894...`、`28a9dba3...`，都已核对）。以后重新上电后，在 COM5 串口执行：

```sh
sh /root/rock4d-tools/start.sh
```

它会添加板端 IP `169.254.38.73/16`、后台启动 `mjpeg-stream`（8080）与 `board-agent`（8081）。PC 上执行：

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tools\start_web_console.ps1
```

（脚本内默认使用 `E:\anaconda3\python.exe`、端口 8000、板端 `169.254.38.73`；如路径不同可用 `-Python` 指定。）然后浏览器打开 `http://127.0.0.1:8000`。

注意：板端实时取流和板端 agent 目前只存在于本次运行的 `/tmp` 和已持久化的 `/root/rock4d-tools`，没有改开机脚本；重新上电后需执行一次 `start.sh`。PC 端 Flask 进程需在本机保持运行；如需重启，结束后台 python 进程后再运行上述脚本。

## 尚未完成

- 底盘控制器 ESP32-C3 未枚举，远程控制（PR #33 的 `AA 55` USB CDC 驱动/转向命令）还没有发到实车；当前页面只展示状态和摄像头画面，不控制车轮。需先确认控制器供电/USB 线或换用与实车匹配的底盘协议。
- 任务 2 PR #24 仍 open/Draft，等 #41 合并后需要 rebase 到最新 integration 并更新来源分支；当前镜像里的任务 2 测试是预验证内容。
- 任务 10 已由 PR #9 合入 integration；本次页面验证的是 PR #40 分支镜像，PR #40 本身尚未合入。

## 原始日志与文件

本轮目录下的 `pr40-boot-state-*.log`、`usb-enum-*.log`、`pidof-check-*.log`、`upload-*.log`、`web-console-*.log`、`console-screenshot.png` 以及写入 PC 端日志（根目录 `task2-so-linger/flashing-20261215/write-combined-transcript.txt` 对应前一轮；本轮的 `flashing-pr40-write-transcript.txt` 在同目录）记录了本次过程。工具源码在 `tools/`。

## 2026-12-16 下午：USB-C 底盘通道、网页控制与串口排查

- 把 ESP32-C3 小板侧面的 USB-C 口用数据线接到 ROCK 4D 下层 USB-A 口并冷启动后，`/sys/bus/usb/devices` 出现 `2-3`，`/dev/bus/usb/002/003` 枚举为 `303a:1001`；网页上位机 `controller_present` 变为 true，相机仍为 30 fps 1280×720。`after-usbc-reconnect-*.log` 和 `controller-recheck-*.log` 保留了这次切换前后的串口原始记录，`esp32_base_control_PROTOCOL.md` 是底盘 `AA 55` 协议文档。
- 新增板端 `chassis-agent`（`tools/chassis_agent.c` 与 `tools/esp_cdc.h`，静态 aarch64），监听 8082，通过 USBFS 声明 ESP32-C3 的 CDC 数据接口，支持 `INIT`/`CONFIG`/`GET_STATUS`/`GET_ENCODER`/`SET_SPEEDS`/`STOP`。初始化后状态为 READY（PPR 4680、PWM 200 Hz），`GET_STATUS` 回包校验通过；任一 USB 交换失败会重新打开设备并发送复位，500 ms 无有效速度指令会自动停车。
- PC 端 `web_console.py` 增加 `/api/chassis/init`、`/api/chassis/drive`、`/api/chassis/stop`，`dashboard.html` 增加底盘控制卡片（按住方向键持续下发、松手/失焦立即停车、安全复选框未勾选时方向键禁用）。无头浏览器确认卡片显示 ARMED/READY、四个方向键禁用且无 JS 错误。实车运动方向和低速点动尚未正式记录。
- 串口直连排查：原版 ESP32 固件每个回包同时写 USB CDC 和硬件 UART0（GPIO20 RX / GPIO21 TX，115200 8N1），但当前 StarryOS 只启用了调试控制台 `ttyS0`，其余 40-pin UART 在 DTB 中均为 disabled，串口驱动也未应用 pinmux。为此在独立 WSL 工作树 `~/starry-work/tgoskits-uart-probe`（分支 `uart/probe-20261216`）里给 RK3576 16550 驱动补了 `prepare_resources` 和 pinctrl 应用，并准备了打开 UART2/3/4/7/10 的探针 DTB；相关补丁、DTS、DTB 在 `uart-probe/`。探针 `starryos.bin` SHA-256 为 `a989d95a66c6d3386f833d658b7f14761c4d90a2297f305c990a660c1c1b464e`，探针 DTB SHA-256 为 `0087bfcd7391ecc5aecdd62dfec316deaf90e9d0a609eb6b437c79f3221c7cbd`；板端监听工具为 `tools/uart_rx_probe.c`。截至本次提交尚未写卡上板，下一步写卡后运行监听确认哪一路收到 `AA 55 91` 帧。
- Wi-Fi 结论：板载 Wi-Fi 模块是 USB 接口的 AIC8800（`a69c:8d80`），tgoskits 当前只有 SG2002/CV181x 的 SDIO 驱动；rootfs 也没有 wpa_supplicant/iw/sshd，因此暂不直接启用板载 Wi-Fi，后续需要外接无线桥接或在板端提供静态网页控制台。
