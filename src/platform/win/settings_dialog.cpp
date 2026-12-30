#include "settings_dialog.hpp"

#include "app_icon.hpp"
#include "log/log.hpp"
#include "wordbook.hpp"

#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <initializer_list>

namespace wordlens::platform::win {
namespace {

const wchar_t* kClassName = L"WordLensSettingsWnd";

constexpr int kTab = 1000;
constexpr int kTheme = 1001, kLayout = 1002, kFont = 1003, kRatio = 1004;
constexpr int kInitialMode = 1005, kNumbers = 1006, kTransparent = 1007;
constexpr int kClickCopy = 1008;
constexpr int kToggleCtrl = 1009, kToggleAlt = 1010, kToggleShift = 1011, kToggleKey = 1012;
constexpr int kModeCtrl = 1013, kModeAlt = 1014, kModeShift = 1015, kModeKey = 1016;
constexpr int kPanelWidth = 1017, kMaxRows = 1018, kAutoStart = 1019;
constexpr int kLogEnable = 1020, kLogLevel = 1021, kLogPath = 1022;
constexpr int kLogBrowse = 1023, kLogMaxKb = 1024;
constexpr int kWordbookPath = 1025, kWordbookBrowse = 1026, kWordbookOpen = 1027;
constexpr int kTickMs = 1030, kUiaActiveMs = 1031, kUiaIdleMs = 1032;
constexpr int kEmptyHold = 1033, kGlossLimit = 1034, kIdleClearMs = 1035;
constexpr int kReset = 1040, kSave = 1041, kHint = 1099, kStatus = 1042;

HINSTANCE hinst() { return GetModuleHandleW(nullptr); }

// 与主面板 resolvePalette() 浅色主题保持一致
constexpr COLORREF kPanelBg = RGB(0xFF, 0xFF, 0xFF);
constexpr COLORREF kPanelBar = RGB(0xF1, 0xF4, 0xF8);
constexpr COLORREF kPanelBorder = RGB(0xB9, 0xC3, 0xD0);
constexpr COLORREF kPanelText = RGB(0x1E, 0x27, 0x32);
constexpr COLORREF kPanelSub = RGB(0x54, 0x60, 0x6D);
constexpr COLORREF kPanelAccent = RGB(0x0B, 0x5C, 0xC4);

HWND addLabel(HWND parent, const wchar_t* text, int x, int y, int w = 100, int h = 22) {
    return CreateWindowW(L"STATIC", text, WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP | SS_NOPREFIX,
                         x, y, w, h, parent, nullptr, hinst(), nullptr);
}

HWND addHint(HWND parent, const wchar_t* text, int x, int y, int w, int h) {
    return CreateWindowW(L"STATIC", text, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
                         x, y, w, h, parent,
                         reinterpret_cast<HMENU>(static_cast<INT_PTR>(kHint)), hinst(), nullptr);
}

HWND addGroup(HWND parent, const wchar_t* text, int x, int y, int w, int h) {
    return CreateWindowW(L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
                         x, y, w, h, parent, nullptr, hinst(), nullptr);
}

HWND addCombo(HWND parent, int id, int x, int y, int w,
              std::initializer_list<const wchar_t*> items) {
    HWND cb = CreateWindowW(L"COMBOBOX", nullptr,
                            WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                            x, y, w, 120, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                            hinst(), nullptr);
    for (const wchar_t* item : items) {
        SendMessageW(cb, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item));
    }
    return cb;
}

HWND addCheck(HWND parent, int id, const wchar_t* text, int x, int y, int w = 220) {
    return CreateWindowW(L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                         x, y, w, 22, parent,
                         reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hinst(), nullptr);
}

HWND addEdit(HWND parent, int id, int x, int y, int w) {
    // 高度 26px（与下拉框一致），否则在微软雅黑 13px 下 WS_BORDER 上边框会被裁掉
    return CreateWindowW(L"EDIT", nullptr,
                         WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                         x, y - 2, w, 26, parent,
                         reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hinst(), nullptr);
}

HWND addButton(HWND parent, int id, const wchar_t* text, int x, int y, int w, int h = 26) {
    return CreateWindowW(L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                         x, y, w, h, parent,
                         reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hinst(), nullptr);
}

void setCheck(HWND ctrl, bool on) {
    SendMessageW(ctrl, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
}

bool getCheck(HWND ctrl) {
    return SendMessageW(ctrl, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

void setText(HWND ctrl, const std::wstring& s) {
    SetWindowTextW(ctrl, s.c_str());
}

std::wstring getText(HWND ctrl) {
    wchar_t buf[1024] = {};
    GetWindowTextW(ctrl, buf, 1024);
    return buf;
}

int getInt(HWND ctrl, int def, int lo, int hi) {
    try {
        return std::clamp(std::stoi(getText(ctrl)), lo, hi);
    } catch (...) {
        return def;
    }
}

int parseOpacity(const std::wstring& s) {
    const std::wstring digits = s.find(L'%') == std::wstring::npos
                                    ? s : s.substr(0, s.find(L'%'));
    try {
        return std::clamp(std::stoi(digits), 50, 100);
    } catch (...) {
        return 100;
    }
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

SettingsDialog::SettingsDialog(platform::UiSettings& settings, std::filesystem::path data_dir,
                               std::function<void()> on_apply)
    : settings_(settings), data_dir_(std::move(data_dir)), on_apply_(std::move(on_apply)) {}

SettingsDialog::~SettingsDialog() {
    if (hwnd_) DestroyWindow(hwnd_);
    if (font_) DeleteObject(font_);
    if (bg_brush_) DeleteObject(bg_brush_);
}

LRESULT CALLBACK SettingsDialog::tabProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = reinterpret_cast<SettingsDialog*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_ERASEBKGND) {
        static HBRUSH bar = CreateSolidBrush(kPanelBar);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FillRect(reinterpret_cast<HDC>(wp), &rc, bar);
        return TRUE;
    }
    return self && self->tab_orig_proc_
               ? CallWindowProcW(self->tab_orig_proc_, hwnd, msg, wp, lp)
               : DefWindowProcW(hwnd, msg, wp, lp);
}

void SettingsDialog::addToTab(int tab, HWND ctrl) {
    if (tab >= 0 && tab < 3 && ctrl) tab_controls_[tab].push_back(ctrl);
}

void SettingsDialog::show(HWND owner) {
    if (hwnd_) {
        SetForegroundWindow(hwnd_);
        return;
    }
    INITCOMMONCONTROLSEX icex{};
    icex.dwSize = sizeof(icex);
    icex.dwICC = ICC_TAB_CLASSES; // 页签
    InitCommonControlsEx(&icex);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &SettingsDialog::wndProc;
    wc.hInstance = hinst();
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hIcon = loadAppIcon();
    wc.hIconSm = wc.hIcon;
    bg_brush_ = CreateSolidBrush(kPanelBg);
    wc.hbrBackground = bg_brush_;
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(0, kClassName, L"WordLens 设置",
                            WS_POPUP | WS_CAPTION | WS_SYSMENU,
                            CW_USEDEFAULT, 0, 600, 600, owner, nullptr,
                            wc.hInstance, this);
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

    // 与主面板统一字体（Microsoft YaHei UI）；控件坐标按 96 DPI 物理像素布局，
    // 故字体使用固定 13px 高度，避免高 DPI 下字号放大而控件尺寸不变导致裁切。
    font_ = CreateFontW(-13, 0, 0, 0, FW_NORMAL,
                        FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                        CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
                        L"Microsoft YaHei UI");
    SendMessageW(hwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);

    buildUi(owner);
    // 统一字体（Microsoft YaHei UI）
    EnumChildWindows(hwnd_, [](HWND c, LPARAM f) -> BOOL {
        SendMessageW(c, WM_SETFONT, static_cast<WPARAM>(f), TRUE);
        return TRUE;
    }, reinterpret_cast<LPARAM>(font_));
    loadControls();
    showTab(0);

    RECT rc{};
    GetWindowRect(owner, &rc);
    SetWindowPos(hwnd_, nullptr, std::max(0, static_cast<int>(rc.left) - 590), rc.top, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER);
    ShowWindow(hwnd_, SW_SHOW);
}

void SettingsDialog::buildUi(HWND owner) {
    tab_ = CreateWindowW(WC_TABCONTROLW, nullptr,
                         WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                         8, 8, 576, 496, hwnd_,
                         reinterpret_cast<HMENU>(static_cast<INT_PTR>(kTab)),
                         hinst(), nullptr);
    // 必须用 TCM_INSERTITEMW：工程未定义 UNICODE，TCM_INSERTITEM 会展开为 ANSI 版本，
    // 把 UTF-16 字符串当 ANSI 解析导致页签文字乱码。
    TCITEMW ti{};
    ti.mask = TCIF_TEXT;
    ti.pszText = const_cast<wchar_t*>(L"常规与快捷键");
    SendMessageW(tab_, TCM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&ti));
    ti.pszText = const_cast<wchar_t*>(L"日志与词库");
    SendMessageW(tab_, TCM_INSERTITEMW, 1, reinterpret_cast<LPARAM>(&ti));
    ti.pszText = const_cast<wchar_t*>(L"高级");
    SendMessageW(tab_, TCM_INSERTITEMW, 2, reinterpret_cast<LPARAM>(&ti));
    SetWindowLongPtrW(tab_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    tab_orig_proc_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
        tab_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&SettingsDialog::tabProc)));

