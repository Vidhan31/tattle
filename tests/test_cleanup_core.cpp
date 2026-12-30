#include "CleanupAtoms.h"
#include "CleanupBpe.h"
#include "CleanupCrf.h"
#include "CleanupDecoder.h"
#include "CleanupEngine.h"
#include "CleanupItn.h"
#include "CleanupJson.h"
#include "CleanupSafety.h"
#include "OnnxWeightFolder.h"

#include <QCoreApplication>
#include <QString>
#include <QtTest/QtTest>

#include <clocale>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <string>
#include <vector>

using namespace Qt::StringLiterals;
using namespace tattle::cleanup;

namespace {

std::string nfcNormalize(std::string_view input) {
    const QString s = QString::fromUtf8(input.data(), static_cast<qsizetype>(input.size()));
    return s.normalized(QString::NormalizationForm_C).toUtf8().toStdString();
}

std::string makeTinyTokenizerJson(bool addPrefixSpace = false) {
    std::string vocab = "{";
    char32_t next = 256;
    for (int b = 0; b < 256; ++b) {
        const bool printable = (b >= '!' && b <= '~') || (b >= 0xA1 && b <= 0xAC) || (b >= 0xAE && b <= 0xFF);
        char32_t cp = printable ? static_cast<char32_t>(b) : next++;
        std::string ch;
        appendUtf8Char(cp, ch);
        if (b > 0) {
            vocab += ",";
        }
        std::string escaped;
        for (unsigned char c : ch) {
            if (c == '"' || c == '\\') {
                escaped.push_back('\\');
                escaped.push_back(static_cast<char>(c));
            } else {
                escaped.push_back(static_cast<char>(c));
            }
        }
        vocab += "\"" + escaped + "\":" + std::to_string(b);
    }
    vocab += ",\"he\":256,\"hel\":257,\"lo\":258,\"hello\":259,\"[CLS]\":260,\"[SEP]\":261,\"[MASK]\":262}";
    return std::string("{") +
           "\"added_tokens\":[{\"id\":260,\"content\":\"[CLS]\"},{\"id\":261,\"content\":\"[SEP]\"},"
           "{\"id\":262,\"content\":\"[MASK]\"}],"
           "\"normalizer\":{\"type\":\"NFC\"},"
           "\"pre_tokenizer\":{\"type\":\"ByteLevel\",\"add_prefix_space\":" +
           (addPrefixSpace ? "true" : "false") +
           ",\"use_regex\":true},"
           "\"model\":{\"type\":\"BPE\",\"vocab\":" +
           vocab + ",\"merges\":[[\"h\",\"e\"],\"he l\",[\"l\",\"o\"],[\"hel\",\"lo\"]]}}";
}

std::string makeMinimalConfigJson(std::uint32_t schemaVersion = 3, std::size_t maxSeqLen = 256,
                                  const char* firstActionLabel = "KEEP") {
    auto zerosVec = [](std::size_t n) {
        std::string s = "[";
        for (std::size_t i = 0; i < n; ++i) {
            if (i > 0) {
                s += ",";
            }
            s += "0";
        }
        s += "]";
        return s;
    };
    auto zerosMat = [&](std::size_t rows, std::size_t cols) {
        std::string s = "[";
        for (std::size_t r = 0; r < rows; ++r) {
            if (r > 0) {
                s += ",";
            }
            s += zerosVec(cols);
        }
        s += "]";
        return s;
    };

    return std::string("{") + "\"schema_version\":" + std::to_string(schemaVersion) +
           ",\"max_seq_len\":" + std::to_string(maxSeqLen) + ",\"expected_folded_matmuls\":45,\"prefix_tokens\":true," +
           "\"action_crf\":{\"start\":" + zerosVec(15) + ",\"end\":" + zerosVec(15) + ",\"trans\":" + zerosMat(15, 15) +
           "}," + "\"punct_pair\":{\"weight\":" + zerosMat(9, 131) + ",\"bias\":" + zerosVec(9) + "}," +
           "\"decode\":{\"keep_bias\":0.2,\"min_span_prob\":0.5,\"min_punct_edit_prob\":0.95,"
           "\"min_nonseam_punct_edit_prob\":0.85,\"min_case_edit_prob\":0.95,\"delete_openers\":false,"
           "\"use_itn\":true}," +
           "\"schema\":{\"heads\":{\"action\":[\"" + firstActionLabel +
           "\",\"B_OPENER\",\"I_OPENER\",\"S_FILLER\",\"B_FILLER\",\"I_FILLER\",\"E_FILLER\","
           "\"S_RESTART\",\"B_RESTART\",\"I_RESTART\",\"E_RESTART\",\"B_REPARANDUM\",\"I_REPARANDUM\","
           "\"B_CUE\",\"I_CUE\"],"
           "\"punct_edit\":[\"KEEP_RAW\",\"STRIP_PUNCT\",\"SET_COMMA\",\"SET_PERIOD\",\"SET_QUESTION\","
           "\"SET_EXCLAMATION\",\"SET_COLON\",\"SET_NEWLINE\",\"SET_BULLET\"],"
           "\"case_edit\":[\"KEEP_RAW\",\"CAP_FIRST\",\"LOWER_FIRST\",\"ALL_CAPS\"],"
           "\"span\":[\"O\",\"B_NUMBER\",\"I_NUMBER\",\"B_EMAIL\",\"I_EMAIL\",\"B_URL\",\"I_URL\","
           "\"B_CODE\",\"I_CODE\",\"B_UNIT\",\"I_UNIT\"]}}}";
}

} // namespace

