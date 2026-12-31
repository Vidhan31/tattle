#include "GroqSttClient.h"
#include "AbstractCloudSttClient.h"

#include "common/PresetProvider.h"
#include "ApiKeyStore.h"
#include "mock_network_access_manager.h"

#include <QCoreApplication>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalSpy>
#include <QTest>

using namespace Qt::StringLiterals;

class TestGroqSttClient : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QCoreApplication::setOrganizationName(u"QTranscribeTest"_s);
        QCoreApplication::setApplicationName(u"QTranscribeTest_Groq"_s);
    }

    void cleanup() {
        QSettings settings;
        settings.remove(u"Groq/Model"_s);
        settings.remove(u"Groq/Language"_s);
        settings.remove(u"Groq/CustomPrompt"_s);
        settings.remove(u"Cloud/Providers/Groq/ApiKey"_s);
        settings.remove(u"GroqTest/ApiKey"_s);
        settings.sync();
    }

    void testDefaultProperties() {
        GroqSttClient client;
        QCOMPARE(client.selectedModel(), u"whisper-large-v3-turbo"_s);
        QCOMPARE(client.language(), QString());
        QCOMPARE(client.customPrompt(), QString());
        QCOMPARE(client.isReady(), false);
        QCOMPARE(client.isBusy(), false);
        QCOMPARE(client.handlesSmartFormatting(), false);
    }

    void testPropertyMutationsAndPersistence() {
        GroqSttClient client;

        QSignalSpy spyModel(&client, &GroqSttClient::selectedModelChanged);
        QSignalSpy spyLang(&client, &GroqSttClient::languageChanged);
        QSignalSpy spyPrompt(&client, &GroqSttClient::customPromptChanged);

        client.setSelectedModel(u"whisper-large-v3"_s);
        client.setLanguage(u"en"_s);
        client.setCustomPrompt(u"Transcribe technical terms verbatim."_s);

        QCOMPARE(client.selectedModel(), u"whisper-large-v3"_s);
        QCOMPARE(client.language(), u"en"_s);
        QCOMPARE(client.customPrompt(), u"Transcribe technical terms verbatim."_s);

        QCOMPARE(spyModel.count(), 1);
        QCOMPARE(spyLang.count(), 1);
        QCOMPARE(spyPrompt.count(), 1);

        QSettings settings;
        QCOMPARE(settings.value(u"Groq/Model"_s).toString(), u"whisper-large-v3"_s);
        QCOMPARE(settings.value(u"Groq/Language"_s).toString(), u"en"_s);
        QCOMPARE(settings.value(u"Groq/CustomPrompt"_s).toString(), u"Transcribe technical terms verbatim."_s);
    }

    void testApiKeyDelegationAndActivateLazyLoad() {
        QSettings settings;
        settings.setValue(u"GroqTest/ApiKey"_s, u"gsk_stt_integration_key"_s);
        settings.sync();

        GroqSttClient client;
        auto* store = new ApiKeyStore(&client);
        store->setStorageKeys(u"QTranscribeTestService"_s, u"test_groq_api_key"_s, u"GroqTest/ApiKey"_s);
        client.setKeyStore(store);

        QCOMPARE(client.isApiKeySet(), false);
        QCOMPARE(client.isReady(), false);

        client.activate();

        QTRY_VERIFY(client.isReady());
        QTRY_COMPARE(client.apiKey(), u"gsk_stt_integration_key"_s);
        QCOMPARE(client.isApiKeySet(), true);
    }

    void testSetAndClearApiKey() {
        GroqSttClient client;
        auto* store = new ApiKeyStore(&client);
        store->setStorageKeys(u"QTranscribeTestService"_s, u"test_groq_api_key"_s, u"GroqTest/ApiKey"_s);
        client.setKeyStore(store);

        QSignalSpy spyKeyChanged(&client, &GroqSttClient::apiKeyChanged);
        QSignalSpy spyKeySetChanged(&client, &AbstractCloudSttClient::apiKeySetChanged);

        client.setApiKey(u"  gsk_new_active_key_12345  "_s);

        QCOMPARE(client.apiKey(), u"gsk_new_active_key_12345"_s);
        QCOMPARE(client.isApiKeySet(), true);
        QCOMPARE(client.isReady(), true);
        QCOMPARE(spyKeyChanged.count(), 1);
        QCOMPARE(spyKeySetChanged.count(), 1);

        client.setApiKey(QString());

        QCOMPARE(client.apiKey(), QString());
        QCOMPARE(client.isApiKeySet(), false);
        QCOMPARE(client.isReady(), false);

        QSettings settings;
        QVERIFY(settings.value(u"GroqTest/ApiKey"_s).toString().isEmpty());
    }

    void testInjectCustomKeyStore() {
        GroqSttClient client;
        auto* customStore = new ApiKeyStore(&client);
        customStore->setStorageKeys(u"CustomSvc"_s, u"custom_key"_s, u"Cloud/Providers/Groq/ApiKey"_s);

        client.setKeyStore(customStore);
        QCOMPARE(client.keyStore(), customStore);

        QSignalSpy spyKeyChanged(&client, &GroqSttClient::apiKeyChanged);
        customStore->setApiKey(u"gsk_injected_store_key"_s);

        QCOMPARE(client.apiKey(), u"gsk_injected_store_key"_s);
        QCOMPARE(client.isApiKeySet(), true);
        QCOMPARE(spyKeyChanged.count(), 1);
    }

    void testPresetProviderPresets() {
        const QString grammar = PresetProvider::systemPromptForPreset(u"grammar"_s);
        QVERIFY(!grammar.isEmpty());
        QVERIFY(grammar.contains(u"speech-to-text post-processor"_s));

        const QString bullets = PresetProvider::systemPromptForPreset(u"bullets"_s);
        QVERIFY(!bullets.isEmpty());
        QVERIFY(bullets.contains(u"bullet points"_s));

        const QString professional = PresetProvider::systemPromptForPreset(u"professional"_s);
        QVERIFY(!professional.isEmpty());
        QVERIFY(professional.contains(u"executive communication"_s));

        const QString customPrompt = u"Format text as JSON object only."_s;
        const QString resolvedCustom = PresetProvider::systemPromptForPreset(u"custom"_s, customPrompt);
        QCOMPARE(resolvedCustom, customPrompt);

        const QString defaultCustom = PresetProvider::systemPromptForPreset(u"custom"_s, QString());
        QCOMPARE(defaultCustom, PresetProvider::defaultCustomPrompt());

        const QString unknownFallback = PresetProvider::systemPromptForPreset(u"nonexistent_preset"_s);
        QCOMPARE(unknownFallback, PresetProvider::grammarPrompt());

        QCOMPARE(PresetProvider::defaultPreset(), u"grammar"_s);
        const QStringList presets = PresetProvider::availablePresets();
        QVERIFY(presets.contains(u"grammar"_s));
        QVERIFY(presets.contains(u"bullets"_s));
        QVERIFY(presets.contains(u"professional"_s));
        QVERIFY(presets.contains(u"custom"_s));
    }

    void testTranscribeEmptyAudioFailsImmediately() {
        GroqSttClient client;
        client.setApiKey(u"gsk_valid_key"_s);

        QSignalSpy errorSpy(&client, &AbstractSttClient::errorOccurred);
        client.transcribe(QByteArray());

        QCOMPARE(errorSpy.count(), 1);
        QCOMPARE(errorSpy.first().at(0).toString(), u"No audio data to transcribe"_s);
    }

    void testTranscribeWithoutApiKeyFails() {
        GroqSttClient client;

        QSignalSpy errorSpy(&client, &AbstractSttClient::errorOccurred);
        client.transcribe(QByteArray("RIFFfakeWavData"));

        QCOMPARE(errorSpy.count(), 1);
        QCOMPARE(errorSpy.first().at(0).toString(), u"Groq API key is not set"_s);
        QCOMPARE(client.errorCategory(), AbstractCloudSttClient::ErrorCategory::InvalidApiKey);
        QVERIFY(!client.isApiKeySet());
        QVERIFY(!client.isReady());
    }

    void testTranscribeSuccess() {
        GroqSttClient client;
        client.setApiKey(u"gsk_valid_key"_s);

        auto* mockNam = new MockNetworkAccessManager(&client);
        mockNam->nextStatusCode = 200;
        mockNam->nextResponseData = R"({"text": "Hello world from Groq STT."})";
        client.setNetworkAccessManager(mockNam);

        QSignalSpy readySpy(&client, &AbstractSttClient::transcriptionReady);

        client.transcribe(QByteArray("RIFFfakeWavData"));

        QTRY_COMPARE(readySpy.count(), 1);
        QCOMPARE(readySpy.first().at(0).toString(), u"Hello world from Groq STT."_s);
        QVERIFY(!client.isBusy());
        QCOMPARE(mockNam->requestCount, 1);
    }

    void testTranscribeRateLimit429() {
        GroqSttClient client;
        client.setApiKey(u"gsk_valid_key"_s);

        auto* mockNam = new MockNetworkAccessManager(&client);
        mockNam->nextStatusCode = 429;
        mockNam->nextHeaders.append({QByteArray("retry-after"), QByteArray("10")});
        mockNam->nextResponseData = R"({"error": {"message": "Rate limit exceeded"}})";
        client.setNetworkAccessManager(mockNam);

        QSignalSpy errorSpy(&client, &AbstractSttClient::errorOccurred);

        client.transcribe(QByteArray("RIFFfakeWavData"));

        QTRY_VERIFY(client.isRateLimited());
        QCOMPARE(client.retrySecondsRemaining(), 10);
        QCOMPARE(client.errorCategory(), AbstractCloudSttClient::ErrorCategory::RateLimited);
        QVERIFY(errorSpy.count() >= 1);
    }

    void testErrorDoesNotExposeProviderPayload() {
        GroqSttClient client;
        client.setApiKey(u"gsk_valid_key"_s);
        auto* network = new MockNetworkAccessManager(&client);
        network->nextStatusCode = 400;
        network->nextResponseData = R"({"error":{"message":"Unrecognized input PRIVATE_SENTINEL"}})";
        client.setNetworkAccessManager(network);
        QSignalSpy errorSpy(&client, &AbstractSttClient::errorOccurred);
        QTest::failOnWarning(QRegularExpression(u".*PRIVATE_SENTINEL.*"_s));

        client.transcribe(QByteArray("RIFFfakeWavData"));

        QTRY_COMPARE(errorSpy.count(), 1);
        QVERIFY(!client.lastError().isEmpty());
        QVERIFY(!client.lastError().contains(u"PRIVATE_SENTINEL"_s));
        QCOMPARE(errorSpy.first().first().toString(), client.lastError());
    }

    void testTranscribeUnauthorized401() {
        GroqSttClient client;
        client.setApiKey(u"gsk_invalid_key"_s);

        auto* mockNam = new MockNetworkAccessManager(&client);
        mockNam->nextStatusCode = 401;
        mockNam->nextResponseData = R"({"error": {"message": "Invalid API Key provided"}})";
        client.setNetworkAccessManager(mockNam);

        QSignalSpy errorSpy(&client, &AbstractSttClient::errorOccurred);

        client.transcribe(QByteArray("RIFFfakeWavData"));

        QTRY_VERIFY(client.isApiKeyInvalid());
        QCOMPARE(client.errorCategory(), AbstractCloudSttClient::ErrorCategory::InvalidApiKey);
        QCOMPARE(errorSpy.count(), 1);
    }

    void testTranscribeEmptyResultFallback() {
        GroqSttClient client;
        client.setApiKey(u"gsk_valid_key"_s);

        auto* mockNam = new MockNetworkAccessManager(&client);
        mockNam->nextStatusCode = 200;
        mockNam->nextResponseData = R"({"text": ""})";
        client.setNetworkAccessManager(mockNam);

        QSignalSpy errorSpy(&client, &AbstractSttClient::errorOccurred);

        client.transcribe(QByteArray("RIFFfakeWavData"));

        QTRY_COMPARE(errorSpy.count(), 1);
        QCOMPARE(errorSpy.first().at(0).toString(), u"Groq API returned empty transcription"_s);
    }

    void testDetectedEnglishEnablesLocalCleanup() {
        GroqSttClient client;
        client.setLanguage(u"auto"_s);
        client.setApiKey(u"gsk_test"_s);
        MockNetworkAccessManager network;
        network.nextResponseData = R"({"text":"hello","language":"English"})";
        client.setNetworkAccessManager(&network);
        QSignalSpy ready(&client, &AbstractSttClient::transcriptionReady);
        client.transcribe("audio");
        QTRY_COMPARE(ready.count(), 1);
        QVERIFY(network.lastOutgoingData.contains("verbose_json"));
        const auto result = client.lastTranscriptionResult();
        QCOMPARE(result.languageSource, TranscriptionResult::LanguageSource::Detected);
        QVERIFY(result.isEstablishedEnglish());
    }

    void testTransientFailureRecoversOnce() {
        GroqSttClient client;
        client.setApiKey(u"gsk_test"_s);
        MockNetworkAccessManager network;
        network.nextStatusCode = 503;
        client.setNetworkAccessManager(&network);
        QSignalSpy ready(&client, &AbstractSttClient::transcriptionReady);
        QSignalSpy errors(&client, &AbstractSttClient::errorOccurred);
        client.transcribe("audio");
        network.nextStatusCode = 200;
        network.nextResponseData = R"({"text":"recovered"})";
        QTRY_COMPARE(ready.count(), 1);
        QCOMPARE(ready.first().first().toString(), u"recovered"_s);
        QCOMPARE(errors.count(), 0);
        QCOMPARE(network.requestCount, 2);
        QVERIFY(!client.isBusy());
    }

    void testCancelResetsState() {
        GroqSttClient client;
        client.setApiKey(u"gsk_valid_key"_s);

        auto* mockNam = new MockNetworkAccessManager(&client);
        client.setNetworkAccessManager(mockNam);

        QSignalSpy spyBusy(&client, &GroqSttClient::busyChanged);

        client.transcribe("first");
        client.cancel();
        QCOMPARE(spyBusy.count(), 2);
        QCOMPARE(client.isBusy(), false);
        QCOMPARE(client.isCancelled(), true);
        mockNam->nextResponseData = R"({"text":"second"})";
        QSignalSpy ready(&client, &AbstractSttClient::transcriptionReady);
        QSignalSpy errors(&client, &AbstractSttClient::errorOccurred);
        client.transcribe("new audio");
        QTRY_COMPARE(ready.count(), 1);
        QCOMPARE(ready.first().first().toString(), u"second"_s);
        QCOMPARE(errors.count(), 0);
    }
};

QTEST_GUILESS_MAIN(TestGroqSttClient)
#include "test_groq_stt_client.moc"
