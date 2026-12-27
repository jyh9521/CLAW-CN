"""生成图片对照页 build/图片对照.html：左边原图，右边改画。页面里有原版画面，只在本机看，不要发布。"""
import base64
import html
import io
import re
import sys
from pathlib import Path

import numpy as np
from PIL import Image

from pcx import read_pcx, read_pid

ROOT = Path(__file__).resolve().parent.parent
GAME = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'CLAW-1.4.5.4-Complete-Pack'
OUT = ROOT / 'build/images'
GROUPS = [('标题、菜单背景、帮助页', r'STATES/(ATTRACT|RACING|MENU|HELP|SPLASH)/SCREENS'), ('载入图', r'LEVEL\d+/SCREENS'), ('藏宝图', r'BOOTY/SCREENS'),
          ('招牌和海报', r'LEVEL\d+/(IMAGES/(?!BOSSNAME)|TILES)'), ('首领横幅', r'BOSSNAME'), ('结算画面', r'BOOTY/IMAGES'),
          ('主菜单', r'MENU/IMAGES'), ('关卡内菜单', r'(INGAME|GAMEOVER)MENU'), ('关卡内提示和绶带', r'GAME/IMAGES')]


def picture(path, rel):
    if rel.upper().endswith('.PCX'):
        idx, pal = read_pcx(path)
        return Image.fromarray(pal[idx])
    idx, pal = read_pid(path)
    if pal is None:
        if '/BOOTY/' in rel:
            pal = read_pcx(GAME / 'Assets/STATES/BOOTY/SCREENS/001MAP.PCX')[1]
        else:
            n = re.search(r'/LEVEL(\d+)/', rel)
            raw = (GAME / f'Assets/LEVEL{n[1] if n else 1}/PALETTES/MAIN.PAL').read_bytes()
            pal = np.frombuffer(raw[:768], np.uint8).reshape(256, 3)
    rgb = pal[idx].copy()
    rgb[idx == 0] = (92, 92, 110)
    return Image.fromarray(rgb)


def tag(im):
    b = io.BytesIO()
    if im.width >= 500:
        im.save(b, 'JPEG', quality=84); kind = 'jpeg'
    else:
        im.save(b, 'PNG'); kind = 'png'
    zoom = 1 if im.width >= 300 else 2
    return f'<img width="{im.width * zoom}" src="data:image/{kind};base64,{base64.b64encode(b.getvalue()).decode()}">'


def main():
    files = sorted((p.relative_to(OUT).as_posix() for p in OUT.rglob('*') if p.is_file()), key=lambda r: [int(t) if t.isdigit() else t for t in re.split(r'(\d+)', r)])
    wide = [r for r in files if '/XR/' in r]
    left, body, nav = [r for r in files if '/XR/' not in r], [], []
    for i, (name, pat) in enumerate(GROUPS):
        mine = [r for r in left if re.search(pat, r)]
        left = [r for r in left if r not in mine]
        rows = ''.join(f'<figure><div>{tag(picture(GAME / r, r))}{tag(picture(OUT / r, r))}</div><figcaption>{html.escape(r[7:])}</figcaption></figure>' for r in mine)
        nav.append(f'<a href="#g{i}">{name}（{len(mine)}）</a>')
        body.append(f'<h2 id="g{i}">{name}（{len(mine)}）</h2><section>{rows}</section>')
    assert not left, left
    page = f'''<!doctype html><html lang="zh-CN"><meta charset="utf-8"><title>《猫爪船长》图片对照</title><style>
body{{margin:0;background:#1d1a17;color:#eadfc8;font:15px/1.6 "Microsoft YaHei UI",sans-serif}}
header{{position:sticky;top:0;background:#2b2119;padding:10px 20px;border-bottom:1px solid #6b4a24}}
h1{{font-size:20px;margin:0}} a{{color:#f0c060;margin-right:14px;white-space:nowrap}} h2{{margin:28px 20px 8px;scroll-margin-top:170px}}
section{{display:flex;flex-wrap:wrap;gap:14px;padding:0 20px}} figure{{margin:0;background:#2a2521;padding:8px;border-radius:6px}}
figure div{{display:flex;gap:8px;align-items:center}} img{{max-width:calc(50% - 4px);height:auto;image-rendering:pixelated}} figcaption{{font-size:12px;color:#a89a80}}
</style><header><h1>《猫爪船长》图片对照：左原图，右改画</h1>{"".join(nav)}<br>宽屏版本 {len(wide)} 张与标准画面画法相同，没有列出。</header>{"".join(body)}</html>'''
    out = ROOT / 'build/图片对照.html'
    out.write_text(page, 'utf-8')
    print(out.name, len(files) - len(wide), len(wide), out.stat().st_size)


if __name__ == '__main__':
    main()
