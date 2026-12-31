#pragma once

#include "AbstractCloudSttClient.h"
#include "HttpRequestRunner.h"

#include <QByteArray>
#include <QPointer>
#include <QString>

#include <chrono>

class ApiKeyStore;
class QNetworkAccessManager;
class QHttpMultiPart;
class QTimer;
class SettingsManager;
struct CloudApiResponse;

class BaseCloudSttClient : public AbstractCloudSttClient {
    Q_OBJECT

    Q_PROPERTY(QString apiKey READ apiKey WRITE setApiKey NOTIFY apiKeyChanged FINAL)

public:
    explicit BaseCloudSttClient(QString providerLogName, QString providerDisplayName,
                                std::chrono::milliseconds transferTimeout = std::chrono::seconds(15),
                                QObject* parent = nullptr);
    ~BaseCloudSttClient() override;

    void setKeyStore(ApiKeyStore* store);
    ApiKeyStore* keyStore() const;

    void setNetworkAccessManager(QNetworkAccessManager* nam);
    [[nodiscard]] QNetworkAccessManager* networkAccessManager() const noexcept;

    virtual void setSettingsManager(SettingsManager* settings);
    [[nodiscard]] SettingsManager* settingsManager() const noexcept;

    QString apiKey() const;
    void setApiKey(const QString& key);

    bool isApiKeySet() const override;
    bool isApiKeyInvalid() const override;
    bool isRateLimited() const override;
    int retrySecondsRemaining() const override;
    ErrorCategory errorCategory() const override;
    QString lastError() const override;
    TranscriptionResult lastTranscriptionResult() const override;

    bool isReady() const override;
    bool isBusy() const override;
    bool isCancelled() const;

    void activate() override;
    void deactivate() override;

    Q_INVOKABLE void transcribe(const QByteArray& wavData) override;
    Q_INVOKABLE void retryLast() override;
    Q_INVOKABLE void cancel() override;

    virtual void loadSettings() = 0;

signals:
    void apiKeyChanged();

protected:
    static QStringList vocabularyTerms(const QString& vocabulary);
    void onApiKeySetChanged();
    virtual void sendTranscribeRequest() = 0;
    virtual bool parseTranscript(const CloudApiResponse& res, QString& outText) = 0;
    void postRequest(QNetworkRequest request, QHttpMultiPart* parts);
    void postRequest(QNetworkRequest request, const QByteArray& payload);
    void prepareRequest(QNetworkRequest& request) const;
    void dispatch();
    virtual ErrorCategory classifyError(const CloudApiResponse& res, QString& outMessage);
    void handleApiResponse(const CloudApiResponse& res);

    static ErrorCategory classifyCommonError(const CloudApiResponse& res, QString& outMessage,
                                             const QString& providerDisplayName);

    void setLastError(const QString& error, ErrorCategory category = ErrorCategory::GeneralError);
    void setErrorCategory(ErrorCategory category);
    void setRetrySecondsRemaining(int seconds);

    ApiKeyStore* m_keyStore = nullptr;
    SettingsManager* m_settingsManager = nullptr;
    bool m_ownsKeyStore = false;

    QNetworkAccessManager* m_nam = nullptr;
    HttpRequestRunner m_requestRunner;
    std::chrono::milliseconds m_transferTimeout;
    QTimer* m_retryCountdownTimer = nullptr;

    QByteArray m_lastWavData;
    QString m_lastError;
    TranscriptionResult m_lastResult;
    ErrorCategory m_errorCategory = ErrorCategory::None;
    int m_retrySecondsRemaining = 0;
    TranscriptionResult m_dispatchedResult;
    QString m_providerLogName;
    QString m_providerDisplayName;
};
