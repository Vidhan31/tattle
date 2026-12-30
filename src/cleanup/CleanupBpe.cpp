#include "CleanupBpe.h"

#include "CleanupAtoms.h"
#include "CleanupJson.h"

#include <algorithm>
#include <limits>

namespace tattle::cleanup {

namespace {

std::array<char32_t, 256> gpt2ByteChars() noexcept {
    std::array<char32_t, 256> chars {};
    char32_t next = 256;
    for (std::size_t b = 0; b < 256; ++b) {
        const bool printable = (b >= '!' && b <= '~') || (b >= 0xA1 && b <= 0xAC) || (b >= 0xAE && b <= 0xFF);
        if (printable) {
            chars[b] = static_cast<char32_t>(b);
        } else {
            chars[b] = next++;
        }
    }
    return chars;
}

bool asUint32(const json::Value& v, std::uint32_t& out) {
    const double* num = v.asNumber();
    if (!num || *num < 0.0 || *num > static_cast<double>(std::numeric_limits<std::uint32_t>::max())) {
        return false;
    }
    const auto rounded = static_cast<std::uint32_t>(*num);
    if (static_cast<double>(rounded) != *num) {
        return false;
    }
    out = rounded;
    return true;
}

bool isWhitespaceOnly(std::string_view s) noexcept {
    std::size_t pos = 0;
    while (pos < s.size()) {
        if (!isUnicodeWhitespace(decodeUtf8(s, pos))) {
            return false;
        }
    }
    return true;
}

// Matches GPT-2 pre-tokenizer regex:
// 's|'t|'re|'ve|'m|'ll|'d| ?\p{L}+| ?\p{N}+| ?[^\s\p{L}\p{N}]+|\s+
std::size_t matchGpt2Piece(std::string_view s, std::size_t start) noexcept {
    const std::string_view rem = s.substr(start);
    if (rem.empty()) {
        return 0;
    }
    if (rem[0] == '\'') {
        if (rem.size() >= 3) {
            const std::string_view c2 = rem.substr(1, 2);
            if (c2 == "re" || c2 == "ve" || c2 == "ll") {
                return 3;
            }
        }
        if (rem.size() >= 2) {
            const char c1 = rem[1];
            if (c1 == 's' || c1 == 't' || c1 == 'm' || c1 == 'd') {
                return 2;
            }
        }
    }

    auto consumeWhile = [&](std::size_t pos, auto&& pred) -> std::size_t {
        while (pos < s.size()) {
            const std::size_t cur = pos;
            const char32_t cp = decodeUtf8(s, pos);
            if (!pred(cp)) {
                return cur;
            }
        }
        return pos;
    };

    const bool hasLeadingSpace = (rem[0] == ' ');
    const std::size_t afterSpace = hasLeadingSpace ? start + 1 : start;
    if (afterSpace < s.size()) {
        std::size_t probe = afterSpace;
        const char32_t firstCp = decodeUtf8(s, probe);
        if (isUnicodeLetter(firstCp)) {
            return consumeWhile(probe, isUnicodeLetter) - start;
        }
        if (isUnicodeDigit(firstCp)) {
            return consumeWhile(probe, isUnicodeDigit) - start;
        }
        if (!isUnicodeWhitespace(firstCp)) {
            return consumeWhile(probe,
                                [](char32_t cp) {
                                    return !isUnicodeWhitespace(cp) && !isUnicodeLetter(cp) && !isUnicodeDigit(cp);
                                }) -
                   start;
        }
    }

    return consumeWhile(start, isUnicodeWhitespace) - start;
}

} // namespace

bool CleanupBpe::fromJson(std::string_view jsonText, CleanupBpe& out, std::string& error,
                          NormalizeNfcFn nfcNormalizer) {
    json::Value root;
    if (!json::parse(jsonText, root, error)) {
        error = "cleanup tokenizer is unreadable: " + error;
        return false;
    }

    const auto* model = root.find("model");
    if (!model || !model->isObject()) {
        error = "cleanup tokenizer missing model object";
        return false;
    }
    const auto* modelType = model->find("type");
    if (!modelType || !modelType->asString() || *modelType->asString() != "BPE") {
        error = "cleanup tokenizer model is not supported";
        return false;
    }

    if (const auto* norm = root.find("normalizer"); norm && !norm->isNull()) {
        const auto* normType = norm->find("type");
        if (!normType || !normType->asString() || *normType->asString() != "NFC") {
            error = "cleanup tokenizer normalizer is not supported";
            return false;
        }
    }

    const auto* preTok = root.find("pre_tokenizer");
    if (!preTok || !preTok->isObject()) {
        error = "cleanup tokenizer pre-tokenizer is not supported";
        return false;
    }
    const auto* preType = preTok->find("type");
    const bool addPrefixSpace = preTok->find("add_prefix_space") && preTok->find("add_prefix_space")->asBool()
                                    ? *preTok->find("add_prefix_space")->asBool()
                                    : false;
    const bool useRegex =
        preTok->find("use_regex") && preTok->find("use_regex")->asBool() ? *preTok->find("use_regex")->asBool() : true;
    if (!preType || !preType->asString() || *preType->asString() != "ByteLevel" || addPrefixSpace || !useRegex) {
        error = "cleanup tokenizer pre-tokenizer is not supported";
        return false;
    }

    const auto* vocabVal = model->find("vocab");
    const auto* vocabObj = vocabVal ? vocabVal->asObject() : nullptr;
    if (!vocabObj) {
        error = "cleanup tokenizer missing vocab";
        return false;
    }

    CleanupBpe result;
    result.m_nfc = std::move(nfcNormalizer);
    result.m_vocab.reserve(vocabObj->size());
    for (const auto& [k, v] : *vocabObj) {
        std::uint32_t id = 0;
        if (!asUint32(v, id)) {
            error = "cleanup tokenizer has invalid vocab id";
            return false;
        }
        result.m_vocab.emplace(k, id);
    }

    const auto byteChars = gpt2ByteChars();
    for (std::size_t b = 0; b < 256; ++b) {
        std::string key;
        appendUtf8Char(byteChars[b], key);
        auto it = result.m_vocab.find(key);
        if (it != result.m_vocab.end()) {
            result.m_bytes[b] = it->second;
        }
    }
    // Validate every byte that can appear in valid UTF-8 (0xC0, 0xC1, and 0xF5-0xFF are never emitted).
    for (std::size_t b = 0; b < 256; ++b) {
        const bool validUtf8Byte = (b <= 0xBF) || (b >= 0xC2 && b <= 0xF4);
        if (validUtf8Byte && !result.m_bytes[b].has_value()) {
            error = "cleanup tokenizer is missing a byte";
            return false;
        }
    }

    const auto* mergesVal = model->find("merges");
    const auto* mergesArr = mergesVal ? mergesVal->asArray() : nullptr;
    if (!mergesArr) {
        error = "cleanup tokenizer missing merges";
        return false;
    }
    result.m_merges.reserve(mergesArr->size());
    for (std::size_t rank = 0; rank < mergesArr->size(); ++rank) {
        std::string left;
        std::string right;
        const auto& m = (*mergesArr)[rank];
        if (const auto* pairArr = m.asArray()) {
            if (pairArr->size() != 2 || !(*pairArr)[0].asString() || !(*pairArr)[1].asString()) {
                continue;
            }
            left = *(*pairArr)[0].asString();
            right = *(*pairArr)[1].asString();
        } else if (const auto* joined = m.asString()) {
            const std::size_t sp = joined->find(' ');
            if (sp == std::string::npos) {
                continue;
            }
            left = joined->substr(0, sp);
            right = joined->substr(sp + 1);
        } else {
            continue;
        }
        const std::string merged = left + right;
        auto itL = result.m_vocab.find(left);
        auto itR = result.m_vocab.find(right);
        auto itM = result.m_vocab.find(merged);
        if (itL != result.m_vocab.end() && itR != result.m_vocab.end() && itM != result.m_vocab.end()) {
            result.m_merges.emplace(std::make_pair(itL->second, itR->second),
                                    std::make_pair(static_cast<std::uint32_t>(rank), itM->second));
        }
    }

    bool hasCls = false;
    bool hasSep = false;
    if (const auto* addedVal = root.find("added_tokens"); addedVal && addedVal->asArray()) {
        for (const auto& entry : *addedVal->asArray()) {
            const auto* idVal = entry.find("id");
            const auto* contentVal = entry.find("content");
            if (!idVal || !contentVal || !contentVal->asString()) {
                continue;
            }
            std::uint32_t id = 0;
            if (!asUint32(*idVal, id)) {
                error = "cleanup tokenizer has invalid added token id";
                return false;
            }
            const std::string& content = *contentVal->asString();
            if (content == "[CLS]") {
                result.m_cls = id;
                hasCls = true;
            } else if (content == "[SEP]") {
                result.m_sep = id;
                hasSep = true;
            }
            if (!isWhitespaceOnly(content)) {
                result.m_added.emplace_back(content, id);
            }
        }
    }
    if (!hasCls) {
        error = "cleanup tokenizer has no [CLS]";
        return false;
    }
    if (!hasSep) {
        error = "cleanup tokenizer has no [SEP]";
        return false;
    }

    std::ranges::sort(result.m_added, [](const auto& a, const auto& b) {
        if (a.first.size() != b.first.size()) {
            return a.first.size() > b.first.size();
        }
        return a.first < b.first;
    });

    out = std::move(result);
    return true;
}

std::vector<std::uint32_t> CleanupBpe::encodeWord(std::string_view word) const {
    const std::string normalized = m_nfc ? m_nfc(word) : std::string(word);
    std::vector<std::uint32_t> ids;
    std::string_view rest = normalized;
    while (!rest.empty()) {
        std::size_t bestAt = std::string_view::npos;
        std::size_t bestLen = 0;
        std::uint32_t bestId = 0;
        for (const auto& [content, id] : m_added) {
            const std::size_t at = rest.find(content);
            if (at == std::string_view::npos) {
                continue;
            }
            if (bestAt == std::string_view::npos || at < bestAt || (at == bestAt && content.size() > bestLen)) {
                bestAt = at;
                bestLen = content.size();
                bestId = id;
            }
        }
        if (bestAt == std::string_view::npos) {
            encodeText(rest, ids);
            break;
        }
        if (bestAt > 0) {
            encodeText(rest.substr(0, bestAt), ids);
        }
        ids.push_back(bestId);
        rest = rest.substr(bestAt + bestLen);
    }
    return ids;
}

void CleanupBpe::encodeText(std::string_view text, std::vector<std::uint32_t>& ids) const {
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t len = matchGpt2Piece(text, pos);
        if (len == 0) {
            break;
        }
        encodePiece(text.substr(pos, len), ids);
        pos += len;
    }
}

