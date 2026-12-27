#pragma once

#include "ime_adapter.hpp"
#include "parser.hpp"
#include <memory>

namespace wordlens::platform::mac {

std::unique_ptr<ICandidateProvider> makeProvider();
ime::Source currentSource();
void configureSampling(int activeMs, int idleMs);
struct CandidateRead {
    CandidateSnapshot snapshot;
    size_t hosts = 0, windows = 0, nodes = 0;
    bool truncated = false;
    size_t texts = 0;
    int error = 0;
};
CandidateRead readSogou();
CandidateRead readApplePinyin();

} // namespace wordlens::platform::mac
