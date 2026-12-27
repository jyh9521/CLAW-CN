"""读写游戏用的 8 位 PCX 和 PID，尺寸、文件头、调色板都沿用原文件。"""
import struct
from pathlib import Path
import numpy as np


def read_pcx(path):
    d = Path(path).read_bytes()
    x1, y1, x2, y2 = struct.unpack('<4H', d[4:12])
    bpl = struct.unpack('<H', d[66:68])[0]
    assert d[3] == 8 and d[65] == 1, path
    w, h = x2 - x1 + 1, y2 - y1 + 1
    out, p, n = bytearray(), 128, bpl * h
    while len(out) < n:
        b = d[p]; p += 1
        if b >= 0xC0:
            out += bytes([d[p]]) * (b & 63); p += 1
        else:
            out.append(b)
    return np.frombuffer(bytes(out[:n]), np.uint8).reshape(h, bpl)[:, :w].copy(), np.frombuffer(d[-768:], np.uint8).reshape(256, 3).copy()


def write_pcx(path, src, idx, pal=None):
    """src 为原文件，提供文件头和调色板。"""
    d = Path(src).read_bytes()
    head, tail = bytearray(d[:128]), d[-769:]
    x1, y1, x2, y2 = struct.unpack('<4H', d[4:12])
    bpl = struct.unpack('<H', d[66:68])[0]
    h, w = idx.shape
    assert (w, h) == (x2 - x1 + 1, y2 - y1 + 1), path
    out = bytearray(head)
    for row in idx:
        r = bytes(row) + bytes([row[-1]]) * (bpl - w)
        i = 0
        while i < bpl:
            c, n = r[i], 1
            while i + n < bpl and n < 63 and r[i + n] == c:
                n += 1
            if n > 1 or c >= 0xC0:
                out += bytes([0xC0 | n, c])
            else:
                out.append(c)
            i += n
    if pal is not None:
        tail = b'\x0c' + np.asarray(pal, np.uint8).tobytes()
    assert tail[0] == 12, src
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_bytes(bytes(out) + tail)


def read_pid(path):
    d = Path(path).read_bytes()
    _, fl, w, h = struct.unpack('<4i', d[:16])
    end = len(d) - (768 if fl & 0x80 else 0)
    out, p, n = bytearray(), 32, w * h
    while len(out) < n and p < end:
        b = d[p]; p += 1
        if fl & 0x20:
            if b > 128:
                out += bytes(b - 128)
            else:
                out += d[p:p + b]; p += b
        elif b > 192:
            out += bytes([d[p]]) * (b - 192); p += 1
        else:
            out.append(b)
    pal = np.frombuffer(d[-768:], np.uint8).reshape(256, 3).copy() if fl & 0x80 else None
    return np.frombuffer(bytes(out[:n]), np.uint8).reshape(h, w).copy(), pal


def write_pid(path, src, idx, offset=None):
    """offset 为 (x, y) 时改写绘制偏移，否则沿用；允许改变尺寸。"""
    d = Path(src).read_bytes()
    fid, fl, w, h, ox, oy, u1, u2 = struct.unpack('<8i', d[:32])
    H, W = idx.shape
    if offset is not None:
        ox, oy = offset
    out = bytearray(struct.pack('<8i', fid, fl, W, H, ox, oy, u1, u2))
    if fl & 0x20:
        for row in idx:
            i = 0
            while i < W:
                z = row[i] == 0
                n = 1
                lim = 127 if z else 128
                while i + n < W and n < lim and (row[i + n] == 0) == z:
                    n += 1
                if z:
                    out.append(128 + n)
                else:
                    out.append(n); out += bytes(row[i:i + n])
                i += n
    else:
        f = idx.ravel(); i = 0
        while i < len(f):
            n = 1
            while i + n < len(f) and n < 63 and f[i + n] == f[i]:
                n += 1
            if n > 1 or f[i] > 192:
                out += bytes([192 + n, f[i]])
            else:
                out.append(int(f[i]))
            i += n
    if fl & 0x80:
        out += d[-768:]
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_bytes(bytes(out))
