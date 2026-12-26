#pragma once

#include "ime_adapter.hpp"
#include "parser.hpp"
#include <memory>

namespace wordlens::platform::mac {

std::unique_ptr<ICandidateProvider> makeProvider();
ime::Source currentSource();
void configureSampling(int activeMs, int idleMs);
struct SogouRead {
    CandidateSnapshot snapshot;
    size_t hosts = 0, windows = 0, nodes = 0;
    bool truncated = false;
};
SogouRead readSogou();
CandidateSnapshot readApplePinyin();

} // namespace wordlens::platform::mac
