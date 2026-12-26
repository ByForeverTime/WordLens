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
    void quit() override {}
    std::unique_ptr<ICandidateProvider> createCandidateProvider() override {
        auto p = std::make_unique<FakeProvider>();
        provider_ = p.get();
        return p;
    }
    FakeProvider* provider_ = nullptr;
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
    CHECK(view.frames.empty() || view.frames.back().rows.empty());

    for (uint64_t rev = 1; rev <= 8; ++rev) {
        services.provider_->snap_ = snap(rev, L"nihao", {L"你好", L"您好"});
        runtime.tick();
        CHECK(view.frames.back().rows.size() == 2);
        CHECK(view.frames.back().composition == L"nihao");
    }
    // 内容未变：只应渲染一帧（首帧）
    CHECK(view.frames.size() == 1);

    // 候选内容变化：应再渲染一帧
    services.provider_->snap_ = snap(9, L"nihao", {L"你好"});
    runtime.tick();
    CHECK(view.frames.size() == 2);
    CHECK(view.frames.back().rows.size() == 1);

    // 连续 3 次读空才确认关闭：前两次保持显示，第三次清屏
    for (uint64_t rev = 10; rev <= 11; ++rev) {
        services.provider_->snap_ = snap(rev, L"", {});
        runtime.tick();
        CHECK(view.frames.back().rows.size() == 1);
    }
    CHECK(view.frames.size() == 2);
    services.provider_->snap_ = snap(12, L"", {});
    runtime.tick();
    CHECK(view.frames.size() == 3);
    CHECK(view.frames.back().rows.empty());

    // 保存时即使没有候选、也没有下一轮 tick，底栏仍须同步两组快捷键。
    runtime.mutableSettings().toggle_key = {KeyCode::F5, true, false, false};
    runtime.mutableSettings().mode_key = {KeyCode::F6, false, true, true};
    runtime.applySettings(tmp);
    CHECK(view.frames.size() == 4);
    CHECK(formatHotkey(view.frames.back().toggle) == L"Ctrl+F5");
    CHECK(formatHotkey(view.frames.back().mode) == L"Alt+Shift+F6");
    services.provider_->snap_ = snap(13, L"nihao", {L"你好"});
    runtime.tick();
    runtime.mutableSettings().mode_key = {KeyCode::F8};
    runtime.applySettings(tmp);
    CHECK(view.frames.back().composition == L"nihao" && view.frames.back().rows.size() == 1);
    CHECK(view.frames.back().mode.key == KeyCode::F8);
    runtime.onHidePanel();
    runtime.applySettings(tmp);
    CHECK(!view.visible() && view.frames.size() == 6);
}
