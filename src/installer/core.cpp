#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <setupapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include "core.h"

using std::string;
using std::vector;
using std::wstring;

bool (*g_beforeWrite)() = nullptr;

namespace {

const wchar_t kExe[] = L"CLAW.exe";
// 第一行为版本；之后每行一个文件：装好后的 SHA-256、原图的 SHA-256（新增的文件写 "-"）、路径。
const wchar_t kRecord[] = L"Plugins\\ClawCN\\install.txt";
const wchar_t kBackup[] = L"Plugins\\ClawCN\\original\\";
const wchar_t kSettings[] = L"Plugins\\ClawCN\\clawcn.ini";  // 玩家可以改
const wchar_t kNew[] = L".clawcn-new", kOld[] = L".clawcn-old";

struct Record { string version; vector<PayloadFile> files; };

bool allowed() {
    if (!g_beforeWrite || g_beforeWrite()) return true;
    SetLastError(ERROR_DISK_FULL);
    return false;
}

bool exists(const wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool same(const wstring& a, const wstring& b) { return !_wcsicmp(a.c_str(), b.c_str()); }

wstring reason(const wstring& what) {
    const DWORD e = GetLastError();
    wchar_t* text = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, e, 0,
                   reinterpret_cast<wchar_t*>(&text), 0, nullptr);
    wstring r = what + L"（错误 " + std::to_wstring(e) + L"）\n" + (text ? text : L"");
    LocalFree(text);
    return r;
}

bool writeAll(const wstring& path, const void* data, size_t size) {
    if (!allowed()) return false;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD done = 0;
    const bool ok = WriteFile(f, data, static_cast<DWORD>(size), &done, nullptr) && done == size;
    const DWORD e = GetLastError();
    CloseHandle(f);
    if (!ok) { DeleteFileW(path.c_str()); SetLastError(e); }
    return ok;
}

bool move(const wstring& from, const wstring& to) {
    return allowed() && MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

bool copy(const wstring& from, const wstring& to) {
    if (!allowed() || !CopyFileW(from.c_str(), to.c_str(), FALSE)) return false;
    SetFileAttributesW(to.c_str(), FILE_ATTRIBUTE_NORMAL);
    return true;
}

bool gameRunning() {
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (s == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W p{sizeof p};
    bool found = false;
    for (BOOL ok = Process32FirstW(s, &p); ok && !found; ok = Process32NextW(s, &p)) found = same(p.szExeFile, kExe);
    CloseHandle(s);
    return found;
}

void makeFolders(const wstring& root, const wstring& path) {
    for (size_t at = 0; (at = path.find(L'\\', at)) != wstring::npos; ++at) CreateDirectoryW((root + path.substr(0, at)).c_str(), nullptr);
}

// 删掉文件后，把空下来的上级目录一并删掉。
void dropFolders(const wstring& root, wstring path) {
    for (size_t at; (at = path.rfind(L'\\')) != wstring::npos;) {
        path.resize(at);
        if (same(path, L"Plugins") || !RemoveDirectoryW((root + path).c_str())) return;
    }
}

bool safePath(const wstring& p) {
    return !p.empty() && p[0] != L'\\' && p.find_first_of(L":/") == wstring::npos && p.find(L"..") == wstring::npos;
}

// 目标的上级目录若是链接，写入会落到游戏目录外。
bool linked(const wstring& root, const wstring& path) {
    for (size_t at = 0; (at = path.find(L'\\', at)) != wstring::npos; ++at) {
        const DWORD a = GetFileAttributesW((root + path.substr(0, at)).c_str());
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT)) return true;
    }
    const DWORD a = GetFileAttributesW((root + path).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT);
}

vector<string> split(const string& text) {
    vector<string> lines;
    for (size_t at = 0, end; (end = text.find('\n', at)) != string::npos; at = end + 1) lines.push_back(text.substr(at, end - at));
    return lines;
}

bool parse(const string& l, PayloadFile& f) {  // "SHA-256 原图或- 路径"
    const size_t a = l.find(' '), b = a == string::npos ? a : l.find(' ', a + 1);
    if (a != 64 || (b != 66 && b != 129)) return false;
    f = {l.substr(0, 64), b == 66 ? string() : l.substr(65, 64), wstring(l.begin() + b + 1, l.end())};
    return safePath(f.path);
}

Record readRecord(const wstring& root) {
    const auto data = readFile(root + kRecord);
    const auto lines = split(string(data.begin(), data.end()));
    Record r;
    if (lines.empty()) return r;
    r.version = lines[0];
    for (size_t i = 1; i < lines.size(); ++i) {
        PayloadFile f;
        if (parse(lines[i], f)) r.files.push_back(f);
    }
    return r;
}

bool writeRecord(const wstring& root, const string& version, const vector<PayloadFile>& files) {
    string text = version + "\n";
    for (const PayloadFile& f : files) {
        text += f.sha256 + " " + (f.original.empty() ? "-" : f.original) + " ";
        for (wchar_t c : f.path) text += static_cast<char>(c);  // 路径都是 ASCII
        text += "\n";
    }
    const wstring path = root + kRecord;
    return writeAll(path + kNew, text.data(), text.size()) && move(path + kNew, path);
}

bool recorded(const Record& r, const wstring& path, const string& sha) {
    return std::any_of(r.files.begin(), r.files.end(), [&](const PayloadFile& f) { return f.sha256 == sha && same(f.path, path); });
}

bool optional(const wstring& path) { return path.find(L"\\XR\\") != wstring::npos; }  // 宽屏插件带的图片

UINT CALLBACK extractOne(PVOID context, UINT message, UINT_PTR p1, UINT_PTR) {
    if (message == SPFILENOTIFY_FILEINCABINET) {
        auto info = reinterpret_cast<FILE_IN_CABINET_INFO_W*>(p1);
        const auto& targets = *static_cast<const vector<wstring>*>(context);
        const size_t i = info->NameInCabinet[0] == L'f' ? wcstoul(info->NameInCabinet + 1, nullptr, 10) : targets.size();
        if (i >= targets.size() || targets[i].empty()) return FILEOP_SKIP;
        if (targets[i].size() >= MAX_PATH) { SetLastError(ERROR_FILENAME_EXCED_RANGE); return FILEOP_ABORT; }
        wcscpy_s(info->FullTargetName, targets[i].c_str());
        return FILEOP_DOIT;
    }
    if (message == SPFILENOTIFY_FILEEXTRACTED) return allowed() ? reinterpret_cast<FILEPATHS_W*>(p1)->Win32Error : ERROR_DISK_FULL;
    return NO_ERROR;
}

// 差异的格式见 tools/delta.py。
bool restore(const vector<unsigned char>& old, const vector<unsigned char>& delta, vector<unsigned char>& out) {
    const auto u32 = [&](size_t at) { return static_cast<size_t>(delta[at] | delta[at + 1] << 8 | delta[at + 2] << 16) | static_cast<size_t>(delta[at + 3]) << 24; };
    for (size_t p = 0; p < delta.size();) {
        if (delta.size() - p < 12) return false;
        const size_t n = u32(p), s = u32(p + 4), m = u32(p + 8);
        p += 12;
        if (s > old.size() || n > old.size() - s || m > delta.size() - p) return false;
        out.insert(out.end(), old.begin() + s, old.begin() + s + n);
        out.insert(out.end(), delta.begin() + p, delta.begin() + p + m);
        p += m;
    }
    return true;
}

// 清掉上次中断留下的临时文件。
void sweep(const wstring& root, const vector<PayloadFile>& files) {
    for (const PayloadFile& f : files) {
        for (const wchar_t* end : {kNew, kOld}) DeleteFileW((root + f.path + end).c_str());
        if (!f.original.empty()) DeleteFileW((root + kBackup + f.path + kNew).c_str());
    }
    DeleteFileW((root + kRecord + kNew).c_str());
}

}  // namespace

