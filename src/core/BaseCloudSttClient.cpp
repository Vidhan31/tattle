#include "BaseCloudSttClient.h"

#include "LoggingCategories.h"

#include "ApiKeyStore.h"
#include "CloudResponseParser.h"
#include "NetworkTlsHelper.h"
#include "SettingsManager.h"
#include "WavDecoder.h"

#include <QHttpMultiPart>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSslError>
#include <QTimer>

#include <utility>

using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

BaseCloudSttClient::BaseCloudSttClient(QString providerLogName, QString providerDisplayName,
                                       std::chrono::milliseconds transferTimeout, QObject* parent)
    : AbstractCloudSttClient(parent)
    , m_nam(new QNetworkAccessManager(this))
    , m_transferTimeout(transferTimeout)
    , m_retryCountdownTimer(new QTimer(this))
    , m_providerLogName(std::move(providerLogName))
    , m_providerDisplayName(std::move(providerDisplayName)) {
    NetworkTlsHelper::ensureSystemProxyConfigured();

    m_nam->setTransferTimeout(transferTimeout);
    connect(m_nam, &QNetworkAccessManager::sslErrors, this,
            [this](QNetworkReply* /*reply*/, const QList<QSslError>& errors) {
                for (const auto& err : errors) {
                    qWarning() << m_providerLogName << "SSL Error:" << err.errorString();
                }
            });

    m_retryCountdownTimer->setInterval(1s);
    connect(m_retryCountdownTimer, &QTimer::timeout, this, [this]() {
        if (m_retrySecondsRemaining > 0) {
            setRetrySecondsRemaining(m_retrySecondsRemaining - 1);
        } else {
            m_retryCountdownTimer->stop();
        }
    });

    connect(&m_requestRunner, &HttpRequestRunner::busyChanged, this, &AbstractSttClient::busyChanged);
    connect(&m_requestRunner, &HttpRequestRunner::retryRequested, this, &BaseCloudSttClient::dispatch);
    connect(&m_requestRunner, &HttpRequestRunner::responseReady, this, &BaseCloudSttClient::handleApiResponse);
    connect(this, &BaseCloudSttClient::apiKeyChanged, this, [this]() {
        if (m_errorCategory == ErrorCategory::InvalidApiKey) {
            setLastError({}, ErrorCategory::None);
        }
    });
}

BaseCloudSttClient::~BaseCloudSttClient() = default;

void BaseCloudSttClient::setKeyStore(ApiKeyStore* store) {
    if (m_keyStore == store) {
        return;
    }

    const bool wasApiKeySet = isApiKeySet();
    const bool wasKeyInvalid = isApiKeyInvalid();

    if (m_keyStore) {
        disconnect(m_keyStore, &ApiKeyStore::apiKeyChanged, this, &BaseCloudSttClient::apiKeyChanged);
        disconnect(m_keyStore, &ApiKeyStore::apiKeySetChanged, this, &BaseCloudSttClient::onApiKeySetChanged);
        if (m_ownsKeyStore && m_keyStore->parent() == this) {
            m_keyStore->deleteLater();
        }
    }

    m_keyStore = store;
    m_ownsKeyStore = false;

    if (m_keyStore) {
        connect(m_keyStore, &ApiKeyStore::apiKeyChanged, this, &BaseCloudSttClient::apiKeyChanged);
        connect(m_keyStore, &ApiKeyStore::apiKeySetChanged, this, &BaseCloudSttClient::onApiKeySetChanged);
    }

    if (isApiKeySet() != wasApiKeySet) {
        emit apiKeySetChanged();
        emit readyChanged();
    }
    if (isApiKeyInvalid() != wasKeyInvalid) {
        emit isApiKeyInvalidChanged();
    }
}

ApiKeyStore* BaseCloudSttClient::keyStore() const {
    return m_keyStore;
}

void BaseCloudSttClient::setNetworkAccessManager(QNetworkAccessManager* nam) {
    if (m_nam == nam) {
        return;
    }
    if (m_nam && m_nam->parent() == this) {
        m_nam->deleteLater();
    }
    m_nam = nam;
}

QNetworkAccessManager* BaseCloudSttClient::networkAccessManager() const noexcept {
    return m_nam;
}

void BaseCloudSttClient::setSettingsManager(SettingsManager* settings) {
    if (m_settingsManager == settings) {
        return;
    }
    if (m_settingsManager) {
        disconnect(m_settingsManager, nullptr, this, nullptr);
    }
    m_settingsManager = settings;
    loadSettings();
}

SettingsManager* BaseCloudSttClient::settingsManager() const noexcept {
    return m_settingsManager;
}

QString BaseCloudSttClient::apiKey() const {
    return m_keyStore ? m_keyStore->apiKey() : QString();
}

void BaseCloudSttClient::setApiKey(const QString& key) {
    if (m_keyStore) {
        m_keyStore->setApiKey(key);
    }
}

