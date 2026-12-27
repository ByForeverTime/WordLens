#include "../src/platform/mac/ime/parser.hpp"
#include "test_util.hpp"
#include "translator.hpp"
#include "dictionary.hpp"

using namespace wordlens::platform::mac::ime;

void test_mac_ime() {
    auto apple = parseApplePinyin({{L"1.视频 2.食品"}}, false);
    CHECK(apple.ime_id == L"apple-pinyin");
    CHECK(apple.candidates == std::vector<std::wstring>({L"视频", L"食品"}));
    auto separate = parseApplePinyin({{L"１"}, {L"视频"}, {L"２、", true}, {L"食品"}}, false);
    CHECK(separate.candidates == apple.candidates && separate.selected_index == 1);
    CHECK(parseApplePinyin({{L"视频"}, {L"食品"}}, true).candidates == apple.candidates);
    CHECK(parseApplePinyin({{L"视频"}, {L"食品"}}, false).candidates.empty());
    CHECK(parseApplePinyin({{L"1.视频 3.食品"}}, false).candidates.empty());
    CHECK(parseApplePinyin({{L"1.视频"}, {L"2.食品"}, {L"3"}}, true).candidates.empty());
    CHECK(parseApplePinyin({{L"1.abc 2.xyz"}}, false).candidates.empty());
    CHECK(route("com.sogou.inputmethod.sogou", "") == Source::Sogou);
    CHECK(route("", "com.sogou.inputmethod.sogou.pinyin") == Source::Sogou);
    CHECK(route("com.sogou.inputmethod.sogou2", "") == Source::Unknown);
    CHECK(route("", "com.apple.inputmethod.SCIM.ITABC") == Source::ApplePinyin);
    CHECK(route("", "") == Source::Unknown);
    CHECK(route("com.apple.keylayout.ABC", "") == Source::Unknown);
    auto split = parseSogou({{L"shi'pin"}, {L"1"}, {L"视频"}, {L"2."}, {L"食品", true}});
    CHECK(split.composition == L"shi'pin");
    CHECK(split.selected_index == 1);
    CHECK(split.candidates == std::vector<std::wstring>({L"视频", L"食品"}));
    auto line = parseSogou({{L"1.视频  2. 食品\t3.饰品"}});
    CHECK(line.candidates == std::vector<std::wstring>({L"视频", L"食品", L"饰品"}));
    auto inlineNodes = parseSogou({{L"１、视频"}, {L"２．视频"}, {L"3. ship"}});
    CHECK(inlineNodes.candidates == std::vector<std::wstring>({L"视频", L"视频", L"ship"}));
    CHECK(parseSogou({{L"shi"}, {L"是"}, {L"时"}}).candidates.size() == 2);
    CHECK(parseSogou({{L"设置"}, {L"上一页"}, {L"下一页"}}).candidates.empty());
    CHECK(parseSogou({{L"shipin"}, {L"1."}}).candidates.empty());
    CHECK(parseSogou({}).candidates.empty());
    CHECK(parseSogou({{L"视频"}, {L"食品"}, {L"下一页"}}).candidates == split.candidates);
    CHECK(parseSogou({{L"shipin 1.视频2.食品"}}).candidates == split.candidates);
    CHECK(parseSogou({{L"搜狗输入法"}, {L"设置"}}).candidates.empty());
    wordlens::LocalDictionary dict;
    dict.loadCcCedictText("視頻 视频 [shi4 pin2] /video/\n食品 食品 [shi2 pin3] /food/\n");
    wordlens::Translator translator(dict, nullptr);
    auto rows = translator.renderIme(split, 7, 3);
    auto appleRows = translator.renderIme(apple, 7, 3);
    CHECK(appleRows.size() == 2 && appleRows[0].gloss == L"video" && appleRows[1].gloss == L"food");
    CHECK(rows.size() == 2);
    CHECK(rows.size() == 2 && rows[0].gloss == L"video" && rows[1].gloss == L"food");
}
