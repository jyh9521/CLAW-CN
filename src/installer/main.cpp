#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <objidl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <algorithm>
#include <memory>
#pragma warning(push, 3)
namespace Gdiplus { using std::max; using std::min; }
#include <gdiplus.h>
#pragma warning(pop)
#include "core.h"
#include "resource.h"

static Payload g_payload;
static HFONT g_text, g_path;
static HBRUSH g_paper;
static HBITMAP g_page;        // 窗口背景，已缩放到窗口大小
static double g_scale = 1;    // 相对 resource.h 里尺寸的倍数
static std::unique_ptr<Gdiplus::PrivateFontCollection> g_labels;
static const wchar_t kHome[] = L"https://blog.blfy.cc/";
static const COLORREF kPaper = RGB(248, 236, 206);

struct Box { int x, y, w, h; };
static Box scaled(Box b) {
    const auto s = [](int v) { return static_cast<int>(v * g_scale + 0.5); };
    return {s(b.x), s(b.y), s(b.w), s(b.h)};
}

static std::vector<unsigned char> resource(int id) {
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
    auto p = static_cast<const unsigned char*>(LockResource(LoadResource(nullptr, r)));
    return std::vector<unsigned char>(p, p + SizeofResource(nullptr, r));
}

static std::wstring folder(HWND w) {
    wchar_t b[1024];
    GetDlgItemTextW(w, IDC_FOLDER, b, 1024);
    std::wstring s = b;
    while (!s.empty() && (s.back() == L'\\' || s.back() == L' ')) s.pop_back();
    return s;
}

// 把背景图缩放到窗口大小。原图是两倍大的 PNG。
static void loadPage() {
    const auto png = resource(IDR_PAGE);
    IStream* stream = nullptr;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, png.size());
    if (!memory) return;
    memcpy(GlobalLock(memory), png.data(), png.size());
    GlobalUnlock(memory);
    if (FAILED(CreateStreamOnHGlobal(memory, TRUE, &stream))) return;
    {
        Gdiplus::Bitmap picture(stream);
        const Box b = scaled({R_WINDOW});
        Gdiplus::Bitmap page(b.w, b.h, PixelFormat32bppRGB);
        Gdiplus::Graphics g(&page);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
        g.DrawImage(&picture, 0, 0, b.w, b.h);
        page.GetHBITMAP(Gdiplus::Color(255, 255, 255), &g_page);
    }
    stream->Release();
}

static void paintPage(HDC to, int x, int y) {  // x, y：窗口左上角在 to 里的位置
    HDC from = CreateCompatibleDC(to);
    HGDIOBJ old = SelectObject(from, g_page);
    const Box b = scaled({R_WINDOW});
    BitBlt(to, x, y, b.w, b.h, from, 0, 0, SRCCOPY);
    SelectObject(from, old);
    DeleteDC(from);
}

static void addText(Gdiplus::GraphicsPath& path, const std::wstring& text, double size, const Gdiplus::RectF& box) {
    using namespace Gdiplus;
    FontFamily family;
    int found = 0;
    if (g_labels) g_labels->GetFamilies(1, &family, &found);
    StringFormat middle;
    middle.SetAlignment(StringAlignmentCenter);
    middle.SetLineAlignment(StringAlignmentCenter);
    path.AddString(text.c_str(), -1, found ? &family : FontFamily::GenericSansSerif(), found ? FontStyleRegular : FontStyleBold,
                   static_cast<REAL>(size * g_scale), box, &middle);
}

// 作者名：背景上的带下划线文字，点了打开主页。
static void paintLink(Gdiplus::Graphics& g, const DRAWITEMSTRUCT& d, const wchar_t* text) {
    using namespace Gdiplus;
    const REAL s = static_cast<REAL>(g_scale);
    const Color color = (d.itemState & ODS_SELECTED) ? Color(150, 34, 22) : Color(96, 46, 18);
    GraphicsPath path;
    addText(path, text, 20, RectF(0, 0, static_cast<REAL>(d.rcItem.right), d.rcItem.bottom - 2 * s));
    SolidBrush brush(color);
    g.FillPath(&brush, &path);
    RectF ink;
    path.GetBounds(&ink);
    Pen line(color, 1.5f * s);
    const REAL y = d.rcItem.bottom - 2 * s;
    g.DrawLine(&line, ink.X, y, ink.GetRight(), y);
    if ((d.itemState & ODS_FOCUS) && !(d.itemState & ODS_NOFOCUSRECT)) {
        Pen mark(color, s);
        mark.SetDashStyle(DashStyleDash);
        g.DrawRectangle(&mark, s, s, d.rcItem.right - 2 * s, d.rcItem.bottom - 2 * s);
    }
}

