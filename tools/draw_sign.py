"""重绘关卡里的招牌、拱门、通缉海报和名次绶带。底图用 lama.py 里的模型补。"""
from screens import *
import lama
from pcx import read_pid, write_pid

SERIF, HAND, PIXEL = 'NotoSerifSC-VF.ttf', 'LXGWMarkerGothic-Regular.ttf', 'fusion-pixel-12px-monospaced-zh_hans.ttf'
BRUSH = 'MaShanZheng-Regular.ttf'


def seg(text, px, base, x, x2, font=SERIF, bold=.4, track=0, wght=900):
    return dict(text=text, px=px, base=base, x=x, x2=x2, font=font, wght=wght if 'VF' in font else None, bold=bold, track=track)


ARCH = [(20, 50), (45, 47), (62, 43), (80, 44), (84, 49), (97, 51), (99, 66), (116, 70), (122, 80), (135, 84), (136, 143), (120, 137), (100, 114), (84, 99), (62, 97), (40, 101), (22, 107)]
TOWN = [(48, 22), (138, 50), (138, 94), (48, 68)]


def box(*b):
    x1, y1, x2, y2 = b
    return [(x1, y1), (x2, y1), (x2, y2), (x1, y2)]


# 名字: 关卡, 拼图（行 x 列）, 取字范围, 亮度门槛, 文字, 变形, 描边方式
SIGNS = {
    'lobo': (4, [['IMAGES/ENDSIGN1/001']], [box(66, 21, 148, 58)], 'green', [seg('狼港', 36, 53, 67, 151, track=8)], None, 'flat'),
    'port': (5, [['IMAGES/PORT1/001', 'IMAGES/PORT2/001']], [ARCH], 120, [seg('港口', 48, 0, 20, 130, 'NotoSansSC-VF.ttf', .5, 6)], 'arch', 'flat'),
    'town': (5, [['TILES/FRONT/162', 'TILES/FRONT/163', 'TILES/FRONT/164'], ['TILES/FRONT/165', 'TILES/FRONT/166', 'TILES/FRONT/167']], [TOWN], 40, [seg('小镇', 42, 0, 48, 137, track=2, bold=.6)], 'slope', 'gain'),
    'magistrate': (6, [['IMAGES/ENDSIGN/001']], [box(14, 40, 242, 97)], 46, [seg('治安官总部', 42, 84, 14, 242, track=4)], None, 'rim'),
    'seafood': (7, [['IMAGES/SIGN1/001']], [box(8, 8, 80, 66)], 9, [seg('海鲜', 42, 54, 2, 90, HAND, 0, 1)], None, 'halo'),
    'bait': (7, [['IMAGES/SIGN2/001']], [box(9, 12, 150, 64)], 9, [seg('鲍勃鱼饵', 36, 51, 8, 152, HAND, 0, 0)], None, 'halo'),
}
for lv, d in ((7, 'ENDSIGN'), (8, 'STARTSIGN')):
    for k in (1, 2, 3):
        SIGNS[f'yard{lv}{k}'] = (lv, [[f'IMAGES/{d}/FRAME00{k}']], [box(100, 32, 156, 51), box(50, 52, 210, 95)], 7,
                                 [seg('老字号', 18, 49, 90, 168, bold=.2, track=4), seg('造船厂', 46, 91, 48, 212, track=8, bold=.8)], None, 'halo')
for lv, a, b in ((5, 'WANTED1', 'WANTEDJACK2'), (6, 'WANTED1', 'WANTEDJACK')):
    SIGNS[f'claw{lv}'] = (lv, [[f'IMAGES/WANTED/{a}']], [box(6, 1, 60, 14), box(10, 18, 56, 34)], 74, [seg('猫爪', 16, 30, 8, 57, SERIF, 0, 8, 700)], None, None)
    SIGNS[f'jack{lv}'] = (lv, [[f'IMAGES/WANTED/{b}']], [box(6, 1, 60, 14), box(6, 17, 58, 29)], 74, [seg('三花杰克', 12, 27, 4, 57, PIXEL, 0)], None, None)


