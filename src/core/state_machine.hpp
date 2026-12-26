#pragma once

#include <cstdint>
#include <string>

#include "types.hpp"

namespace wordlens {

// F11 总开关 + F12 模式二选一 + 双模式门控 + revision 去重。
// 纯逻辑、不依赖 Win32，保证热键与模式语义可被单元测试锁定。
class AppController {
public:
    // sentinel_while_off：关闭态是否保留极轻哨兵（仅判断是否有候选窗，不缓存文字）
    explicit AppController(bool sentinel_while_off = true, Mode initial_mode = Mode::Ime);

    bool enabled() const noexcept { return enabled_; }
    Mode mode() const noexcept { return mode_; }
    bool sentinelActive() const noexcept { return !enabled_ && sentinel_while_off_; }

    bool toggleEnabled(); // F11：开关切换，切换时清理残留以支持中途开启即时生效
    Mode toggleMode();    // F12：模式一/模式二切换，切换时清理残留

    bool shouldReadCandidates() const noexcept; // 仅「开启 + 模式一」
    bool shouldCollectLetters() const noexcept; // 仅「开启 + 模式二」

    // 模式一：只接受更新且处于门控状态内的快照
    bool acceptCandidateSnapshot(const CandidateSnapshot& snap);
    const CandidateSnapshot& currentSnapshot() const noexcept { return snapshot_; }

    // 模式二：字母流（受门控；非 A-Z/a-z 字符忽略）
    void feedLetter(wchar_t ch);
    void backspace();
    void clearLetters();
    const std::wstring& letters() const noexcept { return letters_; }
    bool hasLetters() const noexcept { return !letters_.empty(); }

    void clearSession(); // 清空快照与字母串（定稿键、关闭、切模式等）

private:
    bool enabled_ = false;   // 默认关闭，缩在托盘，符合「没开启默认不使用」
    Mode mode_ = Mode::Ime;
    bool sentinel_while_off_ = true;
    uint64_t last_revision_ = 0;
    CandidateSnapshot snapshot_;
    std::wstring letters_;
};

} // namespace wordlens
