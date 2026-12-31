#include "NotificationPresenter.h"

#include "AudioRecorder.h"
#include "DictationCoordinator.h"
#include "LoggingCategories.h"

#include "CompositeSttEngine.h"
#include "LinuxNotificationService.h"

#include <QDebug>

using namespace Qt::StringLiterals;

NotificationPresenter::NotificationPresenter(QObject* parent)
    : QObject(parent) { }

void NotificationPresenter::setNotificationService(LinuxNotificationService* service) {
    if (m_notificationService == service) {
        return;
    }

    if (m_notificationService) {
        disconnect(m_notificationService, &LinuxNotificationService::actionInvoked, this,
                   &NotificationPresenter::onNotificationActionInvoked);
    }

    m_notificationService = service;

    if (m_notificationService) {
        connect(m_notificationService, &LinuxNotificationService::actionInvoked, this,
                &NotificationPresenter::onNotificationActionInvoked);
    }
}

LinuxNotificationService* NotificationPresenter::notificationService() const noexcept {
    return m_notificationService;
}

void NotificationPresenter::setDictationCoordinator(DictationCoordinator* coordinator) {
    if (m_dictationCoordinator == coordinator) {
        return;
    }

    if (m_dictationCoordinator) {
        disconnect(m_dictationCoordinator, &DictationCoordinator::errorOccurred, this,
                   &NotificationPresenter::onCoordinatorErrorOccurred);
        disconnect(m_dictationCoordinator, &DictationCoordinator::transcriptionFinished, this,
                   &NotificationPresenter::onCoordinatorTranscriptionFinished);
        disconnect(m_dictationCoordinator, &DictationCoordinator::maxDurationWarningTriggered, this,
                   &NotificationPresenter::onCoordinatorMaxDurationWarning);
        disconnect(m_dictationCoordinator, &DictationCoordinator::llmFallbackWarningTriggered, this,
                   &NotificationPresenter::onCoordinatorLlmFallbackWarning);
    }

    m_dictationCoordinator = coordinator;

    if (m_dictationCoordinator) {
        connect(m_dictationCoordinator, &DictationCoordinator::errorOccurred, this,
                &NotificationPresenter::onCoordinatorErrorOccurred);
        connect(m_dictationCoordinator, &DictationCoordinator::transcriptionFinished, this,
                &NotificationPresenter::onCoordinatorTranscriptionFinished);
        connect(m_dictationCoordinator, &DictationCoordinator::maxDurationWarningTriggered, this,
                &NotificationPresenter::onCoordinatorMaxDurationWarning);
        connect(m_dictationCoordinator, &DictationCoordinator::llmFallbackWarningTriggered, this,
                &NotificationPresenter::onCoordinatorLlmFallbackWarning);
    }
}

DictationCoordinator* NotificationPresenter::dictationCoordinator() const noexcept {
    return m_dictationCoordinator;
}

void NotificationPresenter::setAudioRecorder(AudioRecorder* recorder) {
    if (m_audioRecorder == recorder) {
        return;
    }

    if (m_audioRecorder) {
        disconnect(m_audioRecorder, &AudioRecorder::audioInputDeviceDisconnected, this,
                   &NotificationPresenter::onAudioDeviceDisconnected);
        disconnect(m_audioRecorder, &AudioRecorder::hasAudioInputDeviceChanged, this,
                   &NotificationPresenter::onAudioDeviceAvailabilityChanged);
    }

    m_audioRecorder = recorder;

    if (m_audioRecorder) {
        connect(m_audioRecorder, &AudioRecorder::audioInputDeviceDisconnected, this,
                &NotificationPresenter::onAudioDeviceDisconnected);
        connect(m_audioRecorder, &AudioRecorder::hasAudioInputDeviceChanged, this,
                &NotificationPresenter::onAudioDeviceAvailabilityChanged);
    }
}

AudioRecorder* NotificationPresenter::audioRecorder() const noexcept {
    return m_audioRecorder;
}

