#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>

#include <atomic>
#include <cstdint>
#ifdef TATTLE_HAS_TINYASR
#include <memory>
class TinyAsrModel;
#endif

struct OfflineCapabilities {
    qint64 maxAudioMs = 0;
    QStringList languages {};
    bool supportsTranscriptStyle = false;
};

struct transcribe_model;
struct transcribe_session;

class TranscribeWorker : public QObject {
    Q_OBJECT

public:
    explicit TranscribeWorker(QObject* parent = nullptr);
    ~TranscribeWorker() override;

    void cancel(uint64_t requestId = 0);
    void cancelLoad(uint64_t loadRequestId = 0);
    void resetAbort();
    bool isAborted(uint64_t requestId = 0) const;
    bool isLoadAborted(uint64_t loadRequestId = 0) const;

    void loadModel(uint64_t loadRequestId, const QString& modelPath, bool useGpu = true);
    void unloadModel(uint64_t unloadRequestId = 0);
    void transcribe(uint64_t requestId, const QByteArray& wavData, const QString& language = QString(),
                    const QString& prompt = QString(), const QString& transcriptStyle = QString());

signals:
    void modelLoaded(uint64_t loadRequestId, const QString& modelPath, bool success, const QString& error,
                     const QString& activeDevice, const OfflineCapabilities& capabilities = {});
    void modelUnloaded(uint64_t unloadRequestId = 0);
    void transcriptionFinished(uint64_t requestId, const QString& text);
    void transcriptionFinishedWithLanguage(uint64_t requestId, const QString& text, const QString& detectedLanguage);
    void transcriptionFailed(uint64_t requestId, const QString& error);

private:
    void cleanupContext();

#ifdef TATTLE_HAS_TINYASR
    std::unique_ptr<TinyAsrModel> m_tinyAsr;
#endif
    transcribe_model* m_model = nullptr;
    transcribe_session* m_session = nullptr;
    std::atomic<bool> m_abortRequested {false};
    std::atomic<uint64_t> m_cancelledRequestId {0};
    std::atomic<uint64_t> m_cancelledLoadRequestId {0};
    std::atomic<uint64_t> m_runningRequestId {0};
    QString m_activeDevice;
    OfflineCapabilities m_capabilities;
};