    auto label = [&](int t, const wchar_t* text, int x, int y, int w = 100, int h = 22) {
        addToTab(t, addLabel(hwnd_, text, x, y, w, h));
    };
    auto hint = [&](int t, const wchar_t* text, int x, int y, int w, int h) {
        addToTab(t, addHint(hwnd_, text, x, y, w, h));
    };
    auto group = [&](int t, const wchar_t* text, int x, int y, int w, int h) {
        addToTab(t, addGroup(hwnd_, text, x, y, w, h));
    };

    // ===== Tab 0：常规与快捷键 =====
    group(0, L"外观", 24, 44, 260, 214);
    label(0, L"主题", 36, 72, 76);
    addToTab(0, combo_theme_ = addCombo(hwnd_, kTheme, 116, 70, 156,
                                        {L"跟随系统", L"浅色", L"暗色"}));
    label(0, L"布局", 36, 108, 76);
    addToTab(0, combo_layout_ = addCombo(hwnd_, kLayout, 116, 106, 156,
                                         {L"单行", L"双行"}));
    label(0, L"字号", 36, 144, 76);
    addToTab(0, combo_font_ = addCombo(hwnd_, kFont, 116, 142, 156,
                                       {L"紧凑 (14)", L"标准 (15)", L"放大 (17)"}));
    label(0, L"英文字号", 36, 180, 76);
    addToTab(0, combo_ratio_ = addCombo(hwnd_, kRatio, 116, 178, 156,
                                        {L"0.8×", L"0.9×", L"1.0×", L"1.15×"}));
    addToTab(0, chk_numbers_ = addCheck(hwnd_, kNumbers, L"显示候选编号", 36, 212));
    label(0, L"不透明度", 36, 236, 76);
    addToTab(0, combo_opacity_ = addCombo(hwnd_, kTransparent, 116, 234, 156, {}));

