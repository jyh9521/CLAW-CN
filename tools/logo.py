"""《猫爪船长》标题字：从原标题的银色雕花面取纹理小块拼出新字面，再按统一光向压出边缘。"""
from gold import *

P, O = 10, 4                # 纹理块边长、重叠宽度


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


def quilt(rgb, mask, shape, seed=4):
    """图像拼接：把 mask 内部的小块按重叠误差最小拼满 shape。"""
    ok = cv2.erode(mask, np.ones((P, P), np.uint8), anchor=(0, 0), borderValue=0)
    ys, xs = np.where(ok[:-P, :-P])
    bank = np.stack([rgb[y:y + P, x:x + P] for y, x in zip(ys, xs)]).astype(np.float32)
    if len(bank) < 50:
        raise ValueError(f'纹理样本太少：{len(bank)}')
    rng = np.random.default_rng(seed)
    step = P - O
    H, W = shape
    out = np.zeros((H + P, W + P, 3), np.float32)
    ramp_ = np.clip((np.arange(P) + .5) / O, 0, 1)
    for y in range(0, H, step):
        for x in range(0, W, step):
            e = np.zeros(len(bank), np.float32)
            if x: e += ((bank[:, :, :O] - out[y:y + P, x:x + O]) ** 2).mean((1, 2, 3))
            if y: e += ((bank[:, :O] - out[y:y + O, x:x + P]) ** 2).mean((1, 2, 3))
            if x or y:
                k = rng.choice(np.argpartition(e, 6)[:6])
            else:
                k = rng.integers(len(bank))
            w = np.ones((P, P), np.float32)
            if x: w *= ramp_[None]
            if y: w *= ramp_[:, None]
            dst = out[y:y + P, x:x + P]
            dst[:] = dst * (1 - w[..., None]) + bank[k] * w[..., None]
    return out[:H, :W]


def emboss(big, tex, bevel=2.6, light=70, dark=105):
    """把纹理贴到字面上，边缘迎光提亮、背光压暗。返回覆盖率和 RGB。"""
    cov, lum = shade(big, bevel)
    add = np.where(lum > 0, lum * light, lum * dark)
    return cov, np.clip(tex + add[..., None], 0, 250)


def title(size, lines, src, box, bevel=2.6, amp=.5, seed=5):
    big = wobble(text_mask(size, lines), amp, 2.0, seed)
    H, W = big.shape[0] // SS, big.shape[1] // SS
    return emboss(big, quilt(src, metal(src, box), (H, W), seed), bevel)
