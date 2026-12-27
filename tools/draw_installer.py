"""画安装程序的窗口背景和图标：木桌上的一张羊皮纸。用法：draw_installer.py 版本号 输出目录

各控件的位置取自 src/installer/resource.h，按两倍大小绘制，由安装程序缩放。
"""
import re
import sys
from gold import *
from logo import emboss
from PIL import Image, ImageDraw, ImageFont

K = 2


def places():
    t = (ROOT / 'src/installer/resource.h').read_text('utf-8')
    return {m[1]: [int(v) * K for v in m[2].split(',')] for m in re.finditer(r'#define R_(\w+) ([\d, ]+)', t)}


def noise(h, w, sx, sy, seed):
    n = np.random.default_rng(seed).standard_normal((h, w)).astype(np.float32)
    n = cv2.GaussianBlur(n, (0, 0), sigmaX=sx, sigmaY=sy)
    return n / n.std()


def wood(h, w):
    out = np.empty((h, w, 3), np.float32)
    plank = h // 5 + 1
    for i in range(5):
        y = slice(i * plank, min(h, (i + 1) * plank)); n = y.stop - y.start
        g = noise(n, w, 160, 1.3, i) * .5 + noise(n, w, 60, 5, 20 + i) * .6
        out[y] = np.array([92, 54, 27]) * (1 + .13 * g + .05 * (i % 2))[..., None]
        out[y.start:y.start + 5] *= .4; out[y.start + 5:y.start + 7] *= 1.2
    return out


def sheet(h, w, box):
    """羊皮纸的遮罩：四边带细小缺口。"""
    x1, y1, x2, y2 = box
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    d = np.minimum.reduce([xx - x1, x2 - xx, yy - y1, y2 - yy])
    return d + noise(h, w, 14, 14, 3) * 5 + noise(h, w, 3, 3, 4) * 1.8


def silver(h, w):
    """自己生成的银面纹理：弯曲的刻痕。"""
    a, b = noise(h, w, 9, 9, 11), noise(h, w, 9, 9, 12)
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    v = np.sin((xx * .5 + yy * .9) * .28 + a * 3.2) * .6 + np.sin((xx * .8 - yy * .4) * .22 + b * 3.4) * .4
    v = 168 + v * 26 + noise(h, w, 1.2, 1.2, 13) * 9
    return np.stack([v * 1.01, v * .985, v * .95], 2)


