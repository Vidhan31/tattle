#include "CleanupAtoms.h"

#include <algorithm>
#include <cctype>

namespace tattle::cleanup {

bool isCjkOrFullwidth(char32_t cp) noexcept {
    return (cp >= 0x3400 && cp <= 0x4DBF) || (cp >= 0x4E00 && cp <= 0x9FFF) || (cp >= 0xF900 && cp <= 0xFAFF) ||
           (cp >= 0x20000 && cp <= 0x323AF) || (cp >= 0x3000 && cp <= 0x303F) || (cp >= 0xFF01 && cp <= 0xFF60) ||
           (cp >= 0xFFE0 && cp <= 0xFFEE);
}

bool isUnicodeWhitespace(char32_t cp) noexcept {
    if (cp <= 0x20) {
        return cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == '\v' || cp == '\f';
    }
    return cp == 0x0085 || cp == 0x00A0 || cp == 0x1680 || (cp >= 0x2000 && cp <= 0x200A) || cp == 0x2028 ||
           cp == 0x2029 || cp == 0x202F || cp == 0x205F || cp == 0x3000;
}

namespace {

enum class CaseKind : std::uint8_t { Other, Upper, Lower };

constexpr CaseKind classifyLatinCase(char32_t cp, char32_t& counterpart) noexcept {
    counterpart = cp;
    if (cp >= 'A' && cp <= 'Z') {
        counterpart = cp + 32;
        return CaseKind::Upper;
    }
    if (cp >= 'a' && cp <= 'z') {
        counterpart = cp - 32;
        return CaseKind::Lower;
    }
    if ((cp >= 0x00C0 && cp <= 0x00D6) || (cp >= 0x00D8 && cp <= 0x00DE)) {
        counterpart = cp + 32;
        return CaseKind::Upper;
    }
    if ((cp >= 0x00E0 && cp <= 0x00F6) || (cp >= 0x00F8 && cp <= 0x00FE)) {
        counterpart = cp - 32;
        return CaseKind::Lower;
    }
    if (cp == 0x00DF || cp == 0x0131 || cp == 0x0138 || cp == 0x0149) {
        return CaseKind::Lower;
    }
    if (cp == 0x00FF) {
        counterpart = 0x0178;
        return CaseKind::Lower;
    }
    if (cp == 0x0178) {
        counterpart = 0x00FF;
        return CaseKind::Upper;
    }
    if (cp == 0x0130) {
        counterpart = 'i';
        return CaseKind::Upper;
    }
    if ((cp >= 0x0100 && cp <= 0x0137) || (cp >= 0x014A && cp <= 0x0177)) {
        if ((cp & 1U) == 0) {
            counterpart = cp + 1;
            return CaseKind::Upper;
        }
        counterpart = cp - 1;
        return CaseKind::Lower;
    }
    if ((cp >= 0x0139 && cp <= 0x0148) || (cp >= 0x0179 && cp <= 0x017E)) {
        if ((cp & 1U) == 1) {
            counterpart = cp + 1;
            return CaseKind::Upper;
        }
        counterpart = cp - 1;
        return CaseKind::Lower;
    }
    return CaseKind::Other;
}

} // namespace

bool isUnicodeUpper(char32_t cp) noexcept {
    char32_t unused = 0;
    return classifyLatinCase(cp, unused) == CaseKind::Upper;
}

bool isUnicodeLower(char32_t cp) noexcept {
    char32_t unused = 0;
    return classifyLatinCase(cp, unused) == CaseKind::Lower;
}

bool isUnicodeLetter(char32_t cp) noexcept {
    if (isUnicodeWhitespace(cp)) {
        return false;
    }
    if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z')) {
        return true;
    }
    if (cp < 0x80) {
        return false;
    }
    if ((cp >= 0x00C0 && cp <= 0x02AF && cp != 0x00D7 && cp != 0x00F7) ||
        (cp >= 0x0370 && cp <= 0x1FFF && cp != 0x037E) || (cp >= 0x3040 && cp <= 0x30FF) ||
        (cp >= 0x3400 && cp <= 0x4DBF) || (cp >= 0x4E00 && cp <= 0x9FFF) || (cp >= 0xAC00 && cp <= 0xD7AF) ||
        (cp >= 0xF900 && cp <= 0xFAFF) || (cp >= 0x20000 && cp <= 0x323AF)) {
        return true;
    }
    return false;
}