bool BaseCloudSttClient::isApiKeySet() const {
    return m_keyStore && m_keyStore->apiKeySet();
}

bool BaseCloudSttClient::isApiKeyInvalid() const {
    return isApiKeySet() && m_errorCategory == ErrorCategory::InvalidApiKey;
}

bool BaseCloudSttClient::isRateLimited() const {
    return m_errorCategory == ErrorCategory::RateLimited && m_retrySecondsRemaining > 0;
}

int BaseCloudSttClient::retrySecondsRemaining() const {
    return m_retrySecondsRemaining;
}

AbstractCloudSttClient::ErrorCategory BaseCloudSttClient::errorCategory() const {
    return m_errorCategory;
}

QString BaseCloudSttClient::lastError() const {
    return m_lastError;
}

bool BaseCloudSttClient::isReady() const {
    return isApiKeySet();
}

bool BaseCloudSttClient::isBusy() const {
    return m_requestRunner.isBusy();
}

bool BaseCloudSttClient::isCancelled() const {
    return m_requestRunner.isCancelled();
}

void BaseCloudSttClient::activate() {
    if (m_keyStore) {
        m_keyStore->ensureApiKeyLoaded();
    }
    emit readyChanged();
}

void BaseCloudSttClient::deactivate() {
    cancel();
}

void BaseCloudSttClient::onApiKeySetChanged() {
    const bool wasKeyInvalid = isApiKeyInvalid();
    emit apiKeySetChanged();
    if (isApiKeyInvalid() != wasKeyInvalid) {
        emit isApiKeyInvalidChanged();
    }
    emit readyChanged();
}

void BaseCloudSttClient::setLastError(const QString& error, ErrorCategory category) {
    if (m_lastError != error) {
        m_lastError = error;
        emit lastErrorChanged();
    }
    setErrorCategory(category);
}

void BaseCloudSttClient::setErrorCategory(ErrorCategory category) {
    if (m_errorCategory != category) {
        const bool wasKeyInvalid = isApiKeyInvalid();
        const bool wasRateLimited = isRateLimited();
        m_errorCategory = category;
        emit errorCategoryChanged();
        if (isApiKeyInvalid() != wasKeyInvalid) {
            emit isApiKeyInvalidChanged();
        }
        if (isRateLimited() != wasRateLimited) {
            emit isRateLimitedChanged();
        }
    }
}

void BaseCloudSttClient::setRetrySecondsRemaining(int seconds) {
    if (m_retrySecondsRemaining != seconds) {
        const bool wasRateLimited = isRateLimited();
        m_retrySecondsRemaining = seconds;
        emit retrySecondsRemainingChanged();
        if (isRateLimited() != wasRateLimited) {
            emit isRateLimitedChanged();
        }
    }
}

void BaseCloudSttClient::cancel() {
    m_retryCountdownTimer->stop();
    setRetrySecondsRemaining(0);
    m_lastWavData.clear();
    m_requestRunner.cancel();
}

void BaseCloudSttClient::retryLast() {
    if (!m_lastWavData.isEmpty() && !isBusy()) {
        transcribe(m_lastWavData);
    }
}

void BaseCloudSttClient::transcribe(const QByteArray& wavData) {
    if (isBusy()) {
        return;
    }
    if (wavData.isEmpty()) {
        setLastError(tr("No audio data to transcribe"));
        emit errorOccurred(m_lastError);
        return;
    }
    m_lastWavData = WavDecoder::speechWav(wavData);
    if (m_lastWavData.isEmpty()) {
        setLastError(tr("Could not convert microphone audio for transcription."));
        emit errorOccurred(m_lastError);
        return;
    }
    const auto limit = maxAudioDuration().value_or(RecordingFormat::maxDuration);
    const auto maxFrames = RecordingFormat::sampleRate * limit.count() / 1000;
    if (m_lastWavData.size() - RecordingFormat::headerSize > maxFrames * 2) {
        m_lastWavData.clear();
        setLastError(
            tr("Audio exceeds the %1-second limit for %2.").arg(limit.count() / 1000.0).arg(m_providerDisplayName));
        emit errorOccurred(m_lastError);
        return;
    }
    m_retryCountdownTimer->stop();
    setRetrySecondsRemaining(0);
    m_requestRunner.prepareNewRequest();
    dispatch();
}

void BaseCloudSttClient::dispatch() {
    if (isCancelled()) {
        return;
    }
    if (!isApiKeySet()) {
        setLastError(tr("%1 API key is not set").arg(m_providerDisplayName), ErrorCategory::InvalidApiKey);
        m_requestRunner.reset();
        emit errorOccurred(m_lastError);
        return;
    }
    setLastError({}, ErrorCategory::None);
    m_dispatchedResult = {};
    m_dispatchedResult.isCloud = true;
    m_dispatchedResult.alreadyFormatted = handlesSmartFormatting();
    sendTranscribeRequest();
}

