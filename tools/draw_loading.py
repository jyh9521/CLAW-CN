"""重绘 14 关的载入画面（5 种宽高比）。底图取自制作人员画面，它是同一张没有字的背景。"""
from concurrent.futures import ProcessPoolExecutor
from screens import *

NAMES = ['拉罗卡', '城垛', '小径', '幽暗森林', '小镇', '狼港', '码头', '造船厂', '海盗湾', '悬崖', '洞窟', '海底洞穴', '虎岛', '神庙']


def one(job):
    n, view = job
    rel = f'Assets/LEVEL{n}/{view}/LOADING.PCX'
    a, pal = read_pcx(GAME / rel)
    img = pal[a].astype(np.float32)
    b, bp = read_pcx(GAME / f'Assets/STATES/CREDITS/{view}/CREDITS.PCX')
    ox, oy = origin(view)
    err, dx, dy = register(img, bp[b].astype(np.float32), (ox + 60, oy + 350, ox + 600, oy + 460))
    plate = shift(bp[b].astype(np.float32), dx, dy)
    H, W = a.shape
    rects = [(230, 8, 420, 46), (0, 219, 640, 300), (215, 304, 425, 346)]
    if n == 2: rects.append((240, 170, 400, 222))
    if n == 6: rects.append((130, 178, 500, 222))
    if n == 12: rects.append((234, 148, 402, 222))
    diff = np.abs(img - plate).max(2)
    text = np.zeros((H, W), np.uint8)
    gold_ref = np.zeros((H, W), bool)
    for x1, y1, x2, y2 in rects:
        s = np.s_[oy + y1:oy + y2, ox + x1:ox + x2]
        text[s] = diff[s] > 26
        r, g, bl = img[s][..., 0], img[s][..., 1], img[s][..., 2]
        gold_ref[s] = (diff[s] > 26) & (g > r * .78) & (bl < g * .75) & (r > 60)
    text = cv2.morphologyEx(text, cv2.MORPH_OPEN, np.ones((2, 2), np.uint8))
    text = cv2.dilate(text, np.ones((9, 9), np.uint8)) > 0
    lim = np.zeros((H, W), bool)
    for x1, y1, x2, y2 in rects:
        lim[oy + y1:oy + y2, max(0, ox + x1 - 8):ox + x2 + 8] = True
    text &= lim
    clean = img.copy(); clean[text] = plate[text]
    cx = ox + 320
    f = dict(align='center', wght=800)
    ref = a[gold_ref]
    ink = np.zeros((H, W), np.uint8)
    for text_, px, base, half, bold, track, bevel in ((f'第 {n} 关', 29, 41, 200, .1, 2, 2.2), (NAMES[n - 1], 62, 278, 310, .2, 12, 3.2), ('载入中……', 29, 337, 200, .1, 2, 2.2)):
        stamp(ink, (cx - half, oy + base - px - 4, cx + half, oy + base + px // 3 + 2),
              [dict(f, text=text_, px=px, base=oy + base, x=cx - half, x2=cx + half, bold=bold, track=track)], ref, pal, bevel=bevel)
    face = ink > 0
    rgb = shadow(clean, face)
    changed = text | (np.abs(rgb - clean).max(2) > 1)
    out = a.copy()
    out[changed] = nearest(rgb[changed], pal)
    out[face] = ink[face]
    write_pcx(OUT / rel, GAME / rel, out)
    return n, view, round(float(err), 2), dx, dy


def main():
    with ProcessPoolExecutor(8) as ex:
        r = list(ex.map(one, [(n, v) for n in range(1, 15) for v in VIEWS]))
    print('载入画面', len(r), '对齐误差最大', max(x[2] for x in r)); print({(x[1], x[3], x[4]) for x in r})


if __name__ == '__main__':
    main()