vector<unsigned char> readFile(const wstring& path) {
    vector<unsigned char> d;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) return d;
    d.resize(GetFileSize(f, nullptr));
    DWORD n = 0;
    if (!ReadFile(f, d.data(), static_cast<DWORD>(d.size()), &n, nullptr) || n != d.size()) d.clear();
    CloseHandle(f);
    return d;
}

string sha256(const void* data, size_t size) {
    static BCRYPT_ALG_HANDLE alg = nullptr;
    if (!alg && BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0)) return {};
    BCRYPT_HASH_HANDLE hash = nullptr;
    string out;
    unsigned char d[32];
    if (!BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) &&
        !BCryptHashData(hash, static_cast<unsigned char*>(const_cast<void*>(data)), static_cast<ULONG>(size), 0) && !BCryptFinishHash(hash, d, 32, 0))
        for (unsigned char c : d) { out += "0123456789abcdef"[c >> 4]; out += "0123456789abcdef"[c & 15]; }
    if (hash) BCryptDestroyHash(hash);
    return out;
}

string sha256File(const wstring& path) {
    const auto d = readFile(path);
    return d.empty() ? string() : sha256(d.data(), d.size());
}

Payload readPayload(const string& info, vector<unsigned char> cab) {
    Payload p;
    const auto lines = split(info);
    if (lines.size() < 3) return p;
    p.version = lines[0];
    p.exe = lines[1];
    for (size_t i = 2; i < lines.size(); ++i) {
        PayloadFile f;
        if (!parse(lines[i], f)) return {};
        p.files.push_back(f);
    }
    p.cab = std::move(cab);
    return p;
}

