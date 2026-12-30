#include "ApplicationContext.h"

#include "AudioRecorder.h"
#include "DBusService.h"
#include "DaemonConnector.h"
#include "DictationCoordinator.h"
#include "GroqLlmClient.h"
#include "GroqSttClient.h"
#include "LoggingCategories.h"
#include "TextInjector.h"

#include "AbstractCloudSttClient.h"
#include "ApiKeyStore.h"
#include "AudioFeedbackPlayer.h"
#include "CleanupModelManager.h"
#include "CleanupWorker.h"
#include "CloudSttRouter.h"
#include "CompositeSttEngine.h"
#include "GeminiSttClient.h"
#include "GlobalShortcutManager.h"
#include "HistoryRepository.h"
#include "LinuxNotificationService.h"
#include "MetaMusaSttClient.h"
#include "ModelService.h"
#include "NotificationPresenter.h"
#include "SarvamSttClient.h"
#include "SettingsManager.h"
#include "SettingsService.h"
#include "StatusNotifierService.h"
#include "SystemHealthMonitor.h"
#include "SystemService.h"
#include "TranscribeModelManager.h"
#include "TranscribeSttClient.h"

#include <QDBusConnection>
#include <QDBusServiceWatcher>

using namespace Qt::StringLiterals;

ApplicationContext::ApplicationContext(QObject* parent)
    : QObject(parent) { }

void ApplicationContext::initializeHeadless(bool startServices) {
    if (m_initialized) {
        return;
    }

    m_settingsManager = new SettingsManager(this);
    m_settingsService = new SettingsService(m_settingsManager, this);

    m_groqSttClient = new GroqSttClient(this);
    m_geminiSttClient = new GeminiSttClient(this);
    m_metaMusaSttClient = new MetaMusaSttClient(this);
    m_sarvamSttClient = new SarvamSttClient(this);
    m_cloudSttRouter = new CloudSttRouter(this);
    m_transcribeModelManager = new TranscribeModelManager(this);
    m_transcribeSttClient = new TranscribeSttClient(this);
    m_compositeSttEngine = new CompositeSttEngine(this);
    m_notificationPresenter = new NotificationPresenter(this);
    m_groqLlmClient = new GroqLlmClient(this);
    m_cleanupModelManager = new CleanupModelManager(this);
    m_cleanupWorker = new CleanupWorker(this);
    m_audioRecorder = new AudioRecorder(this);
    m_shortcutManager = new GlobalShortcutManager(this);
    m_daemonConnector = new DaemonConnector(this);
    m_textInjector = new TextInjector(m_daemonConnector, nullptr, this);
    m_healthMonitor = new SystemHealthMonitor(this);
    m_feedbackPlayer = new AudioFeedbackPlayer(this);
    m_historyRepository = new HistoryRepository(QString(), this);
    m_dictationCoordinator = new DictationCoordinator(this);
    m_modelService = new ModelService(this);
    m_systemService = new SystemService(this);
    m_notificationService = new LinuxNotificationService(this);

    wireSubsystems();

    if (startServices) {
        if (m_daemonConnector) {
            QMetaObject::invokeMethod(m_daemonConnector, &DaemonConnector::connectToServer, Qt::QueuedConnection);
        }

        if (m_dictationCoordinator) {
            m_dbusService = new DBusService(this);
            m_dbusService->registerServices(m_dictationCoordinator, m_modelService, m_systemService, m_settingsService);

            m_statusNotifierService = new StatusNotifierService(this);
            m_statusNotifierService->registerController(m_dictationCoordinator, m_systemService);
            if (m_systemService) {
                connect(m_statusNotifierService, &StatusNotifierService::requestShowWindow, m_systemService,
                        &SystemService::showWindow);
                connect(m_statusNotifierService, &StatusNotifierService::requestQuitApp, m_systemService,
                        &SystemService::quitApp);
            }

            if (QDBusConnection::sessionBus().isConnected()) {
                auto* guiWatcher =
                    new QDBusServiceWatcher(u"io.github.tattle.SettingsGui"_s, QDBusConnection::sessionBus(),
                                            QDBusServiceWatcher::WatchForUnregistration, this);
                connect(guiWatcher, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString&) {
                    if (m_dictationCoordinator) {
                        m_dictationCoordinator->setClientWindowFocused(false);
                    }
                });
            }
        }
    }

    m_initialized = true;
    qCDebug(lcSpeech) << "ApplicationContext: Headless composition root successfully initialized";
}

