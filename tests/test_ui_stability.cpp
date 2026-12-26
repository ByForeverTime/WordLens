#include "state_machine.hpp"
#include "test_util.hpp"
#include "ui_stability.hpp"

#include <cstdint>
#include <vector>

using wordlens::AppController;
using wordlens::CandidateSnapshot;
using wordlens::EmptyReadGate;
using wordlens::Mode;
using wordlens::ProviderAction;
using wordlens::ProviderLifecycle;
using wordlens::SnapshotStabilizer;

namespace {

CandidateSnapshot makeSnap(uint64_t rev, const std::wstring& comp,
                           std::vector<std::wstring> items) {
    CandidateSnapshot s;
    s.revision = rev;
    s.composition = comp;
    s.candidates = std::move(items);
    return s;
}

} // namespace

// 回归 1：输入「你好」等稳定候选时，UIA 每 120ms 读一次并递增 revision，
// 但候选内容未变不应反复触发展示/重绘（否则面板持续闪动）。
void test_ui_stability() {
    AppController ctl;
    ctl.toggleEnabled();
    int accepted = 0;
    for (uint64_t rev = 1; rev <= 10; ++rev) {
        if (ctl.acceptCandidateSnapshot(makeSnap(rev, L"nihao", {L"你好", L"你号", L"拟好"}))) {
            ++accepted;
        }
    }
    CHECK(accepted == 1);
    CHECK(ctl.currentSnapshot().candidates.size() == 3);

    // 候选内容真的变化时应触发展示
    CHECK(ctl.acceptCandidateSnapshot(makeSnap(11, L"nihao", {L"你好", L"您好"})));
    CHECK(ctl.currentSnapshot().candidates.size() == 2);
    CHECK(!ctl.acceptCandidateSnapshot(makeSnap(11, L"nihao", {L"你好", L"您好"}))); // 旧 revision
    CHECK(!ctl.acceptCandidateSnapshot(makeSnap(12, L"nihao", {L"你好", L"您好"}))); // 内容相同

    // 回归 2：候选窗重建导致的单次 UIA 读空不应立刻闪到等待态
    CHECK(!ctl.acceptCandidateSnapshot(makeSnap(13, L"", {})));
    CHECK(ctl.currentSnapshot().candidates.size() == 2);
    CHECK(!ctl.acceptCandidateSnapshot(makeSnap(14, L"", {})));
    CHECK(ctl.currentSnapshot().candidates.size() == 2);
    CHECK(ctl.acceptCandidateSnapshot(makeSnap(15, L"", {}))); // 连续 3 次空，确认关闭
    CHECK(ctl.currentSnapshot().candidates.empty());

    // 独立的 Stabilizer：连续空阈值可配置
    SnapshotStabilizer stab(2);
    CHECK(stab.update(makeSnap(1, L"ship", {L"视频", L"适配"})));
    CHECK(!stab.update(makeSnap(2, L"ship", {L"视频", L"适配"})));
    CHECK(!stab.update(makeSnap(3, L"", {})));
    CHECK(stab.update(makeSnap(4, L"", {})));
    CHECK(stab.display().candidates.empty());

    // 回归 3：F11/F12 快速反复切换时，Provider 启停幂等、不重复启动线程
    // （此前热键回调里同步 join 后台 UIA 线程导致界面卡死）
    ProviderLifecycle life;
    int starts = 0, stops = 0;
    auto apply = [&](bool enabled, Mode mode) {
        switch (life.sync(enabled, mode)) {
            case ProviderAction::Start: ++starts; break;
            case ProviderAction::Stop: ++stops; break;
            case ProviderAction::None: break;
        }
    };
    apply(false, Mode::Ime);
    CHECK(starts == 0 && stops == 0);

    AppController hotkeys;
    for (int i = 0; i < 20; ++i) {
        hotkeys.toggleEnabled();  // F11
        apply(hotkeys.enabled(), hotkeys.mode());
        hotkeys.toggleMode();     // F12
        apply(hotkeys.enabled(), hotkeys.mode());
    }
    CHECK(starts == 10); // 仅在「开启 + 模式一」时启动
    CHECK(stops == 10);  // 与启动次数严格配对，无重复启停
    CHECK(!life.running());
    CHECK(!hotkeys.enabled());

    // 状态不变时重复 sync 不产生任何动作
    const int s0 = starts, t0 = stops;
    apply(true, Mode::Ime);
    apply(true, Mode::Ime);
    CHECK(starts == s0 + 1 && stops == t0);
    apply(false, Mode::Ime);
    apply(false, Mode::Ime);
    CHECK(stops == t0 + 1);
}

// 回归 4：输入「你好」后等待 3s，UIA 偶发单次读空不应清空已显示的翻译；
// 只有连续读空或用户主动提交/取消才确认候选结束。
void test_empty_read_hold() {
    EmptyReadGate gate(4);
    // 连续 3 次瞬时读空：保持显示
    CHECK(!gate.onEmptyRead());
    CHECK(!gate.onEmptyRead());
    CHECK(!gate.onEmptyRead());
    CHECK(gate.streak() == 3);

    // 再次读到候选：计数归零
    gate.onItemsRead();
    CHECK(gate.streak() == 0);
    CHECK(!gate.onEmptyRead());
    CHECK(!gate.onEmptyRead());

    // 第 4 次连续读空：确认候选窗关闭
    CHECK(!gate.onEmptyRead());
    CHECK(gate.onEmptyRead());
    CHECK(gate.streak() == 4);

    // 用户提交/取消（空格/回车/Esc/选词）：立即确认，无需再等 4 轮
    gate.reset();
    CHECK(!gate.onEmptyRead());
    CHECK(gate.onSessionEnd());
    CHECK(gate.streak() == 4);

    // 阈值可配置
    EmptyReadGate fast(2);
    CHECK(!fast.onEmptyRead());
    CHECK(fast.onEmptyRead());
    fast.onItemsRead();
    CHECK(!fast.onEmptyRead());
    CHECK(fast.onEmptyRead());
}
