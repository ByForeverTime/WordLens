#pragma once

#include <windows.h>

#include "../platform.hpp"

namespace wordlens::platform::win {

// Win32 分层窗口：WS_EX_LAYERED | WS_EX_NOACTIVATE + GDI + UpdateLayeredWindow。
// 支持主题、单行/双行、候选编号、顶栏 × 隐藏、点击行复制与拖动。
class WinOverlay : public IOverlayView {
public:
    WinOverlay() = default;
    ~WinOverlay() override;

    bool init(const PanelCallbacks& cb, const UiSettings& settings) override;
    void show() override;
    void hide() override;
    bool visible() const override;
    void setPos(int x, int y) override;
    void render(const std::vector<DisplayRow>& rows, const std::wstring& composition,
                Mode mode, const UiSettings& settings, bool system_dark) override;

    HWND hwnd() const noexcept { return hwnd_; }
    void onFlashExpired();

private:
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void paint();
    int hitTest(int x, int y) const; // -1=空白/拖动, 0=设置, 1=关闭, >=2=行索引
    void ensureFont(int pt, double ratio);

    PanelCallbacks cb_;
    HWND hwnd_ = nullptr;
    int x_ = 0, y_ = 0, w_ = 440, h_ = 100;
    bool visible_ = false;
    bool positioned_ = false;
    bool dragging_ = false;
    POINT drag_start_{};
    POINT drag_last_screen_{};   // 上一次鼠标屏幕坐标，避免窗口移动后客户区坐标漂移
    int pressed_hit_ = -2;       // -2=无按下, -1=拖动区, >=0=按钮/候选行
    ULONGLONG shown_at_ = 0;     // 面板显示时刻，防刚弹出即误触 ×
    int flash_row_ = -1;

    std::vector<DisplayRow> rows_;
    std::wstring composition_;
    Mode mode_ = Mode::Ime;
    UiSettings settings_;
    bool system_dark_ = false;
    std::wstring last_key_;

    HFONT font_zh_ = nullptr;
    HFONT font_en_ = nullptr;
    int font_zh_pt_ = 0;
    int font_en_pt_ = 0;
};

} // namespace wordlens::platform::win
