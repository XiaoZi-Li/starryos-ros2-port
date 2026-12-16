import io
import json
import urllib.request

from PIL import Image

BASE = "http://127.0.0.1:8000"

req = urllib.request.Request(BASE + "/api/status", headers={"Cache-Control": "no-cache"})
with urllib.request.urlopen(req, timeout=5) as r:
    d = json.loads(r.read().decode())
print("board_uptime", d["board"].get("uptime"), "temp", d["board"].get("temp_c"))
print("network", d["network"])
print("camera", d["camera"])
print("usb", [(x["id"], x["name"]) for x in d["usb"]])
with urllib.request.urlopen(BASE + "/snapshot.jpg", timeout=5) as r:
    snap = r.read()
im = Image.open(io.BytesIO(snap))
im.load()
print("snapshot", len(snap), im.size)
with urllib.request.urlopen(BASE + "/video", timeout=5) as r:
    chunk = r.read(220000)
print("video_chunk", len(chunk), "boundary", chunk[:40],
      "has_jpeg", b"Content-Type: image/jpeg" in chunk,
      "soi", b"\xff\xd8" in chunk)
