#include "settings_dialog.hpp"

#include "app_icon.hpp"
#include "log/log.hpp"

#include <algorithm>
#include <cctype>

namespace wordlens::platform::win {
namespace {

const wchar_t* kClassName = L"WordLensSettingsWnd";
constexpr int kTheme = 1001, kLayout = 1002, kFont = 1003, kRatio = 1004;
constexpr int kNumbers = 1005, kTransparent = 1006, kToggle = 1007, kMode = 1008, kSave = 1009;
constexpr int kLog = 1010;

void addLabel(HWND parent, const wchar_t* text, int x, int y, int w = 100) {
    CreateWindowW(L"STATIC", text, WS_CHILD | WS_VISIBLE, x, y, w, 22,
                  parent, nullptr, GetModuleHandleW(nullptr), nullptr);
}

HWND addCombo(HWND parent, int id, int x, int y, int w, const wchar_t* items[], int count) {
    HWND cb = CreateWindowW(L"COMBOBOX", nullptr,
                            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                            x, y, w, 120, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                            GetModuleHandleW(nullptr), nullptr);
    for (int i = 0; i < count; ++i) {
        SendMessageW(cb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(items[i]));
    }
    return cb;
}

KeyCode parseKeyName(const std::wstring& s) {
    std::wstring t;
    for (wchar_t c : s) {
        if (c >= L'A' && c <= L'Z') c += L'a' - L'A';
        if (!std::isspace(c)) t.push_back(c);
    }
    if (t.size() == 2 && t[0] == L'f' && t[1] >= L'1' && t[1] <= L'9') {
        return static_cast<KeyCode>(0x70 + (t[1] - L'1'));
    }
    if (t == L"f10") return KeyCode::F10;
    if (t == L"f11") return KeyCode::F11;
    if (t == L"f12") return KeyCode::F12;
    return KeyCode::None;
}

std::wstring keyToString(KeyCode k) {
    const int v = static_cast<int>(k);
    if (v >= 0x70 && v <= 0x7B) return L"F" + std::to_wstring(v - 0x70 + 1);
    return L"F11";
}

} // namespace

SettingsDialog::SettingsDialog(platform::UiSettings& settings, std::function<void()> on_apply)
    : settings_(settings), on_apply_(std::move(on_apply)) {}

SettingsDialog::~SettingsDialog() {
    if (hwnd_) DestroyWindow(hwnd_);
}

void SettingsDialog::show(HWND owner) {
    if (hwnd_) {
        SetForegroundWindow(hwnd_);
        return;
    }
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &SettingsDialog::wndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hIcon = loadAppIcon();
    wc.hIconSm = wc.hIcon;
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, kClassName, L"WordLens 设置",
                            WS_POPUP | WS_CAPTION | WS_SYSMENU,
                            CW_USEDEFAULT, 0, 350, 400, owner, nullptr,
                            wc.hInstance, this);
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

    const int x = 16, cx = 120;
    addLabel(hwnd_, L"主题", x, 20);
    const wchar_t* themes[] = {L"跟随系统", L"浅色", L"暗色"};
    combo_theme_ = addCombo(hwnd_, kTheme, cx, 18, 200, themes, 3);
    SendMessageW(combo_theme_, CB_SETCURSEL,
                 settings_.theme == ThemePreference::FollowSystem ? 0
                 : settings_.theme == ThemePreference::Light ? 1 : 2, 0);

    addLabel(hwnd_, L"布局", x, 60);
    const wchar_t* layouts[] = {L"单行", L"双行"};
    combo_layout_ = addCombo(hwnd_, kLayout, cx, 58, 200, layouts, 2);
    SendMessageW(combo_layout_, CB_SETCURSEL,
                 settings_.layout == LayoutMode::SingleLine ? 0 : 1, 0);

    addLabel(hwnd_, L"字号", x, 100);
    const wchar_t* fonts[] = {L"紧凑 (14)", L"标准 (15)", L"放大 (17)"};
    combo_font_ = addCombo(hwnd_, kFont, cx, 98, 200, fonts, 3);
    SendMessageW(combo_font_, CB_SETCURSEL,
                 settings_.zh_font_pt == 14 ? 0 : settings_.zh_font_pt == 17 ? 2 : 1, 0);

    addLabel(hwnd_, L"英文字号", x, 140);
    const wchar_t* ratios[] = {L"0.8×", L"0.9×", L"1.0×", L"1.15×"};
    combo_ratio_ = addCombo(hwnd_, kRatio, cx, 138, 200, ratios, 4);
    const int ri = settings_.en_ratio <= 0.85 ? 0 : settings_.en_ratio <= 0.95 ? 1
                : settings_.en_ratio <= 1.05 ? 2 : 3;
    SendMessageW(combo_ratio_, CB_SETCURSEL, ri, 0);

