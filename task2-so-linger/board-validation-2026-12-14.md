# 任务 2 SO_LINGER 实板验收

| 项目 | 记录 |
|---|---|
| 日期 | 2026-12-14 13:22（Asia/Shanghai） |
| 设备 | Radxa ROCK 4D（RK3576，aarch64） |
| 串口 | COM5，1500000 波特率，8N1 |
| 代码修复 | tgoskits `fix/so-linger`，提交 `2aa784d` |
| 测试镜像 | `643949f5`，`starryos.bin` SHA-256 `56064d5341ce01d576b4fdbebd26dcc67b9af5d902c239b3b736cf5a90fb7abd` |

## 流程与产物

使用已编译的 aarch64 静态探针，经 COM5 传到板端执行，再取回标准输出和错误输出。上传前后均核对探针 SHA-256。

- 探针 SHA-256：`d6204efd47d92038cd0528b705e099ade9ce2ecc38428f745e56a91b610d8727`
- 探针退出码：`0`
- 板端 stdout：694 字节，SHA-256 `c0756997b3ce28cd547695afeb7ca1716a368b0983f8acde45cd11cd9aba54fd`
- 板端 stderr：0 字节
- 原始采集目录：`~/starry-work/logs/linger-20261214-132205-e7b355de/`

## 实测结果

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

判读：默认值、`{1,5}`、`{1,0}`、`{0,0}` 均符合预期。负等待值返回 `EINVAL(22)`，属于允许差异。两种零等待关闭都收到 `ECONNRESET(104)`，普通关闭收到 5 字节后 EOF。SO_LINGER socket 行为板测通过。

## 尚未验收

ROS 2 daemon 集成测试未执行。当前板上系统没有 Python、`ros2` CLI 或标准 talker，因此尚未运行 daemon start/list/stop 和重启后查询。这部分需准备可运行的 ARM64 Humble 环境后完成。
