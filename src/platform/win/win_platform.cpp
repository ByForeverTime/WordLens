#include "win_platform.hpp"

#include "app_icon.hpp"
#include "log/log.hpp"
#include "ms_pinyin_provider.hpp"

#include <shellapi.h>

#include <algorithm>
#include <cstring>

namespace wordlens::platform::win {
namespace {

WinPlatform* g_platform_instance = nullptr;

constexpr UINT kTrayMsg = WM_USER + 1;
constexpr UINT kTrayId = 1;
constexpr int kMenuShow = 1;
constexpr int kMenuMode = 2;
constexpr int kMenuSettings = 3;
constexpr int kMenuQuit = 4;
const wchar_t* kTrayClass = L"WordLensMsgWnd";

UINT modifiersOf(const HotkeyBinding& b) {
    UINT m = 0;
    if (b.ctrl) m |= MOD_CONTROL;
    if (b.alt) m |= MOD_ALT;
    if (b.shift) m |= MOD_SHIFT;
    return m;
}

LRESULT CALLBACK msgWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = reinterpret_cast<WinPlatform*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    if (msg == kTrayMsg) {
        self->onTrayMessage(wp, lp);
        return 0;
    }
    if (msg == WM_HOTKEY) {
        self->onHotkey(static_cast<int>(wp));
        return 0;
    }
    if (msg == WM_TIMER && wp == 1) {
        self->onTimer();
        return 0;
    }
    if (msg == WM_DESTROY) {
        WL_LOG_INFO(L"[exit] WM_DESTROY on message window");
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

WinPlatform::~WinPlatform() {
    if (g_platform_instance == this) g_platform_instance = nullptr;
    unregisterHotkeys();
    monitor_.stop();
    if (sentinel_hook_) UnhookWinEvent(sentinel_hook_);
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = msg_hwnd_;
    nid.uID = kTrayId;
    Shell_NotifyIconW(NIM_DELETE, &nid);
}

bool WinPlatform::registerHotkey(HotkeyBinding binding, int slot) {
    bool ok = false;
    if (msg_hwnd_ && binding.key != KeyCode::None && slot >= 0 && slot < 2) {
        const UINT vk = static_cast<UINT>(binding.key);
        const UINT mods = modifiersOf(binding);
        ok = RegisterHotKey(msg_hwnd_, slot, mods, vk) != FALSE;
        if (!ok) {
            WL_LOG_WARN(L"[hotkey] register failed slot=%d vk=0x%02x mods=0x%x err=%lu (fallback via keyboard hook)",
                        slot, vk, mods, GetLastError());
        }
    }
    if (slot >= 0 && slot < 2) hotkey_ok_[slot].store(ok);
    if (ok) registered_slots_ |= (1 << slot);
    WL_LOG_INFO(L"[hotkey] register slot=%d ok=%d", slot, ok ? 1 : 0);
    return ok;
}

void WinPlatform::unregisterHotkeys() {
    if (!msg_hwnd_) return;
    for (int slot = 0; slot < 2; ++slot) {
        if (registered_slots_ & (1 << slot)) UnregisterHotKey(msg_hwnd_, slot);
        hotkey_ok_[slot].store(false);
    }
    registered_slots_ = 0;
}

HWND WinPlatform::ensureMessageWindow() {
    if (msg_hwnd_) return msg_hwnd_;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &msgWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kTrayClass;
    wc.hIcon = loadAppIcon();
    wc.hIconSm = wc.hIcon;
    RegisterClassExW(&wc);
    msg_hwnd_ = CreateWindowExW(0, kTrayClass, L"WordLens", 0,
                                CW_USEDEFAULT, 0, 0, 0, nullptr, nullptr,
                                wc.hInstance, this);
    SetWindowLongPtrW(msg_hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    return msg_hwnd_;
}

bool WinPlatform::initTray(const TrayCallbacks& cb) {
    tray_cb_ = cb;
    ensureMessageWindow();
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = msg_hwnd_;
    nid.uID = kTrayId;
    nid.uCallbackMessage = kTrayMsg;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.hIcon = loadAppIcon();
    wcscpy_s(nid.szTip, L"WordLens · 候选词双语辅助");
    return Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
}

void WinPlatform::onTrayMessage(WPARAM wp, LPARAM lp) {
    (void)wp;
    if (lp != WM_RBUTTONUP && lp != WM_CONTEXTMENU) return;
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, kMenuShow, L"显示 / 隐藏面板 (F11)");
    AppendMenuW(menu, MF_STRING, kMenuMode, L"切换模式 (F12)");
    AppendMenuW(menu, MF_STRING, kMenuSettings, L"设置…");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuQuit, L"彻底退出");
    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(msg_hwnd_);
    const UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY,
                                    pt.x, pt.y, 0, msg_hwnd_, nullptr);
    DestroyMenu(menu);
    WL_LOG_INFO(L"[tray] menu cmd=%u", cmd);
    switch (cmd) {
        case kMenuShow: if (tray_cb_.on_toggle_enabled) tray_cb_.on_toggle_enabled(); break;
        case kMenuMode: if (tray_cb_.on_toggle_mode) tray_cb_.on_toggle_mode(); break;
        case kMenuSettings: if (tray_cb_.on_settings) tray_cb_.on_settings(); break;
        case kMenuQuit: if (tray_cb_.on_quit) tray_cb_.on_quit(); break;
        default: break;
    }
}

void WinPlatform::onHotkey(int slot) {
    WL_LOG_INFO(L"[hotkey] slot=%d", slot);
    if (slot == 0 && tray_cb_.on_toggle_enabled) tray_cb_.on_toggle_enabled();
    else if (slot == 1 && tray_cb_.on_toggle_mode) tray_cb_.on_toggle_mode();
}

void WinPlatform::logDiag(const std::wstring& line) {
    WL_LOG_INFO(L"%s", line.c_str());
}

void WinPlatform::showNotice(const std::wstring& msg) {
    if (!msg_hwnd_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = msg_hwnd_;
    nid.uID = kTrayId;
    nid.uFlags = NIF_INFO;
    wcscpy_s(nid.szInfoTitle, L"WordLens");
    wcsncpy_s(nid.szInfo, msg.c_str(), _TRUNCATE);
    nid.dwInfoFlags = NIIF_INFO;
    nid.uTimeout = 5000;
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void WinPlatform::setClipboard(const std::wstring& text) {
    if (!OpenClipboard(nullptr)) return;
    EmptyClipboard();
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (h) {
        if (auto* p = static_cast<wchar_t*>(GlobalLock(h))) {
            memcpy(p, text.c_str(), bytes);
            GlobalUnlock(h);
            SetClipboardData(CF_UNICODETEXT, h);
        } else {
            GlobalFree(h);
        }
    }
    CloseClipboard();
}

bool WinPlatform::isSystemDark() const {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                      0, KEY_READ, &key) != ERROR_SUCCESS) return false;
    DWORD value = 1;
    DWORD size = sizeof(value);
    const LONG hr = RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, nullptr,
                                     reinterpret_cast<LPBYTE>(&value), &size);
    RegCloseKey(key);
    return hr == ERROR_SUCCESS && value == 0;
}