State inspect(const wstring& game, const Payload& payload, wstring* file) {
    const wstring root = game + L"\\";
    if (game.empty() || !exists(root + kExe) || !exists(root + L"CrazyHook.lua") || GetFileAttributesW((root + L"Assets").c_str()) == INVALID_FILE_ATTRIBUTES)
        return State::NoGame;
    if (sha256File(root + kExe) != payload.exe) return State::WrongExe;
    const Record record = readRecord(root);
    bool whole = true;
    for (const PayloadFile& f : payload.files) {
        if (file) *file = f.path;
        if (linked(root, f.path)) return State::Foreign;
        const string now = sha256File(root + f.path);
        if (now == f.sha256) continue;
        if (!f.original.empty()) {
            if (now.empty() && exists(root + f.path)) return State::Foreign;
            const bool kept = !record.version.empty() && sha256File(root + kBackup + f.path) == f.original;
            if (now.empty() && !kept) {
                if (optional(f.path)) continue;
                return State::Damaged;
            }
            if (!now.empty() && now != f.original && !(kept && recorded(record, f.path, now))) return State::Foreign;
        } else if (!now.empty()) {
            if (same(f.path, kSettings) && !record.version.empty()) continue;
            if (!recorded(record, f.path, now)) return State::Foreign;
        }
        whole = false;
    }
    if (file) file->clear();
    if (record.version.empty()) return State::Ready;
    if (record.version != payload.version) return State::OtherVersion;
    return whole ? State::Installed : State::Incomplete;
}

wstring describe(State state, const wstring& file) {
    switch (state) {
    case State::NoGame: return L"请选择 CrazyHook 整合版的游戏目录（里面有 CLAW.exe 和 CrazyHook.lua）";
    case State::WrongExe: return L"CLAW.exe 不是 1.4.5.4 版，请重新下载整合版";
    case State::Damaged: return L"缺少 " + file + L"，请重新解压整合版";
    case State::Ready: return L"可以安装";
    case State::Installed: return L"已安装这个版本";
    case State::Incomplete: return L"有文件缺失或被还原，点“修复”补上";
    case State::OtherVersion: return L"已安装其他版本，点“更新”换成这个版本";
    case State::Foreign: return file + L" 被别的 MOD 改过，请先还原它";
    }
    return {};
}

