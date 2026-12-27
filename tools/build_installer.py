"""打包单文件安装程序，并在临时目录里测试安装、更新、卸载。

用法：build_installer.py 版本号 [游戏目录]
先运行 build_dll.cmd、build_fonts.py、build_table.py、各 draw_*.py 和 draw_installer.py。
"""
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import delta

ROOT = Path(__file__).resolve().parent.parent
WORK, IMAGES, PLUGIN = ROOT / 'build/installer', ROOT / 'build/images', ROOT / 'build/plugin'
EXE = '33cf6e2663823f073d769c3d05a1ad5e13e3e4993ad2cb6822617737395004c6'
LABELS = '安装更新修复卸载关闭改伯翎飞云'
VS = Path(os.environ['ProgramFiles(x86)']) / 'Microsoft Visual Studio/2022/BuildTools/VC/Auxiliary/Build/vcvarsall.bat'


def sha(b):
    return hashlib.sha256(b).hexdigest()


def pack(name, version, exe, files):
    """files：[(游戏内路径, 新内容, 原内容或 None)]。写出 name.cab 和 name.txt。"""
    parts = WORK / (name + '-parts')
    shutil.rmtree(parts, ignore_errors=True); parts.mkdir(parents=True)
    lines, ddf = [version, exe], ['.Set CabinetNameTemplate=%s.cab' % name, '.Set DiskDirectoryTemplate="%s"' % WORK, '.Set MaxDiskSize=0',
                                  '.Set Cabinet=on', '.Set Compress=on', '.Set CompressionType=LZX', '.Set CompressionMemory=21',
                                  '.Set InfFileName=nul', '.Set RptFileName=nul']
    with ProcessPoolExecutor(6) as ex:
        data = list(ex.map(encode, files, chunksize=8))
    for i, ((path, new, old), d) in enumerate(zip(files, data)):
        lines.append('%s %s %s' % (sha(new), sha(old) if old is not None else '-', path.replace('/', '\\')))
        (parts / f'f{i:03d}').write_bytes(d)
        ddf.append('"%s" f%03d' % (parts / f'f{i:03d}', i))
    (WORK / (name + '.ddf')).write_text('\n'.join(ddf) + '\n', encoding='mbcs')
    subprocess.run(['makecab', '/F', str(WORK / (name + '.ddf'))], check=True, stdout=subprocess.DEVNULL)
    (WORK / (name + '.txt')).write_bytes(('\n'.join(lines) + '\n').encode('ascii'))


def encode(f):
    return f[1] if f[2] is None else delta.encode(f[2], f[1])


def compile_all():
    flags = '/nologo /std:c++17 /W4 /WX /O2 /MT /EHsc /utf-8 /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0601'
    libs = 'gdiplus.lib user32.lib gdi32.lib advapi32.lib ole32.lib shell32.lib setupapi.lib bcrypt.lib'
    src, tests = ROOT / 'src/installer', ROOT / 'tests'
    (WORK / 'build.cmd').write_text('\n'.join((
        '@echo off', f'call "{VS}" x86 >nul 2>nul || exit /b 1',
        f'rc /nologo /i "{WORK}" /i "{src}" /fo installer.res "{src / "installer.rc"}" || exit /b 1',
        f'cl {flags} "{src / "core.cpp"}" "{src / "main.cpp"}" installer.res /Fe:installer.exe /link /SUBSYSTEM:WINDOWS,6.01 /MANIFEST:NO {libs} || exit /b 1',
        f'cl {flags} "{src / "core.cpp"}" "{tests / "installer_test.cpp"}" /Fe:installer_test.exe /link /MANIFEST:EMBED {libs} || exit /b 1',
        f'cl {flags} "{src / "core.cpp"}" "{tests / "package_test.cpp"}" /Fe:package_test.exe /link /MANIFEST:EMBED {libs} || exit /b 1')) + '\n', encoding='mbcs')
    r = subprocess.run(['cmd', '/d', '/c', str(WORK / 'build.cmd')], cwd=WORK, capture_output=True)
    if r.returncode:
        sys.exit('编译失败\n' + r.stdout.decode('mbcs', 'replace') + r.stderr.decode('mbcs', 'replace'))


