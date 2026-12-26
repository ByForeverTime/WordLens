#pragma once

#include <string>

namespace wordlens::platform::win {

// 通过 HKCU\Software\Microsoft\Windows\CurrentVersion\Run 配置开机自启（无需管理员权限）
bool applyAutoStart(bool enabled);
bool isAutoStartEnabled();

} // namespace wordlens::platform::win
