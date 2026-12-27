"""重绘关卡里的招牌、拱门、通缉海报和名次绶带。
python tools/draw_sign.py mask，然后对 build/plates_sign 运行 lama.py，再 python tools/draw_sign.py draw。"""
import sys
mode = sys.argv.pop(1)
from screens import *
from pcx import read_pid, write_pid

PLATE = ROOT / 'build/plates_sign'
SERIF, HAND, PIXEL = 'NotoSerifSC-VF.ttf', 'LXGWMarkerGothic-Regular.ttf', 'fusion-pixel-12px-monospaced-zh_hans.ttf'
BRUSH = 'MaShanZheng-Regular.ttf'


def seg(text, px, base, x, x2, font=SERIF, bold=.4, track=0):
    return dict(text=text, px=px, base=base, x=x, x2=x2, font=font, wght=900 if 'VF' in font else None, bold=bold, track=track)


ARCH = [(20, 50), (45, 47), (62, 43), (80, 44), (84, 49), (97, 51), (99, 66), (116, 70), (122, 80), (135, 84), (136, 143), (120, 137), (100, 114), (84, 99), (62, 97), (40, 101), (22, 107)]
TOWN = [(48, 22), (138, 50), (138, 94), (48, 68)]


def box(*b):
    x1, y1, x2, y2 = b
    return [(x1, y1), (x2, y1), (x2, y2), (x1, y2)]


# 名字: 关卡, 拼图（行 x 列）, 取字范围, 亮度门槛, 文字, 变形, 描边方式
SIGNS = {
    'lobo': (4, [['IMAGES/ENDSIGN1/001']], [box(66, 21, 148, 58)], 'green', [seg('狼港', 36, 53, 67, 151, track=8)], None, 'flat'),
    'port': (5, [['IMAGES/PORT1/001', 'IMAGES/PORT2/001']], [ARCH], 120, [seg('港口', 44, 0, 22, 127, 'NotoSansSC-VF.ttf', .3, 8)], 'arch', 'flat'),
    'town': (5, [['TILES/FRONT/162', 'TILES/FRONT/163', 'TILES/FRONT/164'], ['TILES/FRONT/165', 'TILES/FRONT/166', 'TILES/FRONT/167']], [TOWN], 40, [seg('小镇', 38, 0, 50, 134, track=4)], 'slope', 'gain'),
    'magistrate': (6, [['IMAGES/ENDSIGN/001']], [box(14, 40, 242, 97)], 46, [seg('治安官总部', 42, 84, 14, 242, track=4)], None, 'rim'),
    'seafood': (7, [['IMAGES/SIGN1/001']], [box(8, 8, 80, 66)], 9, [seg('海鲜', 37, 53, 6, 86, BRUSH, .5)], None, 'gain'),
    'bait': (7, [['IMAGES/SIGN2/001']], [box(9, 12, 150, 64)], 9, [seg('鲍勃鱼饵', 35, 51, 9, 151, BRUSH, .5)], None, 'gain'),
}
for lv, d in ((7, 'ENDSIGN'), (8, 'STARTSIGN')):
    for k in (1, 2, 3):
        SIGNS[f'yard{lv}{k}'] = (lv, [[f'IMAGES/{d}/FRAME00{k}']], [box(100, 32, 156, 51), box(50, 52, 210, 95)], 7,
                                 [seg('老字号', 17, 49, 95, 161, bold=.1, track=3), seg('造船厂', 41, 89, 50, 210, track=7)], None, 'rim')
for lv, a, b in ((5, 'WANTED1', 'WANTEDJACK2'), (6, 'WANTED1', 'WANTEDJACK')):
    SIGNS[f'claw{lv}'] = (lv, [[f'IMAGES/WANTED/{a}']], [box(6, 1, 60, 14), box(10, 18, 56, 34)], 74, [seg('通缉', 12, 13, 6, 59, PIXEL, 0, 12), seg('猫爪', 18, 34, 10, 55, SERIF, .15, 4)], None, None)
    SIGNS[f'jack{lv}'] = (lv, [[f'IMAGES/WANTED/{b}']], [box(6, 1, 60, 14), box(6, 17, 58, 29)], 74, [seg('通缉', 12, 13, 6, 59, PIXEL, 0, 12), seg('三花杰克', 12, 27, 4, 57, PIXEL, 0)], None, None)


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
    return np.isin(lab, [i for i in range(1, n) if st[i, 4] >= (3 if a.shape[1] < 70 else 14)]).astype(np.uint8), z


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


