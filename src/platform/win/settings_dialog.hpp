#pragma once

#include <functional>
#include <string>

#include <windows.h>

#include "../platform.hpp"

namespace wordlens::platform::win {

// Win32 原生设置窗口：主题 3 选、布局、字号、编号、透明、热键自定义。
class SettingsDialog {
public:
    SettingsDialog(platform::UiSettings& settings, std::function<void()> on_apply);
    ~SettingsDialog();

    void show(HWND owner);

private:
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void apply();

    platform::UiSettings& settings_;
    std::function<void()> on_apply_;
    HWND hwnd_ = nullptr;
    HWND combo_theme_ = nullptr;
    HWND combo_layout_ = nullptr;
    HWND combo_font_ = nullptr;
    HWND combo_ratio_ = nullptr;
    HWND chk_numbers_ = nullptr;
    HWND chk_transparent_ = nullptr;
    HWND chk_log_ = nullptr;
    HWND edit_toggle_ = nullptr;
    HWND edit_mode_ = nullptr;
};

} // namespace wordlens::platform::win
