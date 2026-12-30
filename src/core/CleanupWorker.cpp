#include "CleanupWorker.h"

#include "LoggingCategories.h"

#include <QMetaObject>

using namespace Qt::StringLiterals;

namespace {

std::string qtNfcNormalize(std::string_view input) {
    const QString s = QString::fromUtf8(input.data(), static_cast<qsizetype>(input.size()));
    return s.normalized(QString::NormalizationForm_C).toUtf8().toStdString();
}

} // namespace

class CleanupWorkerRunner : public QObject {
    Q_OBJECT

public:
    explicit CleanupWorkerRunner(QObject* parent = nullptr)
        : QObject(parent) { }

    void setEngine(std::unique_ptr<tattle::cleanup::CleanupEngine> engine) { m_engine = std::move(engine); }

public slots:
    void load(std::uint64_t gen, const QString& bundleDir) {
        if (!m_engine) {
            emit loaded(gen, false, tr("Cleanup engine is unavailable."));
            return;
        }
        try {
            if (auto* onnx = dynamic_cast<tattle::cleanup::OnnxCleanupEngine*>(m_engine.get())) {
                std::string err;
                const bool ok = onnx->load(bundleDir.toStdString(), err, qtNfcNormalize, 4);
                emit loaded(gen, ok, QString::fromStdString(err));
                return;
            }
            emit loaded(gen, m_engine->isLoaded(), QString());
        } catch (const std::exception& e) {
            emit loaded(gen, false, QString::fromUtf8(e.what()));
        } catch (...) {
            emit loaded(gen, false, tr("Unexpected error loading cleanup model."));
        }
    }

    void unload(std::uint64_t gen) {
        if (m_engine) {
            m_engine->unload();
        }
        emit unloaded(gen);
    }

    void runJob(std::uint64_t requestId, const QString& text, int asrInt, const QStringList& protectedTerms,
                qint64 deadlineNs, std::shared_ptr<tattle::cleanup::CleanupCancelToken> cancelToken) {
        const auto deadline = std::chrono::steady_clock::time_point(std::chrono::nanoseconds(deadlineNs));
        if (cancelToken && cancelToken->cancelled.load(std::memory_order_acquire)) {
            emit jobDone(requestId, false, false, true, {}, u"cancelled"_s);
            return;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            emit jobDone(requestId, false, true, false, {}, u"deadline expired"_s);
            return;
        }
        if (!m_engine || !m_engine->isLoaded()) {
            emit jobDone(requestId, false, false, false, {}, u"cleanup model not ready"_s);
            return;
        }

        try {
            std::vector<std::string> terms;
            terms.reserve(static_cast<std::size_t>(protectedTerms.size()));
            for (const QString& t : protectedTerms) {
                if (!t.trimmed().isEmpty()) {
                    terms.push_back(t.trimmed().toUtf8().toStdString());
                }
            }

            tattle::cleanup::CleanupOptions opts;
            opts.asr = static_cast<tattle::cleanup::AsrProfile>(asrInt);
            opts.protectedTerms = tattle::cleanup::ProtectedTerms(terms, qtNfcNormalize);
            opts.deadline = deadline;
            opts.cancelToken = std::move(cancelToken);

            const std::string utf8 = text.toUtf8().toStdString();
            const auto res = m_engine->cleanText(utf8, opts);
            emit jobDone(requestId, res.ok, res.timedOut, res.cancelled, QString::fromStdString(res.text),
                         QString::fromStdString(res.error));
        } catch (const std::exception& e) {
            emit jobDone(requestId, false, false, false, {}, QString::fromUtf8(e.what()));
        } catch (...) {
            emit jobDone(requestId, false, false, false, {}, tr("Unexpected error during cleanup."));
        }
    }

signals:
    void loaded(std::uint64_t gen, bool ok, const QString& error);
    void unloaded(std::uint64_t gen);
    void jobDone(std::uint64_t requestId, bool ok, bool timedOut, bool cancelled, const QString& text,
                 const QString& error);

private:
    std::unique_ptr<tattle::cleanup::CleanupEngine> m_engine;
};

CleanupWorker::CleanupWorker(QObject* parent)
    : QObject(parent) {
    qRegisterMetaType<std::uint64_t>("std::uint64_t");
    qRegisterMetaType<std::shared_ptr<tattle::cleanup::CleanupCancelToken>>(
        "std::shared_ptr<tattle::cleanup::CleanupCancelToken>");
    auto* runner = new CleanupWorkerRunner();
    runner->setEngine(std::make_unique<tattle::cleanup::OnnxCleanupEngine>());
    runner->moveToThread(&m_thread);
    m_runner = runner;

    connect(&m_thread, &QThread::finished, runner, &QObject::deleteLater);
    connect(runner, &CleanupWorkerRunner::loaded, this, &CleanupWorker::onWorkerLoaded, Qt::QueuedConnection);
    connect(runner, &CleanupWorkerRunner::unloaded, this, &CleanupWorker::onWorkerUnloaded, Qt::QueuedConnection);
    connect(runner, &CleanupWorkerRunner::jobDone, this, &CleanupWorker::onWorkerJobDone, Qt::QueuedConnection);

    m_thread.setObjectName(u"LocalCleanupThread"_s);
    m_thread.start();
}

