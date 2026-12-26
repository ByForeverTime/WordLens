#include "wordbook.hpp"

#include "sample_data.hpp"
#include "test_util.hpp"
#include "translator.hpp"

#include <memory>
#include <string>
#include <vector>

using wordlens::CandidateSnapshot;
using wordlens::Direction;
using wordlens::ExternalBackend;
using wordlens::GlossEntry;
using wordlens::LocalDictionary;
using wordlens::Translator;
using wordlens::UserWordbook;
using wordlens::WordbookEntry;
using namespace wordlens::test;

void test_wordbook() {
    // 默认为空，不干扰任何查询
    UserWordbook wb;
    CHECK(wb.empty());
    CHECK(wb.size() == 0);
    WordbookEntry found;
    CHECK(!wb.lookup(Direction::ZhToEn, L"视频", found));

    // 双向增删改查；英→中 key 大小写不敏感
    wb.set(Direction::ZhToEn, L"视频", L"my custom video", L"领域用法");
    wb.set(Direction::EnToZh, L"ship", L"我的船");
    CHECK(wb.size() == 2);
    CHECK(wb.lookup(Direction::ZhToEn, L"视频", found));
    CHECK(found.gloss == L"my custom video");
    CHECK(found.note == L"领域用法");
    CHECK(wb.lookup(Direction::EnToZh, L"SHIP", found));
    CHECK(found.gloss == L"我的船");
    CHECK(wb.contains(Direction::EnToZh, L"ship"));
    CHECK(!wb.contains(Direction::ZhToEn, L"ship")); // 方向隔离
    CHECK(wb.remove(Direction::EnToZh, L"ship"));
    CHECK(!wb.remove(Direction::EnToZh, L"ship"));

    // UTF-8 TSV 持久化往返
    wb.set(Direction::EnToZh, L"ship", L"我的船");
    const std::string saved = wb.saveToText();
    UserWordbook loaded;
    loaded.loadFromText("# comment\n" + saved);
    CHECK(loaded.size() == 2);
    CHECK(loaded.lookup(Direction::ZhToEn, L"视频", found));
    CHECK(found.gloss == L"my custom video");
    CHECK(found.note == L"领域用法");
    CHECK(loaded.lookup(Direction::EnToZh, L"ship", found));
    CHECK(found.gloss == L"我的船");

    // 优先级短路：单词本命中后不查本地词典、不触发外部翻译请求
    LocalDictionary dict;
    dict.loadCcCedictText(kSampleCcCedict);
    dict.loadEcdictCsvText(kSampleEcdictCsv);
    dict.buildPrefixIndex();

    Translator tr(dict, &wb);
    int external_calls = 0;
    std::vector<std::wstring> external_queries;
    auto ext = std::make_shared<ExternalBackend>(
        L"mock-http",
        [&](const std::wstring& q, Direction) -> std::vector<GlossEntry> {
            ++external_calls;
            external_queries.push_back(q);
            return {GlossEntry{L"external:" + q, 1.0, L"http"}};
        },
        L"≈");
    tr.addBackend(ext);

    CandidateSnapshot snap;
    snap.revision = 1;
    snap.composition = L"ship";
    snap.candidates = {L"视频", L"ship", L"未知词"};
    const auto rows = tr.renderIme(snap);
    CHECK(rows.size() == 3);
    CHECK(rows[0].gloss == L"my custom video"); // 用户单词本覆盖 CC-CEDICT
    CHECK(rows[0].tag == L"★");
    CHECK(rows[1].gloss == L"我的船");          // 用户单词本覆盖 ECDICT
    CHECK(rows[1].tag == L"★");
    CHECK(rows[2].gloss == L"external:未知词"); // 未命中才走外部
    CHECK(rows[2].tag == L"≈");
    CHECK(external_calls == 1);
    CHECK(external_queries.size() == 1 && external_queries[0] == L"未知词");

    // 模式二：单词本中的英文词条排在最前，不重复、不触发外部请求
    wb.set(Direction::EnToZh, L"spinco", L"自定义公司");
    wb.set(Direction::EnToZh, L"spindle", L"用户自定义纺锤");
    const auto pref = tr.renderPrefix(L"spin", 7);
    CHECK(pref.size() >= 4);
    CHECK(pref[0].tag == L"★" && pref[0].source_text == L"spinco");
    CHECK(pref[1].tag == L"★" && pref[1].source_text == L"spindle");
    CHECK(pref[1].gloss == L"用户自定义纺锤");
    bool has_dict_spin = false;
    for (const auto& r : pref) {
        if (r.source_text == L"spin" && r.tag.empty()) has_dict_spin = true;
    }
    CHECK(has_dict_spin);
    CHECK(external_calls == 1); // 前缀补全命中本地，未新增外部调用
}
