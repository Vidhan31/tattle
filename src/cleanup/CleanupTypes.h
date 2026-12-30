#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace tattle::cleanup {

enum class AsrProfile : std::uint8_t {
    Qwen3 = 0,
    Parakeet = 1,
    Apple = 2,
};

inline const char* asrProfileName(AsrProfile profile) noexcept {
    switch (profile) {
        case AsrProfile::Qwen3:
            return "qwen3";
        case AsrProfile::Parakeet:
            return "parakeet";
        case AsrProfile::Apple:
            return "apple";
    }
    return "qwen3";
}

inline bool asrProfilePunctuated(AsrProfile profile) noexcept {
    return profile != AsrProfile::Parakeet;
}

enum class Action : std::uint8_t {
    Keep = 0,
    DeleteFiller,
    DeleteOpener,
    DeleteRestart,
    DeleteCorrection,
};

inline bool isDelete(Action action) noexcept {
    return action != Action::Keep;
}

enum class ItnKind : std::uint8_t {
    Number = 0,
    Email = 1,
    Url = 2,
    Code = 3,
    Unit = 4,
};

inline constexpr std::array<const char*, 5> kOutputTensorNames = {
    "action_logits", "left_punct_proj", "right_punct_proj", "case_logits", "span_logits",
};
inline constexpr std::array<std::size_t, 5> kOutputWidths = {15, 64, 64, 4, 11};

inline constexpr std::array<const char*, 15> kActionNames = {
    "KEEP",      "B_OPENER",  "I_OPENER",  "S_FILLER",     "B_FILLER",     "I_FILLER", "E_FILLER", "S_RESTART",
    "B_RESTART", "I_RESTART", "E_RESTART", "B_REPARANDUM", "I_REPARANDUM", "B_CUE",    "I_CUE",
};

inline constexpr std::array<const char*, 9> kPunctNames = {
    "KEEP_RAW",        "STRIP_PUNCT", "SET_COMMA",   "SET_PERIOD", "SET_QUESTION",
    "SET_EXCLAMATION", "SET_COLON",   "SET_NEWLINE", "SET_BULLET",
};

inline constexpr std::array<const char*, 4> kCaseNames = {
    "KEEP_RAW",
    "CAP_FIRST",
    "LOWER_FIRST",
    "ALL_CAPS",
};

inline constexpr std::array<const char*, 11> kSpanNames = {
    "O", "B_NUMBER", "I_NUMBER", "B_EMAIL", "I_EMAIL", "B_URL", "I_URL", "B_CODE", "I_CODE", "B_UNIT", "I_UNIT",
};

inline constexpr std::size_t kActionStateCount = 15;
inline constexpr std::size_t kPunctProjWidth = 64;
inline constexpr std::size_t kCaseStateCount = 4;
inline constexpr std::size_t kSpanStateCount = 11;
inline constexpr std::size_t kPairFeatureWidth = 131;
inline constexpr std::size_t kPunctEditCount = 9;
inline constexpr std::size_t kLinuxMaxSeqLen = 256;
inline constexpr std::size_t kWindowOverlap = 16;

inline constexpr const char* kWarmupText = "um we can ship today";

struct DecodeSettings {
    double keepBias = 0.2;
    double minSpanProb = 0.5;
    double minPunctEditProb = 0.95;
    double minNonseamPunctEditProb = 0.85;
    double minCaseEditProb = 0.95;
    bool deleteOpeners = false;
    bool useItn = true;
};

struct PairReadout {
    std::array<std::array<float, kPairFeatureWidth>, kPunctEditCount> weight {};
    std::array<float, kPunctEditCount> bias {};
};

template <std::size_t N> struct CrfWeights {
    std::array<double, N> start {};
    std::array<double, N> end {};
    std::array<std::array<double, N>, N> trans {};

    [[nodiscard]] bool isValid() const noexcept;
};

struct CleanupConfig {
    std::uint32_t schemaVersion = 0;
    std::size_t maxSeqLen = 0;
    std::size_t expectedFoldedMatmuls = 0;
    bool prefixTokens = false;
    CrfWeights<kActionStateCount> actionCrf {};
    PairReadout punctPair {};
    DecodeSettings defaultDecode {};
    std::unordered_map<std::string, DecodeSettings> decodeByAsr;

    [[nodiscard]] DecodeSettings decodeFor(AsrProfile profile) const {
        auto it = decodeByAsr.find(asrProfileName(profile));
        if (it != decodeByAsr.end()) {
            return it->second;
        }
        return defaultDecode;
    }

    static bool parse(std::string_view jsonText, CleanupConfig& out, std::string& error);
};

struct WordLogits {
    std::array<float, kActionStateCount> action {};
    std::array<float, kPunctProjWidth> left {};
    std::array<float, kPunctProjWidth> right {};
    std::array<float, kCaseStateCount> caseLogits {};
    std::array<float, kSpanStateCount> span {};

    static bool fromHeads(const std::array<std::vector<float>, 5>& heads, std::size_t tokenCount,
                          std::vector<WordLogits>& out, std::string& error);
};

struct LineDecodeResult {
    std::string text;
    std::vector<std::size_t> states;
    std::vector<Action> actions;
    std::size_t restoredCount = 0;
};

struct CleanupBudget {
    static constexpr std::chrono::milliseconds kBaseWarm {150};
    static constexpr std::chrono::milliseconds kPerExtraWindow {50};
    static constexpr std::chrono::milliseconds kMaxWarm {400};
    static constexpr std::size_t kWordsPerWindow = 140;

    static std::chrono::milliseconds forText(std::string_view text);
};

} // namespace tattle::cleanup
