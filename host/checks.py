"""Pass/fail checks. Each raises with a reason."""
from decode import DecodeError, i2c, spi, uart

SPI_WANT = bytes([0xA5, 0x3C, 0x00, 0xFF])


class Mismatch(Exception):
    pass


def same(got, want):
    for i, (g, w) in enumerate(zip(got, want)):
        if g != w:
            raise Mismatch(f"byte {i}: expected {w:02X} got {g:02X}")
    if len(got) != len(want):
        raise Mismatch(f"length: expected {len(want)} got {len(got)}")


def check_uart(s, rate, baud):
    same(uart(s, rate, baud), b"HELLO\n")


def check_i2c(s):
    t = i2c(s)
    if len(t) != 1:
        raise Mismatch(f"expected 1 transaction, got {len(t)}")
    addr, rw, data, acks = t[0]
    if (addr, rw) != (0x42, "W"):
        raise Mismatch(f"address {addr:02X} {rw}")
    if not all(acks):
        raise Mismatch(f"NACK at byte {acks.index(False)}")
    same(data, [0xA5, 0x3C])


def check_spi(s):
    t = spi(s)
    if len(t) != 1:
        raise DecodeError(f"expected 1 CS frame, got {len(t)}")
    same(t[0], SPI_WANT)
