#include "ModelDownloader.h"

#include "LoggingCategories.h"

#include "NetworkTlsHelper.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QHttpHeaders>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QUrl>

using namespace Qt::StringLiterals;

ModelDownloader::ModelDownloader(QObject* parent)
    : QObject(parent) { }

ModelDownloader::~ModelDownloader() {
    cleanupActiveDownload();
}

bool ModelDownloader::startDownload(const QString& modelId, const QString& modelName, const QString& downloadUrl,
                                    const QString& destinationPath, qint64 expectedSizeBytes,
                                    const QByteArray& expectedSha256) {
    if (isDownloadingAny()) {
        setLastError(tr("Another model download is currently in progress."));
        return false;
    }

    if (expectedSha256.size() != QCryptographicHash::hashLength(QCryptographicHash::Sha256) || expectedSizeBytes <= 0 ||
        modelId.isEmpty()) {
        setLastError(tr("Missing or invalid model ID, size or SHA-256 checksum."));
        return false;
    }
    if (QFileInfo(destinationPath).isSymLink()) {
        setLastError(tr("Cannot install a model through a symbolic link."));
        return false;
    }

    setLastError({});
    m_downloadingModelId = modelId;
    m_downloadingModelName = modelName;
    m_hash.reset();
    m_bytesWritten = 0;
    m_expectedSizeBytes = expectedSizeBytes;
    m_expectedSha256 = expectedSha256;
    m_downloadAbortReason.clear();
    m_currentProgress = 0.0;
    m_currentBytesReceived = 0;
    m_currentTotalBytes = expectedSizeBytes;
    m_currentSpeedFormatted.clear();
    m_lastSpeedBytes = 0;
    m_lastSpeedTimeMs = 0;
    m_downloadTimer.restart();

    m_partFile = std::make_unique<QSaveFile>(destinationPath);
    if (!m_partFile->open(QIODevice::WriteOnly)) {
        setLastError(tr("Failed to create temporary file for download: %1").arg(m_partFile->errorString()));
        cleanupActiveDownload();
        return false;
    }

    QNetworkRequest request {QUrl(downloadUrl)};
    NetworkTlsHelper::applySecureTls(request);
    request.setTransferTimeout(std::chrono::seconds(60));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QHttpHeaders headers;
    headers.append(QHttpHeaders::WellKnownHeader::UserAgent, u"Tattle/1.0 (Linux; Wayland)"_s);
    request.setHeaders(headers);

    qCDebug(lcSpeech) << "ModelDownloader: Starting download for" << modelId << "from" << downloadUrl;

    m_currentReply = m_nam.get(request);
    m_currentReply->setReadBufferSize(1024 * 1024);
    connect(m_currentReply, &QNetworkReply::readyRead, this, &ModelDownloader::onDownloadReadyRead);
    connect(m_currentReply, &QNetworkReply::downloadProgress, this, &ModelDownloader::onDownloadProgress);
    connect(m_currentReply, &QNetworkReply::finished, this, &ModelDownloader::onDownloadFinished);

    emit isDownloadingAnyChanged();
    if (isDownloadingAny()) {
        emit downloadProgressChanged(modelId, 0.0, 0, expectedSizeBytes, QString());
    }
    return true;
}

void ModelDownloader::cancelDownload(const QString& modelId) {
    if (!isDownloadingAny()) {
        return;
    }

    if (!modelId.isEmpty() && modelId != m_downloadingModelId) {
        return;
    }

    const QString cancelledId = m_downloadingModelId;
    qCDebug(lcSpeech) << "ModelDownloader: Cancelling download for" << cancelledId;

    cleanupActiveDownload();

    emit downloadProgressChanged(cancelledId, 0.0, 0, 0, QString());
    emit isDownloadingAnyChanged();
}

bool ModelDownloader::isDownloadingAny() const {
    return !m_downloadingModelId.isEmpty();
}

QString ModelDownloader::downloadingModelId() const {
    return m_downloadingModelId;
}

qreal ModelDownloader::downloadProgress() const {
    return m_currentProgress;
}

qint64 ModelDownloader::downloadBytesReceived() const {
    return m_currentBytesReceived;
}

qint64 ModelDownloader::downloadTotalBytes() const {
    return m_currentTotalBytes;
}

QString ModelDownloader::downloadSpeedFormatted() const {
    return m_currentSpeedFormatted;
}

QString ModelDownloader::downloadBytesFormatted() const {
    if (m_currentTotalBytes > 0) {
        return tr("%1 / %2").arg(formatBytes(m_currentBytesReceived), formatBytes(m_currentTotalBytes));
    }
    if (m_currentBytesReceived > 0) {
        return formatBytes(m_currentBytesReceived);
    }
    return {};
}

QString ModelDownloader::lastError() const {
    return m_lastError;
}

void ModelDownloader::onDownloadReadyRead() {
    if (!writePendingData()) {
        m_currentReply->abort();
    }
}

bool ModelDownloader::writePendingData() {
    const QByteArray chunk = m_currentReply->readAll();
    if (chunk.size() > m_expectedSizeBytes - m_bytesWritten) {
        m_downloadAbortReason = tr("Download for %1 exceeded catalogued size of %2.")
                                    .arg(m_downloadingModelName, formatBytes(m_expectedSizeBytes));
        return false;
    }
    if (m_partFile->write(chunk) != chunk.size()) {
        m_downloadAbortReason = tr("Failed to write download data to disk for %1: %2")
                                    .arg(m_downloadingModelName, m_partFile->errorString());
        return false;
    }
    m_hash.addData(chunk);
    m_bytesWritten += chunk.size();
    return true;
}

