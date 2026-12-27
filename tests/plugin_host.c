#define _CRT_SECURE_NO_WARNINGS
/* 用游戏自带的 LuaJIT 加载 ClawCN.lua：plugin_host.exe <LUA51.DLL>，当前目录为装好插件的目录。
   再给一个脚本路径时改为运行该脚本，供 tests/cafta_layout.py 使用 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
typedef void L;
#define F(r, n, a) static r (__cdecl *n) a
F(L *, luaL_newstate, (void)); F(void, luaL_openlibs, (L *)); F(int, luaL_loadstring, (L *, const char *));
F(int, lua_pcall, (L *, int, int, int)); F(const char *, lua_tolstring, (L *, int, size_t *)); F(int, lua_toboolean, (L *, int));
int main(int argc, char **argv)
{
    HMODULE m = LoadLibraryA(argv[1]); L *s; char code[2000]; wchar_t t[100]; HWND w; int r;
    if (!m) { printf("no lua %lu\n", GetLastError()); return 1; }
#define G(n) *(FARPROC *)&n = GetProcAddress(m, #n)
    G(luaL_newstate); G(luaL_openlibs); G(luaL_loadstring); G(lua_pcall); G(lua_tolstring); G(lua_toboolean);
    s = luaL_newstate(); luaL_openlibs(s);
    w = CreateWindowExA(WS_EX_TOOLWINDOW, "STATIC", "Claw", WS_POPUP, -5000, 0, 10, 10, 0, 0, 0, 0);
    sprintf(code, "ffi=require'ffi' ffi.cdef[[int MessageBoxA(void*,const char*,const char*,int);]] local w=0 "
        "function nRes(a,b) return b and w or 1 end package.path='.\\\\?.lua' local p=require('Plugins.ClawCN') "
        "p.menu() w=%d p.menu() p.map(nil) _chameleon={[0]=9} chamStates={Gameplay=9} CAFTA={Keybinds={['Custom Menu']='F1'}} p.map(nil) CAFTA.Keybinds={['Custom Menu']=0x70} p.map(nil) CAFTA=nil p.map(nil) return p.map~=nil", (int)w);
    if (argc > 2) {
        FILE *f = fopen(argv[2], "rb"); static char src[60000]; size_t n = f ? fread(src, 1, sizeof src - 1, f) : 0;
        if (!n) { printf("no script\n"); return 1; }
        fclose(f);
        r = luaL_loadstring(s, src); if (!r) r = lua_pcall(s, 0, 0, 0);
        if (r) printf("lua error: %s\n", lua_tolstring(s, -1, 0));
        fflush(stdout);
        return r != 0;
    }
    r = luaL_loadstring(s, code); if (!r) r = lua_pcall(s, 0, 1, 0);
    if (r) { printf("lua error: %s\n", lua_tolstring(s, -1, 0)); return 1; }
    InternalGetWindowText(w, t, 100);
    printf("map=%d title=%d dll=%d\n", lua_toboolean(s, -1), !wcscmp(t, L"猫爪船长"), GetModuleHandleA("clawcn.dll") != 0);
    return !(lua_toboolean(s, -1) && !wcscmp(t, L"猫爪船长"));
}
