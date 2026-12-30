#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tattle::cleanup {

struct BpeWindow {
    std::size_t wordStart = 0;
    std::size_t wordEnd = 0;
    std::vector<std::int32_t> inputIds;
    std::vector<std::size_t> firstTokenPos;
};

using NormalizeNfcFn = std::function<std::string(std::string_view)>;

class CleanupBpe {
public:
    static bool fromJson(std::string_view jsonText, CleanupBpe& out, std::string& error,
                         NormalizeNfcFn nfcNormalizer = {});

    [[nodiscard]] std::vector<std::uint32_t> encodeWord(std::string_view word) const;
    [[nodiscard]] std::vector<BpeWindow> overlapping(const std::vector<std::string>& words, std::size_t maxTokens,
                                                     const std::vector<std::int32_t>& prefix,
                                                     std::size_t overlap) const;
    [[nodiscard]] std::optional<std::int32_t> prefixId(std::string_view token) const;
    [[nodiscard]] std::optional<std::uint32_t> vocabId(std::string_view token) const;
    [[nodiscard]] std::uint32_t clsId() const noexcept { return m_cls; }
    [[nodiscard]] std::uint32_t sepId() const noexcept { return m_sep; }

    void setNfcNormalizer(NormalizeNfcFn fn) { m_nfc = std::move(fn); }

private:
    struct PairHash {
        std::size_t operator()(const std::pair<std::uint32_t, std::uint32_t>& p) const noexcept {
            const std::uint64_t key = (static_cast<std::uint64_t>(p.first) << 32) | p.second;
            return std::hash<std::uint64_t> {}(key);
        }
    };

    void encodeText(std::string_view text, std::vector<std::uint32_t>& ids) const;
    void encodePiece(std::string_view piece, std::vector<std::uint32_t>& ids) const;

    std::unordered_map<std::string, std::uint32_t> m_vocab;
    std::unordered_map<std::pair<std::uint32_t, std::uint32_t>, std::pair<std::uint32_t, std::uint32_t>, PairHash>
        m_merges;
    std::array<std::optional<std::uint32_t>, 256> m_bytes {};
    std::vector<std::pair<std::string, std::uint32_t>> m_added;
    std::uint32_t m_cls = 0;
    std::uint32_t m_sep = 0;
    NormalizeNfcFn m_nfc;
};

} // namespace tattle::cleanup
