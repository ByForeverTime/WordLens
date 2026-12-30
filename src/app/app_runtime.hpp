#pragma once

// 可移植应用编排：持有核心状态机、词典、翻译器与平台抽象，
// 平台层（Win / 未来 macOS）只需实现 IOverlayView 与 IPlatformServices。
#include <atomic>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "dictionary.hpp"
#include "ime_adapter.hpp"
#include "platform.hpp"
#include "state_machine.hpp"
#include "translator.hpp"
#include "types.hpp"
#include "ui_stability.hpp"
#include "wordbook.hpp"

namespace wordlens::app {

class AppRuntime {
public:
    AppRuntime(platform::IOverlayView& view, platform::IPlatformServices& services,
               const platform::UiSettings& settings);
    ~AppRuntime();

    // 启动后台加载词典、创建候选 Provider、注册热键与托盘；非阻塞
    bool init(const std::filesystem::path& data_dir, const std::filesystem::path& dict_dir);
    // 唯一调度链调用：非阻塞取快照/字母流 → 查词 → 渲染
    void tick();
    // 设置保存后同步运行时参数（单词本路径、空候选确认次数等）
    void applySettings(const std::filesystem::path& data_dir);

    void onToggleEnabled();
    void onToggleMode();
    void onHidePanel();                 // 顶栏 ×：仅隐藏面板
    void onShowPanel();                 // F11 开启 / 托盘「显示」
    void onCopyRow(size_t row_index);
    void onSettings();                  // 平台层打开设置窗口
    void setSettingsCallback(std::function<void()> cb) { on_settings_cb_ = std::move(cb); }
    void onLetter(wchar_t ch);
    void onBackspace();
    void onClearLetters();

    AppController& controller() noexcept { return controller_; }
    const platform::UiSettings& settings() const noexcept { return settings_; }
    platform::UiSettings& mutableSettings() noexcept { return settings_; }
    bool dictReady() const noexcept { return dict_ready_.load(); }

private:
    // 首次开启功能时才后台加载词典，避免常驻空载内存与启动 CPU 峰值
    void ensureDictionaryLoaded();
    void loadDictionaryAsync(const std::filesystem::path& dict_dir);
    void reloadWordbook(const std::filesystem::path& data_dir);
    void clearHeldRows();

    platform::IOverlayView& view_;
    platform::IPlatformServices& services_;
    platform::UiSettings settings_;
    AppController controller_;
    UserWordbook wordbook_;
    std::unique_ptr<ICandidateProvider> provider_;
    ProviderLifecycle provider_lifecycle_;
    void syncProvider();

    std::filesystem::path dict_dir_;
    std::atomic<bool> dict_requested_{false};
    std::mutex dict_mu_;
    std::shared_ptr<LocalDictionary> dict_;
    std::shared_ptr<Translator> translator_;
    std::atomic<bool> dict_ready_{false};
    std::thread loader_;

    std::function<void()> on_settings_cb_;
    bool panel_hidden_ = false;
    std::vector<DisplayRow> current_rows_;
    std::wstring current_composition_;
    std::wstring last_render_key_;
    // 输入停止 / 用户选词完成后，翻译内容保留 3s 再清空
    static constexpr double kIdleClearSeconds = 3.0;
};

} // namespace wordlens::app
