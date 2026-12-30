"""Turn raw samples into bytes. One byte per sample, bit n = GPIO(2+n)."""


class DecodeError(Exception):
    pass


def bits(samples, n):
    return [(s >> n) & 1 for s in samples]


def uart(samples, rate, baud):
    bit = rate / baud
    x = [1] * int(2 * bit) + bits(samples, 0)   # capture starts at the start bit
    edges = [i for i in range(1, len(x)) if x[i] != x[i - 1]]
    if any(b - a < bit / 2 for a, b in zip(edges, edges[1:])):
        raise DecodeError("glitch")
    out, i = [], 1
    while i < len(x):
        if not (x[i - 1] == 1 and x[i] == 0):
            i += 1
            continue
        stop = int(i + 9.5 * bit)
        if stop >= len(x):
            raise DecodeError("truncated frame")
        if not x[stop]:
            raise DecodeError("framing")
        out.append(sum(x[int(i + (1.5 + b) * bit)] << b for b in range(8)))
        i = stop
    return bytes(out)


def i2c(samples):
    """List of (addr, 'W' or 'R', data, acks)."""
    pts = [(1, 1)] + list(zip(bits(samples, 1), bits(samples, 2)))
    out, cur, b = [], None, []

    def close():
        if cur:
            a = cur[0][0]
            out.append((a >> 1, "R" if a & 1 else "W",
                        [v for v, _ in cur[1:]], [k for _, k in cur]))

    for (d0, c0), (d, c) in zip(pts, pts[1:]):
        if c0 and c and d0 != d:        # START or STOP
            if cur:
                close()
            cur, b = ([] if d == 0 else None), []
            continue
        if cur is None or not (c and not c0):
            continue
        b.append(d)
        if len(b) == 9:
            cur.append((int("".join(map(str, b[:8])), 2), b[8] == 0))
            b = []
    close()
    return out


def spi(samples):
    """Mode 0, MSB first. One bytes object per CS assertion."""
    pts = [(0, 0, 1)] + list(zip(bits(samples, 3), bits(samples, 4),
                                 bits(samples, 5)))
    out, b = [], []
    for (_, k0, s0), (d, k, s) in zip(pts, pts[1:]):
        if not s and k and not k0:
            b.append(d)
        if s and not s0:
            if len(b) % 8:
                raise DecodeError("partial byte")
            out.append(bytes(int("".join(map(str, b[i:i + 8])), 2)
                             for i in range(0, len(b), 8)))
            b = []
    return out


def latency_us(samples, rate):
    """GPIO8 falls (start of capture), time until GPIO9 follows."""
    x = bits(samples, 7)
    if not x[0] or 0 not in x:
        raise DecodeError("no response edge")
    return x.index(0) * 1e6 / rate
