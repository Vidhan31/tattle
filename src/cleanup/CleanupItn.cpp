#include "CleanupItn.h"

#include "CleanupAtoms.h"
#include "CleanupSafety.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <limits>
#include <ranges>
#include <span>

namespace tattle::cleanup::itn {

namespace {

using PairVal = std::pair<std::string_view, std::uint64_t>;
using PairStr = std::pair<std::string_view, std::string_view>;

struct OrdinalEntry {
    std::string_view word;
    std::uint64_t value;
    std::string_view suffix;
};

constexpr std::array<PairVal, 21> kOnes = {{
    {"zero", 0},       {"oh", 0},        {"one", 1},       {"two", 2},       {"three", 3},    {"four", 4},
    {"five", 5},       {"six", 6},       {"seven", 7},     {"eight", 8},     {"nine", 9},     {"ten", 10},
    {"eleven", 11},    {"twelve", 12},   {"thirteen", 13}, {"fourteen", 14}, {"fifteen", 15}, {"sixteen", 16},
    {"seventeen", 17}, {"eighteen", 18}, {"nineteen", 19},
}};

constexpr std::array<PairVal, 8> kTens = {{
    {"twenty", 20},
    {"thirty", 30},
    {"forty", 40},
    {"fifty", 50},
    {"sixty", 60},
    {"seventy", 70},
    {"eighty", 80},
    {"ninety", 90},
}};

constexpr std::array<PairVal, 3> kScales = {{
    {"thousand", 1000},
    {"million", 1000000},
    {"billion", 1000000000},
}};

constexpr std::array<OrdinalEntry, 27> kOrdinals = {{
    {"first", 1, "st"},        {"second", 2, "nd"},      {"third", 3, "rd"},       {"fourth", 4, "th"},
    {"fifth", 5, "th"},        {"sixth", 6, "th"},       {"seventh", 7, "th"},     {"eighth", 8, "th"},
    {"ninth", 9, "th"},        {"tenth", 10, "th"},      {"eleventh", 11, "th"},   {"twelfth", 12, "th"},
    {"thirteenth", 13, "th"},  {"fourteenth", 14, "th"}, {"fifteenth", 15, "th"},  {"sixteenth", 16, "th"},
    {"seventeenth", 17, "th"}, {"eighteenth", 18, "th"}, {"nineteenth", 19, "th"}, {"twentieth", 20, "th"},
    {"thirtieth", 30, "th"},   {"fortieth", 40, "th"},   {"fiftieth", 50, "th"},   {"sixtieth", 60, "th"},
    {"seventieth", 70, "th"},  {"eightieth", 80, "th"},  {"ninetieth", 90, "th"},
}};

constexpr std::array<PairStr, 8> kCurrencies = {{
    {"dollar", "$"},
    {"dollars", "$"},
    {"buck", "$"},
    {"bucks", "$"},
    {"euro", "\xE2\x82\xAC"},
    {"euros", "\xE2\x82\xAC"},
    {"pound", "\xC2\xA3"},
    {"pounds", "\xC2\xA3"},
}};

constexpr std::array<PairStr, 71> kUnits = {{
    {"millisecond", "millisecond"},
    {"milliseconds", "milliseconds"},
    {"ms", "ms"},
    {"second", "second"},
    {"seconds", "seconds"},
    {"sec", "s"},
    {"secs", "s"},
    {"minute", "minute"},
    {"minutes", "minutes"},
    {"min", "min"},
    {"mins", "min"},
    {"hour", "hour"},
    {"hours", "hours"},
    {"hr", "hr"},
    {"hrs", "hrs"},
    {"kilogram", "kg"},
    {"kilograms", "kg"},
    {"kilo", "kg"},
    {"kilos", "kg"},
    {"gram", "g"},
    {"grams", "g"},
    {"milligram", "milligram"},
    {"milligrams", "milligrams"},
    {"pound", "lb"},
    {"pounds", "lb"},
    {"ounce", "oz"},
    {"ounces", "oz"},
    {"kilometer", "km"},
    {"kilometers", "km"},
    {"kilometre", "km"},
    {"kilometres", "km"},
    {"meter", "m"},
    {"meters", "m"},
    {"metre", "m"},
    {"metres", "m"},
    {"centimeter", "cm"},
    {"centimeters", "cm"},
    {"millimeter", "mm"},
    {"millimeters", "mm"},
    {"mile", "mi"},
    {"miles", "mi"},
    {"foot", "ft"},
    {"feet", "ft"},
    {"inch", "in"},
    {"inches", "in"},
    {"byte", "B"},
    {"bytes", "B"},
    {"kilobyte", "KB"},
    {"kilobytes", "KB"},
    {"megabyte", "MB"},
    {"megabytes", "MB"},
    {"meg", "MB"},
    {"megs", "MB"},
    {"gigabyte", "GB"},
    {"gigabytes", "GB"},
    {"gig", "GB"},
    {"gigs", "GB"},
    {"terabyte", "TB"},
    {"terabytes", "TB"},
    {"hertz", "Hz"},
    {"kilohertz", "kHz"},
    {"megahertz", "MHz"},
    {"gigahertz", "GHz"},
    {"watt", "W"},
    {"watts", "W"},
    {"kilowatt", "kW"},
    {"kilowatts", "kW"},
    {"volt", "V"},
    {"volts", "V"},
    {"amp", "A"},
    {"amps", "A"},
}};

constexpr std::array<PairStr, 3> kUnitsExtra = {{
    {"pixel", "px"},
    {"pixels", "px"},
    {"mph", "mph"},
}};

constexpr std::array<PairStr, 18> kSymbols = {{
    {"at", "@"},
    {"dot", "."},
    {"period", "."},
    {"point", "."},
    {"slash", "/"},
    {"backslash", "\\"},
    {"colon", ":"},
    {"dash", "-"},
    {"hyphen", "-"},
    {"minus", "-"},
    {"underscore", "_"},
    {"plus", "+"},
    {"hash", "#"},
    {"pound", "#"},
    {"question", "?"},
    {"equals", "="},
    {"ampersand", "&"},
    {"tilde", "~"},
}};

constexpr std::array<std::string_view, 22> kWebTlds = {
    "com", "org", "net", "io", "dev", "ai", "co", "app", "edu", "gov", "ly",
    "gg",  "xyz", "me",  "uk", "ca",  "de", "fr", "jp",  "sh",  "so",  "to",
};

constexpr std::array<std::string_view, 32> kEmailTlds = {
    "com", "org", "net", "io", "dev", "ai", "co", "app", "edu", "gov", "ly", "gg", "xyz", "me", "uk",   "ca",
    "de",  "fr",  "jp",  "us", "au",  "eu", "nl", "ch",  "se",  "nz",  "in", "br", "es",  "it", "info", "biz",
};

constexpr std::array<std::string_view, 67> kLocalBlockedSuffixes = {
    "rs",        "ts",    "tsx",     "js",   "jsx",  "py",  "go",  "sh",   "zsh",  "so",   "md",   "mdx",
    "json",      "jsonl", "ndjson",  "toml", "yaml", "yml", "txt", "html", "css",  "scss", "sql",  "swift",
    "kt",        "java",  "rb",      "php",  "cpp",  "hpp", "c",   "h",    "wgsl", "onnx", "gguf", "plist",
    "xcprivacy", "proto", "graphql", "tf",   "nix",  "lua", "zig", "csv",  "xml",  "pdf",  "png",  "jpg",
    "jpeg",      "svg",   "gif",     "mp3",  "mp4",  "wav", "zip", "tar",  "gz",   "dmg",  "pkg",  "app",
    "exe",       "dll",   "log",     "env",  "lock", "bak", "tmp",
};

constexpr std::array<std::string_view, 15> kLocalBlockedSuffixesExtra = {
    "cfg", "ini", "conf", "com", "org", "net", "io", "dev", "ai", "edu", "gov", "xyz", "gg", "me", "co",
};

constexpr std::array<std::string_view, 10> kTimeLeads = {
    "at", "by", "around", "until", "till", "til", "before", "after", "from", "between",
};

constexpr std::array<std::string_view, 6> kMeridiems = {
    "am", "pm", "a.m", "p.m", "a.m.", "p.m.",
};

constexpr std::array<std::string_view, 26> kAmountLeads = {
    "priced", "trading", "trades", "traded", "valued",  "sold",      "selling",   "costs",   "cost",
    "rated",  "capped",  "pegged", "peaked", "pinned",  "locked",    "measured",  "clocked", "benchmarked",
    "stayed", "grew",    "fell",   "rose",   "dropped", "increased", "decreased", "reduced",
};

constexpr std::array<std::string_view, 37> kAmountFollowers = {
    "percent", "percentage", "per",     "times", "x",     "a",    "an",      "each",   "apiece", "points",
    "point",   "gb",         "mb",      "kb",    "tb",    "ms",   "ns",      "us",     "ghz",    "mhz",
    "khz",     "hz",         "fps",     "db",    "px",    "rem",  "em",      "people", "words",  "lines",
    "items",   "requests",   "records", "users", "files", "rows", "columns",
};

constexpr std::array<std::string_view, 8> kAmountFollowersExtra = {
    "ports", "years", "dollars", "hundred", "thousand", "million", "billion", "trillion",
};
constexpr std::array<std::string_view, 8> kNonTimeLeads = {"in",  "since", "year", "port",
                                                           "rfc", "iso",   "over", "under"};
constexpr std::array<std::string_view, 7> kClockAnchors = {"hours", "local", "utc", "gmt", "est", "pst", "cet"};

constexpr std::array<std::string_view, 33> kSymbolMetaNouns = {
    "badge",    "badges",    "button",     "buttons", "char",    "character", "characters", "chars",     "command",
    "commands", "delimiter", "delimiters", "glyph",   "glyphs",  "icon",      "icons",      "key",       "keys",
    "literal",  "literals",  "mark",       "marks",   "menu",    "menus",     "operator",   "operators", "pill",
    "pills",    "prefix",    "prefixes",   "prompt",  "prompts", "separator",
};
constexpr std::array<std::string_view, 15> kSymbolMetaNounsExtra = {
    "separators", "shortcut", "shortcuts", "sign",   "signs", "stroke", "strokes", "suffix",
    "suffixes",   "symbol",   "symbols",   "syntax", "token", "tokens", "word",
};

constexpr std::array<std::string_view, 24> kSlashProseModifiers = {
    "a",       "an",      "bare", "broken", "double",   "duplicate",  "extra", "leading",
    "literal", "missing", "my",   "our",    "random",   "single",     "stray", "that",
    "the",     "these",   "this", "those",  "trailing", "unexpected", "weird", "your",
};

constexpr std::array<std::string_view, 76> kProseCamelBlocklist = {
    "a",       "already", "also",  "although", "am",    "an",    "and",  "are",   "at",     "be",    "because",
    "been",    "being",   "but",   "can",      "could", "did",   "do",   "does",  "even",   "had",   "have",
    "he",      "her",     "him",   "his",      "how",   "i",     "its",  "just",  "may",    "me",    "might",
    "must",    "my",      "no",    "nor",      "not",   "only",  "or",   "our",   "really", "shall", "she",
    "should",  "so",      "still", "that",     "the",   "their", "them", "these", "they",   "this",  "those",
    "though",  "unless",  "until", "us",       "very",  "was",   "we",   "were",  "what",   "when",  "where",
    "whether", "which",   "while", "who",      "whom",  "whose", "why",  "will",  "would",  "yet",
};
constexpr std::array<std::string_view, 2> kProseCamelBlocklistExtra = {"you", "your"};

constexpr std::array<std::string_view, 27> kExplicitCamelHeadBlocklist = {
    "a",   "an",   "and",  "are",    "because", "but",   "could", "for",    "if",
    "in",  "of",   "or",   "should", "that",    "the",   "this",  "versus", "vs",
    "was", "were", "when", "where",  "which",   "while", "will",  "with",   "without",
};

constexpr std::array<std::string_view, 11> kReactHookStems = {
    "callback", "context", "effect", "id", "memo", "reducer", "ref", "state", "transition", "sync", "imperative",
};

template <std::size_t N> bool contains(const std::array<std::string_view, N>& arr, std::string_view v) noexcept {
    return std::ranges::find(arr, v) != arr.end();
}

template <std::size_t N, typename T>
std::optional<T> lookup(const std::array<std::pair<std::string_view, T>, N>& arr, std::string_view key) noexcept {
    for (const auto& [k, v] : arr) {
        if (k == key) {
            return v;
        }
    }
    return std::nullopt;
}

std::optional<std::string_view> lookupUnit(std::string_view key) noexcept {
    if (auto u = lookup(kUnits, key)) {
        return u;
    }
    return lookup(kUnitsExtra, key);
}

std::optional<std::uint64_t> lookupOnes(std::string_view w) noexcept {
    return lookup(kOnes, w);
}

std::optional<std::uint64_t> digitWord(std::string_view w) noexcept {
    auto v = lookupOnes(w);
    if (v.has_value() && *v < 10) {
        return v;
    }
    return std::nullopt;
}

std::optional<std::string_view> lookupSymbol(std::string_view w) noexcept {
    return lookup(kSymbols, w);
}

bool isAllDigits(std::string_view s) noexcept {
    return !s.empty() && std::ranges::all_of(s, [](char c) { return c >= '0' && c <= '9'; });
}

bool isSingleDigit(std::string_view s) noexcept {
    return s.size() == 1 && s[0] >= '0' && s[0] <= '9';
}

bool isIntegerStr(std::string_view s) noexcept {
    if (isAllDigits(s)) {
        return true;
    }
    if (s.find(',') == std::string_view::npos) {
        return false;
    }
    std::size_t pos = 0;
    std::size_t firstLen = 0;
    while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') {
        ++pos;
        ++firstLen;
    }
    if (firstLen < 1 || firstLen > 3 || pos >= s.size() || s[pos] != ',') {
        return false;
    }
    while (pos < s.size()) {
        if (s[pos] != ',' || pos + 4 > s.size()) {
            return false;
        }
        ++pos;
        for (int i = 0; i < 3; ++i) {
            if (s[pos] < '0' || s[pos] > '9') {
                return false;
            }
            ++pos;
        }
    }
    return true;
}

bool isDecimalStr(std::string_view s) noexcept {
    const std::size_t dot = s.find('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 >= s.size()) {
        return false;
    }
    return isIntegerStr(s.substr(0, dot)) && isAllDigits(s.substr(dot + 1));
}

bool isCodeMarkChar(char c) noexcept {
    return c == '_' || c == '/' || c == '-' || c == '.' || c == ':' || c == '@' || c == '#' || c == '=' || c == '~' ||
           c == '+';
}

bool hasCodeMark(std::string_view s) noexcept {
    return std::ranges::any_of(s, isCodeMarkChar);
}

bool isIdentifier(std::string_view s) noexcept {
    if (s.empty() || s[0] < 'a' || s[0] > 'z') {
        return false;
    }
    return std::ranges::all_of(s, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); });
}

