#pragma once

#include "CleanupTypes.h"

#include <functional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace tattle::cleanup {

class ProtectedTerms {
public:
    ProtectedTerms() = default;
    explicit ProtectedTerms(const std::vector<std::string>& terms,
                            const std::function<std::string(std::string_view)>& nfcNormalizer = {});

    [[nodiscard]] bool contains(std::string_view word) const;
    [[nodiscard]] bool empty() const noexcept { return m_terms.empty(); }

private:
    std::unordered_set<std::string> m_terms;
    std::function<std::string(std::string_view)> m_nfc;
};

namespace safety {

bool surfaceLocked(std::string_view word);
bool caseLocked(std::string_view word);

std::size_t enforce(const std::vector<std::string_view>& words, std::vector<Action>& actions,
                    const std::vector<bool>& paired, const ProtectedTerms& terms);

} // namespace safety

} // namespace tattle::cleanup
