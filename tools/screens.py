"""整屏图片共用的步骤：底图对齐、去原字、在 RGB 里合成后量化回原调色板。"""
import sys
from gold import *
from pcx import read_pcx, write_pcx

GAME = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'CLAW-1.4.5.4-Complete-Pack'
OUT = ROOT / 'build/images'
VIEWS = ('SCREENS', 'XR/16X10', 'XR/16X9', 'XR/21X9', 'XR/32X9')


def origin(view):
    """640x480 内容在各宽高比画面里的左上角。"""
    return {'SCREENS': (0, 0), 'XR/16X10': (64, 0), 'XR/16X9': (112, 3), 'XR/21X9': (260, 3), 'XR/32X9': (512, 3)}[view]


def nearest(rgb, pal, chunk=60000):
    """RGB 像素找最接近的调色板下标。"""
    p = np.asarray(pal, np.float32)
    w = np.array([.55, .77, .33], np.float32)       # 亮度敏感度的平方根
    v = rgb.reshape(-1, 3).astype(np.float32) * w
    q = p * w
    out = np.empty(len(v), np.uint8)
    qq = (q * q).sum(1)
    for i in range(0, len(v), chunk):
        c = v[i:i + chunk]
        out[i:i + chunk] = (qq - 2 * c @ q.T).argmin(1)
    return out.reshape(rgb.shape[:-1])


def register(img, plate, box):
    """在 box 内找底图相对图像的整数位移。"""
    x1, y1, x2, y2 = box
    a = img[y1:y2, x1:x2].astype(np.float32)
    best = None
    for dy in range(-5, 6):
        for dx in range(-8, 9):
            if y1 + dy < 0 or y2 + dy > plate.shape[0] or x1 + dx < 0 or x2 + dx > plate.shape[1]:
                continue
            e = np.abs(a - plate[y1 + dy:y2 + dy, x1 + dx:x2 + dx]).mean()
            if best is None or e < best[0]:
                best = (e, dx, dy)
    return best


def shift(plate, dx, dy):
    H, W = plate.shape[:2]
    yy = np.clip(np.arange(H) + dy, 0, H - 1); xx = np.clip(np.arange(W) + dx, 0, W - 1)
    return plate[yy][:, xx]


def shadow(rgb, face, off=(3, 3), sigma=1.8, alpha=.8):
    m = face.astype(np.float32)
    s = np.zeros_like(m); dx, dy = off
    s[dy:, dx:] = m[:m.shape[0] - dy, :m.shape[1] - dx]
    s = cv2.GaussianBlur(s, (0, 0), sigma) if sigma else s
    return rgb * (1 - np.clip(s * 1.15, 0, 1) * alpha)[..., None]


def stamp(ink, box, segs, ref, pal, **kw):
    """只在 box（画面坐标）里排字上色，结果并入 ink。segs 的坐标也用画面坐标。"""
    x1, y1, x2, y2 = box
    x1, y1, x2, y2 = max(0, x1), max(0, y1), min(ink.shape[1], x2), min(ink.shape[0], y2)
    loc = []
    for s in segs:
        s = dict(s, x=s['x'] - x1, x2=s['x2'] - x1, base=s['base'] - y1)
        if s.get('under'):
            s['under'] = (s['under'][0] - y1, s['under'][1])
        loc.append(s)
    big = text_mask((x2 - x1, y2 - y1), loc)
    for r in kw.pop('rules', ()):
        big[(r[1] - y1) * SS:(r[3] - y1) * SS, (r[0] - x1) * SS:(r[2] - x1) * SS] = 255
    k = like(big, ref, pal, **kw)
    v = ink[y1:y2, x1:x2]
    v[k > 0] = k[k > 0]
    return ink
