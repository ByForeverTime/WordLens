#pragma once

// 跨平台能力抽象：core / app 保持纯 C++17，可移植；
// 各操作系统只需实现本文件声明的接口（当前实现 src/platform/win/，macOS 预留 src/platform/mac/）。
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ime_adapter.hpp"
#include "types.hpp"

namespace wordlens::platform {

enum class Platform { Windows, macOS, Linux };
enum class ThemePreference { Light, Dark, FollowSystem };
enum class LayoutMode { SingleLine, DoubleLine };

// 平台无关键码，避免把 Win32 VK_ 常量泄漏到 core / app
enum class KeyCode : int {
    None = 0,
    F1 = 0x70, F2,  F3,  F4,  F5,  F6,  F7,  F8,  F9,  F10, F11, F12,
};

struct HotkeyBinding {
    KeyCode key = KeyCode::None;
    bool ctrl = false;
    bool alt = false;
    bool shift = false;
};

struct Palette {
    uint32_t bg = 0xFFFFFF;
    uint32_t bar = 0xF1F4F8;
    uint32_t border = 0xB9C3D0;
    uint32_t zh = 0x0B0E12;
    uint32_t en = 0x1E2732;
    uint32_t sub = 0x54606D;
    uint32_t accent = 0x0B5CC4;
    uint32_t sel = 0xE3EAF3;
};

struct UiSettings {
    ThemePreference theme = ThemePreference::FollowSystem; // 默认跟随系统
    LayoutMode layout = LayoutMode::SingleLine;
    int zh_font_pt = 15;       // 14 / 15 / 17
    double en_ratio = 0.9;     // 0.8 / 0.9 / 1.0 / 1.15
    int opacity = 100;         // 面板不透明度 50–100（50%=半透明，100%=不透明）
    bool click_to_copy = true; // 点击候选行复制释义
    bool auto_start = false;   // 开机自启动（Win: HKCU Run）
    bool enable_log = false;   // 诊断日志默认关闭
    std::wstring log_path;     // 空 = 默认 %LOCALAPPDATA%\WordLens\panel.log
    int log_level = 2;         // 0=Error 1=Warn 2=Info 3=Debug
    int log_max_kb = 512;      // 单文件超过此大小轮转为 .old

    HotkeyBinding toggle_key{KeyCode::F11, false, false, false};
    HotkeyBinding mode_key{KeyCode::F12, false, false, false};
    Mode initial_mode = Mode::Ime;

    // 用户单词本路径，空 = 默认 %LOCALAPPDATA%\WordLens\user_wordbook.tsv
    std::wstring wordbook_path;

    int panel_width = 440;
    int max_rows = 7;
    int gloss_limit = 3;       // 每行最多展示几条释义

    // 高级：刷新与读取节奏（毫秒）
    int tick_interval_ms = 80;     // 主循环刷新间隔
    int uia_poll_ms = 120;         // UIA 活跃输入时读取间隔
    int uia_idle_ms = 300;         // UIA 静止时读取间隔
    int empty_hold_ticks = 3;      // 连续多少次读空才确认候选结束
    int idle_clear_ms = 1500;      // 输入停止 / 选词完成后多久清空翻译（300–10000）

    int panel_x = -1;          // -1 表示由平台层默认放右上角
    int panel_y = -1;
};

// 主题解析（平台无关）：跟随系统时按 system_dark 选择暗色或浅色色板
Palette resolvePalette(ThemePreference pref, bool system_dark);
// 热键展示字符串，如 "Ctrl+Alt+F11"，供主面板底栏与设置窗口共用
std::wstring formatHotkey(const HotkeyBinding& b);

// 设置持久化（平台无关 INI，零第三方依赖）
bool loadSettings(const std::filesystem::path& path, UiSettings& out);
bool saveSettings(const std::filesystem::path& path, const UiSettings& s);

struct PanelCallbacks {
    std::function<void(size_t row_index)> on_copy_row;
    std::function<void()> on_hide;     // 顶栏 ×：仅隐藏面板，不退出程序
    std::function<void()> on_settings;
    std::function<void(int x, int y)> on_move;
};

class IOverlayView {
public:
    virtual ~IOverlayView() = default;
    virtual bool init(const PanelCallbacks& cb, const UiSettings& settings) = 0;
    virtual void show() = 0;
    virtual void hide() = 0;
    virtual bool visible() const = 0;
    virtual void setPos(int x, int y) = 0;
    // 只重绘内容变化；显示/隐藏不抢焦点
    virtual void render(const std::vector<DisplayRow>& rows, const std::wstring& composition,
                        Mode mode, const UiSettings& settings, bool system_dark) = 0;
};

struct TrayCallbacks {
    std::function<void()> on_toggle_enabled;
    std::function<void()> on_toggle_mode;
    std::function<void()> on_settings;
    std::function<void()> on_quit;      // 彻底退出程序（仅托盘右键提供）
};

class IPlatformServices {
public:
    virtual ~IPlatformServices() = default;
    virtual Platform id() const = 0;
    virtual bool registerHotkey(HotkeyBinding binding, int slot) = 0; // slot 0=开关, 1=模式
    virtual void unregisterHotkeys() = 0;
    virtual bool initTray(const TrayCallbacks& cb) = 0;
    virtual void showNotice(const std::wstring& msg) = 0;
    virtual void logDiag(const std::wstring& line) = 0;
    virtual void setClipboard(const std::wstring& text) = 0;
    virtual bool isSystemDark() const = 0;
    virtual std::unique_ptr<ICandidateProvider> createCandidateProvider() = 0;
    // 键盘字母流 + 候选窗极轻哨兵（具体由各平台实现；关闭态仅保留哨兵）
    virtual void startInputMonitor(std::function<void(wchar_t)> on_letter,
                                   std::function<void()> on_backspace,
                                   std::function<void()> on_clear) = 0;
    // 距最后一次键盘输入（或输入法选词结束）的秒数；无输入或平台不支持时返回较大值
    virtual double secondsSinceLastInput() const { return 1e9; }
    // 输入法候选窗是否仍在、用户尚未选完词；Win 端由 UIA 候选窗状态提供
    virtual bool imeComposing() const { return false; }
    virtual void quit() = 0;
};

} // namespace wordlens::platform
