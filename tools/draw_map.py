"""重绘藏宝图上的地名：补掉墨水字，再用同样的墨色写上中文。12 张地图各 5 种宽高比，另有 6 块飞入的碎片。"""
from concurrent.futures import ProcessPoolExecutor
from screens import *
import lama
from pcx import read_pid, write_pid

FONT = 'LXGWMarkerGothic-Regular.ttf'
# 文字, 取字范围（几个矩形；字下的花饰线是独立的装饰，留着不动）, 字号, 中心 x, 基线 y, 字距, 弧度（两端比中间低多少像素）
LABELS = [('盗贼森林', [(48, 21, 90, 32), (90, 15, 129, 32), (57, 32, 63, 39)], 19, 88, 33, 3, 0),
          ('拉罗卡', [(243, 61, 296, 79)], 19, 270, 78, 2, 0),
          ('狼港', [(58, 184, 98, 204), (98, 188, 170, 201), (108, 200, 118, 207), (143, 198, 183, 210)], 21, 113, 204, 7, 0),
          ('造船厂', [(221, 252, 239, 263), (240, 253, 252, 273), (252, 260, 292, 272), (252, 272, 263, 277)], 19, 261, 272, 2, 0),
          ('海盗湾', [(269, 331, 288, 349), (287, 337, 314, 350), (315, 333, 331, 349), (330, 339, 347, 348)], 19, 309, 348, 4, 0),
          ('海底洞穴', [(419, 228, 518, 244), (443, 243, 448, 250), (476, 243, 499, 247)], 20, 470, 243, 4, 0),
          ('九命护符', [(515, 440, 611, 472)], 21, 563, 463, 4, 0),
          ('虎岛', [(494, 168, 568, 192)], 17, 531, 187, 9, 1)]
# 字紧挨着边框，只在多边形里取墨迹
AREA = {'虎岛': [(495, 176), (503, 172), (512, 170), (545, 170), (554, 172), (566, 177), (565, 191), (550, 189), (540, 187), (528, 187), (514, 188), (503, 191), (500, 184)]}
FAINT = {'九命护符': 9}                       # 卷轴下半截的字很淡，用更低的门槛
PIECES = {1: '005MAP', 3: '009MAP', 5: '013MAP', 7: '017MAP', 9: '021MAP', 11: '022MAP'}


def zone(shape, boxes, text='', dx=0, dy=0):
    z = np.zeros(shape, np.uint8)
    if text in AREA:
        cv2.fillPoly(z, [np.array([(x - dx, y - dy) for x, y in AREA[text]], np.int32)], 1)
        return z
    for x1, y1, x2, y2 in boxes:
        z[max(0, y1 - dy):max(0, y2 - dy), max(0, x1 - dx):max(0, x2 - dx)] = 1
    return z


def ink_mask(rgb, boxes, text='', dx=0, dy=0):
    """范围内比周围纸面暗的细线。"""
    g = (rgb @ np.array((.299, .587, .114), np.float32)).astype(np.uint8)
    size = 15 if text in FAINT else 11
    torn = cv2.morphologyEx((g < 14).astype(np.uint8), cv2.MORPH_OPEN, np.ones((4, 4), np.uint8)) > 0
    bh = cv2.morphologyEx(g, cv2.MORPH_BLACKHAT, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (size, size)))
    m = (bh > FAINT.get(text, 18)) & (zone(g.shape, boxes, text, dx, dy) > 0)
    m[cv2.dilate(torn.astype(np.uint8), np.ones((3, 3), np.uint8)) > 0] = 0
    return m.astype(np.uint8)


def hole_of(m, z, text=''):
    """补图的洞：墨迹外扩一圈，盖住渗开的边，但不越出范围。"""
    return cv2.dilate(m, np.ones((3, 3) if text not in FAINT else (5, 5), np.uint8)) & z


def write(rgb, text, px, cx, base, track, arc, ink, face=FONT):
    """用墨色写字，略带渗墨。"""
    H, W = rgb.shape[:2]
    w = (px + track) * len(text) - track
    cov = np.zeros((H, W), np.float32)
    for i, ch in enumerate(text):
        x = cx - w / 2 + i * (px + track)
        u = (x + px / 2 - cx) / (w / 2)
        big = glyph(ch, px, face)
        gx, gy = int(round(x)), int(round(base + arc * abs(u) - px))
        h, ww = big.shape
        cov[gy:gy + h, gx:gx + ww] = np.maximum(cov[gy:gy + h, gx:gx + ww], big)
    a = np.clip(cov * 1.25, 0, 1)[..., None]
    return rgb * (1 - a) + ink * a


def glyph(ch, px, face=FONT):
    m, _ = layout(ch, px, face, None)
    m = embolden(m, .05)
    xs = np.where(m.max(0) > 127)[0]
    off = max(0, int((xs[0] + xs[-1]) / 2 - px * SS / 2))       # 字在格子里左右居中
    top = int(px * SS * .1) + SS
    m = np.pad(m[top:, off:], ((0, SS * 2), (0, SS * 2)))
    H, W = px + 4, px + 2
    m = m[:H * SS, :W * SS]
    return m.reshape(H, SS, W, SS).mean((1, 3)).astype(np.float32) / 255


