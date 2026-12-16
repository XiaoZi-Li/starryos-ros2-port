#!/bin/sh
# Start the ROCK 4D web-console helper services after a fresh boot.
TOOLS=/root/rock4d-tools
ip addr add 169.254.38.73/16 dev eth0 2>/dev/null || true
ip link set eth0 up 2>/dev/null || true
mkdir -p /tmp/t11stream /tmp/t11agent /tmp/t11chassis

if ! pidof mjpeg-stream >/dev/null 2>&1; then
    "$TOOLS/mjpeg-stream" 1e45 8022 1280 720 30 8080 >/tmp/t11stream/stream.log 2>&1 &
fi
if ! pidof board-agent >/dev/null 2>&1; then
    "$TOOLS/board-agent" >/tmp/t11agent/agent.log 2>&1 &
fi
if [ -x "$TOOLS/chassis-agent" ] && ! pidof chassis-agent >/dev/null 2>&1; then
    "$TOOLS/chassis-agent" >/tmp/t11chassis/agent.log 2>&1 &
fi
sleep 1
echo ROCK4D_SERVICES_STARTED