def draw(sign):
    lv, grid, zones, th, segs, warp, edge = SIGNS[sign]
    a, pal = load(sign)
    rgb = pal[a].astype(np.float32)
    m, _ = letters(sign, a, rgb)
    plate = np.load(PLATE / f'{sign}.out.npy')
    H, W = a.shape
    if sign == 'port':                       # 灰泥墙面平缓，用扩散填补，再加回墙面的细微起伏
        mk = np.load(PLATE / f'{sign}.in.npz')['mask']
        plate = cv2.inpaint(rgb.astype(np.uint8), mk, 6, cv2.INPAINT_TELEA).astype(np.float32)
        wall = rgb[105:175, 20:48]
        grain = np.tile(wall - cv2.GaussianBlur(wall, (0, 0), 4), (H // 70 + 1, W // 28 + 1, 1))[:H, :W]
        plate = np.where(mk[..., None] > 0, np.clip(plate + grain, 0, 255), rgb)
    if sign == 'magistrate':                 # 木纹是横的，沿每一行从字缝里补过去，再加回颗粒
        mk = cv2.dilate(m, np.ones((5, 5), np.uint8)) > 0
        plate = rgb.copy()
        rng = np.random.default_rng(3)
        for y in np.where(mk.any(1))[0]:
            ok = np.where(~mk[y] & (a[y] != 0))[0]; bad = np.where(mk[y])[0]
            line = np.stack([np.interp(bad, ok, rgb[y, ok, c]) for c in range(3)], 1)
            jit = rgb[y, rng.choice(ok, len(bad))]
            plate[y, bad] = line * .72 + cv2.blur(jit[None], (5, 1))[0] * .28
    segs = [dict(s) for s in segs]
    if warp:
        for s in segs: s['base'] = int(H / 2 + s['px'] * .38)
    big = text_mask((W, H), segs)
    if warp: big = bend(big, warp)
    cov = (big > 127).reshape(H, SS, W, SS).mean((1, 3)).astype(np.float32)
    out = plate.copy()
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
    elif edge:
        big_d = cv2.distanceTransform((big <= 127).astype(np.uint8), cv2.DIST_L2, 5) / SS
        ring = (big_d <= 1.4).reshape(H, SS, W, SS).mean((1, 3)).astype(np.float32)[..., None]
        c, p = np.percentile(rgb[old], 75, axis=0), np.median(plate[old], axis=0)
        lit = np.clip(plate * np.clip((c + 4) / (p + 4), .6, 3.5), 0, 255) if edge == 'gain' else np.broadcast_to(c, plate.shape)
        out = out * (1 - ring) + lit * ring
    face = rgb[m > 0]
    core = cv2.erode(m, np.ones((2, 2), np.uint8)) > 0
    ink = np.median(rgb[core] if core.sum() > 30 else face, axis=0)
    if edge is None: ink = np.percentile(face, 25, axis=0); cov = np.clip(cov * 1.2, 0, 1)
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
    old = cv2.dilate(m, np.ones((5, 5), np.uint8)) & (z | cv2.dilate(m, np.ones((3, 3), np.uint8)))
    new = a.copy()
    for y in np.where(old.any(1))[0]:
        xs = np.where(old[y])[0]
        row = a[y, xs[0]:xs[-1] + 1]; keep = row[(old[y, xs[0]:xs[-1] + 1] == 0) & np.isin(row, board)]
        side = np.r_[keep, a[y, max(0, xs[0] - 6):xs[0]]]
        side = side[np.isin(side, board)]
        new[y, xs] = np.bincount(side, minlength=256).argmax() if len(side) else board[0]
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
    PLATE.mkdir(parents=True, exist_ok=True)
    if mode == 'mask':
        for s in SIGNS:
            a, pal = load(s); rgb = pal[a].astype(np.float32)
            m, z = letters(s, a, rgb)
            if a.shape[1] < 70:                      # 小海报逐笔补；大招牌整块重补，免得留下字缝
                mk = cv2.dilate(m, np.ones((3, 3), np.uint8))
            elif s in ('port', 'magistrate', 'lobo', 'bait', 'seafood'):
                r = 9 if s == 'port' else 7
                mk = cv2.dilate(m, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (r, r)))
            else:
                mk = z
            mk &= (a != 0).astype(np.uint8)
            if s == 'port': mk |= z & (a == 0).astype(np.uint8)     # 两块拼图之间有一列透明
            src = rgb.copy()
            if (a == 0).any(): src = cv2.inpaint(rgb.astype(np.uint8), (a == 0).astype(np.uint8), 2, cv2.INPAINT_TELEA).astype(np.float32)
            f = PLATE / f'{s}.in.npz'
            if f.exists() and (np.load(f)['mask'] == mk).all() and (np.load(f)['rgb'] == src).all(): continue
            np.savez(f, rgb=src, mask=mk)
    else:
        for s in SIGNS: harbour() if s == 'lobo' else draw(s)
        ribbons()
        print('招牌', len(SIGNS), '绶带 4')
