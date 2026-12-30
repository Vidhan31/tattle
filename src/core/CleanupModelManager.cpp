#include "CleanupModelManager.h"

#include "LoggingCategories.h"

#include "ModelDownloader.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHttpHeaders>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>

#ifdef TATTLE_HAS_LIBARCHIVE
#include <archive.h>
#include <archive_entry.h>
#endif

using namespace Qt::StringLiterals;

namespace {

bool sha256OfFile(const QString& path, QString& outHex, qint64& outSize, QString& outError) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        outError = QObject::tr("Failed to open file for verification: %1").arg(file.errorString());
        return false;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 total = 0;
    while (!file.atEnd()) {
        const QByteArray chunk = file.read(64 * 1024);
        if (chunk.isEmpty() && file.error() != QFile::NoError) {
            outError = QObject::tr("Failed reading file during verification: %1").arg(file.errorString());
            return false;
        }
        hash.addData(chunk);
        total += chunk.size();
    }
    outHex = QString::fromLatin1(hash.result().toHex()).toLower();
    outSize = total;
    return true;
}

bool isSafeRelativeMemberPath(const QString& path) {
    if (path.isEmpty() || path.startsWith(QLatin1Char('/')) || path.contains(QLatin1Char('\\'))) {
        return false;
    }
    const QStringList parts = path.split(QLatin1Char('/'));
    for (const QString& part : parts) {
        if (part.isEmpty() || part == u"."_s || part == u".."_s) {
            return false;
        }
    }
    return true;
}

} // namespace

CleanupModelManager::CleanupModelManager(QObject* parent)
    : QObject(parent) {
    m_modelsRootDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/models"_s;
    refreshStatus();
}

CleanupModelManager::~CleanupModelManager() {
    cleanupTransfer(true);
}

QList<CleanupModelManager::ManifestMember> CleanupModelManager::pinnedMembers() {
    return {
        ManifestMember {
            .archivePath = u"cleanup-v3/runtime.json"_s,
            .fileName = u"runtime.json"_s,
            .sizeBytes = 57391,
            .sha256Hex = u"257880bae3920c19d96a77b5e81ed3024762b5f26c0d88775b7bc529e80b4d3c"_s,
        },
        ManifestMember {
            .archivePath = u"cleanup-v3/tokenizer.json"_s,
            .fileName = u"tokenizer.json"_s,
            .sizeBytes = 3584171,
            .sha256Hex = u"688b8465db1b50e35d32988347ece2923244b57f4f00db0dffde1b51940ffcbe"_s,
        },
        ManifestMember {
            .archivePath = u"cleanup-v3/cleanup_tagger_v3.int8.onnx"_s,
            .fileName = u"cleanup_tagger_v3.int8.onnx"_s,
            .sizeBytes = 32565924,
            .sha256Hex = u"432c7dcecd4e28af0f6a54af746636ba760f087ccdd08b239cd8485c68e927b7"_s,
        },
    };
}

void CleanupModelManager::setModelsRootDirectory(const QString& rootDir) {
    if (m_modelsRootDir != rootDir) {
        m_modelsRootDir = rootDir;
        refreshStatus();
    }
}

QString CleanupModelManager::modelsRootDirectory() const {
    return m_modelsRootDir;
}

QString CleanupModelManager::cleanupRootDirectory() const {
    return m_modelsRootDir + u"/"_s + QLatin1String(kBundleDirName);
}

QString CleanupModelManager::activePointerPath() const {
    return cleanupRootDirectory() + u"/active"_s;
}

QString CleanupModelManager::activeBundlePath() const {
    return m_activeBundlePath;
}

bool CleanupModelManager::isInstalled() const {
    return m_isInstalled;
}

bool CleanupModelManager::isDownloading() const {
    return m_isDownloading;
}

qreal CleanupModelManager::downloadProgress() const {
    return m_progress;
}

qint64 CleanupModelManager::bytesReceived() const {
    return m_bytesReceived;
}

qint64 CleanupModelManager::totalBytes() const {
    return m_totalBytes;
}

QString CleanupModelManager::downloadBytesFormatted() const {
    if (m_totalBytes > 0 && m_isDownloading) {
        return tr("%1 / %2").arg(ModelDownloader::formatBytes(m_bytesReceived),
                                 ModelDownloader::formatBytes(m_totalBytes));
    }
    return ModelDownloader::formatBytes(kExpectedArchiveSizeBytes);
}

