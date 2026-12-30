#include "CleanupJson.h"

#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <limits>

namespace tattle::cleanup::json {

namespace {

constexpr std::size_t kMaxNestingDepth = 64;

void appendUtf8(std::uint32_t cp, std::string& out) {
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

class Parser {
public:
    explicit Parser(std::string_view input)
        : m_input(input) { }

    bool parseRoot(Value& out, std::string& error) {
        skipWs();
        if (!parseValue(out, 0, error)) {
            return false;
        }
        skipWs();
        if (m_pos != m_input.size()) {
            error = "unexpected trailing characters in JSON";
            return false;
        }
        return true;
    }

private:
    void skipWs() {
        while (m_pos < m_input.size()) {
            const char c = m_input[m_pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++m_pos;
            } else {
                break;
            }
        }
    }

    bool consume(char expected) {
        if (m_pos < m_input.size() && m_input[m_pos] == expected) {
            ++m_pos;
            return true;
        }
        return false;
    }

    bool matchLiteral(std::string_view lit) {
        if (m_input.substr(m_pos, lit.size()) == lit) {
            m_pos += lit.size();
            return true;
        }
        return false;
    }

    bool parseHex4(std::uint32_t& out) {
        if (m_pos + 4 > m_input.size()) {
            return false;
        }
        std::uint32_t val = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = m_input[m_pos + static_cast<std::size_t>(i)];
            val <<= 4;
            if (c >= '0' && c <= '9') {
                val |= static_cast<std::uint32_t>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                val |= static_cast<std::uint32_t>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                val |= static_cast<std::uint32_t>(c - 'A' + 10);
            } else {
                return false;
            }
        }
        m_pos += 4;
        out = val;
        return true;
    }

    bool parseString(std::string& out, std::string& error) {
        if (!consume('"')) {
            error = "expected '\"'";
            return false;
        }
        out.clear();
        while (m_pos < m_input.size()) {
            const unsigned char c = static_cast<unsigned char>(m_input[m_pos++]);
            if (c == '"') {
                return true;
            }
            if (c < 0x20) {
                error = "unescaped control character in JSON string";
                return false;
            }
            if (c != '\\') {
                out.push_back(static_cast<char>(c));
                continue;
            }
            if (m_pos >= m_input.size()) {
                error = "unterminated escape sequence in JSON string";
                return false;
            }
            const char esc = m_input[m_pos++];
            switch (esc) {
                case '"':
                case '\\':
                case '/':
                    out.push_back(esc);
                    break;
                case 'b':
                    out.push_back('\b');
                    break;
                case 'f':
                    out.push_back('\f');
                    break;
                case 'n':
                    out.push_back('\n');
                    break;
                case 'r':
                    out.push_back('\r');
                    break;
                case 't':
                    out.push_back('\t');
                    break;
                case 'u': {
                    std::uint32_t cp = 0;
                    if (!parseHex4(cp)) {
                        error = "invalid \\u escape in JSON string";
                        return false;
                    }
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (m_pos + 2 > m_input.size() || m_input[m_pos] != '\\' || m_input[m_pos + 1] != 'u') {
                            error = "unpaired high surrogate in JSON string";
                            return false;
                        }
                        m_pos += 2;
                        std::uint32_t low = 0;
                        if (!parseHex4(low) || low < 0xDC00 || low > 0xDFFF) {
                            error = "invalid low surrogate in JSON string";
                            return false;
                        }
                        cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        error = "unpaired low surrogate in JSON string";
                        return false;
                    }
                    appendUtf8(cp, out);
                    break;
                }
                default:
                    error = "invalid escape character in JSON string";
                    return false;
            }
        }
        error = "unterminated JSON string";
        return false;
    }

