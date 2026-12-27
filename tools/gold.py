"""菜单金字：浮雕字面、右下投影、选中态光圈、禁用态暗色，颜色取自原图调色板。"""
import numpy as np, cv2
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
FONTS = ROOT / 'build/fonts'
SS = 8                      # 超采样倍数
_cache = {}


def font(name, px, wght=None):
    k = (name, px, wght)
    if k not in _cache:
        f = ImageFont.truetype(str(FONTS / name), px)
        if wght:
            f.set_variation_by_axes([wght])
        _cache[k] = f
    return _cache[k]


def layout(text, px, name='NotoSerifSC-VF.ttf', wght=900, track=0.0, hot=None, latin=None):
    """排一行字。返回超采样遮罩（字面）、热键字母的左右边界（原尺寸坐标）。"""
    f = font(name, px * SS, wght)
    x, spans = 0.0, []
    for ch in text:
        g = f
        spans.append((ch, x, g))
        x += g.getlength(ch) + track * SS * (1 if ord(ch) > 0x2E7F else 0.35)
    w = int(x + px * SS)
    im = Image.new('L', (w, int(px * SS * 1.6)), 0)
    d = ImageDraw.Draw(im)
    hs = None
    for i, (ch, cx, g) in enumerate(spans):
        d.text((px * SS * .25 + cx, px * SS * 1.1), ch, font=g, fill=255, anchor='ls')
        if hot is not None and i == hot:
            b = d.textbbox((px * SS * .25 + cx, px * SS * 1.1), ch, font=g, anchor='ls')
            hs = (b[0], b[2])
    return np.array(im), hs


def embolden(m, r):
    """r 为原尺寸像素，正数加粗。小字横画太细时用。"""
    k = int(round(r * SS))
    return cv2.dilate(m, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2 * k + 1, 2 * k + 1))) if k > 0 else m


def shade(mask, bevel=2.2):
    """高分辨率遮罩 -> 原尺寸的覆盖率和明暗（-1 背光 .. 1 迎光），光从左上来。"""
    b = (mask > 127).astype(np.uint8)
    dist = cv2.distanceTransform(b, cv2.DIST_L2, 5)
    h = np.minimum(dist, bevel * SS)
    h = np.sqrt(np.clip(1 - (1 - h / (bevel * SS)) ** 2, 0, 1)) * bevel * SS
    h = cv2.GaussianBlur(h, (0, 0), SS * .35)
    gx, gy = cv2.Sobel(h, cv2.CV_32F, 1, 0, ksize=3) / 8, cv2.Sobel(h, cv2.CV_32F, 0, 1, ksize=3) / 8
    n = np.sqrt(gx * gx + gy * gy + 1)
    lit = (gx * .62 + gy * .62) / n
    H, W = mask.shape[0] // SS, mask.shape[1] // SS
    def down(a): return a[:H * SS, :W * SS].reshape(H, SS, W, SS).mean((1, 3))
    cov = down(b.astype(np.float32))
    lum = down((lit * b).astype(np.float32)) / np.maximum(cov, 1e-3)
    return cov, lum


# 迎光到背光的色阶（原图调色板下标）
GOLD = [63, 43, 42, 57, 66, 58, 69, 59, 70, 60, 74, 61, 76, 62, 82]
EDGES = [.62, .50, .38, .26, .14, .02, -.06, -.14, -.22, -.30, -.38, -.45, -.52, -.62]
DARK = [79, 79, 80, 80, 81, 81, 82, 82, 83, 83, 84, 84, 84, 85, 55]


def ramp(lum, colors):
    idx = np.zeros(lum.shape, int)
    for e in EDGES:
        idx += lum < e
    return np.array(colors)[idx]

RING = [(1.2, 64), (1.7, 65), (2.1, 67), (2.5, 28), (2.9, 71), (3.1, 72), (3.4, 73), (3.8, 75), (4.1, 77), (4.3, 78), (4.7, 35)]


def text_mask(size, lines):
    """把若干段文字放到画布上。每段：dict(text, px, base 基线, align, x, hot, under, bold, track, fit)。"""
    W, H = size
    big = np.zeros((H * SS, W * SS), np.uint8)
    for ln in lines:
        px = ln['px']
        x1, x2 = ln.get('x', 5), ln.get('x2', W - 6)
        while True:
            m, hs = layout(ln['text'], px, ln.get('font', 'NotoSerifSC-VF.ttf'), ln.get('wght', 900), ln.get('track', 0.0), ln.get('hot'))
            m = embolden(m, ln.get('bold', .2))
            xs = np.where(m.max(0) > 127)[0]
            L, R = int(xs[0]), int(xs[-1]) + 1
            if (R - L) / SS <= x2 - x1 + .5 or px <= 10:
                break
            px -= 1
        ln['used'] = px
        ox = {'left': x1, 'right': x2 - (R - L) / SS, 'center': (x1 + x2 - (R - L) / SS) / 2}[ln.get('align', 'center')]
        sx, sy = int(round(ox)) * SS - L, int(round((ln['base'] - px * 1.1) * SS))
        a1, b1 = max(0, sx), max(0, sy)
        a2, b2 = min(W * SS, sx + m.shape[1]), min(H * SS, sy + m.shape[0])
        big[b1:b2, a1:a2] = np.maximum(big[b1:b2, a1:a2], m[b1 - sy:b2 - sy, a1 - sx:a2 - sx])
        if hs and ln.get('under'):
            y, t = ln['under']
            big[y * SS:(y + t) * SS, int(hs[0] + sx):int(hs[1] + sx)] = 255
    return big


