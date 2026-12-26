#include "dictionary.hpp"

#include "sample_data.hpp"
#include "test_util.hpp"

#include <algorithm>
#include <string>

using wordlens::LocalDictionary;
using namespace wordlens::test;

void test_dictionary() {
    LocalDictionary dict;
    dict.loadCcCedictText(kSampleCcCedict);
    dict.loadEcdictCsvText(kSampleEcdictCsv);
    dict.buildPrefixIndex();

    CHECK(dict.zhEntryCount() == 2);
    CHECK(dict.enEntryCount() == 4);
    CHECK(dict.prefixWordCount() == 4);

    // 中→英：清洗括注、按词频排序
    const auto video = dict.lookupZhToEn(L"视频", 3);
    CHECK(video.size() == 3);
    CHECK(video[0].text.find(L"video") != std::wstring::npos);
    CHECK(video[0].text.find(L'(') == std::wstring::npos);
    CHECK(video[2].text == L"video clip"); // 括注被清洗、释义保留
    CHECK(dict.lookupZhToEn(L"适配", 3)[0].text.find(L"fit") != std::wstring::npos);
    CHECK(dict.lookupZhToEn(L"不存在的词", 3).empty());

    // 英→中：精确匹配与词形还原（ships -> ship）
    const auto ship = dict.lookupEnToZh(L"ship", 3);
    CHECK(!ship.empty());
    CHECK(ship[0].text.find(L"船") != std::wstring::npos);
    CHECK(dict.lookupEnToZh(L"SHIP", 3)[0].text == ship[0].text);
    const auto ships = dict.lookupEnToZh(L"ships", 3);
    CHECK(!ships.empty());
    CHECK(ships[0].text.find(L"船") != std::wstring::npos);
    CHECK(dict.findEnEntry(L"ship") != nullptr);
    CHECK(dict.findEnEntry(L"shipping") == dict.findEnEntry(L"ship"));

    // 模式二：英文前缀索引与常见度排序
    const auto spin = dict.prefixLookup(L"spin", 4);
    CHECK(spin.size() == 3);
    CHECK(spin[0].text == L"spin"); // frq 最高，排第一
    bool has_spine = false, has_spindle = false;
    for (const auto& e : spin) {
        if (e.text == L"spine") has_spine = true;
        if (e.text == L"spindle") has_spindle = true;
    }
    CHECK(has_spine);
    CHECK(has_spindle);

    const auto sh = dict.prefixLookup(L"SH", 4);
    CHECK(sh.size() == 1);
    CHECK(sh[0].text == L"ship");
    CHECK(dict.prefixLookup(L"汉", 4).empty());
    CHECK(dict.prefixLookup(L"", 4).empty());
}
