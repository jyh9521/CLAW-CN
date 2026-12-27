"""重绘关卡内菜单、结束菜单和提示字图（data/images_ingame.tsv）。"""
import sys
from concurrent.futures import ProcessPoolExecutor
from gold import *
from pcx import read_pid, write_pid

GAME = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'CLAW-1.4.5.4-Complete-Pack'
REL = 'Assets/GAME/IMAGES'
BLACK = 126


def palette(level=1):
    return np.frombuffer((GAME / f'Assets/LEVEL{level}/PALETTES/MAIN.PAL').read_bytes()[:768], np.uint8).reshape(256, 3)


def load(n):
    return read_pid(GAME / REL / (n + '.PID'))[0]


def ring():
    a, b = load('INGAMEMENU/MAIN/001_RETURN'), load('INGAMEMENU/MAIN/002_RETURN')
    return ring_of(a, b, (a != 0) & (a != BLACK))


def save(n, out):
    write_pid(ROOT / 'build/images' / REL / (n + '.PID'), GAME / REL / (n + '.PID'), out)


def segs_for(W, H, kind, text):
    hot = text.find('_'); t = text.replace('_', ''); hot = hot if hot >= 0 else None
    if kind == 'title':
        return [dict(text=t, px=33, base=30, x=3, x2=W - 6, bold=.25, track=4)]
    if kind == 'block':
        rows = t.split('|')
        return [dict(text=r, px=26, base=round(H / 2 + (k - (len(rows) - 1) / 2) * min(H / len(rows), 36) + 9), x=3, x2=W - 6) for k, r in enumerate(rows)]
    left, _, right = t.partition('|')
    x2 = W - 6
    if kind == 'slider':
        x2 = {544: 309, 536: 301, 548: 329}[W] - 6
    o = [dict(text=left, px=26, base=25, align='left' if kind in ('left', 'slider') else 'center', x=5, x2=x2, hot=hot, under=(28, 3))]
    if right:
        o.append(dict(text=right, px=26, base=25, align='right', x=5, x2=x2))
    return o


def draw(line):
    if not line or line[0] == '#':
        return 0
    files, kind, text = line.split('\t')[:3]
    if kind == 'message':
        return 0
    names, pal, n = files.split(' '), palette(), 0
    base = load(names[0])
    for name in names:
        a = load(name)
        H, W = a.shape
        state = 'hot' if (a == 62).sum() > 60 else 'normal' if (a == 106).sum() > 20 else 'dim'
        src = base if state == 'hot' else a
        ref = src[(src != 0) & (src != BLACK)]
        big = text_mask((W, H), segs_for(W, H, kind, text))
        if kind == 'title':
            big[(H - 6) * SS:(H - 3) * SS, 2 * SS:(W - 5) * SS] = 255
        ink = like(big, ref, pal)
        if kind == 'slider':
            cut = {544: 309, 536: 301, 548: 329}[W]
            ink[:, cut:] = np.where(src != BLACK, src, 0)[:, cut:]
        save(name, finish(ink, state, ring(), BLACK))
        n += 1
    return n


