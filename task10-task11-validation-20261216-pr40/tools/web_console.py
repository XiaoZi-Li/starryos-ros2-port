"""ROCK 4D web console backend: camera relay + board telemetry API."""
from __future__ import annotations

import argparse
import io
import json
import re
import socket
import struct
import threading
import time
import urllib.request
from collections import deque
from pathlib import Path

from flask import Flask, Response, abort, jsonify, render_template, request
from PIL import Image

ROOT = Path(__file__).resolve().parent


def recv_exact(sock: socket.socket, n: int) -> bytes:
    pieces = []
    remaining = n
    while remaining > 0:
        data = sock.recv(remaining)
        if not data:
            raise EOFError("stream closed")
        pieces.append(data)
        remaining -= len(data)
    return b"".join(pieces)


class CameraRelay:
    def __init__(self, host: str, port: int):
        self.host = host
        self.port = port
        self.lock = threading.Lock()
        self.cond = threading.Condition(self.lock)
        self.latest = b""
        self.seq = 0
        self.connected = False
        self.error = "connecting"
        self.width = 0
        self.height = 0
        self.last_frame_at = 0.0
        self.frame_times: deque[float] = deque(maxlen=40)
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.thread.start()

    def _run(self) -> None:
        while True:
            sock = None
            try:
                sock = socket.create_connection((self.host, self.port), timeout=3)
                sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                sock.settimeout(5)
                with self.lock:
                    self.connected = True
                    self.error = ""
                while True:
                    (length,) = struct.unpack(">I", recv_exact(sock, 4))
                    if length == 0 or length > 16 * 1024 * 1024:
                        raise ValueError(f"bad frame length {length}")
                    jpeg = recv_exact(sock, length)
                    now = time.time()
                    try:
                        with Image.open(io.BytesIO(jpeg)) as im:
                            width, height = im.size
                    except Exception:
                        width, height = 0, 0
                    with self.lock:
                        self.latest = jpeg
                        self.seq += 1
                        self.width = width
                        self.height = height
                        self.last_frame_at = now
                        self.frame_times.append(now)
                        self.cond.notify_all()
            except Exception as exc:
                with self.lock:
                    self.connected = False
                    self.error = f"{type(exc).__name__}: {exc}"
                    self.cond.notify_all()
            finally:
                if sock is not None:
                    try:
                        sock.close()
                    except OSError:
                        pass
            time.sleep(1.0)

    def wait_frame(self, last_seq: int, timeout: float = 2.0):
        with self.cond:
            self.cond.wait_for(lambda: self.seq != last_seq, timeout=timeout)
            return self.seq, self.latest

    def snapshot(self) -> bytes:
        with self.lock:
            return self.latest

    def stats(self) -> dict:
        with self.lock:
            now = time.time()
            fps = 0.0
            if len(self.frame_times) >= 2:
                span = self.frame_times[-1] - self.frame_times[0]
                if span > 0:
                    fps = (len(self.frame_times) - 1) / span
            return {
                "connected": self.connected,
                "error": self.error,
                "frames": self.seq,
                "fps": round(fps, 1),
                "width": self.width,
                "height": self.height,
                "last_bytes": len(self.latest),
                "last_frame_age_ms": None if not self.last_frame_at else round((now - self.last_frame_at) * 1000),
            }


