#include "app_runtime.hpp"
#include "test_util.hpp"

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace wordlens;
using namespace wordlens::app;
using namespace wordlens::platform;

namespace {

struct RenderFrame {
    std::vector<DisplayRow> rows;
    std::wstring composition;
    HotkeyBinding toggle, mode;
};

class FakeOverlay : public IOverlayView {
public:
    bool init(const PanelCallbacks&, const UiSettings&) override { return true; }
    void show() override { shown_ = true; }
    void hide() override { shown_ = false; }
    bool visible() const override { return shown_; }
    void setPos(int, int) override {}
    void render(const std::vector<DisplayRow>& rows, const std::wstring& composition,
                Mode, const UiSettings& settings, bool) override {
        frames.push_back(RenderFrame{rows, composition, settings.toggle_key, settings.mode_key});
    }
    std::vector<RenderFrame> frames;
    bool shown_ = false;
};

class FakeProvider : public ICandidateProvider {
public:
    ProviderInfo info() const override { return {L"fake", L"Fake", CAP_COMPOSITION}; }
    bool init(const ProviderContext&) override { return true; }
    void start() override {}
    void stop() override {}
    CandidateSnapshot poll() const noexcept override { return snap_; }

    CandidateSnapshot snap_;
};

class FakeServices : public IPlatformServices {
public:
    Platform id() const override { return Platform::Windows; }
    bool registerHotkey(HotkeyBinding, int) override { return true; }
    void unregisterHotkeys() override {}
    bool initTray(const TrayCallbacks&) override { return true; }
    void showNotice(const std::wstring&) override {}
    void logDiag(const std::wstring&) override {}
    void setClipboard(const std::wstring&) override {}
    bool isSystemDark() const override { return false; }
    void startInputMonitor(std::function<void(wchar_t)>, std::function<void()>,
                           std::function<void()>) override {}
    double secondsSinceLastInput() const override { return idle_sec; }
    bool imeComposing() const override { return ime_composing; }
    void quit() override {}
    std::unique_ptr<ICandidateProvider> createCandidateProvider() override {
        auto p = std::make_unique<FakeProvider>();
        provider_ = p.get();
        return p;
    }
    FakeProvider* provider_ = nullptr;
    double idle_sec = 0.0;        // 默认模拟「正在输入」
    bool ime_composing = false;   // 默认模拟「候选窗已关闭 / 选词结束」
};

CandidateSnapshot snap(uint64_t rev, const std::wstring& comp,
                       std::vector<std::wstring> items) {
    CandidateSnapshot s;
    s.revision = rev;
    s.composition = comp;
    s.candidates = std::move(items);
    return s;
}

} // namespace

