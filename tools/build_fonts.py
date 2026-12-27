"""从开源字体裁出游戏里用的三套字体：点阵小字、宋体、黑体。"""
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
from fontTools.ttLib import TTFont
from fontTools import subset
from fontTools.varLib import instancer

ROOT = Path(__file__).resolve().parent.parent
SRC, OUT = ROOT / 'build/fonts', ROOT / 'build/plugin'
JOBS = [('fusion-pixel-12px-monospaced-zh_hans.ttf', 'ClawCN Pixel', 'ClawCN-Pixel.ttf', None),
        ('NotoSerifSC-VF.ttf', 'ClawCN Serif', 'ClawCN-Serif.ttf', 700),
        ('NotoSansSC-VF.ttf', 'ClawCN Sans', 'ClawCN-Sans.ttf', 500)]


def charset():
    chars = set(range(0x20, 0x7F)) | set(range(0xA0, 0x100)) | set(map(ord, '·—‘’“”…、。《》〈〉「」『』【】！？，；：（）％～×→←↑↓☆★○●'))
    for hi in range(0xB0, 0xF8):            # GB2312 全部汉字，译文改动不必重裁字体
        for lo in range(0xA1, 0xFF):
            try:
                chars.add(ord(bytes([hi, lo]).decode('gb2312')))
            except UnicodeDecodeError:
                pass
    for f in (ROOT / 'data').glob('*.tsv'):
        chars |= {ord(c) for c in f.read_text('utf-8') if ord(c) > 0x7F}
    return chars


def build(job, chars):
    src, family, out, wght = job
    font = TTFont(SRC / src)
    if wght:
        font = instancer.instantiateVariableFont(font, {'wght': wght})
    opt = subset.Options()
    opt.layout_features = []
    opt.name_IDs = ['*']
    opt.notdef_outline = True
    opt.hinting = False
    s = subset.Subsetter(opt)
    s.populate(unicodes=chars)
    s.subset(font)
    name = font['name']
    for nid in (16, 17, 21, 22, 25):
        name.removeNames(nameID=nid)
    for nid, val in ((1, family), (2, 'Regular'), (3, family + ' 1.0'), (4, family), (6, family.replace(' ', '-'))):
        name.removeNames(nameID=nid)
        name.setName(val, nid, 3, 1, 0x409)
    font['OS/2'].usWeightClass = 400
    font['OS/2'].fsSelection = (font['OS/2'].fsSelection & ~0x21) | 0x40
    font['head'].macStyle = 0
    font.save(OUT / out)
    missing = [chr(c) for c in chars if c not in font.getBestCmap() and c > 0x4DFF]
    return f'{out} {(OUT / out).stat().st_size} 缺字 {"".join(missing[:60]) or "无"}'


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    chars = charset()
    with ProcessPoolExecutor(3) as ex:
        for line in ex.map(build, JOBS, [chars] * 3):
            print(line)


if __name__ == '__main__':
    sys.exit(main())
