"""Grab frames from the desk buddy over serial and save them as PNGs.

  py tools\\snap.py                 current frame -> preview\\frame.png
  py tools\\snap.py moods           every mood   -> preview\\<mood>.png and preview\\moods.png

Uses the firmware's serial commands: 0-4 set mood, p dump frame. Needs pyserial; no other packages.
"""
import struct, sys, time, zlib
from pathlib import Path

import serial
from serial.tools import list_ports

PORT = next((p.device for p in list_ports.comports() if (p.vid, p.pid) == (0x303A, 0x1001)), "COM3")
OUT = Path(__file__).resolve().parent.parent / "preview"
MOODS = ["neutral", "happy", "excited", "love", "curious", "thinking", "surprised", "sad", "angry", "sleepy"]
SCALE = 2


def open_port():
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = PORT, 115200, 2
    s.dtr = s.rts = False  # don't reset the board
    s.open()
    if hasattr(s, "set_buffer_size"):
        s.set_buffer_size(rx_size=1 << 17)
    return s


def grab(s, tries=3):
    for _ in range(tries):
        rows = grab_once(s)
        if len(rows) == 300 and all(len(r) == 100 for r in rows):
            return rows
    raise RuntimeError("frame kept arriving damaged")


def grab_once(s):
    s.reset_input_buffer()
    s.write(b"p")
    deadline, data = time.time() + 8, bytearray()
    while time.time() < deadline and b"\nEND" not in data:
        data += s.read(max(1, s.in_waiting))  # big reads keep the host polling the device
    text = data.decode(errors="replace")
    if "FRAME" not in text or "\nEND" not in text:
        raise RuntimeError("no frame received (is the firmware running and the port free?)")
    body = text[text.index("FRAME"):text.index("\nEND")].splitlines()[1:]
    return [r.strip() for r in body if r.strip()]


def to_png(rows, path, scale=SCALE):
    w, h = len(rows[0]) * 4, len(rows)
    pix = [[(int(r[x // 4], 16) >> (3 - x % 4)) & 1 for x in range(w)] for r in rows]
    write_png(path, [[0 if p else 255 for p in row] for row in pix], scale)
    return pix


def write_png(path, gray, scale=1):
    h, w = len(gray), len(gray[0])
    raw = bytearray()
    for row in gray:
        line = bytes(v for v in row for _ in range(scale))
        for _ in range(scale):
            raw += b"\x00" + line
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w * scale, h * scale, 8, 0, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b"")
    Path(path).write_bytes(png)


def sheet(frames, path, cols=2, pad=12, crop=None):
    """Grid of frames with a grey gap, each with a thin frame line like the panel edge."""
    if crop:  # keep only the top rows (the part this panel shows)
        frames = [f[:crop] for f in frames]
    h, w = len(frames[0]), len(frames[0][0])
    rows_n = (len(frames) + cols - 1) // cols
    W, H = cols * w + (cols + 1) * pad, rows_n * h + (rows_n + 1) * pad
    img = [[200] * W for _ in range(H)]
    for i, f in enumerate(frames):
        ox, oy = pad + (i % cols) * (w + pad), pad + (i // cols) * (h + pad)
        for y in range(h):
            img[oy + y][ox:ox + w] = [0 if p else 255 for p in f[y]]
    write_png(path, img, 1)


def main():
    OUT.mkdir(exist_ok=True)
    s = open_port()
    s.write(b"r")  # pause sound reactions so a noise can't change the face mid-capture
    time.sleep(0.2)
    try:
        capture(s)
    finally:
        s.write(b"R")


def capture(s):
    if len(sys.argv) > 1 and sys.argv[1] == "moods":
        frames = []
        for i, name in enumerate(MOODS):
            s.write(str(i).encode())
            time.sleep(1.5)  # let the expression settle and any blink finish
            frames.append(to_png(grab(s), OUT / f"{name}.png"))
            print("saved", OUT / f"{name}.png")
        s.write(b"0")
        sheet(frames, OUT / "moods.png", crop=140 if "--top" in sys.argv else None)
        print("saved", OUT / "moods.png")
    else:
        to_png(grab(s), OUT / "frame.png")
        print("saved", OUT / "frame.png")


if __name__ == "__main__":
    main()
