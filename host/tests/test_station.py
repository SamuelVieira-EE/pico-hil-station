"""Hardware tests. Names carry the requirement number."""
import os
import time

import pytest

from checks import Mismatch, check_i2c, check_spi, check_uart
from decode import DecodeError, latency_us

pytestmark = pytest.mark.hardware
MHZ = 1_000_000


def uart_cap(st, khz=1000, stim="HELLO"):
    return st.capture(khz, 2, stim)


@pytest.mark.parametrize("baud,khz", [(9600, 1000), (115200, 1000)])
def test_req001_uart_decode(clean, baud, khz):
    clean.stim(f"BAUD {baud}")
    for _ in range(10):
        check_uart(uart_cap(clean, khz), khz * 1000, baud)


def test_req002_i2c_decode(clean):
    for _ in range(10):
        check_i2c(clean.capture(1000, 3, "I2C"))


def test_req003_spi_decode(clean):
    for _ in range(10):
        check_spi(clean.capture(10000, 7, "SPI 0"))


def test_req004_flip_bit(clean):
    with pytest.raises(Mismatch, match="byte 0: expected A5 got A4"):
        check_spi(clean.capture(10000, 7, "SPI 1"))


def test_req004_drop_ack(clean):
    clean.pico.cmd("ACK 0", "OK")
    try:
        with pytest.raises(Mismatch, match="NACK at byte 1"):
            check_i2c(clean.capture(1000, 3, "I2C"))
    finally:
        clean.pico.cmd("ACK 1", "OK")


def test_req004_glitch(clean):
    with pytest.raises(DecodeError, match="glitch"):
        check_uart(uart_cap(clean, stim="GLITCH"), MHZ, 9600)


def test_req004_wrong_baud(clean):
    with pytest.raises(DecodeError):
        check_uart(uart_cap(clean), MHZ, 115200)


def test_req005_no_false_failures(clean):
    bad = 0
    for i in range(100):
        try:
            if i % 3 == 0:
                check_uart(uart_cap(clean), MHZ, 9600)
            elif i % 3 == 1:
                check_i2c(clean.capture(1000, 3, "I2C"))
            else:
                check_spi(clean.capture(10000, 7, "SPI 0"))
        except (Mismatch, DecodeError) as e:
            print(f"run {i}: {e}")
            bad += 1
    print(f"false failures: {bad}/100")
    assert bad == 0


def test_req006_irq_latency(clean):
    clean.stim("LAT")
    n = int(os.environ.get("LAT_TRIALS", "1000"))
    t = [latency_us(clean.capture(10000, 8, "LAT"), 10 * MHZ)
         for _ in range(n)]
    print(f"latency us, {n} trials: avg {sum(t) / n:.2f} worst {max(t):.2f}")
    assert max(t) < 10


def test_req007_heartbeat_during_capture(clean):
    def beats():
        return int(clean.pico.cmd("STATS").split()[1])
    a = beats()
    end = time.time() + 5
    while time.time() < end:
        clean.capture(10000, 7, "SPI 0")
    b = beats()
    print(f"beats {a} -> {b}")
    assert b > a


def test_req008_reject_corrupt_update(station):
    build = os.environ.get("BUILD_DIR")
    if not build:
        pytest.skip("set BUILD_DIR")
    from update import reopen, update
    old = station.pico.cmd("VER")
    station.pico.s.close()
    assert update(build, corrupt=True) == "REJECT crc"
    station.pico = reopen()
    assert station.pico.cmd("VER") == old