class TestCleanupCore : public QObject {
    Q_OBJECT

private slots:
    void atomsLosslessAndBoundaries();
    void bpeMergesNfcAndWindows();
    void crfMasksAndJointPosteriorGating();
    void safetyVetoesAndProtections();
    void itnNumbersClocksEmailsAndCode();
    void configValidationAndBudget();
    void onnxFolderRejectsMalformedInputs();
    void realModelParityOptIn();
};

void TestCleanupCore::atomsLosslessAndBoundaries() {
    struct Case {
        std::string_view text;
        std::vector<std::string_view> expectedCores;
    };
    const std::vector<Case> cases = {
        {"So\xE2\x80\x94um\xE2\x80\x94the", {"So", "um", "the"}},
        {"a--um\xE2\x80\x93"
         "b",
         {"a", "um", "b"}},
        {"--no-verify follow-up", {"--no-verify", "follow-up"}},
        {"https://x.test/a--b?q=1 a@b.test", {"https://x.test/a--b?q=1", "a@b.test"}},
        {"  \xE2\x80\x9Chello,\xE2\x80\x9D\tworld!  ", {"\xE2\x80\x9Chello,\xE2\x80\x9D", "world!"}},
        {"\xE5\x97\xAF\xEF\xBC\x8CuseState\xE5\xBE\x88\xE5\xA5\xBD\xE3\x80\x82",
         {"\xE5\x97\xAF", "\xEF\xBC\x8C", "useState", "\xE5\xBE\x88", "\xE5\xA5\xBD", "\xE3\x80\x82"}},
    };

    for (const auto& c : cases) {
        const Atoms atoms = Atoms::tokenize(c.text);
        std::vector<std::string_view> actual;
        std::string rebuilt(atoms.leading);
        for (const auto& item : atoms.items) {
            actual.push_back(item.core);
            rebuilt.append(item.core);
            rebuilt.append(item.trailingSep);
        }
        QCOMPARE(actual, c.expectedCores);
        QCOMPARE(rebuilt, std::string(c.text));
    }

    // Latin Extended-A reversed-parity case helpers (Polish/Czech/Slovak).
    QCOMPARE(capFirstScalar("\xC5\x81ukasz"), std::string("\xC5\x81ukasz"));
    QCOMPARE(toLowerUtf8("\xC5\x82"), std::string("\xC5\x82"));
    QCOMPARE(toLowerUtf8("\xC5\xBC"), std::string("\xC5\xBC"));
    QCOMPARE(toUpperUtf8("\xC5\xBA"), std::string("\xC5\xB9"));
}

