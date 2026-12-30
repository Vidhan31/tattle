#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tattle::cleanup {

struct Atom {
    std::string_view core;
    std::string_view trailingSep;
};

struct Atoms {
    std::string_view leading;
    std::vector<Atom> items;

    static Atoms tokenize(std::string_view text);
    [[nodiscard]] std::vector<std::string> modelWords() const;
};

bool isCjkOrFullwidth(char32_t cp) noexcept;
bool isUnicodeWhitespace(char32_t cp) noexcept;
bool isUnicodeLetter(char32_t cp) noexcept;
bool isUnicodeDigit(char32_t cp) noexcept;
bool isUnicodeAlnum(char32_t cp) noexcept;
bool isUnicodeUpper(char32_t cp) noexcept;
bool isUnicodeLower(char32_t cp) noexcept;
char32_t decodeUtf8(std::string_view s, std::size_t& pos) noexcept;
void appendUtf8Char(char32_t cp, std::string& out);
std::string toLowerUtf8(std::string_view s);
std::string toUpperUtf8(std::string_view s);
std::string capFirstScalar(std::string_view s);
std::string lowerFirstScalar(std::string_view s);

} // namespace tattle::cleanup
