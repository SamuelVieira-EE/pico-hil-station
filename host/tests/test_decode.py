"""No hardware: synthetic waveforms. Runs in CI."""
import zlib

import pytest

from checks import Mismatch, check_i2c, check_spi, check_uart
from decode import DecodeError, latency_us

IDLE = 0b00100111   # UART, SDA, SCL, CS high


def pin(v, n, x):
    return v | (1 << n) if x else v & ~(1 << n)


def uart_wave(data, rate=1_000_000, baud=9600):
    lv = []
    for c in data:
        lv += [0] + [(c >> i) & 1 for i in range(8)] + [1]
    bit = rate / baud
    w = [pin(IDLE, 0, lv[int(i / bit)]) for i in range(int(len(lv) * bit))]
    return bytes(w + [IDLE] * 500)


def i2c_wave(frame):
    """frame: [(byte, acked)]"""
    w, v = [], IDLE

    def put(n, x):
        nonlocal v
        v = pin(v, n, x)
        w.extend([v] * 3)

    put(1, 0)
    for byte, ack in frame:
        for b in [(byte >> i) & 1 for i in range(7, -1, -1)] + [not ack]:
            put(2, 0)
            put(1, b)
            put(2, 1)
    put(2, 0)
    put(1, 0)
    put(2, 1)
    put(1, 1)
    return bytes(w)


def spi_wave(data):
    w, v = [], IDLE

    def put(n, x):
        nonlocal v
        v = pin(v, n, x)
        w.extend([v] * 5)

    put(5, 0)
    for c in data:
        for i in range(7, -1, -1):
            put(3, (c >> i) & 1)
            put(4, 1)
            put(4, 0)
    put(5, 1)
    return bytes(w)


@pytest.mark.parametrize("baud", [9600, 115200])
def test_uart_ok(baud):
    check_uart(uart_wave(b"HELLO\n", baud=baud), 1_000_000, baud)


def test_uart_wrong_byte():
    with pytest.raises(Mismatch, match="byte 0"):
        check_uart(uart_wave(b"JELLO\n"), 1_000_000, 9600)


def test_uart_glitch():
    w = bytearray(uart_wave(b"HELLO\n"))
    for i in (450, 451):
        w[i] ^= 1
    with pytest.raises(DecodeError, match="glitch"):
        check_uart(bytes(w), 1_000_000, 9600)


def test_uart_wrong_baud():
    with pytest.raises(DecodeError):
        check_uart(uart_wave(b"HELLO\n"), 1_000_000, 115200)


GOOD = [(0x84, True), (0xA5, True), (0x3C, True)]


def test_i2c_ok():
    check_i2c(i2c_wave(GOOD))


def test_i2c_nack():
    with pytest.raises(Mismatch, match="NACK at byte 1"):
        check_i2c(i2c_wave([(0x84, True), (0xA5, False)]))


def test_spi_ok():
    check_spi(spi_wave([0xA5, 0x3C, 0, 0xFF]))


def test_spi_flip():
    with pytest.raises(Mismatch, match="expected A5 got A4"):
        check_spi(spi_wave([0xA4, 0x3C, 0, 0xFF]))


def test_latency():
    w = bytes([0x80] * 25 + [0] * 10)
    assert latency_us(w, 10_000_000) == 2.5


def test_crc_vector():
    assert zlib.crc32(b"123456789") == 0xCBF43926
