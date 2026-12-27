/*
 * 《猫爪船长》中文显示层
 *
 * 游戏本体和 CrazyHook 插件都用 ANSI 版 GDI/USER32 函数输出英文。这里在这些函数入口处
 * 查表，命中译文时改走 Unicode 版函数，因此显示结果与系统代码页无关；没有命中的文字
 * 原样交回系统。字幕画在跟随游戏窗口的透明窗口里：过场动画的时间取自 MCI 播放位置，
 * 关卡内语音在引擎播放对应音效时显示，并跟着说话的角色移动。
 */
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <intrin.h>
#include <mmsystem.h>
#include <digitalv.h>
#include <commctrl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EXPORT __declspec(dllexport)

/* ---------- 日志 ---------- */
static char g_dir[MAX_PATH];
static int g_log;
static void logf_(const char *fmt, ...)
{
    char path[MAX_PATH + 16], buf[1024];
    FILE *f;
    va_list ap;
    if (!g_log) return;
    _snprintf(path, sizeof path, "%s\\clawcn.log", g_dir);
    f = fopen(path, "ab");
    if (!f) return;
    va_start(ap, fmt);
    _vsnprintf(buf, sizeof buf - 1, fmt, ap);
    va_end(ap);
    buf[sizeof buf - 1] = 0;
    fprintf(f, "%s\r\n", buf);
    fclose(f);
}

/* ---------- 译文表 ---------- */
typedef struct Entry { char *src; int len; wchar_t *dst; struct Entry *next; } Entry;
typedef struct Pattern { char *src; int len; wchar_t *dst; int lit; } Pattern;
typedef struct Cue { int clip, a, b; wchar_t *text; } Cue;
typedef struct Voice { char *name; int level, ms, prio; wchar_t *text; struct Voice *next; } Voice;

#define HASH 4096
static Entry *g_tab[HASH];
static Pattern *g_pat; static int g_npat, g_cpat;
static Cue *g_cue; static int g_ncue, g_ccue;
static Voice *g_voice[HASH]; static int g_nvoice;
static int g_opt_movie = 1, g_opt_voice = 1;

typedef struct Memo { char *src; int len; wchar_t *dst; struct Memo *next; } Memo;
static Memo *g_memo[HASH]; static int g_nmemo;
static CRITICAL_SECTION g_cs;

static unsigned hash(const char *s, int n)
{
    unsigned h = 2166136261u;
    while (n-- > 0) h = (h ^ (unsigned char)*s++) * 16777619u;
    return h & (HASH - 1);
}

static wchar_t *u8(const char *s, int n)
{
    int w = MultiByteToWideChar(CP_UTF8, 0, s, n, 0, 0);
    wchar_t *r = (wchar_t *)malloc((w + 1) * sizeof *r);
    MultiByteToWideChar(CP_UTF8, 0, s, n, r, w);
    r[w] = 0;
    return r;
}

static int unesc(char *s)
{
    char *o = s, *b = s;
    for (; *s; s++) {
        if (*s == '\\' && s[1]) {
            s++;
            *o++ = *s == 'n' ? '\n' : *s == 'r' ? '\r' : *s == 't' ? '\t' : *s;
        } else *o++ = *s;
    }
    *o = 0;
    return (int)(o - b);
}

/* 每行：E<tab>原文<tab>译文 ；P 同 E 但含 %s/%i 占位 ；C<tab>影片号<tab>起<tab>止<tab>字幕（毫秒）；
   V<tab>音效名<tab>关卡（0 为不限）<tab>毫秒<tab>优先级<tab>字幕 */
static int load_table(const char *path)
{
    FILE *f = fopen(path, "rb");
    long n; char *buf, *p, *line;
    if (!f) return 0;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    buf = (char *)malloc(n + 1);
    n = (long)fread(buf, 1, n, f); buf[n] = 0; fclose(f);
    for (p = buf; *p;) {
        char *a, *b;
        line = p;
        p += strcspn(p, "\r\n");
        while (*p == '\r' || *p == '\n') *p++ = 0;
        if (!line[0] || line[1] != '\t') continue;
        a = line + 2;
        if (line[0] == 'C') {
            Cue c; char *t = a; int k;
            c.clip = strtol(t, &t, 10); c.a = strtol(t, &t, 10); c.b = strtol(t, &t, 10);
            if (*t != '\t') continue;
            k = unesc(++t);
            c.text = u8(t, k);
            if (g_ncue == g_ccue) g_cue = (Cue *)realloc(g_cue, (g_ccue = g_ccue * 2 + 64) * sizeof *g_cue);
            g_cue[g_ncue++] = c;
            continue;
        }
        b = strchr(a, '\t');
        if (!b) continue;
        *b++ = 0;
        if (line[0] == 'V') {
            Voice *v = (Voice *)malloc(sizeof *v); char *t = b; int k; unsigned h;
            v->name = a; v->level = strtol(t, &t, 10); v->ms = strtol(t, &t, 10); v->prio = strtol(t, &t, 10);
            if (*t != '\t') { free(v); continue; }
            k = unesc(++t); v->text = u8(t, k);
            h = hash(a, (int)strlen(a)); v->next = g_voice[h]; g_voice[h] = v; g_nvoice++;
            continue;
        }
        if (line[0] == 'E') {
            Entry *e = (Entry *)malloc(sizeof *e); unsigned h; int k;
            e->len = unesc(a); e->src = a; k = unesc(b); e->dst = u8(b, k);
            h = hash(a, e->len); e->next = g_tab[h]; g_tab[h] = e;
        } else if (line[0] == 'P') {
            Pattern q; int k, i;
            q.len = unesc(a); q.src = a; k = unesc(b); q.dst = u8(b, k);
            for (q.lit = i = 0; i < q.len; i++) { if (a[i] == '%') i++; else q.lit++; }
            if (g_npat == g_cpat) g_pat = (Pattern *)realloc(g_pat, (g_cpat = g_cpat * 2 + 64) * sizeof *g_pat);
            /* 固定文字多的模板优先 */
            for (i = g_npat++; i > 0 && g_pat[i - 1].lit < q.lit; i--) g_pat[i] = g_pat[i - 1];
            g_pat[i] = q;
        }
    }
    return 1; /* buf 由表项引用，不释放 */
}

static wchar_t *lookup(const char *s, int n, int depth);

typedef struct { const char *p; int n; } Cap;
static int match(const char *pat, const char *pe, const char *s, const char *se, Cap *cap, int nc)
{
    while (pat < pe) {
        if (*pat == '%' && pat + 1 < pe) {
            char k = pat[1];
            const char *q = s;
            if (nc >= 9) return -1;
            if (k == 'i') {
                if (q < se && *q == '-') q++;
                while (q < se && *q >= '0' && *q <= '9') q++;
                if (q == s || q[-1] == '-') return -1;
                cap[nc].p = s; cap[nc].n = (int)(q - s);
                pat += 2; s = q; nc++;
                continue;
            }
            /* %s：取最短的非空匹配 */
            for (q = s + 1; q <= se; q++) {
                int r;
                if (q[-1] == '\n') return -1;
                cap[nc].p = s; cap[nc].n = (int)(q - s);
                r = match(pat + 2, pe, q, se, cap, nc + 1);
                if (r >= 0) return r;
            }
            return -1;
        }
        if (s >= se || *s != *pat) return -1;
        s++; pat++;
    }
    return s == se ? nc : -1;
}

static wchar_t *widen(const char *s, int n)
{
    int w = MultiByteToWideChar(CP_ACP, 0, s, n, 0, 0);
    wchar_t *r = (wchar_t *)malloc((w + 1) * sizeof *r);
    MultiByteToWideChar(CP_ACP, 0, s, n, r, w);
    r[w] = 0;
    return r;
}

/* 译文里 %1..%9 引用第几个占位；没有编号时按顺序取 */
static wchar_t *fill(const wchar_t *d, Cap *cap, int nc, int depth)
{
    size_t c = wcslen(d) + 1, o = 0; int k = 0;
    wchar_t *r = (wchar_t *)malloc(c * sizeof *r);
    for (; *d; d++) {
        if (*d == L'%' && d[1]) {
            int i; wchar_t *t; size_t tl;
            d++;
            i = (*d >= L'1' && *d <= L'9') ? *d - L'1' : k++;
            if (i >= nc) continue;
            t = lookup(cap[i].p, cap[i].n, depth + 1);
            if (!t) t = widen(cap[i].p, cap[i].n);
            tl = wcslen(t);
            r = (wchar_t *)realloc(r, (c += tl) * sizeof *r);
            memcpy(r + o, t, tl * sizeof *r); o += tl;
            free(t);
        } else r[o++] = *d;
    }
    r[o] = 0;
    return r;
}