    group(0, L"全局热键（可加 Ctrl / Alt / Shift 修饰键）", 296, 44, 268, 214);
    label(0, L"总开关", 308, 74, 64);
    addToTab(0, chk_toggle_ctrl_ = addCheck(hwnd_, kToggleCtrl, L"Ctrl", 374, 74, 48));
    addToTab(0, chk_toggle_alt_ = addCheck(hwnd_, kToggleAlt, L"Alt", 424, 74, 42));
    addToTab(0, chk_toggle_shift_ = addCheck(hwnd_, kToggleShift, L"Shift", 468, 74, 52));
    addToTab(0, edit_toggle_ = addEdit(hwnd_, kToggleKey, 522, 72, 34));

    label(0, L"模式切换", 308, 116, 64);
    addToTab(0, chk_mode_ctrl_ = addCheck(hwnd_, kModeCtrl, L"Ctrl", 374, 116, 48));
    addToTab(0, chk_mode_alt_ = addCheck(hwnd_, kModeAlt, L"Alt", 424, 116, 42));
    addToTab(0, chk_mode_shift_ = addCheck(hwnd_, kModeShift, L"Shift", 468, 116, 52));
    addToTab(0, edit_mode_ = addEdit(hwnd_, kModeKey, 522, 114, 34));

    hint(0, L"支持 F1–F12 与 Ctrl/Alt/Shift 组合\r\n被占用时自动改用键盘钩子兜底",
         308, 158, 244, 52);

