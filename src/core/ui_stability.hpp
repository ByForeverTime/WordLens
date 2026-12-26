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
    void reset();

private:
    size_t empty_hold_ticks_;
    size_t empty_streak_ = 0;
    uint64_t last_revision_ = 0;
    CandidateSnapshot display_;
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
