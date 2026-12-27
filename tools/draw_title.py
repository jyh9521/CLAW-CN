"""重绘标题画面、主菜单和帮助页的标题字，以及帮助页、ENGAGE 页文字。"""
from logo import *
from screens import *
import lama

from draw_map import hole_of, ink_mask, write, zone

# 大标题里要去掉的 L、A、W；左边整只 C 连同鸟头、下面的花饰都保留
CUT = [(243, 80), (560, 70), (560, 238), (505, 243), (420, 243), (300, 239), (225, 243), (225, 215), (243, 170)]
SMALL = [(293, 0), (464, 0), (464, 84), (440, 87), (400, 88), (370, 90), (330, 94), (300, 100), (282, 101), (282, 60), (290, 46), (290, 22)]


def poly(shape, pts):
    m = np.zeros(shape, np.uint8)
    cv2.fillPoly(m, [np.array(pts, np.int32)], 1)
    return m


def load(rel):
    a, p = read_pcx(GAME / rel)
    return a, p, p[a].astype(np.float32)


def blob(m, r):
    return cv2.dilate(m.astype(np.uint8), cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2 * r + 1, 2 * r + 1)))


def title_mask(rgb, dy=0):
    m = metal(rgb, (70, 80 + dy, 552, 390 + dy))
    cut = m & poly(m.shape, [(x, y + dy) for x, y in CUT])
    keep = m & ~cut
    s = np.zeros_like(cut)
    for t in range(11):                      # 投影往右下拖得很长，要一起去掉，不然补出来会留下字影
        s |= np.roll(np.roll(cut, round(t * 1.4), 0), round(t * 1.9), 1)
    hole = cv2.morphologyEx(blob(s, 8) | blob(cut, 11), cv2.MORPH_CLOSE, np.ones((31, 31), np.uint8))
    hole[:, :243] &= blob(cut, 7)[:, :243]
    return (hole > 0) & (blob(keep, 2) == 0), keep


def fine(rgb):
    """去掉大块明暗，只剩线条和纸纹。"""
    y = np.log((rgb @ np.array((.299, .587, .114), np.float32)).astype(np.float32) + 12)
    return y - cv2.GaussianBlur(y, (0, 0), 6)


def map_lines(rgb, hole):
    """标题底下的旧地图就是游戏里的藏宝图。逐块比对求出位置关系，把被大字挡住的山、河、海岸线取回来。"""
    _, _, src = load('Assets/STATES/BOOTY/SCREENS/022MAP.PCX')
    a, b = fine(rgb), fine(src)
    bad = blob(metal(rgb, (60, 70, 600, 400)), 12) | hole.astype(np.uint8)
    bad[430:] = bad[:20] = 1; bad[:, :20] = bad[:, 620:] = 1
    ok = (bad == 0).astype(np.float32)
    p, q, r = [], [], 24
    for y in range(r, 480 - r, 12):
        for x in range(r, 640 - r, 12):
            o = ok[y - r:y + r, x - r:x + r]
            if o.mean() < .7: continue
            ya, xa = max(0, y - r - 30), max(0, x - r - 30)
            _, c, _, (u, v) = cv2.minMaxLoc(np.nan_to_num(cv2.matchTemplate(b[ya:y + r + 30, xa:x + r + 30], a[y - r:y + r, x - r:x + r], cv2.TM_CCORR_NORMED, mask=o)))
            if c > .35: p.append((x, y)); q.append((xa + u + r, ya + v + r))
    M, inl = cv2.estimateAffine2D(np.float32(p), np.float32(q), ransacReprojThreshold=2.5)
    if inl.mean() < .8: raise RuntimeError(f'旧地图对不上：{int(inl.sum())}/{len(p)}')
    new = read_pcx(OUT / 'Assets/STATES/BOOTY/SCREENS/022MAP.PCX')            # 用已经换成中文地名的那张
    w = lambda i: cv2.warpAffine(i, M.astype(np.float32), (640, 480), flags=cv2.INTER_LINEAR | cv2.WARP_INVERSE_MAP)
    k = ok > 0; g = float((a[k] * w(b)[k]).sum() / (w(b)[k] ** 2).sum())
    return w(fine(new[1][new[0]].astype(np.float32))) * min(1, g)


def old_names(rgb, dy):
    """标题底下那张旧地图上还能认出来的字：森林和护符改中文，被标题字盖住一半的 Lobo 抹掉。"""
    out = rgb
    for text, (x1, y1, x2, y2), px, cx, base in (('盗贼森林', (50, 24, 134, 42), 17, 92, 41), ('九命护符', (529, 432, 606, 466), 17, 568, 456), ('', (114, 190, 146, 208), 0, 0, 0)):
        b = (x1, y1 + dy, x2, y2 + dy)
        m = ink_mask(out, [b], '九命护符')
        ink = np.percentile(out[m > 0], 10, axis=0)
        out = lama.patch(out, hole_of(m, zone(m.shape, [b])))
        if text: out = write(out, text, px, cx, base + dy, 2, 0, ink * .7, 'LXGWMarkerGothic-Regular.ttf')
    return out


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
    rel = 'Assets/STATES/{}/SCREENS/TITLE.PCX'
    rgb = load(rel.format('ATTRACT'))[2]
    menu = load('Assets/STATES/MENU/SCREENS/MENU.PCX')[2]
    cov, c = title((322, 130), [dict(text='猫爪船长', px=120, base=112, bold=.9, x=1, x2=435)], rgb, (70, 80, 552, 390), squeeze=.735)
    scov, sc = title((170, 72), [dict(text='猫爪船长', px=65, base=62, bold=.5, x=1, x2=225)], menu, (195, 3, 460, 135), squeeze=.745, unit=11., bevel=1.4, depth=1.2, amp=.25)
    for s in ('ATTRACT', 'RACING'):
        rgb = load(rel.format(s))[2]
        dy = -2 if s == 'RACING' else 0
        hole, keep = title_mask(rgb, dy)
        plate = lama.inpaint(rgb, hole, 1)
        soft = cv2.GaussianBlur(hole.astype(np.float32), (0, 0), 1.2) * (blob(keep, 1) == 0)
        plate = plate * np.exp(map_lines(rgb, hole) * soft)[..., None]
        plate = old_names(plate, dy)
        new = put(plate, cov, c, 246, 108 + dy, keep, (6, 6), 4.5)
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
        cut = poly(m.shape, [(x + dx, y + dy) for x, y in SMALL])
        keep = m & ~cut
        s = np.zeros_like(m)
        for t in range(9): s |= np.roll(np.roll(m & cut, t, 0), t, 1)            # 连同拖在右下的投影
        gone = cv2.morphologyEx(blob(s, 5), cv2.MORPH_CLOSE, np.ones((15, 15), np.uint8))
        soft = cv2.GaussianBlur(gone.astype(np.float32), (0, 0), 2)
        soft = np.where(blob(keep, 2) > 0, 0, np.maximum(soft, blob(m & cut, 5)) * cv2.GaussianBlur(cut.astype(np.float32), (0, 0), 1))[..., None]
        out = rgb * (1 - soft) + credits * soft
        return put(out, scov, sc, 290 + dx, 18 + dy, keep, (4, 4), 2.4), soft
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
