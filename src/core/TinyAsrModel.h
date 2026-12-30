#pragma once

#include <QByteArray>
#include <QString>

#include <functional>
#include <memory>
#include <span>

#include <tinyasr.h>
#include <tinylid.h>

class TinyAsrModel {
public:
    bool load(const QString& path, QString& error);
    QString transcribe(std::span<const float> pcm, const QString& language, const QString& prompt,
                       const std::function<bool()>& cancelled, QString& detectedLanguage, QString& error) const;

private:
    std::unique_ptr<tinyasr_models, decltype(&tinyasr_free)> m_model {nullptr, tinyasr_free};
    std::unique_ptr<TinylidModel, decltype(&tinylid_free)> m_lid {nullptr, tinylid_free};
    QByteArray m_languages;
};
