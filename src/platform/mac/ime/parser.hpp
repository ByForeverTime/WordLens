#pragma once

#include "types.hpp"
#include <string_view>

namespace wordlens::platform::mac::ime {

enum class Source { Unknown, Sogou, ApplePinyin };
Source route(std::string_view bundle, std::string_view input_id);
bool isSogouHost(std::string_view bundle);

struct TextNode {
    std::wstring text;
    bool selected = false;
};

CandidateSnapshot parseSogou(const std::vector<TextNode>& nodes);
CandidateSnapshot parseApplePinyin(const std::vector<TextNode>& nodes, bool candidateList);

} // namespace wordlens::platform::mac::ime
