"""把原版压缩包、三个插件和汉化组装成整合包，再压缩并校验。

用法：build_bundle.py 版本号 原版压缩包所在目录
目录里要有 captainclaw.net 的整合版和 Widescreen、Quick Saves、CAFTA Addon 四个压缩包，文件名保持原样。
先运行 build_installer.py，汉化用它生成的 payload 安装。
"""
import hashlib
import os
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WORK, INSTALLER = ROOT / 'build/bundle', ROOT / 'build/installer'
TAR = Path(os.environ['SystemRoot']) / 'System32/tar.exe'
INPUTS = {   # 压缩包: (SHA-256, 解压到)
    'CLAW-1.4.5.4-Complete-Pack.zip': ('f74f908527e5c11f04682d6c944c76dd86d6926d5465e76f7093c7da39180eb7', 'base'),
    'claw_widescreen_crazyhook_plugin.7z': ('3653a3090d4396a1a464a82bb9a012f9dfe00e12606ca1cccbe74cfd034a1ef0', 'wide'),
    'claw_quicksaves_crazyhook_plugin.zip': ('d89e6af737538419750a0725b2c0f6d7377596f39464e43e090ff5fcecef80c2', 'saves'),
    'claw_cafta_crazyhook_plugin.zip': ('f7e679c773e121922e68b768b4a7e3dcabebf649c627e6848942f0ed20714fb3', 'cafta'),
}
STORED = {'.zip', '.avi'}


def copy(src, dst, *skip):
    r = subprocess.run(['robocopy', str(src), str(dst), '/E', '/MT:16', '/NFL', '/NDL', '/NJH', '/NJS', '/NP', *skip], stdout=subprocess.DEVNULL)
    if r.returncode >= 8:
        raise RuntimeError(f'复制失败：{src}')


def digest(p):
    with open(p, 'rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def main(version, inputs):
    shutil.rmtree(WORK, ignore_errors=True)
    for name, (sha, to) in INPUTS.items():
        if digest(Path(inputs) / name) != sha:
            raise RuntimeError(f'{name} 与记录的不同')
        (WORK / to).mkdir(parents=True)
        with open(Path(inputs) / name, 'rb') as f:              # 走标准输入，路径里有中文也能解
            subprocess.run([str(TAR), '-xf', '-', '-C', str(WORK / to)], stdin=f, check=True)
    out = WORK / f'Captain-Claw-CN-{version}'
    copy(WORK / 'base/CLAW-1.4.5.4', out, '/XD', '.vscode')
    copy(WORK / 'wide', out)                                    # 按插件说明解压到游戏目录，会换掉 ddraw.dll
    copy(WORK / 'saves', out / 'Plugins')
    copy(WORK / 'cafta/Assets', out / 'Assets')
    copy(WORK / 'cafta', out / 'Plugins', '/XD', 'Assets', '/XF', 'README_Necklace.txt')
    subprocess.run([str(INSTALLER / 'package_test.exe'), str(out), str(INSTALLER / 'payload.cab'), str(INSTALLER / 'payload.txt'), 'keep'], check=True)
    text = (ROOT / 'release/README.txt').read_text('utf-8-sig')
    if f'版本：{version}\n' not in text:
        raise RuntimeError('README.txt 里的版本号不对')
    (out / 'README.txt').write_text(text, 'utf-8-sig', newline='\r\n')

    files = sorted(p for p in out.rglob('*') if p.is_file())
    bundle = ROOT / f'dist/《猫爪船长》简体中文汉化版_v{version}.zip'
    with zipfile.ZipFile(bundle, 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for p in files:
            z.write(p, p.relative_to(WORK).as_posix(), zipfile.ZIP_STORED if p.suffix.lower() in STORED else None)
    with zipfile.ZipFile(bundle) as z:
        bad = z.testzip()
        if bad or len(z.namelist()) != len(files):
            raise RuntimeError(f'压缩包有损坏：{bad}')
    print(len(files), '个文件', bundle.stat().st_size, digest(bundle))


if __name__ == '__main__':
    main(*sys.argv[1:3])
