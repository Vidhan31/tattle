#include "AbstractLlmClient.h"
#include "CleanupModelManager.h"
#include "CleanupWorker.h"
#include "SettingsManager.h"
#include "TranscriptPostProcessor.h"
#include "TranscriptionResult.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#ifdef TATTLE_HAS_LIBARCHIVE
#include <archive.h>
#include <archive_entry.h>
#endif

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

using namespace Qt::StringLiterals;

namespace {

class FakeLlmClient : public AbstractLlmClient {
    Q_OBJECT
public:
    explicit FakeLlmClient(QObject* parent = nullptr)
        : AbstractLlmClient(parent) { }

    bool isBusy() const override { return m_busy; }
    bool enabled() const override { return m_enabled; }
    void setEnabled(bool enabled) override {
        m_enabled = enabled;
        emit enabledChanged();
    }
    void processText(const QString& rawText) override {
        ++processCount;
        m_lastRaw = rawText;
        if (syncError) {
            emit errorOccurred(u"sync failure"_s, rawText);
            return;
        }
        m_busy = true;
    }
    void cancel() override {
        ++cancelCount;
        m_busy = false;
    }

    bool m_enabled = false;
    bool m_busy = false;
    bool syncError = false;
    int processCount = 0;
    int cancelCount = 0;
    QString m_lastRaw;
};

class FakeCleanupEngine : public tattle::cleanup::CleanupEngine {
public:
    bool loaded = true;
    int delayMs = 0;
    bool returnOk = true;
    std::string outputPrefix = "CLEAN: ";
    std::atomic<int> runCount {0};
    std::atomic<bool> sawCancelled {false};

    bool isLoaded() const noexcept override { return loaded; }
    void unload() override { loaded = false; }