/* 返回 malloc 出来的译文，没有则 NULL */
static wchar_t *lookup(const char *s, int n, int depth)
{
    Entry *e; int i, a, b;
    if (n <= 0 || depth > 4) return 0;
    for (e = g_tab[hash(s, n)]; e; e = e->next)
        if (e->len == n && !memcmp(e->src, s, n)) return _wcsdup(e->dst);
    for (i = 0; i < g_npat; i++) {
        Cap cap[9]; int nc;
        const char *q = g_pat[i].src;
        if (n < g_pat[i].lit || (q[0] != '%' && q[0] != s[0])) continue;
        nc = match(q, q + g_pat[i].len, s, s + n, cap, 0);
        if (nc >= 0) return fill(g_pat[i].dst, cap, nc, depth);
    }
    /* 首尾空白单独保留 */
    for (a = 0; a < n && (s[a] == ' ' || s[a] == '\t'); a++);
    for (b = n; b > a && (s[b - 1] == ' ' || s[b - 1] == '\t'); b--);
    if ((a || b < n) && b > a) {
        wchar_t *t = lookup(s + a, b - a, depth + 1), *r;
        size_t tl;
        if (!t) return 0;
        tl = wcslen(t);
        r = (wchar_t *)malloc((tl + a + n - b + 1) * sizeof *r);
        for (i = 0; i < a; i++) r[i] = s[i];
        memcpy(r + a, t, tl * sizeof *r);
        for (i = b; i < n; i++) r[a + tl + i - b] = s[i];
        r[a + tl + n - b] = 0;
        free(t);
        return r;
    }
    /* 多行拼接的文字逐行查 */
    if (memchr(s, '\n', n)) {
        size_t c = 1, o = 0; int hit = 0;
        wchar_t *r = (wchar_t *)malloc(sizeof *r);
        for (a = 0; a <= n; a = b + 1) {
            int m; wchar_t *t = 0; size_t tl;
            for (b = a; b < n && s[b] != '\n'; b++);
            m = b - a; if (m && s[b - 1] == '\r') m--;
            if (m) { t = lookup(s + a, m, depth + 1); if (t) hit = 1; else t = widen(s + a, m); }
            tl = t ? wcslen(t) : 0;
            r = (wchar_t *)realloc(r, (c += tl + 2) * sizeof *r);
            if (tl) memcpy(r + o, t, tl * sizeof *r);
            o += tl; free(t);
            if (b - a > m) r[o++] = L'\r';
            if (b < n) r[o++] = L'\n';
        }
        r[o] = 0;
        if (hit) return r;
        free(r);
    }
    return 0;
}

/* 带缓存的查询。返回值在缓存清空前有效，调用方须立即使用 */
static const wchar_t *tr(const char *s, int n)
{
    unsigned h; Memo *m; int i;
    if (!s || IsBadReadPtr(s, 1)) return 0;
    if (n < 0) n = (int)strlen(s);
    if (n <= 0 || n > 65535) return 0;
    for (i = 0; i < n && !((s[i] | 32) >= 'a' && (s[i] | 32) <= 'z'); i++);
    if (i == n) return 0;
    h = hash(s, n);
    for (m = g_memo[h]; m; m = m->next)
        if (m->len == n && !memcmp(m->src, s, n)) return m->dst;
    if (g_nmemo > 8192) { /* 计时、坐标之类不断变化的文字会撑大缓存 */
        for (i = 0; i < HASH; i++)
            while ((m = g_memo[i]) != 0) { g_memo[i] = m->next; free(m->src); free(m->dst); free(m); }
        g_nmemo = 0;
    }
    m = (Memo *)malloc(sizeof *m);
    m->src = (char *)malloc(n); memcpy(m->src, s, n); m->len = n;
    m->dst = lookup(s, n, 0);
    m->next = g_memo[h]; g_memo[h] = m; g_nmemo++;
    if (!m->dst && g_log) {
        char t[200]; int k = n < 190 ? n : 190;
        memcpy(t, s, k); t[k] = 0;
        logf_("miss: %s", t);
    }
    return m->dst;
}

/* ---------- 字体 ---------- */
static wchar_t g_facePixel[32] = L"ClawCN Pixel", g_faceSerif[32] = L"ClawCN Serif", g_faceSans[32] = L"ClawCN Sans";
typedef struct { LOGFONTW lf; HFONT f; } FontMemo;
static FontMemo g_font[64]; static int g_nfont;
static HFONT (WINAPI *p_CreateFontIndirectW)(const LOGFONTW *) = CreateFontIndirectW;

/* 游戏不选字体时用的是系统默认字体，按 16 像素高排版。屏幕缩放比例大于 100% 时系统会把它放大，
   文字超出游戏预留的框而被截断，所以遇到它时一律按原来的 16 像素高处理 */
static int system_font(HDC dc)
{
    LOGFONTW lf; HGDIOBJ cur = GetCurrentObject(dc, OBJ_FONT);
    return cur && GetObjectW(cur, sizeof lf, &lf) && (!wcscmp(lf.lfFaceName, L"System") || !wcscmp(lf.lfFaceName, L"Fixedsys"));
}
/* 原字体的行高和基线 */
static int base_metrics(HDC dc, int *asc, int *height)
{
    TEXTMETRICW tm;
    if (system_font(dc)) { *asc = 13; *height = 16; return 1; }
    if (!GetTextMetricsW(dc, &tm)) return 0;
    *asc = tm.tmAscent; *height = tm.tmHeight;
    return 1;
}

static HFONT cn_font(HDC dc)
{
    LOGFONTW lf; TEXTMETRICW tm; int px, i;
    HGDIOBJ cur = GetCurrentObject(dc, OBJ_FONT);
    if (!cur || !GetObjectW(cur, sizeof lf, &lf)) return 0;
    if (!GetTextMetricsW(dc, &tm)) return 0;
    px = tm.tmHeight - tm.tmInternalLeading;
    if (lf.lfHeight < 0) px = -lf.lfHeight;
    if (system_font(dc)) px = 15;
    if (px <= 13) {
        /* 小字用 12 像素点阵体，640x480 画面上笔画才分得清 */
        lf.lfHeight = -12; lf.lfWeight = FW_NORMAL;
        wcscpy(lf.lfFaceName, g_facePixel);
        lf.lfQuality = NONANTIALIASED_QUALITY;
    } else {
        int serif = (lf.lfPitchAndFamily & 0xF0) == FF_ROMAN || wcsstr(lf.lfFaceName, L"Bookman") || wcsstr(lf.lfFaceName, L"Times");
        lf.lfHeight = -px;
        wcscpy(lf.lfFaceName, serif ? g_faceSerif : g_faceSans);
    }
    lf.lfWidth = 0; lf.lfItalic = 0; lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfPitchAndFamily = 0;
    for (i = 0; i < g_nfont; i++) if (!memcmp(&g_font[i].lf, &lf, offsetof(LOGFONTW, lfFaceName)) && !wcscmp(g_font[i].lf.lfFaceName, lf.lfFaceName)) return g_font[i].f;
    if (g_nfont == 64) { for (i = 0; i < 64; i++) DeleteObject(g_font[i].f); g_nfont = 0; }
    g_font[g_nfont].lf = lf;
    return g_font[g_nfont++].f = p_CreateFontIndirectW(&lf);
}

/* ---------- 入口挂钩 ---------- */
/* p 开头 n 字节已复制到跳板 t，把 p 改成跳到 repl */
static int patch(unsigned char *p, int n, unsigned char *t, void *repl, void **orig)
{
    DWORD old;
    *orig = t;
    if (!VirtualProtect(p, n, PAGE_EXECUTE_READWRITE, &old)) return 0;
    {
        unsigned char j[8]; int i;
        j[0] = 0xE9; *(int *)(j + 1) = (int)repl - (int)(p + 5);
        memcpy(p, j, 5);
        for (i = 5; i < n; i++) p[i] = 0x90;
    }
    VirtualProtect(p, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, n);
    return 1;
}

/* 挂游戏本体里的函数。先核对开头字节，版本不同就放弃，不会改错地方 */
static int hook_exe(DWORD addr, const char *sig, int n, void *repl, void **orig)
{
    unsigned char *p = (unsigned char *)addr, *t;
    if (IsBadReadPtr(p, n) || memcmp(p, sig, n)) { logf_("exe %08X: signature mismatch", addr); return 0; }
    t = (unsigned char *)VirtualAlloc(0, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!t) return 0;
    memcpy(t, p, n); t[n] = 0xE9;
    *(int *)(t + n + 1) = (int)(p + n) - (int)(t + n + 5);
    return patch(p, n, t, repl, orig);
}