QString CleanupModelManager::lastError() const {
    return m_lastError;
}

QString CleanupModelManager::resolveActiveBundlePath() const {
    QFile pointer(activePointerPath());
    if (!pointer.open(QIODevice::ReadOnly)) {
        return {};
    }
    const QString digest = QString::fromUtf8(pointer.readAll()).trimmed();
    if (digest.size() != 64 || !isSafeRelativeMemberPath(digest)) {
        return {};
    }
    return cleanupRootDirectory() + u"/"_s + digest;
}

void CleanupModelManager::refreshStatus() {
    const QString candidate = resolveActiveBundlePath();
    QString err;
    const bool valid = !candidate.isEmpty() && verifyInstalledBundle(candidate, err);
    const bool changed = (m_isInstalled != valid) || (m_activeBundlePath != (valid ? candidate : QString()));
    m_isInstalled = valid;
    m_activeBundlePath = valid ? candidate : QString();
    if (changed) {
        emit statusChanged();
    }
}

bool CleanupModelManager::verifyInstalledBundle(const QString& bundleDir, QString& outError) {
    const QDir dir(bundleDir);
    if (!dir.exists()) {
        outError = tr("Cleanup bundle directory does not exist.");
        return false;
    }
    for (const ManifestMember& m : pinnedMembers()) {
        const QString filePath = dir.filePath(m.fileName);
        const QFileInfo fi(filePath);
        if (!fi.exists() || !fi.isFile() || fi.isSymLink()) {
            outError = tr("Missing or invalid cleanup file: %1").arg(m.fileName);
            return false;
        }
        if (fi.size() != m.sizeBytes) {
            outError = tr("Cleanup file size mismatch for %1.").arg(m.fileName);
            return false;
        }
        QString actualHash;
        qint64 actualSize = 0;
        if (!sha256OfFile(filePath, actualHash, actualSize, outError)) {
            return false;
        }
        if (actualSize != m.sizeBytes || actualHash != m.sha256Hex) {
            outError = tr("Cleanup file integrity check failed for %1.").arg(m.fileName);
            return false;
        }
    }
    return true;
}