bool isOpenQuoteOrBracket(char32_t cp) noexcept {
    return cp == '"' || cp == '\'' || cp == '(' || cp == '[' || cp == '{' || cp == 0x201C || cp == 0x2018 || cp == '`';
}

bool isClosePunct(char32_t cp) noexcept {
    return cp == ',' || cp == '.' || cp == '?' || cp == '!' || cp == ';' || cp == ':' || cp == ')' || cp == ']' ||
           cp == '}' || cp == '"' || cp == '\'' || cp == 0x201D || cp == 0x2019;
}

bool isTrimEndPunct(char32_t cp) noexcept {
    return cp == ',' || cp == '.' || cp == '?' || cp == '!' || cp == ';' || cp == ':';
}

std::string_view stripLeadingMatching(std::string_view s, auto&& pred) noexcept {
    std::size_t pos = 0;
    while (pos < s.size()) {
        const std::size_t cur = pos;
        const char32_t cp = decodeUtf8(s, pos);
        if (!pred(cp)) {
            return s.substr(cur);
        }
    }
    return {};
}

std::string_view stripTrailingMatching(std::string_view s, auto&& pred) noexcept {
    while (!s.empty()) {
        std::size_t start = s.size() - 1;
        while (start > 0 && (static_cast<unsigned char>(s[start]) & 0xC0) == 0x80) {
            --start;
        }
        std::size_t tmp = start;
        const char32_t cp = decodeUtf8(s, tmp);
        if (pred(cp)) {
            s = s.substr(0, start);
        } else {
            break;
        }
    }
    return s;
}

bool isWrittenNumber(std::string_view s) noexcept {
    if (s.empty()) {
        return false;
    }
    if (s[0] == '$') {
        s.remove_prefix(1);
    } else if (s.starts_with("\xE2\x82\xAC")) {
        s.remove_prefix(3);
    } else if (s.starts_with("\xC2\xA3")) {
        s.remove_prefix(2);
    }
    if (s.empty() || s[0] < '0' || s[0] > '9') {
        return false;
    }
    // Clock form HH:MM(am|pm)?
    if (const std::size_t colon = s.find(':'); colon != std::string_view::npos) {
        if (colon < 1 || colon > 2 || !isAllDigits(s.substr(0, colon))) {
            return false;
        }
        std::string_view rest = s.substr(colon + 1);
        if (rest.size() == 4 && (rest.ends_with("am") || rest.ends_with("pm"))) {
            rest.remove_suffix(2);
        }
        return rest.size() == 2 && isAllDigits(rest);
    }
    if (s.ends_with('%') || s.ends_with('k')) {
        s.remove_suffix(1);
    } else if (s.ends_with("st") || s.ends_with("nd") || s.ends_with("rd") || s.ends_with("th")) {
        s.remove_suffix(2);
    }
    return isIntegerStr(s) || isDecimalStr(s);
}

