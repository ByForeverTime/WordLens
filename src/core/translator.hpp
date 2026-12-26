#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "dictionary.hpp"
#include "types.hpp"
#include "wordbook.hpp"

namespace wordlens {

// 可插拔翻译后端：本地词库、HTTP API、AI 大模型、自定义词库均实现此接口。
// 同步 lookup 契约 <10ms；异步后端由宿主调度，结果回调须携带触发时的 revision。
class IDictionaryBackend {
public:
    virtual ~IDictionaryBackend() = default;
    virtual std::wstring id() const = 0;
    virtual std::vector<GlossEntry> lookup(const std::wstring& query, Direction dir,
                                           size_t limit) = 0;
};

// 外部实现的适配桥：注入 HTTP / LLM / 其他查询回调即可接入，主程序不感知细节
class ExternalBackend : public IDictionaryBackend {
public:
    using QueryFn = std::function<std::vector<GlossEntry>(const std::wstring&, Direction)>;
    ExternalBackend(std::wstring id, QueryFn fn, std::wstring tag = L"≈");

    std::wstring id() const override { return id_; }
    std::vector<GlossEntry> lookup(const std::wstring& query, Direction dir,
                                   size_t limit) override;
    const std::wstring& tag() const noexcept { return tag_; }

private:
    std::wstring id_;
    QueryFn fn_;
    std::wstring tag_;
};

class Translator {
public:
    explicit Translator(const LocalDictionary& dict, const UserWordbook* wordbook = nullptr)
        : dict_(dict), wordbook_(wordbook) {}

    // 用户单词本（最高优先级，命中后不查本地词典、不触发外部请求）
    void setWordbook(const UserWordbook* wordbook) noexcept { wordbook_ = wordbook; }

    // 注册外部翻译后端，按注册顺序在本地未命中时兜底
    void addBackend(std::shared_ptr<IDictionaryBackend> backend);

    // 模式一：将候选快照渲染为展示行（中→英 / 英→中）
    std::vector<DisplayRow> renderIme(const CandidateSnapshot& snap,
                                      size_t max_rows = 7, size_t gloss_limit = 3) const;
    // 模式二：英文前缀补全并附中文释义
    std::vector<DisplayRow> renderPrefix(const std::wstring& letters,
                                         size_t max_rows = 7, size_t gloss_limit = 3) const;

private:
    std::vector<DisplayRow> lookupWithBackends(const std::wstring& query, Direction dir,
                                               size_t limit) const;
    const LocalDictionary& dict_;
    const UserWordbook* wordbook_ = nullptr;
    std::vector<std::shared_ptr<IDictionaryBackend>> backends_;
};

} // namespace wordlens
