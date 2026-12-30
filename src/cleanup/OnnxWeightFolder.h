#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace tattle::cleanup {

struct OnnxFoldResult {
    std::vector<std::uint8_t> modelBytes;
    std::size_t foldedMatmuls = 0;
    std::vector<std::string> inputs;
    std::vector<std::string> outputs;
};

// Rewrites DynamicQuantizeLinear -> MatMulInteger -> Cast(f32) -> Mul(scales)
// subgraphs with constant INT8/UINT8 weights into plain FP32 MatMul nodes and
// prunes dead nodes/initializers. Fails closed on malformed wire data or when
// expectedFolds does not match the rewritten projection count.
bool foldDynamicQuantizedMatmuls(const std::vector<std::uint8_t>& inputBytes, std::optional<std::size_t> expectedFolds,
                                 OnnxFoldResult& out, std::string& error);

} // namespace tattle::cleanup
