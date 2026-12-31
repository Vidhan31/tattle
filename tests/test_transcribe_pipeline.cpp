#include <QAudioFormat>
#include <QBuffer>
#include <QByteArray>
#include <QCoreApplication>
#include <QDataStream>
#include <QFile>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include "common/SettingsKeys.h"
#include "ModelService.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include "TranscribeModelManager.h"
#include "TranscribeSttClient.h"
#include "TranscribeWorker.h"
#include "TranscriptPostProcessor.h"
#include "WavDecoder.h"

#include <cmath>
#include <numbers>
#include <vector>

using namespace Qt::StringLiterals;

namespace {
QByteArray createWav(uint32_t sampleRate, uint16_t numChannels, uint16_t bitsPerSample, uint16_t audioFormat,
                     const QByteArray& pcmData) {
    const uint32_t dataSize = static_cast<uint32_t>(pcmData.size());
    const uint32_t fileSize = 36 + dataSize;
    const uint16_t blockAlign = numChannels * (bitsPerSample / 8);
    const uint32_t byteRate = sampleRate * blockAlign;

    QByteArray wav;
    wav.reserve(44 + pcmData.size());
    QDataStream stream(&wav, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);

    stream.writeRawData("RIFF", 4);
    stream << fileSize;
    stream.writeRawData("WAVE", 4);

    stream.writeRawData("fmt ", 4);
    stream << quint32(16);
    stream << audioFormat;
    stream << numChannels;
    stream << sampleRate;
    stream << byteRate;
    stream << blockAlign;
    stream << bitsPerSample;

    stream.writeRawData("data", 4);
    stream << dataSize;

    wav.append(pcmData);
    return wav;
}
} // namespace

