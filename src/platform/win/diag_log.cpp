#include "diag_log.hpp"

#include <cstdarg>
#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <mutex>
#include <shlobj.h>

namespace wordlens::platform::win {
namespace {

std::mutex g_log_mu;

std::wstring logPath() {
    wchar_t buf[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, buf))) {
        const std::filesystem::path dir = std::filesystem::path(buf) / "WordLens";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return (dir / "panel.log").wstring();
    }
    return L"panel.log";
}

long long nowMs() {
    return static_cast<long long>(GetTickCount64());
}

} // namespace

void diagLogLine(const std::wstring& line) {
    std::lock_guard<std::mutex> lk(g_log_mu);
    const auto path = logPath();
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"a, ccs=UTF-8") != 0 || !f) return;
    std::fwprintf(f, L"[%lld] %s\n", nowMs(), line.c_str());
    std::fclose(f);
    std::error_code ec;
    if (std::filesystem::file_size(path, ec) > 512 * 1024) {
        // 简单轮转，避免无限增长
        _wrename(path.c_str(), (path + L".old").c_str());
    }
}

void diagLog(const wchar_t* fmt, ...) {
    wchar_t buf[512] = {};
    va_list args;
    va_start(args, fmt);
    _vswprintf_c(buf, 512, fmt, args);
    va_end(args);
    diagLogLine(buf);
}

} // namespace wordlens::platform::win
