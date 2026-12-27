"""《猫爪船长》标题字：在字面上刻出弧线、双线和螺旋眼，按统一光向算明暗，颜色照原标题银色字面的分布取。"""
from gold import *




def metal(rgb, box):
    """原标题里银色字面的遮罩（box 之外不算）。"""
    x1, y1, x2, y2 = box
    s = rgb.max(2) - rgb.min(2)
    m = ((s < 34) & (rgb.max(2) > 60)).astype(np.uint8)
    m = cv2.morphologyEx(m, cv2.MORPH_CLOSE, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (5, 5)))
    n, lab, st, _ = cv2.connectedComponentsWithStats(1 - m, connectivity=4)     # 刻痕留下的小洞
    m[np.isin(lab, [i for i in range(1, n) if st[i, 4] < 40])] = 1
    n, lab, st, _ = cv2.connectedComponentsWithStats(m)
    m = np.isin(lab, [i for i in range(1, n) if st[i, 4] > 60]).astype(np.uint8)
    out = np.zeros_like(m)
    out[y1:y2, x1:x2] = m[y1:y2, x1:x2]
    return out


def engrave(big, unit, seed):
    """在字面里刻线。unit 是刻痕的疏密尺度（原尺寸像素）。返回刻痕深度（0..1）。"""
    rng = np.random.default_rng(seed)
    inside = (big > 127).astype(np.uint8)
    dist = cv2.distanceTransform(inside, cv2.DIST_L2, 5) / SS
    cut = np.zeros_like(big)
    free, eyes = inside.copy(), inside.copy()
    line = round(max(.8, unit * .11) * SS)
    def off(x, y, r): cv2.circle(free, (int(x), int(y)), int(r * SS), 0, -1)
    # 笔画宽的地方刻螺旋眼
    peak = dist * (dist >= cv2.dilate(dist, np.ones((int(unit * SS), int(unit * SS)), np.uint8)) - 1e-3)
    ys, xs = np.where(peak > unit * .62)
    for i in rng.permutation(len(ys)):
        x, y = int(xs[i]), int(ys[i])
        if not eyes[y, x]: continue
        r = min(dist[y, x] * .8, unit * .75)
        t = np.linspace(0, 2 * np.pi * 1.8, 60); rad = r * SS * (.12 + .88 * t / t[-1]); t0 = rng.uniform(0, 6.3)
        cv2.polylines(cut, [np.stack([x + rad * np.cos(t + t0), y + rad * np.sin(t + t0)], 1).astype(np.int32)], False, 255, line)
        cv2.circle(cut, (x, y), int(r * SS * .16), 255, -1)
        off(x, y, unit * 1.0); cv2.circle(eyes, (x, y), int(unit * 6.5 * SS), 0, -1)
    # 其余地方刻斜着横过笔画的弧线，常常两三条并排
    ys, xs = np.where((dist > unit * .16) & (free > 0))
    for i in rng.permutation(len(ys))[:20000]:
        x, y = int(xs[i]), int(ys[i])
        if not free[y, x]: continue
        R = unit * rng.uniform(.9, 2.6) * SS; ang = rng.choice([90, 270]) + rng.normal(0, 1) * 14 + rng.choice([-28, 24])
        cx, cy = x - R * np.cos(np.radians(ang)), y - R * np.sin(np.radians(ang))
        span = rng.uniform(30, 62)
        for k in range(rng.choice([1, 2, 3], p=[.35, .45, .2])):
            q = int(R + k * unit * .3 * SS)
            cv2.ellipse(cut, (int(cx), int(cy)), (q, q), 0, ang - span, ang + span, 255, line)
        off(x, y, unit * rng.uniform(.95, 1.55))
    k = int(unit * SS) | 1                                 # 太细的笔画不刻，免得断开
    cut[cv2.dilate(cv2.resize(dist, None, fx=.25, fy=.25), np.ones((k // 4 | 1, k // 4 | 1), np.uint8)).repeat(4, 0).repeat(4, 1)[:cut.shape[0], :cut.shape[1]] < unit * .22] = 0
    return cv2.GaussianBlur(cut, (0, 0), SS * .22).astype(np.float32) / 255 * inside


def carve(big, src, mask, unit=10., bevel=2.4, depth=1.6, seed=5):
    """字面立体化并上色。src、mask 是原标题和它的银色字面。"""
    cut = engrave(big, unit, seed)
    dist = cv2.distanceTransform((big > 127).astype(np.uint8), cv2.DIST_L2, 5)
    notch = (cut > .45) & (dist < SS * .9)                  # 刻痕走到边上，边缘就缺一小口
    solid = ((big > 127) & ~notch).astype(np.uint8)
    dist = cv2.distanceTransform(solid, cv2.DIST_L2, 5)
    h = np.minimum(dist / (bevel * SS), 1)
    h = cv2.GaussianBlur(np.sqrt(1 - (1 - h) ** 2) * bevel * SS - cut * depth * SS, (0, 0), SS * .3)
    gx, gy = cv2.Sobel(h, cv2.CV_32F, 1, 0, ksize=3) / 8, cv2.Sobel(h, cv2.CV_32F, 0, 1, ksize=3) / 8
    lit = (gx + gy) * .62 / np.sqrt(gx * gx + gy * gy + 1) - cut * .45
    H, W = big.shape[0] // SS, big.shape[1] // SS
    down = lambda a: a[:H * SS, :W * SS].reshape(H, SS, W, SS).mean((1, 3))
    cov = down(solid.astype(np.float32))
    lum = down((lit * solid).astype(np.float32)) / np.maximum(cov, 1e-3)
    n = cv2.GaussianBlur(np.random.default_rng(seed).standard_normal((H, W)), (0, 0), unit * .35)
    lum = lum + .025 * n / n.std()
    pool = src[mask > 0]; y = pool @ np.array((.299, .587, .114), np.float32)
    ok = (pool.max(1) - pool.min(1) < 60) & (y > np.percentile(y, 2)); pool, y = pool[ok], y[ok]
    pool = pool[np.argsort(y, kind='stable')]
    face = cov > .05
    rank = np.zeros((H, W)); rank[face] = np.argsort(np.argsort(lum[face], kind='stable'), kind='stable') / face.sum()
    c = np.stack([np.interp(rank * (len(pool) - 1), np.arange(len(pool)), cv2.blur(pool[:, i:i + 1].astype(np.float32), (1, 25))[:, 0]) for i in range(3)], 2)
    return cov, c.astype(np.float32)


def title(size, lines, src, box, squeeze=1., amp=.4, seed=5, **kw):
    """squeeze 小于 1 时把字压窄，刻痕和边缘的宽度不变。"""
    W, H = size
    big = text_mask((round(W / squeeze), H), lines)
    if squeeze != 1: big = cv2.resize(big, (W * SS, H * SS), interpolation=cv2.INTER_AREA)
    return carve(wobble(big, amp, 2.0, seed), src, metal(src, box), seed=seed, **kw)