    tattle::cleanup::CleanupDocumentResult cleanText(std::string_view text,
                                                     const tattle::cleanup::CleanupOptions& opts) override {
        runCount.fetch_add(1, std::memory_order_relaxed);
        if (delayMs > 0) {
            const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(delayMs);
            while (std::chrono::steady_clock::now() < end) {
                if (opts.cancelToken && opts.cancelToken->cancelled.load(std::memory_order_acquire)) {
                    sawCancelled.store(true, std::memory_order_release);
                    tattle::cleanup::CleanupDocumentResult res;
                    res.cancelled = true;
                    return res;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        }
        if (opts.cancelToken && opts.cancelToken->cancelled.load(std::memory_order_acquire)) {
            sawCancelled.store(true, std::memory_order_release);
            tattle::cleanup::CleanupDocumentResult res;
            res.cancelled = true;
            return res;
        }
        tattle::cleanup::CleanupDocumentResult res;
        res.ok = returnOk;
        res.text = returnOk ? (outputPrefix + std::string(text)) : std::string();
        res.error = returnOk ? "" : "synthetic failure";
        return res;
    }
};

#ifdef TATTLE_HAS_LIBARCHIVE
QString sha256Hex(const QByteArray& data) {
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex()).toLower();
}

bool writeZip(const QString& zipPath, const QList<std::tuple<QString, QByteArray, mode_t>>& entries) {
    struct archive* a = archive_write_new();
    if (!a) {
        return false;
    }
    archive_write_set_format_zip(a);
    if (archive_write_open_filename(a, QFile::encodeName(zipPath).constData()) != ARCHIVE_OK) {
        archive_write_free(a);
        return false;
    }
    for (const auto& [name, content, type] : entries) {
        struct archive_entry* entry = archive_entry_new();
        archive_entry_set_pathname(entry, name.toUtf8().constData());
        archive_entry_set_size(entry, type == AE_IFREG ? content.size() : 0);
        archive_entry_set_filetype(entry, type);
        archive_entry_set_perm(entry, type == AE_IFDIR ? 0755 : 0644);
        if (type == AE_IFLNK) {
            archive_entry_set_symlink(entry, "/etc/passwd");
        }
        archive_write_header(a, entry);
        if (type == AE_IFREG && !content.isEmpty()) {
            archive_write_data(a, content.constData(), static_cast<std::size_t>(content.size()));
        }
        archive_entry_free(entry);
    }
    archive_write_close(a);
    archive_write_free(a);
    return true;
}
#endif

} // namespace

class TestCleanupIntegration : public QObject {
    Q_OBJECT

private slots:
    void routingRulesMatrix();
    void settingsMigrationAndLegacyDisable();
    void postProcessorLocalSuccessFallbackAndCancel();
    void postProcessorGroqSyncError();
    void postProcessorDeadlineTimeoutDeliversOriginalOnce();
    void archiveExtractionSecurityChecks();
};

void TestCleanupIntegration::routingRulesMatrix() {
    TranscriptionResult engOffline;
    engOffline.text = u"um hello"_s;
    engOffline.isCloud = false;
    engOffline.language = u"en"_s;
    engOffline.languageSource = TranscriptionResult::LanguageSource::ModelEnglishOnly;

    TranscriptionResult unknownOffline = engOffline;
    unknownOffline.language.clear();
    unknownOffline.languageSource = TranscriptionResult::LanguageSource::Unknown;

    TranscriptionResult nonEng = engOffline;
    nonEng.language = u"fr"_s;
    nonEng.languageSource = TranscriptionResult::LanguageSource::Detected;

    TranscriptionResult formatted = engOffline;
    formatted.isCloud = true;
    formatted.alreadyFormatted = true;

    TranscriptionResult engCloud = engOffline;
    engCloud.isCloud = true;

    QCOMPARE(TranscriptPostProcessor::chooseRoute(engOffline, SettingsManager::CleanupMode::Off, true, true),
             TranscriptPostProcessor::Route::Bypass);
    QCOMPARE(TranscriptPostProcessor::chooseRoute(engOffline, SettingsManager::CleanupMode::Local, true, true),
             TranscriptPostProcessor::Route::Local);
    QCOMPARE(TranscriptPostProcessor::chooseRoute(engOffline, SettingsManager::CleanupMode::Local, true, false),
             TranscriptPostProcessor::Route::Bypass);
    QCOMPARE(TranscriptPostProcessor::chooseRoute(unknownOffline, SettingsManager::CleanupMode::Local, true, true),
             TranscriptPostProcessor::Route::Bypass);
    QCOMPARE(TranscriptPostProcessor::chooseRoute(nonEng, SettingsManager::CleanupMode::Local, true, true),
             TranscriptPostProcessor::Route::Bypass);
    QCOMPARE(TranscriptPostProcessor::chooseRoute(formatted, SettingsManager::CleanupMode::Local, true, true),
             TranscriptPostProcessor::Route::Bypass);
    QCOMPARE(TranscriptPostProcessor::chooseRoute(engOffline, SettingsManager::CleanupMode::Groq, true, true),
             TranscriptPostProcessor::Route::Bypass);
    QCOMPARE(TranscriptPostProcessor::chooseRoute(engCloud, SettingsManager::CleanupMode::Groq, true, true),
             TranscriptPostProcessor::Route::Groq);
    QCOMPARE(TranscriptPostProcessor::chooseRoute(formatted, SettingsManager::CleanupMode::Groq, true, true),
             TranscriptPostProcessor::Route::Bypass);
    QCOMPARE(TranscriptPostProcessor::chooseRoute(engCloud, SettingsManager::CleanupMode::Local, true, true),
             TranscriptPostProcessor::Route::Local);
}

void TestCleanupIntegration::settingsMigrationAndLegacyDisable() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    QSettings().clear();
    QSettings().sync();

    {
        QSettings s;
        s.setValue(SettingsKeys::kGroqLlmEnabled.toString(), true);
        s.sync();
    }

    SettingsManager mgr;
    QCOMPARE(mgr.speechConfig().cleanupMode, SettingsManager::CleanupMode::Groq);
    QVERIFY(mgr.llmConfig().enabled);

    mgr.setCleanupMode(SettingsManager::CleanupMode::Local);
    QCOMPARE(mgr.speechConfig().cleanupMode, SettingsManager::CleanupMode::Local);
    QVERIFY(!mgr.llmConfig().enabled);