class BoardStatus:
    def __init__(self, host: str, port: int):
        self.url = f"http://{host}:{port}/status"
        self.opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
        self.lock = threading.Lock()
        self.data: dict = {}
        self.updated_at = 0.0
        self.error = "connecting"
        self.prev_net = None
        self.prev_t = 0.0
        self.rx_bps = 0.0
        self.tx_bps = 0.0
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.thread.start()

    def _run(self) -> None:
        while True:
            try:
                req = urllib.request.Request(self.url, headers={"Cache-Control": "no-cache"})
                with self.opener.open(req, timeout=1.5) as resp:
                    payload = json.loads(resp.read().decode("utf-8"))
                now = time.time()
                net = payload.get("net", {})
                with self.lock:
                    if self.prev_net is not None and now > self.prev_t:
                        dt = now - self.prev_t
                        self.rx_bps = max(0.0, (net.get("rx_bytes", 0) - self.prev_net.get("rx_bytes", 0)) / dt)
                        self.tx_bps = max(0.0, (net.get("tx_bytes", 0) - self.prev_net.get("tx_bytes", 0)) / dt)
                    self.prev_net = net
                    self.prev_t = now
                    self.data = payload
                    self.updated_at = now
                    self.error = ""
            except Exception as exc:
                with self.lock:
                    self.error = f"{type(exc).__name__}: {exc}"
            time.sleep(0.8)

    def snapshot(self) -> dict:
        with self.lock:
            data = dict(self.data)
            net = dict(data.get("net", {}))
            data["net"] = net
            data["rx_bps"] = round(self.rx_bps, 1)
            data["tx_bps"] = round(self.tx_bps, 1)
            data["updated_at"] = self.updated_at
            data["error"] = self.error
        ip_text = data.get("ip_output", "")
        flags = re.search(r"eth0:\s*<([^>]+)>.*?\bmtu\s+(\d+).*?\bstate\s+(\S+)", ip_text)
        mac = re.search(r"link/ether\s+([0-9a-fA-F:]+)", ip_text)
        inet = re.search(r"\binet\s+([0-9.]+/\d+)", ip_text)
        data["network"] = {
            "name": "eth0",
            "flags": flags.group(1) if flags else "",
            "mtu": int(flags.group(2)) if flags else None,
            "state": flags.group(3) if flags else "unknown",
            "mac": mac.group(1) if mac else "",
            "inet": inet.group(1) if inet else "",
        }
        data["mem_used_kb"] = max(0, data.get("mem_total_kb", 0) - data.get("mem_available_kb", 0))
        return data


class ChassisClient:
    def __init__(self, host: str, port: int):
        self.base = f"http://{host}:{port}"
        self.opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))
        self.lock = threading.Lock()
        self.state: dict = {}
        self.updated_at = 0.0
        self.error = "connecting"
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.thread.start()

    def _request(self, path: str, method: str = "GET", timeout: float = 1.2) -> dict:
        req = urllib.request.Request(self.base + path, method=method)
        with self.opener.open(req, timeout=timeout) as resp:
            return json.loads(resp.read().decode("utf-8"))

    def _run(self) -> None:
        while True:
            try:
                payload = self._request("/status", timeout=1.0)
                with self.lock:
                    self.state = payload
                    self.updated_at = time.time()
                    self.error = ""
            except Exception as exc:
                with self.lock:
                    self.error = f"{type(exc).__name__}: {exc}"
            time.sleep(0.5)

    def snapshot(self) -> dict:
        with self.lock:
            data = dict(self.state)
            data["error"] = self.error
            data["updated_at"] = self.updated_at
            return data

    def init(self) -> dict:
        return self._request("/init", method="POST", timeout=2.0)

    def drive(self, left: int, right: int) -> dict:
        return self._request(f"/drive?left={int(left)}&right={int(right)}", method="POST", timeout=2.0)

    def stop(self) -> dict:
        return self._request("/stop", method="POST", timeout=2.0)


USB_NAMES = {
    "1d6b:0003": ("USB 3.0 根集线器", "root"),
    "1d6b:0002": ("USB 2.0 根集线器", "root"),
    "1e45:8022": ("Suyin HD Camera · UVC MJPEG", "camera"),
    "1a40:0101": ("TERMINUS USB 2.0 Hub", "hub"),
    "303a:1001": ("ESP32-C3 · 底盘控制器", "controller"),
    "a69c:8d80": ("AICSemi AIC8800 · Wi-Fi 模块", "wifi"),
}