static int hook(const char *mod, const char *name, void *repl, void **orig)
{
    HMODULE m = GetModuleHandleA(mod);
    unsigned char *p, *t; int n = 0;
    if (!m) m = LoadLibraryA(mod);
    p = m ? (unsigned char *)GetProcAddress(m, name) : 0;
    if (!p) { logf_("hook %s: not found", name); return 0; }
    t = (unsigned char *)VirtualAlloc(0, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!t) return 0;
    if (p[0] == 0xE9) { /* 已被别的模块挂过：先跳到它那里 */
        n = 5; t[0] = 0xE9;
        *(int *)(t + 1) = (int)(p + 5 + *(int *)(p + 1)) - (int)(t + 5);
    } else {
        while (n < 5) {
            unsigned char *q = p + n;
            if (q[0] == 0x8B && (q[1] == 0xFF || q[1] == 0xEC)) n += 2;        /* mov edi,edi / mov ebp,esp */
            else if (q[0] >= 0x50 && q[0] <= 0x5F) n += 1;                      /* push/pop reg */
            else if (q[0] == 0x6A) n += 2;                                      /* push imm8 */
            else if (q[0] == 0x68 || q[0] == 0xB8 || q[0] == 0xA1) n += 5;      /* push imm32 / mov eax */
            else if (q[0] == 0x83 && (q[1] == 0xEC || q[1] == 0xE4)) n += 3;    /* sub esp / and esp */
            else if (q[0] == 0x81 && q[1] == 0xEC) n += 6;
            else if (q[0] == 0xFF && q[1] == 0x25) n += 6;                      /* jmp [mem] */
            else if (q[0] == 0x83 && q[1] == 0x3D) n += 7;                      /* cmp [mem],imm8 */
            else if (q[0] == 0x33 && q[1] >= 0xC0) n += 2;                      /* xor r,r */
            else {
                logf_("hook %s: prologue %02X %02X %02X %02X %02X %02X", name, p[0], p[1], p[2], p[3], p[4], p[5]);
                VirtualFree(t, 0, MEM_RELEASE);
                return 0;
            }
        }
        memcpy(t, p, n);
        t[n] = 0xE9;
        *(int *)(t + n + 1) = (int)(p + n) - (int)(t + n + 5);
    }
    return patch(p, n, t, repl, orig);
}


static BOOL (WINAPI *o_TextOutA)(HDC, int, int, LPCSTR, int);
static BOOL (WINAPI *o_ExtTextOutA)(HDC, int, int, UINT, const RECT *, LPCSTR, UINT, const INT *);
static int (WINAPI *o_DrawTextA)(HDC, LPCSTR, int, LPRECT, UINT);
static BOOL (WINAPI *o_GetTextExtentPoint32A)(HDC, LPCSTR, int, LPSIZE);
static int (WINAPI *o_MessageBoxA)(HWND, LPCSTR, LPCSTR, UINT);
static BOOL (WINAPI *o_SetDlgItemTextA)(HWND, int, LPCSTR);
static BOOL (WINAPI *o_SetWindowTextA)(HWND, LPCSTR);
static INT_PTR (WINAPI *o_DialogBoxParamA)(HINSTANCE, LPCSTR, HWND, DLGPROC, LPARAM);
static HWND (WINAPI *o_CreateDialogIndirectParamA)(HINSTANCE, LPCDLGTEMPLATEA, HWND, DLGPROC, LPARAM);
static HWND (WINAPI *o_CreateWindowExA)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
static LRESULT (WINAPI *o_SendMessageA)(HWND, UINT, WPARAM, LPARAM);
static MCIERROR (WINAPI *o_mciSendCommandA)(MCIDEVICEID, UINT, DWORD_PTR, DWORD_PTR);

#define ENTER EnterCriticalSection(&g_cs)
#define LEAVE LeaveCriticalSection(&g_cs)

/* 译文；没有译文、但系统默认字体被放大时返回原文，好用合适大小的字体来画。在 g_cs 内使用 */
static const wchar_t *shown(HDC dc, const char *s, int n)
{
    static wchar_t *last; TEXTMETRICW tm; const wchar_t *t = tr(s, n);
    if (t || !s || IsBadReadPtr(s, 1) || !system_font(dc) || !GetTextMetricsW(dc, &tm) || tm.tmHeight <= 18) return t;
    if (n < 0) n = (int)strlen(s);
    if (n <= 0 || n > 65535) return 0;
    free(last);
    return last = widen(s, n);
}

static BOOL WINAPI h_TextOutA(HDC dc, int x, int y, LPCSTR s, int n)
{
    const wchar_t *t; BOOL r;
    ENTER;
    t = shown(dc, s, n);
    if (t) {
        TEXTMETRICW b; HFONT f; HGDIOBJ o; int asc, hh, ok = base_metrics(dc, &asc, &hh);
        f = cn_font(dc); o = f ? SelectObject(dc, f) : 0;
        /* 中文字体的上沿比原字体高，按基线对齐，否则文字会偏低 */
        if (ok && !(GetTextAlign(dc) & (TA_BASELINE | TA_UPDATECP)) && GetTextMetricsW(dc, &b)) y += asc - b.tmAscent;
        r = TextOutW(dc, x, y, t, (int)wcslen(t));
        if (o) SelectObject(dc, o);
        LEAVE;
        return r;
    }
    LEAVE;
    return o_TextOutA(dc, x, y, s, n);
}

static BOOL WINAPI h_ExtTextOutA(HDC dc, int x, int y, UINT fl, const RECT *rc, LPCSTR s, UINT n, const INT *dx)
{
    const wchar_t *t; BOOL r;
    if (s && n && !(fl & ETO_GLYPH_INDEX)) {
        ENTER;
        t = tr(s, (int)n);
        if (t) {
            HFONT f = cn_font(dc); HGDIOBJ o = f ? SelectObject(dc, f) : 0;
            r = ExtTextOutW(dc, x, y, fl, rc, t, (UINT)wcslen(t), 0);
            if (o) SelectObject(dc, o);
            LEAVE;
            return r;
        }
        LEAVE;
    }
    return o_ExtTextOutA(dc, x, y, fl, rc, s, n, dx);
}

static int WINAPI h_DrawTextA(HDC dc, LPCSTR s, int n, LPRECT rc, UINT fl)
{
    const wchar_t *t; int r;
    ENTER;
    t = shown(dc, s, n);
    if (t) {
        TEXTMETRICW b; RECT q; int asc, hh, ok = base_metrics(dc, &asc, &hh);
        HFONT f = cn_font(dc); HGDIOBJ o = f ? SelectObject(dc, f) : 0;
        if (rc && ok && (fl & DT_SINGLELINE) && !(fl & (DT_CALCRECT | DT_VCENTER | DT_BOTTOM)) && GetTextMetricsW(dc, &b)) {
            /* 单行文字按基线对齐；中文字体的行高含较多空白，超出框的只是空白，不裁剪 */
            q = *rc; OffsetRect(&q, 0, asc - b.tmAscent);
            r = DrawTextW(dc, t, -1, &q, (fl & ~DT_MODIFYSTRING) | (b.tmHeight > rc->bottom - rc->top ? DT_NOCLIP : 0));
        } else r = DrawTextW(dc, t, -1, rc, fl & ~DT_MODIFYSTRING);
        if (o) SelectObject(dc, o);
        LEAVE;
        return r;
    }
    LEAVE;
    return o_DrawTextA(dc, s, n, rc, fl);
}

static BOOL WINAPI h_GetTextExtentPoint32A(HDC dc, LPCSTR s, int n, LPSIZE sz)
{
    const wchar_t *t; BOOL r;
    ENTER;
    t = shown(dc, s, n);
    if (t) {
        int asc, hh, ok = base_metrics(dc, &asc, &hh);
        HFONT f = cn_font(dc); HGDIOBJ o = f ? SelectObject(dc, f) : 0;
        r = GetTextExtentPoint32W(dc, t, (int)wcslen(t), sz);
        if (o) SelectObject(dc, o);
        if (r && ok) sz->cy = hh; /* 行高仍按原字体算，与 TextOutA 的基线对齐一致 */
        LEAVE;
        return r;
    }
    LEAVE;
    return o_GetTextExtentPoint32A(dc, s, n, sz);
}

static wchar_t *dup(const char *s)
{
    const wchar_t *t; wchar_t *r;
    if (!s) return 0;
    ENTER; t = tr(s, -1); r = t ? _wcsdup(t) : 0; LEAVE;
    return r;
}

static int WINAPI h_MessageBoxA(HWND w, LPCSTR s, LPCSTR c, UINT fl)
{
    wchar_t *t = dup(s), *u = dup(c); int r;
    if (!t && !u) return o_MessageBoxA(w, s, c, fl);
    if (!t && s) t = widen(s, -1);
    if (!u && c) u = widen(c, -1);
    r = MessageBoxW(w, t, u, fl);
    free(t); free(u);
    return r;
}

static BOOL WINAPI h_SetDlgItemTextA(HWND w, int id, LPCSTR s)
{
    wchar_t *t = dup(s); BOOL r;
    if (!t) return o_SetDlgItemTextA(w, id, s);
    r = SetDlgItemTextW(w, id, t);
    free(t);
    return r;
}

