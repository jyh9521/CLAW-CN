"""把 data/ 里的译文表汇总成游戏读取的 clawcn.txt 和校验用的 catalog.json。

用法：python tools/build_table.py [游戏目录]
检查：原文是否真的在游戏文件里、占位符是否对得上、有无重复、有无破折号。
"""
import hashlib, json, re, sys, wave
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GAME = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'CLAW-1.4.5.4-Complete-Pack'
DATA, OUT = ROOT / 'data', ROOT / 'build/plugin'
SPEC = re.compile(r'%(?:l?[dui]|[sc])')
problems = []


def esc(s):
    return s.replace('\\', '\\\\').replace('\n', '\\n').replace('\r', '\\r').replace('\t', '\\t')


def unesc(s):
    return re.sub(r'\\(.)', lambda m: {'n': '\n', 'r': '\r', 't': '\t'}.get(m[1], m[1]), s)


def rows(name, n):
    head = {}
    for i, line in enumerate((DATA / name).read_text('utf-8').splitlines(), 1):
        if line.startswith('#'):
            m = re.match(r'# resource=(\S+) context=(.*?) role=(\w+)', line)
            if m:
                head = dict(resource=m[1], context=m[2], role=m[3])
            continue
        if not line.strip():
            continue
        f = line.split('\t')
        if len(f) != n:
            problems.append(f'{name}:{i} 列数不对')
            continue
        yield i, head, f


def game_text():
    """所有会显示文字的来源，用来核对原文没有抄错。"""
    blob = [(GAME / 'CLAW.EXE').read_bytes()]
    blob += [p.read_bytes() for p in GAME.rglob('*') if p.suffix.lower() in ('.lua', '.txt') and p.is_file()]
    raw = b'\n'.join(blob)
    return raw, raw.replace(b'\r\n', b'\n').replace(b'\\n', b'\n')


def in_game(src, raws):
    if SPEC.search(src):            # 运行时拼出来的句子，逐段核对固定文字
        parts = [x.strip(' ,.:()[]>\n') for x in SPEC.split(src)]
        return all(len(x) < 3 or in_game(x, raws) for x in parts)
    forms = {src, src.strip(), src.replace('"', '\\"'), src.replace("'", "\\'")}
    return any(f.encode(enc, 'replace') in r for f in forms for enc in ('cp1252', 'utf-16-le') for r in raws)


def voice_files():
    """音效内容 -> 所有同内容文件的（资源名, 关卡, 毫秒）。"""
    by = {}
    for p in (GAME / 'Assets').rglob('*'):
        if p.suffix.lower() != '.wav' or 'SOUNDS' not in p.parts:
            continue
        rel = p.relative_to(GAME / 'Assets').parts
        k = rel.index('SOUNDS')
        top = rel[k - 1]
        m = re.fullmatch(r'LEVEL(\d+)', top)
        name = '_'.join(('LEVEL' if m else top,) + rel[k + 1:-1] + (p.stem,)).upper()
        by.setdefault(hashlib.sha256(p.read_bytes()).hexdigest(), []).append((name, int(m[1]) if m else 0, p))
    return by


