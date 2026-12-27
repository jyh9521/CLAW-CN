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
static INT_PTR CALLBACK dlg(HWND w, UINT m, WPARAM a, LPARAM b)
{
    if (m == WM_INITDIALOG) { SetWindowPos(w, 0, -4000, 0, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE); SetTimer(w, 1, 60, 0); return FALSE; }
    if (m == WM_TIMER) {
        RECT r; HDC s, d; HBITMAP bm; char p[300]; wchar_t t[200]; char u[600];
        KillTimer(w, 1); GetWindowRect(w, &r);
        GetWindowTextW(w, t, 200); WideCharToMultiByte(CP_UTF8, 0, t, -1, u, 600, 0, 0); printf("   title: %s\n", u);
        EnumChildWindows(w, child, 0);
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
static void subtitles(HMODULE h, const char *avi, int argc, char **argv)
{
    WNDCLASSA wc = {0}; HWND w, o; MCI_OPEN_PARMSA op = {0}; MCI_SET_PARMS sp = {0}; MCI_PLAY_PARMS pp = {0}; MCIERROR e; int i; char nm[40];
    void (*say)(int, const char *, void **) = (void *)GetProcAddress(h, "clawcn_test_voice"); void *holder[8] = {0};
    wc.lpfnWndProc = DefWindowProcA; wc.lpszClassName = "Claw"; wc.hInstance = GetModuleHandleA(0); RegisterClassA(&wc);
    w = CreateWindowExA(WS_EX_TOOLWINDOW, "Claw", "t", WS_POPUP, -5000, 0, 1280, 720, 0, 0, wc.hInstance, 0);
    ShowWindow(w, SW_SHOWNOACTIVATE);
    holder[4] = holder;
    say(1, "LEVEL_TRIGGER_1007", holder); pump(200);
    o = FindWindowA("ClawCNSubtitle", 0); printf("voice shown=%d\n", o && IsWindowVisible(o)); if (o) grab(o, "voice");
    pump(3500); printf("voice hidden=%d\n", o && !IsWindowVisible(o));
    op.lpstrElementName = avi; op.lpstrDeviceType = "avivideo";
    e = mciSendCommandA(0, MCI_OPEN, MCI_OPEN_ELEMENT | MCI_OPEN_TYPE, (DWORD_PTR)&op); printf("open=%lu\n", e); if (e) return;
    sp.dwAudio = MCI_SET_AUDIO_ALL; mciSendCommandA(op.wDeviceID, MCI_SET, MCI_SET_AUDIO | MCI_SET_OFF, (DWORD_PTR)&sp);
    { MCI_ANIM_WINDOW_PARMSA wp = {0}; wp.hWnd = w; mciSendCommandA(op.wDeviceID, MCI_WINDOW, MCI_ANIM_WINDOW_HWND, (DWORD_PTR)&wp); }
    for (i = 0; i < argc; i++) { /* 参数为秒 */
        MCI_SEEK_PARMS sk = {0}; sk.dwTo = (DWORD)(atof(argv[i]) * 30000 / 1001);
        mciSendCommandA(op.wDeviceID, MCI_SEEK, MCI_TO | MCI_WAIT, (DWORD_PTR)&sk);
        e = mciSendCommandA(op.wDeviceID, MCI_PLAY, 0, (DWORD_PTR)&pp); pump(500);
        o = FindWindowA("ClawCNSubtitle", 0); printf("t=%s play=%lu shown=%d\n", argv[i], e, o && IsWindowVisible(o));
        sprintf(nm, "sub%d", i); if (o && IsWindowVisible(o)) grab(o, nm);
    }
    mciSendCommandA(op.wDeviceID, MCI_CLOSE, 0, 0); pump(50);
    printf("closed, overlay left=%d\n", FindWindowA("ClawCNSubtitle", 0) != 0);
}

int main(int argc, char **argv)
{
    HMODULE h = LoadLibraryA(argv[1]); int (*init)(int); int bpp, n; char line[4096], p[300];
    strcpy(g_out, argv[3]);
    SetConsoleOutputCP(65001);
    if (!h) { printf("load failed %lu\n", GetLastError()); return 1; }
    init = (void *)GetProcAddress(h, "clawcn_init");
    n = init(1 | 2); printf("hooks=%d\n", n);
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
    /* 对话框 */
    h = LoadLibraryExA(argv[2], 0, LOAD_LIBRARY_AS_DATAFILE);
    EnumResourceNamesA(h, (LPCSTR)RT_DIALOG, each, 0);
    return 0;
}