void ApplicationContext::reloadSettings() {
    qCDebug(lcSpeech) << "ApplicationContext: Reloading subsystem settings via SettingsManager";
    if (m_settingsManager) {
        m_settingsManager->load();
    }
    if (m_groqSttClient) {
        m_groqSttClient->loadSettings();
    }
    if (m_geminiSttClient) {
        m_geminiSttClient->loadSettings();
    }
    if (m_metaMusaSttClient) {
        m_metaMusaSttClient->loadSettings();
    }
    if (m_sarvamSttClient) {
        m_sarvamSttClient->loadSettings();
    }
    if (m_groqLlmClient) {
        m_groqLlmClient->loadSettings();
    }
    if (m_cloudSttRouter) {
        m_cloudSttRouter->loadSettings();
    }
    if (m_compositeSttEngine) {
        m_compositeSttEngine->loadSettings();
    }
    if (m_transcribeModelManager) {
        m_transcribeModelManager->loadSettings();
    }
    if (m_transcribeSttClient) {
        m_transcribeSttClient->loadSettings();
    }
    if (m_feedbackPlayer) {
        m_feedbackPlayer->loadSettings();
    }
    if (m_notificationService) {
        m_notificationService->loadSettings();
    }
    if (m_textInjector) {
        m_textInjector->loadSettings();
    }
    if (m_dictationCoordinator) {
        m_dictationCoordinator->loadSettings();
    }
}

/**
 * @brief Interconnects signals, slots, and dependencies between all core subsystems.
 *
 * Configures communication channels between audio recording, speech-to-text clients,
 * model managers, LLM enhancers, text injectors, audio feedback, and the main
 * dictation coordinator.
 */