# 海报上沿到木板缝只有 11 行，留出上下空隙后字高 8 行，没有这么小的字库，逐点描
WANTED = [(15, 4, '''
#..#######
.#...#.#..
...#######
##.#..#..#
.#.#######
.#.#..#..#
.#.#..#.##
#.########'''), (40, 4, '''
..#...####.
.#....#..#.
#.#.#######
.#....#..#.
#.#...####.
......#..#.
.##.#######
#........#.''')]


def load(sign):
    lv, grid = SIGNS[sign][:2]
    pal = np.frombuffer((GAME / f'Assets/LEVEL{lv}/PALETTES/MAIN.PAL').read_bytes()[:768], np.uint8).reshape(256, 3)
    rows = [[read_pid(GAME / f'Assets/LEVEL{lv}/{f}.PID')[0] for f in r] for r in grid]
    if sign == 'port': rows = [[a[:180] for a in rows[0]]]
    return np.vstack([np.hstack(r) for r in rows]), pal


def letters(sign, a, rgb):
    _, _, zones, th = SIGNS[sign][:4]
    z = np.zeros(a.shape, np.uint8)
    for p in zones: cv2.fillPoly(z, [np.array(p, np.int32)], 1)
    m = rgb[..., 1] > 26 if th == 'green' else (rgb @ np.array((.299, .587, .114))) < th
    m = (m & (z > 0) & (a != 0)).astype(np.uint8)
    n, lab, st, _ = cv2.connectedComponentsWithStats(m, connectivity=8)
    return np.isin(lab, [i for i in range(1, n) if st[i, 4] >= (3 if a.shape[1] < 70 or sign.startswith('yard') else 14)]).astype(np.uint8), z


def bend(big, kind):
    """拱门沿弧线、木牌沿斜面排字：逐列上下移动。base=0 的字画在画布中部。"""
    H, W = big.shape
    x = np.arange(W) / SS
    if kind == 'arch':
        mid = np.interp(x, [24, 31, 50, 71, 90, 108, 123, 131], [80, 76, 71, 69.5, 75, 89, 104, 112])
    else:
        mid = 45 + .29 * (x - 50)
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    return cv2.remap(big, xx, yy - ((mid - H / SS / 2) * SS)[None].astype(np.float32), cv2.INTER_LINEAR)


def rows_only(new, hole, rgb, sigma, grain, seed=3):
    """木纹是横的：把补出来的部分沿行抹平，再从同一行的真木头上取颗粒。"""
    k = (hole > 0).astype(np.float32)
    out = new.copy()
    soft = cv2.GaussianBlur(new, (0, 0), sigmaX=sigma, sigmaY=.01)
    low = cv2.GaussianBlur(rgb * (1 - k[..., None]), (0, 0), sigmaX=6, sigmaY=.01) / (cv2.GaussianBlur(1 - k, (0, 0), sigmaX=6, sigmaY=.01)[..., None] + 1e-3)
    rng = np.random.default_rng(seed)
    for y in np.where(hole.any(1))[0]:
        bad, ok = np.where(hole[y])[0], np.where((hole[y] == 0) & (rgb[y].sum(1) > 0))[0]
        out[y, bad] = soft[y, bad]
        if grain and len(ok):
            out[y, bad] += (rgb[y, ok] - low[y, ok]).clip(-30, 30)[(rng.integers(len(ok)) + np.arange(len(bad))) % len(ok)] * grain
    return out.clip(0, 255)


