"""Send firmware through the bootloader.
python update.py BUILD_DIR [--corrupt] [--no-confirm]"""
import sys
import time
import zlib
from pathlib import Path

from station import Link, pico_port


def reopen():
    for _ in range(20):
        time.sleep(0.5)
        try:
            return Link(pico_port())
        except (RuntimeError, OSError):
            pass
    raise RuntimeError("Pico did not come back")


def update(build, corrupt=False, confirm=True):
    p = Link(pico_port())
    if p.cmd("PING") != "BOOT":
        p.cmd("BOOT", "OK")
        p.s.close()
        time.sleep(1)
        p = reopen()
        p.cmd("PING", "BOOT")
    slot = int(p.cmd("SLOT").split()[1])
    img = (Path(build) / f"app_{'ab'[slot]}.bin").read_bytes()
    crc = zlib.crc32(img)
    if corrupt:
        bad = bytearray(img)
        bad[len(bad) // 2] ^= 0xFF
        img = bytes(bad)
    p.cmd(f"UPD {len(img)} {crc:08x}", "READY")
    for i in range(0, len(img), 4096):
        p.s.write(img[i:i + 4096])
        r = p.line()
        assert r == "ACK", r
    r = p.line()
    if r != "DONE":
        p.send("RUN")
        return r
    p.s.close()
    time.sleep(1)
    p = reopen()
    ver = p.cmd("VER")
    assert ver.startswith("VER "), ver
    if confirm:
        p.cmd("CONFIRM", "OK")
    return "DONE " + ver


if __name__ == "__main__":
    print(update(sys.argv[1], "--corrupt" in sys.argv,
                 "--no-confirm" not in sys.argv))
