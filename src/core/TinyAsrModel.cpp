#include "TinyAsrModel.h"

#include "WavDecoder.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QTemporaryFile>
#include <QThread>

#include <algorithm>
#include <array>

#include <zlib.h>

using namespace Qt::StringLiterals;

namespace {

QByteArray readAsset(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool unpackModel(const QString& path, QTemporaryFile& unpacked) {
    std::unique_ptr<gzFile_s, decltype(&gzclose)> source {gzopen(QFile::encodeName(path).constData(), "rb"), gzclose};
    if (!source || gzdirect(source.get()) != 0 || !unpacked.open()) {
        return false;
    }

    // Bound expansion even when an installed model file was replaced outside Tattle.
    constexpr qint64 maxModelBytes = 64 * 1024 * 1024;
    std::array<char, 64 * 1024> buffer {};
    int bytes = 0;
    while ((bytes = gzread(source.get(), buffer.data(), buffer.size())) > 0) {
        if (unpacked.pos() + bytes > maxModelBytes || unpacked.write(buffer.data(), bytes) != bytes) {
            return false;
        }
    }
    return gzclose(source.release()) == Z_OK && bytes == 0 && unpacked.flush();
}

bool drainWords(tinyasr_file* file, const std::function<bool()>& cancelled, QString& text) {
    while (!cancelled()) {
        const char* json = tinyasr_file_next(file);
        if (!json) {
            return true;
        }
        const QJsonDocument document = QJsonDocument::fromJson(QByteArray::fromRawData(json, qstrlen(json)));
        if (!document.isArray()) {
            return false;
        }
        const QJsonArray words = document.array();
        for (const auto value : words) {
            const QJsonObject word = value.toObject();
            if (!text.isEmpty() && !word.value(u"join"_s).toBool()) {
                text += u' ';
            }
            text += word.value(u"text"_s).toString();
        }
    }
    return true;
}

} // namespace

bool TinyAsrModel::load(const QString& path, QString& error) {
    QTemporaryFile unpacked;
    if (!unpackModel(path, unpacked)) {
        error = QCoreApplication::translate(
            "TinyAsrModel", "Could not unpack the TinyASR model. Check free disk space or download the model again.");
        return false;
    }

    const QByteArray vad = readAsset(u":/tinyasr/silero_vad.onnx"_s);
    QTemporaryFile vadFile;
    if (vad.isEmpty() || !vadFile.open() || vadFile.write(vad) != vad.size() || !vadFile.flush()) {
        error = QCoreApplication::translate("TinyAsrModel", "Could not prepare the TinyASR voice activity detector.");
        return false;
    }
    std::array<char, 512> details {};
    m_model.reset(tinyasr_load_file(QFile::encodeName(unpacked.fileName()).constData(),
                                    QFile::encodeName(vadFile.fileName()).constData(), details.data(), details.size()));
    if (!m_model) {
        error = QCoreApplication::translate("TinyAsrModel", "Could not initialize the TinyASR model: %1")
                    .arg(QString::fromUtf8(details.data()));
        return false;
    }

    const auto threads = static_cast<uint32_t>(std::clamp(QThread::idealThreadCount(), 1, 4));
    tinyasr_set_threads(m_model.get(), threads);
    const uint32_t languageCount = tinyasr_lang_count(m_model.get());
    for (uint32_t i = 0; i < languageCount; ++i) {
        if (i > 0) {
            m_languages += ',';
        }
        m_languages += tinyasr_lang(m_model.get(), i);
    }

    if (languageCount > 1) {
        const QByteArray lid = readAsset(u":/tinyasr/tinylid.bin"_s);
        m_lid.reset(tinylid_load(reinterpret_cast<const uint8_t*>(lid.constData()), static_cast<size_t>(lid.size())));
        if (!m_lid || tinylid_set_vad(m_lid.get(), reinterpret_cast<const uint8_t*>(vad.constData()),
                                      static_cast<size_t>(vad.size())) != 0) {
            error = QCoreApplication::translate("TinyAsrModel", "Could not initialize TinyASR language detection.");
            return false;
        }
        tinylid_set_threads(m_lid.get(), threads);
    }
    return true;
}

QString TinyAsrModel::transcribe(std::span<const float> pcm, const QString& language, const QString& prompt,
                                 const std::function<bool()>& cancelled, QString& detectedLanguage,
                                 QString& error) const {
    QByteArray code = language.toUtf8();
    if (!m_languages.split(',').contains(code)) {
        code = m_languages;
        if (m_lid) {
            std::array<char, 32> detected {};
            constexpr size_t detectionSamples = WavDecoder::DefaultTargetSampleRate * 60;
            const int result = tinylid_detect(m_lid.get(), pcm.data(), std::min(pcm.size(), detectionSamples),
                                              code.constData(), detected.data(), detected.size(), nullptr);
            if (result < 0) {
                error = QCoreApplication::translate("TinyAsrModel", "TinyASR language detection failed.");
                return {};
            }
            if (result == 0) {
                return {};
            }
            code = detected.data();
        }
    }
    if (cancelled()) {
        return {};
    }

    std::array<char, 512> details {};
    const std::unique_ptr<tinyasr_file, decltype(&tinyasr_file_free)> file {
        tinyasr_file_new(m_model.get(), code.constData(), 0, details.data(), details.size()), tinyasr_file_free};
    if (!file) {
        error = QCoreApplication::translate("TinyAsrModel", "Could not start TinyASR transcription: %1")
                    .arg(QString::fromUtf8(details.data()));
        return {};
    }
    if (!prompt.isEmpty()) {
        tinyasr_file_set_context(file.get(), prompt.toUtf8().constData(), nullptr, nullptr, 0);
    }
    detectedLanguage = QString::fromUtf8(tinyasr_file_lang(file.get()));

    QString text;
    constexpr size_t chunkSamples = WavDecoder::DefaultTargetSampleRate * 2;
    for (size_t offset = 0; offset < pcm.size() && !cancelled(); offset += chunkSamples) {
        const auto chunk = pcm.subspan(offset, std::min(chunkSamples, pcm.size() - offset));
        tinyasr_file_push(file.get(), chunk.data(), chunk.size());
        if (!drainWords(file.get(), cancelled, text)) {
            error = QCoreApplication::translate("TinyAsrModel", "TinyASR returned an invalid transcript.");
            return {};
        }
    }
    if (!cancelled()) {
        tinyasr_file_finish(file.get());
        if (!drainWords(file.get(), cancelled, text)) {
            error = QCoreApplication::translate("TinyAsrModel", "TinyASR returned an invalid transcript.");
            return {};
        }
    }
    return text.trimmed();
}
