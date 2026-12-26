#include "translator.hpp"

#include <algorithm>
#include <cctype>

namespace wordlens {
namespace {

bool containsCjk(const std::wstring& s) {
    for (wchar_t ch : s) {
        if (ch >= 0x4E00 && ch <= 0x9FFF) return true;
    }
    return false;
}

bool isAsciiAlphaWord(const std::wstring& s) {
    if (s.empty()) return false;
    for (wchar_t ch : s) {
        if (!((ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z') || ch == L'-')) {
            return false;
        }
    }
    return true;
}

std::wstring joinDefs(const std::vector<GlossEntry>& entries, size_t limit) {
    std::wstring out;
    for (size_t i = 0; i < entries.size() && i < limit; ++i) {
        if (i > 0) out += L"; ";
        out += entries[i].text;
    }
    return out;
}

std::wstring formatEnGloss(const EnEntry* entry, const std::vector<GlossEntry>& defs,
                           size_t limit) {
    std::wstring gloss = joinDefs(defs, limit);
    if (entry && !entry->phonetic.empty() && !gloss.empty()) {
        gloss = L"[" + entry->phonetic + L"] " + gloss;
    }
    return gloss;
}

} // namespace

ExternalBackend::ExternalBackend(std::wstring id, QueryFn fn, std::wstring tag)
    : id_(std::move(id)), fn_(std::move(fn)), tag_(std::move(tag)) {}

std::vector<GlossEntry> ExternalBackend::lookup(const std::wstring& query, Direction dir,
                                                size_t limit) {
    if (!fn_) return {};
    auto result = fn_(query, dir);
    if (result.size() > limit) result.resize(limit);
    return result;
}

void Translator::addBackend(std::shared_ptr<IDictionaryBackend> backend) {
    if (backend) backends_.push_back(std::move(backend));
}

std::vector<DisplayRow> Translator::lookupWithBackends(const std::wstring& query,
                                                       Direction dir, size_t limit) const {
    std::vector<DisplayRow> rows;
    for (const auto& backend : backends_) {
        auto entries = backend->lookup(query, dir, limit);
        if (entries.empty()) continue;
        std::wstring tag;
        if (auto* ext = dynamic_cast<ExternalBackend*>(backend.get())) {
            tag = ext->tag();
        }
        rows.push_back(DisplayRow{query, joinDefs(entries, limit), tag});
        return rows;
    }
    rows.push_back(DisplayRow{query, L"—", L""});
    return rows;
}

std::vector<DisplayRow> Translator::renderIme(const CandidateSnapshot& snap,
                                              size_t max_rows, size_t gloss_limit) const {
    const size_t gl = std::max<size_t>(1, gloss_limit);
    std::vector<DisplayRow> rows;
    for (const auto& word : snap.candidates) {
        if (rows.size() >= max_rows) break;
        if (word.empty()) continue;

        const Direction dir = containsCjk(word) ? Direction::ZhToEn : Direction::EnToZh;
        if (dir == Direction::EnToZh && !isAsciiAlphaWord(word)) continue;

        // 最高优先级：用户单词本命中即短路，不查本地词典、不触发任何外部请求
        if (wordbook_) {
            WordbookEntry wb;
            if (wordbook_->lookup(dir, word, wb)) {
                rows.push_back(DisplayRow{word, wb.gloss, L"★"});
                continue;
            }
        }

        if (dir == Direction::ZhToEn) {
            auto defs = dict_.lookupZhToEn(word, gl);
            if (!defs.empty()) {
                rows.push_back(DisplayRow{word, joinDefs(defs, gl), L""});
            } else {
                auto ext = lookupWithBackends(word, dir, gl);
                rows.insert(rows.end(), ext.begin(), ext.end());
            }
        } else {
            auto defs = dict_.lookupEnToZh(word, gl);
            if (!defs.empty()) {
                rows.push_back(DisplayRow{word, formatEnGloss(dict_.findEnEntry(word), defs, gl),
                                          L""});
            } else {
                auto ext = lookupWithBackends(word, dir, gl);
                rows.insert(rows.end(), ext.begin(), ext.end());
            }
        }
    }
    return rows;
}

std::vector<DisplayRow> Translator::renderPrefix(const std::wstring& letters,
                                                 size_t max_rows, size_t gloss_limit) const {
    const size_t gl = std::max<size_t>(1, gloss_limit);
    std::vector<DisplayRow> rows;
    // 用户单词本中的英文词条优先展示
    if (wordbook_) {
        for (const auto& e : wordbook_->prefixLookup(letters, max_rows)) {
            rows.push_back(DisplayRow{e.word, e.gloss, L"★"});
        }
    }
    const auto words = dict_.prefixLookup(letters, max_rows);
    for (const auto& w : words) {
        if (rows.size() >= max_rows) break;
        if (wordbook_ && wordbook_->contains(Direction::EnToZh, w.text)) continue;
        const auto defs = dict_.lookupEnToZh(w.text, gl);
        const std::wstring gloss = defs.empty()
            ? L"—"
            : formatEnGloss(dict_.findEnEntry(w.text), defs, gl);
        rows.push_back(DisplayRow{w.text, gloss, L""});
    }
    if (rows.empty() && !letters.empty()) {
        return lookupWithBackends(letters, Direction::EnToZh, max_rows);
    }
    return rows;
}

} // namespace wordlens