void WinPlatform::setTickInterval(int ms) {
    if (msg_hwnd_) SetTimer(msg_hwnd_, 1, static_cast<UINT>(std::max(30, ms)), nullptr);
}

void WinPlatform::setProviderTiming(int active_ms, int idle_ms) {
    timing_->active_ms.store(std::max(30, active_ms));
    timing_->idle_ms.store(std::max(30, idle_ms));
}

std::unique_ptr<ICandidateProvider> WinPlatform::createCandidateProvider() {
    return std::make_unique<MsPinyinProvider>(
        monitor_, [this](const std::wstring& msg) { logDiag(msg); },
        timing_, ime_session_);
}

double WinPlatform::secondsSinceLastInput() const {
    const double since_key = monitor_.secondsSinceLastKey();
    const unsigned long long closed_ms = ime_session_->last_close_ms.load();
    if (!closed_ms) return since_key;
    const double since_close = static_cast<double>(GetTickCount64() - closed_ms) / 1000.0;
    // 选词完成可能比最后一次按键晚（如鼠标点选、候选窗延迟消失），
    // 以较近的事件为准，让清屏延迟从「真正结束」开始计时。
    return std::min(since_key, since_close);
}

void WinPlatform::startInputMonitor(std::function<void(wchar_t)> on_letter,
                                    std::function<void()> on_backspace,
                                    std::function<void()> on_clear) {
    monitor_.setHotkeyFallback(
        [this](int slot) {
            WL_LOG_INFO(L"[hotkey] fallback slot=%d", slot);
            // 只向主线程投递消息，绝不在 WH_KEYBOARD_LL 回调里做窗口/托盘操作
            if (msg_hwnd_) PostMessageW(msg_hwnd_, WM_HOTKEY, static_cast<WPARAM>(slot), 0);
        },
        [this](int slot) {
            return slot >= 0 && slot < 2 && !hotkey_ok_[slot].load();
        });
    monitor_.start(gate_enabled_, gate_mode_,
                   std::move(on_letter), std::move(on_backspace), std::move(on_clear));
    g_platform_instance = this;
    // 极轻哨兵：仅判断是否有候选窗相关事件，不缓存任何文字
    sentinel_hook_ = SetWinEventHook(
        EVENT_OBJECT_SHOW, EVENT_OBJECT_HIDE, nullptr, &WinPlatform::winEventProc,
        0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
}

void CALLBACK WinPlatform::winEventProc(HWINEVENTHOOK, DWORD, HWND hwnd,
                                        LONG, LONG, DWORD, DWORD) {
    if (!hwnd || !g_platform_instance) return;
    wchar_t cls[128] = {};
    GetClassNameW(hwnd, cls, 128);
    if (wcsstr(cls, L"Windows.UI.Core.CoreWindow") || wcsstr(cls, L"IME")) {
        RECT rc{};
        GetWindowRect(hwnd, &rc);
        if ((rc.right - rc.left) < 1200 && (rc.bottom - rc.top) < 200 && IsWindowVisible(hwnd)) {
            g_platform_instance->sentinel_seen_.store(true);
        }
    }
}

void WinPlatform::quit() {
    if (msg_hwnd_) PostMessageW(msg_hwnd_, WM_DESTROY, 0, 0);
    else PostQuitMessage(0);
}

} // namespace wordlens::platform::win
