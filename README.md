# 《猫爪船长》简体中文汉化

《猫爪船长》（Captain Claw，1997）的简体中文汉化，用于 [captainclaw.net](https://captainclaw.net/en/downloads.html) 的 Claw v1.4.5.4 “CrazyHook” 整合版。

> [!NOTE]
> 当前版本 1.0.1，汉化补丁在 [Releases](https://github.com/jyh9521/CLAW-CN/releases) 下载。已在游戏里走完第 1 至 14 关，已完成的检查和游戏内检查步骤见[验收记录](docs/ACCEPTANCE.md)。

## 两种形式

- **整合包**：原版整合版、Widescreen、Quick Saves、CAFTA Addon 和汉化都已装好，解压就能玩。包内说明见 [README.txt](release/README.txt)。
- **汉化补丁**：装到自己已有的游戏里，步骤如下。

## 安装补丁

1. 先启动一次英文版，确认能进主菜单，然后退出。
2. 运行 `CLAW_CN_1.0.1.exe`，选择有 `CLAW.exe` 的游戏目录，点“安装”。
3. 照常启动游戏。

安装程序是单个文件，不需要管理员权限，也不用联网。它对游戏目录的改动：

- 添加 `Plugins\ClawCN.lua` 和 `Plugins\ClawCN` 目录（显示模块、译文、字体、设置和安装记录）。
- 替换 `Assets` 里 515 张带文字的图片，原图备份在 `Plugins\ClawCN\original`。没有装宽屏插件时，宽屏图片会跳过；以后装了宽屏插件，再运行安装程序点“修复”。
- `CLAW.exe`、`CLAW.REZ` 和其他插件不改动。

卸载时再次运行安装程序，点“卸载”，原图会全部还原。安装后被别的程序改过的文件保持不动。

## 汉化范围

- 界面、对话框、游戏提示和制作人员名单
- CAFTA Addon 1.0.0、Widescreen 和 Quick Saves 三个插件的菜单、大地图、首领血条、提示和报错窗口
- 9 段过场影片的字幕，162 句
- 关卡内语音的字幕，显示在说话的角色头顶；过关后藏宝图画面的旁白显示在画面底部
- 带文字的图片：标题、菜单、载入图、藏宝图、帮助页、首领横幅，以及关卡里的招牌和通缉海报，标准画面和四种宽屏比例都有

补丁只带这三个插件的译文，不带插件本身。插件要放在 `Plugins` 目录里：CAFTA Addon 的 `CAFTA_Addon.lua` 和 `CAFTA_Modules` 也是如此，先装补丁还是先装插件都可以。

CAFTA Addon 的设置菜单默认按 Alt+F1 打开，而 Alt 也是游戏的开枪键。想换键时，在它的按键页里点“自定义菜单”一项，再按新的键；也可以关闭游戏，把 `Plugins\CAFTA_Modules\CAFTAConfig.cfg` 里的 `Custom Menu:ALT + F1;` 改成 `Custom Menu:F1;`。设为单独的 F1 时，关卡里按 F1 只打开这个菜单，游戏自己的帮助页从菜单里的“帮助”进入。

语音保持英文。整合版附带的自制关卡只翻译屏幕提示，关卡名、作者名和自制图片保留原文。其余见[已知问题](docs/KNOWN_ISSUES.md)。

不想看字幕时，把 `Plugins\ClawCN\clawcn.ini` 里的 `movie`（过场）或 `voice`（关卡内语音）改成 0。

## 做法

- 原版用系统的单字节文字函数画字。汉化作为 CrazyHook 插件加载，在内存里接管这些函数，查到译文就换成中文来画，不修改程序文件。
- 三套字体对应原版的三种用途：点阵小字用 Fusion Pixel，衬线字用思源宋体，黑体用思源黑体。
- 图片由脚本改画：先抹掉原来的字并补全背景，再按原图的字形、颜色、描边和光影写上中文，沿用原图的调色板。安装程序里只有与原图的差异，画面从玩家自己的游戏里读取。

细节见[技术说明](TECHNICAL.md)。

## 从源码构建

步骤见[技术说明](TECHNICAL.md#构建)。需要 Windows、Python 3.12 以上和 Visual Studio 2022 生成工具（x86 C++）。

## 许可

代码使用 [MIT](LICENSE)，译文使用 [CC BY-SA 4.0](LICENSE-translations.md)，字体的 OFL 许可证在 `fonts` 目录。游戏本身及其文字、图片、语音的权利属于各自的权利人，仓库里没有游戏文件。`data` 里的英文原文只用来与游戏文字对应。
