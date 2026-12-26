#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

#include "types.hpp"

namespace wordlens {

struct WordbookEntry {
    std::wstring word;
    std::wstring gloss;
    std::wstring note;
};

// 用户单词本：翻译链中优先级最高，默认为空。
// 用途：生僻词、领域词、用户不想发起外部翻译请求的词。
// 一旦命中，直接返回，不再查询本地词库，更不会触发任何外部 HTTP / 大模型请求。
class UserWordbook {
public:
    void set(Direction dir, const std::wstring& word, const std::wstring& gloss,
             const std::wstring& note = L"");
    bool remove(Direction dir, const std::wstring& word);
    bool lookup(Direction dir, const std::wstring& word, WordbookEntry& out) const;
    bool contains(Direction dir, const std::wstring& word) const;

    // 模式二：按英文单词前缀返回用户自定义词条（按词长升序，短词优先）
    std::vector<WordbookEntry> prefixLookup(const std::wstring& prefix, size_t limit) const;

    size_t size() const noexcept { return entries_.size(); }
    bool empty() const noexcept { return entries_.empty(); }
    void clear() { entries_.clear(); }

    // UTF-8 TSV 持久化：dir\tword\tgloss[\tnote]，# 开头为注释
    void loadFromText(const std::string& utf8_text);
    std::string saveToText() const;
    bool load(const std::filesystem::path& path);
    bool save(const std::filesystem::path& path) const;

    // 返回带示例注释的空模板（UTF-8 with BOM，Windows 记事本可直接编辑）
    static std::string templateText();
    // 若文件不存在则创建模板；返回最终文件路径是否可用
    static bool ensureFile(const std::filesystem::path& path);

private:
    static std::wstring makeKey(Direction dir, const std::wstring& word);
    std::unordered_map<std::wstring, WordbookEntry> entries_;
};

} // namespace wordlens