static BOOL WINAPI h_SetWindowTextA(HWND w, LPCSTR s)
{
    wchar_t *t = dup(s); BOOL r;
    if (!t) return o_SetWindowTextA(w, s);
    r = IsWindowUnicode(w) ? SetWindowTextW(w, t) : (BOOL)DefWindowProcW(w, WM_SETTEXT, 0, (LPARAM)t);
    free(t);
    return r;
}

static HWND WINAPI h_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR txt, DWORD st, int x, int y, int w, int h, HWND p, HMENU m, HINSTANCE hi, LPVOID lp)
{
    if (cls && !IS_INTRESOURCE(cls) && txt && (st & WS_CHILD) && (!_stricmp(cls, "BUTTON") || !_stricmp(cls, "STATIC"))) {
        wchar_t *t = dup(txt);
        if (t) {
            HWND r = CreateWindowExW(ex, _stricmp(cls, "BUTTON") ? L"STATIC" : L"BUTTON", t, st, x, y, w, h, p, m, hi, lp);
            free(t);
            return r;
        }
    }
    return o_CreateWindowExA(ex, cls, txt, st, x, y, w, h, p, m, hi, lp);
}

/* 列表项只译两处：选关下拉框和联机设置列表。按键名要被游戏读回比较，自制关卡名是文件名，都保持原文 */
static LRESULT WINAPI h_SendMessageA(HWND w, UINT m, WPARAM a, LPARAM b)
{
    if (b && (m == CB_ADDSTRING || m == LB_ADDSTRING)) {
        DWORD ra = (DWORD)_ReturnAddress();
        if ((m == CB_ADDSTRING && ra >= 0x487B00 && ra < 0x487D00) || (m == LB_ADDSTRING && ra >= 0x49ED00 && ra < 0x49EF00)) {
            wchar_t *t = dup((LPCSTR)b);
            if (t) { LRESULT r = SendMessageW(w, m, a, (LPARAM)t); free(t); return r; }
        }
    }
    return o_SendMessageA(w, m, a, b);
}

/* ---------- 对话框模板 ---------- */
typedef struct { BYTE *p; size_t n, c; } Buf;
static void put(Buf *b, const void *d, size_t n)
{
    if (b->n + n > b->c) b->p = (BYTE *)realloc(b->p, b->c = (b->n + n) * 2 + 256);
    memcpy(b->p + b->n, d, n); b->n += n;
}
static void align4(Buf *b) { static const WORD z = 0; while (b->n & 3) put(b, &z, 2); }

/* 模板里的文字也按原文查表；返回跳过的 WORD 数 */
static const WORD *copy_sz(Buf *b, const WORD *s, int translate)
{
    if (*s == 0xFFFF) { put(b, s, 4); return s + 2; }
    if (translate && *s) {
        char a[1024]; int n = WideCharToMultiByte(1252, 0, (LPCWCH)s, -1, a, sizeof a, 0, 0);
        wchar_t *t = n ? dup(a) : 0;
        if (t) { put(b, t, (wcslen(t) + 1) * 2); free(t); return s + wcslen((LPCWCH)s) + 1; }
    }
    { size_t n = wcslen((LPCWCH)s) + 1; put(b, s, n * 2); return s + n; }
}

/* 模板里各控件的位置，单位是对话框单位；第 0 项是对话框自己 */
typedef struct { short x, y, w, h; WORD id; } Place;
typedef struct { DLGPROC fn; LPARAM lp; int n; Place at[64]; } Layout;

static void *tr_template(const void *src, Layout *lay)
{
    const WORD *s = (const WORD *)src; Buf b = {0};
    int ex = s[0] == 1 && s[1] == 0xFFFF, cnt, i;
    DWORD style = ex ? *(DWORD *)(s + 6) : *(DWORD *)s;
    const wchar_t *face = L"Microsoft YaHei UI";
    memcpy(&lay->at[0], s + (ex ? 9 : 5), 8); lay->n = 1;
    if (ex) { cnt = s[8]; put(&b, s, 26); s += 13; }
    else { cnt = s[4]; put(&b, s, 18); s += 9; }
    s = copy_sz(&b, s, 0);
    s = copy_sz(&b, s, 0);
    s = copy_sz(&b, s, 1);
    if (style & DS_SETFONT) {
        WORD pt = s[0]; put(&b, &pt, 2); s++;
        if (ex) { WORD w = s[0]; BYTE x[2] = {0, DEFAULT_CHARSET}; put(&b, &w, 2); put(&b, x, 2); s += 2; }
        put(&b, face, (wcslen(face) + 1) * 2);
        s += wcslen((LPCWCH)s) + 1;
    }
    for (i = 0; i < cnt; i++) {
        size_t off = (BYTE *)s - (BYTE *)src;
        WORD cls, extra;
        if (off & 3) s = (const WORD *)((BYTE *)src + ((off + 3) & ~3u));
        align4(&b);
        if (lay->n < 64) { memcpy(&lay->at[lay->n], s + (ex ? 6 : 4), 8); lay->at[lay->n++].id = s[ex ? 10 : 8]; }
        put(&b, s, ex ? 24 : 18); s += ex ? 12 : 9;
        cls = s[0] == 0xFFFF ? s[1] : 0;
        s = copy_sz(&b, s, 0);
        s = copy_sz(&b, s, cls != 0x81 && cls != 0x83 && cls != 0x85);
        extra = *s++;
        put(&b, &extra, 2);
        if (extra) { put(&b, s, ex ? extra : extra - 2); s = (const WORD *)((BYTE *)s + (ex ? extra : extra - 2)); }
    }
    return b.p;
}

static HWND main_window(void);
/* 对话框按字号换算尺寸，屏幕缩放比例大于 100% 时会跟着放大。可是游戏把对话框画进自己 480 行左右的画面里，
   放大后就超出画面。游戏窗口已经打开时，改回原来的换算（每单位 6x13 像素的四分之一和八分之一）和 12 像素字 */
#define DX(v) MulDiv(v, 6, 4)
#define DY(v) MulDiv(v, 13, 8)
/* 系统画的复选框和单选框会随屏幕缩放变大，超出控件。这里按原来的 13 像素自己画 */
static LRESULT CALLBACK box_proc(HWND w, UINT m, WPARAM a, LPARAM b, UINT_PTR id, DWORD_PTR ref)
{
    LRESULT r;
    if (m == WM_PAINT) {
        PAINTSTRUCT ps; RECT c, k; HBRUSH br; HGDIOBJ of; wchar_t t[128];
        HDC dc = BeginPaint(w, &ps); LRESULT st = SendMessageW(w, BM_GETSTATE, 0, 0), ck = SendMessageW(w, BM_GETCHECK, 0, 0);
        int type = GetWindowLongW(w, GWL_STYLE) & 15, radio = type == BS_RADIOBUTTON || type == BS_AUTORADIOBUTTON;
        GetClientRect(w, &c);
        of = SelectObject(dc, (HGDIOBJ)SendMessageW(w, WM_GETFONT, 0, 0));
        br = (HBRUSH)SendMessageW(GetParent(w), WM_CTLCOLORSTATIC, (WPARAM)dc, (LPARAM)w);
        if (br) FillRect(dc, &c, br);
        SetRect(&k, 0, (c.bottom - 13) / 2, 13, (c.bottom - 13) / 2 + 13);
        DrawFrameControl(dc, &k, DFC_BUTTON, (radio ? DFCS_BUTTONRADIO : DFCS_BUTTONCHECK) | (ck ? DFCS_CHECKED : 0)
            | (st & BST_PUSHED ? DFCS_PUSHED : 0) | (IsWindowEnabled(w) ? 0 : DFCS_INACTIVE));
        GetWindowTextW(w, t, 128); c.left = 17;
        SetBkMode(dc, TRANSPARENT);
        if (!IsWindowEnabled(w)) SetTextColor(dc, GetSysColor(COLOR_GRAYTEXT));
        DrawTextW(dc, t, -1, &c, DT_SINGLELINE | DT_VCENTER);
        if (st & BST_FOCUS) { k = c; DrawTextW(dc, t, -1, &k, DT_SINGLELINE | DT_CALCRECT); k.left--; k.right++; k.top = 0; k.bottom = c.bottom; DrawFocusRect(dc, &k); }
        SelectObject(dc, of); EndPaint(w, &ps);
        return 0;
    }
    r = DefSubclassProc(w, m, a, b);
    if (m == BM_SETCHECK || m == BM_SETSTATE || m == WM_SETFOCUS || m == WM_KILLFOCUS || m == WM_ENABLE || m == WM_SETTEXT || m == WM_LBUTTONDOWN || m == WM_LBUTTONUP)
        RedrawWindow(w, 0, 0, RDW_INVALIDATE | RDW_UPDATENOW);
    else if (m == WM_NCDESTROY) RemoveWindowSubclass(w, box_proc, id);
    return r;
}

