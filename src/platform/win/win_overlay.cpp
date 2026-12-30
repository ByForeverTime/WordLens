#include "win_overlay.hpp"
#include "log/log.hpp"

#ifdef _MSC_VER
#pragma warning(disable : 4238) // RECT 临时量取地址仅在 MSVC 下作为扩展允许
#endif

#include <windowsx.h>

#include <algorithm>
#include <cmath>

namespace wordlens::platform::win {
namespace {

COLORREF toColor(uint32_t rgb) {
    return RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
}

int scaleFactor() {
    return std::max(1, static_cast<int>(GetDpiForSystem() / 96));
}

const wchar_t* kClassName = L"WordLensOverlayWnd";

// 将面板限制在当前显示器工作区内，避免拖出屏幕后无法找回
void clampToWorkArea(HWND hwnd, int w, int h, int& x, int& y) {
    HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(mon, &mi)) return;
    x = std::clamp(x, static_cast<int>(mi.rcWork.left),
                   static_cast<int>(std::max(mi.rcWork.left, mi.rcWork.right - w)));
    y = std::clamp(y, static_cast<int>(mi.rcWork.top),
                   static_cast<int>(std::max(mi.rcWork.top, mi.rcWork.bottom - h)));
}

} // namespace

WinOverlay::~WinOverlay() {
    if (font_zh_) DeleteObject(font_zh_);
    if (font_en_) DeleteObject(font_en_);
    if (hwnd_) DestroyWindow(hwnd_);
}

bool WinOverlay::init(const PanelCallbacks& cb, const UiSettings& settings) {
    cb_ = cb;
    settings_ = settings;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &WinOverlay::wndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kClassName, L"WordLens", WS_POPUP,
        0, 0, 440, 100, nullptr, nullptr, wc.hInstance, this);
    if (!hwnd_) return false;
    return true;
}

void WinOverlay::show() {
    if (!hwnd_) return;
    WL_LOG_INFO(L"[view] show");
    visible_ = true;
    shown_at_ = GetTickCount64();
    last_key_.clear(); // 重新显示时强制重绘一帧
    // 词典尚未加载完时也要立刻画出等待帧并定好位置，
    // 否则首次 ShowWindow 会在 (0,0) 露出 440x100 的空白窗口，等 2s 后才跳到右上角。
    if (!positioned_) paint();
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
}

void WinOverlay::hide() {
    if (!hwnd_) return;
    WL_LOG_INFO(L"[view] hide");
    visible_ = false;
    ShowWindow(hwnd_, SW_HIDE);
}

bool WinOverlay::visible() const {
    return visible_;
}

