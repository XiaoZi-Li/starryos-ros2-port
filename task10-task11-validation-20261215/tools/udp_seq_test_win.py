import socket
import sys
import time

PKT_SIZE = 512
NUM_PKTS = 100


def make_payload(seq: int) -> bytes:
    data = bytearray(PKT_SIZE)
    data[0:4] = seq.to_bytes(4, "big")
    for i in range(4, PKT_SIZE):
        data[i] = (seq * 31 + i * 17) & 0xFF
    return bytes(data)


def verify_payload(data: bytes):
    seq = int.from_bytes(data[:4], "big")
    if seq >= NUM_PKTS or data != make_payload(seq):
        return None
    return seq


def receive(port: int, timeout_s: int) -> int:
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 256 * 1024)
    sock.settimeout(1.0)
    sock.bind(("0.0.0.0", port))
    seen = set()
    dup = bad_len = bad_data = 0
    deadline = time.monotonic() + timeout_s
    while len(seen) < NUM_PKTS and time.monotonic() < deadline:
        try:
            data, addr = sock.recvfrom(2048)
        except socket.timeout:
            continue
        if len(data) != PKT_SIZE:
            bad_len += 1
            continue
        seq = verify_payload(data)
        if seq is None:
            bad_data += 1
            continue
        if seq in seen:
            dup += 1
        else:
            seen.add(seq)
    print(
        f"RECV distinct={len(seen)}/{NUM_PKTS} dup={dup} "
        f"bad_len={bad_len} bad_data={bad_data}"
    )
    return 0 if len(seen) == NUM_PKTS and bad_len == 0 and bad_data == 0 else 1


def send(host: str, port: int, delay_s: float = 0.001) -> int:
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    for seq in range(NUM_PKTS):
        sock.sendto(make_payload(seq), (host, port))
        if delay_s > 0:
            time.sleep(delay_s)
    print(f"SENT {NUM_PKTS} packets ({PKT_SIZE}B each) to {host}:{port}")
    return 0


if __name__ == "__main__":
    if len(sys.argv) >= 3 and sys.argv[1] == "recv":
        port = int(sys.argv[2])
        timeout_s = int(sys.argv[3]) if len(sys.argv) >= 4 else 10
        raise SystemExit(receive(port, timeout_s))
    if len(sys.argv) >= 4 and sys.argv[1] == "send":
        raise SystemExit(send(sys.argv[2], int(sys.argv[3])))
    print("usage: udp_seq_test_win.py recv <port> [timeout_s] | send <host> <port>")
    raise SystemExit(2)