Result install(const wstring& game, const Payload& payload) {
    wstring file;
    const State state = inspect(game, payload, &file);
    if (state == State::NoGame || state == State::WrongExe || state == State::Damaged || state == State::Foreign) return {false, describe(state, file)};
    if (gameRunning()) return {false, L"请先退出游戏"};
    const wstring root = game + L"\\";
    const Record before = readRecord(root);
    sweep(root, payload.files);

    // 要写的文件。没装宽屏插件时，宽屏图片跳过。
    vector<PayloadFile> after;
    vector<wstring> staged;
    for (const PayloadFile& f : payload.files) {
        const bool skip = !f.original.empty() && !exists(root + f.path) && sha256File(root + kBackup + f.path) != f.original;
        staged.push_back(skip ? wstring() : root + f.path + kNew);
        if (skip) continue;
        makeFolders(root, f.path);
        if (!f.original.empty()) makeFolders(root, kBackup + f.path);
        after.push_back(f);
    }

    // 先把所有内容写在目标旁边并核对。
    wstring error;
    wchar_t temp[MAX_PATH], cab[MAX_PATH] = L"";
    if (!GetTempPathW(MAX_PATH, temp) || !GetTempFileNameW(temp, L"clw", 0, cab)) error = reason(L"无法创建临时文件");
    else if (!writeAll(cab, payload.cab.data(), payload.cab.size())) error = reason(L"无法写入临时文件");
    else if (!SetupIterateCabinetW(cab, 0, extractOne, &staged)) error = reason(L"无法写入游戏目录");
    if (cab[0]) DeleteFileW(cab);
    for (const PayloadFile& f : after) {
        if (!error.empty()) break;
        const wstring path = root + f.path, backup = root + kBackup + f.path;
        if (!f.original.empty()) {
            auto old = readFile(path);
            const bool clean = !old.empty() && sha256(old.data(), old.size()) == f.original;
            if (sha256File(backup) != f.original) {
                if (!clean) { error = f.path + L" 没有可用的原图备份"; break; }
                if (!writeAll(backup + kNew, old.data(), old.size()) || !move(backup + kNew, backup)) { error = reason(L"无法备份 " + f.path); break; }
                if (sha256File(backup) != f.original) { error = f.path + L" 备份后校验失败"; break; }
            }
            if (!clean) old = readFile(backup);
            vector<unsigned char> picture;
            if (!restore(old, readFile(path + kNew), picture)) { error = L"安装程序可能已损坏：" + f.path; break; }
            if (!writeAll(path + kNew, picture.data(), picture.size())) { error = reason(L"无法写入 " + f.path); break; }
        }
        if (sha256File(path + kNew) != f.sha256) error = L"解出的 " + f.path + L" 校验失败，安装程序可能已损坏";
    }

    // 替换期间，记录里同时有新旧两版的文件，中途断电后可以再次安装或卸载。
    vector<PayloadFile> both = after;
    both.insert(both.end(), before.files.begin(), before.files.end());
    if (error.empty() && !writeRecord(root, payload.version, both)) error = reason(L"无法写入安装记录");

    struct Change { wstring path; bool had; };
    vector<Change> done;
    for (const PayloadFile& f : after) {
        if (!error.empty()) break;
        const wstring path = root + f.path;
        const bool had = exists(path);
        const string now = had ? sha256File(path) : string();
        if (now == f.sha256 || (had && same(f.path, kSettings))) continue;  // 玩家改过的设置保留
        if (had && !copy(path, path + kOld)) { error = reason(L"无法备份 " + f.path); break; }
        SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);
        done.push_back({path, had});
        if (!move(path + kNew, path)) error = reason(L"无法写入 " + f.path);
        else if (sha256File(path) != f.sha256) error = f.path + L" 写入后校验失败";
    }
    // 旧版有、这一版没有的文件：新增的删掉，图片换回原图。
    vector<PayloadFile> dropped;
    for (const PayloadFile& f : before.files)
        if (std::none_of(after.begin(), after.end(), [&](const PayloadFile& a) { return same(a.path, f.path); })) dropped.push_back(f);
    sweep(root, dropped);
    for (const PayloadFile& f : dropped) {
        if (!error.empty()) break;
        const wstring path = root + f.path, backup = root + kBackup + f.path;
        if (sha256File(path) != f.sha256 || (!f.original.empty() && sha256File(backup) != f.original)) continue;
        if (!copy(path, path + kOld)) { error = reason(L"无法备份 " + f.path); break; }
        done.push_back({path, true});
        if (f.original.empty()) { if (!allowed() || !DeleteFileW(path.c_str())) error = reason(L"无法删除 " + f.path); }
        else if (!copy(backup, path + kNew) || !move(path + kNew, path)) error = reason(L"无法还原 " + f.path);
    }

    if (!error.empty()) {
        // 退回安装前的状态。
        auto* hook = g_beforeWrite;
        g_beforeWrite = nullptr;
        for (auto c = done.rbegin(); c != done.rend(); ++c) {
            if (c->had) move(c->path + kOld, c->path);
            else DeleteFileW(c->path.c_str());
        }
        sweep(root, payload.files);
        sweep(root, dropped);
        if (before.version.empty()) {
            DeleteFileW((root + kRecord).c_str());
            for (const PayloadFile& f : after) {
                if (f.original.empty()) { dropFolders(root, f.path); continue; }
                DeleteFileW((root + kBackup + f.path + kNew).c_str());
                DeleteFileW((root + kBackup + f.path).c_str());
                dropFolders(root, kBackup + f.path);
            }
        } else {
            writeRecord(root, before.version, before.files);
        }
        g_beforeWrite = hook;
        return {false, error};
    }
    sweep(root, payload.files);
    sweep(root, dropped);
    for (const PayloadFile& f : dropped) {
        if (!f.original.empty() && sha256File(root + f.path) == f.original) DeleteFileW((root + kBackup + f.path).c_str());
        dropFolders(root, f.original.empty() ? f.path : kBackup + f.path);
    }
    // 记录里去掉旧版的条目。写不成也不要紧，多出的条目不影响修复和卸载。
    if (!before.files.empty()) writeRecord(root, payload.version, after);
    return {true, L"汉化已安装，照常启动游戏即可"};
}