    // Legacy disable-Groq write must leave Local intact.
    mgr.setLlmEnabled(false);
    QCOMPARE(mgr.speechConfig().cleanupMode, SettingsManager::CleanupMode::Local);
}

void TestCleanupIntegration::postProcessorLocalSuccessFallbackAndCancel() {
    CleanupWorker worker;
    FakeCleanupEngine* rawEngine = nullptr;
    worker.setEngineFactory([&]() {
        auto eng = std::make_unique<FakeCleanupEngine>();
        rawEngine = eng.get();
        return eng;
    });
    QSignalSpy readySpy(&worker, &CleanupWorker::stateChanged);
    worker.warmUp(u"/fake"_s);
    QTRY_COMPARE(worker.state(), CleanupWorker::State::Ready);

    FakeLlmClient llm;
    TranscriptPostProcessor pp;
    pp.setLlmClient(&llm);
    pp.setCleanupWorker(&worker);

    QSignalSpy doneSpy(&pp, &TranscriptPostProcessor::finished);

    TranscriptionResult input;
    input.text = u"um ship it"_s;
    input.language = u"en-US"_s;
    input.languageSource = TranscriptionResult::LanguageSource::UserSelected;

    QVERIFY(pp.process(input, SettingsManager::CleanupMode::Local));
    QTRY_COMPARE(doneSpy.count(), 1);
    QCOMPARE(doneSpy.first().at(0).toString(), u"CLEAN: um ship it"_s);
    QCOMPARE(doneSpy.first().at(1).toBool(), false);
    QCOMPARE(llm.processCount, 0);

    // Local failure must fall back to original text and never invoke Groq.
    doneSpy.clear();
    rawEngine->returnOk = false;
    QVERIFY(pp.process(input, SettingsManager::CleanupMode::Local));
    QTRY_COMPARE(doneSpy.count(), 1);
    QCOMPARE(doneSpy.first().at(0).toString(), u"um ship it"_s);
    QCOMPARE(doneSpy.first().at(1).toBool(), true);
    QCOMPARE(llm.processCount, 0);

    // Silent cancel delivers nothing.
    doneSpy.clear();
    rawEngine->returnOk = true;
    rawEngine->delayMs = 100;
    QVERIFY(pp.process(input, SettingsManager::CleanupMode::Local));
    pp.cancelSilent();
    QTest::qWait(150);
    QCOMPARE(doneSpy.count(), 0);
}

void TestCleanupIntegration::postProcessorGroqSyncError() {
    FakeLlmClient llm;
    llm.syncError = true;
    TranscriptPostProcessor pp;
    pp.setLlmClient(&llm);

    QSignalSpy doneSpy(&pp, &TranscriptPostProcessor::finished);
    TranscriptionResult input;
    input.text = u"raw cloud text"_s;
    input.isCloud = true;

    QVERIFY(pp.process(input, SettingsManager::CleanupMode::Groq));
    QCOMPARE(doneSpy.count(), 1);
    QCOMPARE(doneSpy.first().at(0).toString(), u"raw cloud text"_s);
    QCOMPARE(doneSpy.first().at(1).toBool(), true);
    QCOMPARE(doneSpy.first().at(2).toString(), u"sync failure"_s);
    QVERIFY(!pp.hasPending());
}

void TestCleanupIntegration::postProcessorDeadlineTimeoutDeliversOriginalOnce() {
    CleanupWorker worker;
    FakeCleanupEngine* rawEngine = nullptr;
    worker.setEngineFactory([&]() {
        auto eng = std::make_unique<FakeCleanupEngine>();
        eng->delayMs = 400;
        rawEngine = eng.get();
        return eng;
    });
    worker.warmUp(u"/fake"_s);
    QTRY_COMPARE(worker.state(), CleanupWorker::State::Ready);

    TranscriptPostProcessor pp;
    pp.setCleanupWorker(&worker);
    QSignalSpy doneSpy(&pp, &TranscriptPostProcessor::finished);

    TranscriptionResult input;
    input.text = u"slow sentence"_s;
    input.language = u"en"_s;
    input.languageSource = TranscriptionResult::LanguageSource::Detected;

    QVERIFY(pp.process(input, SettingsManager::CleanupMode::Local));
    QTRY_COMPARE_WITH_TIMEOUT(doneSpy.count(), 1, 1000);
    QCOMPARE(doneSpy.first().at(0).toString(), u"slow sentence"_s);
    QCOMPARE(doneSpy.first().at(1).toBool(), true);

    QTest::qWait(450);
    QCOMPARE(doneSpy.count(), 1); // no duplicate delivery after timeout
    QVERIFY(rawEngine->sawCancelled.load(std::memory_order_acquire));
}

