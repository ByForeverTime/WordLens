#include "platform.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>

namespace wordlens::platform {
namespace {

std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::wstring utf8ToWide(const std::string& s) {
    std::wstring out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            out.push_back(static_cast<wchar_t>(c));
            ++i;
        } else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
            const unsigned int cp = ((c & 0x1Fu) << 6) |
                                    (static_cast<unsigned char>(s[i + 1]) & 0x3Fu);
            out.push_back(static_cast<wchar_t>(cp));
            i += 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
            const unsigned int cp = ((c & 0x0Fu) << 12) |
                                    ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 6) |
                                    (static_cast<unsigned char>(s[i + 2]) & 0x3Fu);
            out.push_back(static_cast<wchar_t>(cp));
            i += 3;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) {
            unsigned int cp = ((c & 0x07u) << 18) |
                              ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 12) |
                              ((static_cast<unsigned char>(s[i + 2]) & 0x3Fu) << 6) |
                              (static_cast<unsigned char>(s[i + 3]) & 0x3Fu);
            cp -= 0x10000u;
            out.push_back(static_cast<wchar_t>(0xD800u + (cp >> 10)));
            out.push_back(static_cast<wchar_t>(0xDC00u + (cp & 0x3FFu)));
            i += 4;
        } else {
            ++i;
        }
    }
    return out;
}

void appendUtf8(std::string& out, unsigned int cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

std::string wideToUtf8(const std::wstring& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned int cp = static_cast<unsigned int>(s[i]);
        if (sizeof(wchar_t) == 2 && cp >= 0xD800 && cp <= 0xDBFF && i + 1 < s.size()) {
            const unsigned int lo = static_cast<unsigned int>(s[++i]);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
            }
        }
        appendUtf8(out, cp);
    }
    return out;
}

// 支持 "f11" 及 "ctrl+alt+shift+f11" 形式
HotkeyBinding parseBinding(const std::string& s) {
    HotkeyBinding b;
    std::string k = lower(trim(s));
    const auto has = [&](const std::string& token) {
        const size_t p = k.find(token + "+");
        if (p == std::string::npos) return false;
        k.erase(p, token.size() + 1);
        return true;
    };
    b.ctrl = has("ctrl");
    b.alt = has("alt");
    b.shift = has("shift");
    k = trim(k);
    if (k == "f10") b.key = KeyCode::F10;
    else if (k == "f11") b.key = KeyCode::F11;
    else if (k == "f12") b.key = KeyCode::F12;
    else if (k.size() == 2 && k[0] == 'f' && k[1] >= '1' && k[1] <= '9') {
        b.key = static_cast<KeyCode>(0x70 + (k[1] - '0') - 1);
    }
    return b;
}

std::string bindingToString(const HotkeyBinding& b) {
    std::string s;
    if (b.ctrl) s += "ctrl+";
    if (b.alt) s += "alt+";
    if (b.shift) s += "shift+";
    const int v = static_cast<int>(b.key);
    if (v >= 0x70 && v <= 0x7B) s += "f" + std::to_string(v - 0x70 + 1);
    else s += "none";
    return s;
}

int parseIntClamped(const std::string& v, int lo, int hi, int def) {
    try {
        return std::clamp(std::stoi(v), lo, hi);
    } catch (...) {
        return def;
    }
}

} // namespace

std::wstring formatHotkey(const HotkeyBinding& b) {
    std::wstring s;
    if (b.ctrl) s += L"Ctrl+";
    if (b.alt) s += L"Alt+";
    if (b.shift) s += L"Shift+";
    const int v = static_cast<int>(b.key);
    if (v >= 0x70 && v <= 0x7B) s += L"F" + std::to_wstring(v - 0x70 + 1);
    else s += L"未设置";
    return s;
}

Palette resolvePalette(ThemePreference pref, bool system_dark) {
    const bool dark = (pref == ThemePreference::Dark) ||
                      (pref == ThemePreference::FollowSystem && system_dark);
    if (!dark) {
        return {0xFFFFFF, 0xF1F4F8, 0xB9C3D0, 0x0B0E12, 0x1E2732,
                0x54606D, 0x0B5CC4, 0xE3EAF3};
    }
    return {0x121418, 0x1A1E24, 0x3A424E, 0xF5F7FA, 0xDBE4F0,
            0x9AA5B3, 0x7FB3FF, 0x262C35};
}

