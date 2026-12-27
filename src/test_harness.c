/* 离线检查：不启动游戏，直接加载 clawcn.dll 调用被接管的函数，把结果画进位图 */
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>

static void save_bmp(const char *path, HBITMAP bm, int w, int h)
{
    BITMAPFILEHEADER fh = {0x4D42}; BITMAPINFOHEADER bi = {sizeof bi, w, -h, 1, 32};
    BYTE *p = malloc(w * h * 4); HDC dc = GetDC(0); FILE *f;
    GetDIBits(dc, bm, 0, h, p, (BITMAPINFO *)&bi, DIB_RGB_COLORS); ReleaseDC(0, dc);
    fh.bfOffBits = sizeof fh + sizeof bi; fh.bfSize = fh.bfOffBits + w * h * 4;
    f = fopen(path, "wb"); fwrite(&fh, sizeof fh, 1, f); fwrite(&bi, sizeof bi, 1, f); fwrite(p, w * h * 4, 1, f); fclose(f); free(p);
}

static char g_out[260]; static int g_n;
static BOOL CALLBACK child(HWND w, LPARAM lp)
{
    wchar_t t[600], c[64]; char u[2000];
    GetWindowTextW(w, t, 600); GetClassNameW(w, c, 64);
    if (t[0]) { WideCharToMultiByte(CP_UTF8, 0, t, -1, u, sizeof u, 0, 0); printf("   [%ls] %s\n", c, u); }
    return TRUE;
}
/* 静态文字和按钮放不下时报告 */
static BOOL CALLBACK fits(HWND w, LPARAM lp)
{
    wchar_t t[600], c[64]; RECT r, q = {0}; HDC dc; HGDIOBJ o; int st = GetWindowLongW(w, GWL_STYLE), room; char u[2000];
    GetWindowTextW(w, t, 600); GetClassNameW(w, c, 64); GetClientRect(w, &r);
    if ((st & 15) == BS_AUTOCHECKBOX && !_wcsicmp(c, L"Button")) SendMessageW(w, BM_SETCHECK, 1, 0);
    if (!t[0] || (_wcsicmp(c, L"Static") && _wcsicmp(c, L"Button")) || (!_wcsicmp(c, L"Static") && (st & 15) > 2)) return TRUE;
    dc = GetDC(w); o = SelectObject(dc, (HFONT)SendMessageW(w, WM_GETFONT, 0, 0));
    q.right = r.right; room = r.right - (!_wcsicmp(c, L"Button") ? ((st & 15) < 2 ? 6 : (st & 15) == 7 ? 12 : 18) : 0);
    DrawTextW(dc, t, -1, &q, DT_CALCRECT | (_wcsicmp(c, L"Static") ? DT_SINGLELINE : DT_WORDBREAK | DT_EXPANDTABS));
    SelectObject(dc, o); ReleaseDC(w, dc);
    if (q.right > room || (q.bottom > r.bottom + 2 && (st & 15) != 7)) {
        POINT z = {0, 0}; MapWindowPoints(w, GetParent(w), &z, 1);
        WideCharToMultiByte(CP_UTF8, 0, t, -1, u, sizeof u, 0, 0);
        printf("   CUT id=%d %s: need %ldx%ld have %dx%ld at %ld,%ld style=%X\n", GetDlgCtrlID(w), u, q.right, q.bottom, room, r.bottom, z.x, z.y, st & 15);
    }
    return TRUE;
}
static INT_PTR CALLBACK dlg(HWND w, UINT m, WPARAM a, LPARAM b)
{
    if (m == WM_INITDIALOG) { RECT q; GetWindowRect(w, &q); printf("   size=%ldx%ld\n", q.right - q.left, q.bottom - q.top); SetWindowPos(w, 0, -4000, 0, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE); SetTimer(w, 1, 60, 0); return FALSE; }
    if (m == WM_TIMER) {
        RECT r; HDC s, d; HBITMAP bm; char p[300]; wchar_t t[200]; char u[600];
        KillTimer(w, 1); GetWindowRect(w, &r);
        GetWindowTextW(w, t, 200); WideCharToMultiByte(CP_UTF8, 0, t, -1, u, 600, 0, 0); printf("   title: %s\n", u);
        EnumChildWindows(w, child, 0); EnumChildWindows(w, fits, 0); RedrawWindow(w, 0, 0, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        s = GetDC(0); d = CreateCompatibleDC(s); bm = CreateCompatibleBitmap(s, r.right - r.left, r.bottom - r.top);
        SelectObject(d, bm); PrintWindow(w, d, 0);
        sprintf(p, "%s\\dlg%02d.bmp", g_out, g_n); save_bmp(p, bm, r.right - r.left, r.bottom - r.top);
        DeleteDC(d); DeleteObject(bm); ReleaseDC(0, s);
        EndDialog(w, 1); return TRUE;
    }
    return FALSE;
}
static BOOL CALLBACK each(HMODULE h, LPCSTR type, LPSTR name, LONG_PTR lp)
{
    printf("dialog %s\n", IS_INTRESOURCE(name) ? "#" : name);
    DialogBoxParamA(h, name, 0, dlg, 0); g_n++; fflush(stdout);
    return TRUE;
}

/* 字幕：在屏幕外开一个与游戏同类名的窗口，静音播放过场文件，跳到各时间点看字幕窗是否出现 */
static void pump(DWORD ms)
{
    DWORD e = GetTickCount() + ms; MSG m;
    while ((int)(GetTickCount() - e) < 0) { while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&m); Sleep(5); }
}
static void grab(HWND w, const char *name)
{
    RECT r; HDC s, d; HBITMAP bm; char p[300];
    GetWindowRect(w, &r);
    s = GetDC(0); d = CreateCompatibleDC(s); bm = CreateCompatibleBitmap(s, r.right - r.left, r.bottom - r.top);
    SelectObject(d, bm); PrintWindow(w, d, 2);
    sprintf(p, "%s\\%s.bmp", g_out, name); save_bmp(p, bm, r.right - r.left, r.bottom - r.top);
    DeleteDC(d); DeleteObject(bm); ReleaseDC(0, s);
}
/* 模拟画面放大组件：主窗口的 GetClientRect 报告游戏分辨率。与真实的组件一样改程序的导入表 */
static HWND g_main; static int g_gw, g_gh;
static BOOL (WINAPI *real_client)(HWND, LPRECT);
static BOOL WINAPI fake_client(HWND w, LPRECT r)
{
    if (w == g_main && g_gw) { SetRect(r, 0, 0, g_gw, g_gh); return TRUE; }
    return real_client(w, r);
}
static void fake_import(HMODULE h, const char *name, void *repl)
{
    BYTE *b = (BYTE *)h; IMAGE_NT_HEADERS *nt = (void *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    IMAGE_IMPORT_DESCRIPTOR *d = (void *)(b + nt->OptionalHeader.DataDirectory[1].VirtualAddress);
    for (; d->Name; d++) {
        IMAGE_THUNK_DATA *n = (void *)(b + d->OriginalFirstThunk), *f = (void *)(b + d->FirstThunk);
        for (; n->u1.AddressOfData; n++, f++)
            if (!(n->u1.Ordinal & 0x80000000) && !strcmp(((IMAGE_IMPORT_BY_NAME *)(b + n->u1.AddressOfData))->Name, name)) {
                DWORD o; VirtualProtect(f, 4, PAGE_READWRITE, &o); f->u1.Function = (DWORD)repl; printf("fake %s\n", name);
            }
    }
}
static HWND game_window(HMODULE h, int w, int ht, int gw, int gh)
{
    static int reg; WNDCLASSA wc = {0};
    if (!reg) { reg = 1; real_client = (void *)GetProcAddress(GetModuleHandleA("user32.dll"), "GetClientRect"); wc.lpfnWndProc = DefWindowProcA; wc.lpszClassName = "ClawClass"; wc.hInstance = GetModuleHandleA(0); RegisterClassA(&wc); fake_import(GetModuleHandleA(0), "GetClientRect", fake_client); }
    if (g_main) DestroyWindow(g_main);
    g_main = CreateWindowExA(WS_EX_TOOLWINDOW, "ClawClass", "t", WS_POPUP, -9000, 0, w, ht, 0, 0, GetModuleHandleA(0), 0);
    g_gw = gw; g_gh = gh;
    ShowWindow(g_main, SW_SHOWNOACTIVATE);
    return g_main;
}

/* 音效表的内存布局与 CMapStringToPtr 相同 */
typedef struct Node { struct Node *next; DWORD hash; const char *name; void *val; } Node;
static void *g_sound[8][5]; static Node g_node[8]; static Node *g_bucket[1]; static struct { void *vt; Node **tab; DWORD n; } g_soundmap;
static void add_sound(int i, const char *name) { g_sound[i][4] = g_sound[i]; g_node[i].name = name; g_node[i].val = g_sound[i]; g_node[i].next = g_bucket[0]; g_bucket[0] = &g_node[i]; }
static BYTE g_obj[4][0x200];
static void *actor(int i, int x, int y) { BYTE *o = g_obj[i]; *(DWORD *)o = 0x50C100; *(int *)(o + 4) = i + 1; *(int *)(o + 0x5C) = x; *(int *)(o + 0x60) = y; *(int *)(o + 0x138) = -60; return o; }
static int CALLBACK list_one(HWND w, LPARAM lp)
{
    char c[32]; RECT r, *m = (RECT *)lp; static int k; char nm[40];
    GetClassNameA(w, c, 32);
    if (strcmp(c, "ClawCNSubtitle") || !IsWindowVisible(w)) return TRUE;
    GetWindowRect(w, &r); sprintf(nm, "voice%d", k++); grab(w, nm);
    printf("   %s x=%ld..%ld y=%ld..%ld%s\n", nm, r.left + 9000, r.right + 9000, r.top, r.bottom, r.left < m->left || r.right > m->right || r.top < m->top || r.bottom > m->bottom ? " OUTSIDE" : "");
    return TRUE;
}
static void list(const char *t) { RECT r; GetWindowRect(g_main, &r); printf("%s\n", t); EnumWindows(list_one, (LPARAM)&r); }
static void voices(HMODULE h)
{
    int (*say)(int, void *, void *, void *, int, int, int) = (void *)GetProcAddress(h, "clawcn_test_voice"); DWORD t; BYTE *o;
    g_soundmap.tab = g_bucket; g_soundmap.n = 1;
    add_sound(0, "LEVEL_TRIGGER_1007"); add_sound(1, "LEVEL_OFFICER_00340027"); add_sound(2, "CLAW_1003"); add_sound(3, "NOTHING");
#define SAY(i, obj, b) say(1, &g_soundmap, g_sound[i], obj, b, 1000, 2000)
    game_window(h, 3840, 2160, 864, 486);
    t = GetTickCount(); printf("say=%d", SAY(2, actor(0, 1432, 2300), 1)); printf(" %lums\n", GetTickCount() - t);
    pump(100); list("one speaker at game 432,300");
    SAY(1, actor(1, 1450, 2300), 0); pump(60); list("second speaker beside, must not overlap");
    SAY(0, 0, 0); pump(60); list("third, no speaker");
    o = g_obj[0]; *(int *)(o + 0x5C) = 1100; pump(100); list("first speaker moved to game 100");
    *(int *)(o + 0x5C) = 5000; pump(100); list("first speaker far right, must stay inside");
    memset(o, 0, 0x200); pump(100); list("first speaker deleted, keeps place");
    pump(5000); list("all finished, expect none");
    SAY(1, actor(2, 9000, 2300), 0); pump(60); list("speaker off screen, expect none");
    printf("unknown sound=%d (expect 0)\n", SAY(3, 0, 0));
}

static void subtitles(HMODULE h, const char *avi, int argc, char **argv)
{
    HWND w; MCI_OPEN_PARMSA op = {0}; MCI_SET_PARMS sp = {0}; MCI_PLAY_PARMS pp = {0}; MCIERROR e; int i;
    voices(h);
    w = game_window(h, 1920, 1080, 864, 486);
    op.lpstrElementName = avi; op.lpstrDeviceType = "avivideo";
    e = mciSendCommandA(0, MCI_OPEN, MCI_OPEN_ELEMENT | MCI_OPEN_TYPE, (DWORD_PTR)&op); printf("open=%lu\n", e); if (e) return;
    sp.dwAudio = MCI_SET_AUDIO_ALL; mciSendCommandA(op.wDeviceID, MCI_SET, MCI_SET_AUDIO | MCI_SET_OFF, (DWORD_PTR)&sp);
    { MCI_ANIM_WINDOW_PARMSA wp = {0}; wp.hWnd = w; mciSendCommandA(op.wDeviceID, MCI_WINDOW, MCI_ANIM_WINDOW_HWND, (DWORD_PTR)&wp); }
    for (i = 0; i < argc; i++) { /* 参数为秒 */
        MCI_SEEK_PARMS sk = {0}; sk.dwTo = (DWORD)(atof(argv[i]) * 30000 / 1001);
        mciSendCommandA(op.wDeviceID, MCI_SEEK, MCI_TO | MCI_WAIT, (DWORD_PTR)&sk);
        e = mciSendCommandA(op.wDeviceID, MCI_PLAY, 0, (DWORD_PTR)&pp); pump(500);
        printf("play=%lu ", e); list(argv[i]);
    }
    mciSendCommandA(op.wDeviceID, MCI_CLOSE, 0, 0); pump(50);
    printf("closed, overlay left=%d\n", FindWindowA("ClawCNSubtitle", 0) != 0);
}

static LPSTR g_accel;
static BOOL CALLBACK one(HMODULE h, LPCSTR t, LPSTR n, LONG_PTR p) { g_accel = IS_INTRESOURCE(n) ? n : _strdup(n); return FALSE; }
static LPSTR first_accel(HMODULE h) { EnumResourceNamesA(h, (LPCSTR)RT_ACCELERATOR, one, 0); return g_accel; }

int main(int argc, char **argv)
{
    HMODULE h = LoadLibraryA(argv[1]); int (*init)(int); int bpp, n; char line[4096], p[300];
    strcpy(g_out, argv[3]);
    SetConsoleOutputCP(65001);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_SYSTEM_AWARE); /* 与游戏相同，才能重现缩放比例的影响 */
    if (!h) { printf("load failed %lu\n", GetLastError()); return 1; }
    init = (void *)GetProcAddress(h, "clawcn_init");
    n = init(1 | 2); printf("hooks=%d\n", n);
    { /* F1：增强补丁占用时，游戏的帮助快捷键不能触发；其他键和停止报告后照常 */
        HMODULE x = LoadLibraryExA(argv[2], 0, LOAD_LIBRARY_AS_DATAFILE); HACCEL a = 0; MSG k = {0}; int r[4];
        HRSRC q = FindResourceA(x, first_accel(x), (LPCSTR)RT_ACCELERATOR); HGLOBAL g; void (*keep)(void) = (void *)GetProcAddress(h, "clawcn_keep_f1");
        g = q ? LoadResource(x, q) : 0;
        if (g) {
            WORD *t = LockResource(g); int c = SizeofResource(x, q) / 8, i; ACCEL *v = calloc(c, sizeof *v);
            for (i = 0; i < c; i++) { v[i].fVirt = (BYTE)(t[i * 4] & 0x7F); v[i].key = t[i * 4 + 1]; v[i].cmd = t[i * 4 + 2]; }
            a = CreateAcceleratorTableA(v, c);
        }
        k.hwnd = CreateWindowExA(WS_EX_TOOLWINDOW, "STATIC", "", WS_POPUP, -5000, 0, 9, 9, 0, 0, 0, 0); k.message = WM_KEYDOWN;
        k.wParam = VK_F1; r[0] = TranslateAcceleratorA(k.hwnd, a, &k) != 0;
        keep(); r[1] = TranslateAcceleratorA(k.hwnd, a, &k) != 0;
        k.wParam = VK_F2; r[2] = TranslateAcceleratorA(k.hwnd, a, &k) != 0;
        Sleep(600); k.wParam = VK_F1; r[3] = TranslateAcceleratorA(k.hwnd, a, &k) != 0;
        printf("F1 help: normal=%d kept=%d F2=%d after=%d (expect 1 0 1 1)\n", r[0], r[1], r[2], r[3]); DestroyWindow(k.hwnd);
    }
    if (argc > 5) { subtitles(h, argv[5], argc - 6, argv + 6); return 0; }
    /* 文字：8 位调色板（与游戏画面一致）和 32 位各画一遍 */
    for (bpp = 8; bpp <= 32; bpp += 24) {
        struct { BITMAPINFOHEADER h; RGBQUAD c[256]; } bi = {{sizeof bi.h, 640, -2000, 1, (WORD)bpp}};
        HDC dc = CreateCompatibleDC(0); void *bits; HBITMAP bm; int i, y = 4; FILE *f = fopen(argv[4], "rb");
        HFONT fo[3];
        for (i = 0; i < 256; i++) bi.c[i].rgbRed = bi.c[i].rgbGreen = bi.c[i].rgbBlue = (BYTE)i;
        bm = CreateDIBSection(dc, (BITMAPINFO *)&bi, 0, &bits, 0, 0); SelectObject(dc, bm);
        SetTextColor(dc, 0xFFFFFF); SetBkMode(dc, TRANSPARENT);
        fo[0] = CreateFontA(12, 8, 0, 0, 100, 0, 0, 0, 0, 0, 0, 0, 0, "ARIAL");
        fo[1] = CreateFontA(18, 0, 0, 0, 400, 0, 0, 0, 0, 0, 0, 4, 0, "Bookman Old Style");
        fo[2] = CreateFontA(24, 0, 0, 0, 700, 0, 0, 0, 0, 0, 0, 4, 0, "Arial Bold");
        while (fgets(line, sizeof line, f) && y < 1960) {
            SIZE s; RECT r = {330, 0, 636, 0};
            line[strcspn(line, "\r\n")] = 0;
            { char *q; while ((q = strstr(line, "\\n")) != 0) { *q = '\n'; memmove(q + 1, q + 2, strlen(q + 2) + 1); } }
            SelectObject(dc, fo[i % 3]); i++;
            GetTextExtentPoint32A(dc, line, (int)strlen(line), &s);
            TextOutA(dc, 4, y, line, (int)strlen(line));
            r.top = y; r.bottom = y + 200;
            { int hh = DrawTextA(dc, line, -1, &r, DT_WORDBREAK); y += (hh > s.cy ? hh : s.cy) + 4; }
        }
        fclose(f); GdiFlush();
        sprintf(p, "%s\\text%d.bmp", g_out, bpp); save_bmp(p, bm, 640, 2000);
    }
    /* 系统默认字体，框按 16 像素高预留；第二行是没有译文的名字 */
    {
        HDC s = GetDC(0), dc = CreateCompatibleDC(s); HBITMAP bm = CreateCompatibleBitmap(s, 200, 80); RECT r = {5, 4, 195, 20}; SIZE z;
        SelectObject(dc, bm); SetBkMode(dc, TRANSPARENT); SetTextColor(dc, 0xFFFFFF);
        DrawTextA(dc, "Player", -1, &r, DT_SINGLELINE); GetTextExtentPoint32A(dc, "Player", 6, &z); printf("system font: %ldx%ld\n", z.cx, z.cy);
        OffsetRect(&r, 0, 20); DrawTextA(dc, "jyh9521", -1, &r, DT_SINGLELINE);
        TextOutA(dc, 5, 44, "Player", 6); TextOutA(dc, 5, 60, "1.4.5.4", 7);
        sprintf(p, "%s\\system.bmp", g_out); save_bmp(p, bm, 200, 80);
    }
    /* 对话框 */
    game_window(LoadLibraryA(argv[1]), 3840, 2160, 864, 486);
    h = LoadLibraryExA(argv[2], 0, LOAD_LIBRARY_AS_DATAFILE);
    EnumResourceNamesA(h, (LPCSTR)RT_DIALOG, each, 0);
    { /* CrazyHook 换掉的操作设置对话框，模板另存在输出目录 */
        FILE *f; sprintf(p, "%s\\controls.bin", g_out); f = fopen(p, "rb");
        if (f) {
            static DWORD tpl[4096]; HWND w; MSG m; fread(tpl, 1, sizeof tpl, f); fclose(f);
            printf("dialog CrazyHook controls\n");
            w = CreateDialogIndirectParamA(GetModuleHandleA(0), (LPCDLGTEMPLATEA)tpl, 0, dlg, 0);
            if (w) { ShowWindow(w, SW_SHOWNOACTIVATE); while (IsWindowVisible(w) && GetMessageA(&m, 0, 0, 0)) DispatchMessageA(&m); DestroyWindow(w); }
        }
    }
    return 0;
}
