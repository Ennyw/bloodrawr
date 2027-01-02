#!/usr/bin/env python3
"""Mends a .rawr file, going by FORMAT.md. Plain Python, to be read more than used: python3 mend.py damaged.rawr mended.rawr"""
import struct
import sys
from zlib import crc32

EXP, LOG = [0] * 510, [0] * 256
x = 1
for i in range(255):
    EXP[i] = EXP[i + 255] = x
    LOG[x] = i
    x = (x << 1) ^ (0x11D if x & 128 else 0)


def mul(a, b):
    return EXP[LOG[a] + LOG[b]] if a and b else 0


def inverse(a):
    return EXP[255 - LOG[a]]


def times(data, by):
    """Every byte of `data` multiplied by `by`."""
    return data.translate(bytes(mul(b, by) for b in range(256)))


def add(a, b):
    return (int.from_bytes(a, "little") ^ int.from_bytes(b, "little")).to_bytes(len(a), "little")


def up(a, b):
    return -(-a // b)


class Layout:
    def __init__(self, head):
        self.spares, self.slice = head[9], 1 << head[10]
        self.front, self.back, self.gap = struct.unpack_from("<QQQ", head, 16)
        self.count = up(self.front, self.slice) + up(self.back, self.slice)
        self.hands = max(1, up(self.count, 128))
        self.lists = up(self.count, self.slice // 4)
        self.half = self.hands * ((self.spares + 1) // 2)
        self.records = 3 * self.lists + self.hands * self.spares

    def makes_sense(self, size):
        return self.count and self.gap == self.records * (64 + self.slice) + 64 and self.front + self.gap + self.back <= size * 2

    def spot(self, i):
        """Where slice `i` starts and ends."""
        fronts = up(self.front, self.slice)
        start, end = (0, self.front) if i < fronts else (self.front + self.gap, self.front + self.gap + self.back)
        at = start + (i if i < fronts else i - fronts) * self.slice
        return at, min(at + self.slice, end)

    def record(self, r):
        """("list", which) or ("spare", which)."""
        for kind, n, first in [("list", self.lists, 0), ("spare", self.half, 0), ("list", self.lists, 0),
                               ("spare", self.hands * self.spares - self.half, self.half), ("list", self.lists, 0)]:
            if r < n:
                return kind, first + r
            r -= n


def find_layout(data):
    at = data.find(b"RAWR")
    while at >= 0:
        head = data[at:at + 64]
        if head[4:9] in (b"heal\x01", b"tail\x01") and len(head) == 64 and crc32(head[:60]) == struct.unpack("<I", head[60:])[0]:
            if 2 <= head[9] <= 8 and 6 <= head[10] <= 20 and Layout(head).makes_sense(len(data)):
                return Layout(head)
        at = data.find(b"RAWR", at + 1)
    sys.exit("There's nothing here to mend it with.")


def mend(data):
    """The mended front and back, and how many slices had to be rebuilt."""
    w = find_layout(data)
    checks, spares = {}, {}
    for r in range(w.records):
        at = w.front + r * (64 + w.slice)
        head, body = data[at:at + 64], data[at + 64:at + 64 + w.slice]
        if len(body) < w.slice or head[:8] != b"RAWRheal" or crc32(head[:60]) != struct.unpack("<I", head[60:])[0]:
            continue
        if crc32(body) != struct.unpack_from("<I", head, 40)[0]:
            continue
        kind, n = w.record(r)
        if kind == "spare":
            spares[n] = body
        else:
            for k, check in enumerate(struct.unpack(f"<{w.slice // 4}I", body)):
                checks[n * (w.slice // 4) + k] = check
    out = bytearray(data[:w.front + w.gap + w.back].ljust(w.front + w.gap + w.back, b"\0"))

    def slice_(i):
        a, b = w.spot(i)
        return bytes(out[a:b]).ljust(w.slice, b"\0")

    lost = [i for i in range(w.count) if crc32(slice_(i)) != checks.get(i)]
    for hand in sorted({i % w.hands for i in lost}):
        gone = [i for i in lost if i % w.hands == hand]
        rows = [row for row in range(w.spares) if row * w.hands + hand in spares][:len(gone)]
        if len(rows) < len(gone):
            sys.exit("It's lost more than it can mend.")
        # One equation for each lost slice: what it counts for in each spare, and the spare with everything else taken off.
        sums = []
        for row in rows:
            rest = spares[row * w.hands + hand]
            for i in range(hand, w.count, w.hands):
                if i not in gone:
                    rest = add(rest, times(slice_(i), inverse((200 + row) ^ (i // w.hands))))
            sums.append(([inverse((200 + row) ^ (i // w.hands)) for i in gone], rest))
        for k in range(len(gone)):
            p = next(p for p in range(k, len(gone)) if sums[p][0][k])
            sums[k], sums[p] = sums[p], sums[k]
            by = inverse(sums[k][0][k])
            sums[k] = ([mul(v, by) for v in sums[k][0]], times(sums[k][1], by))
            for o in range(len(gone)):
                f = sums[o][0][k]
                if o != k and f:
                    sums[o] = ([v ^ mul(u, f) for v, u in zip(sums[o][0], sums[k][0])], add(sums[o][1], times(sums[k][1], f)))
        for i, (_, body) in zip(gone, sums):
            a, b = w.spot(i)
            out[a:b] = body[:b - a]
            if crc32(slice_(i)) != checks.get(i, crc32(slice_(i))):
                sys.exit("It didn't come out right.")
    return bytes(out), len(lost)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    whole, n = mend(open(sys.argv[1], "rb").read())
    # The gap is left as it was, so mending again with BloodRawr gives it fresh spares.
    with open(sys.argv[2], "xb") as f:
        f.write(whole)
    print(f"Mended. {n} slices had to be rebuilt.")