/* 单行标签放不下译文时，往两边的空白处放宽：右边最多 3 像素，其余往左；左对齐的只往右 */
static int label_extra(HWND c, HFONT f, int width)
{
    wchar_t t[128]; char cls[16]; HDC dc; HGDIOBJ o; RECT q = {0};
    if (!GetClassNameA(c, cls, sizeof cls) || _stricmp(cls, "Static") || (GetWindowLongW(c, GWL_STYLE) & 15) > SS_RIGHT || !GetWindowTextW(c, t, 128)) return 0;
    dc = GetDC(c); o = SelectObject(dc, f);
    DrawTextW(dc, t, -1, &q, DT_SINGLELINE | DT_CALCRECT);
    SelectObject(dc, o); ReleaseDC(c, dc);
    return q.right > width && q.right <= width + 20 ? q.right - width : 0;
}

static void fit_dialog(HWND w, const Layout *lay)
{
    static HFONT font; HWND m = main_window(), c; RECT r = {0}, g; POINT o = {0, 0}; char cls[32]; int i;
    if (!m || m == w || !GetClassNameA(m, cls, sizeof cls) || strcmp(cls, "Claw") || !IsWindowVisible(m)) return;
    if (!font) {
        LOGFONTW lf = {0};
        lf.lfHeight = -12; lf.lfCharSet = DEFAULT_CHARSET; lf.lfQuality = NONANTIALIASED_QUALITY; wcscpy(lf.lfFaceName, g_facePixel);
        font = p_CreateFontIndirectW(&lf);
    }
    SendMessageW(w, WM_SETFONT, (WPARAM)font, 0);
    for (i = 1, c = GetWindow(w, GW_CHILD); c && i < lay->n; i++, c = GetWindow(c, GW_HWNDNEXT)) {
        const Place *p = &lay->at[i];
        if ((WORD)GetDlgCtrlID(c) != p->id) { logf_("dialog item %d: id %d, expected %d", i, GetDlgCtrlID(c), p->id); break; }
        SendMessageW(c, WM_SETFONT, (WPARAM)font, 0);
        {
            int x = DX(p->x), cx = DX(p->w), k = p->h <= 10 ? label_extra(c, font, cx) : 0, st = GetWindowLongW(c, GWL_STYLE) & 15;
            if (k && st == SS_RIGHT) x -= k > 3 ? k - 3 : 0;
            else if (k && st == SS_CENTER) x -= k / 2;
            MoveWindow(c, x, DY(p->y), cx + k, DY(p->h), FALSE);
            if (GetClassNameA(c, cls, sizeof cls) && !_stricmp(cls, "Button") && st >= BS_CHECKBOX && st <= BS_AUTORADIOBUTTON && st != BS_GROUPBOX && st != BS_USERBUTTON)
                SetWindowSubclass(c, box_proc, 1, 0);
        }
    }
    r.right = DX(lay->at[0].w); r.bottom = DY(lay->at[0].h);
    AdjustWindowRectEx(&r, GetWindowLongW(w, GWL_STYLE), FALSE, GetWindowLongW(w, GWL_EXSTYLE));
    r.right -= r.left; r.bottom -= r.top;
    GetClientRect(m, &g); ClientToScreen(m, &o);
    MoveWindow(w, o.x + (g.right - r.right) / 2, o.y + (g.bottom - r.bottom) / 2, r.right, r.bottom, FALSE);
}

/* 只经手 WM_INITDIALOG：先排好版，再把窗口过程换回游戏自己的 */
static Layout *g_lay;
static INT_PTR CALLBACK dlg_proc(HWND w, UINT m, WPARAM a, LPARAM b)
{
    if (m == WM_INITDIALOG) {
        Layout *lay = (Layout *)b;
        SetWindowLongW(w, DWL_DLGPROC, (LONG)lay->fn);
        fit_dialog(w, lay);
        return lay->fn ? lay->fn(w, m, a, lay->lp) : TRUE;
    }
    return g_lay && g_lay->fn ? g_lay->fn(w, m, a, b) : FALSE;
}

static INT_PTR WINAPI h_DialogBoxParamA(HINSTANCE hi, LPCSTR name, HWND w, DLGPROC fn, LPARAM lp)
{
    HRSRC r = FindResourceA(hi, name, (LPCSTR)RT_DIALOG);
    HGLOBAL g = r ? LoadResource(hi, r) : 0;
    const void *t = g ? LockResource(g) : 0;
    void *c; INT_PTR ret; Layout lay = {fn, lp};
    if (!t) return o_DialogBoxParamA(hi, name, w, fn, lp);
    c = tr_template(t, &lay);
    /* 用 W 版创建，控件才能保存系统代码页之外的汉字 */
    g_lay = &lay;
    ret = DialogBoxIndirectParamW(hi, (LPCDLGTEMPLATEW)c, w, dlg_proc, (LPARAM)&lay);
    if (g_lay == &lay) g_lay = 0;
    free(c);
    return ret;
}

static HWND WINAPI h_CreateDialogIndirectParamA(HINSTANCE hi, LPCDLGTEMPLATEA t, HWND w, DLGPROC fn, LPARAM lp)
{
    void *c; HWND r; Layout lay = {fn, lp};
    if (!t) return o_CreateDialogIndirectParamA(hi, t, w, fn, lp);
    c = tr_template(t, &lay);
    g_lay = &lay;
    r = CreateDialogIndirectParamW(hi, (LPCDLGTEMPLATEW)c, w, dlg_proc, (LPARAM)&lay);
    if (g_lay == &lay) g_lay = 0;
    free(c);
    return r;
}

/* ---------- 字幕窗口 ---------- */
/* 几个角色会同时说话，每句占一个窗口。0 号窗口也用来放过场动画的字幕 */
#define SLOTS 4
typedef struct { BYTE *p; DWORD vt, id; int bubble; } Speaker;
typedef struct { HWND w; const Voice *v; DWORD start, end; Speaker who; int gx, gy, x, y, cx, cy, sw, sh; } Slot;
typedef struct { int x, y, w, h, gw, gh; } View; /* 画面在屏幕上的位置，和游戏自己的分辨率 */
static Slot g_slot[SLOTS]; static HWND g_owner; static View g_view;
static MCIDEVICEID g_dev; static int g_clip = -1, g_frames, g_shown = -1;
static DWORD g_ov_thread, g_ov_time; static int g_say_level;
static BYTE *(*p_claw)(void); static int (*p_camera)(int *, int *);

static HWND main_window(void)
{
    HWND w = FindWindowA("Claw", 0); DWORD pid = 0;
    if (w) GetWindowThreadProcessId(w, &pid);
    if (pid == GetCurrentProcessId()) return w;
    w = GetForegroundWindow();
    if (w) { GetWindowThreadProcessId(w, &pid); if (pid == GetCurrentProcessId()) return GetAncestor(w, GA_ROOT); }
    w = GetActiveWindow();
    return w ? GetAncestor(w, GA_ROOT) : 0;
}