static void rounded(Gdiplus::GraphicsPath& p, Gdiplus::RectF b, Gdiplus::REAL r) {
    p.AddArc(b.X, b.Y, r, r, 180, 90);
    p.AddArc(b.GetRight() - r, b.Y, r, r, 270, 90);
    p.AddArc(b.GetRight() - r, b.GetBottom() - r, r, r, 0, 90);
    p.AddArc(b.X, b.GetBottom() - r, r, r, 90, 90);
    p.CloseFigure();
}

// 带金边的木牌，按下时陷下去。
static void paintButton(HWND w, const DRAWITEMSTRUCT& d) {
    using namespace Gdiplus;
    const int width = d.rcItem.right, height = d.rcItem.bottom;
    HDC memory = CreateCompatibleDC(d.hDC);
    HBITMAP bitmap = CreateCompatibleBitmap(d.hDC, width, height);
    HGDIOBJ old = SelectObject(memory, bitmap);
    RECT place;
    GetWindowRect(d.hwndItem, &place);
    MapWindowPoints(nullptr, w, reinterpret_cast<POINT*>(&place), 2);
    paintPage(memory, -place.left, -place.top);
    wchar_t text[32];
    GetWindowTextW(d.hwndItem, text, 32);
    {
        Graphics g(memory);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        if (d.CtlID == IDC_AUTHOR) {
            paintLink(g, d, text);
        } else {
            const REAL s = static_cast<REAL>(g_scale), drop = 4 * s;
            const bool off = (d.itemState & ODS_DISABLED) != 0, down = (d.itemState & ODS_SELECTED) != 0;
            const REAL shift = down ? 2 * s : 0;
            const RectF body(2 * s, 2 * s + shift, width - 4 * s, height - 4 * s - drop);
            Color top(134, 92, 50), low(88, 54, 26), letters(255, 236, 184), edge(214, 168, 82);
            if (d.CtlID == IDC_INSTALL) { top = Color(176, 48, 30); low = Color(112, 22, 14); }
            else if (d.CtlID == IDC_REMOVE) { top = Color(52, 84, 104); low = Color(26, 48, 66); }
            if (off) { top = Color(190, 172, 138); low = Color(172, 152, 116); letters = Color(128, 108, 78); edge = Color(150, 130, 96); }
            if (!off && !down) {
                GraphicsPath under;
                rounded(under, RectF(body.X, body.Y + drop, body.Width, body.Height), 14 * s);
                SolidBrush dark(Color(130, 40, 18, 4));
                g.FillPath(&dark, &under);
            }
            GraphicsPath shape;
            rounded(shape, body, 14 * s);
            LinearGradientBrush face(PointF(0, body.Y - 1), PointF(0, body.GetBottom() + 1), top, low);
            g.FillPath(&face, &shape);
            Pen border(edge, 2 * s);
            g.DrawPath(&border, &shape);
            if ((d.itemState & ODS_FOCUS) && !(d.itemState & ODS_NOFOCUSRECT)) {
                GraphicsPath inner;
                rounded(inner, RectF(body.X + 4 * s, body.Y + 4 * s, body.Width - 8 * s, body.Height - 8 * s), 9 * s);
                Pen mark(letters, s);
                mark.SetDashStyle(DashStyleDash);
                g.DrawPath(&mark, &inner);
            }
            std::wstring label = text;
            label = label.substr(0, label.find(L'('));  // 快捷键字母不画出来
            GraphicsPath path;
            addText(path, label, d.CtlID == IDC_BROWSE ? 19 : 24, body);
            if (!off) {
                Matrix moved;
                moved.Translate(0, 1.5f * s);
                g.SetTransform(&moved);
                SolidBrush dark(Color(170, 30, 8, 0));
                g.FillPath(&dark, &path);
                g.ResetTransform();
            }
            SolidBrush brush(letters);
            g.FillPath(&brush, &path);
        }
    }
    BitBlt(d.hDC, 0, 0, width, height, memory, 0, 0, SRCCOPY);
    SelectObject(memory, old);
    DeleteObject(bitmap);
    DeleteDC(memory);
}