    chk_numbers_ = CreateWindowW(L"BUTTON", L"显示候选编号",
                                 WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                                 x, 180, 260, 22, hwnd_,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(kNumbers)),
                                 GetModuleHandleW(nullptr), nullptr);
    SendMessageW(chk_numbers_, BM_SETCHECK, settings_.show_numbers ? BST_CHECKED : BST_UNCHECKED, 0);

    chk_transparent_ = CreateWindowW(L"BUTTON", L"半透明面板",
                                     WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                                     x, 208, 260, 22, hwnd_,
                                     reinterpret_cast<HMENU>(static_cast<INT_PTR>(kTransparent)),
                                     GetModuleHandleW(nullptr), nullptr);
    SendMessageW(chk_transparent_, BM_SETCHECK, settings_.transparent ? BST_CHECKED : BST_UNCHECKED, 0);

    chk_log_ = CreateWindowW(L"BUTTON", L"启用诊断日志（默认关闭）",
                             WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                             x, 236, 260, 22, hwnd_,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(kLog)),
                             GetModuleHandleW(nullptr), nullptr);
    SendMessageW(chk_log_, BM_SETCHECK, settings_.enable_log ? BST_CHECKED : BST_UNCHECKED, 0);

    addLabel(hwnd_, L"开关热键", x, 272, 80);
    edit_toggle_ = CreateWindowW(L"EDIT", keyToString(settings_.toggle_key.key).c_str(),
                                 WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                                 110, 270, 90, 22, hwnd_,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(kToggle)),
                                 GetModuleHandleW(nullptr), nullptr);
    addLabel(hwnd_, L"模式热键", 210, 272, 80);
    edit_mode_ = CreateWindowW(L"EDIT", keyToString(settings_.mode_key.key).c_str(),
                               WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                               300, 270, 34, 22, hwnd_,
                               reinterpret_cast<HMENU>(static_cast<INT_PTR>(kMode)),
                               GetModuleHandleW(nullptr), nullptr);

    CreateWindowW(L"BUTTON", L"保存并关闭", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                  110, 330, 130, 28, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kSave)),
                  GetModuleHandleW(nullptr), nullptr);

    RECT rc{};
    GetWindowRect(owner, &rc);
    SetWindowPos(hwnd_, nullptr, std::max(0, static_cast<int>(rc.left) - 360), rc.top, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER);
    ShowWindow(hwnd_, SW_SHOW);
}

void SettingsDialog::apply() {
    const int ti = static_cast<int>(SendMessageW(combo_theme_, CB_GETCURSEL, 0, 0));
    settings_.theme = ti == 1 ? ThemePreference::Light
                    : ti == 2 ? ThemePreference::Dark : ThemePreference::FollowSystem;
    settings_.layout = SendMessageW(combo_layout_, CB_GETCURSEL, 0, 0) == 1
                     ? LayoutMode::DoubleLine : LayoutMode::SingleLine;
    const int fi = static_cast<int>(SendMessageW(combo_font_, CB_GETCURSEL, 0, 0));
    settings_.zh_font_pt = fi == 0 ? 14 : fi == 2 ? 17 : 15;
    const int ri = static_cast<int>(SendMessageW(combo_ratio_, CB_GETCURSEL, 0, 0));
    settings_.en_ratio = ri == 0 ? 0.8 : ri == 1 ? 0.9 : ri == 2 ? 1.0 : 1.15;
    settings_.show_numbers = SendMessageW(chk_numbers_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    settings_.transparent = SendMessageW(chk_transparent_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    settings_.enable_log = SendMessageW(chk_log_, BM_GETCHECK, 0, 0) == BST_CHECKED;
    wordlens::base::Logger::instance().setEnabled(settings_.enable_log);

    wchar_t buf[32] = {};
    GetWindowTextW(edit_toggle_, buf, 32);
    const KeyCode tk = parseKeyName(buf);
    if (tk != KeyCode::None) settings_.toggle_key.key = tk;
    GetWindowTextW(edit_mode_, buf, 32);
    const KeyCode mk = parseKeyName(buf);
    if (mk != KeyCode::None) settings_.mode_key.key = mk;

    if (on_apply_) on_apply_();
}

LRESULT CALLBACK SettingsDialog::wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = reinterpret_cast<SettingsDialog*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    if (msg == WM_COMMAND && LOWORD(wp) == kSave && self) {
        self->apply();
        DestroyWindow(hwnd);
        return 0;
    }
    if (msg == WM_CLOSE || msg == WM_DESTROY) {
        if (self) self->hwnd_ = nullptr;
        if (msg == WM_CLOSE) DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace wordlens::platform::win
