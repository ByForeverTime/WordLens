#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <windows.h>

#include "../platform.hpp"

namespace wordlens::platform::win {

// Win32 原生设置窗口：常规与快捷键 / 日志与词库 / 高级 三页签。
class SettingsDialog {
public:
    SettingsDialog(platform::UiSettings& settings, std::filesystem::path data_dir,
                   std::function<void()> on_apply);
    ~SettingsDialog();

    void show(HWND owner);

private:
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    static LRESULT CALLBACK tabProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void buildUi(HWND owner);
    void loadControls();
    void apply();
    void showTab(int index);
    void browsePath(HWND edit);
    void openWordbook();
    void resetDefaults();
    void addToTab(int tab, HWND ctrl);

    platform::UiSettings& settings_;
    std::filesystem::path data_dir_;
    std::function<void()> on_apply_;
    HWND hwnd_ = nullptr;
    HWND tab_ = nullptr;
    HFONT font_ = nullptr;
    HBRUSH bg_brush_ = nullptr;
    WNDPROC tab_orig_proc_ = nullptr;
    std::vector<HWND> tab_controls_[3];

    // 常规与快捷键
    HWND combo_theme_ = nullptr, combo_layout_ = nullptr, combo_font_ = nullptr;
    HWND combo_ratio_ = nullptr, combo_initial_mode_ = nullptr;
    HWND edit_opacity_ = nullptr;
    HWND chk_numbers_ = nullptr, chk_click_copy_ = nullptr;
    HWND chk_auto_start_ = nullptr;
    HWND chk_toggle_ctrl_ = nullptr, chk_toggle_alt_ = nullptr, chk_toggle_shift_ = nullptr;
    HWND edit_toggle_ = nullptr;
    HWND chk_mode_ctrl_ = nullptr, chk_mode_alt_ = nullptr, chk_mode_shift_ = nullptr;
    HWND edit_mode_ = nullptr;
    HWND edit_panel_width_ = nullptr, edit_max_rows_ = nullptr;

    // 日志与词库
    HWND chk_log_ = nullptr, combo_log_level_ = nullptr;
    HWND edit_log_path_ = nullptr, edit_log_max_kb_ = nullptr;
    HWND edit_wordbook_path_ = nullptr;

    // 高级
    HWND edit_tick_ms_ = nullptr, edit_uia_active_ms_ = nullptr;
    HWND edit_uia_idle_ms_ = nullptr, edit_empty_hold_ = nullptr;
    HWND edit_gloss_limit_ = nullptr, edit_idle_clear_ms_ = nullptr;
    HWND status_ = nullptr;
};

} // namespace wordlens::platform::win