void NotificationPresenter::setCompositeSttEngine(CompositeSttEngine* engine) {
    if (m_sttEngine == engine) {
        return;
    }

    if (m_sttEngine) {
        disconnect(m_sttEngine, &CompositeSttEngine::failoverTriggered, this,
                   &NotificationPresenter::onFailoverTriggered);
        disconnect(m_sttEngine, &CompositeSttEngine::onlineRestored, this, &NotificationPresenter::onOnlineRestored);
        disconnect(m_sttEngine, &CompositeSttEngine::offlineModelRequired, this,
                   &NotificationPresenter::onOfflineModelRequired);
        disconnect(m_sttEngine, &CompositeSttEngine::offlineSwitchSuggested, this,
                   &NotificationPresenter::onOfflineSwitchSuggested);
        disconnect(m_sttEngine, &CompositeSttEngine::onlineSwitchSuggested, this,
                   &NotificationPresenter::onOnlineSwitchSuggested);
        disconnect(m_sttEngine, &CompositeSttEngine::networkDisconnectedDuringSession, this,
                   &NotificationPresenter::onNetworkDisconnectedDuringSession);
        disconnect(m_sttEngine, &CompositeSttEngine::modelLoadFailed, this, &NotificationPresenter::onModelLoadFailed);
    }

    m_sttEngine = engine;

    if (m_sttEngine) {
        connect(m_sttEngine, &CompositeSttEngine::failoverTriggered, this, &NotificationPresenter::onFailoverTriggered);
        connect(m_sttEngine, &CompositeSttEngine::onlineRestored, this, &NotificationPresenter::onOnlineRestored);
        connect(m_sttEngine, &CompositeSttEngine::offlineModelRequired, this,
                &NotificationPresenter::onOfflineModelRequired);
        connect(m_sttEngine, &CompositeSttEngine::offlineSwitchSuggested, this,
                &NotificationPresenter::onOfflineSwitchSuggested);
        connect(m_sttEngine, &CompositeSttEngine::onlineSwitchSuggested, this,
                &NotificationPresenter::onOnlineSwitchSuggested);
        connect(m_sttEngine, &CompositeSttEngine::networkDisconnectedDuringSession, this,
                &NotificationPresenter::onNetworkDisconnectedDuringSession);
        connect(m_sttEngine, &CompositeSttEngine::modelLoadFailed, this, &NotificationPresenter::onModelLoadFailed);
    }
}

CompositeSttEngine* NotificationPresenter::compositeSttEngine() const noexcept {
    return m_sttEngine;
}

void NotificationPresenter::onNotificationActionInvoked(uint id, const QString& actionKey) {
    Q_UNUSED(id);
    qCDebug(lcSpeech) << "NotificationPresenter: action invoked:" << actionKey;
    if (actionKey == u"default"_s || actionKey == u"open"_s) {
        emit requestShowWindow();
    } else if (actionKey == u"audio"_s) {
        emit requestNavigate(u"audio"_s);
    } else if (actionKey == u"shortcuts"_s) {
        emit requestNavigate(u"shortcuts"_s);
    } else if (actionKey == u"settings"_s || actionKey == u"system"_s) {
        emit requestNavigate(u"system"_s);
    } else if (actionKey == u"cloud"_s) {
        emit requestNavigate(u"cloud"_s);
    } else if (actionKey == u"offline"_s) {
        emit requestNavigate(u"offline"_s);
    } else if (actionKey == u"switch_offline"_s) {
        if (m_dictationCoordinator) {
            m_dictationCoordinator->applyOfflineSwitch();
        }
    } else if (actionKey == u"switch_cloud"_s) {
        if (m_dictationCoordinator) {
            m_dictationCoordinator->restoreOnlineBackend();
        }
    } else if (actionKey == u"quit"_s) {
        emit requestQuitApp();
    }
}

void NotificationPresenter::onCoordinatorErrorOccurred(const QString& error) {
    sendCategoryNotification(u"transcription"_s, tr("Transcription Failed"), error,
                             static_cast<int>(LinuxNotificationService::Urgency::Critical), u"dialog-error"_s,
                             {u"default"_s, tr("Open Tattle")});
}

void NotificationPresenter::onCoordinatorTranscriptionFinished(const QString& text) {
    Q_UNUSED(text);
    if (m_notificationService) {
        m_notificationService->clearCategory(u"transcription"_s);
    }
}

void NotificationPresenter::onCoordinatorMaxDurationWarning() {
    const auto limit = m_audioRecorder ? m_audioRecorder->maxRecordingDuration() : AudioRecorder::kMaxRecordingDuration;
    sendCategoryNotification(u"recording_limit"_s, tr("Recording Limit Reached"),
                             tr("Recording stopped after %1 seconds. Transcribing audio.").arg(limit.count() / 1000.0),
                             static_cast<int>(LinuxNotificationService::Urgency::Normal), u"dialog-information"_s,
                             {u"default"_s, tr("Open Tattle")});
}

void NotificationPresenter::onCoordinatorLlmFallbackWarning(const QString& warning) {
    sendCategoryNotification(u"llm_fallback"_s, tr("Text Cleanup Unavailable"),
                             tr("Text cleanup failed (%1). Original speech dictation used instead.").arg(warning),
                             static_cast<int>(LinuxNotificationService::Urgency::Low), u"dialog-warning"_s,
                             {u"default"_s, tr("Open Tattle")});
}

