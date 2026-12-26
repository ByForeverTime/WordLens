#pragma once

// UI 稳定性纯逻辑：内容级快照去重、空候选防抖、Provider 启停幂等。
// 不依赖 Win32，便于单元测试复现「面板闪动」与「热键切换卡死」。
#include <cstddef>
#include <cstdint>

#include "types.hpp"

namespace wordlens {

// 稳定候选快照：仅当 (composition, candidates) 真正变化，或连续多次读到空时才输出新帧。
class SnapshotStabilizer {
public:
    explicit SnapshotStabilizer(size_t empty_hold_ticks = 3);

    bool update(const CandidateSnapshot& snap);
    const CandidateSnapshot& display() const noexcept { return display_; }
    void setEmptyHoldTicks(size_t ticks);
    void reset();

private:
    size_t empty_hold_ticks_;
    size_t empty_streak_ = 0;
    uint64_t last_revision_ = 0;
    CandidateSnapshot display_;
};

// UIA 偶发读空保护：只有连续多次读空才确认候选窗真的关闭。
// 用户按空格/回车/Esc/数字选词属于确定性结束，应立即确认，避免残留旧释义。
class EmptyReadGate {
public:
    explicit EmptyReadGate(size_t confirm_misses = 4);

    bool onEmptyRead();     // true = 确认候选已消失
    void onItemsRead();     // 读到候选，重置读空计数
    bool onSessionEnd();    // 用户提交/取消，立即确认
    void reset() noexcept;
    size_t streak() const noexcept { return streak_; }

private:
    size_t confirm_misses_;
    size_t streak_ = 0;
};

enum class ProviderAction { None, Start, Stop };

// 根据 (enabled, mode) 计算期望的 Provider 运行状态，保证幂等、不重复启停。
class ProviderLifecycle {
public:
    ProviderAction sync(bool enabled, Mode mode);
    bool running() const noexcept { return running_; }
    void reset() noexcept { running_ = false; }

private:
    bool running_ = false;
};

} // namespace wordlens
