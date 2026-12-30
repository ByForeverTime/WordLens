#include "app_runtime.hpp"

#include <algorithm>
#include <iostream>

namespace wordlens::app {

AppRuntime::AppRuntime(platform::IOverlayView& view,
                       platform::IPlatformServices& services,
                       const platform::UiSettings& settings)
    : view_(view), services_(services), settings_(settings),
      controller_(true, settings.initial_mode, true) {}

AppRuntime::~AppRuntime() {
    if (provider_) provider_->stop();
    if (loader_.joinable()) loader_.join();
}

bool AppRuntime::init(const std::filesystem::path& data_dir,
                      const std::filesystem::path& dict_dir) {
    std::error_code ec;
    std::filesystem::create_directories(data_dir, ec);

    // 用户单词本：若不存在则创建带示例注释的空模板；命中即短路
    reloadWordbook(data_dir);

    platform::PanelCallbacks panel_cb;
    panel_cb.on_copy_row = [this](size_t i) { onCopyRow(i); };
    panel_cb.on_hide = [this]() { onHidePanel(); };
    panel_cb.on_settings = [this]() { onSettings(); };
    panel_cb.on_move = [this, data_dir](int x, int y) {
        settings_.panel_x = x;
        settings_.panel_y = y;
        platform::saveSettings(data_dir / "settings.json", settings_);
    };
    view_.init(panel_cb, settings_);

    platform::TrayCallbacks tray_cb;
    tray_cb.on_toggle_enabled = [this]() { onToggleEnabled(); };
    tray_cb.on_toggle_mode = [this]() { onToggleMode(); };
    tray_cb.on_settings = [this]() { onSettings(); };
    tray_cb.on_quit = [this]() { services_.quit(); };
    services_.initTray(tray_cb);

    if (!services_.registerHotkey(settings_.toggle_key, 0) ||
        !services_.registerHotkey(settings_.mode_key, 1)) {
        services_.showNotice(L"热键注册失败（可能被其他程序占用），请在设置中自定义");
    }

    services_.startInputMonitor(
        [this](wchar_t ch) { onLetter(ch); },
        [this]() { onBackspace(); },
        [this]() { onClearLetters(); });

    provider_ = services_.createCandidateProvider();
    if (provider_) provider_->init(ProviderContext{});

    dict_dir_ = dict_dir; // 词典后台加载，面板先显示等待帧
    controller_.setEmptyHoldTicks(static_cast<size_t>(settings_.empty_hold_ticks));
    // 默认启动即显示主面板（而不是最小化到托盘）；F11 可随时隐藏并停用功能
    onShowPanel();
    ensureDictionaryLoaded();
    return true;
}

void AppRuntime::reloadWordbook(const std::filesystem::path& data_dir) {
    const std::filesystem::path wb_path = settings_.wordbook_path.empty()
        ? (data_dir / "user_wordbook.tsv")
        : std::filesystem::path(settings_.wordbook_path);
    if (UserWordbook::ensureFile(wb_path)) {
        wordbook_.clear();
        wordbook_.load(wb_path);
    }
}

void AppRuntime::applySettings(const std::filesystem::path& data_dir) {
    controller_.setEmptyHoldTicks(static_cast<size_t>(settings_.empty_hold_ticks));
    reloadWordbook(data_dir);
    clearHeldRows();
}

void AppRuntime::clearHeldRows() {
    current_rows_.clear();
    current_composition_.clear();
    last_render_key_.clear();
    // 立即更新底栏，不等待下一次输入，也不额外消费候选快照。
    if (controller_.enabled() && !panel_hidden_ && view_.visible()) {
        view_.render(current_rows_, current_composition_, controller_.mode(), settings_, services_.isSystemDark());
    }
}

void AppRuntime::ensureDictionaryLoaded() {
    if (dict_requested_.exchange(true)) return;
    loadDictionaryAsync(dict_dir_);
}

void AppRuntime::loadDictionaryAsync(const std::filesystem::path& dict_dir) {
    loader_ = std::thread([this, dict_dir]() {
        auto dict = std::make_shared<LocalDictionary>();
        const auto cedict = dict_dir / "cedict.txt";
        const auto ecdict = dict_dir / "ecdict.csv";
        if (std::filesystem::exists(cedict)) dict->loadCcCedict(cedict);
        if (std::filesystem::exists(ecdict)) dict->loadEcdictCsv(ecdict);
        if (dict->zhEntryCount() > 0 || dict->enEntryCount() > 0) dict->buildPrefixIndex();
        auto tr = std::make_shared<Translator>(*dict, &wordbook_);
        {
            std::lock_guard<std::mutex> lk(dict_mu_);
            dict_ = std::move(dict);
            translator_ = std::move(tr);
        }
        dict_ready_.store(true);
    });
}

void AppRuntime::syncProvider() {
    if (!provider_) return;
    const ProviderAction action = provider_lifecycle_.sync(controller_.enabled(), controller_.mode());
    if (action == ProviderAction::Start) {
        services_.logDiag(L"[app] provider start");
        provider_->start();
    } else if (action == ProviderAction::Stop) {
        services_.logDiag(L"[app] provider stop");
        provider_->stop();
    }
}

void AppRuntime::onToggleEnabled() {
    const bool now = controller_.toggleEnabled();
    clearHeldRows();
    services_.logDiag(now ? L"[app] F11 -> enabled" : L"[app] F11 -> disabled");
    if (now) {
        ensureDictionaryLoaded();
        onShowPanel();
    } else {
        view_.hide();
    }
    // Provider 启停由 80ms tick 中的 ProviderLifecycle 统一驱动，
    // 热键回调保持微秒级，避免同步 join 后台线程导致界面卡死。
}

void AppRuntime::onToggleMode() {
    const Mode m = controller_.toggleMode();
    clearHeldRows();
    services_.logDiag(m == Mode::Ime ? L"[app] F12 -> mode Ime" : L"[app] F12 -> mode Prefix");
    if (controller_.enabled()) onShowPanel();
    else {
        services_.showNotice(m == Mode::Ime ? L"已切换：模式一（IME 候选翻译）"
                                            : L"已切换：模式二（英文前缀补全）");
    }
}

void AppRuntime::onShowPanel() {
    services_.logDiag(L"[app] show panel");
    panel_hidden_ = false;
    view_.show();
    clearHeldRows();
}

void AppRuntime::onHidePanel() {
    services_.logDiag(L"[app] hide panel (top-right X)");
    panel_hidden_ = true;
    view_.hide();
    clearHeldRows();
}

void AppRuntime::onCopyRow(size_t row_index) {
    if (row_index >= current_rows_.size()) return;
    const auto& row = current_rows_[row_index];
    const std::wstring text = row.gloss == L"—" ? row.source_text : row.gloss;
    if (!text.empty()) services_.setClipboard(text);
}

void AppRuntime::onSettings() {
    if (on_settings_cb_) on_settings_cb_();
}

void AppRuntime::onLetter(wchar_t ch) {
    if (!controller_.shouldCollectLetters()) return;
    controller_.feedLetter(ch);
}

void AppRuntime::onBackspace() {
    if (!controller_.shouldCollectLetters()) return;
    controller_.backspace();
}

void AppRuntime::onClearLetters() {
    controller_.clearLetters();
}

void AppRuntime::tick() {
    syncProvider();
    if (!controller_.enabled() || panel_hidden_) return;

    std::shared_ptr<Translator> tr;
    {
        std::lock_guard<std::mutex> lk(dict_mu_);
        tr = translator_;
    }
    std::vector<DisplayRow> rows;
    std::wstring composition;
    const Mode mode = controller_.mode();

    if (mode == Mode::Ime && tr) {
        // 先喂入最新快照做内容级去重，再从稳定后的 currentSnapshot() 渲染。
        // 绝不能只在 acceptCandidateSnapshot() 返回 true 时才填 rows：
        // 内容未变返回 false 时会把 rows 留空并计算出新的渲染 key，导致
        // 「翻译刚出现就被下一轮 tick 刷成空白」。
        if (provider_) {
            controller_.acceptCandidateSnapshot(provider_->poll());
        }
        const auto& stable = controller_.currentSnapshot();
        composition = stable.composition;
        rows = tr->renderIme(stable, static_cast<size_t>(settings_.max_rows),
                             static_cast<size_t>(settings_.gloss_limit));
    } else if (mode == Mode::Prefix) {
        composition = controller_.letters();
        if (!composition.empty() && tr) {
            rows = tr->renderPrefix(composition, static_cast<size_t>(settings_.max_rows),
                                    static_cast<size_t>(settings_.gloss_limit));
        }
    }

    // Win 端：输入法候选窗仍在（用户还在选词）时绝不因计时清空翻译；
    // 选词完成（候选窗关闭 / 定稿键）或输入停止后，达到 idle_clear_ms（默认 1500ms）
    // 才清空翻译与输入串。
    const bool ime_composing = mode == Mode::Ime && services_.imeComposing();
    const double idle_sec = services_.secondsSinceLastInput();
    const double idle_clear_sec = std::max(0.05, settings_.idle_clear_ms / 1000.0);
    if (!ime_composing && idle_sec >= idle_clear_sec) {
        rows.clear();
        composition.clear();
    } else if (rows.empty() && !current_rows_.empty()) {
        rows = current_rows_;
        composition = current_composition_;
    }

    std::wstring key = (mode == Mode::Ime ? L"1|" : L"2|") + composition;
    for (const auto& r : rows) {
        key += L"\x1F" + r.source_text + L"\x1F" + r.gloss + L"\x1F" + r.tag;
    }
    if (key == last_render_key_) return;
    last_render_key_ = std::move(key);
    current_rows_ = std::move(rows);
    current_composition_ = std::move(composition);
    services_.logDiag(L"[app] render rows=" + std::to_wstring(current_rows_.size()) +
                      L" comp=" + current_composition_ +
                      (mode == Mode::Ime ? L" (Ime)" : L" (Prefix)"));
    view_.render(current_rows_, current_composition_, mode, settings_,
                 services_.isSystemDark());
}

} // namespace wordlens::app
