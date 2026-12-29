"""Test of the encrypted Wi-Fi link without Wi-Fi. Needs the "tunnel" build on the board (pio run -e tunnel -t upload)
and BEB's PC side in the folder above. The TLS connection of the PC goes through the cable to the board's own port."""
import secrets, select, socket, sys, threading, time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
import numpy as np
from buddy.voice import board, wireless

usb = board._open(next(n for n in board._find() if n != "Wi-Fi"))
key = secrets.token_bytes(32)
name = b"beb-tunnel-test"
usb.write(board.frame(b"W", bytes([len(name)]) + name + b"\0" + key))
time.sleep(1.5)
server = socket.create_server(("127.0.0.1", 0))
text = bytearray()


def carry():
    frames, pc = board.Frames(), None
    while True:
        got = usb.read(max(1, usb.in_waiting))
        text.extend(got if b"wifi" in got or b"tunnel" in got else b"")
        for kind, data in frames.push(got):
            if kind == b"t" and pc:
                if data: pc.sendall(data)
                else: pc.close(); pc = None
        if select.select([server], [], [], 0)[0]:
            pc = server.accept()[0]
            usb.write(board.frame(b"T"))
        if pc and select.select([pc], [], [], 0)[0]:
            data = pc.recv(1000)
            if data: usb.write(board.frame(b"T", data))
            else: pc = None


usb.timeout = 0.005
threading.Thread(target=carry, daemon=True).start()
link = {"key": key.hex(), "address": "127.0.0.1"}
wireless._NAME = None
port = server.getsockname()[1]
try:
    wireless.Wireless({**link, "key": "00" * 32}, port)
    print("WRONG: a wrong key was accepted")
except OSError as e:
    print("a wrong key is refused:", type(e).__name__)
time.sleep(1)
b = board.Board(70, lambda *a: print("report", a), lambda m: print("button", m), find=lambda: ["Wi-Fi"], open=lambda n: wireless.Wireless(link, port))
print("connected", b.connected, "way", b.way, "cipher", b._port._socket.cipher() if b._port else None, "board's Wi-Fi", b._wifi)
b.flush(); n = 0; end = time.time() + 4
while time.time() < end:
    try: n += len(b._blocks.get(timeout=.2))
    except Exception: pass
print(f"microphone: {n / 16000:.2f}s of 4s")
b.pause(); time.sleep(.5); b.flush(); time.sleep(1); print("blocks while off:", b._blocks.qsize()); b.resume()
t = time.time(); tone = 0.2 * np.sin(np.arange(32000) * 2 * np.pi * 440 / 16000).astype(np.float32)
b.play([(tone, 16000)]); print(f"played 2.18s in {time.time() - t:.2f}s")
print("networks:", len(b.networks()))
print("still connected", b.connected)
usb.write(board.frame(b"W", b"\0\0" + bytes(32))); time.sleep(1)
print(text.decode(errors="replace")[-600:].encode("ascii", "replace").decode())
