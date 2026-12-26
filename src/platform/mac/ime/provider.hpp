#pragma once

#include "ime_adapter.hpp"
#include "parser.hpp"
#include <memory>

namespace wordlens::platform::mac {

std::unique_ptr<ICandidateProvider> makeProvider();
ime::Source currentSource();
CandidateSnapshot readSogou();
CandidateSnapshot readApplePinyin();

} // namespace wordlens::platform::mac
