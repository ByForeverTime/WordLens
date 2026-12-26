#include "wordbook.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace wordlens {
namespace {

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

std::wstring asciiLowerW(const std::wstring& s) {
    std::wstring out = s;
    for (wchar_t& c : out) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    }
    return out;
}

std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : line) {
        if (c == '\t') {
            out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    out.push_back(cur);
    return out;
}

} // namespace

std::wstring UserWordbook::makeKey(Direction dir, const std::wstring& word) {
    if (dir == Direction::EnToZh) {
        return L"en|" + asciiLowerW(word);
    }
    return L"zh|" + word;
}

void UserWordbook::set(Direction dir, const std::wstring& word, const std::wstring& gloss,
                       const std::wstring& note) {
    if (word.empty() || gloss.empty()) return;
    entries_[makeKey(dir, word)] = WordbookEntry{word, gloss, note};
}

bool UserWordbook::remove(Direction dir, const std::wstring& word) {
    return entries_.erase(makeKey(dir, word)) > 0;
}

bool UserWordbook::lookup(Direction dir, const std::wstring& word, WordbookEntry& out) const {
    auto it = entries_.find(makeKey(dir, word));
    if (it == entries_.end()) return false;
    out = it->second;
    return true;
}

bool UserWordbook::contains(Direction dir, const std::wstring& word) const {
    return entries_.find(makeKey(dir, word)) != entries_.end();
}

std::vector<WordbookEntry> UserWordbook::prefixLookup(const std::wstring& prefix,
                                                      size_t limit) const {
    std::vector<WordbookEntry> out;
    if (prefix.empty() || limit == 0) return out;
    const std::wstring p = asciiLowerW(prefix);
    for (wchar_t ch : p) {
        if (!((ch >= L'a' && ch <= L'z') || ch == L'-')) return out;
    }
    for (const auto& kv : entries_) {
        if (kv.first.compare(0, 3, L"en|") != 0) continue;
        const std::wstring& w = kv.second.word;
        if (asciiLowerW(w).compare(0, p.size(), p) == 0) {
            out.push_back(kv.second);
        }
    }
    std::sort(out.begin(), out.end(), [](const WordbookEntry& a, const WordbookEntry& b) {
        if (a.word.size() != b.word.size()) return a.word.size() < b.word.size();
        return a.word < b.word;
    });
    if (out.size() > limit) out.resize(limit);
    return out;
}

void UserWordbook::loadFromText(const std::string& utf8_text) {
    entries_.clear();
    std::istringstream in(utf8_text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        // 跳过 UTF-8 BOM
        if (line.size() >= 3 &&
            static_cast<unsigned char>(line[0]) == 0xEF &&
            static_cast<unsigned char>(line[1]) == 0xBB &&
            static_cast<unsigned char>(line[2]) == 0xBF) {
            line.erase(0, 3);
        }
        const auto cols = splitTabs(line);
        if (cols.size() < 3) continue;
        const Direction dir = (cols[0] == "zh2en") ? Direction::ZhToEn
                            : (cols[0] == "en2zh") ? Direction::EnToZh : Direction::ZhToEn;
        if (cols[0] != "zh2en" && cols[0] != "en2zh") continue;
        const std::wstring word = utf8ToWide(cols[1]);
        const std::wstring gloss = utf8ToWide(cols[2]);
        if (word.empty() || gloss.empty()) continue;
        const std::wstring note = cols.size() > 3 ? utf8ToWide(cols[3]) : L"";
        entries_[makeKey(dir, word)] = WordbookEntry{word, gloss, note};
    }
}

std::string UserWordbook::saveToText() const {
    std::vector<std::wstring> keys;
    keys.reserve(entries_.size());
    for (const auto& kv : entries_) keys.push_back(kv.first);
    std::sort(keys.begin(), keys.end());

    std::string out = "# wordlens user wordbook (UTF-8 TSV): dir\\tword\\tgloss[\\tnote]\n";
    for (const auto& key : keys) {
        const auto& e = entries_.at(key);
        const bool is_en = key.compare(0, 3, L"en|") == 0;
        out += is_en ? "en2zh\t" : "zh2en\t";
        out += wideToUtf8(e.word) + "\t" + wideToUtf8(e.gloss);
        if (!e.note.empty()) out += "\t" + wideToUtf8(e.note);
        out += "\n";
    }
    return out;
}

bool UserWordbook::load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    loadFromText(ss.str());
    return true;
}

bool UserWordbook::save(const std::filesystem::path& path) const {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    const std::string text = saveToText();
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    return static_cast<bool>(out);
}

std::string UserWordbook::templateText() {
    // UTF-8 BOM 方便 Windows 记事本正确识别中文；示例全部注释，默认 0 条生效词条
    std::string out = "\xEF\xBB\xBF";
    out +=
        "# WordLens 用户单词本 (UTF-8 TSV)\n"
        "# 优先级最高：命中下面的词条时直接显示自定义释义，覆盖内置词典。\n"
        "# 每行格式：方向<Tab>词语<Tab>释义[<Tab>备注]\n"
        "#   方向二选一：zh2en = 中文候选显示英文，en2zh = 英文显示中文\n"
        "#   列之间必须用 Tab 分隔（不要用空格），以 # 开头的行是注释。\n"
        "#\n"
        "# 下面是示例：删掉行首的 # 即可生效；也可以直接覆盖内置词的释义。\n"
        "#zh2en\t视频\tvideo; footage\t替换默认翻译\n"
        "#zh2en\t适配\tadapt; compatible\t自定义多个候选释义\n"
        "#en2zh\tship\t船，舰；运输\t覆盖内置释义\n"
        "#\n"
        "# 修改保存后回到 WordLens 点击设置「保存」即可立即生效（无需重启）。\n";
    return out;
}

bool UserWordbook::ensureFile(const std::filesystem::path& path) {
    std::error_code ec;
    if (path.empty()) return false;
    if (std::filesystem::exists(path, ec)) return true;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    const std::string text = templateText();
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    return static_cast<bool>(out);
}

} // namespace wordlens
