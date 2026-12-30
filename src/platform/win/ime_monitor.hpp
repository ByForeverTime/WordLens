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
    // RegisterHotKey 冲突时的兜底：在全局键盘钩子中识别 F11/F12（不吞键），
    // 仅对 should_handle(slot) 为 true 的槽位触发，避免与已注册热键重复。
    void setHotkeyFallback(std::function<void(int)> on_hotkey,
                           std::function<bool(int)> should_handle);

    std::wstring typed() const;
    bool active(double window = 2.0) const;
    bool stale(double seconds = 1.5) const;
    void clear();
    // 每次输入串被清空（提交/取消/外部清理）递增，供 Provider 区分
    // 「UIA 瞬时读空」与「用户已结束本轮输入」
    uint64_t clearEpoch() const noexcept { return clear_epoch_.load(); }
    // 距最后一次按键的秒数（未收到过按键时返回一个大值）
    double secondsSinceLastKey() const;

private:
    static LRESULT CALLBACK hookProc(int nCode, WPARAM wp, LPARAM lp);
    static ImeMonitor* instance_;

    GateFn enabled_;
    ModeFn mode_;
    std::function<void(wchar_t)> on_letter_;
    std::function<void()> on_backspace_;
    std::function<void()> on_clear_;
    std::function<void(int)> on_hotkey_;
    std::function<bool(int)> should_handle_hotkey_;
    HHOOK hook_ = nullptr;
    std::thread worker_;
    std::atomic<bool> running_{false};
    std::atomic<uint64_t> clear_epoch_{0};

    mutable std::mutex mu_;
    std::wstring typed_;
    double last_key_time_ = -1e9;
};

} // namespace wordlens::platform::win
