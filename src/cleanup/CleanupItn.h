#pragma once

#include "CleanupTypes.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tattle::cleanup {
class ProtectedTerms;
}

namespace tattle::cleanup::itn {

std::string norm(std::string_view token);
bool isDigitWord(std::string_view word) noexcept;
bool isAmountWord(std::string_view word) noexcept;
bool isTimeLead(std::string_view prev);
bool isTimeFollower(std::string_view next);

std::optional<std::string> formatNumber(const std::vector<std::string_view>& tokens,
                                        std::optional<std::string_view> prev = std::nullopt,
                                        std::optional<std::string_view> next = std::nullopt);
std::optional<std::string> formatUnit(const std::vector<std::string_view>& tokens);
std::optional<std::string> formatEmail(const std::vector<std::string_view>& tokens);
std::optional<std::string> formatUrl(const std::vector<std::string_view>& tokens);
std::optional<std::string> formatCode(const std::vector<std::string_view>& tokens);

std::optional<std::string> formatWithContext(ItnKind kind, const std::vector<std::string_view>& tokens,
                                             std::optional<std::string_view> prev,
                                             std::optional<std::string_view> next);

std::string formatClockText(std::string_view text);
std::string normalizeMixedDotEmails(std::string_view text);
std::string alignEmailHandles(std::string_view text, const ProtectedTerms* protectedTerms = nullptr);
std::string finishPostProcess(std::string_view text, const ProtectedTerms* protectedTerms = nullptr);

} // namespace tattle::cleanup::itn
