#include "provider.hpp"

namespace wordlens::platform::mac {
// 苹果自带拼音的候选窗口尚未定位：绝不读前台编辑器，也不推测候选排序。
CandidateSnapshot readApplePinyin() {
    CandidateSnapshot empty;
    empty.ime_id = L"apple-pinyin";
    return empty;
}


} // namespace wordlens::platform::mac
