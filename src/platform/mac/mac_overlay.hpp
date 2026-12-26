#pragma once

#include "platform.hpp"

namespace wordlens::platform::mac {

// AppKit 视图及全部回调均在主线程使用。空提示不覆盖已有候选。
std::unique_ptr<IOverlayView> makeOverlay();
void setOverlayHint(IOverlayView& view, const std::wstring& hint);

} // namespace wordlens::platform::mac
