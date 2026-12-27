"""补背景：对一批 (图, 遮罩) 运行 LaMa。用法：python tools/lama.py 模型.onnx 目录
目录里每个 名字.in.npz 含 rgb(H,W,3) 与 mask(H,W)，输出 名字.out.npy。只需 numpy 和 onnxruntime。"""
import sys
from pathlib import Path
import numpy as np
import onnxruntime as ort

N = 512


def fill(net, rgb, mask):
    """以遮罩为中心取 512 窗口；画面不足 512 的一边用镜像补齐。"""
    H, W = mask.shape
    ys, xs = np.where(mask)
    ph, pw = max(0, N - H), max(0, N - W)
    a = np.pad(rgb, ((0, ph), (0, pw), (0, 0)), 'symmetric'); m = np.pad(mask, ((0, ph), (0, pw)), 'symmetric')    # 镜像里的旧字也要遮住，否则会被抄回来
    y = int(np.clip((ys.min() + ys.max()) // 2 - N // 2, 0, a.shape[0] - N)); x = int(np.clip((xs.min() + xs.max()) // 2 - N // 2, 0, a.shape[1] - N))
    if ys.max() - ys.min() >= N or xs.max() - xs.min() >= N:
        raise ValueError('遮罩超出 512 窗口')
    s = np.s_[y:y + N, x:x + N]
    o = net.run(None, {'image': (a[s].transpose(2, 0, 1)[None] / 255).astype(np.float32), 'mask': m[s][None, None].astype(np.float32)})[0][0].transpose(1, 2, 0)
    if o.max() <= 2: o = o * 255
    a = a.astype(np.float32); k = m[s] > 0
    a[s][k] = o[k]
    return a[:H, :W]


net = ort.InferenceSession(sys.argv[1], providers=['CPUExecutionProvider'])
for f in sorted(Path(sys.argv[2]).glob('*.in.npz')):
    done = f.with_name(f.name[:-7] + '.out.npy')
    if done.exists() and done.stat().st_mtime > f.stat().st_mtime:
        continue
    d = np.load(f)
    np.save(f.with_name(f.name[:-7] + '.out.npy'), fill(net, d['rgb'], d['mask']))
    print(f.name)