void TestCleanupCore::bpeMergesNfcAndWindows() {
    CleanupBpe bpe;
    std::string err;
    QVERIFY2(CleanupBpe::fromJson(makeTinyTokenizerJson(false), bpe, err, nfcNormalize), err.c_str());

    QCOMPARE(bpe.encodeWord("hello"), (std::vector<std::uint32_t> {259}));
    QCOMPARE(bpe.encodeWord("helo"), (std::vector<std::uint32_t> {257, static_cast<std::uint32_t>('o')}));
    QCOMPARE(bpe.encodeWord("hello's,"), (std::vector<std::uint32_t> {259, '\'', 's', ','}));
    // Decomposed e + combining acute normalizes to precomposed UTF-8 0xC3 0xA9.
    QCOMPARE(bpe.encodeWord("e\xCC\x81"), (std::vector<std::uint32_t> {0xC3, 0xA9}));
    QCOMPARE(bpe.encodeWord("hello[MASK]lo"), (std::vector<std::uint32_t> {259, 262, 258}));

    const std::vector<std::string> words = {"hello", "helo", "hello", "lo"};
    const auto windows = bpe.overlapping(words, 5, {}, 0);
    QCOMPARE(windows.size(), std::size_t {2});
    QCOMPARE(windows[0].wordStart, std::size_t {0});
    QCOMPARE(windows[0].wordEnd, std::size_t {2});
    QCOMPARE(windows[0].inputIds, (std::vector<std::int32_t> {260, 259, 257, 'o', 261}));
    QCOMPARE(windows[0].firstTokenPos, (std::vector<std::size_t> {1, 2}));
    QCOMPARE(windows[1].wordStart, std::size_t {2});
    QCOMPARE(windows[1].wordEnd, std::size_t {4});
    QCOMPARE(windows[1].inputIds, (std::vector<std::int32_t> {260, 259, 258, 261}));

    const auto longWin = bpe.overlapping({"helohelohelo"}, 5, {}, 0);
    QCOMPARE(longWin.size(), std::size_t {1});
    QCOMPARE(longWin[0].inputIds.size(), std::size_t {5});

    CleanupBpe bad;
    QVERIFY(!CleanupBpe::fromJson(makeTinyTokenizerJson(true), bad, err));
    QVERIFY(!CleanupBpe::fromJson("{}", bad, err));
}

void TestCleanupCore::crfMasksAndJointPosteriorGating() {
    const auto actionCrf = crf::makeActionCrf(CrfWeights<15> {}, 0.0);
    const std::vector<std::tuple<std::size_t, std::size_t, std::size_t>> triples = {
        {4, 5, 6}, {8, 9, 10}, {11, 12, 13}};
    for (const auto& [b, m, e] : triples) {
        std::vector<std::array<float, 15>> em(3);
        em[0][b] = 20.0F;
        em[1][m] = 20.0F;
        em[2][0] = 10.0F;
        const auto path = actionCrf.viterbi(em);
        QCOMPARE(path, (std::vector<std::size_t> {b, m, e}));
    }

    // Joint posterior gate vs independent marginals.
    const crf::LinearChainCrf<2> binCrf(CrfWeights<2> {});
    const std::vector<std::array<float, 2>> binEm = {{0.0F, 0.5F}, {0.0F, 0.5F}, {5.0F, 0.0F}};
    QCOMPARE(binCrf.viterbi(binEm), (std::vector<std::size_t> {1, 1, 0}));
    QCOMPARE(binCrf.gated(binEm, 0.5), (std::vector<std::size_t> {0, 0, 0}));
    QCOMPARE(binCrf.gated(binEm, 0.38), (std::vector<std::size_t> {1, 1, 0}));

    // BIO span gating rejects low-posterior spans independently.
    const auto spanCrf = crf::makeSpanCrf();
    std::array<float, 11> row0 {};
    std::array<float, 11> row1 {};
    row0.fill(-20.0F);
    row1.fill(-20.0F);
    row0[0] = 1.0F;
    row0[7] = 0.8F;
    row1[0] = 0.8F;
    row1[8] = 1.1F;
    QCOMPARE(spanCrf.viterbi({row0, row1}), (std::vector<std::size_t> {7, 8}));
    QCOMPARE(spanCrf.gatedBio({row0, row1}, 0.5), (std::vector<std::size_t> {0, 0}));
    QCOMPARE(spanCrf.gatedBio({row0, row1}, 0.35), (std::vector<std::size_t> {7, 8}));
}

