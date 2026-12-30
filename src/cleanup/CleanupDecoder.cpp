#include "CleanupDecoder.h"

#include "CleanupCrf.h"
#include "CleanupJson.h"
#include "CleanupRenderer.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace tattle::cleanup {

namespace {

bool readFiniteDouble(const json::Value& v, double& out) noexcept {
    const double* p = v.asNumber();
    if (!p || !std::isfinite(*p)) {
        return false;
    }
    out = *p;
    return true;
}

bool readFiniteFloat(const json::Value& v, float& out) noexcept {
    double d = 0.0;
    if (!readFiniteDouble(v, d)) {
        return false;
    }
    const auto f = static_cast<float>(d);
    if (!std::isfinite(f)) {
        return false;
    }
    out = f;
    return true;
}

bool readDecodeSettings(const json::Value& obj, DecodeSettings& out, std::string& error) {
    if (!obj.isObject()) {
        error = "decode settings must be an object";
        return false;
    }
    auto readOptDouble = [&](std::string_view key, double& target) -> bool {
        if (const auto* v = obj.find(key)) {
            if (!readFiniteDouble(*v, target)) {
                error = "decode field must be finite number: " + std::string(key);
                return false;
            }
        }
        return true;
    };
    auto readOptBool = [&](std::string_view key, bool& target) -> bool {
        if (const auto* v = obj.find(key)) {
            const bool* b = v->asBool();
            if (!b) {
                error = "decode field must be bool: " + std::string(key);
                return false;
            }
            target = *b;
        }
        return true;
    };
    if (!readOptDouble("keep_bias", out.keepBias) || !readOptDouble("min_span_prob", out.minSpanProb) ||
        !readOptDouble("min_punct_edit_prob", out.minPunctEditProb) ||
        !readOptDouble("min_nonseam_punct_edit_prob", out.minNonseamPunctEditProb) ||
        !readOptDouble("min_case_edit_prob", out.minCaseEditProb) ||
        !readOptBool("delete_openers", out.deleteOpeners) || !readOptBool("use_itn", out.useItn)) {
        return false;
    }
    auto validProb = [](double p) { return std::isfinite(p) && p >= 0.0 && p <= 1.0; };
    if (!std::isfinite(out.keepBias) || !validProb(out.minSpanProb) || !validProb(out.minPunctEditProb) ||
        !validProb(out.minCaseEditProb) || !validProb(out.minNonseamPunctEditProb)) {
        error = "cleanup v3 thresholds must be finite probabilities";
        return false;
    }
    return true;
}

template <std::size_t N>
bool checkLabels(const json::Value& heads, std::string_view name, const std::array<const char*, N>& expected,
                 std::string& error) {
    const auto* val = heads.find(name);
    const auto* arr = val ? val->asArray() : nullptr;
    if (!arr || arr->size() != N) {
        error = "cleanup v3 " + std::string(name) + " labels do not match decoder";
        return false;
    }
    for (std::size_t i = 0; i < N; ++i) {
        const std::string* s = (*arr)[i].asString();
        if (!s || *s != expected[i]) {
            error = "cleanup v3 " + std::string(name) + " labels do not match decoder";
            return false;
        }
    }
    return true;
}

} // namespace