def plate(sign, a, rgb, m, z):
    """去掉原字后的底图。"""
    lum = rgb @ np.array((.299, .587, .114), np.float32)
    solid = a != 0
    if sign == 'magistrate':                 # 字极黑，右下有亮边；只在牌面范围里补，免得外面的空白渗进来
        zone = np.zeros(a.shape, np.uint8); zone[40:97, 8:246] = 1
        k = ((lum < 14) & (zone > 0) & solid).astype(np.uint8)
        n, lab, st, _ = cv2.connectedComponentsWithStats(k, connectivity=8)
        k = np.isin(lab, [i for i in range(1, n) if st[i, 4] >= 30]).astype(np.uint8)
        hole = cv2.dilate(np.pad(k, ((1, 0), (1, 0)))[:-1, :-1], np.ones((3, 3), np.uint8)) | cv2.dilate(k, np.ones((3, 3), np.uint8))
        hole &= zone
        q = np.s_[36:97, 4:250]
        out = rgb.copy(); out[q] = lama.inpaint(rgb[q], hole[q])
        out[q] = rows_only(out[q], hole[q], rgb[q], 7, .8)
        return out
    src = cv2.inpaint(rgb.astype(np.uint8), (~solid).astype(np.uint8), 2, cv2.INPAINT_TELEA).astype(np.float32) if (~solid).any() else rgb
    r = 3 if a.shape[1] < 70 else 7
    if r == 3: m = m | ((lum < 92) & (z > 0) & solid & (cv2.dilate(m, np.ones((3, 3), np.uint8)) > 0)).astype(np.uint8)     # 字边发虚的一圈
    if r == 3:                               # 通缉两个字小，旧字的虚边遮不住，多清一圈
        t = cv2.dilate(m, np.ones((3, 3), np.uint8)); t[13:] = 0
        m = m | (t & (lum < 118) & solid).astype(np.uint8)
    hole = cv2.dilate(m, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (r, r)))
    if sign == 'port': hole |= z & (~solid).astype(np.uint8)            # 两块拼图之间有一列透明
    out = lama.inpaint(src, hole)
    if r == 3:                               # 顶上一条木板里剩下的暗点都是旧字的边，用旁边的木色盖掉
        spot = ((out @ np.array((.299, .587, .114), np.float32)) < 106).astype(np.uint8) & solid
        spot[:2] = 0; spot[12:] = 0; spot[:, :12] = 0; spot[:, 60:] = 0
        out = cv2.inpaint(out.clip(0, 255).astype(np.uint8), spot, 2, cv2.INPAINT_TELEA).astype(np.float32)
    out[~solid] = rgb[~solid]
    return out