void TestCleanupCore::safetyVetoesAndProtections() {
    QVERIFY(safety::surfaceLocked("--no-verify"));
    QVERIFY(safety::surfaceLocked("useState"));
    QVERIFY(safety::surfaceLocked("x@y.test"));
    QVERIFY(safety::surfaceLocked("https://x.test"));
    QVERIFY(safety::surfaceLocked("main.rs"));
    QVERIFY(safety::surfaceLocked("a_b"));
    QVERIFY(!safety::surfaceLocked("1830"));
    QVERIFY(safety::caseLocked("1830"));

    // Negation protected from unpaired deletion.
    {
        const std::vector<std::string_view> words = {"estimates", "without", "it,", "with", "it"};
        std::vector<Action> actions = {Action::Keep, Action::DeleteFiller, Action::DeleteFiller, Action::Keep,
                                       Action::Keep};
        safety::enforce(words, actions, std::vector<bool>(5, false), ProtectedTerms {});
        QCOMPARE(actions, std::vector<Action>(5, Action::Keep));
    }

    // Paired correction may replace digits; filler cannot.
    {
        const std::vector<std::string_view> words = {"15,", "sorry,", "50"};
        std::vector<Action> actions = {Action::DeleteCorrection, Action::DeleteCorrection, Action::Keep};
        safety::enforce(words, actions, {true, true, false}, ProtectedTerms {});
        QVERIFY(isDelete(actions[0]));
        safety::enforce(words, actions, {false, false, false}, ProtectedTerms {});
        QCOMPARE(actions, std::vector<Action>(3, Action::Keep));
    }

    // Quotative vs filler "like".
    {
        const std::vector<std::string_view> quot = {"she", "was", "like", "we", "should", "wait"};
        std::vector<Action> a = std::vector<Action>(6, Action::Keep);
        a[2] = Action::DeleteFiller;
        safety::enforce(quot, a, std::vector<bool>(6, false), ProtectedTerms {});
        QCOMPARE(a[2], Action::Keep);

        const std::vector<std::string_view> filler = {"it", "was", "like", "super", "flaky"};
        std::vector<Action> b = std::vector<Action>(5, Action::Keep);
        b[2] = Action::DeleteFiller;
        safety::enforce(filler, b, std::vector<bool>(5, false), ProtectedTerms {});
        QCOMPARE(b[2], Action::DeleteFiller);
    }

    // Subordinate "I mean" kept while filler "I mean" deleted.
    {
        const std::vector<std::string_view> words = {"When", "I", "mean", "best", "flight,", "I", "mean", "if"};
        std::vector<Action> a = {Action::Keep, Action::DeleteFiller, Action::DeleteFiller, Action::Keep,
                                 Action::Keep, Action::DeleteFiller, Action::DeleteFiller, Action::Keep};
        safety::enforce(words, a, std::vector<bool>(8, false), ProtectedTerms {});
        QCOMPARE(a[1], Action::Keep);
        QCOMPARE(a[2], Action::Keep);
        QCOMPARE(a[5], Action::DeleteFiller);
        QCOMPARE(a[6], Action::DeleteFiller);
    }

    // All-delete line restores every token.
    {
        const std::vector<std::string_view> words = {"uh", "um"};
        std::vector<Action> a = {Action::DeleteFiller, Action::DeleteFiller};
        const std::size_t restored = safety::enforce(words, a, {false, false}, ProtectedTerms {});
        QCOMPARE(restored, std::size_t {2});
        QCOMPARE(a, (std::vector<Action> {Action::Keep, Action::Keep}));
    }

    // Custom vocabulary protected.
    {
        const ProtectedTerms terms({"ServiceMesh"});
        const std::vector<std::string_view> words = {"replace", "ServiceMesh", "actually.", "So", "plan"};
        std::vector<Action> a = {Action::Keep, Action::DeleteCorrection, Action::DeleteCorrection, Action::Keep,
                                 Action::Keep};
        safety::enforce(words, a, {false, true, true, false, false}, terms);
        QCOMPARE(a[1], Action::Keep);
    }
}

