#include "ime_monitor.hpp"

#include <cmath>

namespace wordlens::platform::win {

ImeMonitor* ImeMonitor::instance_ = nullptr;

namespace {
double nowSeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}
} // namespace

void ImeMonitor::start(GateFn enabled, ModeFn mode,
                       std::function<void(wchar_t)> on_letter,
                       std::function<void()> on_backspace,
                       std::function<void()> on_clear) {
    if (running_.load()) return;
    enabled_ = std::move(enabled);
    mode_ = std::move(mode);
    on_letter_ = std::move(on_letter);
    on_backspace_ = std::move(on_backspace);
    on_clear_ = std::move(on_clear);
    instance_ = this;
    running_.store(true);
    worker_ = std::thread([] {
        HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, &ImeMonitor::hookProc, nullptr, 0);
        if (!hook) {
            instance_->running_.store(false);
            return;
        }
        instance_->hook_ = hook;
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        UnhookWindowsHookEx(hook);
        instance_->hook_ = nullptr;
    });
}

void ImeMonitor::stop() {
    running_.store(false);
    if (hook_) PostThreadMessageW(GetThreadId(worker_.native_handle()), WM_QUIT, 0, 0);
    if (worker_.joinable()) worker_.join();
    if (instance_ == this) instance_ = nullptr;
}

void ImeMonitor::setHotkeyFallback(std::function<void(int)> on_hotkey,
                                   std::function<bool(int)> should_handle) {
    on_hotkey_ = std::move(on_hotkey);
    should_handle_hotkey_ = std::move(should_handle);
}

std::wstring ImeMonitor::typed() const {
    std::lock_guard<std::mutex> lk(mu_);
    return typed_;
}

bool ImeMonitor::active(double window) const {
    std::lock_guard<std::mutex> lk(mu_);
    return (nowSeconds() - last_key_time_) < window;
}

bool ImeMonitor::stale(double seconds) const {
    std::lock_guard<std::mutex> lk(mu_);
    return !typed_.empty() && (nowSeconds() - last_key_time_) > seconds;
}

double ImeMonitor::secondsSinceLastKey() const {
    std::lock_guard<std::mutex> lk(mu_);
    return nowSeconds() - last_key_time_;
}

void ImeMonitor::clear() {
    std::lock_guard<std::mutex> lk(mu_);
    typed_.clear();
    clear_epoch_.fetch_add(1);
}

LRESULT CALLBACK ImeMonitor::hookProc(int nCode, WPARAM wp, LPARAM lp) {
    auto* self = instance_;
    if (!self || nCode != HC_ACTION || (wp != WM_KEYDOWN && wp != WM_SYSKEYDOWN)) {
        return CallNextHookEx(nullptr, nCode, wp, lp);
    }
    const auto* ks = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lp);
    const DWORD vk = ks->vkCode;

    // 热键兜底必须在 enabled 门控之前：关闭态也要能用 F11 重新开启。
    // 只处理 RegisterHotKey 失败的槽位，且不吞键（始终 CallNextHookEx）。
    if (self->on_hotkey_ && (vk == VK_F11 || vk == VK_F12)) {
        const int slot = (vk == VK_F11) ? 0 : 1;
        static ULONGLONG last_fallback_ms[2] = {0, 0};
        const ULONGLONG now_ms = GetTickCount64();
        if (now_ms - last_fallback_ms[slot] > 150 &&
            self->should_handle_hotkey_ && self->should_handle_hotkey_(slot)) {
            last_fallback_ms[slot] = now_ms;
            self->on_hotkey_(slot);
        }
    }

    // 关闭态：不记录任何输入内容与时间戳
    if (self->enabled_ && !self->enabled_()) {
        return CallNextHookEx(nullptr, nCode, wp, lp);
    }
    const int mode = self->mode_ ? self->mode_() : 1;

    {
        std::lock_guard<std::mutex> lk(self->mu_);
        // 只把真正的输入/选词按键视为「用户还在打字」：
        // Alt+Tab、Ctrl、方向键、F 键等导航/修饰键不得刷新 last_key_time_，
        // 否则切换窗口会让 idle_clear_ms 保持期与 UIA 轮询重新激活，导致旧翻译复现。
        if (vk >= 'A' && vk <= 'Z') {
            const wchar_t ch = static_cast<wchar_t>(vk - 'A' + 'a');
            self->typed_.push_back(ch);
            if (mode == 2 && self->on_letter_) self->on_letter_(ch);
            self->last_key_time_ = nowSeconds();
        } else if (vk == VK_BACK) {
            if (!self->typed_.empty()) {
                self->typed_.pop_back();
                // 退格把组字串删空 = 用户取消本次输入法组字，候选窗将关闭；
                // 递增 clear_epoch 让 Provider 立即结束会话，按 idle_clear_ms 清屏。
                if (self->typed_.empty()) self->clear_epoch_.fetch_add(1);
            }
            if (mode == 2 && self->on_backspace_) self->on_backspace_();
            self->last_key_time_ = nowSeconds();
        } else if (vk == VK_SPACE || vk == VK_RETURN || vk == VK_ESCAPE ||
                   (vk >= '0' && vk <= '9')) {
            self->typed_.clear();
            self->clear_epoch_.fetch_add(1);
            if (mode == 2 && self->on_clear_) self->on_clear_();
            self->last_key_time_ = nowSeconds();
        }
    }
    return CallNextHookEx(nullptr, nCode, wp, lp);
}

} // namespace wordlens::platform::win
