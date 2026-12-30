#include "AppSettings.h"

#include "common/PresetProvider.h"
#include "common/SettingsKeys.h"
#include "DaemonClient.h"
#include "SettingsClient.h"

#include <QSettings>
#include <QVariant>
#include <qt6keychain/keychain.h>

using namespace Qt::StringLiterals;

namespace {
constexpr auto kKeychainService = "Tattle";

constexpr auto kGroqKeychainKey = "groq_api_key";
const auto kGroqSettingsKey = SettingsKeys::kGroqSettingsKey.toString();
const auto kGroqLegacySettingsKey = SettingsKeys::kGroqLegacySettingsKey.toString();

constexpr auto kGeminiKeychainKey = "gemini_api_key";
const auto kGeminiSettingsKey = SettingsKeys::kGeminiSettingsKey.toString();

constexpr auto kMetaMusaKeychainKey = "meta_musa_api_key";
const auto kMetaMusaSettingsKey = SettingsKeys::kMetaMusaSettingsKey.toString();

constexpr auto kSarvamKeychainKey = "sarvam_api_key";
const auto kSarvamSettingsKey = SettingsKeys::kSarvamSettingsKey.toString();

const auto kDefaultGroqModel = u"whisper-large-v3-turbo"_s;
const auto kDefaultGeminiModel = u"gemini-3.5-transcribe"_s;
const auto kDefaultGeminiMode = u"smart"_s;
const auto kDefaultMetaMusaModel = u"muse-voice-transcribe-1.0"_s;
const auto kDefaultSarvamLanguage = u"auto"_s;
const auto kDefaultCohereLanguage = u"auto"_s;
const auto kDefaultCohereTranscriptStyle = u"verbatim"_s;

bool isSupportedCohereLanguage(const QString& code) {
    static const QStringList kCodes = {u"auto"_s, u"ar"_s, u"de"_s, u"el"_s, u"en"_s, u"es"_s, u"fr"_s, u"it"_s,
                                       u"ja"_s,   u"ko"_s, u"nl"_s, u"pl"_s, u"pt"_s, u"vi"_s, u"zh"_s};
    return kCodes.contains(code);
}

QString normalizeCohereLanguage(const QString& raw) {
    const QString trimmed = raw.trimmed().toLower();
    return isSupportedCohereLanguage(trimmed) ? trimmed : kDefaultCohereLanguage;
}

QString normalizeCohereTranscriptStyle(const QString& raw) {
    const QString trimmed = raw.trimmed().toLower();
    return (trimmed == u"clean"_s) ? u"clean"_s : kDefaultCohereTranscriptStyle;
}
const auto kDefaultSarvamMode = u"transcribe"_s;
const auto kDefaultSarvamStylePreset = u"clean"_s;
const auto kDefaultLlmModel = u"openai/gpt-oss-20b"_s;
const auto kDefaultLlmPreset = u"grammar"_s;
} // namespace