void ApplicationContext::wireSubsystems() {
    if (m_settingsManager) {
        if (m_cloudSttRouter) {
            m_cloudSttRouter->setSettingsManager(m_settingsManager);
        }
        if (m_compositeSttEngine) {
            m_compositeSttEngine->setSettingsManager(m_settingsManager);
        }
        if (m_groqSttClient) {
            m_groqSttClient->setSettingsManager(m_settingsManager);
        }
        if (m_geminiSttClient) {
            m_geminiSttClient->setSettingsManager(m_settingsManager);
        }
        if (m_metaMusaSttClient) {
            m_metaMusaSttClient->setSettingsManager(m_settingsManager);
        }
        if (m_sarvamSttClient) {
            m_sarvamSttClient->setSettingsManager(m_settingsManager);
        }
        if (m_groqLlmClient) {
            m_groqLlmClient->setSettingsManager(m_settingsManager);
        }
        if (m_transcribeModelManager) {
            m_transcribeModelManager->setSettingsManager(m_settingsManager);
        }
        if (m_feedbackPlayer) {
            m_feedbackPlayer->setSettingsManager(m_settingsManager);
        }
        if (m_notificationService) {
            m_notificationService->setSettingsManager(m_settingsManager);
        }
        if (m_textInjector) {
            m_textInjector->setSettingsManager(m_settingsManager);
        }
        if (m_dictationCoordinator) {
            m_dictationCoordinator->setSettingsManager(m_settingsManager);
        }
    }

    if (m_transcribeSttClient && m_transcribeModelManager) {
        m_transcribeSttClient->setModelManager(m_transcribeModelManager);
    }
    if (m_groqLlmClient && m_groqSttClient) {
        m_groqLlmClient->setKeyStore(m_groqSttClient->keyStore());
    }

    if (m_cloudSttRouter) {
        m_cloudSttRouter->registerProvider(u"groq"_s, m_groqSttClient);
        m_cloudSttRouter->registerProvider(u"gemini"_s, m_geminiSttClient);
        m_cloudSttRouter->registerProvider(u"meta-musa"_s, m_metaMusaSttClient);
        m_cloudSttRouter->registerProvider(u"sarvam"_s, m_sarvamSttClient);
    }

    if (m_compositeSttEngine) {
        AbstractCloudSttClient* cloudClient = m_cloudSttRouter ? static_cast<AbstractCloudSttClient*>(m_cloudSttRouter)
                                                               : static_cast<AbstractCloudSttClient*>(m_groqSttClient);
        m_compositeSttEngine->setCloudClient(cloudClient);
        m_compositeSttEngine->setOfflineClient(m_transcribeSttClient);
        m_compositeSttEngine->setModelManager(m_transcribeModelManager);
        m_compositeSttEngine->setHealthMonitor(m_healthMonitor);
        m_compositeSttEngine->setAudioRecorder(m_audioRecorder);
    }

    if (m_healthMonitor) {
        m_healthMonitor->setShortcutManager(m_shortcutManager);
        m_healthMonitor->setDaemonConnector(m_daemonConnector);
        m_healthMonitor->setAudioRecorder(m_audioRecorder);
        m_healthMonitor->setActiveSttClient(m_compositeSttEngine);
    }

    if (m_cleanupModelManager && m_cleanupWorker) {
        auto syncCleanupWarmState = [this]() {
            if (!m_cleanupModelManager || !m_cleanupWorker || !m_settingsManager) {
                return;
            }
            const bool wantLocal =
                (m_settingsManager->speechConfig().cleanupMode == SettingsManager::CleanupMode::Local);
            if (wantLocal && m_cleanupModelManager->isInstalled()) {
                m_cleanupWorker->warmUp(m_cleanupModelManager->activeBundlePath());
            } else if (!wantLocal && m_cleanupWorker->state() != CleanupWorker::State::NotInstalled) {
                m_cleanupWorker->unload();
            }
        };
        connect(m_cleanupModelManager, &CleanupModelManager::statusChanged, this, syncCleanupWarmState);
        if (m_settingsManager) {
            connect(m_settingsManager, &SettingsManager::speechConfigChanged, this,
                    [syncCleanupWarmState](const SettingsManager::SpeechConfig&) { syncCleanupWarmState(); });
        }
        syncCleanupWarmState();
    }

    if (m_modelService) {
        m_modelService->setModelManager(m_transcribeModelManager);
        m_modelService->setTranscribeClient(m_transcribeSttClient);
        m_modelService->setDictationCoordinator(m_dictationCoordinator);
        m_modelService->setCleanupModelManager(m_cleanupModelManager);
        m_modelService->setCleanupWorker(m_cleanupWorker);
    }

    if (m_systemService) {
        m_systemService->setShortcutManager(m_shortcutManager);
        m_systemService->setDaemonConnector(m_daemonConnector);
        m_systemService->setTextInjector(m_textInjector);
        m_systemService->setAudioRecorder(m_audioRecorder);
        m_systemService->setAudioFeedbackPlayer(m_feedbackPlayer);
        m_systemService->setDictationCoordinator(m_dictationCoordinator);
        m_systemService->setHealthMonitor(m_healthMonitor);
    }

    if (m_notificationPresenter) {
        m_notificationPresenter->setNotificationService(m_notificationService);
        m_notificationPresenter->setDictationCoordinator(m_dictationCoordinator);
        m_notificationPresenter->setAudioRecorder(m_audioRecorder);
        m_notificationPresenter->setCompositeSttEngine(m_compositeSttEngine);

        if (m_systemService) {
            connect(m_notificationPresenter, &NotificationPresenter::requestShowWindow, m_systemService,
                    &SystemService::showWindow);
            connect(m_notificationPresenter, &NotificationPresenter::requestNavigate, m_systemService,
                    &SystemService::navigateToSection);
            connect(m_notificationPresenter, &NotificationPresenter::requestQuitApp, m_systemService,
                    &SystemService::quitApp);
        }
    }

    if (m_dictationCoordinator) {
        m_dictationCoordinator->setHistoryRepository(m_historyRepository);
        m_dictationCoordinator->setAudioRecorder(m_audioRecorder);
        m_dictationCoordinator->setSttEngine(m_compositeSttEngine);
        m_dictationCoordinator->setLlmClient(m_groqLlmClient);
        m_dictationCoordinator->setCleanupWorker(m_cleanupWorker);
        m_dictationCoordinator->setCleanupModelManager(m_cleanupModelManager);
        m_dictationCoordinator->setShortcutManager(m_shortcutManager);
        m_dictationCoordinator->setTextInjector(m_textInjector);
        m_dictationCoordinator->setSystemService(m_systemService);

        if (m_feedbackPlayer) {
            connect(m_dictationCoordinator, &DictationCoordinator::recordingChanged, this, [this]() {
                if (m_dictationCoordinator && m_feedbackPlayer) {
                    if (m_dictationCoordinator->recording()) {
                        m_feedbackPlayer->playStartSound();
                    } else {
                        m_feedbackPlayer->playStopSound();
                    }
                }
            });
        }

        m_dictationCoordinator->initialize();
    }

    if (m_settingsService) {
        if (m_groqSttClient && m_groqSttClient->keyStore()) {
            m_settingsService->registerKeyStore(m_groqSttClient->keyStore());
        }
        if (m_geminiSttClient && m_geminiSttClient->keyStore()) {
            m_settingsService->registerKeyStore(m_geminiSttClient->keyStore());
        }
        connect(m_settingsService, &SettingsService::settingsReloadRequested, this,
                &ApplicationContext::reloadSettings);
    }

    if (m_transcribeModelManager && m_notificationService) {
        connect(m_transcribeModelManager, &TranscribeModelManager::modelDownloadFinished, this,
                [this](const QString& modelId, bool success, const QString& error) {
                    if (success) {
                        m_notificationService->showCategoryNotification(
                            u"model_download"_s, tr("Offline Model Ready"),
                            tr("Speech model '%1' downloaded and ready for dictation.").arg(modelId),
                            LinuxNotificationService::Urgency::Normal, u"software-update-available"_s, 5000,
                            {u"offline"_s, tr("Offline Settings")});
                    } else if (!error.isEmpty() && !error.contains(u"cancelled"_s, Qt::CaseInsensitive)) {
                        m_notificationService->showCategoryNotification(
                            u"model_download"_s, tr("Model Download Failed"),
                            tr("Failed to download '%1': %2").arg(modelId, error),
                            LinuxNotificationService::Urgency::Critical, u"dialog-error"_s, 6000,
                            {u"offline"_s, tr("Retry in Settings")});
                    }
                });
    }

    if (m_daemonConnector && m_notificationService) {
        connect(m_daemonConnector, &DaemonConnector::hasFatalErrorChanged, this, [this]() {
            if (m_daemonConnector->hasFatalError()) {
                m_notificationService->showCategoryNotification(
                    u"daemon_error"_s, tr("Text Paste Service Stopped"),
                    m_daemonConnector->fatalErrorMessage().isEmpty()
                        ? tr("Text paste service stopped. Automatic paste is unavailable.")
                        : m_daemonConnector->fatalErrorMessage(),
                    LinuxNotificationService::Urgency::Critical, u"dialog-warning"_s, 6000,
                    {u"system"_s, tr("System Settings")});
            }
        });
    }
}