def paint(big, state='normal', bg=0, bevel=2.2, keep=None, colors=None, shadow=(2, 2)):
    """高分遮罩 -> 调色板下标图。keep 为要保留的原图字面（0 表示没有），与新字一起算投影和光圈。"""
    H, W = big.shape[0] // SS, big.shape[1] // SS
    cov, lum = shade(big, bevel)
    face = cov >= .5
    ink = ramp(lum, colors or (DARK if state == 'dim' else GOLD)).astype(np.uint8)
    ink[~face] = 0
    if keep is not None:
        ink = np.where(keep > 0, keep, ink); face = face | (keep > 0)
    out = np.full((H, W), bg, np.uint8)
    if state == 'hot':
        d = cv2.distanceTransform((~face).astype(np.uint8), cv2.DIST_L2, 5)
        prev = .5
        for r, c in RING:
            out[(d > prev) & (d <= r)] = c
            prev = r
    else:
        dx, dy = shadow
        sh = np.zeros_like(face)
        sh[dy:, dx:] = face[:H - dy, :W - dx]
        out[sh] = 41
    out[face] = ink[face]
    return out


def luma(pal):
    return np.asarray(pal, float) @ (.299, .587, .114)


def like(big, ref, pal, bevel=2.2, rough=0.0, seed=1):
    """按原图字面的颜色分布给新字上色：明暗排名相同的像素用同一档颜色。ref 为原字面像素的下标。"""
    cov, lum = shade(big, bevel)
    face = cov >= .5
    if rough:                       # 手工敲打过的金面：低频起伏
        g = np.random.default_rng(seed).normal(size=lum.shape).astype(np.float32)
        g = cv2.GaussianBlur(g, (0, 0), 1.6)
        lum = lum + rough * g / g.std()
    y = luma(pal)
    table = np.asarray(ref)[np.argsort(-y[ref] * 1000 - np.asarray(ref) * 1e-3)]
    ink = np.zeros(face.shape, np.uint8)
    r = np.argsort(np.argsort(-lum[face], kind='stable'), kind='stable')
    n = max(len(r), 1)
    ink[face] = table[(r * len(table) // n).astype(int)]
    return ink


def ring_of(normal, hot, ink):
    """从一对原图（常态/选中）量出光圈：距字面多远用什么颜色。"""
    d = np.round(cv2.distanceTransform((~ink).astype(np.uint8), cv2.DIST_L2, 5), 1)
    out = []
    for v in np.unique(d):
        if 0 < v < 7:
            c = np.bincount(hot[d == v].ravel(), minlength=256)
            out.append((float(v) + .05, int(c.argmax())))
    while out and out[-1][1] == 0:
        out.pop()
    return out


def finish(ink, state, ring=None, black=41, bg=0, shadow=(2, 2)):
    """给字面加投影（常态、禁用）或光圈（选中）。"""
    H, W = ink.shape
    face = ink > 0
    out = np.full((H, W), bg, np.uint8)
    if state == 'hot':
        d = cv2.distanceTransform((~face).astype(np.uint8), cv2.DIST_L2, 5)
        prev = .5
        for r, c in ring:
            out[(d > prev) & (d <= r)] = c
            prev = r
    elif shadow:
        dx, dy = shadow
        sh = np.zeros_like(face)
        sh[dy:, dx:] = face[:H - dy, :W - dx]
        out[sh] = black
    out[face] = ink[face]
    return out


def outline(ink, black, r=1):
    """字面外描一圈黑边。"""
    k = cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2 * r + 1, 2 * r + 1))
    e = cv2.dilate((ink > 0).astype(np.uint8), k) > 0
    out = ink.copy()
    out[e & (ink == 0)] = black
    return out


def wobble(big, amp=.8, scale=2.5, seed=3):
    """让笔画边缘略微凹凸，接近原图的旧铸字。amp、scale 为原尺寸像素。"""
    rng = np.random.default_rng(seed)
    h, w = big.shape
    def field():
        g = cv2.GaussianBlur(rng.normal(size=(h // SS + 4, w // SS + 4)).astype(np.float32), (0, 0), scale)
        return cv2.resize(g / g.std() * amp * SS, (w, h), interpolation=cv2.INTER_CUBIC)
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    return cv2.remap(big, xx + field(), yy + field(), cv2.INTER_LINEAR)