bool isUnicodeDigit(char32_t cp) noexcept {
    return cp >= '0' && cp <= '9';
}

bool isUnicodeAlnum(char32_t cp) noexcept {
    return isUnicodeLetter(cp) || isUnicodeDigit(cp);
}

char32_t decodeUtf8(std::string_view s, std::size_t& pos) noexcept {
    if (pos >= s.size()) {
        return 0;
    }
    const auto b0 = static_cast<unsigned char>(s[pos]);
    if (b0 < 0x80) {
        ++pos;
        return static_cast<char32_t>(b0);
    }
    if ((b0 & 0xE0) == 0xC0 && pos + 1 < s.size()) {
        const auto b1 = static_cast<unsigned char>(s[pos + 1]);
        if ((b1 & 0xC0) == 0x80) {
            pos += 2;
            return static_cast<char32_t>(((b0 & 0x1FU) << 6) | (b1 & 0x3FU));
        }
    } else if ((b0 & 0xF0) == 0xE0 && pos + 2 < s.size()) {
        const auto b1 = static_cast<unsigned char>(s[pos + 1]);
        const auto b2 = static_cast<unsigned char>(s[pos + 2]);
        if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80) {
            pos += 3;
            return static_cast<char32_t>(((b0 & 0x0FU) << 12) | ((b1 & 0x3FU) << 6) | (b2 & 0x3FU));
        }
    } else if ((b0 & 0xF8) == 0xF0 && pos + 3 < s.size()) {
        const auto b1 = static_cast<unsigned char>(s[pos + 1]);
        const auto b2 = static_cast<unsigned char>(s[pos + 2]);
        const auto b3 = static_cast<unsigned char>(s[pos + 3]);
        if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80 && (b3 & 0xC0) == 0x80) {
            pos += 4;
            return static_cast<char32_t>(((b0 & 0x07U) << 18) | ((b1 & 0x3FU) << 12) | ((b2 & 0x3FU) << 6) |
                                         (b3 & 0x3FU));
        }
    }
    ++pos;
    return static_cast<char32_t>(0xFFFD);
}

void appendUtf8Char(char32_t cp, std::string& out) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

namespace {

char32_t toLowerScalar(char32_t cp) noexcept {
    char32_t mapped = cp;
    return classifyLatinCase(cp, mapped) == CaseKind::Upper ? mapped : cp;
}

char32_t toUpperScalar(char32_t cp) noexcept {
    char32_t mapped = cp;
    return classifyLatinCase(cp, mapped) == CaseKind::Lower ? mapped : cp;
}

bool isDashScalar(char32_t cp) noexcept {
    return cp == 0x2014 || cp == 0x2013; // em dash, en dash
}

std::size_t findFirstNonWhitespace(std::string_view text) noexcept {
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t start = pos;
        const char32_t cp = decodeUtf8(text, pos);
        if (!isUnicodeWhitespace(cp)) {
            return start;
        }
    }
    return text.size();
}

std::size_t findFirstWhitespace(std::string_view text, std::size_t startPos) noexcept {
    std::size_t pos = startPos;
    while (pos < text.size()) {
        const std::size_t cur = pos;
        const char32_t cp = decodeUtf8(text, pos);
        if (isUnicodeWhitespace(cp)) {
            return cur;
        }
    }
    return text.size();
}