/* 把文字画成带黑描边的 32 位图。返回 DIB，*w *h 为尺寸 */
static HBITMAP render(const wchar_t *text, int maxw, int px, int *w, int *h, DWORD **bits)
{
    HDC dc = CreateCompatibleDC(0); LOGFONTW lf = {0}; HFONT f; HGDIOBJ of, ob;
    RECT rc = {0, 0, maxw, 0}; BITMAPINFO bi = {0}; HBITMAP bm; DWORD *p; BYTE *m, *d;
    int r = px / 11 + 1, W, H, x, y, i, j;
    lf.lfHeight = -px; lf.lfWeight = FW_BOLD; lf.lfCharSet = DEFAULT_CHARSET; lf.lfQuality = ANTIALIASED_QUALITY;
    wcscpy(lf.lfFaceName, g_faceSerif);
    f = p_CreateFontIndirectW(&lf); of = SelectObject(dc, f);
    DrawTextW(dc, text, -1, &rc, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
    W = rc.right + 2 * r + 4; H = rc.bottom + 2 * r + 4;
    bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    bm = CreateDIBSection(dc, &bi, 0, (void **)&p, 0, 0);
    ob = SelectObject(dc, bm);
    SetTextColor(dc, 0xFFFFFF); SetBkMode(dc, TRANSPARENT);
    OffsetRect(&rc, r + 2, r + 2);
    DrawTextW(dc, text, -1, &rc, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
    GdiFlush();
    m = (BYTE *)malloc(W * H);
    for (i = 0; i < W * H; i++) m[i] = (BYTE)(p[i] >> 8);
    /* 描边：只需从笔画边缘的像素向外扩，四周都是实心的像素不用管 */
    d = (BYTE *)malloc(W * H); memcpy(d, m, W * H);
    for (y = 1; y < H - 1; y++) for (x = 1; x < W - 1; x++) {
        BYTE *q = m + y * W + x, c = *q;
        if (!c || (c == 255 && q[-1] == 255 && q[1] == 255 && q[-W] == 255 && q[W] == 255)) continue;
        for (j = -r; j <= r; j++) for (i = -r; i <= r; i++) {
            int yy = y + j, xx = x + i;
            if (i * i + j * j > r * r + 1 || xx < 0 || yy < 0 || xx >= W || yy >= H) continue;
            if (d[yy * W + xx] < c) d[yy * W + xx] = c;
        }
    }
    for (i = 0; i < W * H; i++) {
        int v = m[i], a = v + (255 - v) * d[i] / 255 * 230 / 255;
        p[i] = (DWORD)a << 24 | v << 16 | (v * 250 / 255) << 8 | (v * 235 / 255);
    }
    free(m); free(d);
    SelectObject(dc, ob); SelectObject(dc, of); DeleteObject(f); DeleteDC(dc);
    *w = W; *h = H; *bits = p;
    return bm;
}

/* 画面放大组件会让 GetClientRect 报告游戏自己的分辨率，窗口的实际大小要从 GetWindowInfo 取 */
static int get_view(View *v)
{
    WINDOWINFO wi; RECT c; int W, H;
    wi.cbSize = sizeof wi;
    if (!g_owner || !GetWindowInfo(g_owner, &wi) || !GetClientRect(g_owner, &c)) return 0;
    W = wi.rcClient.right - wi.rcClient.left; H = wi.rcClient.bottom - wi.rcClient.top;
    if (W < 64 || H < 64 || c.right < 64 || c.bottom < 64) return 0;
    v->gw = c.right; v->gh = c.bottom;
    /* 按比例放大后居中，两侧或上下可能留黑边 */
    if ((double)W / c.right < (double)H / c.bottom) { v->w = W; v->h = MulDiv(c.bottom, W, c.right); }
    else { v->h = H; v->w = MulDiv(c.right, H, c.bottom); }
    v->x = wi.rcClient.left + (W - v->w) / 2; v->y = wi.rcClient.top + (H - v->h) / 2;
    return 1;
}

static void slot_move(Slot *s, int x, int y)
{
    POINT pos;
    if (s->x == x && s->y == y) return;
    pos.x = s->x = x; pos.y = s->y = y;
    UpdateLayeredWindow(s->w, 0, &pos, 0, 0, 0, 0, 0, 0);
}

/* 重画一个窗口里的文字，不改位置。movie 为真时用过场字幕的字号 */
static void slot_text(Slot *s, const wchar_t *text, int movie)
{
    POINT z = {0, 0}; SIZE sz; int w, h, px = movie ? g_view.h / 20 : g_view.h / 28;
    HBITMAP bm; DWORD *bits; HDC dc; HGDIOBJ ob; BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    if (px < 14) px = 14;
    bm = render(text, s->who.p ? g_view.w * 4 / 10 : g_view.w * 9 / 10, px, &w, &h, &bits);
    dc = CreateCompatibleDC(0); ob = SelectObject(dc, bm);
    sz.cx = s->cx = w; sz.cy = s->cy = h; s->sw = g_view.w; s->sh = g_view.h; s->x = s->y = -32000;
    { POINT pos = {-32000, -32000}; UpdateLayeredWindow(s->w, 0, &pos, &sz, dc, &z, 0, &bf, ULW_ALPHA); }
    SelectObject(dc, ob); DeleteDC(dc); DeleteObject(bm);
}

/* 说话的角色还在不在。对象被删除后地址可能挪作他用，所以同时核对虚表和编号 */
static int alive(const Speaker *k)
{
    return k->p && !IsBadReadPtr(k->p, 0x1A0) && *(DWORD *)k->p == k->vt && *(DWORD *)(k->p + 4) == k->id && !(*(DWORD *)(k->p + 8) & 0x10000);
}
static void set_speaker(Speaker *k, BYTE *obj, int bubble)
{
    memset(k, 0, sizeof *k);
    if (!obj || IsBadReadPtr(obj, 0x1A0)) return;
    k->p = obj; k->vt = *(DWORD *)obj; k->id = *(DWORD *)(obj + 4); k->bubble = bubble;
}
/* 角色头顶在游戏画面里的坐标 */
static int head_of(const Speaker *k, int *x, int *y)
{
    int cx, cy, top;
    if (!alive(k) || !p_camera || !p_camera(&cx, &cy)) return 0;
    top = *(int *)(k->p + 0x138);
    if (top > 0 || top < -200) top = -60;
    *x = *(int *)(k->p + 0x5C) - cx;
    *y = *(int *)(k->p + 0x60) - cy + top - (k->bubble ? 48 : 6); /* 有说话气泡的再让出气泡的高度 */
    return 1;
}

/* 摆放各条字幕：有说话角色的放在头顶，其余在画面底部；互相重叠时后说的往上让 */
static void slots_place(void)
{
    int i, j, k, n = 0, order[SLOTS], x, y, m = g_view.h / 60;
    for (i = 0; i < SLOTS; i++) if (g_slot[i].v) {
        for (j = n++; j > 0 && (int)(g_slot[order[j - 1]].start - g_slot[i].start) > 0; j--) order[j] = order[j - 1];
        order[j] = i;
    }
    for (i = 0; i < n; i++) {
        Slot *s = &g_slot[order[i]];
        if (s->who.p) {
            int gx, gy;
            if (head_of(&s->who, &gx, &gy)) { s->gx = gx; s->gy = gy; } /* 角色已消失则留在最后的位置 */
            x = g_view.x + MulDiv(s->gx, g_view.w, g_view.gw) - s->cx / 2;
            y = g_view.y + MulDiv(s->gy, g_view.h, g_view.gh) - s->cy;
        } else {
            x = g_view.x + (g_view.w - s->cx) / 2;
            y = g_view.y + g_view.h - s->cy - g_view.h / 24;
        }
        if (x > g_view.x + g_view.w - m - s->cx) x = g_view.x + g_view.w - m - s->cx;
        if (x < g_view.x + m) x = g_view.x + m;
        if (y > g_view.y + g_view.h - m - s->cy) y = g_view.y + g_view.h - m - s->cy;
        if (y < g_view.y + m) y = g_view.y + m;
        for (k = 0; k < 2; k++) for (j = 0; j < i; j++) { /* 上方没有空间时改放到下面 */
            Slot *q = &g_slot[order[j]];
            if (x < q->x + q->cx && q->x < x + s->cx && y < q->y + q->cy && q->y < y + s->cy)
                y = q->y - s->cy >= g_view.y ? q->y - s->cy : q->y + q->cy;
        }
        slot_move(s, x, y);
    }
}

static void slot_hide(Slot *s) { s->v = 0; if (s->w) ShowWindow(s->w, SW_HIDE); }

static int (*p_level)(void);
static int movie_pos(void)
{
    MCI_STATUS_PARMS sp = {0};
    sp.dwItem = MCI_STATUS_POSITION;
    if (o_mciSendCommandA(g_dev, MCI_STATUS, MCI_STATUS_ITEM, (DWORD_PTR)&sp)) return -1;
    return g_frames ? MulDiv((int)sp.dwReturn, 1001, 30) : (int)sp.dwReturn;
}

static void tick(void)
{
    int t = movie_pos(), i, k = -1; View v; Slot *s = &g_slot[0];
    if (t < 0) return;
    for (i = 0; i < g_ncue; i++) if (g_cue[i].clip == g_clip && t >= g_cue[i].a && t < g_cue[i].b) { k = i; break; }
    if (!get_view(&v)) k = -1;
    if (k == g_shown && (k < 0 || !memcmp(&v, &g_view, sizeof v))) return;
    g_shown = k;
    if (k < 0) { slot_hide(s); return; }
    g_view = v; memset(&s->who, 0, sizeof s->who);
    slot_text(s, g_cue[k].text, 1);
    slot_move(s, v.x + (v.w - s->cx) / 2, v.y + v.h - s->cy - v.h / 24);
    ShowWindow(s->w, SW_SHOWNOACTIVATE);
}

static void say_tick(void)
{
    int i, n = 0; View v; DWORD now = GetTickCount();
    for (i = 0; i < SLOTS; i++) if (g_slot[i].v) {
        if ((int)(now - g_slot[i].end) >= 0 || p_level() != g_say_level) slot_hide(&g_slot[i]); else n++;
    }
    if (!n || !get_view(&v)) return;
    g_view = v;
    for (i = 0; i < SLOTS; i++) if (g_slot[i].v && (g_slot[i].sw != v.w || g_slot[i].sh != v.h)) slot_text(&g_slot[i], g_slot[i].v->text, 0);
    slots_place();
}

static LRESULT CALLBACK ov_proc(HWND w, UINT m, WPARAM a, LPARAM b)
{
    if (m == WM_TIMER) { if (g_clip >= 0) tick(); else say_tick(); return 0; }
    if (m == WM_NCHITTEST) return HTTRANSPARENT;
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcW(w, m, a, b);
}

static void overlay_stop(void)
{
    int i;
    for (i = 0; i < SLOTS; i++) { if (g_slot[i].w && IsWindow(g_slot[i].w)) DestroyWindow(g_slot[i].w); memset(&g_slot[i], 0, sizeof g_slot[i]); }
    g_shown = -1;
}

static void overlay_start(void)
{
    static int reg; int i;
    HINSTANCE hi = GetModuleHandleA(0);
    if (!reg) {
        WNDCLASSW wc = {0};
        wc.lpfnWndProc = ov_proc; wc.hInstance = hi; wc.lpszClassName = L"ClawCNSubtitle";
        RegisterClassW(&wc); reg = 1;
    }
    overlay_stop();
    g_owner = main_window();
    for (i = 0; i < SLOTS; i++)
        g_slot[i].w = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"ClawCNSubtitle", L"", WS_POPUP, 0, 0, 1, 1, g_owner, 0, hi, 0);
    g_ov_thread = GetCurrentThreadId();
    SetTimer(g_slot[0].w, 1, 30, 0);
    get_view(&g_view);
    logf_("overlay clip=%d owner=%p view=%d,%d %dx%d game=%dx%d frames=%d", g_clip, g_owner, g_view.x, g_view.y, g_view.w, g_view.h, g_view.gw, g_view.gh, g_frames);
}

static void movie_stop(void) { overlay_stop(); g_clip = -1; g_dev = 0; }

static int clip_of(const char *s)
{
    const char *b = s, *p; int n;
    if (!s || IsBadReadPtr(s, 1)) return -1;
    for (p = s; *p; p++) if (*p == '\\' || *p == '/') b = p + 1;
    if (_strnicmp(b, "CLAW", 4) || b[4] < '0' || b[4] > '9') return -1;
    n = atoi(b + 4);
    for (p = b + 4; *p >= '0' && *p <= '9'; p++);
    return *p == '.' ? n : -1;
}

static MCIERROR WINAPI h_mciSendCommandA(MCIDEVICEID id, UINT msg, DWORD_PTR fl, DWORD_PTR lp)
{
    MCIERROR r;
    if (g_dev && id == g_dev && (msg == MCI_CLOSE || msg == MCI_STOP)) movie_stop();
    r = o_mciSendCommandA(id, msg, fl, lp);
    if (r) return r;
    if (msg == MCI_OPEN && (fl & MCI_OPEN_ELEMENT) && !(fl & MCI_OPEN_ELEMENT_ID)) {
        MCI_OPEN_PARMSA *op = (MCI_OPEN_PARMSA *)lp;
        int c = clip_of(op->lpstrElementName);
        logf_("mci open %s -> %d", op->lpstrElementName, c);
        if (c >= 0) { movie_stop(); g_clip = c; g_dev = op->wDeviceID; }
    } else if (msg == MCI_PLAY && g_dev && id == g_dev) {
        MCI_STATUS_PARMS sp = {0};
        sp.dwItem = MCI_STATUS_TIME_FORMAT;
        g_frames = !o_mciSendCommandA(id, MCI_STATUS, MCI_STATUS_ITEM, (DWORD_PTR)&sp) && LOWORD(sp.dwReturn) == MCI_FORMAT_FRAMES;
        if (g_opt_movie && g_shown < 0) overlay_start();
    }
    return r;
}

/* ---------- 关卡内语音 ---------- */
/* 引擎把音效按名字存在 CMapStringToPtr 里，值的 +0x10 是声音缓冲对象，播放的是缓冲对象。角色对象会把
   查到的音效存下来反复用，所以播放时才在表里反查名字：先查当前关卡的音效表，再查见过的表 */
#define EXE_LEVEL (*(int *)0x5360AC)
#define EXE_VOLUME (*(int *)0x530990)
static BYTE *g_map[8]; static int g_nmap;
static BOOL (__fastcall *o_Lookup)(void *, void *, LPCSTR, void **);
static int (__fastcall *o_Play)(void *, void *, int, int, int, int);
static int (__fastcall *o_Step)(void *, void *, int);
static int exe_level(void) { return EXE_LEVEL; }

/* 沿一串偏移取指针，任何一步读不到就返回 0 */
static BYTE *chain(DWORD base, int n, ...)
{
    BYTE *p; va_list ap;
    if (IsBadReadPtr((void *)base, 4)) return 0;
    p = *(BYTE **)base;
    va_start(ap, n);
    while (n-- > 0 && p) { p += va_arg(ap, int); p = IsBadReadPtr(p, 4) ? 0 : *(BYTE **)p; }
    va_end(ap);
    return p;
}
static BYTE *exe_claw(void) { return chain(0x5365D4, 0); }
static int exe_camera(int *x, int *y)
{
    BYTE *plane = chain(0x535910, 3, 0x30, 0x24, 0x5C);
    if (!plane || IsBadReadPtr(plane + 0x40, 8)) return 0;
    *x = *(int *)(plane + 0x40); *y = *(int *)(plane + 0x44);
    return 1;
}

static const Voice *voice_named(const char *name)
{
    const Voice *v; int lv = p_level();
    for (v = g_voice[hash(name, (int)strlen(name))]; v; v = v->next)
        if ((!v->level || v->level == lv) && !strcmp(v->name, name)) return v;
    return 0;
}

/* 表的布局：+4 桶数组，+8 桶数；节点依次为 下一个、散列值、名字、值 */
static const Voice *voice_in_map(BYTE *map, void *buf)
{
    BYTE **tab; DWORD n, i; int left = 20000;
    if (!map || IsBadReadPtr(map, 12)) return 0;
    tab = *(BYTE ***)(map + 4); n = *(DWORD *)(map + 8);
    if (!tab || !n || n > 65536 || IsBadReadPtr(tab, n * 4)) return 0;
    for (i = 0; i < n; i++) {
        BYTE *a;
        for (a = tab[i]; a && left-- > 0; a = *(BYTE **)a) {
            const char *name; BYTE *val; const Voice *v;
            if (IsBadReadPtr(a, 16)) break;
            name = *(const char **)(a + 8); val = *(BYTE **)(a + 12);
            if (!val || IsBadReadPtr(val, 20) || *(void **)(val + 16) != buf || !name || IsBadStringPtrA(name, 64)) continue;
            v = voice_named(name);
            logf_("play %s level=%d%s", name, p_level(), v ? "" : " (no subtitle)");
            return v;
        }
    }
    return 0;
}

static const Voice *voice_of(void *buf)
{
    int i; const Voice *v = 0;
    if (!IsBadReadPtr((void *)0x535910, 4)) { BYTE *g = chain(0x535910, 2, 0x30, 0x28); if (g) v = voice_in_map(g + 0x10, buf); }
    for (i = 0; !v && i < g_nmap; i++) v = voice_in_map(g_map[i], buf);
    return v;
}

static void map_seen(BYTE *map, const char *name)
{
    const Voice *v; int i;
    for (i = 0; i < g_nmap; i++) if (g_map[i] == map) return;
    for (v = g_voice[hash(name, (int)strlen(name))]; v && strcmp(v->name, name); v = v->next);
    if (!v) return;
    if (g_nmap == 8) memmove(g_map, g_map + 1, sizeof g_map - sizeof *g_map), g_nmap--;
    g_map[g_nmap++] = map;
}

/* 没有直接说明是谁在说的，按名字判断：CLAW 和关卡触发的话都是猫爪船长说的 */
static int by_claw(const char *n)
{
    return !strncmp(n, "CLAW_", 5) || !strcmp(n, "GAME_CURSE") || !strncmp(n, "LEVEL_TRIGGER", 13) || !strcmp(n, "LEVEL_STAGING_CLAW");
}

static void voice_play(const Voice *v, BYTE *obj, int bubble, int vol, int full)
{
    Speaker k; Slot *s = 0; int i, x, y;
    if (!v || g_clip >= 0) return;
    if (!obj && by_claw(v->name) && p_claw) obj = p_claw();
    set_speaker(&k, obj, bubble);
    if (!g_slot[0].w || !IsWindow(g_slot[0].w)) overlay_start();
    if (GetCurrentThreadId() != g_ov_thread || !get_view(&g_view)) return;
    if (v->prio < 2 && !bubble) { /* 画面外的角色、远处听不清的话不显示 */
        if (head_of(&k, &x, &y)) { if (x < -g_view.gw / 8 || x > g_view.gw * 9 / 8 || y < -g_view.gh / 8 || y > g_view.gh * 5 / 4) return; }
        else if (vol * 4 < full) return;
    }
    if (p_level() != g_say_level) { for (i = 0; i < SLOTS; i++) slot_hide(&g_slot[i]); g_say_level = p_level(); }
    /* 同一角色的新话顶掉旧话；否则找空位；都占满时顶掉不比它重要的、最早结束的一句 */
    for (i = 0; i < SLOTS && !s; i++) if (g_slot[i].v && g_slot[i].who.p == k.p && (k.p || g_slot[i].v == v)) s = &g_slot[i];
    for (i = 0; i < SLOTS && !s; i++) if (!g_slot[i].v) s = &g_slot[i];
    if (!s) for (i = 0; i < SLOTS; i++) if (g_slot[i].v->prio <= v->prio && (!s || (int)(g_slot[i].end - s->end) < 0)) s = &g_slot[i];
    if (!s) return;
    s->start = GetTickCount(); s->end = s->start + v->ms;
    if (s->v != v || s->who.p != k.p || s->sw != g_view.w || s->sh != g_view.h) {
        s->v = v; s->who = k; s->gx = g_view.gw / 2; s->gy = g_view.gh / 2;
        slot_text(s, v->text, 0);
    }
    slots_place();
    ShowWindow(s->w, SW_SHOWNOACTIVATE);
}

static BOOL __fastcall h_Lookup(void *self, void *edx, LPCSTR name, void **out)
{
    BOOL r = o_Lookup(self, edx, name, out);
    if (r && name && (*name == 'L' || *name == 'C' || *name == 'G' || *name == 'B')) map_seen(self, name);
    return r;
}

/* 每个角色每帧推进动画时调用，动画里带的音效在此期间播放。this 是角色对象 +0x1A0 处的动画部分 */
static BYTE *g_actor;
static int __fastcall h_Step(void *self, void *edx, int ms)
{
    BYTE *old = g_actor; int r; DWORD now;
    g_actor = (BYTE *)self - 0x1A0;
    r = o_Step(self, edx, ms);
    g_actor = old;
    /* 借这里让字幕跟紧角色，只靠定时器会一顿一顿 */
    if (g_clip < 0 && (now = timeGetTime()) - g_ov_time >= 8) {
        int i;
        g_ov_time = now;
        for (i = 0; i < SLOTS; i++) if (g_slot[i].v) { if (GetCurrentThreadId() == g_ov_thread) say_tick(); break; }
    }
    return r;
}
/* 动画部分也可能属于别的结构，虚表落在游戏只读数据段里的才是角色对象 */
static BYTE *actor(void)
{
    DWORD vt;
    if (!g_actor || IsBadReadPtr(g_actor, 0x1A0)) return 0;
    vt = *(DWORD *)g_actor;
    return vt >= 0x50C000 && vt < 0x520000 ? g_actor : 0;
}

static int __fastcall h_Play(void *self, void *edx, int vol, int b, int c, int d)
{
    DWORD ra = (DWORD)_ReturnAddress();
    int r = o_Play(self, edx, vol, b, c, d);
    if (r) {
        const Voice *v = voice_of(self);
        if (v) {
            if (ra == 0x48FA4E) voice_play(v, exe_claw(), 1, vol, EXE_VOLUME);              /* 猫爪船长的说话气泡 */
            else if (ra == 0x490085) voice_play(v, chain(0x53B0E8, 0), 1, vol, EXE_VOLUME); /* 敌人的说话气泡 */
            else voice_play(v, actor(), 0, vol, EXE_VOLUME);
        }
    }
    return r;
}

/* ---------- 对外接口 ---------- */
static HMODULE g_self;

EXPORT int __cdecl clawcn_init(int flags)
{
    static int done; char p[MAX_PATH + 32]; int n = 0, i;
    static const char *fonts[] = {"ClawCN-Pixel.ttf", "ClawCN-Serif.ttf", "ClawCN-Sans.ttf"};
    if (done) return done;
    InitializeCriticalSection(&g_cs);
    GetModuleFileNameA(g_self, g_dir, MAX_PATH);
    { char *s = strrchr(g_dir, '\\'); if (s) *s = 0; }
    g_log = flags & 1;
    { /* 安装路径可能含系统代码页之外的字符，切到插件目录后用相对名打开 */
        wchar_t d[MAX_PATH], old[MAX_PATH], *s;
        GetModuleFileNameW(g_self, d, MAX_PATH);
        s = wcsrchr(d, L'\\'); if (s) *s = 0;
        GetCurrentDirectoryW(MAX_PATH, old);
        SetCurrentDirectoryW(d);
        i = load_table("clawcn.txt");
        SetCurrentDirectoryW(old);
        {
            wchar_t ini[MAX_PATH + 32];
            _snwprintf(ini, MAX_PATH + 31, L"%s\\clawcn.ini", d); ini[MAX_PATH + 31] = 0;
            g_opt_movie = GetPrivateProfileIntW(L"subtitles", L"movie", 1, ini);
            g_opt_voice = GetPrivateProfileIntW(L"subtitles", L"voice", 1, ini);
        }
        if (!i) { logf_("clawcn.txt missing"); return 0; }
        for (i = 0; i < 3; i++) {
            wchar_t w[MAX_PATH + 32];
            _snwprintf(w, MAX_PATH + 31, L"%s\\%S", d, fonts[i]);
            w[MAX_PATH + 31] = 0;
            if (!AddFontResourceExW(w, FR_PRIVATE, 0)) logf_("font %s failed", fonts[i]);
        }
    }
    (void)p;
    n += hook("gdi32.dll", "TextOutA", h_TextOutA, (void **)&o_TextOutA);
    n += hook("gdi32.dll", "ExtTextOutA", h_ExtTextOutA, (void **)&o_ExtTextOutA);
    n += hook("gdi32.dll", "GetTextExtentPoint32A", h_GetTextExtentPoint32A, (void **)&o_GetTextExtentPoint32A);
    n += hook("user32.dll", "DrawTextA", h_DrawTextA, (void **)&o_DrawTextA);
    n += hook("user32.dll", "MessageBoxA", h_MessageBoxA, (void **)&o_MessageBoxA);
    n += hook("user32.dll", "SetDlgItemTextA", h_SetDlgItemTextA, (void **)&o_SetDlgItemTextA);
    n += hook("user32.dll", "SetWindowTextA", h_SetWindowTextA, (void **)&o_SetWindowTextA);
    n += hook("user32.dll", "DialogBoxParamA", h_DialogBoxParamA, (void **)&o_DialogBoxParamA);
    n += hook("user32.dll", "CreateDialogIndirectParamA", h_CreateDialogIndirectParamA, (void **)&o_CreateDialogIndirectParamA);
    n += hook("winmm.dll", "mciSendCommandA", h_mciSendCommandA, (void **)&o_mciSendCommandA);
    n += hook("user32.dll", "CreateWindowExA", h_CreateWindowExA, (void **)&o_CreateWindowExA);
    n += hook("user32.dll", "SendMessageA", h_SendMessageA, (void **)&o_SendMessageA);
    p_level = exe_level; p_claw = exe_claw; p_camera = exe_camera;
    if (g_opt_voice && !(flags & 2)) {
        n += hook_exe(0x4FC6B4, "\x55\x8B\xEC\x8D\x45\x08", 6, h_Lookup, (void **)&o_Lookup);
        n += hook_exe(0x4B3DA0, "\x8B\x41\x10\x57\x8B\x50\x78", 7, h_Play, (void **)&o_Play);
        n += hook_exe(0x4C8550, "\x83\xEC\x08\x55\x56", 5, h_Step, (void **)&o_Step);
    }
    logf_("ready: %d hooks, %d patterns, %d cues, %d voices", n, g_npat, g_ncue, g_nvoice);
    return done = n;
}

/* 窗口类是 ANSI 的，直接用 DefWindowProcW 写入 Unicode 标题 */
EXPORT void __cdecl clawcn_title(HWND w)
{
    const wchar_t *t;
    ENTER; t = tr("Claw", 4);
    if (t && IsWindow(w)) DefWindowProcW(w, WM_SETTEXT, 0, (LPARAM)t);
    LEAVE;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r)
{
    (void)r;
    if (why == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); }
    return TRUE;
}

/* 离线测试用：不经游戏本体，由测试程序给出关卡、镜头和音效表 */
static int g_test_level, g_test_cam[2]; static int test_level(void) { return g_test_level; }
static BYTE *test_claw(void) { return 0; }
static int test_camera(int *x, int *y) { *x = g_test_cam[0]; *y = g_test_cam[1]; return 1; }
EXPORT int __cdecl clawcn_test_voice(int level, void *map, void *buf, void *obj, int bubble, int camx, int camy)
{
    const Voice *v;
    p_level = test_level; p_claw = test_claw; p_camera = test_camera;
    g_test_level = level; g_test_cam[0] = camx; g_test_cam[1] = camy;
    v = voice_in_map(map, buf);
    voice_play(v, obj, bubble, 100, 100);
    return v != 0;
}