void TestCleanupCore::itnNumbersClocksEmailsAndCode() {
    QCOMPARE(itn::formatNumber({"two", "hundred", "fifty", "dollars"}), std::optional<std::string>("$250"));
    QCOMPARE(itn::formatNumber({"forty", "two", "dollars", "and", "fifty", "cents"}),
             std::optional<std::string>("$42.50"));
    QCOMPARE(itn::formatNumber({"twenty", "five", "percent"}), std::optional<std::string>("25%"));
    QCOMPARE(itn::formatNumber({"eight", "eight", "four", "one"}), std::optional<std::string>("8841"));
    QCOMPARE(itn::formatNumber({"twelve", "oh", "eight"}), std::optional<std::string>("1208"));
    QCOMPARE(itn::formatNumber({"three", "thirty", "pm"}), std::optional<std::string>("3:30 pm"));
    QCOMPARE(itn::formatNumber({"three", "thirty", "pst"}), std::optional<std::string>("3:30 pst"));
    QCOMPARE(itn::formatNumber({"twenty", "first"}), std::optional<std::string>("21st"));
    QCOMPARE(itn::formatNumber({"one", "hundred", "twentieth"}), std::optional<std::string>("120th"));
    QVERIFY(!itn::formatNumber({"five", "second"}).has_value());
    QVERIFY(!itn::formatNumber({"one", "first"}).has_value());
    QVERIFY(!itn::formatNumber({"twenty", "twelfth"}).has_value());
    QCOMPARE(itn::formatUnit({"two", "hundred", "fifty", "milliseconds"}),
             std::optional<std::string>("250 milliseconds"));
    QCOMPARE(itn::formatEmail({"priya", "at", "example", "dot", "com"}),
             std::optional<std::string>("priya@example.com"));
    QCOMPARE(itn::formatUrl({"foo", "dot", "com", "slash", "docs"}), std::optional<std::string>("foo.com/docs"));
    QCOMPARE(itn::formatUrl({"Example", "dot", "com", "slash", "MyFile"}),
             std::optional<std::string>("example.com/MyFile"));
    QCOMPARE(itn::formatUrl({"https", "colon", "slash", "slash", "Example", "dot", "com", "slash", "MyFile"}),
             std::optional<std::string>("https://example.com/MyFile"));
    QCOMPARE(itn::formatCode({"use", "state"}), std::optional<std::string>("useState"));
    QCOMPARE(itn::formatCode({"useState", "dot", "value"}), std::optional<std::string>("useState.value"));
    QCOMPARE(itn::formatCode({"foo", "underscore", "bar"}), std::optional<std::string>("foo_bar"));
    QCOMPARE(itn::formatCode({"src", "slash", "main", "dot", "rs"}), std::optional<std::string>("src/main.rs"));
    QVERIFY(!isUnicodeLetter(0x1680));

    // Clock formatting preserves amounts & versions.
    QCOMPARE(itn::formatClockText("Let's meet at 2.30."), std::string("Let's meet at 2:30."));
    QCOMPARE(itn::formatClockText("at 1830"), std::string("at 18:30"));
    QCOMPARE(itn::formatClockText("from 18 to 20, 30"), std::string("from 18:00 to 20:30"));
    QCOMPARE(itn::formatClockText("Upgrade to version 2.30 today"), std::string("Upgrade to version 2.30 today"));
    QCOMPARE(itn::formatClockText("upgrade from 3.10 to 3.12"), std::string("upgrade from 3.10 to 3.12"));
    QCOMPARE(itn::formatClockText("from 3.10 pm to 4.20 pm"), std::string("from 3:10 pm to 4:20 pm"));
    QCOMPARE(itn::formatClockText("grew by 2.25 million"), std::string("grew by 2.25 million"));
    QCOMPARE(itn::formatClockText("increased by 1.25."), std::string("increased by 1.25."));
    QCOMPARE(itn::formatClockText("around 1200 customers signed up"), std::string("around 1200 customers signed up"));
    QCOMPARE(itn::formatClockText("between 1000 and 1500 requests"), std::string("between 1000 and 1500 requests"));
    QCOMPARE(itn::formatClockText("in 2026"), std::string("in 2026"));
    QCOMPARE(itn::formatUrl({"https://example.com/AbC"}), std::optional<std::string>("https://example.com/AbC"));

    // Mixed-dot emails & alignment.
    QCOMPARE(itn::normalizeMixedDotEmails("Alex.smith at example.com"), std::string("alex.smith@example.com"));
    QCOMPARE(itn::normalizeMixedDotEmails("Check billing.ts at github.com"),
             std::string("Check billing.ts at github.com"));
    QCOMPARE(itn::alignEmailHandles("Hi Elena Morales, email elena.morals@example.com."),
             std::string("Hi Elena Morales, email elena.morales@example.com."));
    const ProtectedTerms protectedEmail({"john.smyth@example.com"});
    QCOMPARE(itn::alignEmailHandles("John Smith uses john.smyth@example.com.", &protectedEmail),
             std::string("John Smith uses john.smyth@example.com."));
}

