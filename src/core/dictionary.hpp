#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

#include "types.hpp"

namespace wordlens {

struct EnEntry {
    std::wstring phonetic;
    std::vector<std::wstring> zh_defs;
    int64_t frq = 0;     // 语料词频（越大越常见）
    int64_t bnc = 0;     // BNC 词频
    int collins = 0;     // 柯林斯星级
};

// 纯本地词典：CC-CEDICT（中→英）+ ECDICT（英→中 / 英文前缀补全）。
// 只依赖 C++17 标准库，不依赖 Win32 或任何第三方库。
class LocalDictionary {
public:
    // 解析 UTF-8 文本（便于直接单元测试，也便于 Win32 层用宽字符读入后传入）
    void loadCcCedictText(const std::string& utf8_text);
    void loadEcdictCsvText(const std::string& utf8_text);

    // 便捷文件加载（UTF-8 编码文件）
    bool loadCcCedict(const std::filesystem::path& path);
    bool loadEcdictCsv(const std::filesystem::path& path);

    // 从 en_entries_ 生成规范英文词的有序前缀索引
    void buildPrefixIndex();

    std::vector<GlossEntry> lookupZhToEn(const std::wstring& zh, size_t limit = 3) const;
    std::vector<GlossEntry> lookupEnToZh(const std::wstring& en, size_t limit = 3) const;
    // 模式二：按常见度返回以 prefix 开头的英文单词
    std::vector<GlossEntry> prefixLookup(const std::wstring& prefix, size_t limit = 7) const;

    // 供 Translator 读取音标等元数据
    const EnEntry* findEnEntry(const std::wstring& en) const;

    size_t zhEntryCount() const noexcept { return zh_to_en_.size(); }
    size_t enEntryCount() const noexcept { return en_entries_.size(); }
    size_t prefixWordCount() const noexcept { return prefix_words_.size(); }

private:
    std::unordered_map<std::wstring, std::vector<std::wstring>> zh_to_en_;
    std::unordered_map<std::wstring, EnEntry> en_entries_;     // key: ASCII 小写单词
    std::unordered_map<std::wstring, std::wstring> lemma_map_; // 屈折变形 -> 原型
    std::vector<std::string> prefix_words_;                    // 升序规范英文词
};

} // namespace wordlens