CleanupWorker::~CleanupWorker() {
    if (m_activeCancelToken) {
        m_activeCancelToken->cancel();
        m_activeCancelToken.reset();
    }
    if (m_runner && m_thread.isRunning()) {
        QMetaObject::invokeMethod(m_runner, "unload", Qt::BlockingQueuedConnection,
                                  Q_ARG(std::uint64_t, ++m_generation));
    }
    m_thread.quit();
    m_thread.wait();
}

void CleanupWorker::setEngineFactory(std::function<std::unique_ptr<tattle::cleanup::CleanupEngine>()> factory) {
    m_engineFactory = std::move(factory);
    if (m_runner && m_engineFactory) {
        auto* runner = static_cast<CleanupWorkerRunner*>(m_runner);
        auto engine = m_engineFactory();
        QMetaObject::invokeMethod(
            runner, [runner, e = std::move(engine)]() mutable { runner->setEngine(std::move(e)); },
            Qt::BlockingQueuedConnection);
    }
}

void CleanupWorker::warmUp(const QString& bundleDir) {
    if (bundleDir.isEmpty()) {
        setState(State::NotInstalled);
        return;
    }
    if (m_state == State::Ready && m_loadedBundleDir == bundleDir) {
        return;
    }
    if (m_state == State::Warming && m_loadedBundleDir == bundleDir) {
        return;
    }
    m_loadedBundleDir = bundleDir;
    m_lastError.clear();
    setState(State::Warming);
    const std::uint64_t gen = ++m_generation;
    QMetaObject::invokeMethod(m_runner, "load", Qt::QueuedConnection, Q_ARG(std::uint64_t, gen),
                              Q_ARG(QString, bundleDir));
}

void CleanupWorker::unload() {
    if (m_activeCancelToken) {
        m_activeCancelToken->cancel();
        m_activeCancelToken.reset();
    }
    m_loadedBundleDir.clear();
    const std::uint64_t gen = ++m_generation;
    setState(State::Installed);
    QMetaObject::invokeMethod(m_runner, "unload", Qt::QueuedConnection, Q_ARG(std::uint64_t, gen));
}

bool CleanupWorker::submitJob(const JobRequest& req) {
    if (!isReady()) {
        return false;
    }
    bool expected = false;
    if (!m_busy.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        return false;
    }
    m_activeRequestId = req.requestId;
    m_activeCancelToken = req.cancelToken;
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(req.deadline.time_since_epoch()).count();
    QMetaObject::invokeMethod(m_runner, "runJob", Qt::QueuedConnection, Q_ARG(std::uint64_t, req.requestId),
                              Q_ARG(QString, req.text), Q_ARG(int, static_cast<int>(req.asr)),
                              Q_ARG(QStringList, req.protectedTerms), Q_ARG(qint64, static_cast<qint64>(ns)),
                              Q_ARG(std::shared_ptr<tattle::cleanup::CleanupCancelToken>, req.cancelToken));
    return true;
}

void CleanupWorker::cancelJob(std::uint64_t requestId) {
    if (m_activeRequestId == requestId && m_activeCancelToken) {
        m_activeCancelToken->cancel();
        m_activeCancelToken.reset();
    }
}

void CleanupWorker::setState(State state) {
    if (m_state != state) {
        m_state = state;
        emit stateChanged(m_state);
    }
}

void CleanupWorker::onWorkerLoaded(std::uint64_t gen, bool ok, const QString& error) {
    if (gen != m_generation) {
        return;
    }
    if (ok) {
        m_lastError.clear();
        setState(State::Ready);
    } else {
        m_lastError = error;
        qCWarning(lcSpeech) << "CleanupWorker: Failed to load cleanup model:" << error;
        setState(State::Error);
    }
}

void CleanupWorker::onWorkerUnloaded(std::uint64_t gen) {
    if (gen != m_generation) {
        return;
    }
    m_busy.store(false, std::memory_order_release);
}

void CleanupWorker::onWorkerJobDone(std::uint64_t requestId, bool ok, bool timedOut, bool cancelled,
                                    const QString& text, const QString& error) {
    m_busy.store(false, std::memory_order_release);
    if (m_activeRequestId == requestId) {
        m_activeRequestId = 0;
        m_activeCancelToken.reset();
    }
    emit jobFinished(requestId, ok, timedOut, cancelled, text, error);
}

#include "CleanupWorker.moc"