bool CleanupConfig::parse(std::string_view jsonText, CleanupConfig& out, std::string& error) {
    json::Value root;
    if (!json::parse(jsonText, root, error)) {
        error = "cleanup v3 runtime: " + error;
        return false;
    }
    CleanupConfig cfg;
    double schemaVer = 0.0;
    double maxSeq = 0.0;
    double expectedFolds = 0.0;
    const auto* sv = root.find("schema_version");
    const auto* ms = root.find("max_seq_len");
    const auto* ef = root.find("expected_folded_matmuls");
    if (!sv || !readFiniteDouble(*sv, schemaVer) || schemaVer != 3.0 || !ms || !readFiniteDouble(*ms, maxSeq) ||
        maxSeq < 5.0 || maxSeq > 512.0 || std::floor(maxSeq) != maxSeq) {
        error = "cleanup v3 requires schema_version 3 and max_seq_len 5..512";
        return false;
    }
    cfg.schemaVersion = 3;
    cfg.maxSeqLen = static_cast<std::size_t>(maxSeq);
    if (!ef || !readFiniteDouble(*ef, expectedFolds) || expectedFolds < 0.0 || expectedFolds > 100000.0 ||
        std::floor(expectedFolds) != expectedFolds) {
        error = "cleanup v3 requires valid expected_folded_matmuls";
        return false;
    }
    cfg.expectedFoldedMatmuls = static_cast<std::size_t>(expectedFolds);

    if (const auto* pt = root.find("prefix_tokens")) {
        const bool* b = pt->asBool();
        if (!b) {
            error = "cleanup v3 prefix_tokens must be boolean";
            return false;
        }
        cfg.prefixTokens = *b;
    }

    const auto* crfVal = root.find("action_crf");
    const auto* startArr = crfVal && crfVal->find("start") ? crfVal->find("start")->asArray() : nullptr;
    const auto* endArr = crfVal && crfVal->find("end") ? crfVal->find("end")->asArray() : nullptr;
    const auto* transArr = crfVal && crfVal->find("trans") ? crfVal->find("trans")->asArray() : nullptr;
    if (!startArr || !endArr || !transArr || startArr->size() != kActionStateCount ||
        endArr->size() != kActionStateCount || transArr->size() != kActionStateCount) {
        error = "invalid cleanup CRF dimensions or non-finite weights";
        return false;
    }
    for (std::size_t i = 0; i < kActionStateCount; ++i) {
        if (!readFiniteDouble((*startArr)[i], cfg.actionCrf.start[i]) ||
            !readFiniteDouble((*endArr)[i], cfg.actionCrf.end[i])) {
            error = "invalid cleanup CRF dimensions or non-finite weights";
            return false;
        }
        const auto* row = (*transArr)[i].asArray();
        if (!row || row->size() != kActionStateCount) {
            error = "invalid cleanup CRF dimensions or non-finite weights";
            return false;
        }
        for (std::size_t j = 0; j < kActionStateCount; ++j) {
            if (!readFiniteDouble((*row)[j], cfg.actionCrf.trans[i][j])) {
                error = "invalid cleanup CRF dimensions or non-finite weights";
                return false;
            }
        }
    }

    const auto* ppVal = root.find("punct_pair");
    const auto* wArr = ppVal && ppVal->find("weight") ? ppVal->find("weight")->asArray() : nullptr;
    const auto* bArr = ppVal && ppVal->find("bias") ? ppVal->find("bias")->asArray() : nullptr;
    if (!wArr || !bArr || wArr->size() != kPunctEditCount || bArr->size() != kPunctEditCount) {
        error = "cleanup v3 punct_pair must have finite weight[9,131] and bias[9]";
        return false;
    }
    for (std::size_t e = 0; e < kPunctEditCount; ++e) {
        if (!readFiniteFloat((*bArr)[e], cfg.punctPair.bias[e])) {
            error = "cleanup v3 punct_pair must have finite weight[9,131] and bias[9]";
            return false;
        }
        const auto* row = (*wArr)[e].asArray();
        if (!row || row->size() != kPairFeatureWidth) {
            error = "cleanup v3 punct_pair must have finite weight[9,131] and bias[9]";
            return false;
        }
        for (std::size_t k = 0; k < kPairFeatureWidth; ++k) {
            if (!readFiniteFloat((*row)[k], cfg.punctPair.weight[e][k])) {
                error = "cleanup v3 punct_pair must have finite weight[9,131] and bias[9]";
                return false;
            }
        }
    }

    if (const auto* dVal = root.find("decode")) {
        if (!readDecodeSettings(*dVal, cfg.defaultDecode, error)) {
            return false;
        }
    }
    if (const auto* byAsr = root.find("decode_by_asr")) {
        const auto* obj = byAsr->asObject();
        if (!obj) {
            error = "cleanup v3 decode_by_asr must be an object";
            return false;
        }
        for (const auto& [name, val] : *obj) {
            DecodeSettings d = cfg.defaultDecode;
            if (!readDecodeSettings(val, d, error)) {
                return false;
            }
            cfg.decodeByAsr.insert_or_assign(name, d);
        }
    }

    const auto* schemaVal = root.find("schema");
    const auto* headsVal = schemaVal ? schemaVal->find("heads") : nullptr;
    if (!headsVal || !headsVal->isObject()) {
        error = "cleanup v3 schema.heads missing";
        return false;
    }
    if (!checkLabels(*headsVal, "action", kActionNames, error) ||
        !checkLabels(*headsVal, "punct_edit", kPunctNames, error) ||
        !checkLabels(*headsVal, "case_edit", kCaseNames, error) || !checkLabels(*headsVal, "span", kSpanNames, error)) {
        return false;
    }

    out = std::move(cfg);
    return true;
}

