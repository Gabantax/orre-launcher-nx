#!/usr/bin/env python3
"""Test data for slice_test.c: files compressed as the game's FSYS LZSS (Okumura, N 4096, F 18, window from 0xFEE,
zero-filled; 16-byte header), each with its plain copy. mkdata.py <dir>"""
import os, random, sys
def pack(d):
    out = bytearray(16); i = 0; n = len(d); last = {}
    while i < n:
        flags = 0; group = bytearray()
        for bit in range(8):
            if i >= n: break
            best = 0; pos = 0
            if i < 0xFEE and d[i] == 0 and random.random() < 0.3:   # a match in the zero-filled start of the window
                l = 0
                while l < 18 and i + l < n and d[i + l] == 0 and l < 0xFEE - i - 18: l += 1
                if l >= 3: best, pos = l, -1
            if not best and i + 3 <= n:
                p = last.get(bytes(d[i:i + 3]))
                if p is not None and i - p <= 4096 - 18:
                    l = 0
                    while l < 18 and i + l < n and d[p + l] == d[i + l]: l += 1   # (may run into itself: allowed)
                    if l >= 3: best, pos = l, p
            if best:
                w = (0xFEE + pos) & 0xFFF if pos >= 0 else (0xFEE - 18 - 1) & 0xFFF if i == 0 else (i + 0xFEE + 18) & 0xFFF
                if pos < 0 and not (i + 18 < 0xFEE - 0): best = 0
                else: group += bytes([w & 0xFF, ((w >> 4) & 0xF0) | (best - 3)])
            if not best:
                flags |= 1 << bit; group.append(d[i]); best = 1
            for k in range(best):
                if i + k + 3 <= n: last[bytes(d[i + k:i + k + 3])] = i + k
            i += best
        out.append(flags); out += group
    return bytes(out)
def unpack(c):   # Okumura's decoder, for checking pack()
    win = bytearray(0x1000); r = 0xFEE; out = bytearray(); p = 16; flags = 0
    while True:
        flags >>= 1
        if not flags & 0x100:
            if p >= len(c): break
            flags = c[p] | 0xFF00; p += 1
        if flags & 1:
            if p >= len(c): break
            b = c[p]; p += 1; out.append(b); win[r] = b; r = (r + 1) & 0xFFF
        else:
            if p + 1 >= len(c): break
            i = c[p] | ((c[p + 1] & 0xF0) << 4); j = (c[p + 1] & 0xF) + 3; p += 2
            for k in range(j):
                b = win[(i + k) & 0xFFF]; out.append(b); win[r] = b; r = (r + 1) & 0xFFF
    return bytes(out)
random.seed(45)
D = sys.argv[1]
for n, size in enumerate([0, 1, 17, 300, 5000, 70000, 600000]):
    words = [bytes(random.randrange(256) for _ in range(random.randrange(1, 40))) for _ in range(60)]
    d = bytearray()
    while len(d) < size: d += random.choice(words) if random.random() < 0.8 else bytes(random.randrange(30))
    d = bytes(d[:size])
    c = pack(d)
    assert unpack(c) == d, n
    open(os.path.join(D, '%d.lzss' % n), 'wb').write(c)
    open(os.path.join(D, '%d.bin' % n), 'wb').write(d)