void CleanupBpe::encodePiece(std::string_view piece, std::vector<std::uint32_t>& ids) const {
    std::vector<std::uint32_t> symbols;
    symbols.reserve(piece.size());
    for (const char ch : piece) {
        const auto byte = static_cast<unsigned char>(ch);
        if (const auto id = m_bytes[byte]; id.has_value()) {
            symbols.push_back(*id);
        }
    }
    while (symbols.size() >= 2) {
        std::uint32_t bestRank = std::numeric_limits<std::uint32_t>::max();
        std::size_t bestAt = std::string::npos;
        std::uint32_t bestMerged = 0;
        for (std::size_t i = 0; i + 1 < symbols.size(); ++i) {
            auto it = m_merges.find(std::make_pair(symbols[i], symbols[i + 1]));
            if (it != m_merges.end()) {
                const auto [rank, merged] = it->second;
                if (rank < bestRank) {
                    bestRank = rank;
                    bestAt = i;
                    bestMerged = merged;
                }
            }
        }
        if (bestAt == std::string::npos) {
            break;
        }
        symbols[bestAt] = bestMerged;
        symbols.erase(symbols.begin() + static_cast<std::ptrdiff_t>(bestAt + 1));
    }
    ids.insert(ids.end(), symbols.begin(), symbols.end());
}