def page(version):
    at = places(); w, h = at['WINDOW'][2:]
    img = wood(h, w)
    d = sheet(h, w, (26 * K, 18 * K, w - 26 * K, h - 18 * K))
    m = np.clip(d + .5, 0, 1)
    s = cv2.GaussianBlur(m, (0, 0), 12)
    img *= (1 - .65 * np.roll(s, (10, 8), (0, 1)))[..., None]
    paper = np.array([233, 210, 160]) * (1 + .035 * noise(h, w, 40, 40, 5) + .02 * noise(h, w, 2, 2, 6) + .02 * noise(h, w, 90, 2, 7))[..., None]
    edge = np.exp(-np.clip(d, 0, None) / 26)[..., None]
    paper = paper * (1 - edge * .55) + np.array([120, 66, 24]) * edge * .55
    img = img * (1 - m[..., None]) + paper * m[..., None]

    # 航线、罗盘、叉号，像旧海图上褪色的墨迹
    ink = Image.new('L', (w, h), 0); g = ImageDraw.Draw(ink)
    route = np.array([(56, 236), (92, 170), (70, 110), (118, 58), (196, 44)], np.float32) * K
    t = np.linspace(0, 1, 400); p = route
    pts = sum(np.outer(c, q) for c, q in zip(((1 - t) ** 4, 4 * t * (1 - t) ** 3, 6 * t ** 2 * (1 - t) ** 2, 4 * t ** 3 * (1 - t), t ** 4), p))
    for i in range(0, 400, 26):
        g.line([tuple(q) for q in pts[i:i + 14]], fill=150, width=3 * K)
    x, y = 208 * K, 44 * K
    for a in (-1, 1):
        g.line([(x - 9 * K, y - 9 * K * a), (x + 9 * K, y + 9 * K * a)], fill=190, width=4 * K)
    cx, cy, r = 634 * K, 76 * K, 36 * K
    g.ellipse([cx - r, cy - r, cx + r, cy + r], outline=120, width=K * 2)
    g.ellipse([cx - r * .82, cy - r * .82, cx + r * .82, cy + r * .82], outline=90, width=K)
    for i in range(16):
        a, q = np.pi * i / 8, r * (1.18 if i % 4 == 0 else .78 if i % 2 == 0 else .5)
        b = np.pi / (9 if i % 4 == 0 else 14)
        tip = (cx + q * np.sin(a), cy - q * np.cos(a)); k = r * .2
        for side, v in ((-1, 150), (1, 70)):
            g.polygon([(cx, cy), tip, (cx + k * np.sin(a + side * b * 2.4), cy - k * np.cos(a + side * b * 2.4))], fill=v)
    a = cv2.GaussianBlur(np.asarray(ink, np.float32) / 255, (0, 0), .8) * (1 + .15 * noise(h, w, 5, 5, 8)) * .75
    img = img * (1 - a[..., None]) + np.array([112, 48, 20]) * a[..., None]

    # 标题
    tw, th = 480 * K, 150 * K
    big = wobble(text_mask((tw, th), [dict(text='猫爪船长', px=116 * K, base=122 * K, bold=2.4, x=2 * K, x2=478 * K)]), 1.4, 6, 5)
    H, W = big.shape[0] // SS, big.shape[1] // SS
    cov, c = emboss(big, silver(H, W), 4.6, 80, 120)
    x, y = (w - W) // 2, 62 * K
    sh = np.zeros((h, w), np.float32); sh[y + 5 * K:y + 5 * K + H, x + 4 * K:x + 4 * K + W] = cov
    sh = cv2.GaussianBlur(sh, (0, 0), 4 * K)
    img *= (1 - np.clip(sh * 1.2, 0, 1) * .75)[..., None]
    rim = cv2.dilate(cov, np.ones((3, 3), np.uint8))[..., None]
    part = img[y:y + H, x:x + W]
    part[:] = part * (1 - rim * .8) + np.array([30, 14, 6]) * rim * .8
    part[:] = part * (1 - cov[..., None]) + c * cov[..., None]

    # 文字框
    pic = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8)); g = ImageDraw.Draw(pic)
    fx = lambda n, px: ImageFont.truetype(str(ROOT / 'build/fonts' / n), px * K)
    dark = (84, 40, 16)
    ax, ay, aw, ah = at['AUTHOR']
    g.text((72 * K, ay + ah // 2), f'简体中文汉化补丁　v{version}', font=fx('ZCOOLXiaoWei-Regular.ttf', 24), fill=dark, anchor='lm')
    for k, pad in (('FOLDER', (10, 7)), ('STATUS', (10, 8))):
        x, y, bw, bh = at[k]; px, py = pad[0] * K, pad[1] * K
        g.rounded_rectangle([x - px, y - py, x + bw + px, y + bh + py], 7 * K, fill=(248, 236, 206), outline=(140, 92, 44), width=2 * K)
    return pic


def icon(path):
    """暗红圆章上三道银色爪痕。"""
    n = 256; s = 4
    im = Image.new('RGBA', (n * s, n * s)); g = ImageDraw.Draw(im)
    g.ellipse([6 * s, 6 * s, 250 * s, 250 * s], fill=(214, 168, 82, 255))
    g.ellipse([20 * s, 20 * s, 236 * s, 236 * s], fill=(122, 24, 16, 255))
    for i, (x, a, b) in enumerate(((82, 64, 188), (132, 48, 206), (182, 64, 188))):
        t = np.linspace(0, 1, 60); y = a + (b - a) * t
        cx = x + 20 - 44 * t + 10 * np.sin(np.pi * t); r = 15 * np.sin(np.pi * t ** .62) ** .8
        for off, col in ((5, (50, 6, 2, 255)), (0, (232, 228, 218, 255))):
            g.polygon([((u + off) * s, (v + off) * s) for u, v in list(zip(cx - r, y)) + list(zip(cx + r * .8, y))[::-1]], fill=col)
    im.resize((n, n), Image.LANCZOS).save(path, sizes=[(k, k) for k in (16, 20, 24, 32, 48, 64, 128, 256)])


if __name__ == '__main__':
    out = Path(sys.argv[2]); out.mkdir(parents=True, exist_ok=True)
    page(sys.argv[1]).save(out / 'page.png', optimize=True)
    icon(out / 'app.ico')