def draw(sign):
    lv, grid, zones, th, segs, warp, edge = SIGNS[sign]
    a, pal = load(sign)
    rgb = pal[a].astype(np.float32)
    m, z = letters(sign, a, rgb)
    base = plate(sign, a, rgb, m, z)
    H, W = a.shape
    segs = [dict(s) for s in segs]
    if warp:
        for s in segs: s['base'] = int(H / 2 + s['px'] * .38)
    big = text_mask((W, H + 8), [dict(s, base=s['base'] + 8) for s in segs])[8 * SS:]      # 上面多留 8 行，免得字顶被截
    if warp: big = bend(big, warp)
    cov = (big > 127).reshape(H, SS, W, SS).mean((1, 3)).astype(np.float32)
    if edge is None:
        for x, y, g in WANTED:
            for i, r in enumerate(g.split()):
                for j, c in enumerate(r): cov[y + i, x + j] = c == '#'
    out = base.copy()
    d0 = cv2.distanceTransform((m == 0).astype(np.uint8), cv2.DIST_L2, 5)
    old = (d0 > .5) & (d0 <= 1.5) & (a != 0)
    if edge == 'rim':                        # 右边和下边一道亮线，颜色取自附近原字的亮边
        lum = rgb @ np.array((.299, .587, .114), np.float32)
        hot = (old & (lum > np.percentile(lum[old], 78))).astype(np.float32)
        near = cv2.GaussianBlur(rgb * hot[..., None], (0, 0), 7) / (cv2.GaussianBlur(hot, (0, 0), 7)[..., None] + 1e-6)
        ink_ = cov > .5; ring = np.zeros_like(ink_)
        ring[1:, 1:] = ink_[:-1, :-1]; ring[1:] |= ink_[:-1]; ring[:, 1:] |= ink_[:, :-1]
        ring = (ring & ~ink_)[..., None]
        cov = np.where(ink_, 1, 0).astype(np.float32)
        out = np.where(ring, near, out)
    elif edge == 'halo':                     # 暗牌上的字外面有一圈浅边，颜色和宽窄照原字量
        rings = [(a != 0) & (d0 > k - .5) & (d0 <= k + .5) & (cv2.boxFilter(z, -1, (1, 1)) > 0) for k in (1, 2, 3)]
        lum = lambda v: v @ np.array((.299, .587, .114), np.float32)
        gain = [max(0., float(lum(rgb[k]).mean() - np.median(lum(base[k])))) for k in rings]
        tone = rgb[rings[1]]; tone = tone[lum(tone) >= np.percentile(lum(tone), 70)].mean(0)
        big_d = cv2.distanceTransform((big <= 127).astype(np.uint8), cv2.DIST_L2, 5) / SS
        dist = big_d.reshape(H, SS, W, SS).mean((1, 3))
        w = np.interp(dist, [0, .6, 1.4, 2.2, 3.2], [0, 1, .9, .45, 0] if sign in ('seafood', 'bait') else [0, .75, .75, .4, 0]).astype(np.float32)[..., None] * (cov[..., None] < .5)
        out = out * (1 - w) + np.maximum(out, tone) * w
    elif edge:
        big_d = cv2.distanceTransform((big <= 127).astype(np.uint8), cv2.DIST_L2, 5) / SS
        ring = (big_d <= 1.4).reshape(H, SS, W, SS).mean((1, 3)).astype(np.float32)[..., None]
        c, p = np.percentile(rgb[old], 75, axis=0), np.median(base[old], axis=0)
        lit = np.clip(base * np.clip((c + 4) / (p + 4), .6, 3.5), 0, 255) if edge == 'gain' else np.broadcast_to(c, base.shape)
        out = out * (1 - ring) + lit * ring
    face = rgb[m > 0]
    core = cv2.erode(m, np.ones((2, 2), np.uint8)) > 0
    ink = np.median(rgb[core] if core.sum() > 30 else face, axis=0)
    if edge is None: ink = np.percentile(face, 25, axis=0); cov = np.clip(cov * 1.2, 0, 1)
    if edge and core.sum() > 200:            # 字面的斑驳：原字有多少深浅，新字就有多少
        pool = rgb[core & (rgb @ np.array((.299, .587, .114), np.float32) < 14)] if sign == 'magistrate' else rgb[core]
        pool = pool[np.argsort(pool @ np.array((.299, .587, .114), np.float32), kind='stable')][:int(len(pool) * .8)]      # 最亮的两成是字边，不算字面
        n = cv2.GaussianBlur(np.random.default_rng(7).standard_normal(a.shape), (0, 0), 2.2)
        rank = np.argsort(np.argsort(n.ravel())).reshape(a.shape) / n.size
        ink = pool[(rank * len(pool)).astype(int)]
    out = out * (1 - cov[..., None]) + ink * cov[..., None]
    out[a == 0] = rgb[a == 0]
    ch = (np.abs(out - rgb).max(2) > 1) & (a != 0)
    new = a.copy()
    new[ch] = nearest(out[ch], np.vstack([[[9999, 9999, 9999]], pal[1:]]))
    y = 0
    for r in grid:
        x = 0
        for f in r:
            rel = f'Assets/LEVEL{lv}/{f}.PID'
            full = read_pid(GAME / rel)[0].copy()
            h = min(full.shape[0], new.shape[0] - y)
            part = new[y:y + h, x:x + full.shape[1]]
            if (part != full[:h]).any():
                full[:h] = part
                write_pid(OUT / rel, GAME / rel, full)
            x += full.shape[1]
        y += h
    return sign