def main():
    out, cat, seen = [], [], {}
    raws = game_text()

    def add(cid, res, ctx, role, src, dst):
        cat.append(dict(id=cid, resource=res, context=ctx, text_role=role, source=src,
                        source_sha256=hashlib.sha256(src.encode()).hexdigest(), target=dst,
                        disposition='keep_source' if src == dst else 'translated', review='reviewed',
                        review_source_sha256=hashlib.sha256(src.encode()).hexdigest(),
                        reason='专有名称，保持原文' if src == dst else ''))
        if '——' in dst:
            problems.append(f'{cid} 含破折号')

    missing = []
    for name in ('strings.tsv', 'credits.tsv'):
        for i, h, (s, d) in rows(name, 2):
            src, dst = unesc(s), unesc(d)
            cid = f'{name[:-4]}-{i:04d}'
            if src in seen:
                if name == 'strings.tsv':
                    problems.append(f'{cid} 与 {seen[src]} 重复')
                elif src != dst:
                    pass
                continue
            seen[src] = cid
            ns, nd = SPEC.findall(src), re.findall(r'%(?:l?[dui]|[sc]|[1-9])', dst)
            if len(ns) != len(nd) and not all(x[1:].isdigit() for x in nd):
                problems.append(f'{cid} 占位符数量不同：{s} / {d}')
            if not in_game(src, raws):
                missing.append(f'{cid}: {s}')
            add(cid, h.get('resource', name), h.get('context', ''), h.get('role', 'other'), src, dst)
            if src == dst and not ns:   # 模板即使不变，占位里的文字仍要继续查表
                continue
            if ns:
                q = SPEC.sub(lambda m: '%s' if m[0][-1] in 'sc' else '%i', src)
                lit = SPEC.sub('', src)
                if '%' in lit:
                    q = re.sub(r'%(?![si])', '%s', q)       # 原文里的百分号本身
                    problems.append(f'{cid} 占位与百分号混用，请人工确认：{q}')
                out.append(f'P\t{esc(q)}\t{esc(dst)}')
            else:
                out.append(f'E\t{esc(src)}\t{esc(dst)}')

    last = {}
    for i, h, (clip, a, b, s, d) in rows('movies.tsv', 5):
        a, b = round(float(a) * 1000), round(float(b) * 1000)
        if not a < b or a < last.get(clip, 0):
            problems.append(f'movies.tsv:{i} 时间重叠或颠倒')
        last[clip] = b
        cps = len(d) / ((b - a) / 1000)
        if cps > 12:
            problems.append(f'movies.tsv:{i} 每秒 {cps:.1f} 字，太快：{d}')
        out.append(f'C\t{clip}\t{a}\t{b}\t{esc(d)}')
        add(f'movie{clip}-{i:04d}', f'Data/CLAW{clip}', '过场动画对白', 'dialogue', s, d)

    files, nv = voice_files(), set()
    index = {(n, l): k for k, v in files.items() for n, l, _ in v}
    for i, h, (path, s, d) in rows('voices.tsv', 3):
        parts = path.split('/')
        if parts[0] == 'STATES':
            parts = parts[1:]
        m = re.fullmatch(r'LEVEL(\d+)', parts[0])
        key = ('_'.join(['LEVEL' if m else parts[0]] + parts[1:]), int(m[1]) if m else 0)
        if key not in index:
            problems.append(f'voices.tsv:{i} 找不到音效 {path}')
            continue
        add(f'voice-{i:04d}', f'Assets/{path}.WAV', '关卡内语音', 'dialogue', s, d)
        for name, lv, p in files[index[key]]:
            if (name, lv) in nv:
                continue
            nv.add((name, lv))
            with wave.open(str(p)) as w:
                ms = round(w.getnframes() * 1000 / w.getframerate())
            ms = max(ms + 500, 1200, len(d) * 110)
            pr = 2 if re.search(r'_(TRIGGER|STAGING|DEFEAT)|^BOOTY|CURSE|OMAR_0052001[45]', name) else 1
            out.append(f'V\t{name}\t{lv}\t{ms}\t{pr}\t{esc(d)}')

    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / 'clawcn.txt').write_text('\n'.join(out) + '\n', 'utf-8', newline='\n')
    doc = dict(schema_version=1, locale='zh-CN', source_revision='CrazyHook 1.4.5.4', strings=cat)
    (ROOT / 'build/catalog.json').write_text(json.dumps(doc, ensure_ascii=False, indent=1), 'utf-8')
    kinds = {k: sum(x[0] == k for x in out) for k in 'EPCV'}
    print('写出', kinds, '目录条目', len(cat))
    print(f'原文未在游戏文件中直接找到 {len(missing)} 条')
    for x in missing:
        print('  ', x)
    print(f'问题 {len(problems)} 条')
    for x in problems:
        print('  ', x)


if __name__ == '__main__':
    main()
