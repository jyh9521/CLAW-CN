"""重绘首领横幅、完美无缺、宝物结算的标签。"""
import sys
from concurrent.futures import ProcessPoolExecutor
from gold import *
from pcx import read_pid, read_pcx, write_pid

GAME = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'CLAW-1.4.5.4-Complete-Pack'
OUT = ROOT / 'build/images'
BOSS = {2: '勒劳克斯', 4: '凯瑟琳', 6: '沃尔文顿', 8: '加布里埃尔', 10: '马罗', 12: '阿奎提斯', 13: '红尾', 14: '奥马尔'}


def boss(n):
    rel = f'Assets/LEVEL{n}/IMAGES/BOSSNAME/BOSSNAME1.PID'
    pal = np.frombuffer((GAME / f'Assets/LEVEL{n}/PALETTES/MAIN.PAL').read_bytes()[:768], np.uint8).reshape(256, 3)
    a, _ = read_pid(GAME / rel)
    y = luma(pal)
    black = int(np.bincount(a[(a != 0) & (y[a] < 12)], minlength=256).argmax())
    ref = a[(a != 0) & (y[a] >= 12)]
    name = BOSS[n]
    H, W = a.shape
    W = max(W, len(name) * 60 + 12 + 3 & ~3)
    f = dict(font='ZCOOLXiaoWei-Regular.ttf', wght=None, bold=1.0)
    big = text_mask((W, H), [dict(f, text='击败', px=62, base=57, x=2, x2=W - 3, track=10),
                             dict(f, text=name, px=62, base=min(H, 134) - 13, x=2, x2=W - 3, track=2 if len(name) > 3 else 10)])
    ink = like(wobble(big, .55, 2.2, n), ref, pal, bevel=4.0, rough=.10, seed=n)
    write_pid(OUT / rel, GAME / rel, outline(ink, black))


def booty():
    base = GAME / 'Assets/STATES/BOOTY'
    pal = read_pcx(base / 'SCREENS/001MAP.PCX')[1]
    y = luma(pal)
    for f in sorted((base / 'IMAGES').glob('PERFECT*/*.PID')):
        a, _ = read_pid(f)
        H, W = a.shape
        cut = 374 if W > 400 else W
        L = a[:, :cut]
        black = int(np.bincount(L[(L != 0) & (y[L] < 12)], minlength=256).argmax())
        rgb = pal[L].astype(int)
        ref = L[(L != 0) & (y[L] >= 12) & (rgb[..., 1] > rgb[..., 0] * .7)]     # 原图里有几列杂红点，不取
        big = text_mask((W, H), [dict(text='完美无缺', px=54, base=48, x=2, x2=cut - 6, track=36, bold=.4)])
        ink = like(big, ref, pal, bevel=4.5)
        out = finish(ink, 'normal', None, black, shadow=(3, 3))
        out[:, cut:] = a[:, cut:]
        r = f.relative_to(GAME)
        write_pid(OUT / r, f, out)
    for n, t, px in (('GAME4', '总计', 22), ('LEVEL5', '本关', 22), ('OF1', '/', 22)):
        f = base / f'IMAGES/SYMBOLS/{n}.PID'
        a, _ = read_pid(f)
        black = int(np.bincount(a[(a != 0) & (y[a] < 12)], minlength=256).argmax())
        ref = a[(a != 0) & (y[a] >= 12)]
        H, W = a.shape
        big = text_mask((W, H), [dict(text=t, px=px, base=19 if t != '/' else 17, x=1, x2=W - 3, track=6)])
        write_pid(OUT / f.relative_to(GAME), f, finish(like(big, ref, pal), 'normal', None, black))


def main():
    with ProcessPoolExecutor(6) as ex:
        list(ex.map(boss, BOSS))
    booty()
    print('横幅', len(BOSS), '结算', 11)


if __name__ == '__main__':
    main()
