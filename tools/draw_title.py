"""重绘标题画面、主菜单和帮助页的标题字，以及帮助页、ENGAGE 页文字。"""
from logo import *
from screens import *
import lama

from draw_map import LABELS, hole_of, ink_mask, tail, write, zone

# 护符和它上面的一小段链子留下，挂在“猫”字下面；其余银字、花饰、链子全部去掉
AMULET = [(100, 266), (121, 266), (121, 288), (139, 294), (151, 308), (152, 326), (143, 342), (127, 349), (110, 346), (99, 332), (96, 315), (101, 300), (112, 290), (104, 284)]


# 花饰最细的几段带金边，按颜色认不出来，照走向描
THIN = [[(541, 252), (546, 275), (545, 292), (538, 312), (520, 325), (498, 328)], [(296, 352), (304, 366), (320, 376), (345, 382), (370, 380), (390, 370), (404, 354)],
        [(470, 102), (478, 94), (492, 88), (508, 88)], [(225, 345), (262, 342), (300, 320), (345, 296), (378, 280)], [(290, 350), (330, 333), (360, 320)]]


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
    for l in THIN: cv2.polylines(m, [np.array([(x, y + dy) for x, y in l], np.int32)], False, 1, 7)
    s = np.zeros_like(m)
    for t in range(11):                      # 投影往右下拖得很长，要一起去掉，不然补出来会留下字影
        s |= np.roll(np.roll(m, round(t * 1.2), 0), round(t * 1.6), 1)
    hole = blob(s, 7) | blob(m, 9)
    r, g, b = (rgb[..., i] for i in range(3))
    chain = ((r > 200) & (g > 130) & (b < 150)).astype(np.uint8) & poly(m.shape, [(118, 228 + dy), (170, 226 + dy), (172, 140 + dy), (262, 140 + dy), (262, 246 + dy), (118, 246 + dy)])
    hole |= blob(chain & (cv2.blur(fine(rgb), (3, 3)) != 0), 3) & poly(m.shape, [(118, 226 + dy), (185, 226 + dy), (170, 150 + dy), (262, 148 + dy), (262, 172 + dy), (222, 246 + dy), (118, 246 + dy)])
    for text, boxes, *_ in LABELS:           # 旧地图上露出来的英文地名和花饰线
        if text in ('盗贼森林', '九命护符'): continue
        for x1, y1, x2, y2 in boxes: hole[y1 + dy - 6:y2 + dy + 6, x1 - 8:x2 + 8] |= 2
        hole |= blob(tail(text)[:480, :640], 3) * 2
    keep = poly(m.shape, [(x, y + dy) for x, y in AMULET]) 
    keep[:290 + dy] &= blob(m, 1)[:290 + dy] == 0           # 链子后面的旧字母不留；护符中间的银色宝石要留
    n, lab, _, _ = cv2.connectedComponentsWithStats((hole == 0).astype(np.uint8), connectivity=4)      # 夹在花饰中间的碎片也一起补，免得深一块浅一块
    for i in range(1, n):
        if (lab == i).sum() < 1500: hole[lab == i] = 1
    return (hole > 0) & (keep == 0), keep


def even(plate, dy):
    """L、A、W 上沿的投影把底图压出一条横的明暗分界，从分界往下慢慢过渡掉。"""
    y = cv2.GaussianBlur((plate @ np.array((.299, .587, .114), np.float32)).astype(np.float32), (0, 0), 3)
    up, down = np.median(y[96 + dy:107 + dy], axis=0), np.median(y[122 + dy:140 + dy], axis=0)
    g = cv2.GaussianBlur(np.clip(cv2.blur(up / down, (1, 61)).reshape(1, -1), 1, 1.5), (0, 0), 14)
    x = np.arange(plate.shape[1]); yy = np.arange(plate.shape[0])[:, None] - dy
    side = np.interp(x, [235, 290, 470, 520], [0, 1, 1, 0])
    fall = np.interp(yy, [108, 122, 215], [0, 1, 0])
    return (plate * (1 + (g - 1) * side * fall)[..., None]).clip(0, 255)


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


# 左上角地图撕开的口子，含一圈焦边。原文 Thieves 的 s 和 Forest 的 F 就断在这里
TEAR = [(88, 8), (88, 17), (90, 20), (90, 25), (91, 30), (93, 35), (95, 39), (97, 42), (101, 45), (109, 49), (121, 50), (119, 45), (116, 42), (113, 40), (110, 38), (109, 36), (105, 36),
        (102, 35), (102, 33), (106, 31), (109, 29), (111, 26), (112, 22), (111, 17), (112, 8)]