def small():
    a, x, c = b'original A ' + b'a' * 5000, b'original X ' + b'x' * 3000, b'original C'
    exe = sha(b'game')
    pack('v1', '1', exe, [('Plugins/ClawCN.lua', b'plugin 1', None), ('Plugins/ClawCN/clawcn.ini', b'[subtitles]', None), ('Plugins/ClawCN/old.ttf', b'font', None),
                          ('Assets/A.PCX', b'new A ' + b'a' * 5000, a), ('Assets/C.PID', b'new C', c), ('Assets/XR/X.PCX', b'new X ' + b'x' * 3000, x)])
    pack('v2', '2', exe, [('Plugins/ClawCN.lua', b'plugin 2', None), ('Plugins/ClawCN/clawcn.ini', b'[subtitles] 2', None),
                          ('Assets/A.PCX', b'newer A ' + b'a' * 5000, a), ('Assets/XR/X.PCX', b'new X ' + b'x' * 3000, x)])
    with tempfile.TemporaryDirectory() as t:
        subprocess.run([WORK / 'installer_test.exe', t, *(WORK / n for n in ('v1.cab', 'v1.txt', 'v2.cab', 'v2.txt'))], check=True)


def whole(game, files):
    """成品装进原图副本再卸载，首尾逐文件比对。"""
    with tempfile.TemporaryDirectory() as t:
        t = Path(t)
        for r in ['CLAW.exe', 'CrazyHook.lua', 'Plugins/widescreen.lua'] + [f[0] for f in files if f[2] is not None]:
            (t / r).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(original(game, r), t / r)
        snap = lambda: {p.relative_to(t): sha(p.read_bytes()) for p in t.rglob('*') if p.is_file()}
        before = snap()
        subprocess.run([WORK / 'package_test.exe', t, WORK / 'payload.cab', WORK / 'payload.txt'], check=True)
        if snap() != before or any(p.is_dir() and not any(p.iterdir()) for p in t.rglob('*')):
            sys.exit('卸载后与安装前不一致')


def original(game, path):
    """游戏里装过汉化时，从备份里取原图。"""
    kept = game / 'Plugins/ClawCN/original' / path
    return kept if kept.exists() else game / path


def main():
    version = sys.argv[1]
    game = Path(sys.argv[2]) if len(sys.argv) > 2 else ROOT / 'CLAW-1.4.5.4-Complete-Pack'
    if sha((game / 'CLAW.exe').read_bytes()) != EXE:
        sys.exit('CLAW.exe 不是支持的版本')
    WORK.mkdir(parents=True, exist_ok=True)
    licences = '\n\n'.join(p.read_text('utf-8').strip() for p in sorted((ROOT / 'fonts').glob('*-OFL.txt')))
    files = [('Plugins/ClawCN.lua', (ROOT / 'src/plugin/ClawCN.lua').read_bytes(), None),
             ('Plugins/ClawCN/clawcn.ini', (ROOT / 'src/plugin/clawcn.ini').read_bytes(), None),
             ('Plugins/ClawCN/licenses.txt', licences.encode('utf-8'), None)]
    files += [('Plugins/ClawCN/' + n, (PLUGIN / n).read_bytes(), None) for n in ('clawcn.dll', 'clawcn.txt', 'ClawCN-Pixel.ttf', 'ClawCN-Serif.ttf', 'ClawCN-Sans.ttf')]
    for p in sorted(IMAGES.rglob('*')):
        if p.is_file():
            r = p.relative_to(IMAGES).as_posix()
            files.append((r, p.read_bytes(), original(game, r).read_bytes()))
    subprocess.run([sys.executable, '-m', 'fontTools.subset', str(ROOT / 'build/fonts/ZCOOLXiaoWei-Regular.ttf'), '--text=' + LABELS,
                    '--output-file=' + str(WORK / 'label.ttf'), '--name-IDs=*'], check=True)
    shutil.copyfile(PLUGIN / 'ClawCN-Serif.ttf', WORK / 'text.ttf')
    (WORK / 'version.h').write_text('#define VERSION_NUMBERS %s\n#define VERSION_TEXT "%s"\n' % (','.join((version.split('.') + ['0'] * 4)[:4]), version))
    pack('payload', version, EXE, files)
    compile_all()
    small()
    whole(game, files)
    out = ROOT / 'dist' / f'《猫爪船长》简体中文汉化补丁_v{version}.exe'
    out.parent.mkdir(exist_ok=True)
    shutil.copy2(WORK / 'installer.exe', out)
    print(f'{out.name}，{len(files)} 个文件，{out.stat().st_size} 字节，SHA-256 {sha(out.read_bytes())}')


if __name__ == '__main__':
    main()