bool CleanupModelManager::extractAndVerifyArchive(const QString& archivePath, const QString& stagingDir,
                                                  const QString& expectedArchiveSha256, qint64 expectedArchiveSize,
                                                  const QList<ManifestMember>& members, QString& outError) {
#ifndef TATTLE_HAS_LIBARCHIVE
    (void)archivePath;
    (void)stagingDir;
    (void)expectedArchiveSha256;
    (void)expectedArchiveSize;
    (void)members;
    outError = tr("ZIP archive extraction support (libarchive) is unavailable in this build.");
    return false;
#else
    QString actualArchiveHash;
    qint64 actualArchiveSize = 0;
    if (!sha256OfFile(archivePath, actualArchiveHash, actualArchiveSize, outError)) {
        return false;
    }
    if (expectedArchiveSize > 0 && actualArchiveSize != expectedArchiveSize) {
        outError = tr("Cleanup archive size mismatch.");
        return false;
    }
    if (!expectedArchiveSha256.isEmpty() && actualArchiveHash != expectedArchiveSha256.toLower()) {
        outError = tr("Cleanup archive SHA-256 verification failed.");
        return false;
    }

    QHash<QString, ManifestMember> manifestMap;
    for (const auto& m : members) {
        manifestMap.insert(m.archivePath, m);
    }
    if (manifestMap.isEmpty()) {
        outError = tr("Cleanup manifest is empty.");
        return false;
    }

    QDir rootDir(stagingDir);
    if (!rootDir.mkpath(u"."_s)) {
        outError = tr("Failed to create staging directory for cleanup model.");
        return false;
    }

    struct archive* a = archive_read_new();
    if (!a) {
        outError = tr("Failed to initialize archive reader.");
        return false;
    }
    archive_read_support_format_zip(a);
    const QByteArray nativePath = QFile::encodeName(archivePath);
    if (archive_read_open_filename(a, nativePath.constData(), 64 * 1024) != ARCHIVE_OK) {
        outError = tr("Failed to open cleanup archive: %1").arg(QString::fromUtf8(archive_error_string(a)));
        archive_read_free(a);
        return false;
    }

    QSet<QString> seenMembers;
    struct archive_entry* entry = nullptr;
    bool ok = true;
    while (true) {
        const int r = archive_read_next_header(a, &entry);
        if (r == ARCHIVE_EOF) {
            break;
        }
        if (r != ARCHIVE_OK) {
            outError = tr("Corrupted cleanup archive entry: %1").arg(QString::fromUtf8(archive_error_string(a)));
            ok = false;
            break;
        }

        const char* rawEntryPath = archive_entry_pathname(entry);
        if (!rawEntryPath) {
            outError = tr("Cleanup archive contains unnamed entry.");
            ok = false;
            break;
        }
        QString entryPath = QString::fromUtf8(rawEntryPath);
        const mode_t fileType = archive_entry_filetype(entry);

        if (fileType == AE_IFDIR) {
            QString trimmedDir = entryPath;
            while (trimmedDir.endsWith(QLatin1Char('/'))) {
                trimmedDir.chop(1);
            }
            if (trimmedDir != u"cleanup-v3"_s) {
                outError = tr("Cleanup archive contains unexpected directory: %1").arg(entryPath);
                ok = false;
                break;
            }
            continue;
        }

        if (fileType != AE_IFREG || archive_entry_hardlink(entry) != nullptr) {
            outError = tr("Cleanup archive contains disallowed non-regular entry: %1").arg(entryPath);
            ok = false;
            break;
        }

        if (!isSafeRelativeMemberPath(entryPath) || !manifestMap.contains(entryPath)) {
            outError = tr("Cleanup archive contains unexpected entry: %1").arg(entryPath);
            ok = false;
            break;
        }
        if (seenMembers.contains(entryPath)) {
            outError = tr("Cleanup archive contains duplicate entry: %1").arg(entryPath);
            ok = false;
            break;
        }
        seenMembers.insert(entryPath);

        const ManifestMember expected = manifestMap.value(entryPath);
        const QString targetPath = rootDir.filePath(expected.fileName);
        QFile outFile(targetPath);
        if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            outError = tr("Failed to write extracted file %1: %2").arg(expected.fileName, outFile.errorString());
            ok = false;
            break;
        }

        QCryptographicHash memberHash(QCryptographicHash::Sha256);
        qint64 memberBytes = 0;
        QByteArray buffer(64 * 1024, '\0');
        while (true) {
            const la_ssize_t n = archive_read_data(a, buffer.data(), static_cast<std::size_t>(buffer.size()));
            if (n == 0) {
                break;
            }
            if (n < 0) {
                outError = tr("Failed reading archive member %1: %2")
                               .arg(expected.fileName, QString::fromUtf8(archive_error_string(a)));
                ok = false;
                break;
            }
            memberBytes += n;
            if (expected.sizeBytes > 0 && memberBytes > expected.sizeBytes) {
                outError = tr("Cleanup archive member %1 exceeds expected size.").arg(expected.fileName);
                ok = false;
                break;
            }
            if (outFile.write(buffer.constData(), n) != n) {
                outError = tr("Short write extracting %1: %2").arg(expected.fileName, outFile.errorString());
                ok = false;
                break;
            }
            memberHash.addData(QByteArrayView(buffer.constData(), n));
        }
        const bool flushed = outFile.flush() && outFile.error() == QFile::NoError;
        outFile.close();
        if (!flushed) {
            outError = tr("Failed flushing extracted file %1: %2").arg(expected.fileName, outFile.errorString());
            ok = false;
        }
        if (!ok) {
            break;
        }
        if (expected.sizeBytes > 0 && memberBytes != expected.sizeBytes) {
            outError = tr("Cleanup archive member %1 size mismatch.").arg(expected.fileName);
            ok = false;
            break;
        }
        const QString actualMemberHash = QString::fromLatin1(memberHash.result().toHex()).toLower();
        if (!expected.sha256Hex.isEmpty() && actualMemberHash != expected.sha256Hex.toLower()) {
            outError = tr("Cleanup archive member %1 SHA-256 mismatch.").arg(expected.fileName);
            ok = false;
            break;
        }
    }

    archive_read_free(a);

    if (ok && seenMembers.size() != manifestMap.size()) {
        outError = tr("Cleanup archive is missing expected files.");
        ok = false;
    }
    return ok;
