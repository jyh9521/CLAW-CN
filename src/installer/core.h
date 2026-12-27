// 安装、更新、卸载的文件操作。这里没有窗口代码，测试可以直接调用。
#pragma once
#include <string>
#include <vector>

struct PayloadFile {
    std::string sha256;    // 装好后的内容
    std::string original;  // 原图的 SHA-256；空串表示新增的文件
    std::wstring path;     // 相对游戏目录
};

struct Payload {
    std::string version;
    std::string exe;                    // CLAW.exe 的 SHA-256
    std::vector<PayloadFile> files;     // 压缩包里依次为 f000、f001……，替换的图片只存与原图的差异
    std::vector<unsigned char> cab;
};

Payload readPayload(const std::string& info, std::vector<unsigned char> cab);

enum class State {
    NoGame,        // 不是游戏目录
    WrongExe,      // CLAW.exe 不是支持的版本
    Damaged,       // 该有的图片不见了
    Ready,         // 可以安装
    Installed,     // 已安装这个版本
    Incomplete,    // 已安装，但有文件缺失或被还原
    OtherVersion,  // 已安装别的版本
    Foreign,       // 有文件被别的 MOD 改过
};

struct Result { bool ok; std::wstring text; };

State inspect(const std::wstring& game, const Payload& payload, std::wstring* file = nullptr);
std::wstring describe(State state, const std::wstring& file);
Result install(const std::wstring& game, const Payload& payload);
Result uninstall(const std::wstring& game);
std::wstring findGame();

std::string sha256(const void* data, size_t size);
std::string sha256File(const std::wstring& path);  // 读不出来时为空
std::vector<unsigned char> readFile(const std::wstring& path);

// 每次写入前调用，测试用它模拟磁盘写满和中途断电。
extern bool (*g_beforeWrite)();
