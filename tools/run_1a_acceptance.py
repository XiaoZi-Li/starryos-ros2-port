#!/usr/bin/env python3
"""Drive a QEMU boot of StarryOS and run the 1A acceptance script.

Usage: python3 run_1a_acceptance.py

The full console output (boot log + probe output) is saved under
~/starry-work/logs/1a-acceptance-<timestamp>.log
"""

import datetime
import os
import pty
import select
import subprocess
import sys
import time

BOOT_TIMEOUT = 240
RUN_TIMEOUT = 180
PROMPT = b"starry:~#"
END_MARKER = b"===== 1A ACCEPTANCE END ====="
COMMAND = b"sh /bin/run-1a.sh\n"

HOME = os.path.expanduser("~")
LOG_DIR = os.path.join(HOME, "starry-work", "logs")
STARRY_DIR = os.path.join(HOME, "starry-work", "StarryOS")


def main() -> int:
    os.makedirs(LOG_DIR, exist_ok=True)
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    log_path = os.path.join(LOG_DIR, f"1a-acceptance-{stamp}.log")
    log_file = open(log_path, "wb")

    shell_cmd = (
        "source ~/starry-work/starry-env.sh && "
        f"cd {STARRY_DIR} && "
        "make ARCH=riscv64 run"
    )

    master, slave = pty.openpty()
    proc = subprocess.Popen(
        ["bash", "-lc", shell_cmd],
        stdin=slave,
        stdout=slave,
        stderr=slave,
        close_fds=True,
        preexec_fn=os.setsid,
    )
    os.close(slave)

    tail = b""
    state = "boot"
    deadline = time.time() + BOOT_TIMEOUT

    try:
        while True:
            timeout = max(0.0, deadline - time.time())
            if timeout <= 0:
                print(f"[harness] timeout in state={state}", file=sys.stderr)
                return 2

            ready, _, _ = select.select([master], [], [], min(timeout, 1.0))
            if ready:
                try:
                    chunk = os.read(master, 4096)
                except OSError:
                    chunk = b""
                if not chunk:
                    break
                log_file.write(chunk)
                log_file.flush()
                sys.stdout.buffer.write(chunk)
                sys.stdout.buffer.flush()
                tail = (tail + chunk)[-8192:]

            if state == "boot" and PROMPT in tail:
                print("\n[harness] shell prompt detected, running acceptance script")
                os.write(master, COMMAND)
                state = "run"
                tail = b""
                deadline = time.time() + RUN_TIMEOUT

            elif state == "run" and END_MARKER in tail:
                print("\n[harness] acceptance finished, quitting QEMU")
                time.sleep(1.0)
                os.write(master, b"\x01x")
                state = "quit"
                deadline = time.time() + 30
                tail = b""

            elif state == "quit" and proc.poll() is not None:
                break

            if proc.poll() is not None:
                break
    finally:
        if proc.poll() is None:
            proc.terminate()
            try:
                proc.wait(timeout=10)
            except subprocess.TimeoutExpired:
                proc.kill()
        os.close(master)
        log_file.close()

    print(f"\n[harness] log saved to {log_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
