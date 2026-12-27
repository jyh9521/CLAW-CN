/*
 * 《猫爪船长》中文显示层
 *
 * 游戏本体和 CrazyHook 插件都用 ANSI 版 GDI/USER32 函数输出英文。这里在这些函数入口处
 * 查表，命中译文时改走 Unicode 版函数，因此显示结果与系统代码页无关；没有命中的文字
 * 原样交回系统。字幕画在一个跟随游戏窗口的透明窗口里：过场动画的时间取自 MCI 播放位置，
 * 关卡内语音在引擎播放对应音效时显示。
 */
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <intrin.h>
#include <mmsystem.h>
#include <digitalv.h>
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

static HFONT cn_font(HDC dc)
{
    LOGFONTW lf; TEXTMETRICW tm; int px, i;
    HGDIOBJ cur = GetCurrentObject(dc, OBJ_FONT);
    if (!cur || !GetObjectW(cur, sizeof lf, &lf)) return 0;
    if (!GetTextMetricsW(dc, &tm)) return 0;
    px = tm.tmHeight - tm.tmInternalLeading;
    if (lf.lfHeight < 0) px = -lf.lfHeight;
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

static BOOL WINAPI h_TextOutA(HDC dc, int x, int y, LPCSTR s, int n)
{
    const wchar_t *t; BOOL r;
    ENTER;
    t = tr(s, n);
    if (t) {
        TEXTMETRICW a, b; HFONT f; HGDIOBJ o; int ok = GetTextMetricsW(dc, &a);
        f = cn_font(dc); o = f ? SelectObject(dc, f) : 0;
        /* 中文字体的上沿比原字体高，按基线对齐，否则文字会偏低 */
        if (ok && !(GetTextAlign(dc) & (TA_BASELINE | TA_UPDATECP)) && GetTextMetricsW(dc, &b)) y += a.tmAscent - b.tmAscent;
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
    t = tr(s, n);
    if (t) {
        HFONT f = cn_font(dc); HGDIOBJ o = f ? SelectObject(dc, f) : 0;
        r = DrawTextW(dc, t, -1, rc, fl & ~DT_MODIFYSTRING);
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
    t = tr(s, n);
    if (t) {
        TEXTMETRICW a; int ok = GetTextMetricsW(dc, &a);
        HFONT f = cn_font(dc); HGDIOBJ o = f ? SelectObject(dc, f) : 0;
        r = GetTextExtentPoint32W(dc, t, (int)wcslen(t), sz);
        if (o) SelectObject(dc, o);
        if (r && ok) sz->cy = a.tmHeight; /* 行高仍按原字体算，与 TextOutA 的基线对齐一致 */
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

static void *tr_template(const void *src)
{
    const WORD *s = (const WORD *)src; Buf b = {0};
    int ex = s[0] == 1 && s[1] == 0xFFFF, cnt, i;
    DWORD style = ex ? *(DWORD *)(s + 6) : *(DWORD *)s;
    const wchar_t *face = L"Microsoft YaHei UI";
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

static INT_PTR WINAPI h_DialogBoxParamA(HINSTANCE hi, LPCSTR name, HWND w, DLGPROC fn, LPARAM lp)
{
    HRSRC r = FindResourceA(hi, name, (LPCSTR)RT_DIALOG);
    HGLOBAL g = r ? LoadResource(hi, r) : 0;
    const void *t = g ? LockResource(g) : 0;
    void *c; INT_PTR ret;
    if (!t) return o_DialogBoxParamA(hi, name, w, fn, lp);
    c = tr_template(t);
    /* 用 W 版创建，控件才能保存系统代码页之外的汉字 */
    ret = DialogBoxIndirectParamW(hi, (LPCDLGTEMPLATEW)c, w, fn, lp);
    free(c);
    return ret;
}

static HWND WINAPI h_CreateDialogIndirectParamA(HINSTANCE hi, LPCDLGTEMPLATEA t, HWND w, DLGPROC fn, LPARAM lp)
{
    void *c; HWND r;
    if (!t) return o_CreateDialogIndirectParamA(hi, t, w, fn, lp);
    c = tr_template(t);
    r = CreateDialogIndirectParamW(hi, (LPCDLGTEMPLATEW)c, w, fn, lp);
    free(c);
    return r;
}

/* ---------- 字幕窗口 ---------- */
static HWND g_ov; static HWND g_owner;
static MCIDEVICEID g_dev; static int g_clip = -1, g_frames, g_shown = -1, g_pw, g_ph, g_px, g_py;
static const Voice *g_say; static DWORD g_say_end, g_ov_thread;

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
    RECT rc = {0, 0, maxw, 0}; BITMAPINFO bi = {0}; HBITMAP bm; DWORD *p; BYTE *m;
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
    for (y = 0; y < H; y++) for (x = 0; x < W; x++) {
        int e = 0, c = m[y * W + x], a, v;
        for (j = -r; j <= r && e < 255; j++) for (i = -r; i <= r; i++) {
            int yy = y + j, xx = x + i;
            if (i * i + j * j > r * r + 1 || xx < 0 || yy < 0 || xx >= W || yy >= H) continue;
            if (m[yy * W + xx] > e) e = m[yy * W + xx];
        }
        a = c + (255 - c) * e / 255 * 230 / 255; v = c;
        p[y * W + x] = (DWORD)a << 24 | v << 16 | (v * 250 / 255) << 8 | (v * 235 / 255);
    }
    free(m);
    SelectObject(dc, ob); SelectObject(dc, of); DeleteObject(f); DeleteDC(dc);
    *w = W; *h = H; *bits = p;
    return bm;
}

static void overlay_show(const wchar_t *text)
{
    RECT c; POINT o = {0, 0}, z = {0, 0}, pos; SIZE s; int W, H, w, h, px;
    HBITMAP bm; DWORD *bits; HDC dc; HGDIOBJ ob; BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    if (!text || !g_owner || !GetClientRect(g_owner, &c)) { ShowWindow(g_ov, SW_HIDE); return; }
    ClientToScreen(g_owner, &o);
    W = c.right; H = c.bottom;
    if (W < 64 || H < 64) return;
    px = g_clip >= 0 ? H / 20 : H / 24; if (px < 14) px = 14;
    bm = render(text, W * 9 / 10, px, &w, &h, &bits);
    dc = CreateCompatibleDC(0); ob = SelectObject(dc, bm);
    pos.x = o.x + (W - w) / 2; pos.y = o.y + H - h - H / 24;
    s.cx = w; s.cy = h;
    UpdateLayeredWindow(g_ov, 0, &pos, &s, dc, &z, 0, &bf, ULW_ALPHA);
    SelectObject(dc, ob); DeleteDC(dc); DeleteObject(bm);
    ShowWindow(g_ov, SW_SHOWNOACTIVATE);
    g_pw = W; g_ph = H; g_px = o.x; g_py = o.y;
}

static int movie_pos(void)
{
    MCI_STATUS_PARMS sp = {0};
    sp.dwItem = MCI_STATUS_POSITION;
    if (o_mciSendCommandA(g_dev, MCI_STATUS, MCI_STATUS_ITEM, (DWORD_PTR)&sp)) return -1;
    return g_frames ? MulDiv((int)sp.dwReturn, 1001, 30) : (int)sp.dwReturn;
}

static void tick(void)
{
    int t = movie_pos(), i, k = -1; RECT c; POINT o = {0, 0};
    if (t < 0) return;
    for (i = 0; i < g_ncue; i++) if (g_cue[i].clip == g_clip && t >= g_cue[i].a && t < g_cue[i].b) { k = i; break; }
    if (g_owner && GetClientRect(g_owner, &c)) ClientToScreen(g_owner, &o);
    if (k == g_shown && (k < 0 || (c.right == g_pw && c.bottom == g_ph && o.x == g_px && o.y == g_py))) return;
    g_shown = k;
    overlay_show(k < 0 ? 0 : g_cue[k].text);
}

static void say_tick(void)
{
    RECT c; POINT o = {0, 0};
    if (!g_say) return;
    if ((int)(GetTickCount() - g_say_end) >= 0) { g_say = 0; overlay_show(0); return; }
    if (g_owner && GetClientRect(g_owner, &c)) {
        ClientToScreen(g_owner, &o);
        if (c.right != g_pw || c.bottom != g_ph || o.x != g_px || o.y != g_py) overlay_show(g_say->text);
    }
}

static LRESULT CALLBACK ov_proc(HWND w, UINT m, WPARAM a, LPARAM b)
{
    if (m == WM_TIMER) { if (g_clip >= 0) tick(); else say_tick(); return 0; }
    if (m == WM_NCHITTEST) return HTTRANSPARENT;
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcW(w, m, a, b);
}

static void overlay_start(void)
{
    static int reg;
    HINSTANCE hi = GetModuleHandleA(0);
    if (!reg) {
        WNDCLASSW wc = {0};
        wc.lpfnWndProc = ov_proc; wc.hInstance = hi; wc.lpszClassName = L"ClawCNSubtitle";
        RegisterClassW(&wc); reg = 1;
    }
    g_owner = main_window();
    if (g_ov && IsWindow(g_ov)) DestroyWindow(g_ov);
    g_ov = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"ClawCNSubtitle", L"", WS_POPUP, 0, 0, 1, 1, g_owner, 0, hi, 0);
    g_shown = -1; g_say = 0; g_ov_thread = GetCurrentThreadId();
    SetTimer(g_ov, 1, 40, 0);
    logf_("overlay clip=%d owner=%p window=%p frames=%d", g_clip, g_owner, g_ov, g_frames);
}

static void overlay_stop(void)
{
    if (g_ov) { DestroyWindow(g_ov); g_ov = 0; }
    g_clip = -1; g_dev = 0; g_say = 0;
}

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
    if (g_dev && id == g_dev && (msg == MCI_CLOSE || msg == MCI_STOP)) overlay_stop();
    r = o_mciSendCommandA(id, msg, fl, lp);
    if (r) return r;
    if (msg == MCI_OPEN && (fl & MCI_OPEN_ELEMENT) && !(fl & MCI_OPEN_ELEMENT_ID)) {
        MCI_OPEN_PARMSA *op = (MCI_OPEN_PARMSA *)lp;
        int c = clip_of(op->lpstrElementName);
        logf_("mci open %s -> %d", op->lpstrElementName, c);
        if (c >= 0) { overlay_stop(); g_clip = c; g_dev = op->wDeviceID; }
    } else if (msg == MCI_PLAY && g_dev && id == g_dev) {
        MCI_STATUS_PARMS sp = {0};
        sp.dwItem = MCI_STATUS_TIME_FORMAT;
        g_frames = !o_mciSendCommandA(id, MCI_STATUS, MCI_STATUS_ITEM, (DWORD_PTR)&sp) && LOWORD(sp.dwReturn) == MCI_FORMAT_FRAMES;
        if (g_opt_movie && g_shown < 0) overlay_start();
    }
    return r;
}

/* ---------- 关卡内语音 ---------- */
/* 引擎先按名字从 CMapStringToPtr 取音效（指针 +0x10 是声音缓冲对象），再播放缓冲对象。
   两处都挂上：取音效时记下“对象 -> 字幕”，播放时按对象显示 */
#define EXE_LEVEL (*(int *)0x5360AC)
#define EXE_VOLUME (*(int *)0x530990)
typedef struct { void *holder; const Voice *v; } Heard;
static Heard g_heard[256]; static int g_nheard, g_heard_level = -1;
static BOOL (__fastcall *o_Lookup)(void *, void *, LPCSTR, void **);
static int (__fastcall *o_Play)(void *, void *, int, int, int, int);
static int (*p_level)(void);
static int exe_level(void) { return EXE_LEVEL; }

static void voice_seen(const char *name, void *holder)
{
    const Voice *v; int i, lv = p_level();
    if (lv != g_heard_level) { g_nheard = 0; g_heard_level = lv; }
    for (i = 0; i < g_nheard; i++) if (g_heard[i].holder == holder) break;
    for (v = g_voice[hash(name, (int)strlen(name))]; v; v = v->next)
        if ((!v->level || v->level == lv) && !strcmp(v->name, name)) break;
    if (i < g_nheard) {
        if (v) g_heard[i].v = v; else g_heard[i] = g_heard[--g_nheard]; /* 地址被别的资源重用 */
    } else if (v && g_nheard < 256) { g_heard[g_nheard].holder = holder; g_heard[g_nheard++].v = v; }
}

static void voice_play(void *buf, int vol, int full)
{
    int i; const Voice *v;
    for (i = 0; i < g_nheard; i++) if (((void **)g_heard[i].holder)[4] == buf) break;
    if (i == g_nheard || g_clip >= 0) return;
    v = g_heard[i].v;
    if (v->prio < 2 && vol * 2 < full) return;          /* 远处敌人的话听不清，不显示 */
    if (g_say && g_say->prio > v->prio) return;
    if (!g_ov || !IsWindow(g_ov)) overlay_start();
    if (GetCurrentThreadId() != g_ov_thread) return;
    g_say_end = GetTickCount() + v->ms;
    if (g_say != v) { g_say = v; overlay_show(v->text); }
}

static BOOL __fastcall h_Lookup(void *self, void *edx, LPCSTR name, void **out)
{
    BOOL r = o_Lookup(self, edx, name, out);
    if (r && name && out && *out && (*name == 'L' || *name == 'C' || *name == 'G' || *name == 'B')) voice_seen(name, *out);
    return r;
}

static int __fastcall h_Play(void *self, void *edx, int vol, int b, int c, int d)
{
    int r = o_Play(self, edx, vol, b, c, d);
    if (r) voice_play(self, vol, EXE_VOLUME);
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
    p_level = exe_level;
    if (g_opt_voice && !(flags & 2)) {
        n += hook_exe(0x4FC6B4, "\x55\x8B\xEC\x8D\x45\x08", 6, h_Lookup, (void **)&o_Lookup);
        n += hook_exe(0x4B3DA0, "\x8B\x41\x10\x57\x8B\x50\x78", 7, h_Play, (void **)&o_Play);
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

/* 离线测试用：不经游戏本体，直接走语音登记和播放逻辑 */
static int g_test_level; static int test_level(void) { return g_test_level; }
EXPORT void __cdecl clawcn_test_voice(int level, const char *name, void **holder)
{
    p_level = test_level; g_test_level = level;
    voice_seen(name, holder); voice_play(holder[4], 100, 100);
}
