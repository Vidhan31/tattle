#include "SettingsManager.h"
#include "SettingsService.h"
#include "common/SettingsKeys.h"

#include <QCoreApplication>
#include <QDBusVariant>
#include <QSettings>
#include <QSignalSpy>
#include <QTest>

using namespace Qt::StringLiterals;

class TestSettingsManager : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QCoreApplication::setOrganizationName(u"TattleTest"_s);
        QCoreApplication::setApplicationName(u"TattleTest_SettingsManager"_s);
    }

    void cleanup() {
        QSettings settings;
        settings.clear();
        settings.sync();
    }

    void testDefaults() {
        SettingsManager manager;
        const auto& speech = manager.speechConfig();
        QCOMPARE(speech.backend, SettingsManager::TranscriptionBackend::Cloud);
        QCOMPARE(speech.recordingMode, SettingsManager::RecordingMode::Toggle);
        QCOMPARE(speech.autoSwitchOffline, true);

        const auto& groq = manager.groqSttConfig();
        QCOMPARE(groq.model, u"whisper-large-v3-turbo"_s);
        QCOMPARE(groq.language, QString());
        QCOMPARE(groq.customPrompt, QString());

        const auto& gemini = manager.geminiSttConfig();
        QCOMPARE(gemini.model, u"gemini-3.5-transcribe"_s);
        QCOMPARE(gemini.mode, u"smart"_s);
        QCOMPARE(gemini.customVocabulary, QString());

        const auto& metaMusa = manager.metaMusaSttConfig();
        QCOMPARE(metaMusa.model, u"muse-voice-transcribe-1.0"_s);
        QCOMPARE(metaMusa.keywords, QString());

        const auto& sarvam = manager.sarvamSttConfig();
        QCOMPARE(sarvam.language, u"auto"_s);
        QCOMPARE(sarvam.mode, u"transcribe"_s);
        QCOMPARE(sarvam.stylePreset, u"clean"_s);
        QCOMPARE(sarvam.styleRules, QString());
        QCOMPARE(sarvam.customVocabulary, QString());

        const auto& llm = manager.llmConfig();
        QCOMPARE(llm.enabled, false);
        QCOMPARE(llm.model, u"openai/gpt-oss-20b"_s);
        QCOMPARE(llm.preset, u"grammar"_s);
        QCOMPARE(llm.temperature, 0.1);

        const auto& injector = manager.textInjectorConfig();
        QCOMPARE(injector.preventClipboardHistory, true);
        QCOMPARE(injector.injectionDelayMs, 200);

        const auto& audio = manager.audioFeedbackConfig();
        QCOMPARE(audio.soundEnabled, true);

        const auto& notify = manager.notificationConfig();
        QCOMPARE(notify.notificationsEnabled, true);

        const auto& cloud = manager.cloudRouterConfig();
        QCOMPARE(cloud.activeProvider, u"groq"_s);
    }

    void testValidation() {
        SettingsManager manager;

        manager.setGroqModel(u"invalid-groq-model"_s);
        QCOMPARE(manager.groqSttConfig().model, u"whisper-large-v3-turbo"_s);

        manager.setGroqModel(u"whisper-large-v3"_s);
        QCOMPARE(manager.groqSttConfig().model, u"whisper-large-v3"_s);

        manager.setGeminiModel(u"   "_s);
        QCOMPARE(manager.geminiSttConfig().model, u"gemini-3.5-transcribe"_s);

        manager.setGeminiMode(u"not-a-mode"_s);
        QCOMPARE(manager.geminiSttConfig().mode, u"smart"_s);

        manager.setGeminiMode(u"verbatim"_s);
        QCOMPARE(manager.geminiSttConfig().mode, u"verbatim"_s);

        manager.setMetaMusaModel(u"   "_s);
        QCOMPARE(manager.metaMusaSttConfig().model, u"muse-voice-transcribe-1.0"_s);
        manager.setMetaMusaKeywords(u"test, keywords"_s);
        QCOMPARE(manager.metaMusaSttConfig().keywords, u"test, keywords"_s);

        manager.setSarvamMode(u"invalid-mode"_s);
        QCOMPARE(manager.sarvamSttConfig().mode, u"transcribe"_s);
        manager.setSarvamMode(u"codemix"_s);
        QCOMPARE(manager.sarvamSttConfig().mode, u"codemix"_s);

        manager.setSarvamStylePreset(u"bad-preset"_s);
        QCOMPARE(manager.sarvamSttConfig().stylePreset, u"clean"_s);
        manager.setSarvamStylePreset(u"light"_s);
        QCOMPARE(manager.sarvamSttConfig().stylePreset, u"light"_s);

        manager.setLlmModel(u"llama-3.1-8b-instant"_s);
        QCOMPARE(manager.llmConfig().model, u"openai/gpt-oss-20b"_s);

        manager.setLlmPreset(QString());
        QCOMPARE(manager.llmConfig().preset, u"grammar"_s);

        manager.setLlmTemperature(5.0);
        QCOMPARE(manager.llmConfig().temperature, 2.0);

        manager.setLlmTemperature(-1.0);
        QCOMPARE(manager.llmConfig().temperature, 0.0);

        manager.setInjectionDelay(99999);
        QCOMPARE(manager.textInjectorConfig().injectionDelayMs, 10000);

        manager.setInjectionDelay(-50);
        QCOMPARE(manager.textInjectorConfig().injectionDelayMs, 0);
    }

    void testChangeSignals() {
        SettingsManager manager;

        QSignalSpy spySpeech(&manager, &SettingsManager::speechConfigChanged);
        QSignalSpy spyGroq(&manager, &SettingsManager::groqSttConfigChanged);
        QSignalSpy spyInjector(&manager, &SettingsManager::textInjectorConfigChanged);
        QSignalSpy spySetting(&manager, &SettingsManager::settingChanged);

        manager.setBackend(SettingsManager::TranscriptionBackend::TranscribeCpp);
        QCOMPARE(spySpeech.count(), 1);
        QCOMPARE(spySetting.count(), 1);

        manager.setGroqLanguage(u"fr"_s);
        QCOMPARE(spyGroq.count(), 1);
        QCOMPARE(spySetting.count(), 2);

        manager.setInjectionDelay(350);
        QCOMPARE(spyInjector.count(), 1);
        QCOMPARE(spySetting.count(), 3);
    }

    void testGenericSetSettingAndPersistence() {
        SettingsManager manager;

        manager.setSetting(SettingsKeys::kSpeechBackend.toString(), u"TranscribeCpp"_s);
        manager.setSetting(SettingsKeys::kSpeechRecordingMode.toString(), u"PushToTalk"_s);
        manager.setSetting(SettingsKeys::kSpeechAutoSwitchOffline.toString(), false);
        manager.setSetting(SettingsKeys::kCloudActiveProvider.toString(), u"gemini"_s);
        manager.setSetting(SettingsKeys::kAudioSoundEnabled.toString(), false);
        manager.setSetting(SettingsKeys::kNotificationsEnabled.toString(), false);
        manager.setSetting(SettingsKeys::kNotificationsTranscription.toString(), false);
        manager.setSetting(SettingsKeys::kNotificationsModel.toString(), false);
        manager.setSetting(SettingsKeys::kNotificationsAudio.toString(), false);
        manager.setSetting(SettingsKeys::kNotificationsFailover.toString(), false);
        manager.setSetting(SettingsKeys::kNotificationsSystem.toString(), false);

        QCOMPARE(manager.speechConfig().backend, SettingsManager::TranscriptionBackend::TranscribeCpp);
        QCOMPARE(manager.speechConfig().recordingMode, SettingsManager::RecordingMode::PushToTalk);
        QCOMPARE(manager.speechConfig().autoSwitchOffline, false);
        QCOMPARE(manager.cloudRouterConfig().activeProvider, u"gemini"_s);
        QCOMPARE(manager.audioFeedbackConfig().soundEnabled, false);
        QCOMPARE(manager.notificationConfig().notificationsEnabled, false);
        QCOMPARE(manager.notificationConfig().transcriptionNotificationsEnabled, false);
        QCOMPARE(manager.notificationConfig().modelNotificationsEnabled, false);
        QCOMPARE(manager.notificationConfig().audioNotificationsEnabled, false);
        QCOMPARE(manager.notificationConfig().failoverNotificationsEnabled, false);
        QCOMPARE(manager.notificationConfig().systemNotificationsEnabled, false);

        // Verify stored in QSettings
        QSettings settings;
        QCOMPARE(settings.value(SettingsKeys::kSpeechBackend.toString()).toString(), u"TranscribeCpp"_s);
        QCOMPARE(settings.value(SettingsKeys::kSpeechRecordingMode.toString()).toString(), u"PushToTalk"_s);
        QCOMPARE(settings.value(SettingsKeys::kSpeechAutoSwitchOffline.toString()).toBool(), false);
        QCOMPARE(settings.value(SettingsKeys::kCloudActiveProvider.toString()).toString(), u"gemini"_s);
        QCOMPARE(settings.value(SettingsKeys::kAudioSoundEnabled.toString()).toBool(), false);
        QCOMPARE(settings.value(SettingsKeys::kNotificationsEnabled.toString()).toBool(), false);
        QCOMPARE(settings.value(SettingsKeys::kNotificationsTranscription.toString()).toBool(), false);
        QCOMPARE(settings.value(SettingsKeys::kNotificationsModel.toString()).toBool(), false);
        QCOMPARE(settings.value(SettingsKeys::kNotificationsAudio.toString()).toBool(), false);
        QCOMPARE(settings.value(SettingsKeys::kNotificationsFailover.toString()).toBool(), false);
        QCOMPARE(settings.value(SettingsKeys::kNotificationsSystem.toString()).toBool(), false);

        // Create a new manager instance and verify load() restores the settings
        SettingsManager secondManager;
        QCOMPARE(secondManager.speechConfig().backend, SettingsManager::TranscriptionBackend::TranscribeCpp);
        QCOMPARE(secondManager.speechConfig().recordingMode, SettingsManager::RecordingMode::PushToTalk);
        QCOMPARE(secondManager.speechConfig().autoSwitchOffline, false);
        QCOMPARE(secondManager.cloudRouterConfig().activeProvider, u"gemini"_s);
    }

    void testSettingsServiceKeepsPrivateStorageSeparate() {
        SettingsManager manager;
        SettingsService service(&manager);
        QSettings settings;
        const auto key = SettingsKeys::kGroqSettingsKey.toString();
        settings.setValue(key, u"private"_s);
        QSignalSpy changed(&service, &SettingsService::settingChanged);
        QVERIFY(!service.getSetting(key).variant().isValid());
        QVERIFY(!service.allSettings().contains(key));
        service.setStringSetting(key, u"replacement"_s);
        QCOMPARE(settings.value(key).toString(), u"private"_s);
        QCOMPARE(changed.count(), 0);

        service.setStringSetting(SettingsKeys::kCohereLanguage.toString(), u"fr"_s);
        QCOMPARE(service.getSetting(SettingsKeys::kCohereLanguage.toString()).variant().toString(), u"fr"_s);
        QCOMPARE(changed.count(), 1);
    }

    void testUnsetOfflinePreferencesHaveDefaults() {
        SettingsManager manager;
        SettingsService service(&manager);

        QCOMPARE(service.getSetting(u"Transcribe/TinyAsrLanguage"_s).variant(), QVariant(u"auto"_s));
        QCOMPARE(service.getSetting(u"Transcribe/CohereLanguage"_s).variant(), QVariant(u"auto"_s));
        QCOMPARE(service.getSetting(u"Transcribe/WhisperLanguage"_s).variant(), QVariant(u"auto"_s));
        QCOMPARE(service.getSetting(u"Transcribe/CohereTranscriptStyle"_s).variant(), QVariant(u"verbatim"_s));
    }

    void testSettingsServiceIntegration() {
        SettingsManager manager;
        SettingsService service(&manager);

        QSignalSpy spyService(&service, &SettingsService::settingChanged);

        service.setStringSetting(SettingsKeys::kGroqModel.toString(), u"whisper-large-v3"_s);
        QCOMPARE(manager.groqSttConfig().model, u"whisper-large-v3"_s);
        QCOMPARE(spyService.count(), 1);

        service.setBoolSetting(SettingsKeys::kGroqLlmEnabled.toString(), true);
        QCOMPARE(manager.llmConfig().enabled, true);

        QDBusVariant val = service.getSetting(SettingsKeys::kGroqModel.toString());
        QCOMPARE(val.variant().toString(), u"whisper-large-v3"_s);
    }

    void testLegacyWhisperCppBackendMigration() {
        {
            QSettings settings;
            settings.setValue(SettingsKeys::kSpeechBackend.toString(), u"WhisperCpp"_s);
            settings.sync();
        }

        SettingsManager manager;
        QCOMPARE(manager.speechConfig().backend, SettingsManager::TranscriptionBackend::TranscribeCpp);

        QSettings settings;
        QCOMPARE(settings.value(SettingsKeys::kSpeechBackend.toString()).toString(), u"TranscribeCpp"_s);
        QCOMPARE(settings.value(SettingsKeys::kSpeechTranscriptionBackend.toString()).toInt(),
                 static_cast<int>(SettingsManager::TranscriptionBackend::TranscribeCpp));

        manager.setSetting(SettingsKeys::kSpeechBackend.toString(), u"WhisperCpp"_s);
        QCOMPARE(manager.speechConfig().backend, SettingsManager::TranscriptionBackend::TranscribeCpp);
        QCOMPARE(settings.value(SettingsKeys::kSpeechBackend.toString()).toString(), u"TranscribeCpp"_s);
    }

    void testSetMetaMusaConfigDoesNotOverwriteSarvamSettings() {
        {
            QSettings settings;
            settings.setValue(SettingsKeys::kSarvamLanguage.toString(), u"hi-IN"_s);
            settings.setValue(SettingsKeys::kSarvamMode.toString(), u"codemix"_s);
            settings.sync();
        }

        SettingsManager manager;
        SettingsManager::MetaMusaSttConfig metaMusa;
        metaMusa.model = u"muse-voice-transcribe-1.0"_s;
        metaMusa.keywords = u"custom, terms"_s;
        manager.setMetaMusaSttConfig(metaMusa);

        QSettings settings;
        QCOMPARE(settings.value(SettingsKeys::kMetaMusaKeywords.toString()).toString(), u"custom, terms"_s);
        QCOMPARE(settings.value(SettingsKeys::kSarvamLanguage.toString()).toString(), u"hi-IN"_s);
        QCOMPARE(settings.value(SettingsKeys::kSarvamMode.toString()).toString(), u"codemix"_s);
        QVERIFY(!settings.contains(SettingsKeys::kSarvamStylePreset.toString()));
        QVERIFY(!settings.contains(SettingsKeys::kSarvamStyleRules.toString()));
        QVERIFY(!settings.contains(SettingsKeys::kSarvamCustomVocabulary.toString()));
        QVERIFY(!settings.contains(SettingsKeys::kSarvamModel.toString()));
    }
};

QTEST_MAIN(TestSettingsManager)
#include "test_settings_manager.moc"