AppSettings::AppSettings(QObject* parent)
    : QObject(parent) {
    loadPersistedValues();
    loadApiKey(ApiKeyKind::Groq);
    loadApiKey(ApiKeyKind::Gemini);
    loadApiKey(ApiKeyKind::MetaMusa);
    loadApiKey(ApiKeyKind::Sarvam);

    if (auto* sc = SettingsClient::instance()) {
        connect(sc, &SettingsClient::settingChanged, this, [this](const QString& key, const QVariant& value) {
            if (key == SettingsKeys::kGroqModel) {
                const QString val = value.toString();
                if (m_groqSttModel != val) {
                    m_groqSttModel = val;
                    emit groqSttModelChanged();
                }
            } else if (key == SettingsKeys::kGroqLanguage) {
                const QString val = value.toString();
                if (m_groqLanguage != val) {
                    m_groqLanguage = val;
                    emit groqLanguageChanged();
                }
            } else if (key == SettingsKeys::kGroqCustomPrompt) {
                const QString val = value.toString();
                if (m_groqCustomPrompt != val) {
                    m_groqCustomPrompt = val;
                    emit groqCustomPromptChanged();
                }
            } else if (key == SettingsKeys::kGeminiModel) {
                const QString val = value.toString();
                if (m_geminiModel != val) {
                    m_geminiModel = val;
                    emit geminiModelChanged();
                }
            } else if (key == SettingsKeys::kGeminiMode) {
                const QString val = value.toString();
                if (m_geminiMode != val) {
                    m_geminiMode = val;
                    emit geminiModeChanged();
                }
            } else if (key == SettingsKeys::kGeminiCustomVocabulary) {
                const QString val = value.toString();
                if (m_geminiCustomVocabulary != val) {
                    m_geminiCustomVocabulary = val;
                    emit geminiCustomVocabularyChanged();
                }
            } else if (key == SettingsKeys::kMetaMusaModel) {
                const QString val = value.toString();
                if (m_metaMusaModel != val) {
                    m_metaMusaModel = val;
                    emit metaMusaModelChanged();
                }
            } else if (key == SettingsKeys::kMetaMusaKeywords) {
                const QString val = value.toString();
                if (m_metaMusaKeywords != val) {
                    m_metaMusaKeywords = val;
                    emit metaMusaKeywordsChanged();
                }
            } else if (key == SettingsKeys::kSarvamModel) {
                const QString val = value.toString();
                if (m_sarvamModel != val) {
                    m_sarvamModel = val;
                    emit sarvamModelChanged();
                }
            } else if (key == SettingsKeys::kSarvamLanguage) {
                const QString val = value.toString();
                if (m_sarvamLanguage != val) {
                    m_sarvamLanguage = val;
                    emit sarvamLanguageChanged();
                }
            } else if (key == SettingsKeys::kTinyAsrLanguage) {
                const QString val = value.toString();
                if (m_tinyAsrLanguage != val) {
                    m_tinyAsrLanguage = val;
                    emit tinyAsrLanguageChanged();
                }
            } else if (key == SettingsKeys::kCohereLanguage) {
                const QString val = normalizeCohereLanguage(value.toString());
                if (m_cohereLanguage != val) {
                    m_cohereLanguage = val;
                    emit cohereLanguageChanged();
                }
            } else if (key == SettingsKeys::kCohereTranscriptStyle) {
                const QString val = normalizeCohereTranscriptStyle(value.toString());
                if (m_cohereTranscriptStyle != val) {
                    m_cohereTranscriptStyle = val;
                    emit cohereTranscriptStyleChanged();
                }
            } else if (key == SettingsKeys::kSarvamMode) {
                const QString val = value.toString();
                if (m_sarvamMode != val) {
                    m_sarvamMode = val;
                    emit sarvamModeChanged();
                }
            } else if (key == SettingsKeys::kSarvamStylePreset) {
                const QString val = value.toString();
                if (m_sarvamStylePreset != val) {
                    m_sarvamStylePreset = val;
                    emit sarvamStylePresetChanged();
                }
            } else if (key == SettingsKeys::kSarvamStyleRules) {
                const QString val = value.toString();
                if (m_sarvamStyleRules != val) {
                    m_sarvamStyleRules = val;
                    emit sarvamStyleRulesChanged();
                }
            } else if (key == SettingsKeys::kSarvamCustomVocabulary) {
                const QString val = value.toString();
                if (m_sarvamCustomVocabulary != val) {
                    m_sarvamCustomVocabulary = val;
                    emit sarvamCustomVocabularyChanged();
                }
            } else if (key == SettingsKeys::kSpeechCleanupMode) {
                const QString raw = value.toString().trimmed().toLower();
                const QString norm = (raw == u"local"_s || raw == u"1"_s)
                                         ? u"Local"_s
                                         : ((raw == u"groq"_s || raw == u"2"_s) ? u"Groq"_s : u"Off"_s);
                if (m_cleanupMode != norm) {
                    m_cleanupMode = norm;
                    emit cleanupModeChanged();
                }
                const bool groqOn = (norm == u"Groq"_s);
                if (m_llmEnabled != groqOn) {
                    m_llmEnabled = groqOn;
                    emit llmEnabledChanged();
                }
            } else if (key == SettingsKeys::kGroqLlmEnabled) {
                const bool val = value.toBool();
                if (m_llmEnabled != val) {
                    m_llmEnabled = val;
                    emit llmEnabledChanged();
                }
                if (val && m_cleanupMode != u"Groq"_s) {
                    m_cleanupMode = u"Groq"_s;
                    emit cleanupModeChanged();
                } else if (!val && m_cleanupMode == u"Groq"_s) {
                    m_cleanupMode = u"Off"_s;
                    emit cleanupModeChanged();
                }
            } else if (key == SettingsKeys::kGroqLlmModel) {
                const QString val = value.toString();
                if (m_llmModel != val) {
                    m_llmModel = val;
                    emit llmModelChanged();
                }
            } else if (key == SettingsKeys::kGroqLlmPreset) {
                const QString val = value.toString();
                if (m_llmPreset != val) {
                    m_llmPreset = val;
                    emit llmPresetChanged();
                }
            } else if (key == SettingsKeys::kGroqLlmCustomPrompt) {
                const QString val = value.toString();
                if (m_llmCustomPrompt != val) {
                    m_llmCustomPrompt = val;
                    emit llmCustomPromptChanged();
                }
            } else if (key == SettingsKeys::kGroqLlmTemperature) {
                const double val = value.toDouble();
                if (!qFuzzyCompare(m_llmTemperature, val)) {
                    m_llmTemperature = val;
                    emit llmTemperatureChanged();
                }
            } else if (key == SettingsKeys::kAudioSoundEnabled) {
                const bool val = value.toBool();
                if (m_soundEnabled != val) {
                    m_soundEnabled = val;
                    emit soundEnabledChanged();
                }
            } else if (key == SettingsKeys::kNotificationsEnabled) {
                const bool val = value.toBool();
                if (m_notificationsEnabled != val) {
                    m_notificationsEnabled = val;
                    emit notificationsEnabledChanged();
                }
            } else if (key == SettingsKeys::kNotificationsTranscription) {
                const bool val = value.toBool();
                if (m_notificationsTranscriptionEnabled != val) {
                    m_notificationsTranscriptionEnabled = val;
                    emit notificationsTranscriptionEnabledChanged();
                }
            } else if (key == SettingsKeys::kNotificationsModel) {
                const bool val = value.toBool();
                if (m_notificationsModelEnabled != val) {
                    m_notificationsModelEnabled = val;
                    emit notificationsModelEnabledChanged();
                }
            } else if (key == SettingsKeys::kNotificationsAudio) {
                const bool val = value.toBool();
                if (m_notificationsAudioEnabled != val) {
                    m_notificationsAudioEnabled = val;
                    emit notificationsAudioEnabledChanged();
                }
            } else if (key == SettingsKeys::kNotificationsFailover) {
                const bool val = value.toBool();
                if (m_notificationsFailoverEnabled != val) {
                    m_notificationsFailoverEnabled = val;
                    emit notificationsFailoverEnabledChanged();
                }
            } else if (key == SettingsKeys::kNotificationsSystem) {
                const bool val = value.toBool();
                if (m_notificationsSystemEnabled != val) {
                    m_notificationsSystemEnabled = val;
                    emit notificationsSystemEnabledChanged();
                }
            }
        });
    }
}

