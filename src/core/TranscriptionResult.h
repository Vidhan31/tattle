#pragma once

#include <QString>
#include <QStringList>

struct TranscriptionResult {
    enum class LanguageSource {
        Unknown = 0,
        ModelEnglishOnly,
        UserSelected,
        Detected,
    };

    QString text;
    bool isCloud = false;
    QString providerId;
    QString modelId;
    QString language;
    LanguageSource languageSource = LanguageSource::Unknown;
    bool alreadyFormatted = false;
    QStringList protectedTerms;

    static QString normalizeLanguageTag(const QString& raw) {
        QString s = raw.trimmed().toLower();
        s.replace(QLatin1Char('_'), QLatin1Char('-'));
        if (s == QLatin1String("auto") || s == QLatin1String("unknown") || s == QLatin1String("und")) {
            return {};
        }
        return s;
    }

    static bool isEnglishTag(const QString& raw) {
        const QString tag = normalizeLanguageTag(raw);
        if (tag.isEmpty()) {
            return false;
        }
        return tag == QLatin1String("en") || tag == QLatin1String("english") || tag.startsWith(QLatin1String("en-"));
    }

    [[nodiscard]] bool isEstablishedEnglish() const {
        if (languageSource == LanguageSource::Unknown) {
            return false;
        }
        if (languageSource == LanguageSource::ModelEnglishOnly) {
            return language.isEmpty() || isEnglishTag(language);
        }
        return isEnglishTag(language);
    }

    [[nodiscard]] bool isParakeetFamily() const {
        return modelId.contains(QLatin1String("parakeet"), Qt::CaseInsensitive);
    }
};