void WinOverlay::setPos(int x, int y) {
    x_ = x; y_ = y;
    positioned_ = true;
    if (hwnd_) SetWindowPos(hwnd_, nullptr, x_, y_, 0, 0,
                            SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void WinOverlay::ensureFont(int pt, double ratio) {
    const int s = scaleFactor();
    const int zh_px = std::max(10, static_cast<int>(std::round(pt * 4.0 / 3.0 * s)));
    const int en_px = std::max(9, static_cast<int>(std::round(zh_px * ratio)));
    if (zh_px != font_zh_pt_ || !font_zh_) {
        if (font_zh_) DeleteObject(font_zh_);
        font_zh_ = CreateFontW(-zh_px, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        font_zh_pt_ = zh_px;
    }
    if (en_px != font_en_pt_ || !font_en_) {
        if (font_en_) DeleteObject(font_en_);
        font_en_ = CreateFontW(-en_px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        font_en_pt_ = en_px;
    }
}

void WinOverlay::onFlashExpired() {
    flash_row_ = -1;
    paint();
}

void WinOverlay::render(const std::vector<DisplayRow>& rows,
                        const std::wstring& composition, Mode mode,
                        const UiSettings& settings, bool system_dark) {
    std::wstring key = (mode == Mode::Ime ? L"1|" : L"2|") + composition + L"|" +
                       (system_dark ? L"d" : L"l") + L"|" +
                       std::to_wstring(settings.zh_font_pt) + L"|" +
                       std::to_wstring(static_cast<int>(settings.en_ratio * 100)) + L"|" +
                       (settings.layout == LayoutMode::DoubleLine ? L"2" : L"1") + L"|" +
                       (settings.show_numbers ? L"1" : L"0") + L"|" +
                       std::to_wstring(std::clamp(settings.opacity, 50, 100)) + L"|" +
                       std::to_wstring(settings.panel_width) + L"|" +
                       formatHotkey(settings.toggle_key) + L"|" +
                       formatHotkey(settings.mode_key);
    for (const auto& r : rows) {
        key += L"\x1F" + r.source_text + L"\x1F" + r.gloss + L"\x1F" + r.tag;
    }
    if (key == last_key_ && visible_) return;
    last_key_ = std::move(key);

    rows_ = rows;
    composition_ = composition;
    mode_ = mode;
    settings_ = settings;
    system_dark_ = system_dark;
    if (!visible_) return; // 隐藏态不提交位图，避免无效重绘
    ensureFont(settings.zh_font_pt, settings.en_ratio);
    paint();
}

void WinOverlay::paint() {
    if (!hwnd_) return;
    const int s = scaleFactor();
    const int pad = 12 * s;
    const int bar_h = 30 * s;
    const int footer_h = 24 * s;
    const int row_h = (settings_.layout == LayoutMode::DoubleLine ? 54 : 34) * s;
    const int num_w = settings_.show_numbers ? 22 * s : 0;
    const int row_count = rows_.empty() ? 1 : std::min(static_cast<int>(rows_.size()), 7);
    w_ = settings_.panel_width * s;
    h_ = bar_h + row_count * row_h + footer_h + 8 * s;

    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w_;
    bmi.bmiHeader.biHeight = -h_;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        DeleteDC(mem);
        ReleaseDC(nullptr, screen);
        return;
    }
    HGDIOBJ old = SelectObject(mem, bmp);

    const Palette pal = resolvePalette(settings_.theme, system_dark_);
    const int radius = 8 * s;
    HRGN rgn = CreateRoundRectRgn(0, 0, w_ + 1, h_ + 1, radius * 2, radius * 2);
    SelectClipRgn(mem, rgn);

    // 背景：整块填充底色；圆角外保持 RGBA=0
    HBRUSH bg_brush = CreateSolidBrush(toColor(pal.bg));
    RECT full{0, 0, w_, h_};
    FillRect(mem, &full, bg_brush);
    DeleteObject(bg_brush);

    // 顶栏
    HBRUSH bar_brush = CreateSolidBrush(toColor(pal.bar));
    RECT bar{0, 0, w_, bar_h};
    FillRect(mem, &bar, bar_brush);
    DeleteObject(bar_brush);

    SetBkMode(mem, TRANSPARENT);

    // 状态点 + 模式名
    const int dot_y = bar_h / 2;
    HBRUSH dot_brush = CreateSolidBrush(toColor(pal.accent));
    HGDIOBJ old_brush = SelectObject(mem, dot_brush);
    Ellipse(mem, pad, dot_y - 3 * s, pad + 6 * s, dot_y + 3 * s);
    SelectObject(mem, old_brush);
    DeleteObject(dot_brush);

    SetTextColor(mem, toColor(pal.sub));
    SelectObject(mem, font_en_);
    const std::wstring mode_label = mode_ == Mode::Ime ? L"模式一 · 输入中" : L"模式二 · 英文补全";
    RECT r{};
    DrawTextW(mem, mode_label.c_str(), -1, &r, DT_CALCRECT);
    TextOutW(mem, pad + 12 * s, (bar_h - (r.bottom - r.top)) / 2,
             mode_label.c_str(), static_cast<int>(mode_label.size()));

    // 顶栏右侧按钮区域：[设置] 与 [×]
    const int close_w = 24 * s;
    const int settings_w = 40 * s;
    const int btn_gap = 6 * s;
    const int close_x = w_ - pad - close_w;
    const int settings_x = close_x - btn_gap - settings_w;
    SetTextColor(mem, toColor(pal.sub));
    DrawTextW(mem, L"设置", -1, &RECT{settings_x, 0, settings_x + settings_w, bar_h},
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    DrawTextW(mem, L"×", -1, &RECT{close_x, 0, close_x + close_w, bar_h},
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    // 当前键入串（右对齐于按钮左侧）
    if (!composition_.empty()) {
        SetTextColor(mem, toColor(pal.accent));
        SelectObject(mem, font_zh_);
        RECT cr{0, 0, settings_x - 8 * s, bar_h};
        DrawTextW(mem, composition_.c_str(), -1, &cr,
                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    // 候选行
    for (int i = 0; i < row_count; ++i) {
        const int y = bar_h + i * row_h;
        if (i == flash_row_ || (i % 2 == 1 && i != flash_row_)) {
            HBRUSH row_brush = CreateSolidBrush(toColor(i == flash_row_ ? pal.sel : pal.bar));
            RECT rr{0, y, w_, y + row_h};
            FillRect(mem, &rr, row_brush);
            DeleteObject(row_brush);
        }
        if (rows_.empty()) {
            SetTextColor(mem, toColor(pal.sub));
            SelectObject(mem, font_en_);
            const std::wstring wait = L"等待输入…（" + mode_label + L"）";
            DrawTextW(mem, wait.c_str(), -1, &RECT{pad, y, w_ - pad, y + row_h},
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            break;
        }
        const auto& row = rows_[i];
        int x = pad;
        if (settings_.show_numbers) {
            SetTextColor(mem, toColor(pal.sub));
            SelectObject(mem, font_en_);
            const std::wstring num = std::to_wstring(i + 1);
            DrawTextW(mem, num.c_str(), -1, &RECT{x, y, x + num_w, y + row_h},
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            x += num_w;
        }
        SetTextColor(mem, toColor(pal.zh));
        SelectObject(mem, font_zh_);
        if (settings_.layout == LayoutMode::DoubleLine) {
            DrawTextW(mem, row.source_text.c_str(), -1,
                      &RECT{x, y, w_ - pad, y + row_h / 2},
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            SetTextColor(mem, toColor(pal.en));
            SelectObject(mem, font_en_);
            const std::wstring gloss = row.tag + row.gloss;
            DrawTextW(mem, gloss.c_str(), -1,
                      &RECT{x + 10 * s, y + row_h / 2, w_ - pad, y + row_h},
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        } else {
            // 单行：源词列宽取本屏最长源词
            int zh_w = 78 * s;
            for (const auto& rr : rows_) {
                RECT tmp{};
                DrawTextW(mem, rr.source_text.c_str(), -1, &tmp, DT_CALCRECT | DT_SINGLELINE);
                zh_w = std::max(zh_w, static_cast<int>(tmp.right - tmp.left) + 8 * s);
            }
            zh_w = std::min(zh_w, (w_ - pad * 2 - num_w) / 2);
            DrawTextW(mem, row.source_text.c_str(), -1,
                      &RECT{x, y, x + zh_w, y + row_h},
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            SetTextColor(mem, row.tag == L"★" ? toColor(pal.accent) : toColor(pal.en));
            SelectObject(mem, font_en_);
            const std::wstring gloss = row.tag + row.gloss;
            DrawTextW(mem, gloss.c_str(), -1,
                      &RECT{x + zh_w + 8 * s, y, w_ - pad, y + row_h},
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }

    // 底栏
    const int footer_y = bar_h + row_count * row_h;
    HBRUSH foot_brush = CreateSolidBrush(toColor(pal.bar));
    RECT fr{0, footer_y, w_, footer_y + footer_h};
    FillRect(mem, &fr, foot_brush);
    DeleteObject(foot_brush);
    SetTextColor(mem, toColor(pal.sub));
    SelectObject(mem, font_en_);
    const std::wstring hotkey_hint = formatHotkey(settings_.toggle_key) + L" 开关 · " +
                                     formatHotkey(settings_.mode_key) + L" 切换模式";
    DrawTextW(mem, hotkey_hint.c_str(), -1,
              &RECT{pad, footer_y, w_ - pad, footer_y + footer_h},
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    DrawTextW(mem, L"离线词典", -1,
              &RECT{pad, footer_y, w_ - pad, footer_y + footer_h},
              DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

    SelectClipRgn(mem, nullptr);
    DeleteObject(rgn);

    // 圆角外保持 alpha=0，圆角内 alpha=255（预乘条件自动满足）
    auto* px = static_cast<unsigned char*>(bits);
    for (long i = 0; i < static_cast<long>(w_) * h_; ++i) {
        const long o = i * 4;
        const bool transparent_corner = (px[o] == 0 && px[o + 1] == 0 && px[o + 2] == 0);
        px[o + 3] = transparent_corner ? 0 : 255;
    }

    // 初次显示时放到当前显示器右上角（位置由 settings 决定，默认右上角）
    if (!positioned_) {
        HMONITOR mon = MonitorFromWindow(hwnd_, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi)) {
            x_ = settings_.panel_x >= 0 ? settings_.panel_x : mi.rcWork.right - w_ - 16;
            y_ = settings_.panel_y >= 0 ? settings_.panel_y : mi.rcWork.top + 64;
        } else {
            x_ = std::max(0, GetSystemMetrics(SM_CXSCREEN) - w_ - 16);
            y_ = 64;
        }
        clampToWorkArea(hwnd_, w_, h_, x_, y_);
        positioned_ = true;
    }
    POINT pt{x_, y_};
    SIZE sz{w_, h_};
    POINT src{0, 0};
    // 50%=128/255 半透明，100%=255/255 不透明；alpha>0 保证分层窗口仍可点击/拖动
    const BYTE alpha = static_cast<BYTE>(
        std::lround(std::clamp(settings_.opacity, 50, 100) * 255.0 / 100.0));
    BLENDFUNCTION blend{AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA};
    UpdateLayeredWindow(hwnd_, screen, &pt, &sz, mem, &src, 0, &blend, ULW_ALPHA);

    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
}

int WinOverlay::hitTest(int x, int y) const {
    const int s = scaleFactor();
    const int pad = 12 * s;
    const int bar_h = 30 * s;
    const int row_h = (settings_.layout == LayoutMode::DoubleLine ? 54 : 34) * s;
    const int close_w = 24 * s;
    const int settings_w = 40 * s;
    const int btn_gap = 6 * s;
    const int close_x = w_ - pad - close_w;
    const int settings_x = close_x - btn_gap - settings_w;

    if (y >= 0 && y < bar_h) {
        if (x >= close_x && x <= close_x + close_w) return 1;
        if (x >= settings_x && x <= settings_x + settings_w) return 0;
        return -1; // 顶栏空白：拖动
    }
    if (y >= bar_h && y < bar_h + row_h * 7 && !rows_.empty()) {
        const int idx = (y - bar_h) / row_h;
        if (idx >= 0 && idx < static_cast<int>(rows_.size())) return 2 + idx;
    }
    return -1;
}

LRESULT CALLBACK WinOverlay::wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = reinterpret_cast<WinOverlay*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        case WM_SETCURSOR:
            SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));
            return TRUE;
        case WM_LBUTTONDOWN: {
            if (!self) return 0;
            const int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            const int hit = self->hitTest(x, y);
            self->pressed_hit_ = hit;
            WL_LOG_INFO(L"[view] down x=%d y=%d hit=%d w=%d h=%d", x, y, hit, self->w_, self->h_);
            if (hit == -1) {
                SetCapture(hwnd);
                self->dragging_ = true;
                self->drag_start_ = POINT{self->x_, self->y_};
                GetCursorPos(&self->drag_last_screen_);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!self || !self->dragging_) return 0;
            POINT cur{};
            GetCursorPos(&cur);
            const int dx = cur.x - self->drag_last_screen_.x;
            const int dy = cur.y - self->drag_last_screen_.y;
            self->drag_last_screen_ = cur;
            int nx = self->x_ + dx;
            int ny = self->y_ + dy;
            clampToWorkArea(hwnd, self->w_, self->h_, nx, ny);
            if (nx != self->x_ || ny != self->y_) {
                self->x_ = nx;
                self->y_ = ny;
                SetWindowPos(hwnd, nullptr, self->x_, self->y_, 0, 0,
                             SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            if (!self) return 0;
            const int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            const int hit = self->hitTest(x, y);
            const int pressed = self->pressed_hit_;
            self->pressed_hit_ = -2;
            WL_LOG_INFO(L"[view] up x=%d y=%d hit=%d pressed=%d", x, y, hit, pressed);
            if (self->dragging_) {
                self->dragging_ = false;
                ReleaseCapture();
                if (self->cb_.on_move) self->cb_.on_move(self->x_, self->y_);
                return 0;
            }
            if (pressed == -2 || hit != pressed) return 0; // 按下/抬起不在同一区域，取消
            if (hit == 0) {
                if (self->cb_.on_settings) self->cb_.on_settings();
            } else if (hit == 1) {
                // 刚弹出的 800ms 内忽略 × 点击，避免面板覆盖鼠标时误触隐藏
                if (GetTickCount64() - self->shown_at_ >= 800 && self->cb_.on_hide) {
                    self->cb_.on_hide();
                } else {
                    WL_LOG_INFO(L"[view] ignore X click within guard window");
                }
            } else if (hit >= 2 && self->settings_.click_to_copy) {
                const size_t idx = static_cast<size_t>(hit - 2);
                if (self->cb_.on_copy_row) self->cb_.on_copy_row(idx);
                self->flash_row_ = static_cast<int>(idx);
                self->paint();
                SetTimer(hwnd, 2, 400, nullptr);
            }
            return 0;
        }
        case WM_TIMER: {
            if (wp == 2 && self) {
                KillTimer(hwnd, 2);
                self->onFlashExpired();
            }
            return 0;
        }
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

} // namespace wordlens::platform::win
