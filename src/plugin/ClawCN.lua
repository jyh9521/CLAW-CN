-- 《猫爪船长》简体中文汉化：加载显示模块。字幕开关在 Plugins\ClawCN\clawcn.ini。
local PLUGIN = {}

local ok, lib = pcall(function()
	ffi.cdef[[
		int  __cdecl clawcn_init(int flags);
		void __cdecl clawcn_title(void* window);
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

PLUGIN.menu = title
PLUGIN.map = title

return PLUGIN