void TestCleanupIntegration::archiveExtractionSecurityChecks() {
#ifndef TATTLE_HAS_LIBARCHIVE
    QSKIP("libarchive not enabled");
#else
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QByteArray payload = "hello cleanup";
    const QString zipOk = dir.filePath(u"ok.zip"_s);
    QVERIFY(writeZip(zipOk, {{u"cleanup-v3/"_s, {}, AE_IFDIR}, {u"cleanup-v3/runtime.json"_s, payload, AE_IFREG}}));

    QFile zf(zipOk);
    QVERIFY(zf.open(QIODevice::ReadOnly));
    const QByteArray zipBytes = zf.readAll();
    zf.close();

    const QList<CleanupModelManager::ManifestMember> manifest = {
        {.archivePath = u"cleanup-v3/runtime.json"_s,
         .fileName = u"runtime.json"_s,
         .sizeBytes = payload.size(),
         .sha256Hex = sha256Hex(payload)},
    };

    QString err;
    const QString stageOk = dir.filePath(u"stage_ok"_s);
    QVERIFY2(CleanupModelManager::extractAndVerifyArchive(zipOk, stageOk, sha256Hex(zipBytes), zipBytes.size(),
                                                          manifest, err),
             qPrintable(err));
    QVERIFY(QFile::exists(stageOk + u"/runtime.json"_s));

    // Wrong archive hash fails closed.
    QVERIFY(!CleanupModelManager::extractAndVerifyArchive(zipOk, dir.filePath(u"stage_badhash"_s),
                                                          QString(64, QLatin1Char('0')), zipBytes.size(), manifest,
                                                          err));

    // Traversal entry fails closed.
    const QString zipTraversal = dir.filePath(u"trav.zip"_s);
    QVERIFY(writeZip(zipTraversal, {{u"../evil"_s, payload, AE_IFREG}}));
    QVERIFY(!CleanupModelManager::extractAndVerifyArchive(zipTraversal, dir.filePath(u"stage_trav"_s), {}, 0, manifest,
                                                          err));

    // Symlink entry fails closed.
    const QString zipSym = dir.filePath(u"sym.zip"_s);
    QVERIFY(writeZip(zipSym, {{u"cleanup-v3/runtime.json"_s, {}, AE_IFLNK}}));
    QVERIFY(
        !CleanupModelManager::extractAndVerifyArchive(zipSym, dir.filePath(u"stage_sym"_s), {}, 0, manifest, err));

    // Extra unexpected entry fails closed.
    const QString zipExtra = dir.filePath(u"extra.zip"_s);
    QVERIFY(writeZip(zipExtra, {{u"cleanup-v3/runtime.json"_s, payload, AE_IFREG},
                                {u"cleanup-v3/extra.bin"_s, payload, AE_IFREG}}));
    QVERIFY(
        !CleanupModelManager::extractAndVerifyArchive(zipExtra, dir.filePath(u"stage_extra"_s), {}, 0, manifest, err));

    // Duplicate entry fails closed.
    const QString zipDup = dir.filePath(u"dup.zip"_s);
    QVERIFY(writeZip(zipDup, {{u"cleanup-v3/runtime.json"_s, payload, AE_IFREG},
                              {u"cleanup-v3/runtime.json"_s, payload, AE_IFREG}}));
    QVERIFY(
        !CleanupModelManager::extractAndVerifyArchive(zipDup, dir.filePath(u"stage_dup"_s), {}, 0, manifest, err));
#endif
}

QTEST_MAIN(TestCleanupIntegration)
#include "test_cleanup_integration.moc"