std::string_view trimTrailingWhitespace(std::string_view s) noexcept {
    while (!s.empty()) {
        std::size_t end = s.size();
        std::size_t start = end - 1;
        while (start > 0 && (static_cast<unsigned char>(s[start]) & 0xC0) == 0x80) {
            --start;
        }
        std::size_t tmp = start;
        const char32_t cp = decodeUtf8(s, tmp);
        if (isUnicodeWhitespace(cp)) {
            s = s.substr(0, start);
        } else {
            break;
        }
    }
    return s;
}

} // namespace

std::string toLowerUtf8(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    std::size_t pos = 0;
    while (pos < s.size()) {
        appendUtf8Char(toLowerScalar(decodeUtf8(s, pos)), out);
    }
    return out;
}

std::string toUpperUtf8(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    std::size_t pos = 0;
    while (pos < s.size()) {
        appendUtf8Char(toUpperScalar(decodeUtf8(s, pos)), out);
    }
    return out;
}

std::string capFirstScalar(std::string_view s) {
    if (s.empty()) {
        return {};
    }
    std::size_t pos = 0;
    const char32_t first = decodeUtf8(s, pos);
    std::string out;
    out.reserve(s.size() + 2);
    appendUtf8Char(toUpperScalar(first), out);
    out.append(s.substr(pos));
    return out;
}

std::string lowerFirstScalar(std::string_view s) {
    if (s.empty()) {
        return {};
    }
    std::size_t pos = 0;
    const char32_t first = decodeUtf8(s, pos);
    std::string out;
    out.reserve(s.size() + 2);
    appendUtf8Char(toLowerScalar(first), out);
    out.append(s.substr(pos));
    return out;
}

Atoms Atoms::tokenize(std::string_view text) {
    Atoms out;
    const std::size_t first = findFirstNonWhitespace(text);
    out.leading = text.substr(0, first);
    std::size_t pos = first;
    std::size_t wsEnd = 0;

    while (pos < text.size()) {
        const std::size_t start = pos;
        if (pos >= wsEnd) {
            wsEnd = findFirstWhitespace(text, pos);
        }
        const std::size_t end = wsEnd;
        const std::string_view token = text.substr(start, end - start);
        const bool opaque = token.find("://") != std::string_view::npos || token.find('@') != std::string_view::npos ||
                            token.starts_with("--");
        if (opaque) {
            pos = end;
        } else {
            const char32_t ch = decodeUtf8(text, pos);
            if (!isCjkOrFullwidth(ch)) {
                while (pos < end) {
                    const std::size_t cur = pos;
                    const char32_t nextCh = decodeUtf8(text, pos);
                    if (isCjkOrFullwidth(nextCh) || isDashScalar(nextCh) || text.substr(cur).starts_with("--")) {
                        pos = cur;
                        break;
                    }
                }
            }
        }
        const std::size_t coreEnd = pos;
        while (pos < text.size()) {
            const std::size_t cur = pos;
            const char32_t nextCh = decodeUtf8(text, pos);
            if (isUnicodeWhitespace(nextCh) || isDashScalar(nextCh)) {
                continue;
            }
            if (cur == coreEnd && text.substr(cur).starts_with("--")) {
                pos = cur + 2;
                continue;
            }
            pos = cur;
            break;
        }
        out.items.push_back(Atom {
            .core = text.substr(start, coreEnd - start),
            .trailingSep = text.substr(coreEnd, pos - coreEnd),
        });
    }
    return out;
}

std::vector<std::string> Atoms::modelWords() const {
    std::vector<std::string> words;
    words.reserve(items.size());
    for (const Atom& atom : items) {
        std::string w;
        const std::string_view trimmedSep = trimTrailingWhitespace(atom.trailingSep);
        w.reserve(atom.core.size() + trimmedSep.size());
        w.append(atom.core);
        w.append(trimmedSep);
        words.push_back(std::move(w));
    }
    return words;
}

} // namespace tattle::cleanup