std::vector<BpeWindow> CleanupBpe::overlapping(const std::vector<std::string>& words, std::size_t maxTokens,
                                               const std::vector<std::int32_t>& prefix, std::size_t overlap) const {
    const std::size_t overhead = 2 + prefix.size();
    const std::size_t room = (maxTokens > overhead) ? (maxTokens - overhead) : 1;

    std::vector<std::vector<std::uint32_t>> encoded;
    encoded.reserve(words.size());
    for (const auto& w : words) {
        auto ids = encodeWord(w);
        if (ids.size() > room) {
            ids.resize(room);
        }
        encoded.push_back(std::move(ids));
    }

    std::vector<BpeWindow> windows;
    std::size_t start = 0;
    while (start < words.size()) {
        BpeWindow win;
        win.wordStart = start;
        win.inputIds.reserve(maxTokens);
        win.inputIds.push_back(static_cast<std::int32_t>(m_cls));
        for (std::int32_t pid : prefix) {
            win.inputIds.push_back(pid);
        }
        std::size_t end = start;
        std::size_t used = 0;
        while (end < words.size() && used + encoded[end].size() <= room) {
            win.firstTokenPos.push_back(win.inputIds.size());
            for (std::uint32_t id : encoded[end]) {
                win.inputIds.push_back(static_cast<std::int32_t>(id));
            }
            used += encoded[end].size();
            ++end;
        }
        win.inputIds.push_back(static_cast<std::int32_t>(m_sep));
        win.wordEnd = end;
        windows.push_back(std::move(win));
        if (end == words.size()) {
            break;
        }
        const std::size_t span = (end > start) ? (end - start) : 0;
        const std::size_t maxOverlap = span > 0 ? (span - 1) : 0;
        const std::size_t effOverlap = std::min(overlap, maxOverlap);
        const std::size_t nextStart = (end > effOverlap) ? (end - effOverlap) : 0;
        start = std::max(nextStart, start + 1);
    }
    return windows;
}

std::optional<std::int32_t> CleanupBpe::prefixId(std::string_view token) const {
    for (const auto& [name, id] : m_added) {
        if (name == token) {
            if (id <= static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
                return static_cast<std::int32_t>(id);
            }
            return std::nullopt;
        }
    }
    return std::nullopt;
}

std::optional<std::uint32_t> CleanupBpe::vocabId(std::string_view token) const {
    auto it = m_vocab.find(std::string(token));
    if (it != m_vocab.end()) {
        return it->second;
    }
    return std::nullopt;
}

} // namespace tattle::cleanup
