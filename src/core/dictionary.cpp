#include "dictionary.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <sstream>
#include <unordered_set>

namespace wordlens {
namespace {

std::wstring utf8ToWide(const std::string& s) {
    // 纯 ASCII 快速路径（英文单词、词频数字等占绝大多数）
    bool ascii = true;
    for (unsigned char c : s) {
        if (c >= 0x80) { ascii = false; break; }
    }
    if (ascii) return std::wstring(s.begin(), s.end());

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
            ++i; // 跳过非法字节
        }
    }
    return out;
}

std::wstring trimW(const std::wstring& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned int>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned int>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

// 去掉释义中的 (...) 与 [...] 括注（如 "(计算机) video" -> "video"）
std::wstring cleanGloss(const std::wstring& s) {
    std::wstring out;
    out.reserve(s.size());
    int depth = 0;
    for (wchar_t ch : s) {
        if (ch == L'(' || ch == L'[') {
            ++depth;
        } else if ((ch == L')' || ch == L']') && depth > 0) {
            --depth;
        } else if (depth == 0) {
            out.push_back(ch);
        }
    }
    return trimW(out);
}

std::string asciiLower(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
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

bool isAsciiWord(const std::string& s, size_t min_len = 2, size_t max_len = 40) {
    if (s.size() < min_len || s.size() > max_len) return false;
    for (char c : s) {
        const unsigned char u = static_cast<unsigned char>(c);
        const bool ok = (u >= 'a' && u <= 'z') || c == '-' || c == '\'';
        if (!ok) return false;
    }
    return true;
}

// 解析一行 CSV，支持双引号包围字段与 "" 转义
std::vector<std::string> splitCsvLine(const std::string& line) {
    std::vector<std::string> fields;
    std::string cur;
    bool in_quotes = false;
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (in_quotes) {
            if (c == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') {
                    cur.push_back('"');
                    ++i;
                } else {
                    in_quotes = false;
                }
            } else {
                cur.push_back(c);
            }
        } else {
            if (c == '"') {
                in_quotes = true;
            } else if (c == ',') {
                fields.push_back(cur);
                cur.clear();
            } else {
                cur.push_back(c);
            }
        }
    }
    fields.push_back(cur);
    return fields;
}

// 复用固定字段数组解析 CSV 行，避免每行分配 vector<string>（语义与 splitCsvLine 一致）
size_t splitCsvInto(const std::string& line, std::string* fields, size_t max_fields) {
    size_t count = 0;
    bool in_quotes = false;
    if (count < max_fields) fields[count].clear();
    auto field = [&]() -> std::string& {
        return fields[count < max_fields ? count : max_fields - 1];
    };
    for (size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (in_quotes) {
            if (c == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') {
                    field().push_back('"');
                    ++i;
                } else {
                    in_quotes = false;
                }
            } else {
                field().push_back(c);
            }
        } else if (c == '"') {
            in_quotes = true;
        } else if (c == ',') {
            ++count;
            if (count < max_fields) fields[count].clear();
        } else {
            field().push_back(c);
        }
    }
    return count + 1;
}

int64_t parseInt64(const std::string& s) {
    // 纯 ASCII 整数解析，避免每行 3 次 std::wstring + std::stoll 分配
    int64_t val = 0;
    size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    const bool neg = (i < s.size() && s[i] == '-');
    if (neg) ++i;
    bool any = false;
    for (; i < s.size() && s[i] >= '0' && s[i] <= '9'; ++i) {
        val = val * 10 + (s[i] - '0');
        any = true;
    }
    return any ? (neg ? -val : val) : 0;
}

std::vector<std::wstring> splitDefinitions(const std::wstring& raw) {
    // ECDICT translation 中常见字面 "\n" 或真实换行
    std::wstring s;
    s.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == L'\\' && i + 1 < raw.size() && raw[i + 1] == L'n') {
            s.push_back(L';');
            ++i;
        } else if (raw[i] == L'\n' || raw[i] == L'\r') {
            s.push_back(L';');
        } else {
            s.push_back(raw[i]);
        }
    }
    std::vector<std::wstring> result;
    std::wstring cur;
    for (wchar_t ch : s) {
        if (ch == L';' || ch == L'/') {
            const auto cleaned = cleanGloss(cur);
            if (!cleaned.empty()) result.push_back(cleaned);
            cur.clear();
        } else {
            cur.push_back(ch);
        }
    }
    const auto cleaned = cleanGloss(cur);
    if (!cleaned.empty()) result.push_back(cleaned);
    return result;
}

double freqScore(int64_t frq, int64_t bnc, int collins) {
    const double f = frq > 0 ? std::min(1.0, std::log10(static_cast<double>(frq) + 1.0) / 6.0) : 0.0;
    const double b = bnc > 0 ? std::min(1.0, std::log10(static_cast<double>(bnc) + 1.0) / 6.0) : 0.0;
    const double c = std::min(1.0, collins / 5.0);
    return 0.6 * f + 0.25 * b + 0.15 * c;
}

} // namespace