std::string u128ToString(std::uint64_t v) {
    return std::to_string(v);
}

std::string groupedNumber(std::uint64_t v) {
    const std::string digits = std::to_string(v);
    std::string out;
    out.reserve(digits.size() + digits.size() / 3);
    for (std::size_t i = 0; i < digits.size(); ++i) {
        if (i > 0 && (digits.size() - i) % 3 == 0) {
            out.push_back(',');
        }
        out.push_back(digits[i]);
    }
    return out;
}

std::optional<std::uint64_t> parseDigits(std::string_view s) noexcept {
    std::uint64_t value = 0;
    constexpr std::uint64_t kMax = std::numeric_limits<std::uint64_t>::max();
    bool any = false;
    for (char c : s) {
        if (c == ',') {
            continue;
        }
        if (c < '0' || c > '9') {
            return std::nullopt;
        }
        const auto d = static_cast<std::uint64_t>(c - '0');
        if (value > (kMax - d) / 10) {
            return std::nullopt;
        }
        value = value * 10 + d;
        any = true;
    }
    return any ? std::optional<std::uint64_t>(value) : std::nullopt;
}

bool isDigitString(std::span<const std::string> words) noexcept {
    if (words.size() < 2) {
        return false;
    }
    return std::ranges::all_of(words, [](const std::string& w) { return isDigitWord(w) || isSingleDigit(w); });
}

std::string formatDigitString(std::span<const std::string> words) {
    std::string out;
    for (const auto& w : words) {
        if (auto d = digitWord(w)) {
            out.push_back(static_cast<char>('0' + static_cast<unsigned>(*d)));
        } else {
            out.append(w);
        }
    }
    return out;
}

enum class LastKind : std::uint8_t { None, One, Teen, Ten, Hundred, Scale, Num };

std::optional<std::uint64_t> intWords(std::span<const std::string> words) noexcept {
    if (words.empty()) {
        return std::nullopt;
    }
    if (words.size() == 1 && isIntegerStr(words[0])) {
        return parseDigits(words[0]);
    }
    if (isDigitString(words)) {
        return std::nullopt;
    }
    constexpr std::uint64_t kMax = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t total = 0;
    std::uint64_t current = 0;
    LastKind last = LastKind::None;
    bool any = false;
    for (const std::string& word : words) {
        if (word == "and") {
            if (!any || (last != LastKind::Hundred && last != LastKind::Scale)) {
                return std::nullopt;
            }
            continue;
        }
        if (isAllDigits(word)) {
            if (last != LastKind::None) {
                return std::nullopt;
            }
            auto parsed = parseDigits(word);
            if (!parsed) {
                return std::nullopt;
            }
            current = *parsed;
            last = LastKind::Num;
        } else if (auto v = lookupOnes(word)) {
            if (word == "oh" || last == LastKind::One || last == LastKind::Teen || last == LastKind::Num) {
                return std::nullopt;
            }
            if (last == LastKind::Ten && *v >= 10) {
                return std::nullopt;
            }
            if (current > kMax - *v) {
                return std::nullopt;
            }
            current += *v;
            last = (*v >= 10) ? LastKind::Teen : LastKind::One;
        } else if (auto tv = lookup(kTens, word)) {
            if (last == LastKind::One || last == LastKind::Teen || last == LastKind::Ten || last == LastKind::Num) {
                return std::nullopt;
            }
            if (current > kMax - *tv) {
                return std::nullopt;
            }
            current += *tv;
            last = LastKind::Ten;
        } else if (word == "hundred") {
            if (last == LastKind::Hundred) {
                return std::nullopt;
            }
            if (current == 0) {
                current = 100;
            } else if (current < 100) {
                current *= 100;
            } else {
                return std::nullopt;
            }
            last = LastKind::Hundred;
        } else if (auto sv = lookup(kScales, word)) {
            if (last == LastKind::Scale) {
                return std::nullopt;
            }
            const std::uint64_t mult = (current == 0) ? 1 : current;
            if (mult > kMax / *sv) {
                return std::nullopt;
            }
            const std::uint64_t add = mult * *sv;
            if (total > kMax - add) {
                return std::nullopt;
            }
            total += add;
            current = 0;
            last = LastKind::Scale;
        } else {
            return std::nullopt;
        }
        any = true;
    }
    if (!any || total > kMax - current) {
        return std::nullopt;
    }
    return total + current;
}

struct ParsedNumber {
    std::optional<std::uint64_t> whole;
    std::string written;
};

std::optional<ParsedNumber> numberValue(std::span<const std::string> words) {
    if (words.empty()) {
        return std::nullopt;
    }
    if (words.size() == 1 && isDecimalStr(words[0])) {
        std::string w = words[0];
        std::erase(w, ',');
        return ParsedNumber {.whole = std::nullopt, .written = std::move(w)};
    }
    auto pointIt = std::ranges::find(words, "point");
    if (pointIt != words.end()) {
        const auto pointIdx = static_cast<std::size_t>(pointIt - words.begin());
        const auto left = words.subspan(0, pointIdx);
        const auto right = words.subspan(pointIdx + 1);
        if (right.empty()) {
            return std::nullopt;
        }
        std::uint64_t leftVal = 0;
        if (!left.empty()) {
            auto lv = intWords(left);
            if (!lv) {
                return std::nullopt;
            }
            leftVal = *lv;
        }
        std::string frac;
        for (const auto& rw : right) {
            if (auto d = digitWord(rw)) {
                frac.push_back(static_cast<char>('0' + static_cast<unsigned>(*d)));
            } else if (isAllDigits(rw)) {
                frac.append(rw);
            } else {
                return std::nullopt;
            }
        }
        return ParsedNumber {.whole = std::nullopt, .written = u128ToString(leftVal) + "." + frac};
    }
    auto iv = intWords(words);
    if (!iv) {
        return std::nullopt;
    }
    return ParsedNumber {.whole = iv, .written = u128ToString(*iv)};
}

std::string formatAmount(std::string_view symbol, const ParsedNumber& p) {
    if (p.whole.has_value() && *p.whole >= 1000) {
        return std::string(symbol) + groupedNumber(*p.whole);
    }
    return std::string(symbol) + p.written;
}

std::vector<std::string> normTokens(const std::vector<std::string_view>& tokens) {
    std::vector<std::string> out;
    out.reserve(tokens.size());
    for (auto t : tokens) {
        std::string n = norm(t);
        if (!n.empty()) {
            out.push_back(std::move(n));
        }
    }
    return out;
}

bool endsSentenceWord(std::string_view word) noexcept {
    const auto trimmed = stripTrailingMatching(word, [](char32_t cp) {
        return cp == '"' || cp == '\'' || cp == '(' || cp == ')' || cp == '[' || cp == ']' || cp == '}' ||
               cp == 0x201D || cp == 0x2019;
    });
    return trimmed.ends_with('.') || trimmed.ends_with('?') || trimmed.ends_with('!');
}

std::optional<std::string> parseTimeSpan(const std::vector<std::string>& words, bool timeLead, bool timeFollower) {
    if (words.size() < 2) {
        return std::nullopt;
    }
    std::vector<std::string> core = words;
    std::string ampm;
    const std::string& last = core.back();
    if (last == "am" || last == "pm" || last == "a.m" || last == "p.m") {
        ampm = last;
        std::erase(ampm, '.');
        core.pop_back();
    } else if (core.size() >= 3) {
        const auto& a = core[core.size() - 2];
        const auto& b = core[core.size() - 1];
        if ((a == "a" || a == "p") && b == "m") {
            ampm = a + b;
            core.pop_back();
            core.pop_back();
        }
    }
    if (core.empty()) {
        return std::nullopt;
    }
    const bool clockAnchor = contains(kClockAnchors, core.back());
    std::string preservedAnchor;
    if (clockAnchor) {
        if (core.back() != "hours") {
            preservedAnchor = core.back();
        }
        core.pop_back();
    }
    auto withSuffix = [&](std::string t) {
        if (!ampm.empty()) {
            t += " " + ampm;
        }
        if (!preservedAnchor.empty()) {
            t += " " + preservedAnchor;
        }
        return t;
    };
    auto parseHour12 = [](const std::string& w) -> std::optional<std::uint64_t> {
        std::array<std::string, 1> arr = {w};
        auto h = intWords(arr);
        if (h.has_value() && *h >= 1 && *h <= 12) {
            return h;
        }
        return std::nullopt;
    };
    if (core.size() == 2 && core[1] == "o'clock") {
        if (auto h = parseHour12(core[0])) {
            return withSuffix(u128ToString(*h) + ":00");
        }
        return std::nullopt;
    }
    if (!ampm.empty() && core.size() == 1) {
        if (auto h = parseHour12(core[0])) {
            return u128ToString(*h) + " " + ampm;
        }
        return std::nullopt;
    }
    if (core.size() >= 2) {
        const bool explicitAnchor = !ampm.empty() || clockAnchor || timeFollower;
        if (!explicitAnchor && !timeLead) {
            return std::nullopt;
        }
        std::size_t split = 1;
        if (core.size() >= 3 && core[0] == "twenty" && (core[1] == "one" || core[1] == "two" || core[1] == "three")) {
            split = 2;
        }
        std::optional<std::uint64_t> hh;
        if (ampm.empty()) {
            hh = intWords(std::span<const std::string>(core.data(), split));
            if (!hh.has_value() || *hh > 23) {
                return std::nullopt;
            }
        } else {
            hh = parseHour12(core[0]);
            if (!hh.has_value()) {
                return std::nullopt;
            }
        }
        if (!explicitAnchor && (*hh == 19 || *hh == 20)) {
            return std::nullopt;
        }
        const std::span<const std::string> rest(core.data() + split, core.size() - split);
        if (rest.empty()) {
            return std::nullopt;
        }
        if (rest[0] == "oh" && rest.size() == 2) {
            if (ampm.empty()) {
                return std::nullopt;
            }
            auto mm = intWords(rest.subspan(1));
            if (!mm.has_value() || *mm < 1 || *mm > 9) {
                return std::nullopt;
            }
            return u128ToString(*hh) + ":0" + u128ToString(*mm) + " " + ampm;
        }
        const bool explicitMin = (rest.size() == 1 && rest[0].size() == 2 && isAllDigits(rest[0]));
        auto mm = intWords(rest);
        if (!mm.has_value() || *mm > 59 || (!explicitMin && *mm < 10)) {
            return std::nullopt;
        }
        const std::string mmStr = (*mm < 10) ? ("0" + u128ToString(*mm)) : u128ToString(*mm);
        return withSuffix(u128ToString(*hh) + ":" + mmStr);
    }
    return std::nullopt;
}