    group(0, L"面板与行为", 24, 270, 540, 214);
    label(0, L"默认模式", 36, 298, 80);
    addToTab(0, combo_initial_mode_ = addCombo(hwnd_, kInitialMode, 124, 296, 240,
                                               {L"模式一 · IME 候选翻译",
                                                L"模式二 · 英文前缀补全"}));
    label(0, L"面板宽度", 36, 334, 80);
    addToTab(0, edit_panel_width_ = addEdit(hwnd_, kPanelWidth, 124, 332, 80));
    label(0, L"px（320–700）", 212, 334, 140);
    label(0, L"最大行数", 36, 370, 80);
    addToTab(0, edit_max_rows_ = addEdit(hwnd_, kMaxRows, 124, 368, 80));
    label(0, L"行（3–10）", 212, 370, 140);
    addToTab(0, chk_click_copy_ = addCheck(hwnd_, kClickCopy, L"点击候选行复制释义", 36, 408, 240));
    addToTab(0, chk_auto_start_ = addCheck(hwnd_, kAutoStart, L"开机自启动", 300, 408, 200));
    label(0, L"顶栏 × 仅隐藏面板；彻底退出请右键右下角托盘图标。",
          36, 442, 500);

    // ===== Tab 1：日志与词库 =====
    group(1, L"诊断日志", 24, 44, 540, 188);
    addToTab(1, chk_log_ = addCheck(hwnd_, kLogEnable, L"启用诊断日志（默认关闭）", 36, 68, 260));
    label(1, L"日志级别", 36, 102, 80);
    addToTab(1, combo_log_level_ = addCombo(hwnd_, kLogLevel, 124, 100, 140,
                                            {L"Error", L"Warn", L"Info", L"Debug"}));
    label(1, L"日志路径", 36, 138, 80);
    addToTab(1, edit_log_path_ = addEdit(hwnd_, kLogPath, 124, 136, 312));
    addToTab(1, addButton(hwnd_, kLogBrowse, L"浏览…", 444, 135, 96));
    label(1, L"轮转上限", 36, 174, 80);
    addToTab(1, edit_log_max_kb_ = addEdit(hwnd_, kLogMaxKb, 124, 172, 80));
    label(1, L"KB（32–4096，超过后转为 .old）", 212, 174, 300);
    label(1, L"路径留空时使用 %LOCALAPPDATA%\\WordLens\\panel.log",
          36, 200, 500);

    group(1, L"用户单词本（最高优先级，命中即覆盖内置词典）", 24, 244, 540, 240);
    hint(1, L"UTF-8 TSV：方向<Tab>词语<Tab>释义[Tab 备注]\r\n"
            L"方向 zh2en / en2zh；# 开头为注释，文件内附示例",
         36, 270, 508, 48);
    label(1, L"单词本路径", 36, 320, 80);
    addToTab(1, edit_wordbook_path_ = addEdit(hwnd_, kWordbookPath, 124, 318, 312));
    addToTab(1, addButton(hwnd_, kWordbookBrowse, L"浏览…", 444, 317, 96));
    addToTab(1, addButton(hwnd_, kWordbookOpen, L"打开 / 创建单词本", 124, 356, 180, 28));
    hint(1, L"留空使用默认 %LOCALAPPDATA%\\WordLens\\user_wordbook.tsv\r\n"
            L"不存在时自动创建空模板；保存设置后立即生效",
         36, 396, 508, 48);

    // ===== Tab 2：高级 =====
    group(2, L"刷新与读取节奏（调整后立即生效）", 24, 44, 540, 264);
    label(2, L"主循环刷新间隔", 36, 74, 130);
    addToTab(2, edit_tick_ms_ = addEdit(hwnd_, kTickMs, 174, 72, 80));
    label(2, L"ms（80，30–500；小=跟手，大=省 CPU）", 262, 74, 290);

    label(2, L"UIA 活跃轮询", 36, 114, 130);
    addToTab(2, edit_uia_active_ms_ = addEdit(hwnd_, kUiaActiveMs, 174, 112, 80));
    label(2, L"ms（120，50–1000；打字时读候选）", 262, 114, 290);

    label(2, L"UIA 静止轮询", 36, 154, 130);
    addToTab(2, edit_uia_idle_ms_ = addEdit(hwnd_, kUiaIdleMs, 174, 152, 80));
    label(2, L"ms（300，100–2000；停手后跟踪）", 262, 154, 290);

