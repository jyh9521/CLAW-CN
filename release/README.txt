《猫爪船长》简体中文汉化版
Captain Claw（1997）

版本：1.0.1
简体中文汉化：伯翎飞云（blog.blfy.cc）
项目地址：https://github.com/jyh9521/CLAW-CN

游戏、插件和汉化都已经装好，解压就能玩。


【包含内容】

- Claw v1.4.5.4 "CrazyHook"，含完整的 14 关
- 自制关卡合集，600 多关
- 能在游戏里播放的高清过场影片
- Widescreen 插件：宽屏画面
- Quick Saves 插件：快速存档和读档
- CAFTA Addon 1.0.0 插件：小地图、大地图、血条和镜头改进等
- 简体中文汉化


【开始游戏】

1. 把压缩包完整解压到一个普通文件夹。建议用英文路径，不要放在 Program Files 里。
2. 运行 CLAW.exe。
3. 自制关卡从"单人游戏"里的"载入自制关卡"进入。

适用于 Windows 10 和 Windows 11。


【被 Windows Defender 拦截怎么办】

CLAW.exe 可能会被 Windows Defender 当成恶意软件拦截或删除。原因是 CrazyHook 会在游戏运行时往内存里注入代码，这种做法容易触发杀毒软件。遇到拦截，请自行把游戏文件夹加入白名单：

1. 打开"Windows 安全中心"，进入"病毒和威胁防护"。
2. 在"病毒和威胁防护"设置下点"管理设置"，再到"排除项"里点"添加或删除排除项"。
3. 点"添加排除项"，选"文件夹"，选中游戏所在的文件夹。
4. 如果 CLAW.exe 已经被删除，重新解压一次。

只需排除这一个文件夹，不用关闭 Defender。原版发布站的说明（英文）：
https://captainclaw.net/en/support.html#malwarereports

加不加白名单由你自己决定。信不过的话，就别玩了。


【默认按键】

方向键        移动、攀爬、蹲下
空格          跳跃
Ctrl          近身攻击
Alt           远程攻击（手枪、魔法、炸药）
Shift         切换远程武器
Z             拾起、投掷
+ / -         扩大、缩小游戏画面
F1            帮助
F2 / F3       快速存档 / 快速读档
Tab           大地图
Alt+F1        CAFTA 设置菜单（进入关卡后使用）
Esc           跳过过场影片

Alt 也是远程攻击键，在关卡里按 Alt+F1 可能会顺手开一枪。想换键，可以在 CAFTA 设置菜单的"按键"页里改"自定义菜单"一项。

血条、首领血条、镜头改进和项链宝物补丁默认是关闭的，需要的话在 CAFTA 设置菜单里打开。


【汉化范围】

- 界面、对话框、游戏提示和制作人员名单
- 三个插件的菜单、大地图、提示和报错窗口
- 过场影片字幕，以及关卡内语音的字幕
- 带文字的图片：标题、菜单、载入图、藏宝图、帮助页、首领横幅、招牌和海报

语音保持英文。自制关卡只翻译屏幕提示，关卡名、作者名和自制图片保留原文。


【常用设置】

宽屏比例
  默认是 16:9。显示器是其他比例时，用记事本打开 Plugins\widescreen.lua，把第一行的 "16:9" 改成 "4:3"、"16:10"、"21:9" 或 "32:9"。

窗口和画面滤镜
  运行 cnc-ddraw config.exe 调整。

关闭字幕
  用记事本打开 Plugins\ClawCN\clawcn.ini，把 movie（过场）或 voice（关卡内语音）改成 0。

停用插件
  关闭游戏，把 Plugins 里对应的 .lua 文件移到别处。Widescreen 是 widescreen.lua，Quick Saves 是 QuickSaves.lua，CAFTA Addon 是 CAFTA_Addon.lua。


【已知问题】

- 有几句台词听不清，译文按最可能的内容处理。
- 过场影片画面里的英文标题没有改。
- 玩家名请先用英文，中文输入还没有测试。
- CAFTA 的小地图和血条颜色有时会变成黑白，这是插件本身的问题。
- CAFTA 的难度选择还没有做完，选了不起作用。

发现错字、漏译或显示问题，请到项目地址提交 issue，写明所在关卡或菜单，并附上截图。


【来源与致谢】

游戏          Monolith Productions，1997
CrazyHook     Zax37、cubuspl42、TSxD
cnc-ddraw     FunkyFr3sh
Widescreen    TSxD，Emoon 扩展了 21:9 和 32:9
Quick Saves   TSxD
CAFTA Addon   MaximTGMX
自制关卡      各关卡作者
整合版发布    The Claw Recluse（captainclaw.net）
简体中文汉化  伯翎飞云（blog.blfy.cc）

译文使用 CC BY-SA 4.0，汉化代码使用 MIT。游戏、插件和自制关卡的权利属于各自的权利人。