bool loadSettings(const std::filesystem::path& path, UiSettings& out) {
    std::ifstream in(path);
    if (!in) return false;
    std::string line;
    bool has_opacity = false;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = lower(trim(line.substr(0, eq)));
        const std::string v = trim(line.substr(eq + 1));
        try {
            if (k == "theme") {
                out.theme = (v == "dark") ? ThemePreference::Dark
                          : (v == "light") ? ThemePreference::Light
                          : ThemePreference::FollowSystem;
            } else if (k == "layout") {
                out.layout = (v == "double") ? LayoutMode::DoubleLine : LayoutMode::SingleLine;
            } else if (k == "zh_font_pt") {
                out.zh_font_pt = parseIntClamped(v, 12, 22, out.zh_font_pt);
            } else if (k == "en_ratio") {
                out.en_ratio = std::clamp(std::stod(v), 0.7, 1.3);
            } else if (k == "show_numbers") {
                out.show_numbers = (v == "1" || lower(v) == "true");
            } else if (k == "opacity") {
                out.opacity = parseIntClamped(v, 50, 100, out.opacity);
                has_opacity = true;
            } else if (k == "transparent" && !has_opacity) {
                // 兼容旧版布尔半透明开关：未配置 opacity 时映射为 85%
                out.opacity = (v == "1" || lower(v) == "true") ? 85 : 100;
            } else if (k == "click_to_copy") {
                out.click_to_copy = (v == "1" || lower(v) == "true");
            } else if (k == "auto_start") {
                out.auto_start = (v == "1" || lower(v) == "true");
            } else if (k == "enable_log") {
                out.enable_log = (v == "1" || lower(v) == "true");
            } else if (k == "log_path") {
                out.log_path = utf8ToWide(v);
            } else if (k == "log_level") {
                out.log_level = parseIntClamped(v, 0, 3, out.log_level);
            } else if (k == "log_max_kb") {
                out.log_max_kb = parseIntClamped(v, 32, 4096, out.log_max_kb);
            } else if (k == "toggle_key") {
                out.toggle_key = parseBinding(v);
            } else if (k == "mode_key") {
                out.mode_key = parseBinding(v);
            } else if (k == "initial_mode") {
                out.initial_mode = (std::stoi(v) == 2) ? Mode::Prefix : Mode::Ime;
            } else if (k == "wordbook_path") {
                out.wordbook_path = utf8ToWide(v);
            } else if (k == "panel_width") {
                out.panel_width = parseIntClamped(v, 320, 700, out.panel_width);
            } else if (k == "max_rows") {
                out.max_rows = parseIntClamped(v, 3, 10, out.max_rows);
            } else if (k == "gloss_limit") {
                out.gloss_limit = parseIntClamped(v, 1, 6, out.gloss_limit);
            } else if (k == "tick_interval_ms") {
                out.tick_interval_ms = parseIntClamped(v, 30, 500, out.tick_interval_ms);
            } else if (k == "uia_poll_ms") {
                out.uia_poll_ms = parseIntClamped(v, 50, 1000, out.uia_poll_ms);
            } else if (k == "uia_idle_ms") {
                out.uia_idle_ms = parseIntClamped(v, 100, 2000, out.uia_idle_ms);
            } else if (k == "empty_hold_ticks") {
                out.empty_hold_ticks = parseIntClamped(v, 1, 10, out.empty_hold_ticks);
            } else if (k == "idle_clear_ms") {
                out.idle_clear_ms = parseIntClamped(v, 300, 10000, out.idle_clear_ms);
            } else if (k == "panel_x") {
                out.panel_x = std::stoi(v);
            } else if (k == "panel_y") {
                out.panel_y = std::stoi(v);
            }
        } catch (...) {
            // 忽略非法值，保留默认
        }
    }
    return true;
}

bool saveSettings(const std::filesystem::path& path, const UiSettings& s) {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    out << "# WordLens settings\n";
    out << "theme=" << (s.theme == ThemePreference::Light ? "light"
                      : s.theme == ThemePreference::Dark ? "dark" : "follow") << "\n";
    out << "layout=" << (s.layout == LayoutMode::DoubleLine ? "double" : "single") << "\n";
    out << "zh_font_pt=" << s.zh_font_pt << "\n";
    out << "en_ratio=" << s.en_ratio << "\n";
    out << "show_numbers=" << (s.show_numbers ? 1 : 0) << "\n";
    out << "opacity=" << std::clamp(s.opacity, 50, 100) << "\n";
    out << "click_to_copy=" << (s.click_to_copy ? 1 : 0) << "\n";
    out << "auto_start=" << (s.auto_start ? 1 : 0) << "\n";
    out << "enable_log=" << (s.enable_log ? 1 : 0) << "\n";
    out << "log_path=" << wideToUtf8(s.log_path) << "\n";
    out << "log_level=" << s.log_level << "\n";
    out << "log_max_kb=" << s.log_max_kb << "\n";
    out << "toggle_key=" << bindingToString(s.toggle_key) << "\n";
    out << "mode_key=" << bindingToString(s.mode_key) << "\n";
    out << "initial_mode=" << (s.initial_mode == Mode::Prefix ? 2 : 1) << "\n";
    out << "wordbook_path=" << wideToUtf8(s.wordbook_path) << "\n";
    out << "panel_width=" << s.panel_width << "\n";
    out << "max_rows=" << s.max_rows << "\n";
    out << "gloss_limit=" << s.gloss_limit << "\n";
    out << "tick_interval_ms=" << s.tick_interval_ms << "\n";
    out << "uia_poll_ms=" << s.uia_poll_ms << "\n";
    out << "uia_idle_ms=" << s.uia_idle_ms << "\n";
    out << "empty_hold_ticks=" << s.empty_hold_ticks << "\n";
    out << "idle_clear_ms=" << std::clamp(s.idle_clear_ms, 300, 10000) << "\n";
    out << "panel_x=" << s.panel_x << "\n";
    out << "panel_y=" << s.panel_y << "\n";
    out.close();
    return static_cast<bool>(out);
}

} // namespace wordlens::platform
