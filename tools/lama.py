"""用 LaMa 修复模型补掉原字留下的洞。先把洞里的旧字清空，再放大到笔画足够细的尺寸，分块重叠着补，最后缩回原尺寸。
模型放在 build/models/lama_fp32.onnx（不进仓库），也可以用环境变量 LAMA_MODEL 指定。每块结果都会留存，重复运行不必再算。"""
import hashlib, os
from pathlib import Path

import cv2
import numpy as np

MODEL = Path(os.environ.get('LAMA_MODEL', Path(__file__).resolve().parent.parent / 'build/models/lama_fp32.onnx'))
KEPT = Path(__file__).resolve().parent.parent / 'build/tiles'
N, LAP = 512, 128
_net = None


def tile(rgb, hole):
    global _net
    key = hashlib.sha1(np.rint(rgb).astype(np.uint8).tobytes() + np.packbits(hole).tobytes()).hexdigest()
    f = KEPT / f'{key}.npz'
    if f.is_file():
        return np.load(f)['out'].astype(np.float32)
    if _net is None:
        if not MODEL.is_file():
            raise FileNotFoundError(f'缺少补图模型：{MODEL}')
        _net = cv2.dnn.readNetFromONNX(str(MODEL))
    rgb = np.where(hole[..., None], 0, rgb)                # 这个模型自己不会遮住洞里的内容，不清空就会照着旧字补
    _net.setInput(np.ascontiguousarray(rgb.transpose(2, 0, 1)[None], np.float32) / 255, 'image')
    _net.setInput(hole[None, None].astype(np.float32), 'mask')
    out = _net.forward()[0].transpose(1, 2, 0)
    out = np.clip(out * 255 if out.max() <= 1.5 else out, 0, 255)
    KEPT.mkdir(parents=True, exist_ok=True)
    part = f.with_suffix(f'.{os.getpid()}.npz')
    np.savez_compressed(part, out=np.rint(out).astype(np.uint8)); part.replace(f)
    return out


def inpaint(rgb, hole, scale=None):
    """rgb 为 (H,W,3) 浮点，hole 为布尔遮罩。只改洞和洞边不到一个像素的过渡。"""
    hole = np.asarray(hole) > 0
    if not hole.any():
        return rgb.copy()
    h, w = hole.shape
    if scale is None:
        thick = 2 * float(cv2.distanceTransform(hole.astype(np.uint8), cv2.DIST_L2, 3).max())
        scale = min(90 / max(thick, 1), max(1.0, N / max(h, w)))
    size = (max(8, round(w * scale)), max(8, round(h * scale)))
    big = cv2.resize(rgb.astype(np.float32), size, interpolation=cv2.INTER_CUBIC if scale > 1 else cv2.INTER_AREA) if scale != 1 else rgb.astype(np.float32)
    mask = cv2.resize(hole.astype(np.float32), size, interpolation=cv2.INTER_LINEAR) > .02 if scale != 1 else hole
    bw, bh = size
    px, py = max(0, N - bw), max(0, N - bh)
    if px or py:
        big = cv2.copyMakeBorder(big, 0, py, 0, px, cv2.BORDER_REFLECT)
        mask = cv2.copyMakeBorder(mask.astype(np.uint8), 0, py, 0, px, cv2.BORDER_REFLECT) > 0
    H, W = mask.shape

    def starts(n):
        v = list(range(0, n - N + 1, N - LAP))
        return v if v[-1] + N >= n else v + [n - N]

    r = np.minimum(np.minimum(np.arange(N) + 1, N - np.arange(N)) / (LAP / 2), 1).astype(np.float32)
    win = np.outer(r, r)
    total, share = np.zeros((H, W, 3), np.float32), np.zeros((H, W), np.float32)
    for y in starts(H):
        for x in starts(W):
            s = np.s_[y:y + N, x:x + N]
            if mask[s].any():
                total[s] += tile(np.clip(big[s], 0, 255), mask[s]) * win[..., None]
                share[s] += win
    new = np.where(share[..., None] > 0, total / np.maximum(share, 1e-6)[..., None], big)[:bh, :bw]
    if scale != 1:
        new = cv2.resize(new, (w, h), interpolation=cv2.INTER_AREA if scale > 1 else cv2.INTER_CUBIC)
    soft = np.maximum(cv2.GaussianBlur(hole.astype(np.float32), (0, 0), .7), hole)[..., None]
    return np.clip(rgb * (1 - soft) + new * soft, 0, 255)


def patch(rgb, hole, margin=48, scale=None):
    """只取洞周围的一块来补，小字能放得更大。"""
    ys, xs = np.where(np.asarray(hole) > 0)
    if not len(ys):
        return rgb.copy()
    s = np.s_[max(0, ys.min() - margin):ys.max() + margin + 1, max(0, xs.min() - margin):xs.max() + margin + 1]
    out = rgb.astype(np.float32).copy()
    out[s] = inpaint(out[s], np.asarray(hole)[s], scale)
    return out
