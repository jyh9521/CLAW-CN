-- 不启动游戏，用 CAFTA 自己的绘图代码画出每个界面，记下每条文字的位置和宽度。
-- 由 cafta_layout.py 准备目录并运行；每行输出：界面、可用右边界、x、宽、原文
ffi, bit = require 'ffi', require 'bit'
local raw = ffi
dofile 'CrazyHookConsts.lua'
dofile 'Assets\\GAME\\MODULES\\c_defs.lua'
package.path = '.\\?.lua;'
ffi.cdef [[ int clawcn_init(int); void* CreateFileA(const char*, unsigned, unsigned, void*, unsigned, unsigned, void*); ]]
local cn = ffi.load '.\\Plugins\\ClawCN\\clawcn.dll'

local screen, limit, log = '', 540, {}
local C = setmetatable({}, { __index = function(_, k)
	if k == 'TextOutA' then
		return function(dc, x, y, s, n)
			local z = raw.new 'SIZE[1]'
			raw.C.GetTextExtentPoint32A(dc, s, n, z)
			log[#log + 1] = table.concat({ screen, limit, x, z[0].cx, y, z[0].cy, s }, '\t')
			return raw.C.TextOutA(dc, x, y, s, n)
		end
	end
	return raw.C[k]
end })
local boss_color = raw.new('int[1]', 40)
ffi = setmetatable({ C = C, cast = function(t, v)
	if v == 0x52ABF0 then return boss_color end -- 首领血条颜色在游戏进程里的地址
	return raw.cast(t, v)
end }, { __index = raw })

local W, H = 864, 486
PlayAreaRect = raw.new('Rect', { 0, 0, W - 1, H - 1 })
local boxes = {}
function MessageBox(t, c) boxes[#boxes + 1] = tostring(t) end
function TextOut(t) end
local clock = 10000
function GetTicks() return clock end
function GetKeyInput() return false end
function GetMouseWheelEvent() return 0 end
function ChangeResolution() end
function GetClaw() return { X = 6400, Y = 3200, MoveRect = { Left = -20, Top = -50, Right = 20, Bottom = 50 } } end
function GetMainPlane() return { Width = 200, Height = 100, GetTile = function(_, x, y) return (x * 7 + y * 3) % 6 end } end
function GetTileA(i) return { Type = 1, Attribute = i } end
function Game(_, _, i) return i == 16 and 6000 or 3000 end
function GetCurrentPalette()
	return setmetatable({}, { __index = function(_, i) return { Red = i % 256, Green = i * 5 % 256, Blue = i * 9 % 256 } end })
end
TileType = TileType or { Single = 1, Double = 2 }

local mdl = 'Plugins.CAFTA_Modules.'
CAFTA = { VERSION = '1.0.0', Config = {}, Variables = { LevelData = 1 }, TextDrawQueue = {}, Tools = {}, ToolOwned = {}, Fonts = {}, Keybinds = {}, DefaultKeybinds = {} }
VKey.MOUSE4, VKey.MOUSE5 = 5, 6
CAFTA.Defaults = require(mdl .. 'CADefaults')
CAFTA.ExtraDefs = require(mdl .. 'CAExtraCDefs')
CAFTA.Setters = { SetInput = function() end }
raw.C.AddFontResourceExA('Plugins/CAFTA_Modules/FONTS/bookman old style.ttf', 0x10, nil)
raw.C.AddFontResourceExA('Plugins/CAFTA_Modules/FONTS/BOOKOS.TTF', 0x10, nil)
CAFTA.Fonts[9] = raw.C.CreateFontA(-16, 0, 0, 0, 550, 0, 0, 0, 1, 8, 0, 5, 2, 'Bookman Old Style')
if arg_english ~= true then cn.clawcn_init(3) end

local screenDC = raw.C.GetDC(nil)
local mem = raw.C.CreateCompatibleDC(raw.cast('int', screenDC))
local bi = raw.new 'BITMAPINFO'
bi.bmiHeader.biSize, bi.bmiHeader.biWidth, bi.bmiHeader.biHeight = raw.sizeof 'BITMAPINFOHEADER', W, -H
bi.bmiHeader.biPlanes, bi.bmiHeader.biBitCount = 1, 32
local bits = raw.new 'void*[1]'
local bmp = raw.C.CreateDIBSection(screenDC, bi, 0, bits, nil, 0)
local hdc = raw.cast('int', mem)
raw.C.SelectObject(hdc, bmp)
local bg = raw.C.CreateSolidBrush(0x705030)

local function shot(name, right, draw)
	screen, limit = name, right
	raw.C.FillRect(hdc, raw.new('Rect', { 0, 0, W, H }), bg)
	local ok, err = pcall(draw)
	if not ok then print('ERROR', name, err) end
	raw.C.BitBlt(hdc, 0, 0, 1, 1, mem, 0, 0, 0xCC0020)
	local f = io.open('out\\' .. name .. '.raw', 'wb')
	f:write(raw.string(bits[0], W * H * 4)); f:close()
end

CAFTA.Camera = { Settings = { ImprovedCamera = true, Lookahead = true, LookaheadDistance = 64, LookaheadIdleTime = 5, Catchup = true, RealDt = true } }
local menu = require(mdl .. 'MENU/CAMenu')
CAFTA.Menu = menu
for _, t in ipairs(menu.Tabs) do t.Init = nil end
for a, k in pairs(CAFTA.Defaults.Keybinds) do CAFTA.Keybinds[a] = VKey[k] or k end
local eng = { ['MOVE LEFT'] = 0x25, ['MOVE RIGHT'] = 0x27, ['MOVE UP'] = 0x26, ['MOVE DOWN'] = 0x28, JUMP = 0x20, ['PRIMARY ATTACK'] = 0x11,
	['SECONDARY ATTACK'] = 0x12, ['SWITCH WEAPON'] = 0xFF, LIFT = 0x5A, PISTOL = 1, MAGIC = 2, DYNAMITE = 4, SPECIAL = 5 }
for a, k in pairs(eng) do CAFTA.Keybinds[a] = k end
menu:Init()
menu.IsOpen = true
local names = { 'graphics', 'camera', 'difficulty', 'keybinds', 'patches' }
for i, n in ipairs(names) do
	menu.CurrentTab = i
	shot(n, 540, function() menu:DrawMenu(hdc) end)
	if menu.Tabs[i].OnWheel then
		for _ = 1, 40 do menu.Tabs[i]:OnWheel(-1) end
		shot(n .. '_end', 540, function() menu:DrawMenu(hdc) end)
	end
end
menu.CurrentTab, menu.KeybindsScrollOffset = 4, 0
menu.WaitingForAction = 'SWITCH WEAPON'; shot('keybinds_wait_wheel', 540, function() menu:DrawMenu(hdc) end)
menu.WaitingForAction = 'JUMP'; shot('keybinds_wait', 540, function() menu:DrawMenu(hdc) end)
menu.WaitingForAction = nil
CAFTA.Camera.Settings.ImprovedCamera = false
menu.CurrentTab = 2; shot('camera_off', 540, function() menu:DrawMenu(hdc) end)
local cam = CAFTA.Camera; CAFTA.Camera = nil
shot('camera_none', 540, function() menu:DrawMenu(hdc) end); CAFTA.Camera = cam
CAFTA.IsCAFTAMap, menu.Tabs[5].MapLocked = true, true
menu.CurrentTab = 5; shot('patches_locked', 540, function() menu:DrawMenu(hdc) end)
CAFTA.IsCAFTAMap, menu.Tabs[5].MapLocked = nil, nil

-- 五个“恢复默认”确认框：点各页按钮的位置（菜单在画面正中）
local ox, oy = math.floor((W - 1 - 540) / 2), math.floor((H - 1 - 480) / 2)
for i, n in ipairs(names) do
	menu.CurrentTab = i
	menu:DrawMenu(hdc)
	menu.Tabs[i]:Click(ox + 540 - 100, oy + 60)
	if not menu.Confirmation then print('ERROR', n, 'no confirmation') end
	shot('confirm_' .. n, 490, function() menu:DrawMenu(hdc) end)
	menu:CancelConfirmation()
end
menu.IsOpen = false
menu.PromptStartTime = clock - 1000
shot('prompt', W, function() menu:DrawPrompt(hdc) end)
CAFTA.UpdateChecker = { Notification = { kind = 'offline', startedAt = clock - 2000, duration = 8000 } }
shot('update_offline', 420, function() menu:DrawUpdateNotification(hdc) end)
CAFTA.UpdateChecker.Notification = { kind = 'update', version = '1.1.0', startedAt = clock - 2000, duration = 8000 }
shot('update_new', 420, function() menu:DrawUpdateNotification(hdc) end)
CAFTA.UpdateChecker.Notification.openFailed = true
shot('update_failed', 420, function() menu:DrawUpdateNotification(hdc) end)

-- 大地图：图例收起和展开
local full = require(mdl .. 'CAFullMap')
local function upvalue(f, name)
	for i = 1, 60 do local n, v = debug.getupvalue(f, i); if n == name then return v end; if not n then return end end
end
local fm = upvalue(full.IsOpen, 'fm')
local key = true
GetKeyInput = function() return key end
shot('map', 180, function() full:Draw(hdc) end)
key = false
fm.legendOpen = true
shot('map_legend', 280, function() full:Draw(hdc) end)
fm.open = false
fm.marker = { x = 6700, y = 3300 }
shot('map_marker', 160, function() full:Draw(hdc) end)

-- 首领血条
local proc = {}
SetBoss = nil
require(mdl .. 'PROCESS/CAProcess_Boss').Attach(proc)
CAFTA.Config = { ShowBossBar = true, BossBarOpacity = 100 }
local logic
_GetLogicName = function() return logic end
for i, n in ipairs { 'Raux', 'LeRauxe', 'Katherine', 'Wolvington', 'Gabriel', 'Marrow', 'Aquatis', 'RedTail', 'Omar' } do
	logic = n
	local b = { Health = 60, MaxHealth = 100, Self = i, _v = raw.new('int[8]') }
	function b:GetSelf() return self.Self end
	GetBoss = function() return b end
	proc:DrawBossBar(hdc); clock = clock + 5000
	shot('boss_' .. n, 700, function() proc:DrawBossBar(hdc) end)
	if proc.BossBarStage and not proc.BossBarStage:find 'drawn' then print('ERROR boss', proc.BossBarStage) end
end
-- 报错窗口和画面提示：只查表，看有没有漏译
for line in io.lines 'messages.txt' do
	local z = raw.new 'SIZE[1]'
	raw.C.GetTextExtentPoint32A(hdc, line, #line, z)
end
for _, t in ipairs(boxes) do print('BOX', t) end
print(table.concat(log, '\n'))