    label(2, L"空候选确认次数", 36, 194, 130);
    addToTab(2, edit_empty_hold_ = addEdit(hwnd_, kEmptyHold, 174, 192, 80));
    label(2, L"次（3，1–10；连续读空才清屏）", 262, 194, 290);

    label(2, L"每行释义条数", 36, 234, 130);
    addToTab(2, edit_gloss_limit_ = addEdit(hwnd_, kGlossLimit, 174, 232, 80));
    label(2, L"条（3，1–6；单条候选释义上限）", 262, 234, 290);

    label(2, L"输入结束清屏延迟", 36, 274, 130);
    addToTab(2, edit_idle_clear_ms_ = addEdit(hwnd_, kIdleClearMs, 174, 272, 80));
    label(2, L"ms（1500，300–10000；输入结束后清空翻译）", 262, 274, 290);

    group(2, L"说明", 24, 320, 540, 164);
    hint(2, L"• 主循环刷新决定查词与渲染频率；UIA 轮询决定读取候选的频率。\r\n"
            L"• 若机器性能有限或输入法较卡顿，可适当调大这些间隔。\r\n"
            L"• 空候选确认次数越大，候选窗重建越不容易导致面板闪动。\r\n"
            L"• 输入结束清屏延迟：距最后一次按键超过该时间即清空翻译。\r\n"
            L"• 所有修改保存在 %LOCALAPPDATA%\\WordLens\\settings.json。",
         36, 344, 508, 132);

    addButton(hwnd_, kReset, L"恢复默认", 380, 518, 100, 28);
    HWND save_btn = addButton(hwnd_, kSave, L"保存", 490, 518, 90, 28);
    SendMessageW(save_btn, BM_SETSTYLE, BS_DEFPUSHBUTTON, TRUE);
    status_ = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP,
                            24, 524, 300, 22, hwnd_,
                            reinterpret_cast<HMENU>(static_cast<INT_PTR>(kStatus)),
                            hinst(), nullptr);
    (void)owner;
}