std::string symbolJoin(const std::vector<std::string>& norms) {
    std::string out;
    for (std::size_t i = 0; i < norms.size();) {
        const auto& w = norms[i];
        if (w == "forward" && i + 1 < norms.size() && norms[i + 1] == "slash") {
            out.push_back('/');
            i += 2;
            continue;
        }
        if (w == "colon" && i + 1 < norms.size() && norms[i + 1] == "colon") {
            out.append("::");
            i += 2;
            continue;
        }
        if (auto sym = lookupSymbol(w)) {
            out.append(*sym);
        } else {
            out.append(w);
        }
        ++i;
    }
    return out;
}

bool hasHostTld(std::string_view host) noexcept {
    const std::size_t dot = host.rfind('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 2 >= host.size()) {
        return false;
    }
    const char prev = host[dot - 1];
    if (!((prev >= 'a' && prev <= 'z') || (prev >= '0' && prev <= '9'))) {
        return false;
    }
    const std::string_view tld = host.substr(dot + 1);
    return tld.size() >= 2 && std::ranges::all_of(tld, [](char c) { return c >= 'a' && c <= 'z'; }) &&
           contains(kWebTlds, tld);
}

bool isAmountToken(std::string_view word) {
    const std::string n = norm(word);
    return isAmountWord(n) || contains(kAmountFollowers, n) || contains(kAmountFollowersExtra, n);
}

bool isTimeAnchor(std::string_view next, std::string_view following) {
    const std::string n = norm(next);
    if (contains(kClockAnchors, n)) {
        return true;
    }
    return (n == "your" || n == "my" || n == "our") && norm(following) == "time";
}

bool hasTimeContext(std::string_view before, std::string_view lead, std::string_view next, std::string_view following) {
    const std::string l = norm(lead);
    const std::string b = norm(before);
    return !contains(kNonTimeLeads, l) && !contains(kNonTimeLeads, b) && !contains(kAmountLeads, b) &&
           !isAmountToken(next) && (contains(kTimeLeads, l) || isTimeAnchor(next, following));
}

std::optional<std::string> tryClockDot(std::string_view beforeLead, std::string_view lead, std::string_view word,
                                       std::string_view next) {
    std::size_t p = 0;
    while (p < word.size() && (word[p] == '(' || word[p] == '"' || word[p] == '\'' || word[p] == '[')) {
        ++p;
    }
    const std::string_view leadP = word.substr(0, p);
    std::string_view rest = word.substr(p);
    std::size_t end = rest.size();
    while (end > 0) {
        const char c = rest[end - 1];
        if (c == ',' || c == '.' || c == '?' || c == '!' || c == ';' || c == ':' || c == ')' || c == '"' || c == '\'' ||
            c == ']') {
            --end;
        } else {
            break;
        }
    }
    const std::string_view trail = rest.substr(end);
    rest = rest.substr(0, end);
    const std::size_t dot = rest.find('.');
    if (dot == std::string_view::npos || dot < 1 || dot > 2 || !isAllDigits(rest.substr(0, dot))) {
        return std::nullopt;
    }
    const unsigned hour = std::stoul(std::string(rest.substr(0, dot)));
    if (hour < 1 || hour > 23) {
        return std::nullopt;
    }
    std::string_view afterDot = rest.substr(dot + 1);
    std::string_view meridiem;
    if (afterDot.size() == 4) {
        const std::string suf = toLowerUtf8(afterDot.substr(2));
        if (suf == "am" || suf == "pm") {
            meridiem = afterDot.substr(2);
            afterDot = afterDot.substr(0, 2);
        }
    }
    if (afterDot.size() != 2 || !isAllDigits(afterDot)) {
        return std::nullopt;
    }
    const unsigned minute = std::stoul(std::string(afterDot));
    if (minute > 59) {
        return std::nullopt;
    }
    const std::string follows = trail.empty() ? norm(next) : std::string();
    if (isAmountWord(follows) || contains(kAmountFollowers, follows) || contains(kAmountFollowersExtra, follows)) {
        return std::nullopt;
    }
    const bool timed =
        !meridiem.empty() || contains(kMeridiems, follows) || follows == "o'clock" || contains(kClockAnchors, follows);
    const std::string leadNorm = norm(lead);
    const bool strongLead = (leadNorm == "at" || leadNorm == "by" || leadNorm == "around");
    if (!timed && (!strongLead || contains(kAmountLeads, norm(beforeLead)))) {
        return std::nullopt;
    }
    return std::string(leadP) + std::string(rest.substr(0, dot)) + ":" + std::string(afterDot) + std::string(meridiem) +
           std::string(trail);
}

std::optional<std::string> tryMilitaryTime(std::string_view word, bool anchored) {
    const std::string_view core = stripTrailingMatching(word, isTrimEndPunct);
    if (core.size() != 4 || !isAllDigits(core)) {
        return std::nullopt;
    }
    const unsigned hour = std::stoul(std::string(core.substr(0, 2)));
    const unsigned minute = std::stoul(std::string(core.substr(2, 2)));
    if (hour <= 23 && minute <= 59 && (anchored || (hour != 19 && hour != 20))) {
        return std::string(core.substr(0, 2)) + ":" + std::string(core.substr(2, 2)) +
               std::string(word.substr(core.size()));
    }
    return std::nullopt;
}

bool isPlainAlnumAscii(std::string_view s) noexcept {
    return !s.empty() && std::ranges::all_of(s, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    });
}

bool isTitleName(std::string_view word, std::size_t minChars) noexcept {
    if (word.size() < minChars || word[0] < 'A' || word[0] > 'Z') {
        return false;
    }
    for (std::size_t i = 1; i < word.size(); ++i) {
        if (word[i] < 'a' || word[i] > 'z') {
            return false;
        }
    }
    return true;
}

std::size_t editDistance(std::string_view a, std::string_view b) {
    std::vector<std::size_t> prev(b.size() + 1);
    std::vector<std::size_t> curr(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) {
        prev[j] = j;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        curr[0] = i + 1;
        for (std::size_t j = 0; j < b.size(); ++j) {
            const std::size_t cost = (a[i] == b[j]) ? 0 : 1;
            curr[j + 1] = std::min({prev[j + 1] + 1, curr[j] + 1, prev[j] + cost});
        }
        std::swap(prev, curr);
    }
    return prev[b.size()];
}

std::string matchCase(std::string_view templ, std::string_view lowerVal) {
    if (!templ.empty() && std::ranges::all_of(templ, [](char c) { return c >= 'A' && c <= 'Z'; })) {
        return toUpperUtf8(lowerVal);
    }
    if (!templ.empty() && templ[0] >= 'A' && templ[0] <= 'Z' &&
        std::ranges::all_of(templ.substr(1), [](char c) { return c >= 'a' && c <= 'z'; })) {
        return capFirstScalar(lowerVal);
    }
    return std::string(lowerVal);
}

