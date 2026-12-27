# 技术说明

## 显示模块

`src/plugin/ClawCN.lua` 由 CrazyHook 在启动时加载，再载入 `clawcn.dll`（源码 `src/clawcn.c`）。模块在内存里接管以下函数：

| 函数 | 用途 |
|---|---|
| `TextOutA`、`ExtTextOutA`、`GetTextExtentPoint32A`、`DrawTextA` | 画面上的文字和排版 |
| `MessageBoxA`、`SetDlgItemTextA`、`SetWindowTextA`、`DialogBoxParamA`、`CreateDialogIndirectParamA`、`CreateWindowExA`、`SendMessageA` | 对话框、列表和窗口标题 |
| `mciSendCommandA` | 过场影片的播放进度，用来显示字幕 |
| `CLAW.exe` 的 `0x4FC6B4`、`0x4B3DA0` | 查找和播放语音，用来显示关卡内字幕 |

最后两处先核对程序代码，不符就不接管，只是没有关卡内语音字幕。

`clawcn.txt` 由 `tools/build_table.py` 从 `data` 生成。各行的开头表示类型：`E` 整句，`P` 带 `%s`、`%i` 等占位符的句子，`C` 过场字幕，`V` 语音字幕。没有收录的文字按原样显示。

字幕画在游戏窗口上方的独立窗口里。整合版默认的无边框全屏可以显示，独占全屏下可能看不到。

## 图片

| 脚本 | 内容 |
|---|---|
| `draw_menu.py`、`draw_ingame.py` | 主菜单、关卡内菜单和提示 |
| `draw_banner.py` | 首领横幅、结算标签 |
| `draw_loading.py`、`draw_map.py` | 载入图、藏宝图 |
| `draw_title.py`、`draw_sign.py` | 标题、帮助页、招牌、海报、绶带 |

PCX 和 PID 的读写在 `tools/pcx.py`，写出时沿用原文件的文件头和调色板。标题和部分招牌的背景用 LaMa 模型补全，脚本是 `tools/lama.py`，模型 `lama_fp32.onnx` 需要另外准备，输入为 512×512。

## 安装程序

`src/installer/core.cpp` 负责文件操作：先核对 `CLAW.exe` 和每张原图的 SHA-256，把全部内容写在目标旁边并核对，备份原图，写好安装记录后才逐个替换。中途失败会退回，中途断电后可以再次安装或卸载。图片以差异形式存放，格式见 `tools/delta.py`。

## 构建

把整合版放在仓库根目录的 `CLAW-1.4.5.4-Complete-Pack`。字体放进 `build/fonts`，文件名见 `tools/build_fonts.py` 和各绘图脚本。以下命令在仓库根目录的 PowerShell 里运行：

```powershell
python -m pip install -r requirements.txt
$env:PYTHONUTF8 = 1
tools\build_dll.cmd
python tools/build_fonts.py
python tools/build_table.py
python tools/draw_menu.py
python tools/draw_ingame.py
python tools/draw_banner.py
python tools/draw_loading.py
python tools/draw_title.py mask
python tools/lama.py <lama_fp32.onnx> build/plates
python tools/draw_title.py draw
python tools/draw_map.py
python tools/draw_sign.py mask
python tools/lama.py <lama_fp32.onnx> build/plates_sign
python tools/draw_sign.py draw
python tools/check_images.py
python tools/draw_installer.py 0.9.1 build/installer
python tools/build_installer.py 0.9.1
```

`build_installer.py` 会运行安装测试，再把安装程序写到 `dist`。`python tools/review.py` 生成图片对照页，里面有原版画面，只在本机使用。
