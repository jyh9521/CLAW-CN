// 安装程序的文件操作：installer_test.exe <空目录> <旧版 cab> <旧版 txt> <新版 cab> <新版 txt>
// 对每一步写入都模拟一次磁盘写满和一次中途断电。
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include "../src/installer/core.h"
namespace fs = std::filesystem;
using std::string;
using std::wstring;

static fs::path game;
static int bad, checks, at, stop;
static bool crash;
#define CHECK(c) (++checks, (c) ? 0 : (++bad, printf("line %d: %s\n", __LINE__, #c)))

static void put(const char* p, const string& t) {
    fs::create_directories((game / p).parent_path());
    std::ofstream(game / p, std::ios::binary) << t;
}
static string get(const char* p) {
    std::ifstream f(game / p, std::ios::binary);
    return string(std::istreambuf_iterator<char>(f), {});
}
using Tree = std::map<string, string>;
static Tree tree() {
    Tree t;
    for (auto& e : fs::recursive_directory_iterator(game)) {
        const auto r = fs::relative(e.path(), game).generic_string();
        t[r] = e.is_directory() ? "<dir>" : get(r.c_str());
    }
    return t;
}
static void set(const Tree& t) {
    for (auto& e : fs::directory_iterator(game)) fs::remove_all(e.path());
    for (auto& [p, c] : t) if (c == "<dir>") fs::create_directories(game / p);
    for (auto& [p, c] : t) if (c != "<dir>") put(p.c_str(), c);
}
static bool step() {
    if (++at != stop) return true;
    if (crash) throw 1;
    return false;
}
// 在第 1、2、3……次写入时失败，直到能一路做完。after 检查每次失败后的状态。
template <class Run, class After> static void inject(const Tree& start, bool crashes, Run run, After after) {
    crash = crashes;
    for (stop = 1;; ++stop) {
        set(start);
        at = 0;
        g_beforeWrite = step;
        bool ok = false;
        try { ok = run().ok; } catch (int) {}
        g_beforeWrite = nullptr;
        if (at < stop) { CHECK(ok); break; }
        after(ok);
    }
    printf("%s: %d 个写入点\n", crashes ? "断电" : "写满", stop - 1);
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 6) return 2;
    SetConsoleOutputCP(65001);
    game = argv[1];
    const auto load = [&](int i) {
        const auto t = readFile(argv[i + 1]);
        return readPayload(string(t.begin(), t.end()), readFile(argv[i]));
    };
    const Payload v1 = load(2), v2 = load(4);
    const wstring g = game.wstring();
    CHECK(!v1.files.empty() && !v2.files.empty());

    CHECK(inspect(g, v1) == State::NoGame);
    const string a = "original A " + string(5000, 'a'), x = "original X " + string(3000, 'x'), c = "original C";
    put("CLAW.exe", "game");
    put("CrazyHook.lua", "lua");
    put("Plugins/widescreen.lua", "wide");
    put("Assets/A.PCX", a);
    put("Assets/C.PID", c);
    put("Assets/XR/X.PCX", x);
    put("other.txt", "mine");
    const Tree clean = tree();
    CHECK(inspect(g, v1) == State::Ready);

    // 安装、重复安装、卸载
    CHECK(install(g, v1).ok);
    const Tree one = tree();
    CHECK(inspect(g, v1) == State::Installed);
    CHECK(get("Assets/A.PCX") == "new A " + string(5000, 'a') && get("Plugins/ClawCN.lua") == "plugin 1");
    CHECK(get("Plugins/ClawCN/original/Assets/A.PCX") == a);
    CHECK(install(g, v1).ok && tree() == one);
    CHECK(uninstall(g).ok && tree() == clean);
    CHECK(uninstall(g).ok && tree() == clean);

    // 更新
    set(one);
    CHECK(inspect(g, v2) == State::OtherVersion);
    CHECK(install(g, v2).ok);
    const Tree two = tree();
    CHECK(inspect(g, v2) == State::Installed && get("Assets/A.PCX") == "newer A " + string(5000, 'a') && get("Assets/C.PID") == c);
    CHECK(!fs::exists(game / "Plugins/ClawCN/old.ttf") && !fs::exists(game / "Plugins/ClawCN/original/Assets/C.PID"));
    CHECK(uninstall(g).ok && tree() == clean);

    // 设置保留，卸载时删掉
    set(one);
    put("Plugins/ClawCN/clawcn.ini", "changed");
    CHECK(inspect(g, v1) == State::Installed && install(g, v2).ok && get("Plugins/ClawCN/clawcn.ini") == "changed");
    CHECK(uninstall(g).ok && tree() == clean);

    // 修复：文件丢失，图片被还原
    set(one);
    fs::remove(game / "Plugins/ClawCN.lua");
    fs::remove(game / "Assets/A.PCX");
    put("Assets/C.PID", c);
    CHECK(inspect(g, v1) == State::Incomplete && install(g, v1).ok && tree() == one);

    // 没装宽屏插件，之后再装
    Tree narrow = clean;
    narrow.erase("Assets/XR"), narrow.erase("Assets/XR/X.PCX");
    set(narrow);
    CHECK(inspect(g, v1) == State::Ready && install(g, v1).ok && inspect(g, v1) == State::Installed && !fs::exists(game / "Assets/XR/X.PCX"));
    put("Assets/XR/X.PCX", x);
    CHECK(inspect(g, v1) == State::Incomplete && install(g, v1).ok && tree() == one);
    set(narrow);
    CHECK(install(g, v1).ok && uninstall(g).ok);
    fs::remove(game / "Assets/XR");  // 只会多出一个空目录
    CHECK(tree() == narrow);

    // 不认识的文件一律不动
    const auto refuse = [&](const char* p, const string& t, State s, const Tree& from, const Payload& v) {
        set(from);
        if (t.empty()) fs::remove(game / p); else put(p, t);
        const Tree before = tree();
        CHECK(inspect(g, v) == s);
        CHECK(!install(g, v).ok);
        CHECK(tree() == before);
    };
    refuse("CLAW.exe", "other", State::WrongExe, clean, v1);
    refuse("Assets/A.PCX", "modded", State::Foreign, clean, v1);
    refuse("Assets/A.PCX", "", State::Damaged, clean, v1);
    refuse("Plugins/ClawCN.lua", "somebody", State::Foreign, clean, v1);
    refuse("Assets/A.PCX", "modded", State::Foreign, one, v2);
    refuse("Plugins/ClawCN/original/Assets/A.PCX", "broken", State::Foreign, one, v2);

    // 卸载时遇到改过的文件
    set(one);
    put("Assets/A.PCX", "modded");
    CHECK(uninstall(g).ok && get("Assets/A.PCX") == "modded" && get("Assets/C.PID") == c && !fs::exists(game / "Plugins/ClawCN.lua"));
    // 备份损坏：其余照常还原，留下记录
    set(one);
    put("Plugins/ClawCN/original/Assets/A.PCX", "broken");
    CHECK(!uninstall(g).ok && get("Assets/A.PCX") == one.at("Assets/A.PCX") && get("Assets/C.PID") == c);
    put("Assets/A.PCX", a);
    CHECK(uninstall(g).ok && tree() == clean);

    // 安装包损坏
    set(clean);
    Payload broken = v1;
    broken.cab[broken.cab.size() / 2] ^= 0x55;
    CHECK(!install(g, broken).ok && tree() == clean);
    broken = v1;
    broken.files[0].sha256[0] = broken.files[0].sha256[0] == '0' ? '1' : '0';
    CHECK(!install(g, broken).ok && tree() == clean);

    // 每个写入点失败一次
    inject(clean, false, [&] { return install(g, v1); }, [&](bool ok) { CHECK(!ok); CHECK(tree() == clean); });
    inject(one, false, [&] { return install(g, v2); }, [&](bool ok) { CHECK(inspect(g, ok ? v2 : v1) == State::Installed && uninstall(g).ok && tree() == clean); });
    inject(one, false, [&] { return uninstall(g); }, [&](bool ok) { CHECK(!ok); CHECK(uninstall(g).ok && tree() == clean); });
    inject(clean, true, [&] { return install(g, v1); }, [&](bool) { const Tree t = tree(); CHECK(install(g, v1).ok && tree() == one); set(t); CHECK(install(g, v1).ok && uninstall(g).ok && tree() == clean); });
    inject(one, true, [&] { return install(g, v2); }, [&](bool) { const Tree t = tree(); CHECK(install(g, v2).ok && tree() == two); set(t); CHECK(uninstall(g).ok && tree() == clean); });
    inject(one, true, [&] { return uninstall(g); }, [&](bool) { CHECK(uninstall(g).ok && tree() == clean); });
    printf("%d 项检查，%d 项失败\n", checks, bad);
    return bad != 0;
}