void ModelDownloader::onDownloadProgress(qint64 bytesReceived, qint64 bytesTotal) {
    if (!m_currentReply || m_downloadingModelId.isEmpty()) {
        return;
    }

    if (m_expectedSizeBytes > 0 && (bytesTotal > m_expectedSizeBytes || bytesReceived > m_expectedSizeBytes)) {
        m_downloadAbortReason = tr("Download size for %1 exceeds catalogued size of %2.")
                                    .arg(m_downloadingModelName, formatBytes(m_expectedSizeBytes));
        qCWarning(lcSpeech) << "ModelDownloader: Reported download size (" << qMax(bytesTotal, bytesReceived)
                            << "bytes) exceeds catalogued size (" << m_expectedSizeBytes << "bytes) for"
                            << m_downloadingModelId << ". Aborting.";
        m_currentReply->abort();
        return;
    }

    m_currentBytesReceived = bytesReceived;
    if (bytesTotal > 0) {
        m_currentTotalBytes = bytesTotal;
        m_currentProgress = static_cast<qreal>(bytesReceived) / static_cast<qreal>(bytesTotal);
    }

    const qint64 elapsedMs = m_downloadTimer.elapsed();
    if (elapsedMs - m_lastSpeedTimeMs >= 250 && elapsedMs > 0) {
        const qint64 bytesDelta = bytesReceived - m_lastSpeedBytes;
        const qint64 timeDeltaMs = elapsedMs - m_lastSpeedTimeMs;
        if (timeDeltaMs > 0) {
            const qreal speedBytesPerSec = (static_cast<qreal>(bytesDelta) * 1000.0) / static_cast<qreal>(timeDeltaMs);
            m_currentSpeedFormatted = tr("%1/s").arg(formatBytes(static_cast<qint64>(speedBytesPerSec)));
        }
        m_lastSpeedBytes = bytesReceived;
        m_lastSpeedTimeMs = elapsedMs;
    }

    emit downloadProgressChanged(m_downloadingModelId, m_currentProgress, bytesReceived, m_currentTotalBytes,
                                 m_currentSpeedFormatted);
}

void ModelDownloader::onDownloadFinished() {
    if (!m_currentReply) {
        return;
    }

    const QString modelId = m_downloadingModelId;
    const int status = m_currentReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QString failureMessage = m_downloadAbortReason;
    if (failureMessage.isEmpty()) {
        if (m_currentReply->error() != QNetworkReply::NoError || status < 200 || status >= 300) {
            failureMessage =
                tr("Download failed for %1: %2").arg(m_downloadingModelName, m_currentReply->errorString());
        } else if (!writePendingData()) {
            failureMessage = m_downloadAbortReason;
        } else if (m_bytesWritten != m_expectedSizeBytes) {
            failureMessage = tr("Download size mismatch for %1: expected %2 bytes, received %3.")
                                 .arg(m_downloadingModelName)
                                 .arg(m_expectedSizeBytes)
                                 .arg(m_bytesWritten);
        } else if (m_hash.result() != m_expectedSha256) {
            failureMessage =
                tr("Download integrity check failed for %1: SHA-256 mismatch.").arg(m_downloadingModelName);
        } else if (!m_partFile->commit()) {
            failureMessage = tr("Failed to install %1: %2").arg(m_downloadingModelName, m_partFile->errorString());
        }
    }

    m_currentReply->deleteLater();
    m_currentReply = nullptr;
    cleanupActiveDownload();

    if (failureMessage.isEmpty()) {
        emit isDownloadingAnyChanged();
        emit downloadFinished(modelId, true, QString());
        return;
    }

    qCWarning(lcSpeech) << "ModelDownloader: Download failed for" << modelId << ":" << failureMessage;
    setLastError(failureMessage);
    emit downloadProgressChanged(modelId, 0.0, 0, 0, QString());
    emit isDownloadingAnyChanged();
    emit downloadFinished(modelId, false, failureMessage);
}

void ModelDownloader::setLastError(const QString& error) {
    if (m_lastError != error) {
        m_lastError = error;
        emit lastErrorChanged(m_lastError);
    }
}

void ModelDownloader::cleanupActiveDownload() {
    if (m_currentReply) {
        m_currentReply->disconnect(this);
        m_currentReply->abort();
        m_currentReply->deleteLater();
        m_currentReply = nullptr;
    }

    m_partFile.reset();
    m_downloadingModelId.clear();
    m_downloadingModelName.clear();
    m_expectedSizeBytes = 0;
    m_expectedSha256.clear();
    m_downloadAbortReason.clear();
    m_currentProgress = 0.0;
    m_currentBytesReceived = 0;
    m_currentTotalBytes = 0;
    m_currentSpeedFormatted.clear();
}

QString ModelDownloader::formatBytes(qint64 bytes) {
    if (bytes < 0) {
        return u"0 B"_s;
    }
    const auto b = static_cast<qreal>(bytes);
    if (b < 1024.0) {
        return QString::number(bytes) + u" B"_s;
    }
    if (b < 1024.0 * 1024.0) {
        return QString::number(b / 1024.0, 'f', 1) + u" KiB"_s;
    }
    if (b < 1024.0 * 1024.0 * 1024.0) {
        return QString::number(b / (1024.0 * 1024.0), 'f', 1) + u" MiB"_s;
    }
    return QString::number(b / (1024.0 * 1024.0 * 1024.0), 'f', 2) + u" GiB"_s;
}
