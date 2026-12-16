# ROCK 4D tasks 10–11 board-state recheck

Date: 2026-12-14 (Asia/Shanghai)

- Read-only COM5 session, 1,500,000 baud, 8N1. Raw serial capture: `../../logs/project3-task10-task11/board-state-recheck-2026-12-14.log`
- `uname -a`: `Linux starry 10.0.0 10.0.0 aarch64 Linux`.
- `/proc/version` is absent, so it did not provide a build identifier.
- `/proc/cmdline` reports `chenlong.kernel=rk3576-npu-fixed-62ecd85168`. This differs from the handoff's expected `643949f5` marker. The current image identity is unresolved.
- `ip link` reports only loopback. No Ethernet interface or MAC was exposed.
- `/sys/bus/usb/devices`, `/sys/class/usb_host`, `/sys/class/phy`, `/sys/class/video4linux`, `/dev/video*`, and `/dev/media*` were absent. No USB/UVC VID:PID or frame capture was available.
- Filtered `dmesg` output returned no USB, PHY, UVC, or Ethernet lines.
- Raw capture SHA-256: 94ffbea5d2377f77eefaa00f9bca462c67771f187108205f941db988df38652f.

Commands run over COM5:

```sh
uname -a
cat /proc/version 2>&1
cat /proc/cmdline
ls -la /sys/bus/usb/devices /sys/class/usb_host /sys/class/phy /sys/class/video4linux /dev/video* /dev/media* 2>&1
ip link
for x in /sys/class/net/*; do echo "$(basename "$x") $(cat "$x/address" 2>/dev/null) $(cat "$x/operstate" 2>/dev/null)"; done
dmesg 2>/dev/null | grep -Ei "usb|xhci|dwc|phy|uvc|video|r8169|stmmac|ethernet" | tail -n 25
```

Next decision point: resolve the kernel/image marker mismatch before changing or reflashing anything. Task 10 and task 11 acceptance tests have not started.
