/* 用 CLAW.exe 自己的代码画出操作设置、玩家资料等对话框，检查加载汉化后的尺寸和字号。
   把 CLAW.exe 映射到本进程，初始化运行库，在进入 WinMain 之前转到这里，所以不会启动游戏，也不显示窗口。
   用法：dialog_test.exe <clawcn.dll> <CLAW.exe> <输出目录> [CrazyHook 操作设置模板]
   只适用于 CLAW.exe 1.4.5.4，程序本身的基址要避开 0x400000 */
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdio.h>

static HMODULE g_exe; static const char *g_out; static int g_bad;
static BYTE g_controls[4096]; static DWORD g_ncontrols;
#define CONTROLS ((HRSRC)g_controls)

/* 游戏以为自己是主模块，空句柄要换成映射后的地址 */
static HMODULE WINAPI my_GetModuleHandleA(LPCSTR n) { return n ? GetModuleHandleA(n) : g_exe; }
static HRSRC WINAPI my_FindResourceA(HMODULE h, LPCSTR n, LPCSTR t)
{
    if (g_ncontrols && t == (LPCSTR)RT_DIALOG && !IS_INTRESOURCE(n) && !strcmp(n, "CONFIGCONTROLS")) return CONTROLS;
    return FindResourceA(h ? h : g_exe, n, t);
}
static HGLOBAL WINAPI my_LoadResource(HMODULE h, HRSRC r) { return r == CONTROLS ? (HGLOBAL)r : LoadResource(h ? h : g_exe, r); }
static DWORD WINAPI my_SizeofResource(HMODULE h, HRSRC r) { return r == CONTROLS ? g_ncontrols : SizeofResource(h ? h : g_exe, r); }
static LPVOID WINAPI my_LockResource(HGLOBAL g) { return LockResource(g); }

static void save(const char *path, HDC src, int w, int h)
{
    BITMAPFILEHEADER fh = {0x4D42}; BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), w, -h, 1, 32}}; void *p; FILE *f;
    HDC d = CreateCompatibleDC(src); HBITMAP bm = CreateDIBSection(src, &bi, 0, &p, 0, 0); HGDIOBJ o = SelectObject(d, bm);
    BitBlt(d, 0, 0, w, h, src, 0, 0, SRCCOPY); GdiFlush();
    fh.bfOffBits = sizeof fh + 40; fh.bfSize = fh.bfOffBits + w * h * 4;
    f = fopen(path, "wb"); if (f) { fwrite(&fh, sizeof fh, 1, f); fwrite(&bi, 40, 1, f); fwrite(p, w * h * 4, 1, f); fclose(f); }
    SelectObject(d, o); DeleteObject(bm); DeleteDC(d);
}

/* 虚函数：取得和归还画布。原来的版本要用到游戏主窗口 */
static void *__fastcall get_dc(void *self, void *edx) { return ((void *(__stdcall *)(HDC))0x503282)(GetDC(0)); }
static void __fastcall free_dc(void *self, void *edx, void *dc) { ReleaseDC(0, *(HDC *)((BYTE *)dc + 4)); }

static int __stdcall instead_of_WinMain(HINSTANCE h, HINSTANCE p, LPSTR c, int s)
{
    static const char *names[] = {"CONFIGCONTROLS", "CONFIGMACROS", "EDITPLAYERS", "USERNEW", "USERREMOVECONFIRM", "USERUPLOAD", "MESSAGE"};
    static DWORD vt[128]; int i; HDC scr = GetDC(0);
    memcpy(vt, (void *)0x514834, 0x150); vt[1] = (DWORD)get_dc; vt[2] = (DWORD)free_dc;
    printf("screen dpi %d\n", GetDeviceCaps(scr, LOGPIXELSY));
    for (i = 0; i < sizeof names / sizeof *names; i++) {
        BYTE *o = calloc(1, 0x1000); RECT *r = (RECT *)(o + 0x6C); LOGFONTA lf = {0}; int ok, w, ht; char path[MAX_PATH];
        ((void *(__fastcall *)(void *, void *, void *, int))0x4E4C80)(o, 0, 0, 0);
        *(DWORD *)o = (DWORD)vt;
        ok = ((int (__fastcall *)(void *, void *, LPCSTR))0x4E51C0)(o, 0, names[i]);
        w = r->right - r->left; ht = r->bottom - r->top;
        GetObjectA(*(HFONT *)(o + 0x118), sizeof lf, &lf);
        if (!ok || w > 640 || ht > 480 || lf.lfHeight < -12) g_bad++;
        printf("%-18s ok=%d %dx%d font %ld%s\n", names[i], ok, w, ht, lf.lfHeight, w > 640 || ht > 480 ? "  TOO BIG" : lf.lfHeight < -12 ? "  FONT TOO BIG" : "");
        fflush(stdout);
        if (ok) { sprintf(path, "%s\\%s.bmp", g_out, names[i]); save(path, *(HDC *)(o + 0xF0), w, ht); }
    }
    printf("bad %d\n", g_bad); fflush(stdout);
    TerminateProcess(GetCurrentProcess(), g_bad != 0);
    return 0;
}

