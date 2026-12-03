import platform
import socket


def read_sysctl(name):
    try:
        with open(f"/proc/sys/net/core/{name}", "r", encoding="ascii") as f:
            return int(f.read().strip())
    except OSError:
        return None


def probe(size):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, size)
    got = s.getsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF)
    print(f"request={size:>7} readback={got:>7}")
    return s


def main():
    print(f"kernel={platform.release()}")
    print(f"net.core.rmem_max={read_sysctl('rmem_max')}")
    print(f"net.core.rmem_default={read_sysctl('rmem_default')}")
    print()

    a = probe(8 * 1024)
    b = probe(128 * 1024)
    c = probe(1024)

    print()
    print("change A to 32 KiB")
    a.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 32 * 1024)
    print(f"A readback={a.getsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF)}")
    print(f"B readback={b.getsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF)}")
    print()

    print("Linux rule: readback is doubled, clamped to [SOCK_MIN_RCVBUF, rmem_max],")
    print("and each socket keeps its own value.")

    for s in (a, b, c):
        s.close()


if __name__ == "__main__":
    main()
