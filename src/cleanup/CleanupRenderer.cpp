#include "CleanupRenderer.h"

#include "CleanupItn.h"
#include "CleanupSafety.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>

namespace tattle::cleanup::render {

namespace {

template <std::size_t N> std::size_t winner(const std::array<float, N>& logits, double floor) noexcept {
    float peak = -std::numeric_limits<float>::infinity();
    std::size_t best = 0;
    for (std::size_t i = 0; i < N; ++i) {
        if (logits[i] > peak) {
            peak = logits[i];
            best = i;
        }
    }
    if (!std::isfinite(peak)) {
        return 0;
    }
    double total = 0.0;
    for (std::size_t i = 0; i < N; ++i) {
        total += std::exp(static_cast<double>(logits[i] - peak));
    }
    if (total > 0.0 && (1.0 / total) >= floor) {
        return best;
    }
    return 0;
}

std::string applyCasing(std::string_view raw, std::size_t edit) {
    switch (edit) {
        case 1:
            return capFirstScalar(raw);
        case 2:
            return lowerFirstScalar(raw);
        case 3:
            return toUpperUtf8(raw);
        default:
            return std::string(raw);
    }
}

std::string_view stripEndQuotes(std::string_view s) noexcept {
    while (!s.empty()) {
        if (s.ends_with('"') || s.ends_with('\'') || s.ends_with(')') || s.ends_with(']') || s.ends_with('}')) {
            s.remove_suffix(1);
        } else if (s.ends_with("\xE2\x80\x9D") || s.ends_with("\xE2\x80\x99")) {
            s.remove_suffix(3);
        } else {
            break;
        }
    }
    return s;
}

std::string_view stripEndPunctAndDashes(std::string_view s) noexcept {
    while (!s.empty()) {
        const char c = s.back();
        if (c == ',' || c == '.' || c == '?' || c == '!' || c == ';' || c == ':') {
            s.remove_suffix(1);
        } else if (s.ends_with("\xE2\x80\x94") || s.ends_with("\xE2\x80\x93")) {
            s.remove_suffix(3);
        } else {
            break;
        }
    }
    return s;
}

bool containsDash(std::string_view sep) noexcept {
    return sep.find("\xE2\x80\x94") != std::string_view::npos || sep.find("\xE2\x80\x93") != std::string_view::npos ||
           sep.find("--") != std::string_view::npos;
}

bool startsWithCjk(std::string_view s) noexcept {
    if (s.empty()) {
        return false;
    }
    std::size_t pos = 0;
    return isCjkOrFullwidth(decodeUtf8(s, pos));
}

bool endsWithCjk(std::string_view s) noexcept {
    if (s.empty()) {
        return false;
    }
    std::size_t start = s.size() - 1;
    while (start > 0 && (static_cast<unsigned char>(s[start]) & 0xC0) == 0x80) {
        --start;
    }
    std::size_t pos = start;
    return isCjkOrFullwidth(decodeUtf8(s, pos));
}

bool startsUppercaseLetter(std::string_view word) noexcept {
    std::size_t pos = 0;
    while (pos < word.size()) {
        const std::size_t cur = pos;
        const char32_t cp = decodeUtf8(word, pos);
        if (cp == '"' || cp == '\'' || cp == '(' || cp == '[' || cp == '{' || cp == 0x201C || cp == 0x2018 ||
            cp == 0x00AB) {
            continue;
        }
        pos = cur;
        return isUnicodeUpper(decodeUtf8(word, pos));
    }
    return false;
}

bool preservesLowercaseSentenceStart(std::string_view core, std::optional<std::string_view> next) {
    std::size_t pos = 0;
    while (pos < core.size()) {
        const std::size_t cur = pos;
        const char32_t cp = decodeUtf8(core, pos);
        if (cp == '"' || cp == '\'' || cp == '(' || cp == '[' || cp == '{' || cp == 0x201C || cp == 0x2018) {
            continue;
        }
        pos = cur;
        break;
    }
    std::string_view stem = stripEndQuotes(core.substr(pos));
    if (stem.ends_with('.') && stem.find('.') == stem.size() - 1) {
        stem.remove_suffix(1);
    }
    if (stem == "etc" || stem == "vs" || stem == "e.g" || stem == "i.e") {
        return true;
    }
    if ((stem == "git" || stem == "cargo") && next.has_value() && !next->empty()) {
        const std::string_view arg = stripEndQuotes(*next);
        if (!arg.empty() && std::ranges::all_of(arg, [](char c) { return (c >= 'a' && c <= 'z') || c == '-'; })) {
            return true;
        }
    }
    return false;
}

bool danglingNonseamTerminal(std::string_view leftRaw, bool atSentenceStart, std::string_view rightRaw,
                             bool clauseHasWh) {
    const std::string left = itn::norm(leftRaw);
    if (left == "the" || left == "an" || leftRaw == "a" || (atSentenceStart && leftRaw == "A")) {
        return true;
    }
    if (clauseHasWh) {
        return false;
    }
    static constexpr std::array<std::string_view, 23> kPrepositions = {
        "about", "against", "among",   "at",    "between", "by",  "despite", "during",
        "for",   "from",    "in",      "into",  "of",      "on",  "onto",    "through",
        "to",    "toward",  "towards", "under", "upon",    "via", "with",
    };
    const bool isPrep =
        (std::ranges::find(kPrepositions, left) != kPrepositions.end()) || left == "within" || left == "without";
    if (!isPrep) {
        return false;
    }
    std::string right = itn::norm(rightRaw);
    std::string normalized;
    for (std::size_t i = 0; i < right.size();) {
        if (std::string_view(right).substr(i).starts_with("\xE2\x80\x99")) {
            normalized.push_back('\'');
            i += 3;
        } else {
            normalized.push_back(right[i++]);
        }
    }
    static constexpr std::array<std::string_view, 34> kAux = {
        "am",      "is",        "are",    "was",      "were",  "be",      "isn't",  "aren't", "wasn't",
        "weren't", "do",        "does",   "did",      "don't", "doesn't", "didn't", "have",   "has",
        "had",     "haven't",   "hasn't", "hadn't",   "can",   "can't",   "cannot", "could",  "couldn't",
        "should",  "shouldn't", "would",  "wouldn't", "will",  "won't",   "shall",
    };
    return (std::ranges::find(kAux, normalized) != kAux.end()) || normalized == "may" || normalized == "might" ||
           normalized == "must";
}

std::pair<std::string, std::string> applyPunctuation(std::string_view core, std::string_view sep, std::size_t edit,
                                                     std::optional<std::string_view> next) {
    if (edit == 0 || (!next.has_value() && (edit == 7 || edit == 8))) {
        return {std::string(core), std::string(sep)};
    }
    const std::string_view noClose = stripEndQuotes(core);
    const std::string_view closeSuffix = core.substr(noClose.size());
    const std::string_view bare = stripEndPunctAndDashes(noClose);
    std::string_view mark;
    switch (edit) {
        case 2:
            mark = ",";
            break;
        case 3:
            mark = ".";
            break;
        case 4:
            mark = "?";
            break;
        case 5:
            mark = "!";
            break;
        case 6:
            mark = ":";
            break;
        default:
            break;
    }
    std::string out;
    out.reserve(bare.size() + mark.size() + closeSuffix.size());
    out.append(bare);
    out.append(mark);
    out.append(closeSuffix);

    std::string gap;
    if (edit == 7) {
        gap = "\n";
    } else if (edit == 8) {
        gap = "\n- ";
    } else {
        std::size_t pos = 0;
        while (pos < sep.size()) {
            const char32_t cp = decodeUtf8(sep, pos);
            if (cp != 0x2014 && cp != 0x2013 && cp != '-') {
                appendUtf8Char(cp, gap);
            }
        }
        if (gap.empty() && !sep.empty() && next.has_value() && !startsWithCjk(*next) && !endsWithCjk(bare)) {
            gap.push_back(' ');
        }
    }
    return {std::move(out), std::move(gap)};
}

bool endsWithTerminalStem(std::string_view core) noexcept {
    const std::string_view s = stripEndQuotes(core);
    return s.ends_with('.') || s.ends_with('?') || s.ends_with('!') || s.ends_with("\xE3\x80\x82") ||
           s.ends_with("\xEF\xBC\x9F") || s.ends_with("\xEF\xBC\x81");
}

bool endsWithColonStem(std::string_view core) noexcept {
    const std::string_view s = stripEndQuotes(core);
    return s.ends_with(':') || s.ends_with("\xEF\xBC\x9A");
}

bool endsWithRawPunct(std::string_view core, std::string_view sep) noexcept {
    const std::string_view s = stripEndQuotes(core);
    if (!s.empty()) {
        const char c = s.back();
        if (c == ',' || c == '.' || c == '?' || c == '!' || c == ';' || c == ':') {
            return true;
        }
    }
    return containsDash(sep);
}

bool isDeletedSpanTerminal(const Atoms& atoms, std::size_t from, std::size_t to) noexcept {
    for (std::size_t k = from; k < to; ++k) {
        const std::string_view s = stripEndQuotes(atoms.items[k].core);
        if (s.ends_with('.') || s.ends_with('?') || s.ends_with('!')) {
            return true;
        }
    }
    return false;
}

} // namespace

std::string renderLine(const Atoms& atoms, const std::vector<WordLogits>& logits, const std::vector<Action>& actions,
                       const std::vector<std::size_t>& spans, const PairReadout& pair, const DecodeSettings& decode,
                       AsrProfile asr) {
    std::vector<std::size_t> kept;
    kept.reserve(actions.size());
    for (std::size_t i = 0; i < actions.size(); ++i) {
        if (!isDelete(actions[i])) {
            kept.push_back(i);
        }
    }

    std::string out(atoms.leading);
    bool prevEndedSentence = true;
    bool prevEndedProseSentence = true;
    bool clauseHasWh = false;
    std::optional<std::size_t> prevSurvivorEnd;

    std::size_t m = 0;
    while (m < kept.size()) {
        const std::size_t start = kept[m];
        std::size_t i = start;
        std::string core(atoms.items[i].core);
        std::size_t consumed = 1;

        if (decode.useItn && (spans[i] % 2 == 1)) {
            std::size_t end = i + 1;
            while (end < actions.size() && spans[end] == spans[i] + 1) {
                ++end;
            }
            bool allKept = true;
            for (std::size_t k = i; k < end; ++k) {
                if (isDelete(actions[k])) {
                    allKept = false;
                    break;
                }
            }
            if (allKept) {
                static constexpr std::array<ItnKind, 5> kKindMap = {
                    ItnKind::Number, ItnKind::Email, ItnKind::Url, ItnKind::Code, ItnKind::Unit,
                };
                const std::size_t kindIdx = (spans[i] - 1) / 2;
                if (kindIdx < kKindMap.size()) {
                    std::vector<std::string_view> spanWords;
                    spanWords.reserve(end - i);
                    for (std::size_t k = i; k < end; ++k) {
                        spanWords.push_back(atoms.items[k].core);
                    }
                    const std::optional<std::string_view> prevWord =
                        prevSurvivorEnd.has_value()
                            ? std::optional<std::string_view>(atoms.items[*prevSurvivorEnd].core)
                            : std::nullopt;
                    const std::optional<std::string_view> nextAfter =
                        (m + (end - i) < kept.size())
                            ? std::optional<std::string_view>(atoms.items[kept[m + (end - i)]].core)
                            : std::nullopt;
                    if (auto formatted = itn::formatWithContext(kKindMap[kindIdx], spanWords, prevWord, nextAfter)) {
                        core = std::move(*formatted);
                        consumed = end - i;
                        i = end - 1;
                    }
                }
            }
        }

        for (std::size_t k = start; k <= i; ++k) {
            const std::string nw = itn::norm(atoms.items[k].core);
            if (nw == "what" || nw == "which" || nw == "who" || nw == "whom" || nw == "where" || nw == "whatever" ||
                nw == "whichever") {
                clauseHasWh = true;
            }
        }

        const Atom& atom = atoms.items[i];
        const std::optional<std::size_t> next =
            (m + consumed < kept.size()) ? std::optional<std::size_t>(kept[m + consumed]) : std::nullopt;
        const std::optional<std::string_view> nextCore =
            next.has_value() ? std::optional<std::string_view>(atoms.items[*next].core) : std::nullopt;
        const std::size_t right = next.value_or(actions.size());
        const bool seam = right > i + 1;

        std::array<float, kPairFeatureWidth> features {};
        for (std::size_t k = 0; k < kPunctProjWidth; ++k) {
            features[k] = logits[i].left[k];
        }
        if (next.has_value()) {
            for (std::size_t k = 0; k < kPunctProjWidth; ++k) {
                features[kPunctProjWidth + k] = logits[*next].right[k];
            }
        }
        features[128] = seam ? 1.0F : 0.0F;
        features[129] = (atom.core.ends_with(',') || containsDash(atom.trailingSep)) ? 1.0F : 0.0F;
        features[130] = isDeletedSpanTerminal(atoms, i + 1, right) ? 1.0F : 0.0F;

        std::array<float, kPunctEditCount> scores {};
        for (std::size_t e = 0; e < kPunctEditCount; ++e) {
            float s = pair.bias[e];
            for (std::size_t k = 0; k < kPairFeatureWidth; ++k) {
                s += pair.weight[e][k] * features[k];
            }
            scores[e] = s;
        }

        const bool rawPunct = endsWithRawPunct(atom.core, atom.trailingSep);
        for (std::size_t e = 1; e < kPunctEditCount; ++e) {
            const bool allowed = asrProfilePunctuated(asr) ? ((seam || rawPunct) && e >= 1 && e <= 4)
                                                           : (seam || (!rawPunct && e >= 2 && e <= 4));
            if (!allowed || (!next.has_value() && (e == 7 || e == 8))) {
                scores[e] = -std::numeric_limits<float>::infinity();
            }
        }

        bool locked = safety::surfaceLocked(core);
        if (!locked) {
            for (std::size_t k = start; k <= i; ++k) {
                if (safety::surfaceLocked(atoms.items[k].core)) {
                    locked = true;
                    break;
                }
            }
        }

        std::size_t punct = 0;
        if (!locked) {
            const double floor =
                (asrProfilePunctuated(asr) && !seam) ? decode.minNonseamPunctEditProb : decode.minPunctEditProb;
            punct = winner(scores, floor);
        }
        if (!seam && !rawPunct && (punct == 3 || punct == 4) && nextCore.has_value() &&
            danglingNonseamTerminal(atom.core, prevEndedSentence, *nextCore, clauseHasWh)) {
            punct = 0;
        }

        bool cLocked = safety::caseLocked(core);
        if (!cLocked) {
            for (std::size_t k = start; k <= i; ++k) {
                if (safety::caseLocked(atoms.items[k].core)) {
                    cLocked = true;
                    break;
                }
            }
        }

        std::size_t caseEdit = 0;
        if (!cLocked) {
            caseEdit = winner(logits[start].caseLogits, decode.minCaseEditProb);
            const bool preservesLower = preservesLowercaseSentenceStart(core, nextCore);
            if ((!prevEndedSentence || preservesLower) && caseEdit == 1) {
                caseEdit = 0;
            }
            const std::size_t deletedFrom = prevSurvivorEnd.has_value() ? (*prevSurvivorEnd + 1) : 0;
            if (prevEndedProseSentence && deletedFrom < start && caseEdit != 3 && !preservesLower) {
                for (std::size_t k = deletedFrom; k < start; ++k) {
                    if (startsUppercaseLetter(atoms.items[k].core)) {
                        caseEdit = 1;
                        break;
                    }
                }
            }
        }

        const std::string cased = applyCasing(core, caseEdit);
        const std::string_view trailing =
            (!next.has_value() && seam) ? atoms.items.back().trailingSep : atom.trailingSep;
        const auto [renderedCore, renderedSep] = applyPunctuation(cased, trailing, punct, nextCore);
        const bool endedNewline = renderedSep.find('\n') != std::string::npos;
        prevEndedProseSentence = endedNewline || endsWithTerminalStem(renderedCore);
        prevEndedSentence = prevEndedProseSentence || endsWithColonStem(renderedCore);
        if (prevEndedSentence) {
            clauseHasWh = false;
        }
        prevSurvivorEnd = i;
        out.append(renderedCore);
        out.append(renderedSep);
        m += consumed;
    }

    if (decode.useItn) {
        return itn::formatClockText(out);
    }
    return out;
}

} // namespace tattle::cleanup::render
