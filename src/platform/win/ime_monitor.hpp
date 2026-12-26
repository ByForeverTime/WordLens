#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include <windows.h>

namespace wordlens::platform::win {

// 独立线程 WH_KEYBOARD_LL：只观察按键，不吞键、不注入。
// 采集行为受宿主门控：仅开启后才累积字母，关闭态完全不处理。
class ImeMonitor {
public:
    using GateFn = std::function<bool()>; // 是否处于「开启」状态
    using ModeFn = std::function<int()>;  // 1=模式一, 2=模式二

    void start(GateFn enabled, ModeFn mode,
               std::function<void(wchar_t)> on_letter,
               std::function<void()> on_backspace,
               std::function<void()> on_clear);
    void stop();

    std::wstring typed() const;
    bool active(double window = 2.0) const;
    bool stale(double seconds = 1.5) const;
    void clear();

private:
    static LRESULT CALLBACK hookProc(int nCode, WPARAM wp, LPARAM lp);
    static ImeMonitor* instance_;

    GateFn enabled_;
    ModeFn mode_;
    std::function<void(wchar_t)> on_letter_;
    std::function<void()> on_backspace_;
    std::function<void()> on_clear_;
    HHOOK hook_ = nullptr;
    std::thread worker_;
    std::atomic<bool> running_{false};

    mutable std::mutex mu_;
    std::wstring typed_;
    double last_key_time_ = 0.0;
};

} // namespace wordlens::platform::win