def harbour():
    """第 4 关的木牌：板面按行补平，字右侧有黄绿亮边，下侧有黑边，字面带木纹浅斑。"""
    a, pal = load('lobo')
    rgb = pal[a].astype(np.float32)
    m, z = letters('lobo', a, rgb)
    solid = np.vstack([[[9999, 9999, 9999]], pal[1:]])      # 0 号色是透明
    near = lambda c: int(nearest(np.array([[c]], np.float32), solid)[0, 0])
    face, spot, soft, lime, black = map(near, ((144, 64, 13), (158, 97, 32), (154, 83, 22), (143, 147, 28), (0, 0, 0)))
    board = [near((99, 1, 24)), near((94, 27, 12))]
    zone = np.zeros(a.shape, np.uint8); zone[21:59, 66:151] = 1
    wood = (rgb[..., 1] < 30) & (rgb[..., 0] > 60)
    hole = (~wood & (zone > 0)).astype(np.uint8)
    q = np.s_[21:61, 64:150]                                # 避开上面的箭头，否则会照着再画一支
    base = rgb.copy(); base[q] = lama.inpaint(rgb[q], hole[q], 1.5)
    base[q] = rows_only(base[q], hole[q], rgb[q], 5, 0)
    new = a.copy()
    k = hole > 0
    new[k] = np.array(board, np.uint8)[nearest(base[k], pal[board])]     # 板面原本只有这两种颜色
    segs = [dict(s) for s in SIGNS['lobo'][4]]
    big = text_mask((a.shape[1], a.shape[0]), segs)
    ink = (big > 127).reshape(a.shape[0], SS, a.shape[1], SS).mean((1, 3)) > .5
    down = np.zeros_like(ink); down[1:] = ink[:-1]
    right = np.zeros_like(ink); right[:, 1:] = ink[:, :-1]
    new[down & ~ink] = black
    new[right & ~ink] = lime
    n = cv2.GaussianBlur(np.random.default_rng(4).standard_normal(a.shape), (0, 0), 1.6)
    n /= n.std()
    new[ink] = face
    new[ink & (n > .9)] = soft
    new[ink & (n > 1.35)] = spot
    top = ink.copy(); top[1:] &= ~ink[:-1]
    new[top] = soft
    rel = 'Assets/LEVEL4/IMAGES/ENDSIGN1/001.PID'
    write_pid(OUT / rel, GAME / rel, new)


def ribbons():
    """名次绶带：数字居中，去掉 ST、ND、RD、TH。"""
    pal = np.frombuffer((GAME / 'Assets/LEVEL1/PALETTES/MAIN.PAL').read_bytes()[:768], np.uint8).reshape(256, 3)
    for n in (1, 2, 3, 4):
        rel = f'Assets/GAME/IMAGES/RIBBONS/{n}.PID'
        a, _ = read_pid(GAME / rel)
        top = a[:18]; white = (pal[top].min(2) > 150) & (top != 0)
        back = np.bincount(top[(top != 0) & ~white], minlength=256).argmax()
        lab_n, lab, st, _ = cv2.connectedComponentsWithStats(white.astype(np.uint8), connectivity=8)
        k = max(range(1, lab_n), key=lambda i: st[i, 3] * 100 + st[i, 4])
        x, y, w, h = st[k, :4]
        dig = (lab == k)[y:y + h, x:x + w]; val = top[y:y + h, x:x + w]
        out = a.copy(); out[:18][white] = back
        nx = (a.shape[1] - w) // 2
        out[y:y + h, nx:nx + w][dig] = val[dig]
        write_pid(OUT / rel, GAME / rel, out)


if __name__ == '__main__':
    for s in SIGNS: harbour() if s == 'lobo' else draw(s)
    ribbons()
    print('招牌', len(SIGNS), '绶带 4')
