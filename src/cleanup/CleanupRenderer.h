#pragma once

#include "CleanupAtoms.h"
#include "CleanupTypes.h"

#include <cstddef>
#include <string>
#include <vector>

namespace tattle::cleanup::render {

std::string renderLine(const Atoms& atoms, const std::vector<WordLogits>& logits, const std::vector<Action>& actions,
                       const std::vector<std::size_t>& spans, const PairReadout& pair, const DecodeSettings& decode,
                       AsrProfile asr);

} // namespace tattle::cleanup::render
