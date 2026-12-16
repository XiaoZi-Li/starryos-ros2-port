# ROCK 4D 任务 10/11 复用与构建里程碑

日期：2026-12-14（Asia/Shanghai）

- 上游 PR #8 `1637f3f0f8cf72d13ae55eab03cc0afa791e7d66`：补 RK3576 USB3 OTG/PHY 时钟门及 USBDP PHY 映射。仅使 Host 控制器获得启动所需时钟，不含 UVC 视频采集器。
- 上游 PR #9 `458ed21167120a48785acf4e29b6ba4eec0a59b4`：添加 RK3576 GMAC 与 DWMAC4 驱动、时钟及 ROCK 4D preset 注册。
- 两个 PR 的基线均为 `rk3576/integration` 的 `62ecd851684228c990bfbb2d05ba9d8dbf5b7cb7`，匹配本次 COM5 `/proc/cmdline` 标记 `rk3576-npu-fixed-62ecd85168`。
- 已在独立 Linux 工作树分支 `project3/rock4d-tasks10-11-validate-linux` 顺序应用两提交，生成提交 `b3e97143`、`170a8ef9`，无冲突；原工作分支未改动。
- 定向静态检查：`cargo xtask clippy --package dwmac4 --package rockchip-soc`，2 个包全部通过。完整 `ax-driver` feature 矩阵较广，未运行。
- 镜像构建：`cargo xtask starry build --preset rock-4d` 成功。首次因当时 PATH 未包含 `/usr/bin` 导致找不到 `gcc`，补充 PATH 后成功；系统环境未改动。构建记录在 `../logs/project3-task10-task11-build-2026-12-14.log`。
- `starryos.bin` 大小 10,924,032 字节，SHA-256 `082c454bec266816f51e1310406d5fb098070b69d1e056f01c68116db9f995b0`。
- 对比检查 `git diff --check HEAD~2..HEAD` 通过。
- 当前为代码可构建里程碑。尚未将镜像写入启动介质，也未进行本轮实板冷启动、网卡/USB/UVC 检查。任务 11 仍需单独实现或取得可用的 UVC 用户态捕获工具与首帧流程。
- 可复验命令：

```sh
git fetch upstream refs/pull/8/head:refs/remotes/upstream/pr-8 refs/pull/9/head:refs/remotes/upstream/pr-9
git switch --detach upstream/rk3576/integration
git cherry-pick 1637f3f0f8cf72d13ae55eab03cc0afa791e7d66 458ed21167120a48785acf4e29b6ba4eec0a59b4
cargo xtask clippy --package dwmac4 --package rockchip-soc
cargo xtask starry build --preset rock-4d
sha256sum target/aarch64-unknown-none-softfloat/release/starryos.bin
```
