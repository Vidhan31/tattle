#pragma once

#include "CleanupEngine.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QThread>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>

class CleanupWorker : public QObject {
    Q_OBJECT

public:
    enum class State {
        NotInstalled = 0,
        Installed,
        Warming,
        Ready,
        Error,
    };
    Q_ENUM(State)

    struct JobRequest {
        std::uint64_t requestId = 0;
        QString text;
        tattle::cleanup::AsrProfile asr = tattle::cleanup::AsrProfile::Qwen3;
        QStringList protectedTerms;
        std::chrono::steady_clock::time_point deadline;
        std::shared_ptr<tattle::cleanup::CleanupCancelToken> cancelToken;
    };

    explicit CleanupWorker(QObject* parent = nullptr);
    ~CleanupWorker() override;

    [[nodiscard]] State state() const noexcept { return m_state; }
    [[nodiscard]] bool isReady() const noexcept { return m_state == State::Ready; }
    [[nodiscard]] bool isBusy() const noexcept { return m_busy.load(std::memory_order_acquire); }
    [[nodiscard]] QString lastError() const { return m_lastError; }

    void setEngineFactory(std::function<std::unique_ptr<tattle::cleanup::CleanupEngine>()> factory);
    void warmUp(const QString& bundleDir);
    void unload();
    bool submitJob(const JobRequest& req);
    void cancelJob(std::uint64_t requestId);

signals:
    void stateChanged(CleanupWorker::State state);
    void jobFinished(std::uint64_t requestId, bool ok, bool timedOut, bool cancelled, const QString& cleanedText,
                     const QString& error);

private:
    void setState(State state);
    void onWorkerLoaded(std::uint64_t gen, bool ok, const QString& error);
    void onWorkerUnloaded(std::uint64_t gen);
    void onWorkerJobDone(std::uint64_t requestId, bool ok, bool timedOut, bool cancelled, const QString& text,
                         const QString& error);

    QThread m_thread;
    QObject* m_runner = nullptr;
    std::function<std::unique_ptr<tattle::cleanup::CleanupEngine>()> m_engineFactory;
    State m_state = State::NotInstalled;
    QString m_lastError;
    QString m_loadedBundleDir;
    std::atomic<bool> m_busy {false};
    std::uint64_t m_generation = 0;
    std::shared_ptr<tattle::cleanup::CleanupCancelToken> m_activeCancelToken;
    std::uint64_t m_activeRequestId = 0;
};