static LONG WINAPI crash(EXCEPTION_POINTERS *e)
{
    DWORD *s = (DWORD *)e->ContextRecord->Esp; int i, n;
    printf("crash %08lX at %p, access %08lX\n", e->ExceptionRecord->ExceptionCode, e->ExceptionRecord->ExceptionAddress, e->ExceptionRecord->NumberParameters > 1 ? (DWORD)e->ExceptionRecord->ExceptionInformation[1] : 0);
    for (i = n = 0; i < 400 && n < 12; i++) if (s[i] > 0x401000 && s[i] < 0x50C000) { printf(" %08lX", s[i]); n++; }
    printf("\n"); fflush(stdout); TerminateProcess(GetCurrentProcess(), 3); return 0;
}

int main(int n, char **v)
{
    BYTE *b; IMAGE_NT_HEADERS *nt; IMAGE_IMPORT_DESCRIPTOR *d; DWORD o; HMODULE m; int (__cdecl *init)(int); FILE *f;
    if (n < 4) return 2;
    if (!GetEnvironmentVariableA("CLAWCN_CHILD", 0, 0)) { /* 抢在系统使用之前，替子进程占住 0x400000 */
        STARTUPINFOA si = {sizeof si}; PROCESS_INFORMATION pi; DWORD code = 99;
        SetEnvironmentVariableA("CLAWCN_CHILD", "1");
        if (!CreateProcessA(0, GetCommandLineA(), 0, 0, TRUE, CREATE_SUSPENDED, 0, 0, &si, &pi)) return 1;
        if (!VirtualAllocEx(pi.hProcess, (void *)0x400000, 0x300000, MEM_RESERVE, PAGE_NOACCESS)) printf("reserve failed %lu\n", GetLastError());
        fflush(stdout); ResumeThread(pi.hThread);
        if (WaitForSingleObject(pi.hProcess, 30000)) { TerminateProcess(pi.hProcess, 98); printf("timeout\n"); }
        GetExitCodeProcess(pi.hProcess, &code); return code;
    }
    VirtualFree((void *)0x400000, 0, MEM_RELEASE);
    SetProcessDPIAware(); SetUnhandledExceptionFilter(crash); g_out = v[3];
    if (n > 4 && (f = fopen(v[4], "rb"))) { g_ncontrols = (DWORD)fread(g_controls, 1, sizeof g_controls, f); fclose(f); }
    g_exe = LoadLibraryExA(v[2], 0, DONT_RESOLVE_DLL_REFERENCES); b = (BYTE *)g_exe;
    if (b != (BYTE *)0x400000) return printf("CLAW.exe mapped at %p\n", b), 1;
    nt = (IMAGE_NT_HEADERS *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    VirtualProtect(b, nt->OptionalHeader.SizeOfImage, PAGE_EXECUTE_READWRITE, &o);
    for (d = (void *)(b + nt->OptionalHeader.DataDirectory[1].VirtualAddress); d->Name; d++) {
        DWORD *t = (DWORD *)(b + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk)), *a = (DWORD *)(b + d->FirstThunk);
        char *dll = (char *)b + d->Name;
        m = LoadLibraryA(dll);
        for (; *t; t++, a++) {
            const char *name = *t & 0x80000000 ? (char *)(*t & 0xFFFF) : (char *)b + *t + 2;
            *a = m ? (DWORD)GetProcAddress(m, name) : 0xDEAD0000;
            if (*t & 0x80000000) continue;
            if (!strcmp(name, "GetModuleHandleA")) *a = (DWORD)my_GetModuleHandleA;
            if (!strcmp(name, "FindResourceA")) *a = (DWORD)my_FindResourceA;
            if (!strcmp(name, "LoadResource")) *a = (DWORD)my_LoadResource;
            if (!strcmp(name, "SizeofResource")) *a = (DWORD)my_SizeofResource;
            if (!strcmp(name, "LockResource")) *a = (DWORD)my_LockResource;
        }
    }
    if (strcmp(v[1], "-")) { m = LoadLibraryA(v[1]); init = m ? (void *)GetProcAddress(m, "clawcn_init") : 0; if (!init) return printf("no clawcn\n"), 1; printf("hooks %d\n", init(1)); }
    *(DWORD *)(0x4A66B4 + 1) = (DWORD)instead_of_WinMain - (0x4A66B4 + 5);
    fflush(stdout);
    ((void (*)(void))0x4A65D9)();
    return 9;
}
