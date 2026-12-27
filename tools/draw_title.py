"""重绘标题画面、主菜单和帮助页的标题字，以及帮助页、ENGAGE 页文字。
第一步 python tools/draw_title.py mask 产出待补背景；运行 lama.py 后再执行 python tools/draw_title.py draw。"""
import sys
mode = sys.argv.pop(1)
from logo import *
from screens import *

from draw_map import ink_mask, write

PLATE = ROOT / 'build/plates'
CUT = [(228, 108), (196, 127), (200, 175), (225, 242), (420, 243), (505, 243), (552, 235), (552, 80), (228, 80)]


def poly(shape, pts):
    m = np.zeros(shape, np.uint8)
    cv2.fillPoly(m, [np.array(pts, np.int32)], 1)
    return m


def load(rel):
    a, p = read_pcx(GAME / rel)
    return a, p, p[a].astype(np.float32)


def blob(m, r):
    return cv2.dilate(m.astype(np.uint8), cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2 * r + 1, 2 * r + 1)))


def title_mask(rgb):
    m = metal(rgb, (70, 80, 552, 390))
    cut = m & poly(m.shape, CUT)
    keep = m & ~cut
    s = np.zeros_like(cut); s[8:, 8:] = cut[:-8, :-8]
    mk = blob(cut, 9) | blob(s, 11)
    return (mk > 0) & (blob(keep, 2) == 0), keep


def old_names(rgb, dy):
    """标题底下那张旧地图上还能认出来的字：森林和护符改中文，被标题字盖住一半的 Lobo 抹掉。"""
    out = rgb
    for text, (x1, y1, x2, y2), px, cx, base in (('盗贼森林', (50, 24, 134, 42), 16, 91, 40), ('九命护符', (529, 432, 606, 466), 17, 568, 456), ('', (114, 190, 146, 208), 0, 0, 0)):
        b = (x1, y1 + dy, x2, y2 + dy)
        m = ink_mask(out, b, '九命护符')
        ink = np.percentile(out[m > 0], 10, axis=0)
        mm = cv2.dilate(m, np.ones((3, 3), np.uint8))
        out = cv2.inpaint(out.clip(0, 255).astype(np.uint8), mm, 4, cv2.INPAINT_TELEA).astype(np.float32)
        if text: out = write(out, text, px, cx, base + dy, 2, 0, ink)
    return out


def words():
    """两处标题共用的字面（大图尺寸）。"""
    f = PLATE / 'words.npz'                  # 拼纹理较慢，结果留着；改了 logo.py 要删掉它
    if f.exists():
        d = np.load(f); return d['cov'], d['c']
    _, _, rgb = load('Assets/STATES/ATTRACT/SCREENS/TITLE.PCX')
    cov, c = title((420, 116), [dict(text='猫爪船长', px=103, base=96, bold=.9, x=1, x2=418)], rgb, (70, 80, 552, 390))
    np.savez(f, cov=cov, c=c)
    return cov, c


def put(rgb, cov, c, x, y, keep, off, sigma, alpha=.85):
    """贴标题字：先压投影，再贴字，保留的花饰在上层。"""
    H, W = rgb.shape[:2]
    V = np.zeros((H, W), np.float32); C = np.zeros((H, W, 3), np.float32)
    h, w = cov.shape
    V[y:y + h, x:x + w] = cov; C[y:y + h, x:x + w] = c
    out = shadow(rgb, V > .5, off, sigma, alpha)
    k = blob(keep, 1)[..., None] > 0
    out = np.where(k, rgb, out)
    a = np.where(k[..., 0], 0, V)[..., None]
    return out * (1 - a) + C * a


def spread(state, name, new, views=VIEWS, dy=0, reach=8):
    """把 4:3 画面的改动搬到各宽高比画面，并量化回各自调色板。"""
    _, _, old = load(f'Assets/STATES/{state}/SCREENS/{name}.PCX')
    ch = np.abs(new - old).max(2) > .8
    ys, xs = np.where(ch)
    for v in views:
        rel = f'Assets/STATES/{state}/{v}/{name}.PCX'
        a, p, img = load(rel)
        ox, oy = origin(v)
        if v != 'SCREENS':
            best = None
            for ddx in range(-reach, reach + 1):
                e = np.abs(img[oy + 100:oy + 380, ox + ddx + 40:ox + ddx + 600] - old[100:380, 40:600]).mean()
                if best is None or e < best[0]: best = (e, ddx)
            if best[0] > 5: raise RuntimeError(f'{rel} 与 4:3 画面对不上：{best}')
            ox += best[1]
        out = a.copy()
        out[ys + oy, xs + ox] = nearest(new[ys, xs], p)
        write_pcx(OUT / rel, GAME / rel, out)


HELP = [('左方向键', '向左移动'), ('右方向键', '向右移动'), ('上方向键', '向上爬'), ('下方向键', '向下爬、蹲下'), ('空格键', '跳跃'),
        ('Ctrl', '近身攻击（剑、拳、脚）'), ('Ctrl+上方向键 或 Z', '拾起、投掷'), ('Alt', '远程攻击'), ('', '（手枪、魔法、炸药）'),
        ('Shift', '切换远程武器'), ('+', '扩大游戏画面'), ('-', '缩小游戏画面'), ('F1', '帮助')]


def pick(a, rgb, box, kind):
    x1, y1, x2, y2 = box
    s = rgb[y1:y2, x1:x2]; i = a[y1:y2, x1:x2]
    r, g, b = s[..., 0], s[..., 1], s[..., 2]
    k = (r - b > 60) & (g > r * .78) & (r > 110) if kind == 'gold' else (s.max(2) - s.min(2) < 26) & (r > 90)
    return i[k]


