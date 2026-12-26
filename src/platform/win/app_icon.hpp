#pragma once

#include <windows.h>

namespace wordlens::platform::win {

// 资源 ID 1 对应 wordlens.rc 中的图标（IDI_APPLICATION），失败时回退到系统默认图标。
inline HICON loadAppIcon() {
    HICON icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
    return icon ? icon : LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
}

} // namespace wordlens::platform::win
