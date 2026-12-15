# 任务 2：ROCK 4D 板端验证记录（2026-12-15）

## 验证对象

| 项目 | 值 |
| --- | --- |
| 设备 | Radxa ROCK 4D，RK3576，aarch64 |
| 串口 | Windows `COM5`，USB-Enhanced-SERIAL CH343，1500000 8N1 |
| 用户空间 | Alpine Linux 3.24.4（`/etc/os-release`） |
| 代码提交 | `4323da058d557ec3ea69d6e3f99bd6415974c261`（`test/pr24-tcp-close-regression`，基于 #41 的 `6b26e834`，仅新增两个系统级回归场景及 `TCP_INFO` 等待修复） |
| 测试源码 blob | `b2f951dd40a1611582504985c78a88a5f40696e1` |
| 板端内核镜像 | `starryos.bin`，10,911,744 字节，SHA-256 `af049b20a359397e8c756687f1d61495529ad1f422a12a305950a61450be0295` |
| 镜像构建 | `cargo xtask starry build --preset rock-4d`，退出 0，295.78s，见 `~/starry-work/logs/linger-final/rock4d-build-4323da05/rock4d-build.log` |
| 新版回归测试 SHA-256 | `715e5dfcd66ccac46b5b7ef0174b5eb56a79dd45789956baa5467ea80242d5b4`（aarch64 静态测试，板端回读一致） |
| 原板端探针 SHA-256 | `d6204efd47d92038cd0528b705e099ade9ce2ecc38428f745e56a91b610d8727`（板端回读一致） |

镜像写入与回读验证见 [flashing-2026-12-15.md](flashing-2026-12-15.md)。重新上电后 `/proc/uptime` 为 `35.71 280.00`，`uname -a` 为 `Linux starry 10.0.0 10.0.0 aarch64 Linux`；`/proc/cmdline` 仍包含固定的 `chenlong.kernel=rk3576-npu-fixed-62ecd85168`，该标记不能用来判断版本，版本以写入回读哈希和实际行为为准。

## 新版回归测试

测试程序与本地 `4323da05` 源码一致（源码 blob `b2f951dd...`）。在板端运行：

```sh
chmod +x /tmp/p24new/bugfix-tcp-so-linger-aarch64
/tmp/p24new/bugfix-tcp-so-linger-aarch64 >/tmp/p24new/out 2>/tmp/p24new/err
echo TEST_EXIT:$?
```

结果：退出码 `0`；stdout 708 字节，SHA-256 `46ab3445b4f48b52e8a330b21355a0ce56666773731208a59930780072a03b92`；stderr 0 字节。完整 stdout：

```text
PASS SO_LINGER: enabled=1 seconds=3; short set rejected, get truncated; disabled=(0,3)
linger=(0,0) SO_ERROR_consumed=0 recv=0 errno=0 send=1 errno=0
linger=(1,0) SO_ERROR_consumed=0 recv=-1 errno=104 send=-1 errno=32
linger=(1,0) SO_ERROR_consumed=1 recv=0 errno=0 send=-1 errno=32
linger=(1,1) queued=0 close_ms=10
concurrent close_ms=1000,0
linger=(1,1) queued=524284 close_ms=1000
PASS queued byte + RST: consumed once by recv
PASS queued byte + RST: consumed once by SO_ERROR
PASS queued byte + RST: consumed once by send
PASS backpressure zero-linger: queued=524284 drained=262140 recv=-1 errno=104
PASS buffered data before FIN: state=TCP_CLOSE_WAIT poll=0x1 SO_ERROR=0 recv=28 EOF
PASS TCP SO_LINGER
```

两个新增场景均在板端通过：发送背压下零等待关闭后，对端读完已排队数据最终收到 `ECONNRESET(104)`；正常 FIN 前保留 28 字节未读数据时，`TCP_INFO` 先确认 `TCP_CLOSE_WAIT`，第一次 `poll()` 为 `0x1`，`SO_ERROR=0`，按序读完 28 字节后收到 EOF。

## 原板端探针

保留的原板端探针在新镜像上同样运行：

```sh
chmod +x /tmp/p24old/so_linger_probe_aarch64
/tmp/p24old/so_linger_probe_aarch64 >/tmp/p24old/out 2>/tmp/p24old/err
echo PROBE_EXIT:$?
```

结果：退出码 `0`；stdout 665 字节，SHA-256 `e0487b6ef40885fc82abffb545219a49e6d9147e1e2c0d8a38ac247e549a79d3`；stderr 0 字节。完整 stdout：

```text
CASE default get=ok onoff=0 linger=0
CASE set_1_5 set=ok
CASE set_1_5 get=ok onoff=1 linger=5
CASE set_1_0 set=ok
CASE set_1_0 get=ok onoff=1 linger=0
CASE set_0_0 set=ok
CASE set_0_0 get=ok onoff=0 linger=0
CASE set_1_neg1 set=ok
CASE set_1_neg1 get=ok onoff=1 linger=-1
CASE zero_close_pending sent=524288
CASE zero_close_pending set=ok
CASE zero_close_pending get=ok onoff=1 linger=0
CASE zero_close_pending peer_bytes=262144 peer_errno=104 (Connection reset by peer)
CASE zero_close_clean set=ok
CASE zero_close_clean get=ok onoff=1 linger=0
CASE zero_close_clean peer_bytes=0 peer_errno=104 (Connection reset by peer)
CASE normal_close peer_bytes=5 peer_eof=1
```

负等待值 `{1,-1}` 在本板内核上设置成功并读回 `-1`，不再像旧版板端镜像返回 `EINVAL(22)`；与 x86 Linux 基线中读回的未初始化值不同，属于 Linux 不对负值做统一回读约束的已知差异，不影响本任务要求的两类关闭行为和 daemon 所需设置。

## 原始日志与结论

原始串口日志、上传记录和解码输出保存在 [board-validation-20261215](board-validation-20261215/)：`boot-state-raw.log`、`upload-new-raw.log`、`upload-old-raw.log`、`new-test-run-raw.log`、`new-test-out-raw.log`、`new-test-board-output.txt`、`old-probe-run-raw.log`、`old-probe-out-raw.log`、`old-probe-board-output.txt` 及对应 transcript。所有串口采集均为 COM5 1500000 8N1，上传前后哈希一致。

结论：本地 `4323da05`（基于 #41 当前 head `6b26e834`）构建的镜像已在 ROCK 4D 上通过新版系统级回归测试和原板端探针，退出码均为 0、stderr 均为空。此前同一新版测试在旧内核上于 options 阶段即失败（`errno=22`），当前板测结果确认已切换到新镜像。

说明：这是按用户要求先用 #41 当前 head 做的板端预验证，未等待 #41 合并入 `rk3576/integration`。PR #24 远端来源分支和 #41 合并后的最终 integration 复核仍待处理，未把本次预验证冒充最终合入版本的结果。