bool hasInternalUpper(std::string_view raw) {
    const std::string_view core =
        stripTrailingMatching(stripLeadingMatching(raw, isOpenQuoteOrBracket), isTrimEndPunct);
    std::size_t pos = 0;
    if (pos >= core.size()) {
        return false;
    }
    char32_t prev = decodeUtf8(core, pos);
    while (pos < core.size()) {
        const char32_t cur = decodeUtf8(core, pos);
        if (isUnicodeLower(prev) && isUnicodeUpper(cur)) {
            return true;
        }
        prev = cur;
    }
    return false;
}

bool isSymbolMetaNoun(std::string_view w) noexcept {
    return contains(kSymbolMetaNouns, w) || contains(kSymbolMetaNounsExtra, w);
}

bool isProseCamelBlocked(std::string_view w) noexcept {
    return contains(kProseCamelBlocklist, w) || contains(kProseCamelBlocklistExtra, w);
}

bool isLocalChar(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
}

} // namespace

std::string norm(std::string_view token) {
    const auto trimmedLead = stripLeadingMatching(token, isOpenQuoteOrBracket);
    const auto trimmedClose = stripTrailingMatching(trimmedLead, isOpenQuoteOrBracket);
    const auto trimmedEnd = stripTrailingMatching(trimmedClose, isTrimEndPunct);
    return toLowerUtf8(trimmedEnd);
}

bool isDigitWord(std::string_view word) noexcept {
    return digitWord(word).has_value();
}

bool isAmountWord(std::string_view word) noexcept {
    return lookupUnit(word).has_value() || lookup(kCurrencies, word).has_value();
}

bool isTimeLead(std::string_view prev) {
    if (prev.empty() || endsSentenceWord(prev)) {
        return false;
    }
    const auto stripped = stripTrailingMatching(prev, [](char32_t cp) {
        return cp == '"' || cp == '\'' || cp == '(' || cp == ')' || cp == '[' || cp == ']' || cp == '}' ||
               cp == 0x201D || cp == 0x2019;
    });
    if (stripped.ends_with(',') || stripped.ends_with(';') || stripped.ends_with(':')) {
        return false;
    }
    return contains(kTimeLeads, norm(prev));
}

bool isTimeFollower(std::string_view next) {
    const std::string w = norm(next);
    return contains(kMeridiems, w) || w == "o'clock" || contains(kClockAnchors, w);
}

std::optional<std::string> formatNumber(const std::vector<std::string_view>& tokens,
                                        std::optional<std::string_view> prev, std::optional<std::string_view> next) {
    const auto norms = normTokens(tokens);
    const std::size_t count = norms.size();
    if (count == 0) {
        return std::nullopt;
    }
    if (next.has_value()) {
        const std::string n = norm(*next);
        if (n == "hundred" || n == "thousand" || n == "million" || n == "billion" || n == "trillion") {
            return std::nullopt;
        }
    }
    if (count == 1 && isWrittenNumber(norms[0])) {
        return std::string(tokens[0]);
    }
    if (count >= 4 && (norms.back() == "cent" || norms.back() == "cents")) {
        for (std::size_t at = 1; at < count - 1; ++at) {
            if (auto sym = lookup(kCurrencies, norms[at])) {
                std::size_t cStart = at + 1;
                if (cStart < count - 1 && norms[cStart] == "and") {
                    ++cStart;
                }
                const auto whole = intWords(std::span<const std::string>(norms.data(), at));
                const auto cents = intWords(std::span<const std::string>(norms.data() + cStart, count - 1 - cStart));
                if (whole && cents && *cents < 100) {
                    const std::string wStr = (*whole >= 1000) ? groupedNumber(*whole) : u128ToString(*whole);
                    const std::string cStr = (*cents < 10) ? ("0" + u128ToString(*cents)) : u128ToString(*cents);
                    std::string out(*sym);
                    out.append(wStr);
                    out.push_back('.');
                    out.append(cStr);
                    return out;
                }
                break;
            }
        }
    }
    if (count >= 2) {
        if (auto sym = lookup(kCurrencies, norms.back())) {
            if (auto p = numberValue(std::span<const std::string>(norms.data(), count - 1))) {
                return formatAmount(*sym, *p);
            }
        }
        if (norms.back() == "percent" || norms.back() == "percentage") {
            if (auto p = numberValue(std::span<const std::string>(norms.data(), count - 1))) {
                return p->written + "%";
            }
        }
    }
    const bool timeLead = prev.has_value() && isTimeLead(*prev);
    const bool timeFollower = next.has_value() && isTimeFollower(*next);
    if (auto t = parseTimeSpan(norms, timeLead, timeFollower)) {
        return t;
    }
    for (const auto& ord : kOrdinals) {
        if (ord.word == norms.back()) {
            if (count == 1) {
                if (next.has_value()) {
                    const std::string n = norm(*next);
                    if (n == "one" || n == "ones") {
                        return std::nullopt;
                    }
                }
                if (norms[0] == "second" && prev.has_value()) {
                    const std::string p = norm(*prev);
                    if (p == "a" || p == "another" || p == "each" || p == "every" || p == "one" || p == "per" ||
                        p == "split") {
                        return std::nullopt;
                    }
                }
                return u128ToString(ord.value) + std::string(ord.suffix);
            }
            if (auto prefix = intWords(std::span<const std::string>(norms.data(), count - 1))) {
                const bool validCompound =
                    *prefix > 0 && (ord.value >= 10 ? (*prefix % 100 == 0) : (*prefix % 10 == 0));
                if (!validCompound) {
                    return std::nullopt;
                }
                return u128ToString(*prefix + ord.value) + std::string(ord.suffix);
            }
        }
    }
    if (count >= 2 && (norms.back() == "k" || norms.back() == "grand")) {
        if (auto v = intWords(std::span<const std::string>(norms.data(), count - 1))) {
            return u128ToString(*v) + "k";
        }
    }
    if (isDigitString(norms)) {
        return formatDigitString(norms);
    }
    if (count >= 3 && norms[count - 2] == "oh") {
        std::optional<std::uint64_t> digit = digitWord(norms.back());
        if (!digit && isSingleDigit(norms.back())) {
            digit = static_cast<std::uint64_t>(norms.back()[0] - '0');
        }
        auto prefix = intWords(std::span<const std::string>(norms.data(), count - 2));
        if (prefix && digit && *prefix >= 10 && *prefix <= 99) {
            return u128ToString(*prefix) + "0" + u128ToString(*digit);
        }
    }
    if (auto p = numberValue(norms)) {
        return p->written;
    }
    return std::nullopt;
}

std::optional<std::string> formatUnit(const std::vector<std::string_view>& tokens) {
    const auto norms = normTokens(tokens);
    const std::size_t count = norms.size();
    if (count < 2) {
        return std::nullopt;
    }
    if (count >= 3 && (norms[count - 2] == "degree" || norms[count - 2] == "degrees") &&
        (norms.back() == "fahrenheit" || norms.back() == "celsius")) {
        if (auto p = numberValue(std::span<const std::string>(norms.data(), count - 2))) {
            return p->written + (norms.back() == "fahrenheit" ? " \xC2\xB0"
                                                                "F"
                                                              : " \xC2\xB0"
                                                                "C");
        }
    }
    auto written = lookupUnit(norms.back());
    if (!written) {
        return std::nullopt;
    }
    auto p = numberValue(std::span<const std::string>(norms.data(), count - 1));
    if (!p) {
        return std::nullopt;
    }
    if ((norms.back() == "second" || norms.back() == "minute" || norms.back() == "hour" ||
         norms.back() == "milligram") &&
        p->whole.has_value() && *p->whole != 1) {
        return std::nullopt;
    }
    return p->written + " " + std::string(*written);
}

std::optional<std::string> formatEmail(const std::vector<std::string_view>& tokens) {
    const auto norms = normTokens(tokens);
    if (norms.empty()) {
        return std::nullopt;
    }
    auto atIt = std::ranges::find(norms, "at");
    std::string concat;
    for (const auto& n : norms) {
        concat.append(n);
    }
    if (atIt == norms.end() && concat.find('@') == std::string::npos) {
        return std::nullopt;
    }
    if (atIt != norms.end()) {
        const auto atIdx = static_cast<std::size_t>(atIt - norms.begin());
        if (atIdx == 0) {
            return std::nullopt;
        }
        for (std::size_t i = 0; i + 1 < atIdx; ++i) {
            if (!lookupSymbol(norms[i]) && !lookupSymbol(norms[i + 1])) {
                return std::nullopt;
            }
        }
    }
    std::string joined = symbolJoin(norms);
    if (std::ranges::count(joined, '@') != 1) {
        return std::nullopt;
    }
    const std::size_t atPos = joined.find('@');
    const std::string_view local(joined.data(), atPos);
    const std::string_view domain(joined.data() + atPos + 1, joined.size() - atPos - 1);
    const std::size_t dotPos = domain.rfind('.');
    if (local.empty() || dotPos == std::string_view::npos) {
        return std::nullopt;
    }
    const std::string_view tld = domain.substr(dotPos + 1);
    if (tld.size() < 2 || !std::ranges::all_of(tld, [](char c) { return c >= 'a' && c <= 'z'; })) {
        return std::nullopt;
    }
    return joined;
}

