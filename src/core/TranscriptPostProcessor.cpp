#include "TranscriptPostProcessor.h"

#include "LoggingCategories.h"

#include "AbstractLlmClient.h"
#include "CleanupModelManager.h"
#include "CleanupWorker.h"

#include <QElapsedTimer>

using namespace Qt::StringLiterals;

TranscriptPostProcessor::TranscriptPostProcessor(QObject* parent)
    : QObject(parent) {
    m_localTimer.setSingleShot(true);
    connect(&m_localTimer, &QTimer::timeout, this, &TranscriptPostProcessor::onLocalDeadlineTimeout);
}

TranscriptPostProcessor::~TranscriptPostProcessor() {
    cancelSilent();
}

void TranscriptPostProcessor::setLlmClient(AbstractLlmClient* llmClient) {
    if (m_llmClient == llmClient) {
        return;
    }
    if (m_pendingId != 0 && m_pendingRoute == Route::Groq) {
        cancelAndFallback();
    }
    if (m_llmClient) {
        disconnect(m_llmClient, &AbstractLlmClient::enhancementReady, this, &TranscriptPostProcessor::onLlmReady);
        disconnect(m_llmClient, &AbstractLlmClient::errorOccurred, this, &TranscriptPostProcessor::onLlmError);
    }
    m_llmClient = llmClient;
    if (m_llmClient) {
        connect(m_llmClient, &AbstractLlmClient::enhancementReady, this, &TranscriptPostProcessor::onLlmReady);
        connect(m_llmClient, &AbstractLlmClient::errorOccurred, this, &TranscriptPostProcessor::onLlmError);
    }
}

AbstractLlmClient* TranscriptPostProcessor::llmClient() const noexcept {
    return m_llmClient;
}

void TranscriptPostProcessor::setCleanupWorker(CleanupWorker* worker) {
    if (m_cleanupWorker == worker) {
        return;
    }
    if (m_cleanupWorker) {
        disconnect(m_cleanupWorker, &CleanupWorker::jobFinished, this, &TranscriptPostProcessor::onLocalJobFinished);
    }
    m_cleanupWorker = worker;
    if (m_cleanupWorker) {
        connect(m_cleanupWorker, &CleanupWorker::jobFinished, this, &TranscriptPostProcessor::onLocalJobFinished);
    }
}

CleanupWorker* TranscriptPostProcessor::cleanupWorker() const noexcept {
    return m_cleanupWorker;
}

TranscriptPostProcessor::Route TranscriptPostProcessor::chooseRoute(const TranscriptionResult& result,
                                                                    SettingsManager::CleanupMode mode,
                                                                    bool groqAvailable, bool localReady) {
    if (result.text.isEmpty() || result.alreadyFormatted || mode == SettingsManager::CleanupMode::Off) {
        return Route::Bypass;
    }
    if (mode == SettingsManager::CleanupMode::Groq && result.isCloud && groqAvailable) {
        return Route::Groq;
    }
    if (mode == SettingsManager::CleanupMode::Local && result.isEstablishedEnglish() && localReady) {
        return Route::Local;
    }
    return Route::Bypass;
}

QString TranscriptPostProcessor::unavailableReason(SettingsManager::CleanupMode mode,
                                                   const CleanupModelManager* modelManager, const CleanupWorker* worker,
                                                   const TranscriptionResult* lastResult) {
    if (mode == SettingsManager::CleanupMode::Local) {
        if (!tattle::cleanup::OnnxCleanupEngine::isBackendCompiled()) {
            return tr("On-device cleanup unavailable in this build");
        }
        if (modelManager && modelManager->isDownloading()) {
            return tr("Downloading model");
        }
        if (modelManager && !modelManager->isInstalled()) {
            return tr("Waiting for model");
        }
        if (worker && worker->state() == CleanupWorker::State::Warming) {
            return tr("Warming up model");
        }
        if (worker && worker->state() == CleanupWorker::State::Error) {
            return tr("Model failed to load");
        }
        if (lastResult && lastResult->alreadyFormatted) {
            return tr("Provider already formatted text");
        }
        if (lastResult && !lastResult->text.isEmpty() && !lastResult->isEstablishedEnglish()) {
            return tr("Language unknown or not English");
        }
        return {};
    }
    if (mode == SettingsManager::CleanupMode::Groq && lastResult && !lastResult->isCloud) {
        return tr("Cloud transcription only");
    }
    return {};
}