bool WordLogits::fromHeads(const std::array<std::vector<float>, 5>& heads, std::size_t tokenCount,
                           std::vector<WordLogits>& out, std::string& error) {
    for (std::size_t h = 0; h < 5; ++h) {
        if (heads[h].size() != tokenCount * kOutputWidths[h]) {
            error = "cleanup v3 head dimensions are invalid";
            return false;
        }
        for (float v : heads[h]) {
            if (!std::isfinite(v)) {
                error = "cleanup v3 head values contain non-finite entries";
                return false;
            }
        }
    }
    out.assign(tokenCount, WordLogits {});
    for (std::size_t i = 0; i < tokenCount; ++i) {
        for (std::size_t j = 0; j < kActionStateCount; ++j) {
            out[i].action[j] = heads[0][i * kActionStateCount + j];
        }
        for (std::size_t j = 0; j < kPunctProjWidth; ++j) {
            out[i].left[j] = heads[1][i * kPunctProjWidth + j];
            out[i].right[j] = heads[2][i * kPunctProjWidth + j];
        }
        for (std::size_t j = 0; j < kCaseStateCount; ++j) {
            out[i].caseLogits[j] = heads[3][i * kCaseStateCount + j];
        }
        for (std::size_t j = 0; j < kSpanStateCount; ++j) {
            out[i].span[j] = heads[4][i * kSpanStateCount + j];
        }
    }
    return true;
}

std::chrono::milliseconds CleanupBudget::forText(std::string_view text) {
    std::size_t totalWindows = 0;
    std::size_t lineStart = 0;
    while (lineStart <= text.size()) {
        const std::size_t nl = text.find('\n', lineStart);
        const std::string_view line =
            (nl == std::string_view::npos) ? text.substr(lineStart) : text.substr(lineStart, nl - lineStart);
        std::size_t wordCount = 0;
        bool inWord = false;
        for (char c : line) {
            const bool ws = (c == ' ' || c == '\t' || c == '\r' || c == '\v' || c == '\f');
            if (!ws && !inWord) {
                ++wordCount;
                inWord = true;
            } else if (ws) {
                inWord = false;
            }
        }
        if (wordCount > 0) {
            totalWindows += (wordCount + kWordsPerWindow - 1) / kWordsPerWindow;
        }
        if (nl == std::string_view::npos) {
            break;
        }
        lineStart = nl + 1;
    }
    if (totalWindows <= 1) {
        return kBaseWarm;
    }
    const auto extra = kPerExtraWindow * static_cast<std::int64_t>(totalWindows - 1);
    return std::min(kBaseWarm + extra, kMaxWarm);
}

bool decodeLine(const Atoms& atoms, const std::vector<WordLogits>& logits, const CleanupConfig& config, AsrProfile asr,
                const ProtectedTerms& protectedTerms, LineDecodeResult& out, std::string& error) {
    if (atoms.items.size() != logits.size()) {
        error = "cleanup v3 atom count mismatch";
        return false;
    }
    const DecodeSettings settings = config.decodeFor(asr);
    std::vector<std::array<float, kActionStateCount>> emissions(logits.size());
    std::vector<std::array<float, kSpanStateCount>> spanEmissions(logits.size());
    for (std::size_t i = 0; i < logits.size(); ++i) {
        emissions[i] = logits[i].action;
        if (!settings.deleteOpeners) {
            emissions[i][1] = -std::numeric_limits<float>::infinity();
            emissions[i][2] = -std::numeric_limits<float>::infinity();
        }
        spanEmissions[i] = logits[i].span;
    }

    auto states = crf::makeActionCrf(config.actionCrf, settings.keepBias).gated(emissions, settings.minSpanProb);
    const auto spans = crf::makeSpanCrf().gatedBio(spanEmissions, settings.minSpanProb);

    std::vector<Action> actions(states.size());
    std::vector<bool> paired(states.size());
    std::vector<std::string_view> words(atoms.items.size());
    for (std::size_t i = 0; i < states.size(); ++i) {
        actions[i] = crf::actionForState(states[i]);
        paired[i] = states[i] >= 11;
        words[i] = atoms.items[i].core;
    }

    const std::size_t restored = safety::enforce(words, actions, paired, protectedTerms);
    for (std::size_t i = 0; i < states.size(); ++i) {
        if (!isDelete(actions[i])) {
            states[i] = 0;
        }
    }

    out.text = render::renderLine(atoms, logits, actions, spans, config.punctPair, settings, asr);
    out.states = std::move(states);
    out.actions = std::move(actions);
    out.restoredCount = restored;
    return true;
}

} // namespace tattle::cleanup
