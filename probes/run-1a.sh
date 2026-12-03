#!/bin/sh
# 1A acceptance run for StarryOS riscv64 (QEMU)
# Covers L1-L4 probes plus SO_RCVTIMEO expiry check.

run_probe() {
    name="$1"
    shift
    echo "----- PROBE: $name -----"
    "$@"
    rc=$?
    echo "----- PROBE: $name exit=$rc -----"
}

run_known_fail() {
    name="$1"
    shift
    echo "----- PROBE: $name (known iostream fail, expected) -----"
    "$@"
    rc=$?
    echo "----- PROBE: $name exit=$rc -----"
}

echo "===== 1A ACCEPTANCE START ====="

run_probe L1-static-c /bin/hello_static
run_probe L1-dynamic-c /bin/hello_dynamic
run_probe L2-cpp-minimal /bin/cpp_minimal
run_known_fail L2-cpp-iostream /bin/cpp_hello
run_probe L2-pthread-c /bin/pthread_c

echo "----- PROBE: L3-udp-loopback -----"
/bin/udp_probe
echo "----- PROBE: L3-udp-loopback exit=$? -----"

echo "----- PROBE: L3-rcvtimeo-expiry -----"
/bin/rcvtimeo_probe &
RPID=$!
i=0
while kill -0 $RPID 2>/dev/null && [ $i -lt 8 ]; do
    sleep 1
    i=$((i + 1))
done
if kill -0 $RPID 2>/dev/null; then
    echo "starry-probe: rcvtimeo-blocked-killing"
    kill $RPID 2>/dev/null
fi
wait $RPID
echo "----- PROBE: L3-rcvtimeo-expiry exit=$? -----"

echo "----- PROBE: L4-talker-listener -----"
/bin/listener &
LPID=$!
sleep 1
/bin/talker
TPID_RC=$?
wait $LPID
LPID_RC=$?
echo "starry-probe: talker-exit=$TPID_RC listener-exit=$LPID_RC"
echo "----- PROBE: L4-talker-listener done -----"

echo "===== 1A ACCEPTANCE END ====="