// 回归：输入「你好」时 UIA 每 120ms 返回相同候选（仅 revision 递增），
// 去重后绝不能把已显示的释义刷成空白；只有确认候选结束后才可清屏。
void test_app_render_hold() {
    const auto tmp = std::filesystem::temp_directory_path() / "wordlens_render_test";
    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);
    std::filesystem::create_directories(tmp, ec);

    FakeOverlay view;
    FakeServices services;
    UiSettings settings;
    settings.initial_mode = Mode::Ime;
    AppRuntime runtime(view, services, settings);
    CHECK(runtime.init(tmp, tmp / "no_dict"));
    CHECK(runtime.controller().enabled()); // 默认启动即显示并启用主面板
    CHECK(view.visible());
    for (int i = 0; i < 100 && !runtime.dictReady(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(runtime.dictReady());
    // init -> onShowPanel -> clearHeldRows 会立即渲染一帧空白底栏
    CHECK(view.frames.size() == 1 && view.frames.back().rows.empty());

    for (uint64_t rev = 1; rev <= 8; ++rev) {
        services.provider_->snap_ = snap(rev, L"nihao", {L"你好", L"您好"});
        runtime.tick();
        CHECK(view.frames.back().rows.size() == 2);
        CHECK(view.frames.back().composition == L"nihao");
    }
    // 内容未变：只应渲染一帧（初始化帧之外仅增一帧）
    CHECK(view.frames.size() == 2);

    // 候选内容变化：应再渲染一帧
    services.provider_->snap_ = snap(9, L"nihao", {L"你好"});
    runtime.tick();
    CHECK(view.frames.size() == 3);
    CHECK(view.frames.back().rows.size() == 1);

    // 连续 3 次读空才确认关闭：前两次保持显示，第三次清屏
    // （前两次距最后按键 < 1.5s 保持显示；第三次已超过 1.5s 且空候选确认次数达标）
    services.idle_sec = 0.5;
    for (uint64_t rev = 10; rev <= 11; ++rev) {
        services.provider_->snap_ = snap(rev, L"", {});
        runtime.tick();
        CHECK(view.frames.back().rows.size() == 1);
    }
    CHECK(view.frames.size() == 3);
    services.idle_sec = 10.0;
    services.provider_->snap_ = snap(12, L"", {});
    runtime.tick();
    CHECK(view.frames.size() == 4);
    CHECK(view.frames.back().rows.empty());

    // 保存时即使没有候选、也没有下一轮 tick，底栏仍须同步两组快捷键。
    runtime.mutableSettings().toggle_key = {KeyCode::F5, true, false, false};
    runtime.mutableSettings().mode_key = {KeyCode::F6, false, true, true};
    runtime.applySettings(tmp);
    CHECK(view.frames.size() == 5);
    CHECK(formatHotkey(view.frames.back().toggle) == L"Ctrl+F5");
    CHECK(formatHotkey(view.frames.back().mode) == L"Alt+Shift+F6");
    services.provider_->snap_ = snap(13, L"nihao", {L"你好"});
    services.idle_sec = 0.5;
    runtime.tick();
    CHECK(view.frames.back().composition == L"nihao" && view.frames.back().rows.size() == 1);
    runtime.mutableSettings().mode_key = {KeyCode::F8};
    runtime.applySettings(tmp);
    // applySettings 会立即清保持态并同步底栏快捷键，下一轮 tick 恢复翻译
    CHECK(view.frames.back().rows.empty());
    CHECK(view.frames.back().mode.key == KeyCode::F8);
    runtime.tick();
    CHECK(view.frames.back().composition == L"nihao" && view.frames.back().rows.size() == 1);
    CHECK(view.frames.back().mode.key == KeyCode::F8);
    runtime.onHidePanel();
    runtime.applySettings(tmp);
    CHECK(!view.visible() && view.frames.size() == 8);
}

// 回归：Win 端输入停止 / 用户选词完成后翻译内容保留 idle_clear_ms（默认 1500ms），
// 达到阈值即清空；候选窗仍在时不清空（见 test_app_ime_session_hold）。
void test_app_idle_clear_setting() {
    const auto tmp = std::filesystem::temp_directory_path() / "wordlens_idle_clear_test";
    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);
    std::filesystem::create_directories(tmp, ec);

    FakeOverlay view;
    FakeServices services;
    UiSettings settings;
    settings.initial_mode = Mode::Ime;
    CHECK(settings.idle_clear_ms == 1500);
    AppRuntime runtime(view, services, settings);
    CHECK(runtime.init(tmp, tmp / "no_dict"));
    for (int i = 0; i < 100 && !runtime.dictReady(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(runtime.dictReady());

    // 1. 正在输入：展示翻译
    services.idle_sec = 0.2;
    services.provider_->snap_ = snap(1, L"ship", {L"船"});
    runtime.tick();
    CHECK(view.frames.back().rows.size() == 1);
    CHECK(view.frames.back().composition == L"ship");
    const size_t shown_frames = view.frames.size();

    // 2. 选词完成（候选读空），但距最后一次按键不足 1.5s：保持上次翻译
    services.idle_sec = 0.5;
    for (uint64_t rev = 2; rev <= 6; ++rev) {
        services.provider_->snap_ = snap(rev, L"", {});
        runtime.tick();
        CHECK(view.frames.size() == shown_frames);
        CHECK(view.frames.back().rows.size() == 1);
        CHECK(view.frames.back().composition == L"ship");
    }

    // 3. 距最后一次按键达到 1.5s：清空翻译与输入串
    services.idle_sec = 1.5;
    runtime.tick();
    CHECK(view.frames.size() == shown_frames + 1);
    CHECK(view.frames.back().rows.empty());
    CHECK(view.frames.back().composition.empty());

    // 4. 选词已完成（候选窗关闭）且无输入事件 >= 1.5s：不再展示翻译
    services.idle_sec = 1.6;
    services.provider_->snap_ = snap(10, L"ship", {L"船"});
    runtime.tick();
    CHECK(view.frames.back().rows.empty());

    // 5. 模式二：字母流结束（定稿键清空）后同样保留 1.5s 再清空
    runtime.onToggleMode();
    CHECK(runtime.controller().mode() == Mode::Prefix);
    services.idle_sec = 0.1;
    for (wchar_t ch : std::wstring(L"ship")) runtime.onLetter(ch);
    runtime.tick();
    CHECK(view.frames.back().rows.size() == 1);
    CHECK(view.frames.back().composition == L"ship");
    const size_t prefix_frames = view.frames.size();

    runtime.onClearLetters();
    services.idle_sec = 0.5;
    runtime.tick();
    CHECK(view.frames.size() == prefix_frames);
    CHECK(view.frames.back().composition == L"ship");

    services.idle_sec = 1.6;
    runtime.tick();
    CHECK(view.frames.size() == prefix_frames + 1);
    CHECK(view.frames.back().rows.empty());
    CHECK(view.frames.back().composition.empty());

    // 6. 高级设置可调：改为 500ms 后按新阈值清空
    runtime.mutableSettings().idle_clear_ms = 500;
    runtime.applySettings(tmp);
    services.idle_sec = 0.1;
    for (wchar_t ch : std::wstring(L"ship")) runtime.onLetter(ch);
    runtime.tick();
    CHECK(view.frames.back().rows.size() == 1);
    const size_t custom_frames = view.frames.size();

    services.idle_sec = 0.4;
    runtime.tick();
    CHECK(view.frames.size() == custom_frames);
    CHECK(view.frames.back().composition == L"ship");

    services.idle_sec = 0.5;
    runtime.tick();
    CHECK(view.frames.size() == custom_frames + 1);
    CHECK(view.frames.back().rows.empty());

    std::filesystem::remove_all(tmp, ec);
}

// 回归：输入法候选窗仍在（用户尚未选完）时不因 idle_clear_ms 清空翻译；
// 候选窗关闭（选词完成事件）后才按 idle_clear_ms 延迟清空。
void test_app_ime_session_hold() {
    const auto tmp = std::filesystem::temp_directory_path() / "wordlens_ime_session_test";
    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);
    std::filesystem::create_directories(tmp, ec);

    FakeOverlay view;
    FakeServices services;
    UiSettings settings;
    settings.initial_mode = Mode::Ime;
    AppRuntime runtime(view, services, settings);
    CHECK(runtime.init(tmp, tmp / "no_dict"));
    for (int i = 0; i < 100 && !runtime.dictReady(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(runtime.dictReady());

    // 1. 输入中：展示翻译，候选窗仍在
    services.idle_sec = 0.2;
    services.ime_composing = true;
    services.provider_->snap_ = snap(1, L"ship", {L"船"});
    runtime.tick();
    CHECK(view.frames.back().rows.size() == 1);
    CHECK(view.frames.back().composition == L"ship");
    const size_t shown_frames = view.frames.size();

    // 2. 用户停留在候选窗浏览/翻页选词：即使距最后按键远超 1.5s 也不清空
    services.idle_sec = 10.0;
    for (uint64_t rev = 2; rev <= 4; ++rev) {
        services.provider_->snap_ = snap(rev, L"ship", {L"船"});
        runtime.tick();
        CHECK(view.frames.size() == shown_frames);
        CHECK(view.frames.back().rows.size() == 1);
        CHECK(view.frames.back().composition == L"ship");
    }
    // 候选窗重建导致的瞬时读空，同样不能刷掉翻译
    services.provider_->snap_ = snap(5, L"", {});
    runtime.tick();
    CHECK(view.frames.size() == shown_frames);
    CHECK(view.frames.back().rows.size() == 1);

    // 3. 选词完成（候选窗关闭事件）：空闲计时从该事件重新起算，
    //    保留 idle_clear_ms 后再清空
    services.ime_composing = false;
    services.idle_sec = 0.0;
    runtime.tick();
    CHECK(view.frames.size() == shown_frames);
    CHECK(view.frames.back().rows.size() == 1);

    services.idle_sec = 1.5;
    runtime.tick();
    CHECK(view.frames.size() == shown_frames + 1);
    CHECK(view.frames.back().rows.empty());
    CHECK(view.frames.back().composition.empty());

    std::filesystem::remove_all(tmp, ec);
}