namespace {
// 一次性按文件大小读入，避免 stringstream 多次扩容与拷贝峰值
bool readWholeFile(const std::filesystem::path& path, std::string& out) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return false;
    const std::streamoff sz = in.tellg();
    if (sz < 0) return false;
    out.resize(static_cast<size_t>(sz));
    in.seekg(0, std::ios::beg);
    return static_cast<std::streamoff>(in.read(&out[0], sz).gcount()) == sz;
}
} // namespace

bool LocalDictionary::loadCcCedict(const std::filesystem::path& path) {
    std::string text;
    if (!readWholeFile(path, text)) return false;
    loadCcCedictText(text);
    return true;
}

bool LocalDictionary::loadEcdictCsv(const std::filesystem::path& path) {
    std::string text;
    if (!readWholeFile(path, text)) return false;
    loadEcdictCsvText(text);
    return true;
}

void LocalDictionary::loadCcCedictText(const std::string& utf8_text) {
    std::istringstream in(utf8_text);
    std::string line;
    zh_to_en_.reserve(130000);
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;

        const size_t sp = line.find(' ');
        if (sp == std::string::npos) continue;
        // CC-CEDICT 格式为「繁体 简体 [拼音] /释义/」，取第二个字段（简体）作为查询 key
        const size_t sp2 = line.find(' ', sp + 1);
        if (sp2 == std::string::npos) continue;
        const std::wstring simp = utf8ToWide(line.substr(sp + 1, sp2 - sp - 1));
        const size_t lb = line.find('[');
        const size_t rb = line.find(']', lb == std::string::npos ? 0 : lb);
        if (lb == std::string::npos || rb == std::string::npos || rb <= lb) continue;

        const size_t slash = line.find('/', rb + 1);
        if (slash == std::string::npos) continue;
        const std::wstring defs_raw = utf8ToWide(line.substr(slash + 1));
        auto defs = splitDefinitions(defs_raw);
        if (defs.empty()) continue;

        auto& slot = zh_to_en_[simp];
        for (auto& d : defs) {
            if (std::find(slot.begin(), slot.end(), d) == slot.end()) {
                slot.push_back(std::move(d));
            }
        }
    }
}

void LocalDictionary::loadEcdictCsvText(const std::string& utf8_text) {
    std::istringstream in(utf8_text);
    std::string line;
    constexpr size_t kMaxCols = 16;
    std::string fields[kMaxCols];
    const std::string empty_field;
    if (!std::getline(in, line)) return; // 表头
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const size_t header_count = splitCsvInto(line, fields, kMaxCols);
    auto col = [&](const char* name) -> int {
        for (size_t i = 0; i < header_count; ++i) {
            if (asciiLower(fields[i]) == name) return static_cast<int>(i);
        }
        return -1;
    };
    const int ci_word = col("word");
    const int ci_phonetic = col("phonetic");
    const int ci_definition = col("definition");
    const int ci_translation = col("translation");
    const int ci_bnc = col("bnc");
    const int ci_frq = col("frq");
    const int ci_collins = col("collins");
    const int ci_exchange = col("exchange");
    if (ci_word < 0 || ci_translation < 0) return;

    // 预分配避免反复 rehash 带来的峰值内存与 CPU 抖动
    en_entries_.reserve(420000);
    lemma_map_.reserve(220000);

    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        const size_t field_count = splitCsvInto(line, fields, kMaxCols);
        auto get = [&](int idx) -> const std::string& {
            return (idx >= 0 && static_cast<size_t>(idx) < field_count)
                       ? fields[static_cast<size_t>(idx)] : empty_field;
        };
        const std::string word = asciiLower(get(ci_word));
        if (!isAsciiWord(word, 2, 40)) continue;

        EnEntry entry;
        entry.phonetic = utf8ToWide(get(ci_phonetic));
        entry.zh_defs = splitDefinitions(utf8ToWide(get(ci_translation)));
        if (entry.zh_defs.empty()) {
            entry.zh_defs = splitDefinitions(utf8ToWide(get(ci_definition)));
        }
        entry.frq = ci_frq >= 0 ? parseInt64(get(ci_frq)) : 0;
        entry.bnc = ci_bnc >= 0 ? parseInt64(get(ci_bnc)) : 0;
        entry.collins = ci_collins >= 0 ? static_cast<int>(parseInt64(get(ci_collins))) : 0;

        en_entries_[utf8ToWide(word)] = std::move(entry);

        // ECDICT exchange: "ships:p / shipped:d / shipping:i" -> 变形映射到原型 word
        const std::string& exchange = get(ci_exchange);
        std::istringstream ess(exchange);
        std::string token;
        while (std::getline(ess, token, '/')) {
            const size_t colon = token.find(':');
            std::string form = asciiLower(colon == std::string::npos ? token : token.substr(0, colon));
            // 去掉前后空白
            const size_t b = form.find_first_not_of(" \t");
            if (b == std::string::npos) continue;
            const size_t e = form.find_last_not_of(" \t");
            form = form.substr(b, e - b + 1);
            if (!form.empty() && form != word) {
                lemma_map_[utf8ToWide(form)] = utf8ToWide(word);
            }
        }
    }
}

