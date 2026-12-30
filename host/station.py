"""Serial link to the Pico and the Mega.  python station.py smoke|demo"""
import os
import sys
import time

import serial
from serial.tools import list_ports


def pico_port():
    if os.environ.get("PICO_PORT"):
        return os.environ["PICO_PORT"]
    for p in list_ports.comports():
        if p.vid == 0x2E8A:
            return p.device
    raise RuntimeError("no Pico found, set PICO_PORT")


class Link:
    def __init__(self, port):
        self.s = serial.Serial(port, 115200, timeout=5)

    def send(self, cmd):
        self.s.write((cmd + "\n").encode())

    def line(self):
        return self.s.readline().decode(errors="replace").strip()

    def cmd(self, cmd, want=None):
        self.s.reset_input_buffer()
        self.send(cmd)
        r = self.line()
        if want is not None:
            assert r == want, f"{cmd}: got {r!r}, want {want!r}"
        return r


class Station:
    def __init__(self):
        self.pico = Link(pico_port())
        self.mega = Link(os.environ["MEGA_PORT"])
        time.sleep(2)                       # Mega resets when port opens

    def stim(self, cmd):
        self.mega.cmd(cmd, "OK")

    def capture(self, khz, pin, stim):
        """Arm, fire the Mega, return samples."""
        self.pico.cmd(f"CAP {khz} {pin}", "ARMED")
        self.mega.s.reset_input_buffer()
        self.mega.send(stim)
        head = self.pico.line()
        assert head.startswith("DATA "), head
        n = int(head.split()[1])
        data = self.pico.s.read(n)
        assert len(data) == n, f"short read {len(data)}/{n}"
        assert self.mega.line() == "OK"
        return data


if __name__ == "__main__":
    p = Link(pico_port())
    if sys.argv[1:] == ["demo"]:
        for mode in (0, 1):
            print("with mutex" if mode else "without mutex")
            p.s.reset_input_buffer()
            p.send(f"DEMO {mode}")
            p.s.timeout = 1
            while r := p.line():
                print("  " + r)
    else:
        p.cmd("PING", "PONG")
        p.cmd("LED 1", "OK")
        p.cmd("BOGUS", "ERR")
        print("STEP 2 PASS")