std::optional<std::string> formatUrl(const std::vector<std::string_view>& tokens) {
    if (tokens.size() == 1 && tokens[0].find("://") != std::string_view::npos) {
        return std::string(tokens[0]);
    }
    std::vector<std::pair<std::string_view, std::string>> pairs;
    std::vector<std::string> norms;
    pairs.reserve(tokens.size());
    norms.reserve(tokens.size());
    for (auto t : tokens) {
        const auto core = stripTrailingMatching(stripLeadingMatching(t, isOpenQuoteOrBracket), isTrimEndPunct);
        std::string n = norm(t);
        if (!n.empty()) {
            pairs.emplace_back(core, n);
            norms.push_back(std::move(n));
        }
    }
    if (pairs.empty()) {
        return std::nullopt;
    }

    std::string joined;
    bool inPathOrQuery = false;
    int schemeSlashesRemaining = 0;
    auto appendSlash = [&]() {
        if (schemeSlashesRemaining > 0) {
            --schemeSlashesRemaining;
        } else {
            inPathOrQuery = true;
        }
        joined.push_back('/');
    };
    for (std::size_t i = 0; i < pairs.size();) {
        const auto& [orig, w] = pairs[i];
        if (w == "forward" && i + 1 < pairs.size() && pairs[i + 1].second == "slash") {
            appendSlash();
            i += 2;
            continue;
        }
        if (w == "colon" && i + 1 < pairs.size() && pairs[i + 1].second == "colon") {
            joined.append("::");
            schemeSlashesRemaining = 0;
            i += 2;
            continue;
        }
        if (auto sym = lookupSymbol(w)) {
            if (*sym == ":" && (joined == "http" || joined == "https")) {
                schemeSlashesRemaining = 2;
                joined.push_back(':');
            } else if (*sym == "/") {
                appendSlash();
            } else if (*sym == "?" || *sym == "#") {
                schemeSlashesRemaining = 0;
                inPathOrQuery = true;
                joined.append(*sym);
            } else {
                schemeSlashesRemaining = 0;
                joined.append(*sym);
            }
        } else {
            schemeSlashesRemaining = 0;
            joined.append(inPathOrQuery ? orig : std::string_view(w));
        }
        ++i;
    }

    const bool scheme = joined.starts_with("http://") || joined.starts_with("https://") || joined.starts_with("www.");
    const std::size_t slash = joined.find('/');
    const std::string_view host =
        (slash == std::string::npos) ? std::string_view(joined) : std::string_view(joined).substr(0, slash);
    const bool hasDotWord = std::ranges::find(norms, "dot") != norms.end();
    const bool bare = hasHostTld(host) && (slash != std::string::npos || hasDotWord);
    if (scheme || bare) {
        return joined;
    }
    return std::nullopt;
}

std::optional<std::string> formatCode(const std::vector<std::string_view>& tokens) {
    struct Piece {
        bool isSym = false;
        std::string_view text;
        std::string_view normText;
    };
    std::vector<std::pair<std::string_view, std::string>> pairs;
    for (auto t : tokens) {
        std::string n = norm(t);
        if (!n.empty()) {
            pairs.emplace_back(t, std::move(n));
        }
    }
    if (pairs.empty()) {
        return std::nullopt;
    }

    std::vector<Piece> pieces;
    std::size_t symCount = 0;
    for (std::size_t i = 0; i < pairs.size();) {
        const auto& w = pairs[i].second;
        const auto origCore =
            stripTrailingMatching(stripLeadingMatching(pairs[i].first, isOpenQuoteOrBracket), isTrimEndPunct);
        if (w == "forward" && i + 1 < pairs.size() && pairs[i + 1].second == "slash") {
            pieces.push_back({true, "/", "/"});
            ++symCount;
            i += 2;
            continue;
        }
        if (w == "colon" && i + 1 < pairs.size() && pairs[i + 1].second == "colon") {
            pieces.push_back({true, "::", "::"});
            ++symCount;
            i += 2;
            continue;
        }
        if (w == "double" && i + 1 < pairs.size() &&
            (pairs[i + 1].second == "dash" || pairs[i + 1].second == "hyphen")) {
            pieces.push_back({true, "--", "--"});
            ++symCount;
            i += 2;
            continue;
        }
        if (w == "underscore" || w == "slash" || w == "backslash" || w == "colon" || w == "dash" || w == "hyphen" ||
            w == "dot" || w == "equals" || w == "at" || w == "hash" || w == "tilde" || w == "plus") {
            if (auto sym = lookupSymbol(w)) {
                pieces.push_back({true, *sym, *sym});
                ++symCount;
                ++i;
                continue;
            }
        }
        pieces.push_back({false, origCore.empty() ? std::string_view(w) : origCore, w});
        ++i;
    }

    if (symCount > 0) {
        const bool embedded =
            std::ranges::any_of(pieces, [](const Piece& p) { return !p.isSym && hasCodeMark(p.text); });
        if (symCount == 1 && !embedded) {
            if (pieces.back().isSym) {
                return std::nullopt;
            }
            if (pieces.size() == 2 && pieces[0].isSym && isSymbolMetaNoun(pieces[1].normText)) {
                return std::nullopt;
            }
            if (pieces.size() == 3 && !pieces[0].isSym && pieces[1].isSym && !pieces[2].isSym &&
                pieces[1].text != "_" && pieces[1].text != "::") {
                if (isSymbolMetaNoun(pieces[2].normText)) {
                    return std::nullopt;
                }
                if (pieces[1].text == "/" && contains(kSlashProseModifiers, pieces[0].normText)) {
                    return std::nullopt;
                }
                if (pieces[1].text == "." &&
                    (pieces[0].normText == "a" || pieces[0].normText == "an" || pieces[0].normText == "the" ||
                     pieces[0].normText == "these" || pieces[0].normText == "those")) {
                    return std::nullopt;
                }
            }
        }
        std::string joined;
        for (const auto& p : pieces) {
            joined.append(p.text);
        }
        return hasCodeMark(joined) ? std::optional<std::string>(std::move(joined)) : std::nullopt;
    }

    auto hasCasingStyleTail = [](std::span<const std::pair<std::string_view, std::string>> ws) {
        for (std::size_t i = 0; i + 1 < ws.size(); ++i) {
            if (ws[i + 1].second == "case") {
                const auto& prev = ws[i].second;
                if (prev == "camel" || prev == "snake" || prev == "kebab" || prev == "pascal" || prev == "title" ||
                    prev == "upper" || prev == "lower") {
                    return true;
                }
            }
        }
        return false;
    };

    auto lowerCamel = [](std::span<const std::pair<std::string_view, std::string>> ws) {
        std::string out;
        for (std::size_t i = 0; i < ws.size(); ++i) {
            if (hasInternalUpper(ws[i].first)) {
                const auto core =
                    stripTrailingMatching(stripLeadingMatching(ws[i].first, isOpenQuoteOrBracket), isTrimEndPunct);
                out.append(i == 0 ? lowerFirstScalar(core) : capFirstScalar(core));
            } else if (i == 0) {
                out.append(ws[i].second);
            } else {
                out.append(capFirstScalar(ws[i].second));
            }
        }
        return out;
    };

    std::optional<std::span<const std::pair<std::string_view, std::string>>> explicitTail;
    if (pairs.size() >= 2 && pairs[0].second == "camel" && pairs[1].second == "case") {
        explicitTail = std::span(pairs).subspan(2);
    } else if (pairs.size() >= 3 && pairs[0].second == "lower" && pairs[1].second == "camel" &&
               pairs[2].second == "case") {
        explicitTail = std::span(pairs).subspan(3);
    } else if (pairs[0].second == "camelcase") {
        explicitTail = std::span(pairs).subspan(1);
    }
    if (explicitTail.has_value()) {
        const auto rest = *explicitTail;
        if (rest.size() >= 2 && rest.size() <= 6 &&
            std::ranges::all_of(rest, [](const auto& p) { return isIdentifier(p.second); }) &&
            !hasCasingStyleTail(rest) && !contains(kExplicitCamelHeadBlocklist, rest[0].second)) {
            return lowerCamel(rest);
        }
        return std::nullopt;
    }

    if (pairs.size() < 2 || pairs.size() > 6 ||
        !std::ranges::all_of(pairs,
                             [](const auto& p) { return isIdentifier(p.second) && !isProseCamelBlocked(p.second); }) ||
        hasCasingStyleTail(pairs)) {
        return std::nullopt;
    }
    for (std::size_t i = 1; i < pairs.size(); ++i) {
        for (std::size_t j = 0; j < i; ++j) {
            if (pairs[j].second == pairs[i].second) {
                return std::nullopt;
            }
        }
    }
    if (std::ranges::any_of(pairs, [](const auto& p) { return hasInternalUpper(p.first); })) {
        return lowerCamel(pairs);
    }
    const auto& head = pairs[0].second;
    if (head == "use") {
        for (std::size_t i = 1; i < pairs.size(); ++i) {
            if (contains(kReactHookStems, pairs[i].second)) {
                return lowerCamel(pairs);
            }
        }
    } else if ((head == "get" || head == "set") && pairs.size() == 2) {
        const auto& t = pairs[1].second;
        if (t == "attribute" || t == "immediate" || t == "interval" || t == "item" || t == "property" || t == "state" ||
            t == "timeout") {
            return lowerCamel(pairs);
        }
    } else if ((head == "get" || head == "find" || head == "fetch" || head == "load" || head == "select" ||
                head == "query" || head == "delete" || head == "remove" || head == "lookup" || head == "filter" ||
                head == "sort" || head == "group") &&
               pairs.size() >= 4) {
        for (std::size_t i = 2; i + 1 < pairs.size(); ++i) {
            if (pairs[i].second == "by") {
                return lowerCamel(pairs);
            }
        }
    }
    return std::nullopt;
}