void AppSettings::loadPersistedValues() {
    auto* sc = SettingsClient::instance();
    const auto getVal = [sc](QStringView key, const QVariant& def) {
        return sc ? sc->getSetting(key.toString(), def) : def;
    };

    m_groqSttModel = getVal(SettingsKeys::kGroqModel, kDefaultGroqModel).toString();
    if (m_groqSttModel != u"whisper-large-v3-turbo"_s && m_groqSttModel != u"whisper-large-v3"_s) {
        m_groqSttModel = kDefaultGroqModel;
    }
    m_groqLanguage = getVal(SettingsKeys::kGroqLanguage, QString()).toString();
    m_groqCustomPrompt = getVal(SettingsKeys::kGroqCustomPrompt, QString()).toString();

    m_geminiModel = getVal(SettingsKeys::kGeminiModel, kDefaultGeminiModel).toString();
    if (m_geminiModel.trimmed().isEmpty()) {
        m_geminiModel = kDefaultGeminiModel;
    }
    m_geminiMode = getVal(SettingsKeys::kGeminiMode, kDefaultGeminiMode).toString();
    if (m_geminiMode != u"smart"_s && m_geminiMode != u"verbatim"_s) {
        m_geminiMode = kDefaultGeminiMode;
    }
    m_geminiCustomVocabulary = getVal(SettingsKeys::kGeminiCustomVocabulary, QString()).toString();

    m_metaMusaModel = getVal(SettingsKeys::kMetaMusaModel, kDefaultMetaMusaModel).toString();
    if (m_metaMusaModel.trimmed().isEmpty()) {
        m_metaMusaModel = kDefaultMetaMusaModel;
    }
    m_metaMusaKeywords = getVal(SettingsKeys::kMetaMusaKeywords, QString()).toString();

    m_sarvamModel = getVal(SettingsKeys::kSarvamModel, QString()).toString().trimmed();
    m_sarvamLanguage = getVal(SettingsKeys::kSarvamLanguage, kDefaultSarvamLanguage).toString();
    m_tinyAsrLanguage = getVal(SettingsKeys::kTinyAsrLanguage, u"auto"_s).toString();
    m_cohereLanguage =
        normalizeCohereLanguage(getVal(SettingsKeys::kCohereLanguage, kDefaultCohereLanguage).toString());
    m_cohereTranscriptStyle = normalizeCohereTranscriptStyle(
        getVal(SettingsKeys::kCohereTranscriptStyle, kDefaultCohereTranscriptStyle).toString());
    m_sarvamMode = getVal(SettingsKeys::kSarvamMode, kDefaultSarvamMode).toString();
    if (m_sarvamMode != u"transcribe"_s && m_sarvamMode != u"codemix"_s && m_sarvamMode != u"translit"_s &&
        m_sarvamMode != u"verbatim"_s) {
        m_sarvamMode = kDefaultSarvamMode;
    }
    m_sarvamStylePreset = getVal(SettingsKeys::kSarvamStylePreset, kDefaultSarvamStylePreset).toString();
    if (m_sarvamStylePreset != u"clean"_s && m_sarvamStylePreset != u"light"_s && m_sarvamStylePreset != u"none"_s) {
        m_sarvamStylePreset = kDefaultSarvamStylePreset;
    }
    m_sarvamStyleRules = getVal(SettingsKeys::kSarvamStyleRules, QString()).toString();
    m_sarvamCustomVocabulary = getVal(SettingsKeys::kSarvamCustomVocabulary, QString()).toString();

    const bool legacyLlm = getVal(SettingsKeys::kGroqLlmEnabled, false).toBool();
    const QString cleanupRaw = getVal(SettingsKeys::kSpeechCleanupMode, QString()).toString().trimmed().toLower();
    if (!cleanupRaw.isEmpty()) {
        m_cleanupMode = (cleanupRaw == u"local"_s || cleanupRaw == u"1"_s)
                            ? u"Local"_s
                            : ((cleanupRaw == u"groq"_s || cleanupRaw == u"2"_s) ? u"Groq"_s : u"Off"_s);
    } else {
        m_cleanupMode = legacyLlm ? u"Groq"_s : u"Off"_s;
    }
    m_llmEnabled = (m_cleanupMode == u"Groq"_s);
    m_llmModel = getVal(SettingsKeys::kGroqLlmModel, kDefaultLlmModel).toString();
    if (m_llmModel.isEmpty() || m_llmModel == u"llama-3.1-8b-instant"_s) {
        m_llmModel = kDefaultLlmModel;
    }
    m_llmPreset = getVal(SettingsKeys::kGroqLlmPreset, kDefaultLlmPreset).toString();
    if (m_llmPreset.isEmpty()) {
        m_llmPreset = kDefaultLlmPreset;
    }
    m_llmCustomPrompt = getVal(SettingsKeys::kGroqLlmCustomPrompt, QString()).toString();
    m_llmTemperature = getVal(SettingsKeys::kGroqLlmTemperature, 0.1).toDouble();

    m_soundEnabled = getVal(SettingsKeys::kAudioSoundEnabled, true).toBool();
    m_notificationsEnabled = getVal(SettingsKeys::kNotificationsEnabled, true).toBool();
    m_notificationsTranscriptionEnabled = getVal(SettingsKeys::kNotificationsTranscription, true).toBool();
    m_notificationsModelEnabled = getVal(SettingsKeys::kNotificationsModel, true).toBool();
    m_notificationsAudioEnabled = getVal(SettingsKeys::kNotificationsAudio, true).toBool();
    m_notificationsFailoverEnabled = getVal(SettingsKeys::kNotificationsFailover, true).toBool();
    m_notificationsSystemEnabled = getVal(SettingsKeys::kNotificationsSystem, true).toBool();
}