def main():
    PLATE.mkdir(parents=True, exist_ok=True)
    rel = 'Assets/STATES/{}/SCREENS/TITLE.PCX'
    if mode == 'mask':
        for s in ('ATTRACT', 'RACING'):
            _, _, rgb = load(rel.format(s))
            np.savez(PLATE / f'{s}.in.npz', rgb=rgb, mask=title_mask(rgb)[0].astype(np.uint8))
        return
    cov, c = words()
    k = 229 / 414
    scov, sc = (cv2.resize(x, None, fx=k, fy=k, interpolation=cv2.INTER_AREA) for x in (cov, c))
    for s in ('ATTRACT', 'RACING'):
        plate = np.load(PLATE / f'{s}.out.npy')
        _, keep = title_mask(load(rel.format(s))[2])
        dy = -2 if s == 'RACING' else 0
        plate = old_names(plate, dy)
        new = put(plate, cov, c, 131, 134 + dy, keep, (5, 5), 3.5)
        spread(s, 'TITLE', new, VIEWS if s == 'ATTRACT' else VIEWS[:1])
    for v in VIEWS[1:]:                      # 宽屏的 RACING 标题与 ATTRACT 是同一张
        a = f'Assets/STATES/RACING/{v}/TITLE.PCX'; b = f'Assets/STATES/ATTRACT/{v}/TITLE.PCX'
        x, p, _ = load(a); y, q, _ = load(b)
        if (x != y).any() or (p != q).any(): raise RuntimeError(a + ' 与 ATTRACT 不同')
        write_pcx(OUT / a, GAME / a, read_pcx(OUT / b)[0], None)

    _, _, credits = load('Assets/STATES/CREDITS/SCREENS/CREDITS.PCX')
    def small(rgb, dx, dy):
        """小标题：去掉 LAW，C 改成弧形花饰。"""
        m = metal(rgb, (195 + dx, 3 + dy, 460 + dx, 135 + dy))
        cut = poly(m.shape, [(x + dx, y + dy) for x, y in ((280, 18), (267, 27), (276, 60), (284, 90), (380, 90), (415, 89), (440, 89), (462, 84), (462, 0), (280, 0))])
        keep = m & ~cut
        gone = (cut > 0) & (blob(keep, 2) == 0)
        out = rgb.copy(); out[gone] = credits[gone]
        soft = cv2.GaussianBlur(gone.astype(np.float32), (0, 0), 1)[..., None]
        return put(out, scov, sc, 225 + dx, 30 + dy, keep, (3, 3), 2), soft
    _, _, menu = load('Assets/STATES/MENU/SCREENS/MENU.PCX')
    spread('MENU', 'MENU', small(menu, 0, 0)[0])

    a, pal, helpi = load('Assets/STATES/HELP/SCREENS/HELP.PCX')
    new, _ = small(helpi, 0, 0)
    H, W = a.shape
    txt = np.abs(helpi - credits).max(2) > 22
    txt[:140] = False
    txt = blob(txt, 2) > 0
    new[txt] = credits[txt]
    gold_, grey = pick(a, helpi, (20, 200, 243, 470), 'gold'), pick(a, helpi, (250, 200, 620, 470), 'grey')
    ink = np.zeros((H, W), np.uint8)
    stamp(ink, (100, 140, 540, 185), [dict(text='默认按键', px=33, base=169, x=110, x2=530, track=6, bold=.2)], pick(a, helpi, (140, 145, 520, 180), 'gold'), pal, rules=[(236, 175, 404, 177)])
    f = dict(px=18, wght=800, bold=.15)
    for i, (l, r) in enumerate(HELP):
        b = 219 + 20 * i
        if l: stamp(ink, (20, b - 20, 244, b + 7), [dict(f, text=l, base=b, x=22, x2=241, align='right')], gold_, pal, bevel=1.6)
        stamp(ink, (250, b - 20, 620, b + 7), [dict(f, text=r, base=b, x=254, x2=615, align='left')], grey, pal, bevel=1.6)
    face = ink > 0
    sh = np.zeros_like(face); sh[2:, 2:] = face[:-2, :-2]
    new[sh] = new[sh] * .12
    new[face] = pal[ink[face]]
    spread('HELP', 'HELP', new)

    a, pal, eng = load('Assets/STATES/SPLASH/SCREENS/ENGAGE.PCX')
    zones = ((20, 25, 620, 90), (20, 375, 620, 440))
    ref = pick(a, eng, zones[0], 'gold')
    lum = np.abs(eng - credits).max(2) > 22
    new = eng.copy(); ink = np.zeros((H, W), np.uint8)
    lines = (('通过 ENGAGE 联机游玩，请访问', 'http://www.gamesonline.com/claw.html'), ('通过 AOL 联机游玩，请登录 AOL', '并搜索关键词“ENGAGE”'))
    for (x1, y1, x2, y2), t in zip(zones, lines):
        z = np.zeros_like(lum); z[y1:y2, x1:x2] = lum[y1:y2, x1:x2]
        z = blob(z, 2) > 0; new[z] = credits[z]
        for j, s in enumerate(t):
            b = y1 + 27 + 30 * j
            stamp(ink, (x1, b - 26, x2, b + 9), [dict(text=s, px=24, base=b, x=x1 + 2, x2=x2 - 2, wght=800, bold=.15)], ref, pal, bevel=1.8)
    face = ink > 0
    sh = np.zeros_like(face); sh[2:, 2:] = face[:-2, :-2]
    new[sh] = new[sh] * .12
    new[face] = pal[ink[face]]
    spread('SPLASH', 'ENGAGE', new, VIEWS[:1])          # 宽屏的这一页是空白纸面
    print('标题 10 主菜单 5 帮助 5 ENGAGE 1')


if __name__ == '__main__':
    main()
