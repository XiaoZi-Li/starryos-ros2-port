# 任务 2：现有 SD 卡内核基线检查（2026-12-15）

本轮只读检查现有板端状态，并在 `/tmp` 运行两个已核对 SHA-256 的测试程序；没有写 SD 卡，也没有更换内核。

## 板端连接与系统

| 项目 | 实测 |
| --- | --- |
| 串口 | Windows `COM5`，USB-Enhanced-SERIAL CH343，1500000 8N1 |
| 内核 | `Linux starry 10.0.0 10.0.0 aarch64 Linux` |
| `/proc/cmdline` 标记 | `chenlong.kernel=rk3576-npu-fixed-62ecd85168` |
| 用户空间 | Alpine Linux 3.24.4，根文件系统 `PARTUUID=efcbf9e7-03` ext4 |

`/boot/starryos.bin` 的 SHA-256 为 `5038b22c3be374170f1485488e4c1615af3cbad666c0a9507d1b00ae42e2b01c`，`/boot/starry.itb` 为 `e12fc2ce1bf4463fa8499a9c86e860a43f0af5e6ec73d8045e1ef413cc8ef6d2`，与 2026-12-14 原始整卡备份中的 rootfs p3 文件一致。实际从 FAT p1 启动的内核不由 `/boot` 这个 p3 副本直接证明，`/proc/cmdline` 标记也固定为 `62ecd85168`，因此以实际探针行为判断。

## 原板端探针

上传前本地与板端回读 SHA-256 均为 `d6204efd47d92038cd0528b705e099ade9ce2ecc38428f745e56a91b610d8727`。

运行命令：

```sh
chmod +x /tmp/p24old/so_linger_probe_aarch64
/tmp/p24old/so_linger_probe_aarch64 >/tmp/p24old/out 2>/tmp/p24old/err
echo PROBE_EXIT:$?
```

结果：退出码 `0`，stdout 694 字节，SHA-256 `c0756997b3ce28cd547695afeb7ca1716a368b0983f8acde45cd11cd9aba54fd`；stderr 0 字节。输出与 2026-12-14 13:22 实板记录逐字节一致。

```text
CASE default get=ok onoff=0 linger=0
CASE set_1_5 set=ok
CASE set_1_5 get=ok onoff=1 linger=5
CASE set_1_0 set=ok
CASE set_1_0 get=ok onoff=1 linger=0
CASE set_0_0 set=ok
CASE set_0_0 get=ok onoff=0 linger=0
CASE set_1_neg1 set=fail errno=22 (Invalid argument)
CASE set_1_neg1 get=ok onoff=0 linger=0
CASE zero_close_pending sent=524288
CASE zero_close_pending set=ok
CASE zero_close_pending get=ok onoff=1 linger=0
CASE zero_close_pending peer_bytes=262144 peer_errno=104 (Connection reset by peer)
CASE zero_close_clean set=ok
CASE zero_close_clean get=ok onoff=1 linger=0
CASE zero_close_clean peer_bytes=0 peer_errno=104 (Connection reset by peer)
CASE normal_close peer_bytes=5 peer_eof=1
```

说明当前运行的还是 2026-12-14 测过的旧版 SO_LINGER 实现，旧探针的 socket 行为通过，但这不能证明满足 #41 的完整关闭语义。

## 新版加固回归测试

测试源码来自 `test/pr24-tcp-close-regression` 的 `4323da05`（#41 `6b26e834` 加两个系统级回归场景），交叉编译出的 aarch64 静态程序 SHA-256 为 `715e5dfcd66ccac46b5b7ef0174b5eb56a79dd45789956baa5467ea80242d5b4`，上传后板端回读一致。

运行命令：

```sh
/tmp/p24new/bugfix-tcp-so-linger-aarch64 >/tmp/p24new/out 2>/tmp/p24new/err
echo TEST_EXIT:$?
```

结果：退出码 `1`，stdout 0 字节，stderr 90 字节（SHA-256 `8845146f9be4681fea20f7f2056854961f896893d23eefd38579ce21b87ed507`）：

```text
FAIL 45: syscall(SYS_getsockopt, fd, SOL_SOCKET, SO_LINGER, &value, &len) == 0 (errno=22)
```

失败发生在第一个 `options(listener)`：新测试对尚未连接的 TCP socket 设置 `SO_LINGER={1,3}` 后读回，当前运行的内核返回 `EINVAL(22)`。因此当前 SD 卡启动的内核不是 #41 基线，也不是本地 `4323da05` 构建，不能作为本次最终板端验证对象。

## 证据与下一步

原始串口日志和解码输出保存在 [board-baseline-20261215](board-baseline-20261215/)：`state-raw.log`、`state-transcript.txt`、`probe-old-run-raw.log`、`old-probe-board-output.txt`、`probe-old-out-raw.log`、`new-test-run-raw.log`、`new-test-board-stderr.txt`、`new-test-err-raw.log`、`upload-old-raw.log`、`upload-new-raw.log`。

下一步需要换成本地 `4323da05` 构建的 `starryos.bin`（SHA-256 `af049b20a359397e8c756687f1d61495529ad1f422a12a305950a61450be0295`）才能进行最终板端验证。写卡前先断电拔卡，经读卡器只读确认目标盘，并把当前 FAT p1 启动文件另存为新备份（它已不是原始备份里的内容），保留 `E:\ROCK4D-Backups\20261214-efcbf9e7\ROCK4D-original-efcbf9e7.img` 作为原始回滚镜像；确认后再写卡并回读哈希。