QString AppSettings::groqApiKey() const {
    return m_groqApiKey;
}

void AppSettings::setGroqApiKey(const QString& key) {
    const QString trimmed = key.trimmed();
    if (m_groqApiKey == trimmed) {
        return;
    }
    m_groqApiKey = trimmed;
    emit groqApiKeyChanged();
    persistApiKey(ApiKeyKind::Groq, trimmed);
}

QString AppSettings::groqSttModel() const {
    return m_groqSttModel;
}

void AppSettings::setGroqSttModel(const QString& model) {
    if (m_groqSttModel == model) {
        return;
    }
    m_groqSttModel = model;
    persistValue(u"Groq/Model"_s, model);
    emit groqSttModelChanged();
}

QString AppSettings::groqLanguage() const {
    return m_groqLanguage;
}

void AppSettings::setGroqLanguage(const QString& language) {
    if (m_groqLanguage == language) {
        return;
    }
    m_groqLanguage = language;
    persistValue(u"Groq/Language"_s, language);
    emit groqLanguageChanged();
}

QString AppSettings::groqCustomPrompt() const {
    return m_groqCustomPrompt;
}

void AppSettings::setGroqCustomPrompt(const QString& prompt) {
    if (m_groqCustomPrompt == prompt) {
        return;
    }
    m_groqCustomPrompt = prompt;
    persistValue(u"Groq/CustomPrompt"_s, prompt);
    emit groqCustomPromptChanged();
}

QString AppSettings::geminiApiKey() const {
    return m_geminiApiKey;
}

void AppSettings::setGeminiApiKey(const QString& key) {
    const QString trimmed = key.trimmed();
    if (m_geminiApiKey == trimmed) {
        return;
    }
    m_geminiApiKey = trimmed;
    emit geminiApiKeyChanged();
    persistApiKey(ApiKeyKind::Gemini, trimmed);
}

