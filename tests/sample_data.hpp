#pragma once

namespace wordlens::test {

// 小型 UTF-8 样本，用于单元测试真实走解析逻辑，不依赖外部词典文件
inline const char* kSampleCcCedict =
    "# CC-CEDICT sample\n"
    "視頻 视频 [shi4 pin2] /video; footage/(计算机) video clip/\n"
    "適配 适配 [shi4 pei4] /fit; adapt/compatible/\n";

inline const char* kSampleEcdictCsv =
    "word,phonetic,definition,translation,pos,collins,oxford,tag,bnc,frq,exchange,detail\n"
    "ship,/ʃɪp/,a large boat,船; 舰,n,4,1,Z,O,12000,ships:p / shipped:d / shipping:i,\n"
    "spin,/spɪn/,to rotate,旋转; 纺纱,v,4,1,Z,O,18000,spins:p / spinning:i,\n"
    "spine,/spaɪn/,backbone,脊柱; 书脊,n,2,0,,O,6000,spines:p,\n"
    "spindle,/ˈspɪndl/,rod,纺锤; 主轴,n,1,0,,O,2000,spindles:p,\n";

} // namespace wordlens::test
