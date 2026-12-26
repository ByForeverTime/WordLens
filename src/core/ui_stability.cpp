#include "ui_stability.hpp"

#include <algorithm>

namespace wordlens {

SnapshotStabilizer::SnapshotStabilizer(size_t empty_hold_ticks)
    : empty_hold_ticks_(std::max<size_t>(1, empty_hold_ticks)) {}

bool SnapshotStabilizer::update(const CandidateSnapshot& snap) {
    if (snap.revision > 0 && snap.revision <= last_revision_) {
        return false; // 旧快照，忽略
    }
    last_revision_ = snap.revision;

    if (snap.candidates.empty()) {
        ++empty_streak_;
        // 单次 UIA 读空不立刻切到等待态，避免候选窗重建时来回闪烁
        if (empty_streak_ < empty_hold_ticks_ || display_.candidates.empty()) {
            return false;
        }
        empty_streak_ = 0;
        display_ = CandidateSnapshot{};
        return true;
    }

    empty_streak_ = 0;
    // 内容完全相同（仅 revision 递增）时不触发展示更新
    if (snap.composition == display_.composition &&
        snap.candidates == display_.candidates) {
        return false;
    }
    display_ = snap;
    return true;
}

void SnapshotStabilizer::setEmptyHoldTicks(size_t ticks) {
    empty_hold_ticks_ = std::max<size_t>(1, ticks);
    empty_streak_ = 0;
}

void SnapshotStabilizer::reset() {
    empty_streak_ = 0;
    last_revision_ = 0;
    display_ = CandidateSnapshot{};
}

EmptyReadGate::EmptyReadGate(size_t confirm_misses)
    : confirm_misses_(std::max<size_t>(1, confirm_misses)) {}

bool EmptyReadGate::onEmptyRead() {
    if (streak_ < confirm_misses_) ++streak_;
    return streak_ >= confirm_misses_;
}

void EmptyReadGate::onItemsRead() { streak_ = 0; }

bool EmptyReadGate::onSessionEnd() {
    streak_ = confirm_misses_;
    return true;
}

void EmptyReadGate::reset() noexcept { streak_ = 0; }

ProviderAction ProviderLifecycle::sync(bool enabled, Mode mode) {
    const bool desired = enabled && mode == Mode::Ime;
    if (desired == running_) return ProviderAction::None;
    running_ = desired;
    return desired ? ProviderAction::Start : ProviderAction::Stop;
}

} // namespace wordlens