QString AppSettings::geminiModel() const {
    return m_geminiModel;
}

void AppSettings::setGeminiModel(const QString& model) {
    if (m_geminiModel == model) {
        return;
    }
    m_geminiModel = model;
    persistValue(u"Gemini/Model"_s, model);
    emit geminiModelChanged();
}

QString AppSettings::geminiMode() const {
    return m_geminiMode;
}

void AppSettings::setGeminiMode(const QString& mode) {
    if (m_geminiMode == mode) {
        return;
    }
    m_geminiMode = mode;
    persistValue(u"Gemini/Mode"_s, mode);
    emit geminiModeChanged();
}

QString AppSettings::geminiCustomVocabulary() const {
    return m_geminiCustomVocabulary;
}

void AppSettings::setGeminiCustomVocabulary(const QString& vocabulary) {
    if (m_geminiCustomVocabulary == vocabulary) {
        return;
    }
    m_geminiCustomVocabulary = vocabulary;
    persistValue(u"Gemini/CustomVocabulary"_s, vocabulary);
    emit geminiCustomVocabularyChanged();
}

QString AppSettings::metaMusaApiKey() const {
    return m_metaMusaApiKey;
}

void AppSettings::setMetaMusaApiKey(const QString& key) {
    const QString trimmed = key.trimmed();
    if (m_metaMusaApiKey == trimmed) {
        return;
    }
    m_metaMusaApiKey = trimmed;
    emit metaMusaApiKeyChanged();
    persistApiKey(ApiKeyKind::MetaMusa, trimmed);
}

QString AppSettings::metaMusaModel() const {
    return m_metaMusaModel;
}

void AppSettings::setMetaMusaModel(const QString& model) {
    if (m_metaMusaModel == model) {
        return;
    }
    m_metaMusaModel = model;
    persistValue(u"MetaMusa/Model"_s, model);
    emit metaMusaModelChanged();
}

QString AppSettings::metaMusaKeywords() const {
    return m_metaMusaKeywords;
}

void AppSettings::setMetaMusaKeywords(const QString& keywords) {
    if (m_metaMusaKeywords == keywords) {
        return;
    }
    m_metaMusaKeywords = keywords;
    persistValue(u"MetaMusa/Keywords"_s, keywords);
    emit metaMusaKeywordsChanged();
}

QString AppSettings::sarvamApiKey() const {
    return m_sarvamApiKey;
}

void AppSettings::setSarvamApiKey(const QString& key) {
    const QString trimmed = key.trimmed();
    if (m_sarvamApiKey == trimmed) {
        return;
    }
    m_sarvamApiKey = trimmed;
    emit sarvamApiKeyChanged();
    persistApiKey(ApiKeyKind::Sarvam, trimmed);
}

QString AppSettings::sarvamModel() const {
    return m_sarvamModel;
}

void AppSettings::setSarvamModel(const QString& model) {
    const QString trimmed = model.trimmed();
    if (m_sarvamModel == trimmed) {
        return;
    }
    m_sarvamModel = trimmed;
    persistValue(SettingsKeys::kSarvamModel.toString(), trimmed);
    emit sarvamModelChanged();
}

QString AppSettings::sarvamLanguage() const {
    return m_sarvamLanguage;
}

void AppSettings::setSarvamLanguage(const QString& language) {
    const QString trimmed = language.trimmed().isEmpty() ? kDefaultSarvamLanguage : language.trimmed();
    if (m_sarvamLanguage == trimmed) {
        return;
    }
    m_sarvamLanguage = trimmed;
    persistValue(SettingsKeys::kSarvamLanguage.toString(), trimmed);
    emit sarvamLanguageChanged();
}

QString AppSettings::tinyAsrLanguage() const {
    return m_tinyAsrLanguage;
}

void AppSettings::setTinyAsrLanguage(const QString& language) {
    if (m_tinyAsrLanguage == language) {
        return;
    }
    m_tinyAsrLanguage = language;
    persistValue(SettingsKeys::kTinyAsrLanguage.toString(), language);
    emit tinyAsrLanguageChanged();
}

QString AppSettings::cohereLanguage() const {
    return m_cohereLanguage;
}

void AppSettings::setCohereLanguage(const QString& language) {
    const QString normalized = normalizeCohereLanguage(language);
    if (m_cohereLanguage == normalized) {
        return;
    }
    m_cohereLanguage = normalized;
    persistValue(SettingsKeys::kCohereLanguage.toString(), normalized);
    emit cohereLanguageChanged();
}

QString AppSettings::cohereTranscriptStyle() const {
    return m_cohereTranscriptStyle;
}