std::optional<std::string> formatWithContext(ItnKind kind, const std::vector<std::string_view>& tokens,
                                             std::optional<std::string_view> prev,
                                             std::optional<std::string_view> next) {
    if (tokens.empty()) {
        return std::nullopt;
    }
    std::vector<std::string_view> cores = tokens;
    std::string_view lead;
    const std::string_view firstStripped = stripLeadingMatching(cores[0], [](char32_t cp) {
        return cp == '(' || cp == '[' || cp == '{' || cp == '"' || cp == '\'' || cp == 0x201C || cp == 0x2018 ||
               cp == 0x2014 || cp == 0x2013;
    });
    if (!firstStripped.empty() && firstStripped.size() < cores[0].size()) {
        lead = cores[0].substr(0, cores[0].size() - firstStripped.size());
        cores[0] = firstStripped;
    }
    std::string_view trail;
    const std::string_view last = cores.back();
    const std::string_view lastStripped = stripTrailingMatching(last, isClosePunct);
    if (!lastStripped.empty() && lastStripped.size() < last.size()) {
        trail = last.substr(lastStripped.size());
        cores.back() = lastStripped;
    }
    std::optional<std::string_view> prevInClause;
    if (prev.has_value()) {
        const auto pTrim = stripTrailingMatching(*prev, [](char32_t cp) {
            return cp == '"' || cp == '\'' || cp == 0x201D || cp == 0x2019 || cp == ')' || cp == ']' || cp == '}';
        });
        if (!pTrim.empty() && !isTrimEndPunct(static_cast<char32_t>(pTrim.back()))) {
            prevInClause = prev;
        }
    }
    std::optional<std::string_view> nextInClause;
    if (trail.find_first_of(",.?!;:") == std::string_view::npos) {
        nextInClause = next;
    }
    std::optional<std::string> res;
    switch (kind) {
        case ItnKind::Number:
            res = formatNumber(cores, prevInClause, nextInClause);
            break;
        case ItnKind::Unit:
            res = formatUnit(cores);
            break;
        case ItnKind::Email:
            res = formatEmail(cores);
            break;
        case ItnKind::Url:
            res = formatUrl(cores);
            break;
        case ItnKind::Code:
            res = formatCode(cores);
            break;
    }
    if (!res.has_value()) {
        return std::nullopt;
    }
    return std::string(lead) + *res + std::string(trail);
}

std::string formatClockText(std::string_view text) {
    struct SpanTok {
        std::size_t start = 0;
        std::size_t end = 0;
        std::string_view raw;
    };
    std::vector<SpanTok> raw;
    std::size_t pos = 0;
    while (pos < text.size()) {
        while (pos < text.size()) {
            const std::size_t cur = pos;
            if (!isUnicodeWhitespace(decodeUtf8(text, pos))) {
                pos = cur;
                break;
            }
        }
        if (pos >= text.size()) {
            break;
        }
        const std::size_t start = pos;
        while (pos < text.size()) {
            const std::size_t cur = pos;
            if (isUnicodeWhitespace(decodeUtf8(text, pos))) {
                pos = cur;
                break;
            }
        }
        raw.push_back({start, pos, text.substr(start, pos - start)});
    }
    if (raw.empty()) {
        return std::string(text);
    }

    std::vector<std::string> words;
    words.reserve(raw.size());
    for (const auto& t : raw) {
        words.emplace_back(t.raw);
    }

    for (std::size_t at = 0; at < raw.size(); ++at) {
        std::string_view lead = (at >= 1) ? raw[at - 1].raw : std::string_view {};
        std::string_view beforeLead = (at >= 2) ? raw[at - 2].raw : std::string_view {};
        if (!lead.empty() && endsSentenceWord(lead)) {
            lead = {};
            beforeLead = {};
        }
        const std::string_view next = (at + 1 < raw.size()) ? raw[at + 1].raw : std::string_view {};
        const std::string_view following = (at + 2 < raw.size()) ? raw[at + 2].raw : std::string_view {};
        std::optional<std::string> replacement;
        if (hasTimeContext(beforeLead, lead, next, following)) {
            const bool anchored = isTimeAnchor(next, following);
            const bool unanchoredAllowed = next.empty() || endsSentenceWord(raw[at].raw) ||
                                           raw[at].raw.ends_with(',') || raw[at].raw.ends_with(';') ||
                                           raw[at].raw.ends_with(':') || isTimeFollower(next);
            if (anchored || unanchoredAllowed) {
                replacement = tryMilitaryTime(raw[at].raw, anchored);
            }
        }
        if (!replacement.has_value()) {
            replacement = tryClockDot(beforeLead, lead, raw[at].raw, next);
        }
        if (replacement.has_value()) {
            words[at] = std::move(*replacement);
        }
    }

    for (std::size_t i = 0; i + 3 < raw.size();) {
        const std::string_view conj = raw[i + 1].raw;
        const std::string_view w1 = raw[i].raw;
        const std::string_view w2 = raw[i + 2].raw;
        const std::string_view w3 = raw[i + 3].raw;
        if ((conj == "to" || conj == "until" || conj == "through") && isAllDigits(w1) && w1.size() <= 2 &&
            w2.ends_with(',')) {
            const std::string_view h2s = w2.substr(0, w2.size() - 1);
            const std::string_view minCore = stripTrailingMatching(w3, isTrimEndPunct);
            if (isAllDigits(h2s) && h2s.size() <= 2 && minCore.size() == 2 && isAllDigits(minCore)) {
                const unsigned h1 = std::stoul(std::string(w1));
                const unsigned h2 = std::stoul(std::string(h2s));
                const unsigned mm = std::stoul(std::string(minCore));
                const std::string_view lead = (i >= 1) ? raw[i - 1].raw : std::string_view {};
                const std::string_view before = (i >= 2) ? raw[i - 2].raw : std::string_view {};
                const std::string_view next = (i + 4 < raw.size()) ? raw[i + 4].raw : std::string_view {};
                const std::string_view following = (i + 5 < raw.size()) ? raw[i + 5].raw : std::string_view {};
                if (h1 <= 23 && h2 <= 23 && mm <= 55 && (mm % 5 == 0) && !endsSentenceWord(lead) &&
                    hasTimeContext(before, lead, next, following)) {
                    words[i] = std::string(w1) + ":00";
                    words[i + 2] =
                        std::string(h2s) + ":" + std::string(minCore) + std::string(w3.substr(minCore.size()));
                    words[i + 3].clear();
                    i += 4;
                    continue;
                }
            }
        }
        ++i;
    }

    std::string out;
    std::size_t end = 0;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (!words[i].empty()) {
            out.append(text.substr(end, raw[i].start - end));
            out.append(words[i]);
        }
        end = raw[i].end;
    }
    out.append(text.substr(end));
    return out;
}

