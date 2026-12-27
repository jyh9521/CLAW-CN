# 技术说明

## 显示模块

`src/plugin/ClawCN.lua` 由 CrazyHook 在启动时加载，再载入 `clawcn.dll`（源码 `src/clawcn.c`）。模块在内存里接管以下函数：

| 函数 | 用途 |
|---|---|
| `TextOutA`、`ExtTextOutA`、`GetTextExtentPoint32A`、`DrawTextA` | 画面上的文字和排版 |
| `MessageBoxA`、`SetDlgItemTextA`、`SetWindowTextA`、`DialogBoxParamA`、`CreateDialogIndirectParamA`、`CreateWindowExA`、`SendMessageA` | 对话框、列表和窗口标题 |
| `mciSendCommandA` | 过场影片的播放进度，用来显示字幕 |
| `CLAW.exe` 的 `0x4FC6B4`、`0x4B3DA0` | 查找和播放语音，用来显示关卡内字幕 |
| `CLAW.exe` 的 `0x4C8550` | 推进角色动画，用来判断是哪个角色在说话，并让字幕跟着角色移动 |

最后三处先核对程序代码，不符就不接管，只是没有关卡内语音字幕。

`clawcn.txt` 由 `tools/build_table.py` 从 `data` 生成。各行的开头表示类型：`E` 整句，`P` 带 `%s`、`%i` 等占位符的句子，`C` 过场字幕，`V` 语音字幕。没有收录的文字按原样显示。占位符里的文字会继续查表，所以 `[X] %s` 这类译文与原文相同的模板也要写进表里。

中文字体的上沿比原字体高，`TextOutA` 画译文时按原字体的基线对齐，行高也按原字体返回，插件自己算的行距和按钮居中不受影响。

游戏没有选字体的地方用系统默认字体，按 16 像素高排版。屏幕缩放比例大于 100% 时这种字体会放大，英文版也会因此被截断。模块遇到它时一律按 16 像素高处理，没有译文的玩家名也一样。

对话框的尺寸由字号换算，同样会随屏幕缩放放大，超出游戏画面。`fit_dialog` 在对话框初始化之前按 100% 缩放时的尺寸重新排版，用 12 像素字，放不下的标签向两边的空白处放宽，复选框和单选框按 13 像素自己画。

CAFTA Addon 的界面用 `python tests/cafta_layout.py` 离线检查。它用游戏自带的 LuaJIT 运行插件的绘图代码，把菜单各页、确认框、大地图和首领血条画成图片，放在 `build/cafta/out`，并报告漏译和超出边框的文字。

字幕画在游戏窗口上方的独立窗口里，最多同时显示 4 句。画面放大组件（cnc-ddraw）会让 `GetClientRect` 返回游戏自己的分辨率，窗口的实际大小从 `GetWindowInfo` 取。说话的角色从播放语音的代码位置和当前正在推进动画的对象判断，坐标减去镜头位置再换算到屏幕上；找不到角色的语音显示在画面底部。整合版默认的无边框全屏可以显示，独占全屏下可能看不到。

`build/test_harness.exe` 是离线检查程序，不启动游戏。它按当前屏幕的缩放比例画出全部对话框，报告放不下的文字；再模拟 3840x2160 的窗口和 864x486 的游戏分辨率，检查字幕的位置、跟随和避让。

## 图片

| 脚本 | 内容 |
|---|---|
| `draw_menu.py`、`draw_ingame.py` | 主菜单、关卡内菜单和提示 |
| `draw_banner.py` | 首领横幅、结算标签 |
| `draw_loading.py`、`draw_map.py` | 载入图、藏宝图 |
| `draw_title.py`、`draw_sign.py` | 标题、帮助页、招牌、海报、绶带 |

PCX 和 PID 的读写在 `tools/pcx.py`，写出时沿用原文件的文件头和调色板。标题、藏宝图、招牌和海报的背景用 LaMa 模型补全，代码在 `tools/lama.py`，由各绘图脚本调用。模型 `lama_fp32.onnx` 需要另外准备，放在 `build/models`，也可以用环境变量 `LAMA_MODEL` 指定位置。补过的图块存放在 `build/tiles`，再次运行时直接使用。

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
python tools/draw_map.py
python tools/draw_title.py
python tools/draw_sign.py
python tools/check_images.py
python tools/draw_installer.py 0.9.4 build/installer
python tools/build_installer.py 0.9.4
```

标题的地图线条取自重画后的藏宝图，所以 `draw_map.py` 要先运行。`build_installer.py` 会运行安装测试，再把安装程序写到 `dist`。`python tools/review.py` 生成图片对照页，里面有原版画面，只在本机使用。