bool ApplicationContext::isInitialized() const noexcept {
    return m_initialized;
}

DictationCoordinator* ApplicationContext::dictationCoordinator() const noexcept {
    return m_dictationCoordinator;
}

HistoryRepository* ApplicationContext::historyRepository() const noexcept {
    return m_historyRepository;
}

CompositeSttEngine* ApplicationContext::compositeSttEngine() const noexcept {
    return m_compositeSttEngine;
}

NotificationPresenter* ApplicationContext::notificationPresenter() const noexcept {
    return m_notificationPresenter;
}

SystemHealthMonitor* ApplicationContext::systemHealthMonitor() const noexcept {
    return m_healthMonitor;
}

AudioFeedbackPlayer* ApplicationContext::audioFeedbackPlayer() const noexcept {
    return m_feedbackPlayer;
}

ApiKeyStore* ApplicationContext::apiKeyStore() const noexcept {
    return m_groqSttClient ? m_groqSttClient->keyStore() : nullptr;
}

TranscribeSttClient* ApplicationContext::transcribeSttClient() const noexcept {
    return m_transcribeSttClient;
}

TranscribeModelManager* ApplicationContext::transcribeModelManager() const noexcept {
    return m_transcribeModelManager;
}

AbstractLlmClient* ApplicationContext::llmClient() const noexcept {
    return m_groqLlmClient;
}

CleanupModelManager* ApplicationContext::cleanupModelManager() const noexcept {
    return m_cleanupModelManager;
}

CleanupWorker* ApplicationContext::cleanupWorker() const noexcept {
    return m_cleanupWorker;
}

GroqSttClient* ApplicationContext::groqSttClient() const noexcept {
    return m_groqSttClient;
}

GeminiSttClient* ApplicationContext::geminiSttClient() const noexcept {
    return m_geminiSttClient;
}

MetaMusaSttClient* ApplicationContext::metaMusaSttClient() const noexcept {
    return m_metaMusaSttClient;
}

SarvamSttClient* ApplicationContext::sarvamSttClient() const noexcept {
    return m_sarvamSttClient;
}

CloudSttRouter* ApplicationContext::cloudSttRouter() const noexcept {
    return m_cloudSttRouter;
}

AudioRecorder* ApplicationContext::audioRecorder() const noexcept {
    return m_audioRecorder;
}

GlobalShortcutManager* ApplicationContext::shortcutManager() const noexcept {
    return m_shortcutManager;
}

TextInjector* ApplicationContext::textInjector() const noexcept {
    return m_textInjector;
}

DaemonConnector* ApplicationContext::daemonConnector() const noexcept {
    return m_daemonConnector;
}

DBusService* ApplicationContext::dbusService() const noexcept {
    return m_dbusService;
}

StatusNotifierService* ApplicationContext::statusNotifierService() const noexcept {
    return m_statusNotifierService;
}

LinuxNotificationService* ApplicationContext::notificationService() const noexcept {
    return m_notificationService;
}

ModelService* ApplicationContext::modelService() const noexcept {
    return m_modelService;
}

SystemService* ApplicationContext::systemService() const noexcept {
    return m_systemService;
}

SettingsManager* ApplicationContext::settingsManager() const noexcept {
    return m_settingsManager;
}

SettingsService* ApplicationContext::settingsService() const noexcept {
    return m_settingsService;
}