def parse_usb(raw: str) -> list[dict]:
    result = []
    for entry in filter(None, (raw or "").split(",")):
        if "=" not in entry:
            continue
        loc, vidpid = entry.split("=", 1)
        bus, _, dev = loc.partition("/")
        name, kind = USB_NAMES.get(vidpid, ("未知 USB 设备", "other"))
        result.append({"loc": loc, "bus": bus, "dev": dev, "id": vidpid, "name": name, "kind": kind})
    return result


def create_app(camera_host: str, camera_port: int, board_host: str, board_port: int,
               chassis_port: int = 8082) -> Flask:
    app = Flask(__name__, template_folder=str(ROOT), static_folder=None)
    camera = CameraRelay(camera_host, camera_port)
    board = BoardStatus(board_host, board_port)
    chassis = ChassisClient(board_host, chassis_port)

    @app.get("/")
    def index():
        return render_template("dashboard.html")

    @app.get("/api/status")
    def api_status():
        b = board.snapshot()
        usb = parse_usb(b.get("usb_ids", ""))
        return jsonify({
            "board": b,
            "network": b.get("network", {}),
            "usb": usb,
            "camera": camera.stats(),
            "chassis": chassis.snapshot(),
            "controller_present": any(d["id"] == "303a:1001" for d in usb),
            "server_time": time.time(),
        })

    @app.post("/api/chassis/init")
    def api_chassis_init():
        try:
            return jsonify(chassis.init())
        except Exception as exc:
            return jsonify({"ok": False, "error": f"{type(exc).__name__}: {exc}"}), 502

    @app.post("/api/chassis/stop")
    def api_chassis_stop():
        try:
            return jsonify(chassis.stop())
        except Exception as exc:
            return jsonify({"ok": False, "error": f"{type(exc).__name__}: {exc}"}), 502

    @app.post("/api/chassis/drive")
    def api_chassis_drive():
        data = request.get_json(silent=True) or {}
        try:
            left = int(data.get("left", 0))
            right = int(data.get("right", 0))
        except (TypeError, ValueError):
            return jsonify({"ok": False, "error": "invalid left/right"}), 400
        if abs(left) > 100 or abs(right) > 100:
            return jsonify({"ok": False, "error": "left/right must be -100..100"}), 400
        try:
            return jsonify(chassis.drive(left, right))
        except Exception as exc:
            return jsonify({"ok": False, "error": f"{type(exc).__name__}: {exc}"}), 502

    @app.get("/video")
    def video():
        def generate():
            last_seq = 0
            while True:
                seq, jpeg = camera.wait_frame(last_seq, timeout=2.0)
                if seq == last_seq or not jpeg:
                    continue
                last_seq = seq
                yield (b"--frame\r\nContent-Type: image/jpeg\r\nContent-Length: "
                       + str(len(jpeg)).encode("ascii") + b"\r\n\r\n" + jpeg + b"\r\n")
        return Response(generate(), mimetype="multipart/x-mixed-replace; boundary=frame",
                        headers={"Cache-Control": "no-store"})

    @app.get("/snapshot.jpg")
    def snapshot():
        jpeg = camera.snapshot()
        if not jpeg:
            abort(404)
        return Response(jpeg, mimetype="image/jpeg", headers={
            "Cache-Control": "no-store",
            "Content-Disposition": 'inline; filename="rock4d_snapshot.jpg"',
        })

    @app.after_request
    def no_cache(resp):
        if request.path.startswith("/api/") or request.path in ("/", "/snapshot.jpg"):
            resp.headers["Cache-Control"] = "no-store"
        return resp

    return app


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8000)
    parser.add_argument("--board-host", default="169.254.38.73")
    parser.add_argument("--board-port", type=int, default=8081)
    parser.add_argument("--camera-port", type=int, default=8080)
    parser.add_argument("--chassis-port", type=int, default=8082)
    args = parser.parse_args()
    app = create_app(args.board_host, args.camera_port, args.board_host, args.board_port, args.chassis_port)
    app.run(host=args.host, port=args.port, threaded=True, use_reloader=False)


if __name__ == "__main__":
    main()