void AppSettings::setCohereTranscriptStyle(const QString& style) {
    const QString normalized = normalizeCohereTranscriptStyle(style);
    if (m_cohereTranscriptStyle == normalized) {
        return;
    }
    m_cohereTranscriptStyle = normalized;
    persistValue(SettingsKeys::kCohereTranscriptStyle.toString(), normalized);
    emit cohereTranscriptStyleChanged();
}

QString AppSettings::sarvamMode() const {
    return m_sarvamMode;
}

void AppSettings::setSarvamMode(const QString& mode) {
    QString trimmed = mode.trimmed().toLower();
    if (trimmed != u"transcribe"_s && trimmed != u"codemix"_s && trimmed != u"translit"_s && trimmed != u"verbatim"_s) {
        trimmed = kDefaultSarvamMode;
    }
    if (m_sarvamMode == trimmed) {
        return;
    }
    m_sarvamMode = trimmed;
    persistValue(SettingsKeys::kSarvamMode.toString(), trimmed);
    emit sarvamModeChanged();
}

QString AppSettings::sarvamStylePreset() const {
    return m_sarvamStylePreset;
}

void AppSettings::setSarvamStylePreset(const QString& preset) {
    QString trimmed = preset.trimmed().toLower();
    if (trimmed != u"clean"_s && trimmed != u"light"_s && trimmed != u"none"_s) {
        trimmed = kDefaultSarvamStylePreset;
    }
    if (m_sarvamStylePreset == trimmed) {
        return;
    }
    m_sarvamStylePreset = trimmed;
    persistValue(SettingsKeys::kSarvamStylePreset.toString(), trimmed);
    emit sarvamStylePresetChanged();
}

QString AppSettings::sarvamStyleRules() const {
    return m_sarvamStyleRules;
}

void AppSettings::setSarvamStyleRules(const QString& rules) {
    if (m_sarvamStyleRules == rules) {
        return;
    }
    m_sarvamStyleRules = rules;
    persistValue(SettingsKeys::kSarvamStyleRules.toString(), rules);
    emit sarvamStyleRulesChanged();
}

QString AppSettings::sarvamCustomVocabulary() const {
    return m_sarvamCustomVocabulary;
}

void AppSettings::setSarvamCustomVocabulary(const QString& vocabulary) {
    if (m_sarvamCustomVocabulary == vocabulary) {
        return;
    }
    m_sarvamCustomVocabulary = vocabulary;
    persistValue(SettingsKeys::kSarvamCustomVocabulary.toString(), vocabulary);
    emit sarvamCustomVocabularyChanged();
}

QString AppSettings::cleanupMode() const {
    return m_cleanupMode;
}

void AppSettings::setCleanupMode(const QString& mode) {
    const QString raw = mode.trimmed().toLower();
    const QString norm = (raw == u"local"_s || raw == u"1"_s)
                             ? u"Local"_s
                             : ((raw == u"groq"_s || raw == u"2"_s) ? u"Groq"_s : u"Off"_s);
    if (m_cleanupMode == norm) {
        return;
    }
    m_cleanupMode = norm;
    const bool groqOn = (norm == u"Groq"_s);
    m_llmEnabled = groqOn;
    persistValue(SettingsKeys::kSpeechCleanupMode.toString(), norm);
    persistValue(SettingsKeys::kGroqLlmEnabled.toString(), groqOn);
    emit cleanupModeChanged();
    emit llmEnabledChanged();
}

bool AppSettings::llmEnabled() const {
    return m_llmEnabled;
}

void AppSettings::setLlmEnabled(bool enabled) {
    if (enabled) {
        setCleanupMode(u"Groq"_s);
    } else if (m_cleanupMode == u"Groq"_s) {
        setCleanupMode(u"Off"_s);
    } else if (m_llmEnabled) {
        m_llmEnabled = false;
        persistValue(u"Groq/LlmEnabled"_s, false);
        emit llmEnabledChanged();
    }
}

QString AppSettings::llmModel() const {
    return m_llmModel;
}

void AppSettings::setLlmModel(const QString& model) {
    if (m_llmModel == model) {
        return;
    }
    m_llmModel = model;
    persistValue(u"Groq/LlmModel"_s, model);
    emit llmModelChanged();
}

QString AppSettings::llmPreset() const {
    return m_llmPreset;
}

void AppSettings::setLlmPreset(const QString& preset) {
    if (m_llmPreset == preset) {
        return;
    }
    m_llmPreset = preset;
    persistValue(u"Groq/LlmPreset"_s, preset);
    emit llmPresetChanged();
}

QString AppSettings::llmCustomPrompt() const {
    return m_llmCustomPrompt;
}

void AppSettings::setLlmCustomPrompt(const QString& prompt) {
    if (m_llmCustomPrompt == prompt) {
        return;
    }
    m_llmCustomPrompt = prompt;
    persistValue(u"Groq/LlmCustomPrompt"_s, prompt);
    emit llmCustomPromptChanged();
}