void SettingsDialog::loadControls() {
    SendMessageW(combo_theme_, CB_SETCURSEL,
                 settings_.theme == ThemePreference::FollowSystem ? 0
                 : settings_.theme == ThemePreference::Light ? 1 : 2, 0);
    SendMessageW(combo_layout_, CB_SETCURSEL,
                 settings_.layout == LayoutMode::SingleLine ? 0 : 1, 0);
    const int fi = settings_.zh_font_pt <= 14 ? 0 : settings_.zh_font_pt >= 17 ? 2 : 1;
    SendMessageW(combo_font_, CB_SETCURSEL, fi, 0);
    const int ri = settings_.en_ratio <= 0.85 ? 0 : settings_.en_ratio <= 0.95 ? 1
                 : settings_.en_ratio <= 1.05 ? 2 : 3;
    SendMessageW(combo_ratio_, CB_SETCURSEL, ri, 0);
    SendMessageW(combo_initial_mode_, CB_SETCURSEL,
                 settings_.initial_mode == Mode::Prefix ? 1 : 0, 0);
    setCheck(chk_numbers_, settings_.show_numbers);
    SendMessageW(combo_opacity_, CB_RESETCONTENT, 0, 0);
    for (int v = 50; v <= 100; v += 5) {
        const std::wstring item = std::to_wstring(v) + L"%";
        SendMessageW(combo_opacity_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
    }
    const int op = std::clamp(settings_.opacity, 50, 100);
    int op_idx = (op - 50) / 5;
    if (op % 5 != 0) {
        // 兼容旧版滑块保存的非 5 的倍数（例如 73%）
        while (op_idx < 11 && 50 + op_idx * 5 < op) ++op_idx;
        const std::wstring custom = std::to_wstring(op) + L"%";
        SendMessageW(combo_opacity_, CB_INSERTSTRING, op_idx,
                     reinterpret_cast<LPARAM>(custom.c_str()));
    }
    SendMessageW(combo_opacity_, CB_SETCURSEL, op_idx, 0);
    setCheck(chk_click_copy_, settings_.click_to_copy);
    setCheck(chk_auto_start_, settings_.auto_start);

    setCheck(chk_toggle_ctrl_, settings_.toggle_key.ctrl);
    setCheck(chk_toggle_alt_, settings_.toggle_key.alt);
    setCheck(chk_toggle_shift_, settings_.toggle_key.shift);
    setText(edit_toggle_, keyToString(settings_.toggle_key.key));
    setCheck(chk_mode_ctrl_, settings_.mode_key.ctrl);
    setCheck(chk_mode_alt_, settings_.mode_key.alt);
    setCheck(chk_mode_shift_, settings_.mode_key.shift);
    setText(edit_mode_, keyToString(settings_.mode_key.key));

    setText(edit_panel_width_, std::to_wstring(settings_.panel_width));
    setText(edit_max_rows_, std::to_wstring(settings_.max_rows));

    setCheck(chk_log_, settings_.enable_log);
    SendMessageW(combo_log_level_, CB_SETCURSEL,
                 std::clamp(settings_.log_level, 0, 3), 0);
    setText(edit_log_path_, settings_.log_path);
    setText(edit_log_max_kb_, std::to_wstring(settings_.log_max_kb));
    setText(edit_wordbook_path_, settings_.wordbook_path);

    setText(edit_tick_ms_, std::to_wstring(settings_.tick_interval_ms));
    setText(edit_uia_active_ms_, std::to_wstring(settings_.uia_poll_ms));
    setText(edit_uia_idle_ms_, std::to_wstring(settings_.uia_idle_ms));
    setText(edit_empty_hold_, std::to_wstring(settings_.empty_hold_ticks));
    setText(edit_gloss_limit_, std::to_wstring(settings_.gloss_limit));
    setText(edit_idle_clear_ms_, std::to_wstring(settings_.idle_clear_ms));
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
    settings_.initial_mode = SendMessageW(combo_initial_mode_, CB_GETCURSEL, 0, 0) == 1
                           ? Mode::Prefix : Mode::Ime;

    settings_.show_numbers = getCheck(chk_numbers_);
    settings_.opacity = parseOpacity(getText(combo_opacity_));
    settings_.click_to_copy = getCheck(chk_click_copy_);
    settings_.auto_start = getCheck(chk_auto_start_);

    settings_.toggle_key.ctrl = getCheck(chk_toggle_ctrl_);
    settings_.toggle_key.alt = getCheck(chk_toggle_alt_);
    settings_.toggle_key.shift = getCheck(chk_toggle_shift_);
    const KeyCode tk = parseKeyName(getText(edit_toggle_));
    if (tk != KeyCode::None) settings_.toggle_key.key = tk;
    settings_.mode_key.ctrl = getCheck(chk_mode_ctrl_);
    settings_.mode_key.alt = getCheck(chk_mode_alt_);
    settings_.mode_key.shift = getCheck(chk_mode_shift_);
    const KeyCode mk = parseKeyName(getText(edit_mode_));
    if (mk != KeyCode::None) settings_.mode_key.key = mk;

    settings_.panel_width = getInt(edit_panel_width_, settings_.panel_width, 320, 700);
    settings_.max_rows = getInt(edit_max_rows_, settings_.max_rows, 3, 10);

    settings_.enable_log = getCheck(chk_log_);
    settings_.log_level = static_cast<int>(SendMessageW(combo_log_level_, CB_GETCURSEL, 0, 0));
    settings_.log_path = getText(edit_log_path_);
    settings_.log_max_kb = getInt(edit_log_max_kb_, settings_.log_max_kb, 32, 4096);
    settings_.wordbook_path = getText(edit_wordbook_path_);

    settings_.tick_interval_ms = getInt(edit_tick_ms_, settings_.tick_interval_ms, 30, 500);
    settings_.uia_poll_ms = getInt(edit_uia_active_ms_, settings_.uia_poll_ms, 50, 1000);
    settings_.uia_idle_ms = getInt(edit_uia_idle_ms_, settings_.uia_idle_ms, 100, 2000);
    settings_.empty_hold_ticks = getInt(edit_empty_hold_, settings_.empty_hold_ticks, 1, 10);
    settings_.gloss_limit = getInt(edit_gloss_limit_, settings_.gloss_limit, 1, 6);
    settings_.idle_clear_ms = getInt(edit_idle_clear_ms_, settings_.idle_clear_ms, 300, 10000);

    if (on_apply_) on_apply_();
}

void SettingsDialog::showTab(int index) {
    for (int t = 0; t < 3; ++t) {
        for (HWND ctrl : tab_controls_[t]) ShowWindow(ctrl, t == index ? SW_SHOW : SW_HIDE);
    }
}

void SettingsDialog::browsePath(HWND edit) {
    wchar_t path[MAX_PATH] = {};
    wcscpy_s(path, getText(edit).c_str());
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFilter = L"所有文件 (*.*)\0*.*\0";
    ofn.nFilterIndex = 1;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_DONTADDTORECENT | OFN_HIDEREADONLY;
    if (GetSaveFileNameW(&ofn)) setText(edit, path);
}

void SettingsDialog::openWordbook() {
    std::filesystem::path p = getText(edit_wordbook_path_);
    if (p.empty()) p = data_dir_ / "user_wordbook.tsv";
    if (!wordlens::UserWordbook::ensureFile(p)) {
        MessageBoxW(hwnd_, L"无法创建用户单词本，请检查路径权限。", L"WordLens", MB_OK | MB_ICONERROR);
        return;
    }
    std::wstring cmd = L"\"" + p.wstring() + L"\"";
    const HINSTANCE r = ShellExecuteW(hwnd_, L"open", L"notepad.exe", cmd.c_str(),
                                      nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(r) <= 32) {
        MessageBoxW(hwnd_, L"无法打开记事本编辑单词本。", L"WordLens", MB_OK | MB_ICONERROR);
    }
}

void SettingsDialog::resetDefaults() {
    const int px = settings_.panel_x, py = settings_.panel_y;
    settings_ = platform::UiSettings{};
    settings_.panel_x = px;
    settings_.panel_y = py;
    loadControls();
}

LRESULT CALLBACK SettingsDialog::wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = reinterpret_cast<SettingsDialog*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        // 必须交给 DefWindowProcW 处理，否则 CreateWindowExW 传入的窗口标题不会生效
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    if (self && (msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLORBTN)) {
        HDC dc = reinterpret_cast<HDC>(wp);
        SetBkMode(dc, TRANSPARENT);
        const HWND ctrl = reinterpret_cast<HWND>(lp);
        const int id = GetDlgCtrlID(ctrl);
        SetTextColor(dc, id == kStatus ? kPanelAccent
                       : id == kHint ? kPanelSub
                       : ((GetWindowLongPtrW(ctrl, GWL_STYLE) & BS_GROUPBOX) && id == 0)
                             ? kPanelAccent : kPanelText);
        return reinterpret_cast<LRESULT>(GetStockObject(NULL_BRUSH));
    }
    if (msg == WM_ERASEBKGND && self) {
        HDC dc = reinterpret_cast<HDC>(wp);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FillRect(dc, &rc, self->bg_brush_);
        // 顶部 3px 强调线，与主面板强调色一致
        RECT accent{0, 0, rc.right, 3};
        HBRUSH ab = CreateSolidBrush(kPanelAccent);
        FillRect(dc, &accent, ab);
        DeleteObject(ab);
        return TRUE;
    }
    if (msg == WM_NOTIFY && self) {
        auto* nm = reinterpret_cast<NMHDR*>(lp);
        if (nm && nm->idFrom == kTab && nm->code == TCN_SELCHANGE) {
            self->showTab(static_cast<int>(SendMessageW(self->tab_, TCM_GETCURSEL, 0, 0)));
            return 0;
        }
    }
    if (msg == WM_COMMAND && self) {
        const int id = LOWORD(wp);
        switch (id) {
            case kSave:
                self->apply();
                SetWindowTextW(self->status_, L"设置已保存并立即生效");
                return 0;
            case kReset:
                self->resetDefaults();
                SetWindowTextW(self->status_, L"");
                return 0;
            case kLogBrowse:
                self->browsePath(self->edit_log_path_);
                return 0;
            case kWordbookBrowse:
                self->browsePath(self->edit_wordbook_path_);
                return 0;
            case kWordbookOpen:
                self->openWordbook();
                return 0;
            default: break;
        }
    }
    if (msg == WM_CLOSE || msg == WM_DESTROY) {
        if (self) {
            if (self->tab_ && self->tab_orig_proc_) {
                SetWindowLongPtrW(self->tab_, GWLP_WNDPROC,
                                  reinterpret_cast<LONG_PTR>(self->tab_orig_proc_));
            }
            for (int t = 0; t < 3; ++t) self->tab_controls_[t].clear();
            self->hwnd_ = nullptr;
            self->tab_ = nullptr;
            self->tab_orig_proc_ = nullptr;
        }
        if (msg == WM_CLOSE) DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace wordlens::platform::win