static HFONT font(const wchar_t* name, int pixels) {
    return CreateFontW(-static_cast<int>(pixels * g_scale + 0.5), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, name);
}

static void arrange(HWND w) {
    HDC screen = GetDC(nullptr);
    g_scale = GetDeviceCaps(screen, LOGPIXELSX) / 96.0;
    ReleaseDC(nullptr, screen);
    RECT area;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    const Box whole{R_WINDOW};
    const int frame = GetSystemMetrics(SM_CYCAPTION) + 24;
    g_scale = (std::min)({g_scale, (area.right - area.left - 24.0) / whole.w, (area.bottom - area.top - double(frame)) / whole.h});
    const Box b = scaled(whole);
    RECT r{0, 0, b.w, b.h};
    AdjustWindowRectEx(&r, static_cast<DWORD>(GetWindowLongW(w, GWL_STYLE)), FALSE, static_cast<DWORD>(GetWindowLongW(w, GWL_EXSTYLE)));
    const int cx = r.right - r.left, cy = r.bottom - r.top;
    SetWindowPos(w, nullptr, (area.left + area.right - cx) / 2, (area.top + area.bottom - cy) / 2, cx, cy, SWP_NOZORDER);
    const struct { int id; Box box; } places[] = {{IDC_FOLDER, {R_FOLDER}}, {IDC_BROWSE, {R_BROWSE}}, {IDC_STATUS, {R_STATUS}}, {IDC_AUTHOR, {R_AUTHOR}},
                                                 {IDC_INSTALL, {R_INSTALL}}, {IDC_REMOVE, {R_REMOVE}}, {IDCANCEL, {R_CLOSE}}};
    for (const auto& p : places) {
        const Box at = scaled(p.box);
        const int down = p.id == IDC_FOLDER ? scaled({0, 2, 0, 0}).y : 0;  // 路径在框里上下居中
        MoveWindow(GetDlgItem(w, p.id), at.x, at.y + down, at.w, at.h - down, FALSE);
    }
}

static void refresh(HWND w, const wchar_t* message = nullptr) {
    std::wstring file;
    const State s = inspect(folder(w), g_payload, &file);
    SetDlgItemTextW(w, IDC_STATUS, message ? message : describe(s, file).c_str());
    const bool can = s == State::Ready || s == State::Installed || s == State::Incomplete || s == State::OtherVersion;
    EnableWindow(GetDlgItem(w, IDC_INSTALL), can);
    SetDlgItemTextW(w, IDC_INSTALL, s == State::Installed || s == State::Incomplete ? L"修复(&I)" : s == State::OtherVersion ? L"更新(&I)" : L"安装(&I)");
    EnableWindow(GetDlgItem(w, IDC_REMOVE), s == State::Installed || s == State::Incomplete || s == State::OtherVersion);
}

static void apply(HWND w, bool add) {
    HCURSOR old = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    SetDlgItemTextW(w, IDC_STATUS, add ? L"正在安装……" : L"正在卸载……");
    UpdateWindow(w);
    const Result r = add ? install(folder(w), g_payload) : uninstall(folder(w));
    SetCursor(old);
    refresh(w, r.text.c_str());
    MessageBoxW(w, r.text.c_str(), L"《猫爪船长》简体中文汉化补丁", r.ok ? MB_ICONINFORMATION : MB_ICONWARNING);
    SendMessageW(w, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(GetDlgItem(w, IDCANCEL)), TRUE);
}

