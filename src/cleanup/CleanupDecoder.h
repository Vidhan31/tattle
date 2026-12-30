#pragma once

#include "CleanupAtoms.h"
#include "CleanupSafety.h"
#include "CleanupTypes.h"

#include <string>
#include <string_view>
#include <vector>

namespace tattle::cleanup {

bool decodeLine(const Atoms& atoms, const std::vector<WordLogits>& logits, const CleanupConfig& config, AsrProfile asr,
                const ProtectedTerms& protectedTerms, LineDecodeResult& out, std::string& error);

} // namespace tattle::cleanup
