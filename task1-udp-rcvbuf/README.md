# 任务一：让 UDP 接收缓冲区按套接字生效

## 结论

已完成。`SO_RCVBUF` 现在按 socket 生效，读回规则与 Linux 对齐（申请值翻倍、最小 2304、上限 262144），缩容不会丢弃已排队报文。

## 官方任务与验收对应

官方任务书：普通 IPv4 UDP 套接字设置 `SO_RCVBUF`，申请 8 KiB 和 128 KiB 均返回成功但读回都是 64 KiB；要求 setsockopt 可调、getsockopt 读回生效值，基线 MF-B/tgoskits `ee5248cdf`，交付代码与回归测试、复现记录、实现说明。

| 官方验收项 | 证据 |
|---|---|
| 两个套接字分别申请 8 KiB / 128 KiB，各自读回且互不影响 | 宿主回归测试覆盖 8/128 KiB 读回与独立性；见下文「ChenlongOS 修改前后」 |
| 大档一次排队的有效载荷超过 64 KiB | 128 KiB 档实收 100 条 / 100000 B，超过原 64 KiB |
| 从大档缩到小档，已入队报文按原序原内容读出 | 大档排队 40 条后缩到 8 KiB，40 条全部按原序读出；再发 100 条只收 16 条 |

## 提交

- tgoskits 修复：https://github.com/XiaoZi-Li/tgoskits/commit/751ec2ee838ad0ade381b2bd139482bdb820a9d5
- 依赖改动：已 vendored 到 `vendor/smoltcp`，随 tgoskits 分支一起提交；上游参考：https://github.com/XiaoZi-Li/smoltcp/commit/ad6b3a9fe584cdc672aa37f5c093c4d5db878f0f
- tgoskits 仓库内的复现记录：https://github.com/XiaoZi-Li/tgoskits/blob/fix/udp-rcvbuf/docs/task1-udp-rcvbuf/README.md
- 分支：`fix/udp-rcvbuf`（最新提交 `b3d71bb`，包含本记录的仓库内副本）

## 环境

WSL2 Ubuntu 22.04 / Linux 6.6.87.2-microsoft-standard-WSL2 / Rust nightly-2026-11-13 / tgoskits ee5248cdf。

## Linux 对照

| 请求 SO_RCVBUF | Linux 读回 | 说明 |
|---|---|---|
| 8192 | 16384 | 翻倍 |
| 131072 | 262144 | 翻倍，未触及 rmem_max |
| 1024 | 2304 | 最小缓冲 2048 + 256 |

`net.core.rmem_max = 8388608`，两个 socket 改一个不影响另一个。脚本见 `linux_test.py`，输出见 `linux_test_output.txt`。

## ChenlongOS 修改前后

测试方法：内存网卡，两个接收端，发送 100 条 1000 字节带序号报文，发送结束后开始读取。

| 场景 | 请求 | 修改前读回 | 修改后读回 | 修改前实收 | 修改后实收 |
|---|---|---|---|---|---|
| 8 KiB | 8192 | 65536 | 16384 | 65 条 / 65000 B | 16 条 / 16000 B |
| 128 KiB | 131072 | 65536 | 262144 | 65 条 / 65000 B | 100 条 / 100000 B |
| 1 KiB | 1024 | 65536（常量） | 2304 | 未测 | 未测 |

缩容：大档先排队 40 条（40000 B），缩到 8 KiB（生效 16384）后 40 条全部按原序读出；再发 100 条，只收下 16 条 / 16000 B。

## 全量测试

```
cargo test --locked -p ax-net --features host-test --lib
test result: ok. 172 passed; 0 failed
```

完整输出见 `axnet-172-after.log`。

## 实现说明

### 原问题

- `net/ax-net/src/udp.rs` 的 `get_option_inner` 对 `ReceiveBuffer` 直接返回常量 `UDP_RX_BUF_LEN`（64 KiB）。
- `set_option_inner` 没有处理 `ReceiveBuffer`，调用落到 `GeneralOptions::set_option_inner` 的 `SendBuffer | ReceiveBuffer` 分支，该分支是 TODO，直接 `Ok(true)`，所以 setsockopt 永远成功但什么也没改。
- 每个 UDP socket 的 smoltcp `PacketBuffer` 在创建时固定分配 64 KiB payload + 256 metadata，没有 resize 接口。

### 新实现

1. smoltcp `PacketBuffer` 增加 `payload_limit` 逻辑上限；`enqueue` 检查 `payload_bytes_count() + size > payload_limit`，超限拒绝；`set_payload_limit` 只改预算，不动物理队列，所以缩容时已排队报文仍可读出。
2. smoltcp `udp::Socket` 暴露 `set_recv_limit` / `recv_limit`。
3. ax-net UDP socket 物理接收区改为 256 KiB、metadata 512，默认预算 64 KiB；`SO_RCVBUF` 在 `set_option_inner` 中先于 `GeneralOptions` 处理，按 Linux 规则计算生效值并写入 smoltcp，`get_option_inner` 返回生效值。
4. 回归测试覆盖：8/128 KiB 读回与独立性、大档排队超过 64 KiB、缩容保留旧报文并限制新报文。

### 取舍与边界

- 每个 UDP socket 固定预留 256 KiB 物理接收区；逻辑预算才是每 socket 的实际上限。
- 我们按 payload 字节记账；Linux 的 `SO_RCVBUF` 还会把 `sk_buff` 开销算进去，所以读回语义一致，但队列可容纳的有效载荷会比 Linux 同值略多。
- 上限固定为 262144（256 KiB），大于 Linux 的 `rmem_max` 语义只在本任务范围内对齐；默认预算保持基线 64 KiB。
- metadata 槽位 512；极小报文（例如 64 字节）会先撞 metadata 上限，而不是字节上限。

## 复现命令

```bash
# Linux 对照
python3 linux_test.py

# ax-net 宿主测试（修改后）
cargo test --locked -p ax-net --features host-test --lib
```
