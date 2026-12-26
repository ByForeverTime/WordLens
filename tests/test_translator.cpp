#include "translator.hpp"

#include "sample_data.hpp"
#include "test_util.hpp"

#include <memory>
#include <string>

using wordlens::CandidateSnapshot;
using wordlens::Direction;
using wordlens::ExternalBackend;
using wordlens::GlossEntry;
using wordlens::LocalDictionary;
using wordlens::Translator;
using namespace wordlens::test;

void test_translator() {
    LocalDictionary dict;
    dict.loadCcCedictText(kSampleCcCedict);
    dict.loadEcdictCsvText(kSampleEcdictCsv);
    dict.buildPrefixIndex();

    Translator tr(dict);
    CandidateSnapshot snap;
    snap.revision = 1;
    snap.composition = L"ship";
    snap.candidates = {L"视频", L"适配", L"ship", L"未知词"};

    const auto rows = tr.renderIme(snap);
    CHECK(rows.size() == 4);
    CHECK(rows[0].source_text == L"视频");
    CHECK(rows[0].gloss.find(L"video") != std::wstring::npos);
    CHECK(rows[1].source_text == L"适配");
    CHECK(rows[1].gloss.find(L"fit") != std::wstring::npos);
    CHECK(rows[2].source_text == L"ship");
    CHECK(rows[2].gloss.find(L"船") != std::wstring::npos);
    CHECK(rows[3].gloss == L"—"); // 未命中占位

    // 外部翻译后端（模拟 HTTP / 大模型）：仅本地未命中时调用，并带来源标记
    int external_calls = 0;
    auto ext = std::make_shared<ExternalBackend>(
        L"mock-http",
        [&](const std::wstring& q, Direction) -> std::vector<GlossEntry> {
            ++external_calls;
            if (q == L"未知词") return {GlossEntry{L"unknown word", 1.0, L"http"}};
            return {};
        },
        L"≈");
    tr.addBackend(ext);

    const auto rows2 = tr.renderIme(snap);
    CHECK(external_calls == 1); // 本地命中的 3 个词不触发外部调用
    CHECK(rows2[3].gloss == L"unknown word");
    CHECK(rows2[3].tag == L"≈");

    // 模式二：英文前缀补全 + 中文释义
    const auto prefix_rows = tr.renderPrefix(L"spin", 3);
    CHECK(prefix_rows.size() == 3);
    CHECK(prefix_rows[0].source_text == L"spin");
    CHECK(prefix_rows[0].gloss.find(L"旋转") != std::wstring::npos);
    CHECK(prefix_rows[0].gloss.find(L"[/sp") != std::wstring::npos); // 带音标

    const auto empty_rows = tr.renderPrefix(L"", 3);
    CHECK(empty_rows.empty());
}