double AppSettings::llmTemperature() const {
    return m_llmTemperature;
}

void AppSettings::setLlmTemperature(double temperature) {
    if (qFuzzyCompare(m_llmTemperature, temperature)) {
        return;
    }
    m_llmTemperature = temperature;
    persistValue(u"Groq/LlmTemperature"_s, temperature);
    emit llmTemperatureChanged();
}

QString AppSettings::formattedLlmTemperature() const {
    return QString::number(m_llmTemperature, 'f', 2);
}

bool AppSettings::soundEnabled() const {
    return m_soundEnabled;
}

void AppSettings::setSoundEnabled(bool enabled) {
    if (m_soundEnabled == enabled) {
        return;
    }
    m_soundEnabled = enabled;
    persistValue(u"Audio/SoundEnabled"_s, enabled);
    emit soundEnabledChanged();
}

bool AppSettings::notificationsEnabled() const {
    return m_notificationsEnabled;
}

void AppSettings::setNotificationsEnabled(bool enabled) {
    if (m_notificationsEnabled == enabled) {
        return;
    }
    m_notificationsEnabled = enabled;
    persistValue(u"notifications/enabled"_s, enabled);
    emit notificationsEnabledChanged();
}

bool AppSettings::notificationsTranscriptionEnabled() const {
    return m_notificationsTranscriptionEnabled;
}

void AppSettings::setNotificationsTranscriptionEnabled(bool enabled) {
    if (m_notificationsTranscriptionEnabled == enabled) {
        return;
    }
    m_notificationsTranscriptionEnabled = enabled;
    persistValue(u"notifications/transcription"_s, enabled);
    emit notificationsTranscriptionEnabledChanged();
}

bool AppSettings::notificationsModelEnabled() const {
    return m_notificationsModelEnabled;
}

void AppSettings::setNotificationsModelEnabled(bool enabled) {
    if (m_notificationsModelEnabled == enabled) {
        return;
    }
    m_notificationsModelEnabled = enabled;
    persistValue(u"notifications/model"_s, enabled);
    emit notificationsModelEnabledChanged();
}

bool AppSettings::notificationsAudioEnabled() const {
    return m_notificationsAudioEnabled;
}

void AppSettings::setNotificationsAudioEnabled(bool enabled) {
    if (m_notificationsAudioEnabled == enabled) {
        return;
    }
    m_notificationsAudioEnabled = enabled;
    persistValue(u"notifications/audio"_s, enabled);
    emit notificationsAudioEnabledChanged();
}

bool AppSettings::notificationsFailoverEnabled() const {
    return m_notificationsFailoverEnabled;
}

void AppSettings::setNotificationsFailoverEnabled(bool enabled) {
    if (m_notificationsFailoverEnabled == enabled) {
        return;
    }
    m_notificationsFailoverEnabled = enabled;
    persistValue(u"notifications/failover"_s, enabled);
    emit notificationsFailoverEnabledChanged();
}

bool AppSettings::notificationsSystemEnabled() const {
    return m_notificationsSystemEnabled;
}

void AppSettings::setNotificationsSystemEnabled(bool enabled) {
    if (m_notificationsSystemEnabled == enabled) {
        return;
    }
    m_notificationsSystemEnabled = enabled;
    persistValue(u"notifications/system"_s, enabled);
    emit notificationsSystemEnabledChanged();
}

QString AppSettings::systemPromptForPreset(const QString& preset) const {
    return PresetProvider::systemPromptForPreset(preset, m_llmCustomPrompt);
}

QString& AppSettings::apiKeyRef(ApiKeyKind kind) {
    if (kind == ApiKeyKind::Groq) {
        return m_groqApiKey;
    }
    if (kind == ApiKeyKind::Gemini) {
        return m_geminiApiKey;
    }
    if (kind == ApiKeyKind::Sarvam) {
        return m_sarvamApiKey;
    }
    return m_metaMusaApiKey;
}

void AppSettings::emitApiKeyChanged(ApiKeyKind kind) {
    if (kind == ApiKeyKind::Groq) {
        emit groqApiKeyChanged();
    } else if (kind == ApiKeyKind::Gemini) {
        emit geminiApiKeyChanged();
    } else if (kind == ApiKeyKind::Sarvam) {
        emit sarvamApiKeyChanged();
    } else {
        emit metaMusaApiKeyChanged();
    }
}