def relabel(rgb, dx=0, dy=0, valid=None, template=None):
    """在 rgb 上换掉能看到的地名。dx、dy 是这块图在整张地图里的左上角。"""
    H, W = rgb.shape[:2]
    holes, todo = np.zeros((H, W), np.uint8), []
    for text, boxes, px, cx, base, track, arc in LABELS:
        x1, y1 = min(b[0] for b in boxes), min(b[1] for b in boxes); x2, y2 = max(b[2] for b in boxes), max(b[3] for b in boxes)
        b = (x1 - dx, y1 - dy, x2 - dx, y2 - dy)
        if b[0] < 0 or b[1] < 0 or b[2] > W or b[3] > H: continue
        s = np.s_[b[1]:b[3], b[0]:b[2]]
        if valid is not None and valid[s].mean() < .8: continue
        m = ink_mask(rgb, boxes, text, dx, dy)
        t = template[y1:y2, x1:x2].astype(np.float32)
        c = np.corrcoef(m[s].ravel(), t.ravel())[0, 1] if m[s].any() else 0
        if c < (.2 if text in FAINT else .45): continue
        h = hole_of(m, zone((H, W), boxes, text, dx, dy), text)
        if valid is not None: h &= valid.astype(np.uint8)
        holes |= h
        todo.append((text, h, np.percentile(rgb[s][m[s] > 0], 8, axis=0), (text, px, cx - dx, base - dy, track, arc)))
    out = rgb.copy()
    if valid is not None and todo:                       # 碎片外面是空的，先把边缘的颜色铺出去，免得黑边渗进来
        out = cv2.inpaint(rgb.astype(np.uint8), (~valid).astype(np.uint8), 2, cv2.INPAINT_TELEA).astype(np.float32)
    for _, h, _, _ in todo: out = lama.patch(out, h)
    for _, _, ink, a in todo: out = write(out, *a, ink)
    if valid is not None: out[~valid] = rgb[~valid]
    return out, [t[0] for t in todo]


def rgb_of(rel):
    a, p = read_pcx(GAME / rel)
    return a, p, p[a].astype(np.float32)


def tmpl():
    _, _, t = rgb_of('Assets/STATES/BOOTY/SCREENS/022MAP.PCX')
    m = np.zeros(t.shape[:2], np.uint8)
    for l in LABELS: m |= ink_mask(t, l[1], l[0])
    return m


def screen(name):
    _, _, old = rgb_of(f'Assets/STATES/BOOTY/SCREENS/{name}.PCX')
    new, done = relabel(old, template=tmpl())
    ys, xs = np.where(np.abs(new - old).max(2) > .8)
    for v in VIEWS:
        rel = f'Assets/STATES/BOOTY/{v}/{name}.PCX'
        a, p, img = rgb_of(rel)
        ox, oy = origin(v)
        best = min((float(np.abs(img[oy + 20:oy + 460, ox + d + 20:ox + d + 620] - old[20:460, 20:620]).mean()), d) for d in range(-8, 9) if ox + d >= 0 and ox + d + 640 <= a.shape[1])
        if best[0] > 5: raise RuntimeError(f'{rel} 与 4:3 画面对不上：{best}')
        out = a.copy(); out[ys + oy, xs + ox + best[1]] = nearest(new[ys, xs], p)
        write_pcx(OUT / rel, GAME / rel, out)
    return name, done


def piece(n):
    rel = f'Assets/STATES/BOOTY/IMAGES/MAPPIECE/LEVEL{n:03d}/FRAME001.PID'
    a, _ = read_pid(GAME / rel)
    _, pal, _ = rgb_of('Assets/STATES/BOOTY/SCREENS/021MAP.PCX')
    _, _, ref = rgb_of(f'Assets/STATES/BOOTY/SCREENS/{PIECES[n]}.PCX')
    rgb = pal[a].astype(np.float32)
    g = lambda x: (x @ np.array((.299, .587, .114), np.float32)).astype(np.float32)
    r = cv2.matchTemplate(g(ref), g(rgb), cv2.TM_CCORR_NORMED, mask=(a != 0).astype(np.float32))
    _, sc, _, (dx, dy) = cv2.minMaxLoc(r)
    new, done = relabel(rgb, dx, dy, a != 0, tmpl())
    ch = (np.abs(new - rgb).max(2) > .8) & (a != 0)
    out = a.copy(); q = nearest(new[ch], np.vstack([[[999, 999, 999]], pal[1:]]))
    out[ch] = q
    write_pid(OUT / rel, GAME / rel, out)
    return n, (dx, dy), round(sc, 3), done


def main():
    names = [f.stem for f in sorted((GAME / 'Assets/STATES/BOOTY/SCREENS').glob('*MAP.PCX'))]
    with ProcessPoolExecutor(4) as ex:
        a, b = ex.map(screen, names), ex.map(piece, PIECES)
        for r in list(a) + list(b): print(*r)


if __name__ == '__main__':
    main()
