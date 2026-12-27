"""改画图片与原图的差异：只记录改动，安装时从玩家自己的原图还原。

格式：依次为若干段，每段 u32 照抄长度、u32 照抄起点、u32 新数据长度、新数据。
"""
import struct
from pathlib import Path

BLOCK = 12


def encode(old, new):
    index = {}
    for i in range(0, len(old) - BLOCK + 1):
        index.setdefault(old[i:i + BLOCK], []).append(i)
    ops, lit, i, near = [], bytearray(), 0, 0
    copy = (0, 0)
    while i < len(new):
        best = (0, 0)
        spots = index.get(new[i:i + BLOCK], ())
        if len(spots) > 24:
            spots = sorted(spots, key=lambda s: abs(s - near))[:24]
        for s in spots:
            n = BLOCK
            while i + n < len(new) and s + n < len(old) and new[i + n] == old[s + n]:
                n += 1
            if n > best[0]:
                best = (n, s)
        if best[0]:
            ops.append((copy, bytes(lit)))
            copy, lit = best, bytearray()
            i += best[0]; near = best[1] + best[0]
        else:
            lit.append(new[i]); i += 1; near += 1
    ops.append((copy, bytes(lit)))
    out = b''.join(struct.pack('<3I', c[0], c[1], len(t)) + t for c, t in ops)
    assert decode(old, out) == new
    return out


def decode(old, delta):
    out, p = bytearray(), 0
    while p < len(delta):
        n, s, m = struct.unpack_from('<3I', delta, p); p += 12
        out += old[s:s + n] + delta[p:p + m]; p += m
    return bytes(out)


def encode_files(pair):
    old, new = pair
    return encode(Path(old).read_bytes(), Path(new).read_bytes())