#endif
}

bool CleanupModelManager::installArchiveAtomic(const QString& archivePath, QString& outError) {
    const QString rootPath = cleanupRootDirectory();
    QDir rootDir(rootPath);
    if (!rootDir.mkpath(u"."_s)) {
        outError = tr("Failed to create cleanup model directory.");
        return false;
    }

    const QString digest = QLatin1String(kExpectedArchiveSha256);
    const QString finalDir = rootDir.filePath(digest);
    const QString stagingDir = rootDir.filePath(u".staging-"_s + QString::number(QDateTime::currentMSecsSinceEpoch()));

    QDir(stagingDir).removeRecursively();
    if (!extractAndVerifyArchive(archivePath, stagingDir, digest, kExpectedArchiveSizeBytes, pinnedMembers(),
                                 outError)) {
        QDir(stagingDir).removeRecursively();
        return false;
    }

    if (QDir(finalDir).exists()) {
        QString existingErr;
        if (verifyInstalledBundle(finalDir, existingErr)) {
            QDir(stagingDir).removeRecursively();
        } else {
            QDir(finalDir).removeRecursively();
            if (!QDir().rename(stagingDir, finalDir)) {
                QDir(stagingDir).removeRecursively();
                outError = tr("Failed to move verified cleanup bundle into place.");
                return false;
            }
        }
    } else if (!QDir().rename(stagingDir, finalDir)) {
        QDir(stagingDir).removeRecursively();
        outError = tr("Failed to move verified cleanup bundle into place.");
        return false;
    }

    QSaveFile pointer(activePointerPath());
    if (!pointer.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        outError = tr("Failed to update active cleanup bundle pointer.");
        return false;
    }
    pointer.write(digest.toUtf8());
    if (!pointer.commit()) {
        outError = tr("Failed to commit active cleanup bundle pointer.");
        return false;
    }

    return true;
}

bool CleanupModelManager::startDownload() {
    if (m_isDownloading) {
        return false;
    }
    setLastError({});

    QDir rootDir(cleanupRootDirectory());
    if (!rootDir.mkpath(u"."_s)) {
        setLastError(tr("Failed to create cleanup model directory."));
        return false;
    }

    m_tempArchivePath = rootDir.filePath(u".download.zip.part"_s);
    m_tempFile = std::make_unique<QFile>(m_tempArchivePath);
    if (!m_tempFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        setLastError(tr("Failed to create temporary download file: %1").arg(m_tempFile->errorString()));
        cleanupTransfer(false);
        return false;
    }

    m_isDownloading = true;
    m_progress = 0.0;
    m_bytesReceived = 0;
    m_totalBytes = kExpectedArchiveSizeBytes;
    m_abortReason.clear();
    emit downloadStateChanged();
    emit downloadProgressChanged();

    QNetworkRequest request {QUrl(QString::fromLatin1(kDownloadUrl))};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QHttpHeaders headers;
    headers.append(QHttpHeaders::WellKnownHeader::UserAgent, u"Tattle/1.0 (Linux; Wayland)"_s);
    request.setHeaders(headers);

    qCInfo(lcSpeech) << "CleanupModelManager: Starting verified download of HexCleanupTagger-3-onnx.zip";
    m_reply = m_nam.get(request);
    connect(m_reply, &QNetworkReply::readyRead, this, &CleanupModelManager::onReadyRead);
    connect(m_reply, &QNetworkReply::downloadProgress, this, &CleanupModelManager::onDownloadProgress);
    connect(m_reply, &QNetworkReply::finished, this, &CleanupModelManager::onDownloadFinished);
    return true;
}

void CleanupModelManager::cancelDownload() {
    if (!m_isDownloading) {
        return;
    }
    cleanupTransfer(true);
    emit downloadStateChanged();
    emit downloadProgressChanged();
}