void NotificationPresenter::onAudioDeviceDisconnected(const QString& deviceName, const QString& fallbackDeviceName) {
    if (fallbackDeviceName.isEmpty()) {
        return;
    }

    sendCategoryNotification(u"microphone"_s, tr("Microphone Disconnected"),
                             tr("'%1' was disconnected. Switched to '%2'.").arg(deviceName, fallbackDeviceName),
                             static_cast<int>(LinuxNotificationService::Urgency::Normal), u"audio-input-microphone"_s,
                             {u"audio"_s, tr("Audio Settings")});
}

void NotificationPresenter::onAudioDeviceAvailabilityChanged() {
    if (!m_audioRecorder) {
        return;
    }

    if (!m_audioRecorder->hasAudioInputDevice()) {
        sendCategoryNotification(u"microphone"_s, tr("No Microphone Detected"),
                                 tr("Microphone disconnected. Please reconnect your microphone to dictate."),
                                 static_cast<int>(LinuxNotificationService::Urgency::Normal),
                                 u"audio-input-microphone"_s, {u"audio"_s, tr("Audio Settings")});
    } else {
        if (m_notificationService) {
            m_notificationService->clearCategory(u"microphone"_s);
        }
    }
}

void NotificationPresenter::onFailoverTriggered() {
    sendCategoryNotification(u"failover"_s, tr("Tattle: Switched to Offline Dictation"),
                             tr("Internet connection offline. Automatically switched to local speech model."),
                             static_cast<int>(LinuxNotificationService::Urgency::Normal), u"network-offline"_s);
}

void NotificationPresenter::onOnlineRestored() {
    sendCategoryNotification(u"failover"_s, tr("Tattle: Internet Connection Restored"),
                             tr("Switched back to Cloud speech recognition."),
                             static_cast<int>(LinuxNotificationService::Urgency::Normal), u"network-wireless"_s);
}

void NotificationPresenter::onOfflineModelRequired() {
    sendCategoryNotification(u"failover"_s, tr("Offline Model Required"),
                             tr("No internet connection available. Open Tattle and download a speech model to "
                                "use offline dictation."),
                             static_cast<int>(LinuxNotificationService::Urgency::Critical), u"dialog-warning"_s,
                             {u"offline"_s, tr("Download Model")});
}

void NotificationPresenter::onOfflineSwitchSuggested(const QString& modelName) {
    const QString body = modelName.isEmpty()
                             ? tr("Cloud dictation unavailable. Switch to offline speech recognition?")
                             : tr("Cloud dictation unavailable. Switch to offline model (%1)?").arg(modelName);
    sendCategoryNotification(u"failover"_s, tr("Internet Connection Offline"), body,
                             static_cast<int>(LinuxNotificationService::Urgency::Normal), u"network-offline"_s,
                             {u"switch_offline"_s, tr("Switch to Offline"), u"offline"_s, tr("Offline Settings")});
}

void NotificationPresenter::onOnlineSwitchSuggested() {
    sendCategoryNotification(u"failover"_s, tr("Internet Connection Restored"),
                             tr("Connection restored. Switch back to Cloud transcription?"),
                             static_cast<int>(LinuxNotificationService::Urgency::Normal), u"network-wireless"_s,
                             {u"switch_cloud"_s, tr("Switch to Cloud")});
}

void NotificationPresenter::onNetworkDisconnectedDuringSession() {
    sendCategoryNotification(
        u"failover"_s, tr("Tattle: Network Disconnected"),
        tr("Internet connection lost while recording. The current mode will continue until this recording finishes."),
        static_cast<int>(LinuxNotificationService::Urgency::Normal), u"network-offline"_s);
}

void NotificationPresenter::onModelLoadFailed(const QString& modelPath, const QString& error) {
    Q_UNUSED(error);
    sendCategoryNotification(
        u"model"_s, tr("Tattle: Model Load Failed"),
        tr("Could not load offline speech model (%1). Please verify the model in Settings.").arg(modelPath),
        static_cast<int>(LinuxNotificationService::Urgency::Normal), u"dialog-error"_s);
}

void NotificationPresenter::sendNotification(const QString& title, const QString& body, int urgency,
                                             const QString& icon) {
    if (m_notificationService) {
        m_notificationService->showNotification(title, body, static_cast<LinuxNotificationService::Urgency>(urgency),
                                                icon);
    }
}

void NotificationPresenter::sendCategoryNotification(const QString& categoryKey, const QString& title,
                                                     const QString& body, int urgency, const QString& icon,
                                                     const QStringList& actions) {
    if (m_notificationService) {
        m_notificationService->showCategoryNotification(
            categoryKey, title, body, static_cast<LinuxNotificationService::Urgency>(urgency), icon, 5000, actions);
    }
}
