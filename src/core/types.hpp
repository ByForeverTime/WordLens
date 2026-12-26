#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace wordlens {

// 严格二选一，不做自动模式判定
enum class Mode : int {
    Ime = 1,    // 模式一：读取输入法候选栏并翻译
    Prefix = 2, // 模式二：无输入法时按英文前缀补全并释义
};

enum class Direction : int {
    ZhToEn = 0,
    EnToZh = 1,
};

// 输入法适配层与宿主之间的唯一数据契约（版本化）
struct CandidateSnapshot {
    uint64_t revision = 0;                 // 单调递增，用于去重与异步结果校验
    std::wstring ime_id;
    std::wstring composition;              // 当前输入串，如 "ship"（可空）
    std::vector<std::wstring> candidates;  // {"视频", "适配", "ship"}
    int selected_index = -1;               // 当前高亮项，-1 表示未知
};

struct GlossEntry {
    std::wstring text;     // 释义文本或匹配到的英文单词
    double score = 0.0;    // 排序分，越大越靠前
    std::wstring source;   // 来源标识，如 "local" / "≈"
};

struct DisplayRow {
    std::wstring source_text;  // 原始候选词或英文单词
    std::wstring gloss;        // 展示的释义
    std::wstring tag;          // 外部后端标记："" / "≈" / "AI"
};

} // namespace wordlens