Result uninstall(const wstring& game) {
    const wstring root = game + L"\\";
    const Record record = readRecord(root);
    if (record.version.empty()) return {true, L"没有安装汉化"};
    if (gameRunning()) return {false, L"请先退出游戏"};
    sweep(root, record.files);
    wstring notes, error;
    int changed = 0;
    vector<PayloadFile> left;
    for (const PayloadFile& f : record.files) {
        const wstring path = root + f.path, backup = root + kBackup + f.path;
        if (linked(root, f.path)) { left.push_back(f); if (error.empty()) error = f.path + L" 是链接，没有处理"; continue; }
        const string now = sha256File(path);
        const bool ours = recorded(record, f.path, now);
        if (f.original.empty()) {
            if (exists(path) && (ours || same(f.path, kSettings))) {
                if (!allowed() || !DeleteFileW(path.c_str())) { if (error.empty()) error = reason(L"无法删除 " + f.path); left.push_back(f); }
            } else if (exists(path)) {
                ++changed; notes += L"\n" + f.path;
            }
            dropFolders(root, f.path);
            continue;
        }
        if (now != f.original && (ours || !exists(path))) {
            if (sha256File(backup) != f.original) { left.push_back(f); if (error.empty()) error = f.path + L" 的原图备份已损坏，请重新解压整合版里的这个文件"; continue; }
            makeFolders(root, f.path);
            if (!copy(backup, path + kNew) || !move(path + kNew, path)) { if (error.empty()) error = reason(L"无法还原 " + f.path); left.push_back(f); continue; }
        } else if (now != f.original) {
            ++changed; notes += L"\n" + f.path;  // 安装后被别的程序改过，保留现状
        }
        DeleteFileW(backup.c_str());
        dropFolders(root, kBackup + f.path);
    }
    if (!left.empty()) {
        writeRecord(root, record.version, left);
        return {false, L"没有全部还原，请处理后再点一次“卸载”\n" + error};
    }
    DeleteFileW((root + kRecord).c_str());
    dropFolders(root, kRecord);
    if (changed > 5) notes = L"\n共 " + std::to_wstring(changed) + L" 个";
    return {true, L"汉化已卸载，原图已还原" + (changed ? L"\n以下文件在安装后被改过，没有动：" + notes : wstring())};
}

wstring findGame() {
    wchar_t b[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, b, MAX_PATH)) return {};
    wstring here = b;
    here.resize(here.rfind(L'\\'));
    if (exists(here + L"\\" + kExe)) return here;
    WIN32_FIND_DATAW d;
    HANDLE f = FindFirstFileW((here + L"\\*").c_str(), &d);
    wstring found;
    if (f != INVALID_HANDLE_VALUE) {
        do {
            const wstring g = here + L"\\" + d.cFileName;
            if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && d.cFileName[0] != L'.' && exists(g + L"\\" + kExe)) found = g;
        } while (found.empty() && FindNextFileW(f, &d));
        FindClose(f);
    }
    return found;
}