void AppSettings::loadApiKey(ApiKeyKind kind) {
    const QString keychainKey = (kind == ApiKeyKind::Groq)       ? QString::fromLatin1(kGroqKeychainKey)
                                : (kind == ApiKeyKind::Gemini)   ? QString::fromLatin1(kGeminiKeychainKey)
                                : (kind == ApiKeyKind::MetaMusa) ? QString::fromLatin1(kMetaMusaKeychainKey)
                                                                 : QString::fromLatin1(kSarvamKeychainKey);
    const QString settingsKey = (kind == ApiKeyKind::Groq)       ? kGroqSettingsKey
                                : (kind == ApiKeyKind::Gemini)   ? kGeminiSettingsKey
                                : (kind == ApiKeyKind::MetaMusa) ? kMetaMusaSettingsKey
                                                                 : kSarvamSettingsKey;

    auto* readJob = new QKeychain::ReadPasswordJob(QString::fromLatin1(kKeychainService));
    readJob->setKey(keychainKey);
    readJob->setAutoDelete(true);

    connect(readJob, &QKeychain::ReadPasswordJob::finished, this, [this, kind, settingsKey](QKeychain::Job* job) {
        auto* readJob = static_cast<QKeychain::ReadPasswordJob*>(job);
        if (!readJob->error()) {
            const QString key = readJob->textData().trimmed();
            if (!key.isEmpty()) {
                applyLoadedApiKey(kind, key);
                return;
            }
        }

        QSettings settings;
        QString fallback = settings.value(settingsKey).toString().trimmed();
        if (fallback.isEmpty() && kind == ApiKeyKind::Groq) {
            fallback = settings.value(kGroqLegacySettingsKey).toString().trimmed();
            if (!fallback.isEmpty()) {
                settings.setValue(settingsKey, fallback);
            }
        }
        if (!fallback.isEmpty()) {
            applyLoadedApiKey(kind, fallback);
        }
    });

    readJob->start();
}

void AppSettings::applyLoadedApiKey(ApiKeyKind kind, const QString& key) {
    auto& current = apiKeyRef(kind);
    if (!current.isEmpty()) {
        return;
    }
    current = key;
    emitApiKeyChanged(kind);
}

void AppSettings::persistApiKey(ApiKeyKind kind, const QString& value) {
    const QString keychainKey = (kind == ApiKeyKind::Groq)       ? QString::fromLatin1(kGroqKeychainKey)
                                : (kind == ApiKeyKind::Gemini)   ? QString::fromLatin1(kGeminiKeychainKey)
                                : (kind == ApiKeyKind::MetaMusa) ? QString::fromLatin1(kMetaMusaKeychainKey)
                                                                 : QString::fromLatin1(kSarvamKeychainKey);
    const QString settingsKey = (kind == ApiKeyKind::Groq)       ? kGroqSettingsKey
                                : (kind == ApiKeyKind::Gemini)   ? kGeminiSettingsKey
                                : (kind == ApiKeyKind::MetaMusa) ? kMetaMusaSettingsKey
                                                                 : kSarvamSettingsKey;
    const QString legacyKey = (kind == ApiKeyKind::Groq) ? kGroqLegacySettingsKey : QString();

    QSettings settings;
    if (value.isEmpty()) {
        settings.remove(settingsKey);
        if (!legacyKey.isEmpty()) {
            settings.remove(legacyKey);
        }

        auto* deleteJob = new QKeychain::DeletePasswordJob(QString::fromLatin1(kKeychainService));
        deleteJob->setKey(keychainKey);
        deleteJob->setAutoDelete(true);
        connect(deleteJob, &QKeychain::DeletePasswordJob::finished, this, [](QKeychain::Job* job) {
            if (job->error() && job->error() != QKeychain::EntryNotFound) {
                qWarning() << "AppSettings: Failed to delete API key:" << job->errorString();
            }
            reloadDaemon();
        });
        deleteJob->start();
        return;
    }

    auto* writeJob = new QKeychain::WritePasswordJob(QString::fromLatin1(kKeychainService));
    writeJob->setKey(keychainKey);
    writeJob->setTextData(value);
    writeJob->setAutoDelete(true);

    connect(
        writeJob, &QKeychain::WritePasswordJob::finished, this, [value, settingsKey, legacyKey](QKeychain::Job* job) {
            QSettings settings;
            if (job->error()) {
                qWarning() << "AppSettings: Keychain write failed, using configuration fallback:" << job->errorString();
                settings.setValue(settingsKey, value);
            } else {
                settings.remove(settingsKey);
                if (!legacyKey.isEmpty()) {
                    settings.remove(legacyKey);
                }
            }
            reloadDaemon();
        });

    writeJob->start();
}

void AppSettings::persistValue(const QString& key, const QVariant& value) {
    if (auto* sc = SettingsClient::instance()) {
        sc->setSetting(key, value);
    }
}

void AppSettings::reloadDaemon() {
    if (auto* sc = SettingsClient::instance()) {
        sc->reloadSettings();
    }
}
