#include "CleanupSafety.h"

#include "CleanupAtoms.h"
#include "CleanupItn.h"

#include <algorithm>
#include <array>
#include <functional>

namespace tattle::cleanup {

namespace {

bool isWordChar(char32_t cp) noexcept {
    return isUnicodeAlnum(cp) || cp == '_';
}

std::string bareTerm(std::string_view word, const std::function<std::string(std::string_view)>& nfc) {
    std::string lowered = toLowerUtf8(word);
    if (nfc) {
        lowered = nfc(lowered);
    }
    std::size_t start = 0;
    while (start < lowered.size()) {
        std::size_t probe = start;
        const char32_t cp = decodeUtf8(lowered, probe);
        if (isWordChar(cp) || cp == '$' || cp == '#') {
            break;
        }
        start = probe;
    }
    std::size_t end = lowered.size();
    while (end > start) {
        std::size_t prev = end - 1;
        while (prev > start && (static_cast<unsigned char>(lowered[prev]) & 0xC0) == 0x80) {
            --prev;
        }
        std::size_t probe = prev;
        const char32_t cp = decodeUtf8(lowered, probe);
        if (isWordChar(cp) || cp == '%') {
            break;
        }
        end = prev;
    }
    return lowered.substr(start, end - start);
}

std::size_t utf8CodePointCount(std::string_view s) noexcept {
    std::size_t count = 0;
    std::size_t pos = 0;
    while (pos < s.size()) {
        decodeUtf8(s, pos);
        ++count;
    }
    return count;
}

std::string replaceCurlyApostrophe(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size();) {
        if (s.substr(i).starts_with("\xE2\x80\x99")) {
            out.push_back('\'');
            i += 3;
        } else {
            out.push_back(s[i]);
            ++i;
        }
    }
    return out;
}

std::string_view trimEndClosers(std::string_view s) noexcept {
    while (!s.empty()) {
        std::size_t prev = s.size() - 1;
        while (prev > 0 && (static_cast<unsigned char>(s[prev]) & 0xC0) == 0x80) {
            --prev;
        }
        std::size_t probe = prev;
        const char32_t cp = decodeUtf8(s, probe);
        if (cp == '"' || cp == '\'' || cp == 0x201D || cp == 0x2019 || cp == ')' || cp == ']' || cp == '}' ||
            cp == 0x00BB) {
            s = s.substr(0, prev);
        } else {
            break;
        }
    }
    return s;
}

std::string_view trimStartOpeners(std::string_view s) noexcept {
    std::size_t pos = 0;
    while (pos < s.size()) {
        const std::size_t cur = pos;
        const char32_t cp = decodeUtf8(s, pos);
        if (cp == '"' || cp == '\'' || cp == '(' || cp == '[' || cp == '{' || cp == 0x201C || cp == 0x2018 ||
            cp == 0x00AB) {
            continue;
        }
        return s.substr(cur);
    }
    return {};
}

bool endsWithAlnum(std::string_view s) noexcept {
    if (s.empty()) {
        return false;
    }
    std::size_t prev = s.size() - 1;
    while (prev > 0 && (static_cast<unsigned char>(s[prev]) & 0xC0) == 0x80) {
        --prev;
    }
    return isUnicodeAlnum(decodeUtf8(s, prev));
}

bool endsWithAlnumOrApos(std::string_view s) noexcept {
    if (s.empty()) {
        return false;
    }
    std::size_t prev = s.size() - 1;
    while (prev > 0 && (static_cast<unsigned char>(s[prev]) & 0xC0) == 0x80) {
        --prev;
    }
    const char32_t cp = decodeUtf8(s, prev);
    return isUnicodeAlnum(cp) || cp == '\'' || cp == 0x2019;
}

bool endsTerminal(std::string_view word) noexcept {
    const std::string_view s = trimEndClosers(word);
    if (s.empty()) {
        return false;
    }
    std::size_t prev = s.size() - 1;
    while (prev > 0 && (static_cast<unsigned char>(s[prev]) & 0xC0) == 0x80) {
        --prev;
    }
    const char32_t cp = decodeUtf8(s, prev);
    return cp == '.' || cp == '?' || cp == '!' || cp == 0x3002 || cp == 0xFF1F || cp == 0xFF01;
}

bool startsUppercaseLetter(std::string_view word) noexcept {
    std::string_view s = trimStartOpeners(word);
    if (s.empty()) {
        return false;
    }
    std::size_t pos = 0;
    return isUnicodeUpper(decodeUtf8(s, pos));
}

bool hasAnyCjk(std::string_view word) noexcept {
    std::size_t pos = 0;
    while (pos < word.size()) {
        if (isCjkOrFullwidth(decodeUtf8(word, pos))) {
            return true;
        }
    }
    return false;
}

bool hasAnyDigit(std::string_view word) noexcept {
    std::size_t pos = 0;
    while (pos < word.size()) {
        if (isUnicodeDigit(decodeUtf8(word, pos))) {
            return true;
        }
    }
    return false;
}

bool isVocalBackchannel(std::string_view bare) noexcept {
    return bare == "uh-huh" || bare == "mm-hmm" || bare == "mm-hm" || bare == "uh-uh";
}

bool isNegation(std::string_view bare) noexcept {
    return bare == "no" || bare == "not" || bare == "never" || bare == "none" || bare == "nothing" ||
           bare == "nobody" || bare == "cannot" || bare == "neither" || bare == "nor" || bare == "without" ||
           bare.ends_with("n't");
}

bool isProtectedWord(std::string_view word, const ProtectedTerms& terms) {
    const std::string bare = replaceCurlyApostrophe(itn::norm(word));
    if (isVocalBackchannel(bare)) {
        return terms.contains(word);
    }
    return terms.contains(word) || safety::caseLocked(word) || hasAnyCjk(word) ||
           word.find('-') != std::string_view::npos || isNegation(bare);
}

bool isComparisonVerb(std::string_view b) noexcept {
    return b == "behave" || b == "behaves" || b == "behaved" || b == "behaving" || b == "look" || b == "looks" ||
           b == "looked" || b == "looking" || b == "sound" || b == "sounds" || b == "sounded" || b == "sounding" ||
           b == "feel" || b == "feels" || b == "felt" || b == "feeling" || b == "seem" || b == "seems" ||
           b == "seemed" || b == "act" || b == "acts" || b == "acted" || b == "acting";
}

bool isIntensifier(std::string_view b) noexcept {
    return b == "super" || b == "really" || b == "very" || b == "so" || b == "pretty" || b == "totally" ||
           b == "literally" || b == "kinda" || b == "kind";
}

bool pointsAtReference(const std::vector<std::string_view>& words, std::size_t idx) {
    if (idx + 3 > words.size()) {
        return false;
    }
    const std::string prep = itn::norm(words[idx]);
    const std::string det = itn::norm(words[idx + 1]);
    const std::string noun = itn::norm(words[idx + 2]);
    return (prep == "on" || prep == "in") &&
           (det == "the" || det == "this" || det == "that" || det == "my" || det == "your" || det == "our") &&
           (noun == "screenshot" || noun == "screenshots" || noun == "picture" || noun == "image" || noun == "photo" ||
            noun == "mockup" || noun == "diagram" || noun == "example");
}

bool isQuotative(const std::vector<std::string_view>& words, std::size_t i) {
    if (i == 0 || i + 1 == words.size() || itn::norm(words[i]) != "like") {
        return false;
    }
    const std::string left = replaceCurlyApostrophe(itn::norm(words[i - 1]));
    const std::string right = replaceCurlyApostrophe(itn::norm(words[i + 1]));
    const bool leftOk = left == "am" || left == "is" || left == "are" || left == "was" || left == "were" ||
                        left == "be" || left == "been" || left == "i'm" || left == "he's" || left == "she's" ||
                        left == "it's" || left == "we're" || left == "they're" || left == "you're" || left == "say" ||
                        left == "says" || left == "said" || left == "go" || left == "goes" || left == "went";
    if (!leftOk) {
        return false;
    }
    const std::string_view nextRaw = words[i + 1];
    if (nextRaw.starts_with("\"") || nextRaw.starts_with("\xE2\x80\x9C") || nextRaw.starts_with("\xE2\x80\x98")) {
        return true;
    }
    return right == "i" || right == "we" || right == "you" || right == "he" || right == "she" || right == "they" ||
           right == "it" || right == "let's" || right == "wait" || right == "stop" || right == "hey" ||
           right == "wow" || right == "oh" || right == "what" || right == "why" || right == "how";
}

bool isSubordinateIMean(const std::vector<std::string_view>& words, const std::vector<Action>& actions, std::size_t i) {
    if (i == 0 || i + 1 >= words.size()) {
        return false;
    }
    if (actions[i] != Action::DeleteFiller || actions[i + 1] != Action::DeleteFiller) {
        return false;
    }
    if (itn::norm(words[i]) != "i" || itn::norm(words[i + 1]) != "mean") {
        return false;
    }
    if (!endsWithAlnum(words[i - 1])) {
        return false;
    }
    const std::string prev = itn::norm(words[i - 1]);
    return prev == "when" || prev == "whenever" || prev == "what" || prev == "whatever" || prev == "if";
}

bool isGrammaticalVerbLike(const std::vector<std::string_view>& words, std::size_t i) {
    if (i == 0 || i + 1 >= words.size() || itn::norm(words[i]) != "like") {
        return false;
    }
    if (!endsWithAlnumOrApos(words[i - 1])) {
        return false;
    }
    const std::string left = replaceCurlyApostrophe(itn::norm(words[i - 1]));
    const std::string right = replaceCurlyApostrophe(itn::norm(words[i + 1]));
    const bool isGerund = right.size() >= 5 && right.ends_with("ing") && right != "anything" && right != "everything" &&
                          right != "nothing" && right != "something";
    const bool isDefOrGerund = isGerund || right == "the" || right == "this" || right == "that" || right == "these" ||
                               right == "those" || right == "it" || right == "them" || right == "him" ||
                               right == "her" || right == "us" || right == "me" || right == "you" || right == "my" ||
                               right == "our" || right == "your" || right == "his" || right == "its" ||
                               right == "their";
    const bool isAnyNpOrGerund = isDefOrGerund || right == "a" || right == "an";
    std::string prev2;
    if (i >= 2 && endsWithAlnumOrApos(words[i - 2])) {
        prev2 = replaceCurlyApostrophe(itn::norm(words[i - 2]));
    }
    if (left == "don't" || left == "doesn't" || left == "didn't") {
        return isAnyNpOrGerund;
    }
    if (left == "do" || left == "does" || left == "did") {
        return isDefOrGerund && !prev2.empty() && prev2 != "to" && prev2 != "let's" && prev2 != "lets" &&
               prev2 != "can" && prev2 != "could" && prev2 != "will" && prev2 != "would" && prev2 != "shall" &&
               prev2 != "should" && prev2 != "may" && prev2 != "might" && prev2 != "must";
    }
    if (left == "actually" || left == "really") {
        return isAnyNpOrGerund &&
               (prev2 == "i" || prev2 == "you" || prev2 == "we" || prev2 == "they" || prev2 == "who");
    }
    return false;
}

bool isContentLike(const std::vector<std::string_view>& words, const std::vector<Action>& actions, std::size_t i) {
    if (i == 0 || (actions[i] != Action::DeleteFiller && actions[i] != Action::DeleteOpener) ||
        itn::norm(words[i]) != "like") {
        return false;
    }
    const std::string left = itn::norm(words[i - 1]);
    const bool followsOn = endsWithAlnum(words[i - 1]);
    if (followsOn && left == "word") {
        return true;
    }
    if (i + 1 == words.size() || !endsWithAlnum(words[i])) {
        return false;
    }
    const std::string right = itn::norm(words[i + 1]);
    const bool demonstrative = right == "this" || right == "that" || right == "these" || right == "those";
    if (endsTerminal(words[i - 1])) {
        return demonstrative || right == "the";
    }
    if (!followsOn) {
        return false;
    }
    const bool closesClause = (i + 2 == words.size()) || !endsWithAlnum(words[i + 1]);
    return (demonstrative && closesClause) || (isComparisonVerb(left) && !isIntensifier(right)) ||
           pointsAtReference(words, i + 1);
}

bool isIdiomaticLaLa(const std::vector<std::string_view>& words, std::size_t i) {
    if (itn::norm(words[i]) != "la") {
        return false;
    }
    return (i + 1 < words.size() && itn::norm(words[i + 1]) == "la") || (i > 0 && itn::norm(words[i - 1]) == "la");
}

bool isClauseBoundaryRepeat(const std::vector<std::string_view>& words, std::size_t start, std::size_t end) {
    if (end - start != 1 || start == 0 || end + 1 >= words.size()) {
        return false;
    }
    const std::string_view word = words[start];
    if (!word.ends_with(',')) {
        return false;
    }
    const std::string bare = itn::norm(word);
    if ((bare != "it" && bare != "that" && bare != "this") || itn::norm(words[end]) != bare) {
        return false;
    }
    if (!endsWithAlnum(words[start - 1])) {
        return false;
    }
    const std::string prev = itn::norm(words[start - 1]);
    static constexpr std::array<std::string_view, 31> kBlockedPrev = {
        "and",   "but",      "or",     "nor",    "so",    "yet",     "if",      "when",  "whenever", "while", "because",
        "since", "although", "though", "unless", "until", "whereas", "whether", "where", "i",        "you",   "he",
        "she",   "we",       "they",   "who",    "the",   "a",       "an",      "am",    "is",
    };
    if (std::ranges::find(kBlockedPrev, prev) != kBlockedPrev.end() || prev == "are" || prev == "was" ||
        prev == "were") {
        return false;
    }
    if (start == 1 && (prev == "at" || prev == "by" || prev == "for" || prev == "from" || prev == "in" ||
                       prev == "of" || prev == "on" || prev == "to" || prev == "with")) {
        return false;
    }
    const std::string next2 = replaceCurlyApostrophe(itn::norm(words[end + 1]));
    return next2 != "i" && next2 != "you" && next2 != "he" && next2 != "she" && next2 != "we" && next2 != "they" &&
           next2 != "the" && next2 != "a" && next2 != "an" && next2 != "my" && next2 != "our" && next2 != "your" &&
           next2 != "his" && next2 != "her" && next2 != "their";
}

bool isClauseFinalActually(const std::vector<std::string_view>& words, const std::vector<Action>& actions,
                           std::size_t start, std::size_t end) {
    if (end - start < 2) {
        return false;
    }
    bool anyCorr = false;
    for (std::size_t i = start; i < end; ++i) {
        if (actions[i] == Action::DeleteCorrection) {
            anyCorr = true;
            break;
        }
    }
    if (!anyCorr || itn::norm(words[end - 1]) != "actually") {
        return false;
    }
    const auto trimmed = trimEndClosers(words[end - 1]);
    return end == words.size() || endsTerminal(words[end - 1]) || trimmed.ends_with(';') || trimmed.ends_with(':');
}

bool pairedReplacementAllows(const std::vector<std::string_view>& words, std::size_t start, std::size_t end,
                             std::size_t i, const ProtectedTerms& terms) {
    if (end >= words.size()) {
        return false;
    }
    const std::string_view word = words[i];
    const std::string bare = replaceCurlyApostrophe(itn::norm(word));
    const std::string_view right = words[end];
    const std::string rightBare = replaceCurlyApostrophe(itn::norm(right));
    if (isNegation(bare)) {
        bool hasCue = false;
        if (bare == "no" && rightBare != "what" && rightBare != "why" && rightBare != "how" && rightBare != "where" &&
            rightBare != "who" && rightBare != "when") {
            for (std::size_t j = start; j < end; ++j) {
                const std::string nj = itn::norm(words[j]);
                if (nj == "wait" || nj == "sorry" || nj == "mean" || nj == "meant" || nj == "instead" ||
                    nj == "rather") {
                    hasCue = true;
                    break;
                }
            }
        }
        if (!hasCue && !isNegation(rightBare)) {
            return false;
        }
    }
    if (hasAnyDigit(word) && !hasAnyDigit(right) && !itn::formatNumber({right}).has_value()) {
        return false;
    }
    if (hasAnyCjk(word) && !hasAnyCjk(right)) {
        return false;
    }
    if ((safety::surfaceLocked(word) || word.find('-') != std::string_view::npos) && !safety::surfaceLocked(right) &&
        right.find('-') == std::string_view::npos && !(startsUppercaseLetter(word) && startsUppercaseLetter(right))) {
        return false;
    }
    if (terms.contains(word) && !terms.contains(right) && !safety::surfaceLocked(right) &&
        !(startsUppercaseLetter(word) && startsUppercaseLetter(right))) {
        return false;
    }
    return true;
}

std::vector<bool> repeatedMask(const std::vector<std::string_view>& words, const std::vector<Action>& actions,
                               std::size_t start, std::size_t end) {
    const std::size_t len = end - start;
    std::vector<bool> validTail(len + 1, false);
    std::vector<std::pair<std::size_t, bool>> stepEnd(len, {0, false});
    std::vector<bool> hasStep(len, false);
    validTail[len] = true;
    for (std::size_t off = len; off > 0; --off) {
        const std::size_t cur = off - 1;
        const std::size_t idx = start + cur;
        if (actions[idx] == Action::DeleteFiller && validTail[cur + 1]) {
            validTail[cur] = true;
            stepEnd[cur] = {cur + 1, false};
            hasStep[cur] = true;
            continue;
        }
        for (std::size_t nextOff = len; nextOff > cur; --nextOff) {
            if (!validTail[nextOff]) {
                continue;
            }
            const std::size_t n = nextOff - cur;
            if (end + n > words.size()) {
                continue;
            }
            bool rightKept = true;
            for (std::size_t k = 0; k < n; ++k) {
                if (isDelete(actions[end + k])) {
                    rightKept = false;
                    break;
                }
            }
            if (!rightKept) {
                continue;
            }
            bool match = true;
            for (std::size_t k = 0; k < n; ++k) {
                const std::string na = itn::norm(words[idx + k]);
                if (na.empty() || na != itn::norm(words[end + k])) {
                    match = false;
                    break;
                }
            }
            if (!match) {
                continue;
            }
            if (n == 1) {
                const std::string na = itn::norm(words[idx]);
                if (na == "no" || na == "not" || na == "never") {
                    continue;
                }
            }
            validTail[cur] = true;
            stepEnd[cur] = {nextOff, true};
            hasStep[cur] = true;
            break;
        }
    }
    std::vector<bool> mask(len, false);
    for (std::size_t cur = 0; cur < len; ++cur) {
        if (!validTail[cur]) {
            continue;
        }
        std::size_t p = cur;
        while (p < len && hasStep[p]) {
            const auto [nextOff, isRep] = stepEnd[p];
            if (isRep) {
                for (std::size_t k = p; k < nextOff; ++k) {
                    mask[k] = true;
                }
            }
            p = nextOff;
        }
        break;
    }
    return mask;
}

} // namespace

