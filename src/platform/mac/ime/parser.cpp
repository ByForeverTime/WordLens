#include "parser.hpp"

#include <algorithm>

namespace wordlens::platform::mac::ime {
namespace {

bool component(std::string_view id, std::string_view prefix) {
    return id.substr(0, prefix.size()) == prefix && (id.size() == prefix.size() || id[prefix.size()] == '.');
}

constexpr std::wstring_view spaces = L" \r\n\t\u3000\u00a0";

std::wstring_view trim(std::wstring_view text) {
    auto start = text.find_first_not_of(spaces);
    if (start == text.npos) return {};
    return text.substr(start, text.find_last_not_of(spaces) - start + 1);
}

bool composition(std::wstring_view text) {
    return !text.empty() && text.size() <= 80 && std::all_of(text.begin(), text.end(), [](wchar_t c) {
        return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || c == L'\'' || c == L' ' || c == L'ü';
    });
}

int ordinal(wchar_t c) {
    if (c >= L'1' && c <= L'9') return c - L'0';
    if (c >= L'１' && c <= L'９') return c - L'０';
    return 0;
}

} // namespace

bool isSogouHost(std::string_view bundle) {
    return component(bundle, "com.sogou.inputmethod.sogou") || component(bundle, "com.sogou.inputmethod.Sogou") ||
           component(bundle, "com.sogou.inputmethod.SogouInput");
}

Source route(std::string_view bundle, std::string_view input_id) {
    if (isSogouHost(bundle) || isSogouHost(input_id)) return Source::Sogou;
    if (component(bundle, "com.apple.inputmethod.SCIM") || component(input_id, "com.apple.inputmethod.SCIM") ||
        bundle == "com.apple.SCIM-Container") return Source::ApplePinyin;
    return Source::Unknown;
}

// 支持序号与文字分离、同节点和整行三种 AX 形式。保留原始次序和重复候选。
CandidateSnapshot parseSogou(const std::vector<TextNode>& nodes) {
    CandidateSnapshot result;
    result.ime_id = L"sogou";
    bool pending = false, selected = false;
    auto append = [&](std::wstring_view word, bool highlight) {
        word = trim(word);
        if (word.empty() || word.size() > 96 || result.candidates.size() >= 16) return;
        if (highlight) result.selected_index = static_cast<int>(result.candidates.size());
        result.candidates.emplace_back(word);
    };
    for (const auto& node : nodes) {
        auto text = trim(node.text);
        if (text.empty()) continue;
        if (pending) {
            append(text, selected || node.selected);
            pending = false;
            continue;
        }
        auto first = text.find_first_of(L"1１");
        if (!ordinal(text.front()) && first != text.npos && composition(trim(text.substr(0, first)))) {
            result.composition = trim(text.substr(0, first));
            text.remove_prefix(first);
        }
        if (!ordinal(text.front())) {
            if (result.candidates.empty() && composition(text)) result.composition = text;
            continue;
        }
        while (!text.empty() && ordinal(text.front())) {
            int index = ordinal(text.front());
            text = trim(text.substr(1));
            if (!text.empty() && std::wstring_view(L".．、:：)").find(text.front()) != text.npos)
                text = trim(text.substr(1));
            if (text.empty()) {
                pending = true;
                selected = node.selected;
                break;
            }
            size_t end = 1;
            for (; end < text.size(); ++end) {
                if (ordinal(text[end]) != index + 1) continue;
                if (spaces.find(text[end - 1]) != spaces.npos ||
                    (end + 1 < text.size() && std::wstring_view(L".．、:：)").find(text[end + 1]) != text.npos)) break;
            }
            append(text.substr(0, end), node.selected);
            text.remove_prefix(end);
        }
    }
    // 无序号、无组合串时仅接受至少两个独立中文候选，排除常见工具按钮。
    if (result.candidates.empty()) {
        for (const auto& node : nodes) {
            auto text = trim(node.text);
            if (text.empty() || text.front() < L'\u3400' || text.front() > L'\u9fff') continue;
            if (text == L"设置" || text == L"上一页" || text == L"下一页" || text == L"搜狗输入法" || text == L"更多") continue;
            append(text, node.selected);
        }
        if (result.composition.empty() && result.candidates.size() < 2) {
            result.candidates.clear();
            result.selected_index = -1;
        }
    }
    if (result.candidates.empty()) result.composition.clear();
    return result;
}

// 系统服务也承载其他 UI；无序号时只接受有候选语义的列表。
CandidateSnapshot parseApplePinyin(const std::vector<TextNode>& nodes, bool candidateList) {
    CandidateSnapshot empty;
    empty.ime_id = L"apple-pinyin";
    auto result = empty;
    int expected = 1;
    bool pending = false, selected = false;
    auto append = [&](std::wstring_view word, bool active) {
        word = trim(word);
        if (word.empty() || word.size() > 64 || result.candidates.size() >= 16 ||
            !std::any_of(word.begin(), word.end(), [](wchar_t ch) {
                return (ch >= 0x3400 && ch <= 0x9fff) || (ch >= 0x20000 && ch <= 0x323af);
            })) return false;
        if (active) result.selected_index = static_cast<int>(result.candidates.size());
        result.candidates.emplace_back(word);
        return true;
    };
    constexpr std::wstring_view separators = L".．、:：)）";
    for (const auto& node : nodes) {
        auto text = trim(node.text);
        if (text.empty()) continue;
        if (pending) {
            if (!append(text, selected || node.selected)) return empty;
            pending = false;
            continue;
        }
        if (!ordinal(text.front())) {
            if (candidateList && expected == 1 && !composition(text)) {
                if (!append(text, node.selected)) return empty;
            }
            continue;
        }
        if (expected == 1 && !result.candidates.empty()) result = empty;
        while (!text.empty()) {
            if (ordinal(text.front()) != expected) return empty;
            ++expected;
            text = trim(text.substr(1));
            if (!text.empty() && separators.find(text.front()) != text.npos) text = trim(text.substr(1));
            if (text.empty()) {
                pending = true;
                selected = node.selected;
                break;
            }
            size_t end = 1;
            for (; end < text.size(); ++end) {
                if (ordinal(text[end]) && (spaces.find(text[end - 1]) != spaces.npos ||
                    (end + 1 < text.size() && separators.find(text[end + 1]) != separators.npos))) break;
            }
            if (!append(text.substr(0, end), node.selected)) return empty;
            text.remove_prefix(end);
        }
    }
    if (pending || result.candidates.size() < 2) return empty;
    return result;
}

} // namespace wordlens::platform::mac::ime
