"""逐个核对改画的图片：能完整解码，文件头、尺寸和调色板与原图一致。"""
import struct
import sys
from pathlib import Path

from pcx import read_pid

ROOT = Path(__file__).resolve().parent.parent
GAME = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'CLAW-1.4.5.4-Complete-Pack'
OUT = ROOT / 'build/images'


def pcx(new, old):
    if new[:128] != old[:128]:
        return '文件头不同'
    if new[-769:] != old[-769:]:
        return '调色板不同'
    x1, y1, x2, y2 = struct.unpack('<4H', new[4:12])
    bpl = struct.unpack('<H', new[66:68])[0]
    p, end = 128, len(new) - 769
    for _ in range(y2 - y1 + 1):
        n = 0
        while n < bpl:
            if new[p] >= 0xC0:
                n += new[p] & 63; p += 2
            else:
                n += 1; p += 1
        if n != bpl:
            return '一行的长度不对'
    return None if p == end else '数据长度不对'


def pid(new, old):
    a, b = struct.unpack('<8i', new[:32]), struct.unpack('<8i', old[:32])
    if a[:2] != b[:2] or a[6:] != b[6:]:
        return '文件头不同'
    tail = 768 if a[1] & 0x80 else 0
    if tail and new[-768:] != old[-768:]:
        return '调色板不同'
    n, p, end = 0, 32, len(new) - tail
    while p < end:
        c = new[p]; p += 1
        if a[1] & 0x20:
            n += c - 128 if c > 128 else c
            p += 0 if c > 128 else c
        elif c > 192:
            n += c - 192; p += 1
        else:
            n += 1
    if n != a[2] * a[3] or p != end:
        return '数据长度不对'
    return None if a[2:4] == b[2:4] else f'尺寸 {b[2]}x{b[3]} 改为 {a[2]}x{a[3]}，偏移 {b[4:6]} 改为 {a[4:6]}'


def main():
    files = [p for p in OUT.rglob('*') if p.is_file()]
    notes = bad = 0
    for p in files:
        r = p.relative_to(OUT)
        new, old = p.read_bytes(), (GAME / r).read_bytes()
        m = (pcx if p.suffix.upper() == '.PCX' else pid)(new, old)
        if not m and '/IMAGES/BOSSNAME' not in '/' + r.as_posix() and r.parts[1].startswith('LEVEL') and p.suffix.upper() == '.PID':
            holes = ((read_pid(p)[0] == 0) & (read_pid(GAME / r)[0] != 0)).sum()     # 招牌和海报上不该多出透明点
            m = f'多出 {holes} 个透明点' if holes else None
        if m:
            size = m.startswith('尺寸')
            notes += size; bad += not size
            print(r.as_posix(), m)
    print(f'{len(files)} 张，{bad} 张有问题，{notes} 张改了尺寸')
    return bad


if __name__ == '__main__':
    sys.exit(bool(main()))
