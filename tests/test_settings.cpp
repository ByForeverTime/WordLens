#include "platform.hpp"
#include "test_util.hpp"
#include "wordbook.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace wordlens;
using namespace wordlens::platform;

namespace {

const std::filesystem::path kTmp = std::filesystem::temp_directory_path() / "wordlens_settings_test";

} // namespace

void test_settings_and_wordbook_template() {
    std::error_code ec;
    std::filesystem::remove_all(kTmp, ec);
    std::filesystem::create_directories(kTmp, ec);
    const auto ini = kTmp / "settings.json";
    const auto wb = kTmp / "user_wordbook.tsv";

    // 1. 用户单词本模板：默认无生效词条，包含示例注释与 UTF-8 BOM
    CHECK(UserWordbook::ensureFile(wb));
    CHECK(std::filesystem::exists(wb));
    std::ifstream in(wb, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string text = ss.str();
    CHECK(text.size() >= 3 &&
          static_cast<unsigned char>(text[0]) == 0xEF &&
          static_cast<unsigned char>(text[1]) == 0xBB &&
          static_cast<unsigned char>(text[2]) == 0xBF);
    CHECK(text.find("#zh2en\t视频") != std::string::npos);
    CHECK(text.find("#en2zh\tship") != std::string::npos);
    UserWordbook parsed;
    CHECK(parsed.load(wb));
    CHECK(parsed.empty()); // 示例都是注释，默认 0 条生效词条

    // 用户取消注释示例后应立即生效并覆盖内置释义
    std::ofstream out(wb, std::ios::binary | std::ios::trunc);
    out << "zh2en\t视频\tmy video; footage\n"
        << "en2zh\tship\t我的船\n";
    out.close();
    CHECK(parsed.load(wb));
    WordbookEntry e;
    CHECK(parsed.lookup(Direction::ZhToEn, L"视频", e));
    CHECK(e.gloss == L"my video; footage");
    CHECK(parsed.lookup(Direction::EnToZh, L"ship", e));
    CHECK(e.gloss == L"我的船");

    // 2. 设置持久化：默认值（日志关闭 + 路径为空）
    UiSettings def;
    CHECK(saveSettings(ini, def));
    UiSettings loaded;
    CHECK(loadSettings(ini, loaded));
    CHECK(!loaded.enable_log);
    CHECK(loaded.log_path.empty());
    CHECK(loaded.wordbook_path.empty());
    CHECK(loaded.toggle_key.key == KeyCode::F11 && !loaded.toggle_key.ctrl);
    CHECK(loaded.mode_key.key == KeyCode::F12 && !loaded.mode_key.alt);
    CHECK(loaded.tick_interval_ms == 80);
    CHECK(loaded.uia_poll_ms == 120);
    CHECK(loaded.uia_idle_ms == 300);
    CHECK(loaded.empty_hold_ticks == 3);
    CHECK(loaded.idle_clear_ms == 1500);
    CHECK(loaded.gloss_limit == 3);
    CHECK(loaded.log_level == 2 && loaded.log_max_kb == 512);
    CHECK(loaded.click_to_copy);
    CHECK(!loaded.auto_start);
    CHECK(loaded.opacity == 100);

    for (int i = 0; i < 12; ++i) {
        UiSettings input, actual;
        input.toggle_key = {KeyCode(int(KeyCode::F1) + i)};
        input.mode_key = {input.toggle_key.key, true, true, false};
        CHECK(saveSettings(ini, input));
        CHECK(loadSettings(ini, actual));
        CHECK(formatHotkey(actual.toggle_key) == L"F" + std::to_wstring(i + 1));
        CHECK(formatHotkey(actual.mode_key) == L"Ctrl+Alt+F" + std::to_wstring(i + 1));
    }

    // 3. 自定义配置（含修饰键与中文路径）保存后回读一致
    UiSettings custom;
    custom.enable_log = true;
    custom.log_path = L"C:\\WordLens Logs\\面板日志.log";
    custom.log_level = 3;
    custom.log_max_kb = 1024;
    custom.wordbook_path = L"C:\\我的词库\\自定义.tsv";
    custom.toggle_key = HotkeyBinding{KeyCode::F11, true, true, false};
    custom.mode_key = HotkeyBinding{KeyCode::F12, false, false, true};
    custom.tick_interval_ms = 120;
    custom.uia_poll_ms = 200;
    custom.uia_idle_ms = 500;
    custom.empty_hold_ticks = 5;
    custom.idle_clear_ms = 2200;
    custom.gloss_limit = 4;
    custom.panel_width = 520;
    custom.max_rows = 8;
    custom.click_to_copy = false;
    custom.auto_start = true;
    custom.opacity = 65;
    CHECK(saveSettings(ini, custom));
    UiSettings back;
    CHECK(loadSettings(ini, back));
    CHECK(back.enable_log);
    CHECK(back.log_path == custom.log_path);
    CHECK(back.log_level == 3 && back.log_max_kb == 1024);
    CHECK(back.wordbook_path == custom.wordbook_path);
    CHECK(back.toggle_key.key == KeyCode::F11 && back.toggle_key.ctrl && back.toggle_key.alt
          && !back.toggle_key.shift);
    CHECK(back.mode_key.key == KeyCode::F12 && back.mode_key.shift && !back.mode_key.ctrl);
    CHECK(back.tick_interval_ms == 120 && back.uia_poll_ms == 200 && back.uia_idle_ms == 500);
    CHECK(back.empty_hold_ticks == 5 && back.idle_clear_ms == 2200 && back.gloss_limit == 4);
    CHECK(back.panel_width == 520 && back.max_rows == 8);
    CHECK(!back.click_to_copy);
    CHECK(back.auto_start);
    CHECK(back.opacity == 65);

    // 4. 兼容旧配置（仅 "f11" / "f12"）与越界值钳制
    {
        std::ofstream legacy(ini, std::ios::binary | std::ios::trunc);
        legacy << "toggle_key=f11\nmode_key=f12\ntick_interval_ms=5\nempty_hold_ticks=99\n"
               << "transparent=1\n";
    }
    UiSettings compat;
    CHECK(loadSettings(ini, compat));
    CHECK(compat.toggle_key.key == KeyCode::F11 && !compat.toggle_key.ctrl);
    CHECK(compat.mode_key.key == KeyCode::F12 && !compat.mode_key.alt);
    CHECK(compat.tick_interval_ms == 30 && compat.empty_hold_ticks == 10);
    CHECK(compat.opacity == 85); // 旧版 transparent=1 映射为 85%

    // 5. 不透明度 50–100 边界与旧配置兼容优先级
    {
        std::ofstream edge(ini, std::ios::binary | std::ios::trunc);
        edge << "opacity=20\n";
    }
    UiSettings low;
    CHECK(loadSettings(ini, low));
    CHECK(low.opacity == 50);
    {
        std::ofstream edge(ini, std::ios::binary | std::ios::trunc);
        edge << "opacity=150\n";
    }
    UiSettings high;
    CHECK(loadSettings(ini, high));
    CHECK(high.opacity == 100);
    {
        std::ofstream edge(ini, std::ios::binary | std::ios::trunc);
        edge << "opacity=70\ntransparent=1\n";
    }
    UiSettings both;
    CHECK(loadSettings(ini, both));
    CHECK(both.opacity == 70); // 新键优先于旧布尔键
    {
        std::ofstream edge(ini, std::ios::binary | std::ios::trunc);
        edge << "idle_clear_ms=50\n";
    }
    UiSettings low_idle;
    CHECK(loadSettings(ini, low_idle));
    CHECK(low_idle.idle_clear_ms == 300);
    {
        std::ofstream edge(ini, std::ios::binary | std::ios::trunc);
        edge << "idle_clear_ms=99999\n";
    }
    UiSettings high_idle;
    CHECK(loadSettings(ini, high_idle));
    CHECK(high_idle.idle_clear_ms == 10000);

    std::filesystem::remove_all(kTmp, ec);
}
