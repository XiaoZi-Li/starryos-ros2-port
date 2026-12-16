"""PC-side viewer for the ROCK 4D MJPEG stream (length-prefixed JPEG over TCP)."""
import argparse
import io
import socket
import struct
import time


def recv_exact(sock: socket.socket, n: int) -> bytes:
    chunks = []
    remaining = n
    while remaining > 0:
        data = sock.recv(remaining)
        if not data:
            raise EOFError("stream closed")
        chunks.append(data)
        remaining -= len(data)
    return b"".join(chunks)


def read_frame(sock: socket.socket) -> bytes:
    (length,) = struct.unpack(">I", recv_exact(sock, 4))
    if length == 0 or length > 16 * 1024 * 1024:
        raise ValueError(f"bad frame length {length}")
    return recv_exact(sock, length)


def save_preview(data: bytes, path: str, max_size=(1280, 720)):
    from PIL import Image

    img = Image.open(io.BytesIO(data))
    img.load()
    img.thumbnail(max_size)
    img.save(path)


def run_gui(host: str, port: int, width: int, height: int):
    import tkinter as tk
    from PIL import Image, ImageTk

    root = tk.Tk()
    root.title(f"ROCK 4D Camera - {host}:{port}")
    root.configure(background="black")
    status = tk.StringVar(value="connecting...")
    label = tk.Label(root, background="black")
    label.pack()
    bar = tk.Label(root, textvariable=status, anchor="w", background="#111111",
                   foreground="#dddddd", padx=8, pady=4)
    bar.pack(fill="x")

    sock = socket.create_connection((host, port), timeout=5)
    sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    sock.settimeout(5)
    frames = 0
    start = time.monotonic()
    last_frame = None

    def poll():
        nonlocal frames, last_frame
        try:
            jpeg = read_frame(sock)
            img = Image.open(io.BytesIO(jpeg)).convert("RGB")
            img.thumbnail((width, height))
            photo = ImageTk.PhotoImage(img)
            label.configure(image=photo)
            label.image = photo
            last_frame = jpeg
            frames += 1
            elapsed = max(time.monotonic() - start, 1e-6)
            status.set(f"{img.width}x{img.height}  frames={frames}  avg={frames / elapsed:.1f} fps  "
                       f"bytes={len(jpeg)}")
        except Exception as exc:
            status.set(f"stream error: {exc}")
            return
        root.after(1, poll)

    def on_key(event):
        if event.keysym in ("Escape", "q"):
            root.destroy()
        elif event.keysym.lower() == "s" and last_frame:
            name = time.strftime("rock4d_%Y%m%d_%H%M%S.jpg")
            with open(name, "wb") as fh:
                fh.write(last_frame)
            status.set(f"saved {name}")

    root.bind("<Key>", on_key)
    root.after(10, poll)
    try:
        root.mainloop()
    finally:
        sock.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host")
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--frames", type=int, default=0, help="0 = GUI; >0 = headless test")
    parser.add_argument("--output", default="rock4d_frame.jpg")
    parser.add_argument("--width", type=int, default=960)
    parser.add_argument("--height", type=int, default=540)
    args = parser.parse_args()

    if args.frames > 0:
        with socket.create_connection((args.host, args.port), timeout=8) as sock:
            sock.settimeout(8)
            t0 = time.monotonic()
            last = b""
            for _ in range(args.frames):
                last = read_frame(sock)
            elapsed = time.monotonic() - t0
        save_preview(last, args.output, (1280, 720))
        print(f"received_frames={args.frames} last_bytes={len(last)} "
              f"elapsed_s={elapsed:.3f} avg_fps={args.frames / elapsed:.1f} output={args.output}")
        return
    run_gui(args.host, args.port, args.width, args.height)


if __name__ == "__main__":
    main()