ProtectedTerms::ProtectedTerms(const std::vector<std::string>& terms,
                               const std::function<std::string(std::string_view)>& nfcNormalizer)
    : m_nfc(nfcNormalizer) {
    for (const auto& term : terms) {
        std::size_t pos = 0;
        while (pos < term.size()) {
            while (pos < term.size()) {
                const std::size_t cur = pos;
                if (!isUnicodeWhitespace(decodeUtf8(term, pos))) {
                    pos = cur;
                    break;
                }
            }
            if (pos >= term.size()) {
                break;
            }
            const std::size_t start = pos;
            while (pos < term.size()) {
                const std::size_t cur = pos;
                if (isUnicodeWhitespace(decodeUtf8(term, pos))) {
                    pos = cur;
                    break;
                }
            }
            const std::string b = bareTerm(std::string_view(term).substr(start, pos - start), m_nfc);
            if (utf8CodePointCount(b) >= 2) {
                m_terms.insert(b);
            }
        }
    }
}

bool ProtectedTerms::contains(std::string_view word) const {
    if (m_terms.empty()) {
        return false;
    }
    return m_terms.contains(bareTerm(word, m_nfc));
}

namespace safety {

bool surfaceLocked(std::string_view word) {
    if (hasAnyCjk(word) || word.starts_with("--")) {
        return true;
    }
    if (word.find_first_of("@/\\_`-") != std::string_view::npos) {
        return true;
    }
    static constexpr std::array<std::string_view, 7> kCjkPunct = {
        "\xE3\x80\x82", "\xE3\x80\x81", "\xEF\xBC\x8C", "\xEF\xBC\x81", "\xEF\xBC\x9F", "\xEF\xBC\x9A", "\xEF\xBC\x9B",
    };
    for (auto p : kCjkPunct) {
        if (word.find(p) != std::string_view::npos) {
            return true;
        }
    }
    if (hasAnyDigit(word)) {
        const std::string n = itn::norm(word);
        if (!std::ranges::all_of(n, [](char c) { return c >= '0' && c <= '9'; })) {
            return true;
        }
    }
    // Mixed internal lower->upper (camelCase / PascalCase)
    std::size_t pos = 0;
    if (pos < word.size()) {
        char32_t prev = decodeUtf8(word, pos);
        while (pos < word.size()) {
            const char32_t cur = decodeUtf8(word, pos);
            if (isUnicodeLower(prev) && isUnicodeUpper(cur)) {
                return true;
            }
            prev = cur;
        }
    }
    // Dotted token with >1 alphanumeric segments (e.g. main.rs, foo.bar)
    if (word.find('.') != std::string_view::npos) {
        int alnumParts = 0;
        std::size_t segStart = 0;
        while (segStart <= word.size()) {
            const std::size_t dot = word.find('.', segStart);
            const std::string_view part =
                (dot == std::string_view::npos) ? word.substr(segStart) : word.substr(segStart, dot - segStart);
            std::size_t pp = 0;
            bool anyAlnum = false;
            while (pp < part.size()) {
                if (isUnicodeAlnum(decodeUtf8(part, pp))) {
                    anyAlnum = true;
                    break;
                }
            }
            if (anyAlnum) {
                ++alnumParts;
            }
            if (dot == std::string_view::npos) {
                break;
            }
            segStart = dot + 1;
        }
        if (alnumParts > 1) {
            return true;
        }
    }
    return false;
}

bool caseLocked(std::string_view word) {
    return surfaceLocked(word) || hasAnyDigit(word);
}

std::size_t enforce(const std::vector<std::string_view>& words, std::vector<Action>& actions,
                    const std::vector<bool>& paired, const ProtectedTerms& terms) {
    std::size_t restored = 0;
    std::size_t start = 0;
    const std::size_t nTotal = actions.size();
    while (start < nTotal) {
        if (!isDelete(actions[start])) {
            ++start;
            continue;
        }
        std::size_t end = start;
        if (actions[start] == Action::DeleteFiller || actions[start] == Action::DeleteOpener) {
            const Action kind = actions[start];
            while (end < nTotal && actions[end] == kind) {
                ++end;
            }
        } else {
            while (end < nTotal && isDelete(actions[end])) {
                ++end;
            }
        }

        // Cross-terminal protection
        bool prevNonTerminal = false;
        for (std::size_t p = start; p > 0; --p) {
            if (!isDelete(actions[p - 1])) {
                prevNonTerminal = !endsTerminal(words[p - 1]);
                break;
            }
        }
        if (prevNonTerminal) {
            std::size_t termIdx = nTotal;
            for (std::size_t i = start; i < end; ++i) {
                if (endsTerminal(words[i])) {
                    termIdx = i;
                    break;
                }
            }
            bool allFillersToTerm = true;
            if (termIdx < end) {
                for (std::size_t i = start; i <= termIdx; ++i) {
                    if (actions[i] != Action::DeleteFiller) {
                        allFillersToTerm = false;
                        break;
                    }
                }
                if (!allFillersToTerm) {
                    const std::size_t n = termIdx + 1 - start;
                    bool exactRepeat = (end + n <= words.size());
                    if (exactRepeat) {
                        for (std::size_t k = 0; k < n; ++k) {
                            if (isDelete(actions[end + k])) {
                                exactRepeat = false;
                                break;
                            }
                            const std::string na = itn::norm(words[start + k]);
                            if (na.empty() || na != itn::norm(words[end + k])) {
                                exactRepeat = false;
                                break;
                            }
                        }
                    }
                    if (exactRepeat && n == 1) {
                        const std::string na = itn::norm(words[start]);
                        if (na == "no" || na == "not" || na == "never" || !endsTerminal(words[end])) {
                            exactRepeat = false;
                        }
                    }
                    if (!exactRepeat) {
                        for (std::size_t i = start; i <= termIdx; ++i) {
                            actions[i] = Action::Keep;
                        }
                        restored += n;
                        start = termIdx + 1;
                        continue;
                    }
                }
            }
        }

        const std::size_t len = end - start;
        const bool spanPaired = (start == 0) || !paired[start - 1] || isDelete(actions[start - 1]);
        const auto repeated = repeatedMask(words, actions, start, end);
        bool veto = isClauseFinalActually(words, actions, start, end) || isClauseBoundaryRepeat(words, start, end);
        if (!veto) {
            for (std::size_t i = start; i < end; ++i) {
                if (((isQuotative(words, i) || isGrammaticalVerbLike(words, i)) && isDelete(actions[i])) ||
                    isIdiomaticLaLa(words, i) ||
                    (!repeated[i - start] && isProtectedWord(words[i], terms) &&
                     !(spanPaired && paired[i] && pairedReplacementAllows(words, start, end, i, terms)))) {
                    veto = true;
                    break;
                }
            }
        }
        if (veto) {
            for (std::size_t i = start; i < end; ++i) {
                actions[i] = Action::Keep;
            }
            restored += len;
        } else {
            for (std::size_t i = start; i < end; ++i) {
                if (isContentLike(words, actions, i)) {
                    actions[i] = Action::Keep;
                    ++restored;
                }
                if (isSubordinateIMean(words, actions, i)) {
                    actions[i] = Action::Keep;
                    actions[i + 1] = Action::Keep;
                    restored += 2;
                }
            }
        }
        start = end;
    }

    if (!actions.empty() && std::ranges::all_of(actions, isDelete)) {
        restored += actions.size();
        std::ranges::fill(actions, Action::Keep);
    }
    return restored;
}

} // namespace safety

} // namespace tattle::cleanup
