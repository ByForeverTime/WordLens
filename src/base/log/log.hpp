#pragma once

// 基础库 · 诊断日志：默认关闭，零文件 I/O；通过配置 enable_log 或 --log 开启。
// 不依赖 Win32，macOS / 其他平台复用同一接口。
#include <filesystem>
#include <mutex>
#include <string>

namespace wordlens::base {

enum class LogLevel { Error = 0, Warn = 1, Info = 2, Debug = 3 };

class Logger {
public:
    static Logger& instance();

    void setEnabled(bool on) noexcept;
    bool enabled() const noexcept;
    void setLevel(LogLevel level) noexcept;
    void setPath(const std::filesystem::path& path);
    void setDataDir(const std::filesystem::path& dir);

    void log(LogLevel level, const std::wstring& line);
    void logf(LogLevel level, const wchar_t* fmt, ...);

private:
    Logger() = default;
    mutable std::mutex mu_;
    bool enabled_ = false; // 默认关闭
    LogLevel level_ = LogLevel::Info;
    std::filesystem::path path_;
};

} // namespace wordlens::base

#define WL_LOG_ERROR(...) \
    ::wordlens::base::Logger::instance().logf(::wordlens::base::LogLevel::Error, __VA_ARGS__)
#define WL_LOG_WARN(...) \
    ::wordlens::base::Logger::instance().logf(::wordlens::base::LogLevel::Warn, __VA_ARGS__)
#define WL_LOG_INFO(...) \
    ::wordlens::base::Logger::instance().logf(::wordlens::base::LogLevel::Info, __VA_ARGS__)
#define WL_LOG_DEBUG(...) \
    ::wordlens::base::Logger::instance().logf(::wordlens::base::LogLevel::Debug, __VA_ARGS__)
