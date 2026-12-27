"""重绘主菜单的全部字图（data/images_menu.tsv）。"""
import sys
from concurrent.futures import ProcessPoolExecutor
from gold import *
from pcx import read_pcx, write_pcx

GAME = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'CLAW-1.4.5.4-Complete-Pack'
REL = 'Assets/STATES/MENU/IMAGES/MAIN'


def draw(line):
    n = 0
    if line and line[0] != '#':
        files, kind, text = line.split('\t')[:3]
        names = files.split(' ')
        first, _ = read_pcx(GAME / REL / (names[0] + '.PCX'))
        for name in names:
            src = GAME / REL / (name + '.PCX')
            a, pal = read_pcx(src)
            H, W = a.shape
            dim = not np.isin(a, GOLD[4:11]).any()
            state = 'hot' if (a == 64).sum() > 60 else 'dim' if dim else 'normal'
            keep, segs = None, []
            t = text
            hot = t.find('_')
            t = t.replace('_', '')
            hot = hot if hot >= 0 else None
            if kind == 'title':
                segs.append(dict(text=t, px=33, base=30, x=3, x2=W - 6, bold=.25, track=4))
            elif kind == 'block':
                rows = t.split('|')
                step = H / len(rows) if len(rows) > 1 else H
                for k, r in enumerate(rows):
                    segs.append(dict(text=r, px=26, base=round(H / 2 + (k - (len(rows) - 1) / 2) * min(step, 36) + 9), x=3, x2=W - 6))
            else:
                small = H <= 30
                px, base, under = (21, 20 + (H == 30), (H - 7 + (H == 30), 2)) if small else (26, 25 + (H == 36), (H - 7, 3))
                if small:
                    under = (22 + (H == 30), 3)
                if (W, H) == (96, 41):
                    under = (28, 3)
                if (W, H) in ((292, 37), (260, 38)):
                    base, under = 26, (30, 3)
                left, _, right = t.partition('|')
                al = 'left' if kind in ('left', 'slider') else 'center'
                x2 = W - 6
                if kind == 'slider':
                    cut = {544: 309, 536: 301, 548: 329}[W]
                    ref = a if state != 'hot' else first
                    keep = np.where((ref != 0) & (ref != 41), ref, 0)
                    keep[:, :cut] = 0
                    x2 = cut - 6
                if kind == 'engage':
                    cut, base, under, x2 = 160, 37, (40, 3), 150
                segs.append(dict(text=left, px=px, base=base, align=al, x=5, x2=x2, hot=hot, under=under))
                if right:
                    segs.append(dict(text=right, px=px, base=base, align='right', x=5, x2=x2))
            big = text_mask((W, H), segs)
            if kind == 'title':
                big[(H - 6) * SS:(H - 3) * SS, 2 * SS:(W - 5) * SS] = 255
            out = paint(big, state, keep=keep)
            if kind == 'engage':
                out[:, 160:] = a[:, 160:]
            write_pcx(ROOT / 'build/images' / REL / (name + '.PCX'), src, out)
            n += 1
    return n


def main():
    lines = (ROOT / 'data/images_menu.tsv').read_text('utf-8').splitlines()
    with ProcessPoolExecutor(6) as ex:
        print('菜单字图', sum(ex.map(draw, lines, chunksize=4)))


if __name__ == '__main__':
    main()
