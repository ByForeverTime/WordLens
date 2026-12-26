#pragma once

#include <string>

namespace wordlens::platform::win {

// 轻量诊断日志：写入 %LOCALAPPDATA%\WordLens\panel.log（追加、上限约 512KB）。
// 用于定位 UI 闪动/隐藏/卡死等交互问题，不影响核心逻辑。
void diagLog(const wchar_t* fmt, ...);
void diagLogLine(const std::wstring& line);

} // namespace wordlens::platform::win
