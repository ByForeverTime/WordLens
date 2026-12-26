#include "state_machine.hpp"

#include "test_util.hpp"

#include <string>
#include <vector>

using wordlens::AppController;
using wordlens::CandidateSnapshot;
using wordlens::Mode;

void test_state_machine() {
    AppController ctl;
    CHECK(!ctl.enabled());
    CHECK(ctl.mode() == Mode::Ime);
    CHECK(ctl.sentinelActive());
    CHECK(!ctl.shouldReadCandidates());
    CHECK(!ctl.shouldCollectLetters());

    // F11 开启：模式一立即生效，模式二字母流保持门控
    CHECK(ctl.toggleEnabled());
    CHECK(ctl.enabled());
    CHECK(!ctl.sentinelActive());
    CHECK(ctl.shouldReadCandidates());
    CHECK(!ctl.shouldCollectLetters());

    CandidateSnapshot s1;
    s1.revision = 1;
    s1.composition = L"ship";
    s1.candidates = {L"视频", L"适配", L"ship"};
    CHECK(ctl.acceptCandidateSnapshot(s1));
    CHECK(ctl.currentSnapshot().candidates.size() == 3);
    CHECK(!ctl.acceptCandidateSnapshot(s1)); // 旧 revision 去重

    s1.revision = 2;
    s1.candidates = {L"视频"};
    CHECK(ctl.acceptCandidateSnapshot(s1));
    CHECK(ctl.currentSnapshot().candidates.size() == 1);

    ctl.feedLetter(L'S');
    CHECK(ctl.letters().empty()); // 模式一不累积字母

    // F12 切换到模式二：清理残留，字母流启用
    CHECK(ctl.toggleMode() == Mode::Prefix);
    CHECK(ctl.enabled());
    CHECK(ctl.shouldCollectLetters());
    CHECK(!ctl.shouldReadCandidates());
    CHECK(ctl.letters().empty());
    CHECK(ctl.currentSnapshot().candidates.empty());

    ctl.feedLetter(L'S');
    ctl.feedLetter(L'p');
    ctl.feedLetter(L'I');
    ctl.feedLetter(L'1'); // 非字母忽略
    CHECK(ctl.letters() == L"spi");
    ctl.backspace();
    CHECK(ctl.letters() == L"sp");
    CHECK(!ctl.acceptCandidateSnapshot(s1)); // 模式二不接受候选快照

    // F11 关闭：彻底停止采集，回到托盘
    CHECK(!ctl.toggleEnabled());
    CHECK(!ctl.enabled());
    CHECK(ctl.sentinelActive());
    CHECK(ctl.letters().empty());
    ctl.feedLetter(L'a');
    CHECK(ctl.letters().empty());
    CHECK(!ctl.acceptCandidateSnapshot(s1));

    // 关键场景：模式一输入到一半按 F11 开启，立即补读当前候选
    CHECK(ctl.toggleMode() == Mode::Ime);
    CHECK(ctl.toggleEnabled());
    CandidateSnapshot mid;
    mid.revision = 42;
    mid.composition = L"ship";
    mid.candidates = {L"视频", L"适配", L"ship"};
    CHECK(ctl.acceptCandidateSnapshot(mid));
    CHECK(ctl.currentSnapshot().revision == 42);
    CHECK(ctl.currentSnapshot().candidates[0] == L"视频");

    // 应用启动时默认开启主面板，F11 可收起到托盘
    AppController startup(true, Mode::Ime, true);
    CHECK(startup.enabled());
    CHECK(startup.shouldReadCandidates());
    CHECK(!startup.toggleEnabled());
    CHECK(!startup.enabled());
    CHECK(startup.sentinelActive());
}