class TestTranscribePipeline : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(u"TattleTest"_s);
        QCoreApplication::setApplicationName(u"TattleTest_TranscribePipeline"_s);
        QSettings().clear();
        QSettings().sync();
    }

    void cleanupTestCase() {
        QSettings().clear();
        QSettings().sync();
        QStandardPaths::setTestModeEnabled(false);
    }

    void cleanup() {
        QSettings().clear();
        QSettings().sync();
    }

    void testAudioResampling_48kFloatTo16kMono() {
        constexpr int sampleRate = 48000;
        constexpr int frameCount = 48000;
        QByteArray pcm;
        pcm.resize(frameCount * sizeof(float));
        auto* floatPtr = reinterpret_cast<float*>(pcm.data());

        for (int i = 0; i < frameCount; ++i) {
            floatPtr[i] = 0.5f * std::sin(2.0f * std::numbers::pi_v<float> * 440.0f * i / sampleRate);
        }

        const QByteArray wav = createWav(sampleRate, 1, 32, 3, pcm);
        std::vector<float> pcmf32;
        const bool success = WavDecoder::decode(wav, pcmf32);

        QVERIFY(success);
        QVERIFY(std::abs(static_cast<int>(pcmf32.size()) - 16000) <= 5);

        for (float s : pcmf32) {
            QVERIFY(s >= -1.05f && s <= 1.05f);
        }
    }

    void testAudioResampling_44kStereoTo16kMono() {
        constexpr int sampleRate = 44100;
        constexpr int frameCount = 44100;
        QByteArray pcm;
        pcm.resize(frameCount * 2 * sizeof(int16_t));
        auto* shortPtr = reinterpret_cast<int16_t*>(pcm.data());

        for (int i = 0; i < frameCount; ++i) {
            const int16_t val = static_cast<int16_t>(16000.0f * std::sin(2.0f * std::numbers::pi_v<float> * 440.0f * i / sampleRate));
            shortPtr[2 * i] = val;
            shortPtr[2 * i + 1] = val;
        }

        const QByteArray wav = createWav(sampleRate, 2, 16, 1, pcm);
        std::vector<float> pcmf32;
        const bool success = WavDecoder::decode(wav, pcmf32);

        QVERIFY(success);
        QVERIFY(std::abs(static_cast<int>(pcmf32.size()) - 16000) <= 10);

        for (float s : pcmf32) {
            QVERIFY(s >= -1.05f && s <= 1.05f);
        }
    }

    void testAudioResampling_48kInt32To16kMono() {
        constexpr int sampleRate = 48000;
        constexpr int frameCount = 48000;
        QByteArray pcm;
        pcm.resize(frameCount * sizeof(int32_t));
        auto* intPtr = reinterpret_cast<int32_t*>(pcm.data());

        for (int i = 0; i < frameCount; ++i) {
            intPtr[i] = static_cast<int32_t>(1000000000.0f * std::sin(2.0f * std::numbers::pi_v<float> * 440.0f * i / sampleRate));
        }

        const QByteArray wav = createWav(sampleRate, 1, 32, 1, pcm);
        std::vector<float> pcmf32;
        const bool success = WavDecoder::decode(wav, pcmf32);

        QVERIFY(success);
        QVERIFY(std::abs(static_cast<int>(pcmf32.size()) - 16000) <= 5);
    }

    void testAudioPassthrough_16kInt16Mono() {
        constexpr int sampleRate = 16000;
        constexpr int frameCount = 16000;
        QByteArray pcm;
        pcm.resize(frameCount * sizeof(int16_t));
        auto* shortPtr = reinterpret_cast<int16_t*>(pcm.data());

        for (int i = 0; i < frameCount; ++i) {
            shortPtr[i] = static_cast<int16_t>(16000.0f * std::sin(2.0f * std::numbers::pi_v<float> * 440.0f * i / sampleRate));
        }

        const QByteArray wav = createWav(sampleRate, 1, 16, 1, pcm);
        std::vector<float> pcmf32;
        const bool success = WavDecoder::decode(wav, pcmf32);

        QVERIFY(success);
        QCOMPARE(static_cast<int>(pcmf32.size()), 16000);
    }

    void testAudioResampling_8BitUnsignedTo16kMono() {
        constexpr int sampleRate = 22050;
        constexpr int frameCount = 22050;
        QByteArray pcm;
        pcm.resize(frameCount);
        auto* u8Ptr = reinterpret_cast<uint8_t*>(pcm.data());

        for (int i = 0; i < frameCount; ++i) {
            const float sineVal = std::sin(2.0f * std::numbers::pi_v<float> * 440.0f * i / sampleRate);
            u8Ptr[i] = static_cast<uint8_t>(std::clamp(128.0f + 100.0f * sineVal, 0.0f, 255.0f));
        }

        const QByteArray wav = createWav(sampleRate, 1, 8, 1, pcm);
        std::vector<float> pcmf32;
        const bool success = WavDecoder::decode(wav, pcmf32);

        QVERIFY(success);
        QVERIFY(std::abs(static_cast<int>(pcmf32.size()) - 16000) <= 10);
        for (float s : pcmf32) {
            QVERIFY(s >= -1.05f && s <= 1.05f);
        }
    }

    void testWavDecoder_CustomTargetSampleRate() {
        constexpr int sampleRate = 48000;
        constexpr int frameCount = 48000;
        QByteArray pcm;
        pcm.resize(frameCount * sizeof(int16_t));
        auto* shortPtr = reinterpret_cast<int16_t*>(pcm.data());

        for (int i = 0; i < frameCount; ++i) {
            shortPtr[i] = static_cast<int16_t>(16000.0f * std::sin(2.0f * std::numbers::pi_v<float> * 440.0f * i / sampleRate));
        }

        const QByteArray wav = createWav(sampleRate, 1, 16, 1, pcm);
        std::vector<float> pcmf32;
        const bool success = WavDecoder::decode(wav, pcmf32, 24000);

        QVERIFY(success);
        QVERIFY(std::abs(static_cast<int>(pcmf32.size()) - 24000) <= 5);
    }

    void testWavDecoder_InvalidAndTruncated() {
        std::vector<float> pcmf32;

        QVERIFY(!WavDecoder::decode(QByteArray(), pcmf32));
        QVERIFY(!WavDecoder::decode(QByteArray("RIFF1234"), pcmf32));
        QVERIFY(!WavDecoder::decode(QByteArray("NOT_A_WAV_HEADER_DATA_STREAM"), pcmf32));

        const QByteArray validHeaderWav = createWav(16000, 1, 16, 1, QByteArray(320, 0));
        QVERIFY(!WavDecoder::decode(validHeaderWav, pcmf32, 0));
    }

    void testModelSelectionSynchronization() {
        TranscribeModelManager manager;
        TranscribeSttClient client;

        client.setModelManager(&manager);

        const QString initialId = manager.selectedModelId();
        QVERIFY(!initialId.isEmpty());
        QCOMPARE(client.modelPath(), manager.selectedModelPath());

        QVERIFY(!client.isModelLoaded());
        QVERIFY(!client.isReady());

        if (manager.rowCount() > 1) {
            const QString secondId = manager.data(manager.index(1), TranscribeModelManager::IdRole).toString();
            manager.setSelectedModelId(secondId);
            QCOMPARE(manager.selectedModelId(), secondId);
            QCOMPARE(client.modelPath(), manager.selectedModelPath());
        }
    }