std::string normalizeMixedDotEmails(std::string_view text) {
    if (text.find('.') == std::string_view::npos) {
        return std::string(text);
    }
    // Simple non-backtracking scan for "<dotted.local> at <domain>" on a single line.
    std::string out;
    std::size_t i = 0;
    std::size_t lastEmit = 0;
    bool changed = false;

    while (i < text.size()) {
        if (!std::isalpha(static_cast<unsigned char>(text[i]))) {
            ++i;
            continue;
        }
        const bool leftOk =
            (i == 0) || isUnicodeWhitespace(static_cast<char32_t>(static_cast<unsigned char>(text[i - 1]))) ||
            text[i - 1] == '(' || text[i - 1] == '[' || text[i - 1] == '{' || text[i - 1] == '"' || text[i - 1] == '\'';
        if (!leftOk) {
            ++i;
            continue;
        }
        const std::size_t localStart = i;
        std::size_t dots = 0;
        std::size_t p = i;
        while (p < text.size() && isLocalChar(text[p])) {
            ++p;
        }
        while (p < text.size() && text[p] == '.' && p + 1 < text.size() &&
               std::isalpha(static_cast<unsigned char>(text[p + 1]))) {
            ++dots;
            ++p;
            while (p < text.size() && isLocalChar(text[p])) {
                ++p;
            }
        }
        const std::size_t localEnd = p;
        if (dots == 0) {
            i = (p > i) ? p : i + 1;
            continue;
        }
        std::size_t q = p;
        while (q < text.size() && (text[q] == ' ' || text[q] == '\t')) {
            ++q;
        }
        if (q == p || q + 3 > text.size() ||
            !((text[q] == 'a' || text[q] == 'A') && (text[q + 1] == 't' || text[q + 1] == 'T'))) {
            i = localEnd;
            continue;
        }
        q += 2;
        const std::size_t afterAt = q;
        while (q < text.size() && (text[q] == ' ' || text[q] == '\t')) {
            ++q;
        }
        if (q == afterAt || q >= text.size() || !std::isalnum(static_cast<unsigned char>(text[q]))) {
            i = localEnd;
            continue;
        }
        std::string domain;
        bool hasDomainDot = false;
        while (q < text.size()) {
            const std::size_t lblStart = q;
            while (q < text.size() && (std::isalnum(static_cast<unsigned char>(text[q])) || text[q] == '-')) {
                ++q;
            }
            if (q == lblStart || text[lblStart] == '-' || text[q - 1] == '-') {
                break;
            }
            domain.append(toLowerUtf8(text.substr(lblStart, q - lblStart)));
            if (q < text.size() && text[q] == '.' && q + 1 < text.size() &&
                std::isalnum(static_cast<unsigned char>(text[q + 1]))) {
                domain.push_back('.');
                hasDomainDot = true;
                ++q;
                continue;
            }
            std::size_t dotProbe = q;
            while (dotProbe < text.size() && (text[dotProbe] == ' ' || text[dotProbe] == '\t')) {
                ++dotProbe;
            }
            if (dotProbe > q && dotProbe + 4 <= text.size() && toLowerUtf8(text.substr(dotProbe, 3)) == "dot" &&
                (text[dotProbe + 3] == ' ' || text[dotProbe + 3] == '\t')) {
                std::size_t nextLbl = dotProbe + 3;
                while (nextLbl < text.size() && (text[nextLbl] == ' ' || text[nextLbl] == '\t')) {
                    ++nextLbl;
                }
                if (nextLbl < text.size() && std::isalnum(static_cast<unsigned char>(text[nextLbl]))) {
                    domain.push_back('.');
                    hasDomainDot = true;
                    q = nextLbl;
                    continue;
                }
            }
            break;
        }
        const std::size_t domEnd = q;
        const bool rightOk = (domEnd >= text.size()) || text[domEnd] == ' ' || text[domEnd] == '\t' ||
                             text[domEnd] == '\n' || text[domEnd] == '\r' || text[domEnd] == ',' ||
                             text[domEnd] == '.' || text[domEnd] == '?' || text[domEnd] == '!' || text[domEnd] == ';' ||
                             text[domEnd] == ':' || text[domEnd] == ')' || text[domEnd] == ']' || text[domEnd] == '}' ||
                             text[domEnd] == '"' || text[domEnd] == '\'';
        if (!hasDomainDot || !rightOk) {
            i = localEnd;
            continue;
        }
        const std::string localLower = toLowerUtf8(text.substr(localStart, localEnd - localStart));
        const std::size_t lastLocalDot = localLower.rfind('.');
        const std::string_view lastLocalSeg(localLower.data() + lastLocalDot + 1, localLower.size() - lastLocalDot - 1);
        bool hasSeg2 = false;
        std::size_t segStart = 0;
        while (segStart <= localLower.size()) {
            const std::size_t d = localLower.find('.', segStart);
            const std::size_t len = (d == std::string::npos) ? (localLower.size() - segStart) : (d - segStart);
            if (len >= 2) {
                hasSeg2 = true;
                break;
            }
            if (d == std::string::npos) {
                break;
            }
            segStart = d + 1;
        }
        const std::size_t lastDomDot = domain.rfind('.');
        const std::string_view tld = std::string_view(domain).substr(lastDomDot + 1);
        if (!hasSeg2 || contains(kLocalBlockedSuffixes, lastLocalSeg) ||
            contains(kLocalBlockedSuffixesExtra, lastLocalSeg) || !contains(kEmailTlds, tld)) {
            i = localEnd;
            continue;
        }
        out.append(text.substr(lastEmit, localStart - lastEmit));
        out.append(localLower);
        out.push_back('@');
        out.append(domain);
        lastEmit = domEnd;
        i = domEnd;
        changed = true;
    }

    if (!changed) {
        return std::string(text);
    }
    out.append(text.substr(lastEmit));
    return out;
}

std::string alignEmailHandles(std::string_view text, const ProtectedTerms* protectedTerms) {
    if (text.find('@') == std::string_view::npos) {
        return std::string(text);
    }
    std::vector<std::string_view> tokens;
    std::size_t pos = 0;
    while (pos < text.size()) {
        while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos]))) {
            ++pos;
        }
        const std::size_t start = pos;
        while (pos < text.size() && !std::isspace(static_cast<unsigned char>(text[pos]))) {
            ++pos;
        }
        if (pos > start) {
            tokens.push_back(text.substr(start, pos - start));
        }
    }
    std::vector<std::pair<std::string, std::string>> spokenNames;
    for (std::size_t i = 0; i + 1 < tokens.size(); ++i) {
        const auto firstRaw = stripLeadingMatching(tokens[i], isOpenQuoteOrBracket);
        if (!isTitleName(firstRaw, 3)) {
            continue;
        }
        auto secondTrim = stripTrailingMatching(tokens[i + 1], isClosePunct);
        if (secondTrim.ends_with("'s")) {
            secondTrim.remove_suffix(2);
        } else if (secondTrim.ends_with("\xE2\x80\x99s")) {
            secondTrim.remove_suffix(4);
        }
        if (!isTitleName(secondTrim, 4)) {
            continue;
        }
        auto entry = std::make_pair(toLowerUtf8(firstRaw), toLowerUtf8(secondTrim));
        if (std::ranges::find(spokenNames, entry) == spokenNames.end()) {
            spokenNames.push_back(std::move(entry));
        }
    }
    if (spokenNames.empty()) {
        return std::string(text);
    }

    std::string out;
    std::size_t lastEmit = 0;
    bool changed = false;
    std::size_t i = 0;
    while (i < text.size()) {
        const std::size_t at = text.find('@', i);
        if (at == std::string_view::npos) {
            break;
        }
        // Scan backward for first.last
        std::size_t left = at;
        while (left > 0 && std::isalpha(static_cast<unsigned char>(text[left - 1]))) {
            --left;
        }
        const std::size_t lastStart = left;
        if (left == 0 || text[left - 1] != '.' || (at - lastStart) < 4) {
            i = at + 1;
            continue;
        }
        const std::size_t dotPos = left - 1;
        left = dotPos;
        while (left > 0 && std::isalpha(static_cast<unsigned char>(text[left - 1]))) {
            --left;
        }
        if (left == dotPos || (left > 0 && isPlainAlnumAscii(text.substr(left - 1, 1)))) {
            i = at + 1;
            continue;
        }
        const std::string_view rawFirst = text.substr(left, dotPos - left);
        const std::string_view rawLast = text.substr(lastStart, at - lastStart);
        const std::string firstLower = toLowerUtf8(rawFirst);
        const std::string lastLower = toLowerUtf8(rawLast);
        bool exact = false;
        std::optional<std::string_view> candidate;
        bool ambiguous = false;
        for (const auto& [f, l] : spokenNames) {
            if (f == firstLower && l == lastLower) {
                exact = true;
                break;
            }
            if (f == firstLower && editDistance(lastLower, l) == 1) {
                if (candidate.has_value() && *candidate != l) {
                    ambiguous = true;
                    break;
                }
                candidate = l;
            }
        }
        if (!exact && !ambiguous && candidate.has_value()) {
            if (protectedTerms && !protectedTerms->empty()) {
                std::size_t right = at + 1;
                while (right < text.size() && (std::isalnum(static_cast<unsigned char>(text[right])) ||
                                               text[right] == '.' || text[right] == '-')) {
                    ++right;
                }
                while (right > at + 1 && text[right - 1] == '.') {
                    --right;
                }
                if (protectedTerms->contains(text.substr(left, right - left))) {
                    i = at + 1;
                    continue;
                }
            }
            out.append(text.substr(lastEmit, lastStart - lastEmit));
            out.append(matchCase(rawLast, *candidate));
            lastEmit = at;
            changed = true;
        }
        i = at + 1;
    }
    if (!changed) {
        return std::string(text);
    }
    out.append(text.substr(lastEmit));
    return out;
}

std::string finishPostProcess(std::string_view text, const ProtectedTerms* protectedTerms) {
    return alignEmailHandles(normalizeMixedDotEmails(text), protectedTerms);
}

} // namespace tattle::cleanup::itn
