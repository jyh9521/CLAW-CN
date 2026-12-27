"""用 CAFTA 自带的绘图代码离线画出它的菜单、大地图和首领血条，检查漏译和越界。

用法：python tests/cafta_layout.py [游戏目录]，图片写到 build/cafta/out。
"""
import re, shutil, subprocess, sys
from pathlib import Path
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
GAME = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'CLAW-1.4.5.4-Complete-Pack'
WORK = ROOT / 'build/cafta'
KEEP = re.compile(r'^(?:[RGB]: \d+|[\d.%]+|F\d+)$')     # 颜色分量和数字不用译


def messages():
    """三个插件里 MessageBox、TextOut 会显示的文字，运行时才知道的部分用 Zz9 代替。"""
    out = set()
    files = [GAME / 'Plugins' / n for n in ('CAFTA_Addon.lua', 'QuickSaves.lua', 'widescreen.lua')]
    files += [p for p in (GAME / 'Plugins/CAFTA_Modules').rglob('*.lua') if p.name != 'CADebug.lua']
    for f in files:
        src = re.sub(r'(?m)^\s*--.*$', '', f.read_text('cp1252'))
        for m in re.finditer(r'\b(MessageBoxA?|TextOut)\s*([("])', src):
            i, depth, args, quote, cur = m.end(2) - 1, 0, [], False, ''
            while i < len(src):
                c = src[i]
                quote ^= c == '"'
                if not quote:
                    depth += (c == '(') - (c == ')')
                    if depth == 1 and c == ',':
                        args.append(cur); cur = ''; i += 1; continue
                    if depth == 0:
                        cur += c
                        break
                cur += c
                i += 1
            for a in args + [cur]:
                if '"' not in a:
                    continue
                a = re.sub(r'string\.format\("[^"]*",[^)]*\)|tostring\([^)]*\)', 'x', a)
                parts = re.findall(r'"([^"]*)"|\.\.\s*([A-Za-z][\w.]*)', a)
                out.add(''.join(t if not v else 'Zz9' for t, v in parts))
    return sorted(x for x in out if x.strip())


def main():
    if WORK.exists():
        shutil.rmtree(WORK)
    (WORK / 'out').mkdir(parents=True)
    shutil.copytree(GAME / 'Plugins/CAFTA_Modules', WORK / 'Plugins/CAFTA_Modules')
    shutil.copytree(ROOT / 'build/plugin', WORK / 'Plugins/ClawCN')
    (WORK / 'Assets/GAME/MODULES').mkdir(parents=True)
    shutil.copy(GAME / 'Assets/GAME/MODULES/c_defs.lua', WORK / 'Assets/GAME/MODULES')
    for n in ('CrazyHookConsts.lua', 'LUA51.DLL', 'MSVCR120.DLL'):
        shutil.copy(GAME / n, WORK)
    (WORK / 'Plugins/ClawCN/clawcn.log').unlink(missing_ok=True)
    msgs = messages()
    (WORK / 'messages.txt').write_text('\n'.join(msgs) + '\n', 'cp1252', newline='\n')
    r = subprocess.run([ROOT / 'build/plugin_host.exe', 'LUA51.DLL', ROOT / 'tests/cafta_layout.lua'],
                       cwd=WORK, capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=60)
    bad = [x for x in r.stdout.splitlines() if x.startswith(('ERROR', 'BOX', 'lua error', 'no '))]
    if r.returncode:
        bad.append(f'宿主程序返回 {r.returncode}')
    rows = {tuple(x.split('\t')) for x in r.stdout.splitlines() if x.count('\t') == 6}
    for scr, lim, x, w, y, h, s in sorted(rows):
        if scr.startswith('confirm') and int(y) < 35:   # 确认框后面的标签条
            continue
        if int(x) + int(w) > int(lim) - 4:
            bad.append(f'越界 {scr}: {s!r} 右端 {int(x) + int(w)} > {lim}')
    log = (WORK / 'Plugins/ClawCN/clawcn.log').read_text('utf-8', 'replace')
    miss = sorted({m.strip() for m in re.findall(r'miss: (.*)', log) if not KEEP.match(m.strip())}
                  & ({x[6].strip() for x in rows} | {x.strip() for x in msgs}))     # 首领名字折行前会逐词量宽，没画出来的不算
    bad += [f'漏译 {m!r}' for m in miss]
    for f in (WORK / 'out').glob('*.raw'):
        Image.frombuffer('RGB', (864, 486), f.read_bytes(), 'raw', 'BGRX').save(f.with_suffix('.png'))
        f.unlink()
    print(f'界面 {len(list((WORK / "out").glob("*.png")))} 个，文字 {len({x[6] for x in rows})} 条，提示 {len(msgs)} 条，问题 {len(bad)} 条')
    for b in bad:
        print('  ', b)
    return bool(bad)


if __name__ == '__main__':
    sys.exit(main())
