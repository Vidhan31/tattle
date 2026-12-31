#pragma once

#include "ModelDownloader.h"

#include <QObject>
#include <QString>

class CleanupModelManager : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool isInstalled READ isInstalled NOTIFY statusChanged FINAL)
    Q_PROPERTY(bool isDownloading READ isDownloading NOTIFY downloadStateChanged FINAL)
    Q_PROPERTY(qreal downloadProgress READ downloadProgress NOTIFY downloadProgressChanged FINAL)
    Q_PROPERTY(QString downloadBytesFormatted READ downloadBytesFormatted NOTIFY downloadProgressChanged FINAL)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged FINAL)
    Q_PROPERTY(QString activeBundlePath READ activeBundlePath NOTIFY statusChanged FINAL)

public:
    struct ManifestMember {
        QString archivePath;
        QString fileName;
        qint64 sizeBytes = 0;
        QString sha256Hex;
    };

    static constexpr const char* kDownloadUrl =
        "https://github.com/anomalyco/hex/releases/download/model-cleanup-tagger-3/HexCleanupTagger-3-onnx.zip";
    static constexpr qint64 kExpectedArchiveSizeBytes = 26975342;
    static constexpr const char* kExpectedArchiveSha256 =
        "e8e468e3e36b45a0c62f6aab136a49ecb0de451e43690f02bffe5303140c42ce";
    static constexpr const char* kBundleDirName = "cleanup";

    explicit CleanupModelManager(QObject* parent = nullptr);

    void setModelsRootDirectory(const QString& rootDir);
    [[nodiscard]] QString modelsRootDirectory() const;
    [[nodiscard]] QString cleanupRootDirectory() const;
    [[nodiscard]] QString activeBundlePath() const;
    [[nodiscard]] QString activePointerPath() const;

    [[nodiscard]] bool isInstalled() const;
    [[nodiscard]] bool isDownloading() const;
    [[nodiscard]] qreal downloadProgress() const;
    [[nodiscard]] qint64 bytesReceived() const;
    [[nodiscard]] qint64 totalBytes() const;
    [[nodiscard]] QString downloadBytesFormatted() const;
    [[nodiscard]] QString lastError() const;

    Q_INVOKABLE bool startDownload();
    Q_INVOKABLE void cancelDownload();
    Q_INVOKABLE bool removeModel();
    Q_INVOKABLE void clearLastError();
    void refreshStatus();

    // Verifies archive digest and extracts only the exact pinned members into
    // stagingDir without symlinks, traversal, duplicates, or extra entries.
    static bool extractAndVerifyArchive(const QString& archivePath, const QString& stagingDir,
                                        const QString& expectedArchiveSha256, qint64 expectedArchiveSize,
                                        const QList<ManifestMember>& members, QString& outError);
    static bool verifyInstalledBundle(const QString& bundleDir, QString& outError);
    static QList<ManifestMember> pinnedMembers();

signals:
    void statusChanged();
    void downloadStateChanged();
    void downloadProgressChanged();
    void downloadFinished(bool success, const QString& error);
    void lastErrorChanged();

private:
    void setLastError(const QString& error);
    bool installArchiveAtomic(const QString& archivePath, QString& outError);
    [[nodiscard]] QString resolveActiveBundlePath() const;

    ModelDownloader m_downloader;
    QString m_modelsRootDir;
    QString m_tempArchivePath;
    QString m_activeBundlePath;
    QString m_lastError;
    bool m_isInstalled = false;
    qreal m_progress = 0.0;
};