void LocalDictionary::buildPrefixIndex() {
    prefix_words_.clear();
    prefix_words_.reserve(en_entries_.size());
    for (const auto& kv : en_entries_) {
        const std::wstring& w = kv.first;
        std::string ascii;
        ascii.reserve(w.size());
        bool ok = true;
        for (wchar_t ch : w) {
            if (ch < 0 || ch > 127) { ok = false; break; }
            ascii.push_back(static_cast<char>(ch));
        }
        if (ok && isAsciiWord(ascii, 2, 20)) {
            prefix_words_.push_back(std::move(ascii));
        }
    }
    std::sort(prefix_words_.begin(), prefix_words_.end());
    prefix_words_.erase(std::unique(prefix_words_.begin(), prefix_words_.end()), prefix_words_.end());
}

const EnEntry* LocalDictionary::findEnEntry(const std::wstring& en) const {
    const auto key = asciiLowerW(en);
    auto it = en_entries_.find(key);
    if (it != en_entries_.end()) return &it->second;
    auto lemma = lemma_map_.find(key);
    if (lemma != lemma_map_.end()) {
        it = en_entries_.find(lemma->second);
        if (it != en_entries_.end()) return &it->second;
    }
    return nullptr;
}

std::vector<GlossEntry> LocalDictionary::lookupZhToEn(const std::wstring& zh, size_t limit) const {
    std::vector<GlossEntry> out;
    auto it = zh_to_en_.find(zh);
    if (it == zh_to_en_.end()) return out;
    std::unordered_set<std::wstring> seen;
    for (const auto& def : it->second) {
        if (def.empty() || !seen.insert(def).second) continue;
        // 用英文释义首词的词频做轻量排序
        std::wstring first;
        for (wchar_t ch : def) {
            if ((ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z') || ch == L'-') {
                first.push_back(ch);
            } else if (!first.empty()) {
                break;
            }
        }
        double score = 1.0;
        if (const auto* e = findEnEntry(first)) {
            score = 1.0 + freqScore(e->frq, e->bnc, e->collins);
        }
        out.push_back(GlossEntry{def, score, L"cedict"});
        if (out.size() >= limit) break;
    }
    std::sort(out.begin(), out.end(), [](const GlossEntry& a, const GlossEntry& b) {
        return a.score > b.score;
    });
    return out;
}

std::vector<GlossEntry> LocalDictionary::lookupEnToZh(const std::wstring& en, size_t limit) const {
    std::vector<GlossEntry> out;
    const auto* entry = findEnEntry(en);
    if (!entry) return out;
    const double score = 1.0 + freqScore(entry->frq, entry->bnc, entry->collins);
    for (const auto& def : entry->zh_defs) {
        if (def.empty()) continue;
        out.push_back(GlossEntry{def, score, L"ecdict"});
        if (out.size() >= limit) break;
    }
    return out;
}

std::vector<GlossEntry> LocalDictionary::prefixLookup(const std::wstring& prefix, size_t limit) const {
    std::vector<GlossEntry> out;
    if (prefix.empty() || limit == 0 || prefix_words_.empty()) return out;

    std::string p;
    p.reserve(prefix.size());
    for (wchar_t ch : prefix) {
        if (ch < 0 || ch > 127) return out;
        const char c = static_cast<char>(ch);
        if ((c >= 'A' && c <= 'Z')) {
            p.push_back(static_cast<char>(c - 'A' + 'a'));
        } else if ((c >= 'a' && c <= 'z') || c == '-') {
            p.push_back(c);
        } else {
            return out; // 前缀含空格/标点/非 ASCII，不做补全
        }
    }

    auto it = std::lower_bound(prefix_words_.begin(), prefix_words_.end(), p);
    size_t scanned = 0;
    constexpr size_t kMaxScan = 5000; // 防止前缀过短（如 "a"）时扫描过多
    for (; it != prefix_words_.end() && scanned < kMaxScan; ++it, ++scanned) {
        if (it->compare(0, p.size(), p) != 0) break;
        const std::wstring word = utf8ToWide(*it);
        const auto* entry = findEnEntry(word);
        const double freq = entry ? freqScore(entry->frq, entry->bnc, entry->collins) : 0.0;
        const bool full_match = (*it == p);
        const double exact = full_match ? 1.0 : 1.0 / (1.0 + 0.02 * (it->size() - p.size()));
        // 完全匹配优先（输入 spin 时 spin 本身应排第一），其余按词频与长度贴合度排序
        const double score = 0.4 * freq + 0.3 * exact
                           + 0.15 * (entry && entry->collins > 0 ? 1.0 : 0.0)
                           + (full_match ? 0.5 : 0.0);
        out.push_back(GlossEntry{word, score, L"prefix"});
    }
    std::sort(out.begin(), out.end(), [](const GlossEntry& a, const GlossEntry& b) {
        if (std::abs(a.score - b.score) > 1e-9) return a.score > b.score;
        return a.text < b.text;
    });
    if (out.size() > limit) out.resize(limit);
    return out;
}

} // namespace wordlens
