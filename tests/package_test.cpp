// 把成品装进原图的副本，再卸载：package_test.exe <目录> <cab> <txt>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include "../src/installer/core.h"

int wmain(int argc, wchar_t** argv) {
    if (argc < 4) return 2;
    SetConsoleOutputCP(65001);
    const auto t = readFile(argv[3]);
    const Payload p = readPayload(std::string(t.begin(), t.end()), readFile(argv[2]));
    const std::wstring g = argv[1];
    const auto say = [](const char* what, const Result& r) {
        char u[2000];
        WideCharToMultiByte(CP_UTF8, 0, r.text.c_str(), -1, u, sizeof u, nullptr, nullptr);
        printf("%s: %s\n", what, u);
        return r.ok;
    };
    std::wstring file;
    const State state = inspect(g, p, &file);
    say("状态", {true, describe(state, file)});
    // 带第四个参数时保留安装结果，也可以从别的版本更新
    if (state != State::Ready && !(argc > 4 && state == State::OtherVersion)) return printf("not ready\n"), 1;
    ULONGLONG at = GetTickCount64();
    if (!say("安装", install(g, p)) || inspect(g, p) != State::Installed) return 1;
    printf("%llu 毫秒\n", GetTickCount64() - at);
    int wrong = 0;
    for (const PayloadFile& f : p.files) wrong += sha256File(g + L"\\" + f.path) != f.sha256;
    if (wrong || !say("再次安装", install(g, p))) return 1;
    if (argc > 4) return 0;  // 留着已安装的状态
    return say("卸载", uninstall(g)) && inspect(g, p) == State::Ready ? 0 : 1;
}
