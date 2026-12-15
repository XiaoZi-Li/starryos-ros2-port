# 任务 2 当前成果复现说明（2026-12-15）

这份说明对应老师最新拆分的 PR #24 范围：在 #41 的 TCP `SO_LINGER` 实现之上，补发送背压零等待关闭和正常 FIN 保留未读数据两个系统级回归测试。原始任务 2 里的真实 `ros2 daemon start/list/stop` 验收尚未在当前板端环境执行，不能把本文当作该部分的通过记录。

## 可直接取得的代码

当前验证分支已推送到个人 fork：

```text
https://github.com/XiaoZi-Li/tgoskits/tree/test/pr24-tcp-close-regression
```

提交为 `4323da058d557ec3ea69d6e3f99bd6415974c261`，父提交为 #41 当前 head `6b26e834b8feabc5385508d9411bf73b8c884757`。相对父提交只修改一个文件：

```text
test-suit/starryos/qemu/system/bugfix-tcp-so-linger/src/main.c
```

相对 #41 的差分为 `+119` 行，patch 另存为 [patch-from-pr41.diff](patch-from-pr41.diff)（SHA-256 `3c5833b033b0dcdba1b0fe5d1afcb83eab97195b94f54087cc39241d0cb9ff28`）。这个单独分支仅用于发布和复现，没有改动 PR #24 的来源分支 `fix/so-linger-rk3576`。

```sh
git clone https://github.com/XiaoZi-Li/tgoskits.git
cd tgoskits
git checkout test/pr24-tcp-close-regression
git rev-parse HEAD
test "$(git rev-parse HEAD)" = 4323da058d557ec3ea69d6e3f99bd6415974c261
git show --stat --oneline HEAD
```

## Linux 对照

在 Linux x86-64 上直接编译同一份测试源码：

```sh
gcc -O2 -Wall -Wextra -pthread -o /tmp/bugfix-tcp-so-linger-linux \
  test-suit/starryos/qemu/system/bugfix-tcp-so-linger/src/main.c
/tmp/bugfix-tcp-so-linger-linux
```

预期退出码 0，关键输出：

```text
PASS backpressure zero-linger: queued=807984 drained=98736 recv=-1 errno=104
PASS buffered data before FIN: state=TCP_CLOSE_WAIT poll=0x1 SO_ERROR=0 recv=28 EOF
PASS TCP SO_LINGER
```

本地连续运行 3 次均退出 0，关键行一致；完整三次输出和编译日志在 `~/starry-work/logs/linger-final/linux-regression-test-hardened/`，本次运行的关键日志也收录在进度仓库的 `logs/task2-so-linger-20261215/`。

## StarryOS aarch64 QEMU

在 WSL 仓库根目录执行：

```sh
cargo xtask starry test qemu --arch aarch64 -c qemu/system/bugfix-tcp-so-linger
```

在提交 `4323da05` 上预期 `1/1 case(s) passed`，关键输出包含两条新增 PASS 和 `PASS TCP SO_LINGER`。完整日志归档在 `~/starry-work/logs/linger-final/linux-regression-test-hardened/qemu-system-test-tcp-info.log`。

## ROCK 4D 镜像构建与板端测试

构建：

```sh
export PATH="$HOME/starry-work/toolchains/aarch64-linux-musl-cross/bin:/usr/bin:$PATH"
cargo xtask starry build --preset rock-4d
sha256sum target/aarch64-unknown-none-softfloat/release/starryos.bin
```

预期镜像 SHA-256 为 `af049b20a359397e8c756687f1d61495529ad1f422a12a305950a61450be0295`。

交叉编译板端回归测试：

```sh
~/starry-work/toolchains/aarch64-linux-musl-cross/bin/aarch64-linux-musl-gcc \
  -static -O2 -pthread -o /tmp/bugfix-tcp-so-linger-aarch64 \
  test-suit/starryos/qemu/system/bugfix-tcp-so-linger/src/main.c
sha256sum /tmp/bugfix-tcp-so-linger-aarch64
```

预期测试程序 SHA-256 为 `715e5dfcd66ccac46b5b7ef0174b5eb56a79dd45789956baa5467ea80242d5b4`；保留的原板端探针 SHA-256 为 `d6204efd47d92038cd0528b705e099ade9ce2ecc38428f745e56a91b610d8727`。

串口为 COM5、CH343、1500000 8N1。仓库内 `tools/board_serial.ps1` 用于发送命令并保存原始串口日志，`tools/board_upload.ps1` 用于把 `gzip -9 -n -c binary | base64 -w0` 生成的载荷分块上传到板端 `/tmp` 并核对 SHA-256。若要上板：

1. 断电取出 SD 卡，经读卡器核对目标盘，只把 FAT p1 的 `starryos.bin` 替换为上面的镜像；写入前备份当前启动文件，写入后回读核对 SHA-256。本次实际写入和回滚资料见 [flashing-2026-12-15.md](flashing-2026-12-15.md)。
2. 插回 SD 卡并上电，通过 COM5 上传板端测试程序和原探针到 `/tmp`，分别执行并重定向 stdout/stderr，记录退出码。
3. 预期两个程序退出码均为 0、stderr 为空；回归测试应打印 `PASS backpressure zero-linger: queued=524284 drained=262140 recv=-1 errno=104`、`PASS buffered data before FIN: state=TCP_CLOSE_WAIT poll=0x1 SO_ERROR=0 recv=28 EOF`、`PASS TCP SO_LINGER`。

本次实测的命令、完整输出、串口原始日志、上传和镜像哈希都在 [board-validation-2026-12-15.md](board-validation-2026-12-15.md) 与 [board-validation-20261215](board-validation-20261215/)。

## 范围限制

- 以上板测基于 #41 当前的 `6b26e834` 加本地测试提交 `4323da05`，属于预验证；#41 合并进 `rk3576/integration` 后需用最终 integration 复核/重跑，并同步 PR #24 来源分支。
- 当前板上没有 Python 3、`ros2` CLI 和标准 talker，只有 `/opt/ros2-loopback/run`；因此真实 ROS 2 daemon 集成验收未执行。
