#pragma once

#include "SettingsManager.h"
#include "TranscriptionResult.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

#include <chrono>
#include <cstdint>

class AbstractLlmClient;
class CleanupModelManager;
class CleanupWorker;

class TranscriptPostProcessor : public QObject {
    Q_OBJECT

public:
    enum class Route {
        Bypass = 0,
        Local,
        Groq,
    };
    Q_ENUM(Route)

    explicit TranscriptPostProcessor(QObject* parent = nullptr);
    ~TranscriptPostProcessor() override;

    void setLlmClient(AbstractLlmClient* llmClient);
    [[nodiscard]] AbstractLlmClient* llmClient() const noexcept;

    void setCleanupWorker(CleanupWorker* worker);
    [[nodiscard]] CleanupWorker* cleanupWorker() const noexcept;

    [[nodiscard]] bool hasPending() const noexcept { return m_pendingId != 0; }
    [[nodiscard]] Route pendingRoute() const noexcept { return m_pendingRoute; }
    [[nodiscard]] QString pendingRawText() const { return m_pendingRawText; }

    static Route chooseRoute(const TranscriptionResult& result, SettingsManager::CleanupMode mode, bool groqAvailable,
                             bool localReady);
    static QString unavailableReason(SettingsManager::CleanupMode mode, const CleanupModelManager* modelManager,
                                     const CleanupWorker* worker, const TranscriptionResult* lastResult = nullptr);

    // Returns true if asynchronous post-processing was started (completion will
    // arrive via finished()). Returns false if bypassed (deliver result.text now).
    bool process(const TranscriptionResult& result, SettingsManager::CleanupMode mode);

    // Cancels pending work and emits finished(originalText, true, warning).
    void cancelAndFallback();

    // Cancels pending work silently (explicit dictation cancel / shutdown).
    void cancelSilent();

signals:
    void finished(const QString& text, bool usedFallback, const QString& warning);

private:
    void onLlmReady(const QString& enhancedText);
    void onLlmError(const QString& error, const QString& fallbackRawText);
    void onLocalJobFinished(std::uint64_t requestId, bool ok, bool timedOut, bool cancelled, const QString& cleanedText,
                            const QString& error);
    void onLocalDeadlineTimeout();

    void clearPendingState();

    QPointer<AbstractLlmClient> m_llmClient;
    QPointer<CleanupWorker> m_cleanupWorker;
    QTimer m_localTimer;

    std::uint64_t m_nextRequestId = 1;
    std::uint64_t m_pendingId = 0;
    Route m_pendingRoute = Route::Bypass;
    QString m_pendingRawText;
    std::chrono::steady_clock::time_point m_pendingDeadline {};
};