QStringList BaseCloudSttClient::vocabularyTerms(const QString& vocabulary) {
    static const QRegularExpression separator(u"[,;\n\r]+"_s);
    QStringList terms;
    for (const QString& term : vocabulary.split(separator, Qt::SkipEmptyParts)) {
        const auto trimmed = term.trimmed();
        if (!trimmed.isEmpty()) {
            terms.append(trimmed);
        }
    }
    return terms;
}

void BaseCloudSttClient::prepareRequest(QNetworkRequest& request) const {
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    NetworkTlsHelper::applySecureTls(request);
    request.setTransferTimeout(m_transferTimeout);
}

void BaseCloudSttClient::postRequest(QNetworkRequest request, QHttpMultiPart* parts) {
    prepareRequest(request);
    auto* reply = m_nam->post(request, parts);
    parts->setParent(reply);
    m_requestRunner.trackReply(reply);
}

void BaseCloudSttClient::postRequest(QNetworkRequest request, const QByteArray& payload) {
    prepareRequest(request);
    m_requestRunner.trackReply(m_nam->post(request, payload));
}

AbstractCloudSttClient::ErrorCategory BaseCloudSttClient::classifyCommonError(const CloudApiResponse& res,
                                                                              QString& outMessage,
                                                                              const QString& providerDisplayName) {
    ErrorCategory cat = ErrorCategory::GeneralError;
    outMessage = CloudResponseParser::safeErrorMessage(res, providerDisplayName);

    if (res.httpStatus == 401 || res.httpStatus == 403 ||
        res.errorMessage.contains(u"API_KEY_INVALID"_s, Qt::CaseInsensitive) ||
        res.errorMessage.contains(u"Invalid API Key"_s, Qt::CaseInsensitive) ||
        res.errorMessage.contains(u"API key not valid"_s, Qt::CaseInsensitive)) {
        cat = ErrorCategory::InvalidApiKey;
        outMessage = tr("Invalid API Key. Please check your %1 API key in Settings.").arg(providerDisplayName);
    } else if (res.httpStatus == 402 || res.errorMessage.contains(u"billing"_s, Qt::CaseInsensitive) ||
               res.errorMessage.contains(u"insufficient_quota"_s, Qt::CaseInsensitive) ||
               res.errorMessage.contains(u"payment_required"_s, Qt::CaseInsensitive)) {
        cat = ErrorCategory::BillingError;
        outMessage =
            tr("Billing error. Please verify your %1 account balance or payment details.").arg(providerDisplayName);
    } else if (res.isRateLimited) {
        cat = ErrorCategory::RateLimited;
    } else if (res.networkError == QNetworkReply::HostNotFoundError ||
               res.networkError == QNetworkReply::ConnectionRefusedError ||
               res.networkError == QNetworkReply::TimeoutError ||
               res.networkError == QNetworkReply::NetworkSessionFailedError) {
        cat = ErrorCategory::NetworkOffline;
        outMessage = tr("No internet connection. Please check your network and try again.");
    }

    return cat;
}

AbstractCloudSttClient::ErrorCategory BaseCloudSttClient::classifyError(const CloudApiResponse& res,
                                                                        QString& outMessage) {
    return classifyCommonError(res, outMessage, m_providerDisplayName);
}

void BaseCloudSttClient::handleApiResponse(const CloudApiResponse& res) {
    qCDebug(lcNetwork) << m_providerLogName << "HTTP status:" << res.httpStatus << "Elapsed ms:" << res.latencyMs;
    if (!res.isSuccess) {
        QString errorText;
        const ErrorCategory cat = classifyError(res, errorText);

        if (cat == ErrorCategory::RateLimited && res.retryAfterSeconds > 0) {
            setRetrySecondsRemaining(res.retryAfterSeconds);
            m_retryCountdownTimer->start();
        }

        qCWarning(lcNetwork) << m_providerLogName << "Request failed, HTTP status:" << res.httpStatus
                             << "network error:" << res.networkError << "category:" << static_cast<int>(cat);
        setLastError(errorText, cat);
        m_requestRunner.reset();
        emit errorOccurred(errorText);
        return;
    }

    QString text;
    if (!parseTranscript(res, text) || text.trimmed().isEmpty()) {
        const QString err = tr("%1 API returned empty transcription").arg(m_providerDisplayName);
        setLastError(err, ErrorCategory::GeneralError);
        m_requestRunner.reset();
        emit errorOccurred(err);
        return;
    }

    m_lastWavData.clear();
    m_lastResult = m_dispatchedResult;
    m_lastResult.text = text;
    setLastError({}, ErrorCategory::None);
    m_requestRunner.reset();
    emit transcriptionReady(text);
}

TranscriptionResult BaseCloudSttClient::lastTranscriptionResult() const {
    return m_lastResult;
}