def messages():
    """尺寸不规则、灰字金字混排的几张，逐张给版式。"""
    pal = palette()
    def face(a): return (a != 0) & (a != BLACK)
    grey = lambda a: a[face(a)][(np.ptp(pal[a[face(a)]].astype(int), axis=1) < 12)]
    gold = lambda a: a[face(a)][(np.ptp(pal[a[face(a)]].astype(int), axis=1) >= 12)]
    def one(name, rows):
        a = load(name); H, W = a.shape
        ink = np.zeros((H, W), np.uint8)
        for text, px, base, tone, kw in rows:
            big = text_mask((W, H), [dict(dict(text=text, px=px, base=base, x=1, x2=W - 4), **kw)])
            k = like(big, tone(a), pal, kw.get('bevel', 2.2)); ink[k > 0] = k[k > 0]
        save(name, finish(ink, 'normal', None, BLACK))
    big_ = dict(track=10, bold=.3, bevel=2.8)
    one('MESSAGES/CHEAT3', [('游戏结束', 34, 29, gold, big_), ('（使用过作弊码）', 21, 54, grey, {})])
    one('MESSAGES/GAMEOVER4', [('游戏结束', 31, 26, gold, dict(big_, track=16))])
    one('MESSAGES/PAUSE2', [('已暂停', 31, 26, gold, dict(big_, track=12))])
    one('MESSAGES/RECEIVE5', [('正在接收', 28, 34, gold, dict(track=3)), ('其他玩家的成绩……', 28, 70, gold, {})])
    one('MESSAGES/WAITING1', [('正在等待', 28, 25, gold, dict(track=3)), ('其他玩家', 28, 58, gold, dict(track=3)), ('（按 Esc 键取消）', 21, 85, grey, {})])
    one('GAMEOVERMENU/MAIN/007_CONTINUE', [('游戏结束', 34, 31, gold, dict(big_, track=14)), ('是否继续？', 28, 74, gold, dict(track=2))])
    # 结束菜单按钮：选中图比常态图大一圈，按原字位置差平移
    rg, count = ring(), 7
    for a, b, text in (('001_YES', '002_YES', '是'), ('003_NO', '004_NO', '否'), ('005_TRANSACTION', '006_TRANSACTION', '确认交易')):
        A, B = load('GAMEOVERMENU/MAIN/' + a), load('GAMEOVERMENU/MAIN/' + b)
        fa = face(A); H, W = A.shape; h, w = B.shape
        best = max(((B[y:y + H, x:x + W][:min(H, h - y), :min(W, w - x)] == A[:min(H, h - y), :min(W, w - x)])[fa[:min(H, h - y), :min(W, w - x)]].mean(), x, y) for y in range(0, 7) for x in range(0, 8))
        ink = like(text_mask((W, H), [dict(text=text, px=21, base=18, x=1, x2=W - 3, track=6 if len(text) > 1 else 0)]), A[fa], pal)
        save('GAMEOVERMENU/MAIN/' + a, finish(ink, 'normal', None, BLACK))
        I = np.zeros((h, w), np.uint8); _, x, y = best
        k = ink[:h - y, :w - x]; I[y:y + k.shape[0], x:x + k.shape[1]] = k
        save('GAMEOVERMENU/MAIN/' + b, finish(I, 'hot', rg, BLACK)); count += 2
        print(a, '->', b, best)
    # 计时标签：横向色带，黑边
    a = load('INTERFACE/TIME/TIME1'); H, W = a.shape
    dark = luma(pal)[a] < 40
    band = [np.bincount(r[(r != 0) & ~k], minlength=256).argmax() if ((r != 0) & ~k).any() else 0 for r, k in zip(a, dark)]
    cov, _ = shade(text_mask((W, H), [dict(text='时间：', px=25, base=23, x=1, x2=W + 6, align='left', font='NotoSansSC-VF.ttf', wght=900, bold=0)]))
    f = cov >= .5
    f[[i for i, c in enumerate(band) if not c]] = False
    edge = cv2.dilate(f.astype(np.uint8), np.ones((3, 3), np.uint8)) > 0
    out = np.zeros_like(a); out[edge] = np.bincount(a[(a != 0) & dark], minlength=256).argmax()
    out[f] = np.repeat(np.array(band, np.uint8)[:, None], W, 1)[f]
    save('INTERFACE/TIME/TIME1', out)
    return count


def main():
    lines = (ROOT / 'data/images_ingame.tsv').read_text('utf-8').splitlines()
    with ProcessPoolExecutor(6) as ex:
        n = sum(ex.map(draw, lines, chunksize=4))
    print('关卡内菜单', n, '提示', messages())


if __name__ == '__main__':
    main()
