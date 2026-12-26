#include "platform.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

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

KeyCode parseKey(const std::string& s) {
    const std::string k = lower(trim(s));
    if (k == "f11") return KeyCode::F11;
    if (k == "f12") return KeyCode::F12;
    if (k.size() == 2 && k[0] == 'f' && std::isdigit(static_cast<unsigned char>(k[1]))) {
        return static_cast<KeyCode>(0x70 + (k[1] - '0') - 1);
    }
    return KeyCode::None;
}

std::string keyName(KeyCode k) {
    const int v = static_cast<int>(k);
    if (v >= 0x70 && v <= 0x7B) return "f" + std::to_string(v - 0x70 + 1);
    return "f11";
}

} // namespace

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
                out.zh_font_pt = std::clamp(std::stoi(v), 12, 22);
            } else if (k == "en_ratio") {
                out.en_ratio = std::clamp(std::stod(v), 0.7, 1.3);
            } else if (k == "show_numbers") {
                out.show_numbers = (v == "1" || lower(v) == "true");
            } else if (k == "transparent") {
                out.transparent = (v == "1" || lower(v) == "true");
            } else if (k == "enable_log") {
                out.enable_log = (v == "1" || lower(v) == "true");
            } else if (k == "toggle_key") {
                out.toggle_key.key = parseKey(v);
            } else if (k == "mode_key") {
                out.mode_key.key = parseKey(v);
            } else if (k == "initial_mode") {
                out.initial_mode = (std::stoi(v) == 2) ? Mode::Prefix : Mode::Ime;
            } else if (k == "panel_width") {
                out.panel_width = std::clamp(std::stoi(v), 320, 700);
            } else if (k == "max_rows") {
                out.max_rows = std::clamp(std::stoi(v), 3, 10);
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
    out << "transparent=" << (s.transparent ? 1 : 0) << "\n";
    out << "enable_log=" << (s.enable_log ? 1 : 0) << "\n";
    out << "toggle_key=" << keyName(s.toggle_key.key) << "\n";
    out << "mode_key=" << keyName(s.mode_key.key) << "\n";
    out << "initial_mode=" << (s.initial_mode == Mode::Prefix ? 2 : 1) << "\n";
    out << "panel_width=" << s.panel_width << "\n";
    out << "max_rows=" << s.max_rows << "\n";
    out << "panel_x=" << s.panel_x << "\n";
    out << "panel_y=" << s.panel_y << "\n";
    return static_cast<bool>(out);
}

} // namespace wordlens::platform
