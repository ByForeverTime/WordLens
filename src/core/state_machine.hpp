#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

#include "types.hpp"
#include "ui_stability.hpp"

namespace wordlens {

// F11 总开关 + F12 模式二选一 + 双模式门控 + 内容级快照去重/防抖。
// 纯逻辑、不依赖 Win32，保证热键与模式语义可被单元测试锁定。
class AppController {
public:
    // sentinel_while_off：关闭态是否保留极轻哨兵（仅判断是否有候选窗，不缓存文字）
    explicit AppController(bool sentinel_while_off = true, Mode initial_mode = Mode::Ime,
                           bool initial_enabled = false);

    bool enabled() const noexcept { return enabled_.load(); }
    Mode mode() const noexcept { return static_cast<Mode>(mode_.load()); }
    bool sentinelActive() const noexcept { return !enabled() && sentinel_while_off_; }

    bool toggleEnabled(); // F11：开关切换，切换时清理残留以支持中途开启即时生效
    Mode toggleMode();    // F12：模式一/模式二切换，切换时清理残留

    bool shouldReadCandidates() const noexcept; // 仅「开启 + 模式一」
    bool shouldCollectLetters() const noexcept; // 仅「开启 + 模式二」

    // 模式一：只接受更新且处于门控状态内的快照；内容未变不触发展示更新
    bool acceptCandidateSnapshot(const CandidateSnapshot& snap);
    const CandidateSnapshot& currentSnapshot() const noexcept { return stabilizer_.display(); }

    // 模式二：字母流（受门控；非 A-Z/a-z 字符忽略）
    void feedLetter(wchar_t ch);
    void backspace();
    void clearLetters();
    std::wstring letters() const;
    bool hasLetters() const;

    void clearSession(); // 清空快照与字母串（定稿键、关闭、切模式等）
    void setEmptyHoldTicks(size_t ticks) { stabilizer_.setEmptyHoldTicks(ticks); }

private:
    std::atomic<bool> enabled_{false};   // 默认关闭，缩在托盘
    std::atomic<int> mode_{static_cast<int>(Mode::Ime)};
    bool sentinel_while_off_ = true;
    SnapshotStabilizer stabilizer_;
    mutable std::mutex letters_mu_;
    std::wstring letters_;
};

} // namespace wordlens
