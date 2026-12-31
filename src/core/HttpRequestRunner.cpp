#include "HttpRequestRunner.h"

#include <QElapsedTimer>

bool RequestPolicy::isTransientError(const CloudApiResponse& res) const {
    if (res.isSuccess) {
        return false;
    }

    if (res.isRateLimited && res.retryAfterSeconds > 0 && res.retryAfterSeconds <= maxTransientRetryAfterSec) {
        return true;
    }

    if (res.httpStatus >= 500 && res.httpStatus <= 599) {
        return true;
    }

    switch (res.networkError) {
        case QNetworkReply::RemoteHostClosedError:
        case QNetworkReply::TemporaryNetworkFailureError:
        case QNetworkReply::TimeoutError:
        case QNetworkReply::NetworkSessionFailedError:
            return true;
        default:
            break;
    }

    return false;
}

bool RequestPolicy::shouldRetry(const CloudApiResponse& res, int currentRetryCount, bool cancelled) const {
    if (cancelled || currentRetryCount >= maxRetries) {
        return false;
    }
    return isTransientError(res);
}

int RequestPolicy::calculateRetryDelayMs(const CloudApiResponse& res) const {
    if (res.isRateLimited && res.retryAfterSeconds > 0) {
        return res.retryAfterSeconds * 1000;
    }
    return defaultDelayMs;
}

HttpRequestRunner::HttpRequestRunner(RequestPolicy policy)
    : m_policy(policy) {
    m_retryTimer.setSingleShot(true);
    m_retryTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_retryTimer, &QTimer::timeout, this, &HttpRequestRunner::retryRequested);
}

HttpRequestRunner::~HttpRequestRunner() {
    if (m_currentReply) {
        m_currentReply->disconnect(this);
        m_currentReply->abort();
        m_currentReply->deleteLater();
    }
}

bool HttpRequestRunner::isBusy() const noexcept {
    return m_busy;
}

bool HttpRequestRunner::isCancelled() const noexcept {
    return m_cancelled;
}

int HttpRequestRunner::retryCount() const noexcept {
    return m_retryCount;
}

QPointer<QNetworkReply> HttpRequestRunner::currentReply() const noexcept {
    return m_currentReply;
}

const RequestPolicy& HttpRequestRunner::policy() const noexcept {
    return m_policy;
}

void HttpRequestRunner::setPolicy(const RequestPolicy& policy) noexcept {
    m_policy = policy;
}

void HttpRequestRunner::setBusy(bool busy) {
    if (m_busy != busy) {
        m_busy = busy;
        emit busyChanged();
    }
}

void HttpRequestRunner::trackReply(QNetworkReply* reply) {
    m_currentReply = reply;
    QElapsedTimer timer;
    timer.start();
    connect(reply, &QNetworkReply::finished, this, [this, reply, timer]() {
        reply->deleteLater();
        if (reply != m_currentReply || m_cancelled) {
            return;
        }
        m_currentReply = nullptr;
        const auto response = CloudResponseParser::parseReply(reply, timer.elapsed());
        if (shouldRetry(response)) {
            incrementRetryCount();
            m_retryTimer.start(calculateRetryDelayMs(response));
            return;
        }
        emit responseReady(response);
    });
}

void HttpRequestRunner::prepareNewRequest() {
    m_retryTimer.stop();
    m_cancelled = false;
    m_retryCount = 0;
    setBusy(true);
}

void HttpRequestRunner::reset() {
    m_retryTimer.stop();
    m_retryCount = 0;
    m_currentReply = nullptr;
    setBusy(false);
}

void HttpRequestRunner::cancel() {
    m_cancelled = true;
    if (m_currentReply) {
        // abort() can synchronously emit finished().
        auto* reply = m_currentReply.data();
        m_currentReply = nullptr;
        reply->abort();
    }
    reset();
}

bool HttpRequestRunner::shouldRetry(const CloudApiResponse& res) const {
    return m_policy.shouldRetry(res, m_retryCount, m_cancelled);
}

int HttpRequestRunner::calculateRetryDelayMs(const CloudApiResponse& res) const {
    return m_policy.calculateRetryDelayMs(res);
}

void HttpRequestRunner::incrementRetryCount() noexcept {
    ++m_retryCount;
}