bool TranscriptPostProcessor::process(const TranscriptionResult& result, SettingsManager::CleanupMode mode) {
    cancelSilent();

    const bool groqAvailable = (m_llmClient != nullptr);
    const bool localReady = (m_cleanupWorker != nullptr && m_cleanupWorker->isReady() && !m_cleanupWorker->isBusy());
    const Route route = chooseRoute(result, mode, groqAvailable, localReady);
    if (route == Route::Bypass) {
        return false;
    }

    const std::uint64_t reqId = m_nextRequestId++;
    m_pendingId = reqId;
    m_pendingRoute = route;
    m_pendingRawText = result.text;

    if (route == Route::Groq) {
        qCDebug(lcSpeech) << "TranscriptPostProcessor: Routing request" << reqId << "to Groq LLM enhancer";
        m_llmClient->processText(result.text);
        return true;
    }

    const auto budget = tattle::cleanup::CleanupBudget::forText(result.text.toUtf8().toStdString());
    const auto deadline = std::chrono::steady_clock::now() + budget;
    m_pendingDeadline = deadline;

    CleanupWorker::JobRequest job;
    job.requestId = reqId;
    job.text = result.text;
    job.asr = result.isParakeetFamily() ? tattle::cleanup::AsrProfile::Parakeet : tattle::cleanup::AsrProfile::Qwen3;
    job.protectedTerms = result.protectedTerms;
    job.deadline = deadline;
    job.cancelToken = std::make_shared<tattle::cleanup::CleanupCancelToken>();

    if (!m_cleanupWorker->submitJob(job)) {
        clearPendingState();
        return false;
    }

    qCDebug(lcSpeech) << "TranscriptPostProcessor: Routing request" << reqId
                      << "to local cleanup (budget:" << budget.count() << "ms)";
    m_localTimer.start(static_cast<int>(budget.count()));
    return true;
}

void TranscriptPostProcessor::cancelAndFallback() {
    if (m_pendingId == 0) {
        return;
    }
    const std::uint64_t reqId = m_pendingId;
    const Route route = m_pendingRoute;
    const QString rawText = m_pendingRawText;
    clearPendingState();

    if (route == Route::Groq && m_llmClient) {
        m_llmClient->cancel();
    } else if (route == Route::Local && m_cleanupWorker) {
        m_cleanupWorker->cancelJob(reqId);
    }

    if (!rawText.isEmpty()) {
        emit finished(rawText, true, QString());
    }
}

void TranscriptPostProcessor::cancelSilent() {
    if (m_pendingId == 0) {
        return;
    }
    const std::uint64_t reqId = m_pendingId;
    const Route route = m_pendingRoute;
    clearPendingState();

    if (route == Route::Groq && m_llmClient) {
        m_llmClient->cancel();
    } else if (route == Route::Local && m_cleanupWorker) {
        m_cleanupWorker->cancelJob(reqId);
    }
}

void TranscriptPostProcessor::clearPendingState() {
    m_localTimer.stop();
    m_pendingId = 0;
    m_pendingRoute = Route::Bypass;
    m_pendingRawText.clear();
    m_pendingDeadline = {};
}

void TranscriptPostProcessor::onLlmReady(const QString& enhancedText) {
    if (m_pendingId == 0 || m_pendingRoute != Route::Groq) {
        return;
    }
    clearPendingState();
    emit finished(enhancedText, false, QString());
}

void TranscriptPostProcessor::onLlmError(const QString& error, const QString& fallbackRawText) {
    if (m_pendingId == 0 || m_pendingRoute != Route::Groq) {
        return;
    }
    const QString raw = !fallbackRawText.isEmpty() ? fallbackRawText : m_pendingRawText;
    clearPendingState();
    emit finished(raw, true, error);
}

void TranscriptPostProcessor::onLocalJobFinished(std::uint64_t requestId, bool ok, bool timedOut, bool cancelled,
                                                 const QString& cleanedText, const QString& error) {
    if (m_pendingId == 0 || m_pendingRoute != Route::Local || requestId != m_pendingId) {
        return;
    }
    const QString raw = m_pendingRawText;
    const bool expired = std::chrono::steady_clock::now() >= m_pendingDeadline;
    clearPendingState();

    if (!ok || timedOut || cancelled || expired || cleanedText.isEmpty()) {
        qCDebug(lcSpeech) << "TranscriptPostProcessor: Local cleanup fallback for request" << requestId
                          << "(timedOut:" << (timedOut || expired) << "cancelled:" << cancelled << "reason:" << error
                          << ")";
        emit finished(raw, true, QString());
        return;
    }
    emit finished(cleanedText, false, QString());
}

void TranscriptPostProcessor::onLocalDeadlineTimeout() {
    if (m_pendingId == 0 || m_pendingRoute != Route::Local) {
        return;
    }
    const std::uint64_t reqId = m_pendingId;
    const QString raw = m_pendingRawText;
    clearPendingState();

    qCDebug(lcSpeech) << "TranscriptPostProcessor: Local cleanup deadline exceeded for request" << reqId
                      << "; delivering original text";
    if (m_cleanupWorker) {
        m_cleanupWorker->cancelJob(reqId);
    }
    emit finished(raw, true, QString());
}