def old_names(rgb, dy):
    """标题底下那张旧地图上还能认出来的字改中文。盗贼森林跨在口子两边，笔画到纸边为止。"""
    out = rgb
    for words, (x1, y1, x2, y2), px, base in (((('盗贼', 76), ('森林', 120)), (36, 18, 134, 44), 16, 41), ((('九命护符', 568),), (529, 432, 606, 466), 17, 456)):
        b = (x1, y1 + dy, x2, y2 + dy)
        torn = poly(rgb.shape[:2], [(x, y + dy) for x, y in TEAR]) > 0
        m = ink_mask(out, [b], '九命护符')
        m[torn] = 0
        ink = np.percentile(out[m > 0], 10, axis=0)
        out = lama.patch(out, hole_of(m, zone(m.shape, [b])) * ~torn)
        for text, cx in words:
            c = ink * .7
            if text == '森林': c = np.minimum(c, np.median(out[base + dy - px:base + dy, 108:128].reshape(-1, 3), axis=0) * .4)      # 这一角纸面是暗红的，墨要更深才看得清
            out = write(out, text, px, cx, base + dy, 2 if len(words) == 1 else 1, 0, c, worn=text == '九命护符')
        out = np.where(torn[..., None], rgb, out)
    return out


def cov_at(cov, x, y, shape=(480, 640)):
    out = np.zeros(shape, np.float32)
    out[y:y + cov.shape[0], x:x + cov.shape[1]] = cov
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
    cov, c = title((480, 180), [dict(text='猫爪船长', px=166, base=152, bold=1.2, x=1, x2=665)], rgb, (70, 80, 552, 390), squeeze=.72, unit=13., bevel=3.2)
    scov, sc = title((264, 104), [dict(text='猫爪船长', px=92, base=86, bold=.7, x=1, x2=368)], menu, (195, 3, 460, 135), squeeze=.715, unit=10., bevel=1.9, depth=1.3, amp=.3)
    for s in ('ATTRACT', 'RACING'):
        rgb = load(rel.format(s))[2]
        dy = -2 if s == 'RACING' else 0
        hole, keep = title_mask(rgb, dy)
        plate = lama.inpaint(rgb, hole, 1)
        soft = cv2.GaussianBlur(hole.astype(np.float32), (0, 0), 1.2) * (blob(keep, 1) == 0)
        plate = plate * np.exp(map_lines(rgb, hole) * soft)[..., None]
        plate = old_names(even(plate, dy), dy)
        new = put(plate, cov, c, 74, 118 + dy, np.zeros_like(keep), (7, 7), 5)
        k = keep[..., None] * (cov_at(cov, 74, 118 + dy) < .05)[..., None]
        new = np.where(k > 0, plate, new)                          # 护符在投影上面，链子收进字底下
        spread(s, 'TITLE', new, VIEWS if s == 'ATTRACT' else VIEWS[:1])
    for v in VIEWS[1:]:                      # 宽屏的 RACING 标题与 ATTRACT 是同一张
        a = f'Assets/STATES/RACING/{v}/TITLE.PCX'; b = f'Assets/STATES/ATTRACT/{v}/TITLE.PCX'
        x, p, _ = load(a); y, q, _ = load(b)
        if (x != y).any() or (p != q).any(): raise RuntimeError(a + ' 与 ATTRACT 不同')
        write_pcx(OUT / a, GAME / a, read_pcx(OUT / b)[0], None)

    _, _, credits = load('Assets/STATES/CREDITS/SCREENS/CREDITS.PCX')
    def small(rgb, dx, dy):
        """小标题：整个 CLAW 和花饰都去掉，换回无字底图。"""
        gone = np.zeros(rgb.shape[:2], np.float32)
        gone[:142 + dy, 176 + dx:480 + dx] = 1                    # 无字底图与这里的底图是同一张
        d = np.abs(rgb - credits).max(2) * gone
        gone = blob(d > 6, 4).astype(np.float32)
        soft = cv2.GaussianBlur(gone, (0, 0), 1.5)[..., None]
        out = rgb * (1 - soft) + credits * soft
        return put(out, scov, sc, 188 + dx, 14 + dy, np.zeros(rgb.shape[:2], np.uint8), (4, 4), 2.6), soft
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
