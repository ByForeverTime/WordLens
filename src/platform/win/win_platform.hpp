#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <string>

#include <windows.h>

#include "../platform.hpp"
#include "ime_monitor.hpp"
#include "ms_pinyin_provider.hpp"

namespace wordlens::platform::win {

class WinPlatform : public IPlatformServices {
public:
    WinPlatform() = default;
    ~WinPlatform() override;

    void setMessageWindow(HWND hwnd) noexcept { msg_hwnd_ = hwnd; }
    HWND ensureMessageWindow();
    void setTickCallback(std::function<void()> cb) { tick_cb_ = std::move(cb); }
    // 运行时调整主循环刷新间隔与 UIA 轮询间隔
    void setTickInterval(int ms);
    void setProviderTiming(int active_ms, int idle_ms);
    void setGate(std::function<bool()> enabled, std::function<int()> mode) {
        gate_enabled_ = std::move(enabled);
        gate_mode_ = std::move(mode);
    }
    // 由 WinMain 在收到 WM_TRAYICON / WM_HOTKEY 时转发
    void onTrayMessage(WPARAM wp, LPARAM lp);
    void onHotkey(int slot);
    void onTimer() { if (tick_cb_) tick_cb_(); }

    Platform id() const override { return Platform::Windows; }
    bool registerHotkey(HotkeyBinding binding, int slot) override;
    void unregisterHotkeys() override;
    bool initTray(const TrayCallbacks& cb) override;
    void showNotice(const std::wstring& msg) override;
    void logDiag(const std::wstring& line) override;
    void setClipboard(const std::wstring& text) override;
    bool isSystemDark() const override;
    std::unique_ptr<ICandidateProvider> createCandidateProvider() override;
    void startInputMonitor(std::function<void(wchar_t)> on_letter,
                           std::function<void()> on_backspace,
                           std::function<void()> on_clear) override;
    double secondsSinceLastInput() const override;
    bool imeComposing() const override { return ime_session_->candidate_open.load(); }
    void quit() override;

    ImeMonitor& monitor() noexcept { return monitor_; }
    bool sentinelSawCandidateWindow() const noexcept { return sentinel_seen_.load(); }

private:
    static void CALLBACK winEventProc(HWINEVENTHOOK hook, DWORD event, HWND hwnd,
                                      LONG idObject, LONG idChild, DWORD dwEventThread,
                                      DWORD dwmsEventTime);

    HWND msg_hwnd_ = nullptr;
    TrayCallbacks tray_cb_;
    std::function<bool()> gate_enabled_;
    std::function<int()> gate_mode_;
    std::function<void()> tick_cb_;
    ImeMonitor monitor_;
    HWINEVENTHOOK sentinel_hook_ = nullptr;
    std::atomic<bool> sentinel_seen_{false};
    int registered_slots_ = 0;
    std::atomic<bool> hotkey_ok_[2]{};
    std::shared_ptr<MsPinyinProvider::TimingConfig> timing_ =
        std::make_shared<MsPinyinProvider::TimingConfig>();
    std::shared_ptr<MsPinyinProvider::ImeSessionState> ime_session_ =
        std::make_shared<MsPinyinProvider::ImeSessionState>();
};

} // namespace wordlens::platform::win