void TestCleanupCore::configValidationAndBudget() {
    CleanupConfig cfg;
    std::string err;
    QVERIFY2(CleanupConfig::parse(makeMinimalConfigJson(3, 256, "KEEP"), cfg, err), err.c_str());
    QCOMPARE(cfg.schemaVersion, 3u);
    QCOMPARE(cfg.maxSeqLen, std::size_t {256});
    QCOMPARE(cfg.expectedFoldedMatmuls, std::size_t {45});

    // JSON number parsing must ignore decimal-comma locales.
    const char* prevLocale = std::setlocale(LC_NUMERIC, nullptr);
    const std::string savedLocale = prevLocale ? prevLocale : "C";
    if (std::setlocale(LC_NUMERIC, "de_DE.UTF-8") != nullptr) {
        json::Value val;
        QVERIFY2(json::parse("{\"threshold\":0.5}", val, err), err.c_str());
        QVERIFY(val.find("threshold") && val.find("threshold")->asNumber());
        QCOMPARE(*val.find("threshold")->asNumber(), 0.5);
        std::setlocale(LC_NUMERIC, savedLocale.c_str());
    }

    QVERIFY(!CleanupConfig::parse(makeMinimalConfigJson(2, 256, "KEEP"), cfg, err));
    QVERIFY(!CleanupConfig::parse(makeMinimalConfigJson(3, 600, "KEEP"), cfg, err));
    QVERIFY(!CleanupConfig::parse(makeMinimalConfigJson(3, 256, "WRONG"), cfg, err));

    std::array<std::vector<float>, 5> badHeads;
    badHeads[0] = {std::numeric_limits<float>::quiet_NaN()};
    badHeads[1].assign(64, 0.0F);
    badHeads[2].assign(64, 0.0F);
    badHeads[3].assign(4, 0.0F);
    badHeads[4].assign(11, 0.0F);
    std::vector<WordLogits> logits;
    QVERIFY(!WordLogits::fromHeads(badHeads, 1, logits, err));

    QCOMPARE(CleanupBudget::forText("um so we ship"), std::chrono::milliseconds(150));
    QCOMPARE(CleanupBudget::forText("first line\n\nsecond line"), std::chrono::milliseconds(200));
    std::string huge;
    for (int i = 0; i < 2000; ++i) {
        huge += "word ";
    }
    QCOMPARE(CleanupBudget::forText(huge), std::chrono::milliseconds(400));
}