static void browse(HWND w) {
    IFileOpenDialog* d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return;
    d->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    d->SetTitle(L"选择《猫爪船长》的安装目录");
    IShellItem* item = nullptr;
    wchar_t* path = nullptr;
    if (SUCCEEDED(d->Show(w)) && SUCCEEDED(d->GetResult(&item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
        SetDlgItemTextW(w, IDC_FOLDER, path);
    CoTaskMemFree(path);
    if (item) item->Release();
    d->Release();
}

static INT_PTR CALLBACK window(HWND w, UINT message, WPARAM wp, LPARAM lp) {
    switch (message) {
    case WM_INITDIALOG: {
        HICON icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP));
        SendMessageW(w, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
        SendMessageW(w, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
        g_paper = CreateSolidBrush(kPaper);
        arrange(w);
        loadPage();
        g_text = font(L"ClawCN Serif", 17);
        g_path = font(L"Microsoft YaHei UI", 15);
        SendDlgItemMessageW(w, IDC_STATUS, WM_SETFONT, reinterpret_cast<WPARAM>(g_text), FALSE);
        SendDlgItemMessageW(w, IDC_FOLDER, WM_SETFONT, reinterpret_cast<WPARAM>(g_path), FALSE);
        SetDlgItemTextW(w, IDC_FOLDER, findGame().c_str());
        refresh(w);
        // 按回车直接安装；没找到游戏时先去选目录。
        SetFocus(GetDlgItem(w, IsWindowEnabled(GetDlgItem(w, IDC_INSTALL)) ? IDC_INSTALL : IDC_BROWSE));
        return FALSE;
    }
    case WM_ERASEBKGND:
        paintPage(reinterpret_cast<HDC>(wp), 0, 0);
        SetWindowLongPtrW(w, DWLP_MSGRESULT, 1);
        return TRUE;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
        SetTextColor(reinterpret_cast<HDC>(wp), RGB(58, 30, 12));
        SetBkColor(reinterpret_cast<HDC>(wp), kPaper);
        return reinterpret_cast<INT_PTR>(g_paper);
    case WM_SETCURSOR:
        if (GetDlgCtrlID(reinterpret_cast<HWND>(wp)) != IDC_AUTHOR) break;
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
        SetWindowLongPtrW(w, DWLP_MSGRESULT, TRUE);
        return TRUE;
    case WM_DRAWITEM:
        paintButton(w, *reinterpret_cast<const DRAWITEMSTRUCT*>(lp));
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDOK: {  // 回车按下当前按钮
            HWND at = GetFocus();
            const int id = GetDlgCtrlID(at);
            if (id == IDC_BROWSE || id == IDC_INSTALL || id == IDC_REMOVE || id == IDC_AUTHOR || id == IDCANCEL) SendMessageW(at, BM_CLICK, 0, 0);
            return TRUE;
        }
        case IDC_FOLDER:
            if (HIWORD(wp) == EN_CHANGE) refresh(w);
            return TRUE;
        case IDC_BROWSE:
            browse(w);
            return TRUE;
        case IDC_AUTHOR:
            ShellExecuteW(w, L"open", kHome, nullptr, nullptr, SW_SHOWNORMAL);
            return TRUE;
        case IDC_INSTALL:
        case IDC_REMOVE:
            apply(w, LOWORD(wp) == IDC_INSTALL);
            return TRUE;
        case IDCANCEL:
            EndDialog(w, 0);
            return TRUE;
        }
        break;
    case WM_DESTROY:
        DeleteObject(g_text);
        DeleteObject(g_path);
        DeleteObject(g_page);
        DeleteObject(g_paper);
        break;
    }
    return FALSE;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    SetDllDirectoryW(L"");
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    const auto info = resource(IDR_INFO);
    g_payload = readPayload(std::string(info.begin(), info.end()), resource(IDR_CAB));
    ULONG_PTR drawing = 0;
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&drawing, &input, nullptr) != Gdiplus::Ok) return 1;
    auto label = resource(IDR_FONT_LABEL), text = resource(IDR_FONT_TEXT);
    g_labels = std::make_unique<Gdiplus::PrivateFontCollection>();
    g_labels->AddMemoryFont(label.data(), static_cast<int>(label.size()));
    DWORD fonts = 0;
    HANDLE added = AddFontMemResourceEx(text.data(), static_cast<DWORD>(text.size()), nullptr, &fonts);
    DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_MAIN), nullptr, window, 0);
    if (added) RemoveFontMemResourceEx(added);
    g_labels.reset();
    Gdiplus::GdiplusShutdown(drawing);
    CoUninitialize();
    return 0;
}
