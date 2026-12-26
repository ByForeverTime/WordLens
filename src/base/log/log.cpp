#include "log.hpp"

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cwchar>
#include <algorithm>
#ifndef _MSC_VER
#include <codecvt>
#include <locale>
#include <fstream>
#endif

namespace wordlens::base {

Logger& Logger::instance() {
    static Logger inst;
    return inst;
}

void Logger::setEnabled(bool on) noexcept {
    std::lock_guard<std::mutex> lk(mu_);
    enabled_ = on;
}

bool Logger::enabled() const noexcept {
    std::lock_guard<std::mutex> lk(mu_);
    return enabled_;
}

void Logger::setLevel(LogLevel level) noexcept {
    std::lock_guard<std::mutex> lk(mu_);
    level_ = level;
}

void Logger::setMaxBytes(size_t bytes) noexcept {
    std::lock_guard<std::mutex> lk(mu_);
    max_bytes_ = std::max<size_t>(16 * 1024, bytes);
}

void Logger::setPath(const std::filesystem::path& path) {
    std::lock_guard<std::mutex> lk(mu_);
    path_ = path;
}

void Logger::setDataDir(const std::filesystem::path& dir) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    setPath(dir / "panel.log");
}

void Logger::log(LogLevel level, const std::wstring& line) {
    std::lock_guard<std::mutex> lk(mu_);
    if (!enabled_ || static_cast<int>(level) > static_cast<int>(level_)) return;
    const auto path = path_.empty() ? (std::filesystem::current_path() / "panel.log") : path_;
#ifdef _MSC_VER
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"a, ccs=UTF-8") != 0 || !f) return;
#endif
    static const wchar_t* kTags[] = {L"ERROR", L"WARN ", L"INFO ", L"DEBUG"};
    const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    const int idx = static_cast<int>(level) >= 0 && static_cast<int>(level) <= 3
                  ? static_cast<int>(level) : 2;
#ifdef _MSC_VER
    std::fwprintf(f, L"[%lld] [%s] %s\n", ms, kTags[idx], line.c_str());
    std::fclose(f);
#else
    std::ofstream f(path, std::ios::app);
    if (!f) return;
    std::wstring_convert<std::codecvt_utf8<wchar_t>> utf8("?");
    f << '[' << ms << "] [" << utf8.to_bytes(kTags[idx]) << "] " << utf8.to_bytes(line) << '\n';
    f.close();
#endif
    std::error_code ec;
    if (std::filesystem::file_size(path, ec) > max_bytes_) {
        auto backup = path;
        std::filesystem::rename(path, backup += ".old", ec);
    }
}

void Logger::logf(LogLevel level, const wchar_t* fmt, ...) {
    wchar_t buf[512] = {};
    va_list args;
    va_start(args, fmt);
#ifdef _MSC_VER
    _vswprintf_c(buf, 512, fmt, args);
#else
    std::vswprintf(buf, 512, fmt, args);
#endif
    va_end(args);
    log(level, buf);
}

} // namespace wordlens::base