    bool parseNumber(double& out, std::string& error) {
        const std::size_t start = m_pos;
        if (m_pos < m_input.size() && m_input[m_pos] == '-') {
            ++m_pos;
        }
        if (m_pos >= m_input.size()) {
            error = "invalid JSON number";
            return false;
        }
        if (m_input[m_pos] == '0') {
            ++m_pos;
        } else if (m_input[m_pos] >= '1' && m_input[m_pos] <= '9') {
            while (m_pos < m_input.size() && m_input[m_pos] >= '0' && m_input[m_pos] <= '9') {
                ++m_pos;
            }
        } else {
            error = "invalid JSON number";
            return false;
        }
        if (m_pos < m_input.size() && m_input[m_pos] == '.') {
            ++m_pos;
            if (m_pos >= m_input.size() || m_input[m_pos] < '0' || m_input[m_pos] > '9') {
                error = "invalid fractional part in JSON number";
                return false;
            }
            while (m_pos < m_input.size() && m_input[m_pos] >= '0' && m_input[m_pos] <= '9') {
                ++m_pos;
            }
        }
        if (m_pos < m_input.size() && (m_input[m_pos] == 'e' || m_input[m_pos] == 'E')) {
            ++m_pos;
            if (m_pos < m_input.size() && (m_input[m_pos] == '+' || m_input[m_pos] == '-')) {
                ++m_pos;
            }
            if (m_pos >= m_input.size() || m_input[m_pos] < '0' || m_input[m_pos] > '9') {
                error = "invalid exponent in JSON number";
                return false;
            }
            while (m_pos < m_input.size() && m_input[m_pos] >= '0' && m_input[m_pos] <= '9') {
                ++m_pos;
            }
        }

        const std::string_view token = m_input.substr(start, m_pos - start);
        double val = 0.0;
        const char* first = token.data();
        const char* last = first + token.size();
        const auto [ptr, ec] = std::from_chars(first, last, val);
        if (ec != std::errc() || ptr != last || !std::isfinite(val)) {
            error = "JSON number out of finite range";
            return false;
        }
        out = val;
        return true;
    }

    bool parseArray(Value::Array& out, std::size_t depth, std::string& error) {
        if (!consume('[')) {
            error = "expected '['";
            return false;
        }
        skipWs();
        if (consume(']')) {
            return true;
        }
        while (true) {
            Value elem;
            if (!parseValue(elem, depth + 1, error)) {
                return false;
            }
            out.push_back(std::move(elem));
            skipWs();
            if (consume(']')) {
                return true;
            }
            if (!consume(',')) {
                error = "expected ',' or ']' in JSON array";
                return false;
            }
            skipWs();
        }
    }

    bool parseObject(Value::Object& out, std::size_t depth, std::string& error) {
        if (!consume('{')) {
            error = "expected '{'";
            return false;
        }
        skipWs();
        if (consume('}')) {
            return true;
        }
        while (true) {
            std::string key;
            if (!parseString(key, error)) {
                return false;
            }
            skipWs();
            if (!consume(':')) {
                error = "expected ':' after JSON object key";
                return false;
            }
            skipWs();
            Value val;
            if (!parseValue(val, depth + 1, error)) {
                return false;
            }
            out.insert_or_assign(std::move(key), std::move(val));
            skipWs();
            if (consume('}')) {
                return true;
            }
            if (!consume(',')) {
                error = "expected ',' or '}' in JSON object";
                return false;
            }
            skipWs();
        }
    }

    bool parseValue(Value& out, std::size_t depth, std::string& error) {
        if (depth > kMaxNestingDepth) {
            error = "JSON nesting depth exceeded";
            return false;
        }
        if (m_pos >= m_input.size()) {
            error = "unexpected end of JSON";
            return false;
        }
        const char c = m_input[m_pos];
        if (c == 'n') {
            if (!matchLiteral("null")) {
                error = "invalid JSON token";
                return false;
            }
            out.data = Value::Null {};
            return true;
        }
        if (c == 't') {
            if (!matchLiteral("true")) {
                error = "invalid JSON token";
                return false;
            }
            out.data = true;
            return true;
        }
        if (c == 'f') {
            if (!matchLiteral("false")) {
                error = "invalid JSON token";
                return false;
            }
            out.data = false;
            return true;
        }
        if (c == '"') {
            std::string s;
            if (!parseString(s, error)) {
                return false;
            }
            out.data = std::move(s);
            return true;
        }
        if (c == '[') {
            Value::Array arr;
            if (!parseArray(arr, depth, error)) {
                return false;
            }
            out.data = std::move(arr);
            return true;
        }
        if (c == '{') {
            Value::Object obj;
            if (!parseObject(obj, depth, error)) {
                return false;
            }
            out.data = std::move(obj);
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            double num = 0.0;
            if (!parseNumber(num, error)) {
                return false;
            }
            out.data = num;
            return true;
        }
        error = "unexpected character in JSON";
        return false;
    }

    std::string_view m_input;
    std::size_t m_pos = 0;
};

} // namespace

bool parse(std::string_view input, Value& out, std::string& error) {
    Parser parser(input);
    return parser.parseRoot(out, error);
}

} // namespace tattle::cleanup::json