#ifdef TATTLE_HAS_TINYASR
    void testCorruptTinyAsrModelReportsLoadError() {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        QFile model(directory.filePath(u"broken.tzf.gz"_s));
        QVERIFY(model.open(QIODevice::WriteOnly));
        QCOMPARE(model.write("not a gzip file"), 15);
        model.close();

        TranscribeWorker worker;
        QSignalSpy loaded(&worker, &TranscribeWorker::modelLoaded);
        worker.loadModel(1, model.fileName());
        QCOMPARE(loaded.count(), 1);
        QVERIFY(!loaded.first().at(2).toBool());
        QVERIFY(loaded.first().at(3).toString().contains(u"TinyASR"_s));
    }
#endif

    void testStaleModelLoadHandling() {
        TranscribeSttClient client;

        QVERIFY(!client.isModelLoaded());
        QVERIFY(client.loadedModelPath().isEmpty());

        client.loadModel(u"/nonexistent/dummy/model.gguf"_s);
        QVERIFY(!client.isModelLoaded());
        QVERIFY(client.loadedModelPath().isEmpty());

        client.unloadModel();
        QVERIFY(!client.isModelLoaded());
        QVERIFY(client.loadedModelPath().isEmpty());
    }

    void testCheckModelStatusLoadsUnloadedModel() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        TranscribeModelManager manager;
        manager.setModelsDirectory(tempDir.path());

        const QString modelFile = tempDir.path() + u"/whisper-base.en-Q8_0.gguf"_s;
        QFile f(modelFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("mock model content");
        f.close();

        manager.scanInstalledModels();
        manager.setSelectedModelId(u"whisper-base.en"_s);
        QVERIFY(manager.isSelectedModelInstalled());

        TranscribeSttClient client;
        client.setModelManager(&manager);
        QVERIFY(client.isModelInstalled());

        QSignalSpy spy(&client, &TranscribeSttClient::requestLoadModel);
        client.checkModelStatus();
        QCOMPARE(spy.count(), 0);

        client.activate();
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.first().at(1).toString(), modelFile);

        client.unloadModel();
        spy.clear();
        client.checkModelStatus();
        QCOMPARE(spy.count(), 0);

        client.loadModel();
        QCOMPARE(spy.count(), 1);
    }

    void testModelSelectionDuringPendingLoad() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        TranscribeModelManager manager;
        manager.setModelsDirectory(tempDir.path());

        const QString modelFileA = tempDir.path() + u"/whisper-base.en-Q8_0.gguf"_s;
        QFile fa(modelFileA);
        QVERIFY(fa.open(QIODevice::WriteOnly));
        fa.write("model A");
        fa.close();

        const QString modelFileB = tempDir.path() + u"/whisper-tiny.en-Q8_0.gguf"_s;
        QFile fb(modelFileB);
        QVERIFY(fb.open(QIODevice::WriteOnly));
        fb.write("model B");
        fb.close();

        manager.scanInstalledModels();
        manager.setSelectedModelId(u"whisper-base.en"_s);

        TranscribeSttClient client;
        client.setModelManager(&manager);
        client.activate();

        QSignalSpy spy(&client, &TranscribeSttClient::requestLoadModel);
        QCOMPARE(client.modelPath(), modelFileA);

        manager.setSelectedModelId(u"whisper-tiny.en"_s);
        QVERIFY(spy.count() >= 1);
        QCOMPARE(spy.last().at(1).toString(), modelFileB);
    }

    void testUnloadDoesNotEraseNewerLoad() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString modelFile = tempDir.path() + u"/whisper-tiny.en-Q8_0.gguf"_s;
        QFile f(modelFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("model content");
        f.close();

        TranscribeSttClient client;
        client.unloadModel();

        QSignalSpy spy(&client, &TranscribeSttClient::requestLoadModel);
        client.loadModel(modelFile);
        QCOMPARE(spy.count(), 1);
        const uint64_t loadId = spy.first().at(0).toULongLong();
        QVERIFY(loadId > 0);

        QMetaObject::invokeMethod(&client, "onWorkerModelUnloaded", Q_ARG(uint64_t, 9999));

        QMetaObject::invokeMethod(&client, "onWorkerModelLoaded", Q_ARG(uint64_t, loadId), Q_ARG(QString, modelFile),
                                  Q_ARG(bool, true), Q_ARG(QString, QString()), Q_ARG(QString, u"CPU"_s));
        QVERIFY(client.isModelLoaded());
        QCOMPARE(client.loadedModelPath(), modelFile);
        client.loadModel(modelFile);
        const auto nextId = spy.last().at(0).toULongLong();
        const OfflineCapabilities limited {.maxAudioMs = 47500};
        QVERIFY(QMetaObject::invokeMethod(&client, "onWorkerModelLoaded", Q_ARG(uint64_t, nextId),
                                          Q_ARG(QString, modelFile), Q_ARG(bool, true), Q_ARG(QString, QString()),
                                          Q_ARG(QString, u"CPU"_s), Q_ARG(OfflineCapabilities, limited)));
        QCOMPARE(client.maxAudioDuration().value_or(std::chrono::milliseconds(0)), std::chrono::milliseconds(47500));
        client.unloadModel();
        QVERIFY(!client.maxAudioDuration().has_value());
    }

    void testFailedLoadDoesNotRepeatForever() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        TranscribeModelManager manager;
        manager.setModelsDirectory(tempDir.path());

        const QString modelFile = tempDir.path() + u"/whisper-tiny.en-Q8_0.gguf"_s;
        QFile f(modelFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("invalid content");
        f.close();

        manager.scanInstalledModels();
        manager.setSelectedModelId(u"whisper-tiny.en"_s);

        TranscribeSttClient client;
        client.setModelManager(&manager);
        QSignalSpy spy(&client, &TranscribeSttClient::requestLoadModel);
        client.activate();
        QCOMPARE(spy.count(), 1);
        const uint64_t loadId = spy.first().at(0).toULongLong();

        QMetaObject::invokeMethod(&client, "onWorkerModelLoaded", Q_ARG(uint64_t, loadId), Q_ARG(QString, modelFile),
                                  Q_ARG(bool, false), Q_ARG(QString, u"Corrupt model"_s), Q_ARG(QString, QString()));

        QCOMPARE(spy.count(), 1);
        QVERIFY(!client.isModelLoaded());
    }

    void testLoadRetryAfterUnload() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString modelFile = tempDir.path() + u"/whisper-tiny.en-Q8_0.gguf"_s;
        QFile f(modelFile);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("content");
        f.close();

        TranscribeSttClient client;
        QSignalSpy spy(&client, &TranscribeSttClient::requestLoadModel);

        client.loadModel(modelFile);
        QCOMPARE(spy.count(), 1);
        const uint64_t firstLoadId = spy.first().at(0).toULongLong();

        client.loadModel(modelFile);
        QCOMPARE(spy.count(), 2);
        const uint64_t secondLoadId = spy.at(1).at(0).toULongLong();
        QVERIFY(secondLoadId > firstLoadId);

        TranscribeWorker worker;
        worker.cancel(0);
        QSignalSpy workerSpy(&worker, &TranscribeWorker::modelLoaded);
        worker.loadModel(secondLoadId, modelFile, false);
        QCOMPARE(workerSpy.count(), 1);
        QCOMPARE(workerSpy.first().at(0).toULongLong(), secondLoadId);
    }

    void testWorkerAbortLogic() {
        TranscribeWorker worker;

        QVERIFY(!worker.isAborted(1));
        QVERIFY(!worker.isAborted(0));
        QVERIFY(!worker.isLoadAborted(1));
        QVERIFY(!worker.isLoadAborted(0));

        worker.cancel(42);
        QVERIFY(worker.isAborted(42));
        QVERIFY(worker.isAborted(10));
        QVERIFY(!worker.isAborted(50));
        QVERIFY(!worker.isAborted(0));
        QVERIFY(!worker.isLoadAborted(1));

        worker.cancelLoad(5);
        QVERIFY(worker.isLoadAborted(5));
        QVERIFY(worker.isLoadAborted(2));
        QVERIFY(!worker.isLoadAborted(10));
        QVERIFY(!worker.isLoadAborted(0));

        worker.cancel(0);
        QVERIFY(worker.isAborted(0));
        QVERIFY(worker.isAborted(100));
        QVERIFY(worker.isLoadAborted(0));
        QVERIFY(worker.isLoadAborted(100));

        worker.resetAbort();
        QVERIFY(!worker.isAborted(0));
        QVERIFY(!worker.isLoadAborted(0));
        QVERIFY(worker.isAborted(42));
        QVERIFY(worker.isLoadAborted(5));
        QVERIFY(!worker.isAborted(50));
        QVERIFY(!worker.isLoadAborted(10));
    }

    void testVulkanSupportReporting() {
        TranscribeSttClient client;
#if defined(GGML_USE_VULKAN)
        QVERIFY(client.isVulkanSupported());
#else
        QVERIFY(!client.isVulkanSupported());
#endif
    }

    void testClientLifecycleAndGracefulShutdown() {
        for (int i = 0; i < 3; ++i) {
            auto client = std::make_unique<TranscribeSttClient>();
            client->loadModel(u"/tmp/nonexistent_test_model.gguf"_s);
            client->cancel();
        }
    }

    void testCohereDispatchMetadataAndPostProcessRouting() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString coherePath = tempDir.path() + u"/cohere-transcribe-2.0-nano-Q8_0.gguf"_s;
        const QString whisperPath = tempDir.path() + u"/whisper-tiny.en-Q8_0.gguf"_s;
        const QString multilingualPath = tempDir.filePath(u"whisper-tiny-Q8_0.gguf"_s);
        for (const QString& path : {coherePath, whisperPath, multilingualPath}) {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("GGUFmock");
            f.close();
        }

        TranscribeModelManager manager;
        manager.setModelsDirectory(tempDir.path());
        manager.scanInstalledModels();
        manager.setSelectedModelId(u"cohere-transcribe-2.0-nano"_s);

        TranscribeSttClient client;
        client.setModelManager(&manager);

        const auto markLoaded = [&](const QString& path, const OfflineCapabilities& capabilities) {
            QSignalSpy loadSpy(&client, &TranscribeSttClient::requestLoadModel);
            client.loadModel(path);
            QCOMPARE(loadSpy.count(), 1);
            const uint64_t loadId = loadSpy.first().at(0).toULongLong();
            QMetaObject::invokeMethod(&client, "onWorkerModelLoaded", Q_ARG(uint64_t, loadId), Q_ARG(QString, path),
                                      Q_ARG(bool, true), Q_ARG(QString, QString()), Q_ARG(QString, u"CPU"_s),
                                      Q_ARG(OfflineCapabilities, capabilities));
            QVERIFY(client.isReady());
        };

        markLoaded(coherePath, {.languages = {u"en"_s, u"fr"_s}, .supportsTranscriptStyle = true});

        const QByteArray wav = createWav(16000, 1, 16, 1, QByteArray(3200, 0));
        QSignalSpy reqSpy(&client, &TranscribeSttClient::requestTranscribe);
        QSignalSpy readySpy(&client, &TranscribeSttClient::transcriptionReady);

        const auto runCase = [&](const QString& settingLang, const QString& settingStyle,
                                 const QString& expectedLang, const QString& expectedStyle,
                                 const QString& text) -> TranscriptionResult {
            QSettings settings;
            settings.setValue(SettingsKeys::kCohereLanguage.toString(), settingLang);
            settings.setValue(SettingsKeys::kCohereTranscriptStyle.toString(), settingStyle);
            settings.sync();

            reqSpy.clear();
            readySpy.clear();
            client.transcribe(wav);
            if (!QTest::qVerify(reqSpy.count() == 1, "reqSpy.count() == 1", "requestTranscribe not emitted", __FILE__,
                                __LINE__)) {
                return {};
            }
            const uint64_t reqId = reqSpy.first().at(0).toULongLong();
            const QString dispatchedLang = reqSpy.first().at(2).toString();
            const QString dispatchedStyle = reqSpy.first().at(4).toString();
            QTest::qCompare(dispatchedLang, expectedLang, "dispatchedLang", "expectedLang", __FILE__, __LINE__);
            QTest::qCompare(dispatchedStyle, expectedStyle, "dispatchedStyle", "expectedStyle", __FILE__, __LINE__);

            QMetaObject::invokeMethod(&client, "onWorkerTranscriptionFinished", Q_ARG(uint64_t, reqId),
                                      Q_ARG(QString, text), Q_ARG(QString, QString()));
            if (!QTest::qVerify(readySpy.count() == 1, "readySpy.count() == 1", "transcriptionReady not emitted",
                                __FILE__, __LINE__)) {
                return {};
            }
            return client.lastTranscriptionResult();
        };

        const TranscriptionResult autoVerbatim = runCase(u"auto"_s, u"verbatim"_s, QString(), u"verbatim"_s, u"um hi"_s);
        QCOMPARE(autoVerbatim.language, QString());
        QCOMPARE(autoVerbatim.languageSource, TranscriptionResult::LanguageSource::Unknown);
        QVERIFY(!autoVerbatim.alreadyFormatted);
        QCOMPARE(TranscriptPostProcessor::chooseRoute(autoVerbatim, SettingsManager::CleanupMode::Local, false, true),
                 TranscriptPostProcessor::Route::Bypass);

        const TranscriptionResult enVerbatim = runCase(u"en"_s, u"verbatim"_s, u"en"_s, u"verbatim"_s, u"um hi"_s);
        QCOMPARE(enVerbatim.language, u"en"_s);
        QCOMPARE(enVerbatim.languageSource, TranscriptionResult::LanguageSource::UserSelected);
        QVERIFY(!enVerbatim.alreadyFormatted);
        QVERIFY(enVerbatim.isEstablishedEnglish());
        QCOMPARE(TranscriptPostProcessor::chooseRoute(enVerbatim, SettingsManager::CleanupMode::Local, false, true),
                 TranscriptPostProcessor::Route::Local);

        const TranscriptionResult enClean = runCase(u"en"_s, u"clean"_s, u"en"_s, u"clean"_s, u"Hi."_s);
        QCOMPARE(enClean.language, u"en"_s);
        QCOMPARE(enClean.languageSource, TranscriptionResult::LanguageSource::UserSelected);
        QVERIFY(enClean.alreadyFormatted);
        QCOMPARE(TranscriptPostProcessor::chooseRoute(enClean, SettingsManager::CleanupMode::Local, false, true),
                 TranscriptPostProcessor::Route::Bypass);

        const TranscriptionResult frVerbatim = runCase(u"fr"_s, u"verbatim"_s, u"fr"_s, u"verbatim"_s, u"bonjour"_s);
        QCOMPARE(frVerbatim.language, u"fr"_s);
        QCOMPARE(frVerbatim.languageSource, TranscriptionResult::LanguageSource::UserSelected);
        QVERIFY(!frVerbatim.isEstablishedEnglish());
        QCOMPARE(TranscriptPostProcessor::chooseRoute(frVerbatim, SettingsManager::CleanupMode::Local, false, true),
                 TranscriptPostProcessor::Route::Bypass);

        const TranscriptionResult unsupportedLang =
            runCase(u"hi"_s, u"invalid"_s, QString(), u"verbatim"_s, u"hello"_s);
        QCOMPARE(unsupportedLang.language, QString());
        QCOMPARE(unsupportedLang.languageSource, TranscriptionResult::LanguageSource::Unknown);
        QVERIFY(!unsupportedLang.alreadyFormatted);
        const auto absent = runCase(u"de"_s, u"clean"_s, {}, u"clean"_s, u"hello"_s);
        QCOMPARE(absent.languageSource, TranscriptionResult::LanguageSource::Unknown);

        // Stale completion from an older request ID must be ignored.
        readySpy.clear();
        client.transcribe(wav);
        const uint64_t activeReqId = reqSpy.last().at(0).toULongLong();
        QMetaObject::invokeMethod(&client, "onWorkerTranscriptionFinished", Q_ARG(uint64_t, activeReqId - 1),
                                  Q_ARG(QString, u"stale text"_s), Q_ARG(QString, u"fr"_s));
        QCOMPARE(readySpy.count(), 0);
        QCOMPARE(client.lastTranscriptionResult().text, u"hello"_s);
        client.cancel();

        // Switching from Cohere Clean (en) to Whisper English-only must reset Cohere dispatch flags.
        manager.setSelectedModelId(u"whisper-tiny.en"_s);
        markLoaded(whisperPath, {});
        reqSpy.clear();
        readySpy.clear();
        client.transcribe(wav);
        QCOMPARE(reqSpy.count(), 1);
        QCOMPARE(reqSpy.first().at(2).toString(), QString());
        QCOMPARE(reqSpy.first().at(4).toString(), QString());
        const uint64_t whisperReqId = reqSpy.first().at(0).toULongLong();
        QMetaObject::invokeMethod(&client, "onWorkerTranscriptionFinished", Q_ARG(uint64_t, whisperReqId),
                                  Q_ARG(QString, u"um test"_s), Q_ARG(QString, QString()));
        const TranscriptionResult whisperRes = client.lastTranscriptionResult();
        QCOMPARE(whisperRes.language, u"en"_s);
        QCOMPARE(whisperRes.languageSource, TranscriptionResult::LanguageSource::ModelEnglishOnly);
        QVERIFY(!whisperRes.alreadyFormatted);

        manager.setSelectedModelId(u"whisper-tiny"_s);
        markLoaded(multilingualPath, {.languages = {u"en"_s, u"hi"_s}});
        ModelService service;
        service.setModelManager(&manager);
        service.setTranscribeClient(&client);
        const auto catalog = QJsonDocument::fromJson(service.modelCatalogJson().toUtf8()).array();
        QStringList options;
        for (const auto& entry : catalog) {
            const auto model = entry.toObject();
            if (model.value(u"isSelected"_s).toBool()) {
                options = model.value(u"languageHints"_s).toVariant().toStringList();
            }
        }
        QCOMPARE(options, QStringList({u"en"_s, u"hi"_s}));
        QSettings().setValue(u"Transcribe/WhisperLanguage"_s, u"hi"_s);
        reqSpy.clear();
        client.transcribe(wav);
        QCOMPARE(reqSpy.count(), 1);
        QCOMPARE(reqSpy.first().at(2).toString(), u"hi"_s);
        QVERIFY(reqSpy.first().at(4).toString().isEmpty());
        client.cancel();
        QSettings().remove(u"Transcribe/WhisperLanguage"_s);
    }
};

QTEST_GUILESS_MAIN(TestTranscribePipeline)
#include "test_transcribe_pipeline.moc"
