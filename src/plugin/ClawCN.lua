-- 《猫爪船长》简体中文汉化：加载显示模块。字幕开关在 Plugins\ClawCN\clawcn.ini。
local PLUGIN = {}

local ok, lib = pcall(function()
	ffi.cdef[[
		int  __cdecl clawcn_init(int flags);
		void __cdecl clawcn_title(void* window);
		void __cdecl clawcn_keep_f1(void);
	]]
	return ffi.load(".\\Plugins\\ClawCN\\clawcn.dll")
end)

if not ok then
	ffi.C.MessageBoxA(nil, "ClawCN: cannot load Plugins\\ClawCN\\clawcn.dll\n\n" .. tostring(lib), "Plugin error", 0x1030)
	return PLUGIN
end

lib.clawcn_init(0)

local titled = false

local function title()
	if titled then return end
	local window = nRes(1) ~= 0 and nRes(1,1) or 0
	if window ~= 0 then
		lib.clawcn_title(ffi.cast("void*", window))
		titled = true
	end
end

-- CAFTA Addon 的菜单设为单独按 F1 时，关卡里不再弹出游戏的帮助页
local function menuUsesF1()
	for name, key in pairs(type(CAFTA) == "table" and CAFTA.Keybinds or {}) do
		if string.upper(name) == "CUSTOM MENU" then return key == 0x70 or string.upper(tostring(key)) == "F1" end
	end
	return false
end

PLUGIN.menu = title
PLUGIN.map = function()
	title()
	if _chameleon and chamStates and _chameleon[0] == chamStates.Gameplay and menuUsesF1() then lib.clawcn_keep_f1() end
end

return PLUGIN