bool CleanupModelManager::removeModel() {
    if (m_isDownloading) {
        cancelDownload();
    }
    const QString rootPath = cleanupRootDirectory();
    QDir rootDir(rootPath);
    if (rootDir.exists()) {
        if (!rootDir.removeRecursively()) {
            refreshStatus();
            setLastError(tr("Failed to remove local cleanup model files."));
            return false;
        }
    }
    m_isInstalled = false;
    m_activeBundlePath.clear();
    emit statusChanged();
    return true;
}

void CleanupModelManager::clearLastError() {
    setLastError({});
}

void CleanupModelManager::onReadyRead() {
    if (!m_reply || !m_tempFile || !m_tempFile->isOpen()) {
        return;
    }
    const QByteArray chunk = m_reply->readAll();
    if (chunk.isEmpty()) {
        return;
    }
    if (m_tempFile->size() + chunk.size() > kExpectedArchiveSizeBytes) {
        m_abortReason = tr("Cleanup model download exceeded expected size.");
        setLastError(m_abortReason);
        m_reply->abort();
        return;
    }
    if (m_tempFile->write(chunk) != chunk.size() || m_tempFile->error() != QFile::NoError) {
        m_abortReason = tr("Failed writing cleanup model download: %1").arg(m_tempFile->errorString());
        setLastError(m_abortReason);
        m_reply->abort();
    }
}

void CleanupModelManager::onDownloadProgress(qint64 received, qint64 total) {
    if (!m_isDownloading) {
        return;
    }
    if (received > kExpectedArchiveSizeBytes || total > kExpectedArchiveSizeBytes) {
        m_abortReason = tr("Cleanup model download exceeded expected size.");
        setLastError(m_abortReason);
        if (m_reply) {
            m_reply->abort();
        }
        return;
    }
    m_bytesReceived = received;
    m_totalBytes = (total > 0) ? total : kExpectedArchiveSizeBytes;
    if (m_totalBytes > 0) {
        m_progress = static_cast<qreal>(received) / static_cast<qreal>(m_totalBytes);
    }
    emit downloadProgressChanged();
}

void CleanupModelManager::onDownloadFinished() {
    if (!m_reply) {
        return;
    }
    const QNetworkReply::NetworkError netErr = m_reply->error();
    const int httpStatus = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString netErrStr = m_reply->errorString();
    const QString abortReason = m_abortReason;
    const QString tempPath = m_tempArchivePath;

    if (m_reply->isOpen() && m_reply->isReadable() && m_tempFile && m_tempFile->isOpen()) {
        const QByteArray rem = m_reply->readAll();
        if (!rem.isEmpty() && m_tempFile->size() + rem.size() <= kExpectedArchiveSizeBytes) {
            m_tempFile->write(rem);
        }
    }

    m_reply->disconnect(this);
    m_reply->deleteLater();
    m_reply = nullptr;
    if (m_tempFile) {
        m_tempFile->flush();
        m_tempFile->close();
        m_tempFile.reset();
    }

    bool ok = false;
    QString errMsg;
    if (!abortReason.isEmpty()) {
        errMsg = abortReason;
    } else if (netErr != QNetworkReply::NoError || httpStatus < 200 || httpStatus >= 300) {
        errMsg = tr("Cleanup model download failed: %1")
                     .arg(netErrStr.isEmpty() ? tr("HTTP %1").arg(httpStatus) : netErrStr);
    } else {
        ok = installArchiveAtomic(tempPath, errMsg);
    }

    cleanupTransfer(true);

    if (ok) {
        m_progress = 1.0;
        refreshStatus();
        emit downloadStateChanged();
        emit downloadProgressChanged();
        emit downloadFinished(true, QString());
        return;
    }

    setLastError(errMsg);
    emit downloadStateChanged();
    emit downloadProgressChanged();
    emit downloadFinished(false, errMsg);
}

void CleanupModelManager::cleanupTransfer(bool removeTempFile) {
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    if (m_tempFile) {
        m_tempFile->close();
        m_tempFile.reset();
    }
    if (removeTempFile && !m_tempArchivePath.isEmpty()) {
        QFile::remove(m_tempArchivePath);
    }
    m_tempArchivePath.clear();
    m_abortReason.clear();
    m_isDownloading = false;
    m_progress = 0.0;
    m_bytesReceived = 0;
}

void CleanupModelManager::setLastError(const QString& error) {
    if (m_lastError != error) {
        m_lastError = error;
        emit lastErrorChanged();
    }
}