void TestCleanupCore::onnxFolderRejectsMalformedInputs() {
    OnnxFoldResult res;
    std::string err;
    QVERIFY(!foldDynamicQuantizedMatmuls({}, std::nullopt, res, err));
    QVERIFY(!foldDynamicQuantizedMatmuls({0x80, 0x80, 0x80}, std::nullopt, res, err));
    QVERIFY(!foldDynamicQuantizedMatmuls({0x08, 0x01}, std::nullopt, res, err)); // no graph field
}

void TestCleanupCore::realModelParityOptIn() {
    const char* modelDir = std::getenv("TATTLE_CLEANUP_MODEL_DIR");
    if (!modelDir || modelDir[0] == '\0' || !OnnxCleanupEngine::isBackendCompiled()) {
        QSKIP("Set TATTLE_CLEANUP_MODEL_DIR with ONNX Runtime backend enabled to run real-model parity test");
    }

    OnnxCleanupEngine engine;
    std::string err;
    QVERIFY2(engine.load(modelDir, err, nfcNormalize, 4), err.c_str());
    QCOMPARE(engine.foldedMatmuls(), std::size_t {45});

    CleanupOptions opts;
    opts.asr = AsrProfile::Qwen3;
    opts.protectedTerms = ProtectedTerms({"useState", "CloudSync"});

    const auto fillerRes = engine.cleanText("We can, uh, ship today.", opts);
    QVERIFY2(fillerRes.ok, fillerRes.error.c_str());
    QCOMPARE(QString::fromStdString(fillerRes.text), u"We can ship today."_s);

    const auto repairRes = engine.cleanText("Send the report on Tuesday, no wait, Wednesday.", opts);
    QVERIFY2(repairRes.ok, repairRes.error.c_str());
    QCOMPARE(QString::fromStdString(repairRes.text), u"Send the report on Wednesday."_s);

    const auto stutterRes = engine.cleanText("I I need to reschedule.", opts);
    QVERIFY2(stutterRes.ok, stutterRes.error.c_str());
    QCOMPARE(QString::fromStdString(stutterRes.text), u"I need to reschedule."_s);

    const auto protectedRes = engine.cleanText("Keep useState and --no-verify unchanged.", opts);
    QVERIFY2(protectedRes.ok, protectedRes.error.c_str());
    QCOMPARE(QString::fromStdString(protectedRes.text), u"Keep useState and --no-verify unchanged."_s);

    const auto negRes = engine.cleanText("Do not send it.", opts);
    QVERIFY2(negRes.ok, negRes.error.c_str());
    QCOMPARE(QString::fromStdString(negRes.text), u"Do not send it."_s);

    const auto portRes = engine.cleanText("Set the port to 1830.", opts);
    QVERIFY2(portRes.ok, portRes.error.c_str());
    QCOMPARE(QString::fromStdString(portRes.text), u"Set the port to 1830."_s);

    const auto multiRes = engine.cleanText("We can, uh, ship today.\n\nKeep useState unchanged.", opts);
    QVERIFY2(multiRes.ok, multiRes.error.c_str());
    QCOMPARE(QString::fromStdString(multiRes.text), u"We can ship today.\n\nKeep useState unchanged."_s);
}

QTEST_MAIN(TestCleanupCore)
#include "test_cleanup_core.moc"
