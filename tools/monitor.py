"""Print the desk buddy's serial output for N seconds, optionally sending commands first.

  py tools\\monitor.py 10 l      watch 10 s with sound levels on ("l" toggles them)
"""
import sys, time
import serial
from serial.tools import list_ports

secs = float(sys.argv[1]) if len(sys.argv) > 1 else 10
cmds = sys.argv[2] if len(sys.argv) > 2 else ""
s = serial.Serial()
s.port, s.baudrate, s.timeout = next((p.device for p in list_ports.comports() if (p.vid, p.pid) == (0x303A, 0x1001)), "COM3"), 115200, 0.2
s.dtr = s.rts = False
s.open()
time.sleep(0.3)
s.write(cmds.encode())
end = time.time() + secs
while time.time() < end:
    d = s.read(s.in_waiting or 1)
    if d:
        sys.stdout.write(d.decode(errors="replace"))
        sys.stdout.flush()
if "l" in cmds:
    s.write(b"l")  # turn level printing back off
