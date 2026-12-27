#include "manager_lifecycle.h"
#include "standalone_diagnostic_registry.h"
#include "preview_keyboard.h"
#include "preview_orientation.h"
#include "preview_viewport.h"
#include "cef_cookie_store.h"
#include "native_webview_gpu.h"
#include "native_webview_input.h"
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
#include "preview_gpu.h"
#include "preview_scene_composition.h"
#endif

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMouseEvent>
#include <QPainter>
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickWindow>
#include <atomic>
#include <QScreen>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QSaveFile>
#include <QQmlEngine>
#include <cmath>

namespace {
const char ServiceName[] = "ru.androidcompatibilitylayer.appmanager";
const char ObjectPath[] = "/ru/androidcompatibilitylayer/appmanager";
const qint64 maxAppMetadataBytes = 1024 * 1024;
const qint64 maxAppsListBytes = 4 * 1024 * 1024;

bool readBoundedFile(const QString &path, qint64 limit, QByteArray *contents, bool *exists,
                     QString *error)
{
    QFile file(path);
    *exists = file.exists();
    if (!*exists) {
        contents->clear();
        return true;
    }
    if (QFileInfo(path).isSymLink() || !file.open(QIODevice::ReadOnly) ||
        file.size() < 0 || file.size() > limit) {
        if (error) *error = QStringLiteral("Cannot safely read shared microG metadata: %1").arg(path);
        return false;
    }
    *contents = file.readAll();
    if (file.error() != QFileDevice::NoError || contents->size() > limit) {
        if (error) *error = QStringLiteral("Cannot read bounded shared microG metadata: %1").arg(path);
        return false;
    }
    return true;
}

bool writeAtomicFile(const QString &path, const QByteArray &contents, QString *error)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(contents) != contents.size() ||
        !file.commit()) {
        if (error) *error = QStringLiteral("Cannot atomically write shared microG metadata: %1").arg(path);
        return false;
    }
    return true;
}
}

ManagerLifecycle::ManagerLifecycle(const std::function<bool()> &showGui, QObject *parent,
                                   int idleMilliseconds)
    : QObject(parent), m_showGui(showGui), m_provider(QDBusConnection::sessionBus(), nullptr,
                                                    [this]() { noteRequest(); })
{
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    m_authGpuState = std::make_shared<PreviewGpuState>();
    m_authGpuState->setDmaBufOwner(0, 0);
    m_pendingAuthGpuTimer.setSingleShot(true);
    connect(&m_pendingAuthGpuTimer, &QTimer::timeout, this, [this]() {
        qWarning("Shared microG GPU frame timed out waiting for the authentication surface.");
        rejectPendingAuthenticationGpuFrame();
    });
    m_worker.setGpuFrameHandler([this](AuroraDmaBufFrame &&frame,
                                       const std::function<void(quint64, bool)> &completion) {
        if (m_pendingAuthGpuFrame || m_authUiChannel != frame.channel ||
            m_worker.authenticationGeneration(frame.channel) != frame.generation)
            return false;
        if (m_authOrientationPending && frame.surfaceEpoch != m_authOrientationEpoch) {
            completion(frame.id, true);
            return true;
        }
        m_pendingAuthGpuFrame.reset(new AuroraDmaBufFrame(std::move(frame)));
        m_pendingAuthGpuCompletion = completion;
        m_pendingAuthGpuTimer.start(800);
        submitPendingAuthenticationGpuFrame();
        return true;
    });
    connect(&m_worker, &SharedMicrogSupervisor::authenticationSceneChanged, this,
            [this](quint64 channel, quint64 generation, const PreviewSceneFrame &commands,
                   int width, int height, quint64 surfaceEpoch) {
        if (m_authUiChannel != channel || m_worker.authenticationGeneration(channel) != generation)
            return;
        if (m_authOrientationPending && surfaceEpoch != m_authOrientationEpoch) return;
        m_pendingAuthScene = commands;
        m_pendingAuthSceneSize = QSize(width, height);
        m_pendingAuthSceneGeneration = generation;
        m_pendingAuthSceneEpoch = surfaceEpoch;
        submitPendingAuthenticationScene();
    });
#endif
    m_idle.setSingleShot(true);
    m_idle.setInterval(idleMilliseconds);
    connect(&m_idle, &QTimer::timeout, QCoreApplication::instance(), &QCoreApplication::quit);
    m_receiver.setActivationHandler([this]() { return this->showGui(); });
#ifdef ACL_STANDALONE_MICROG_DIAGNOSTIC
    connect(&m_receiver, &ExternalApkReceiver::diagnosticRequested, this, [this]() { noteRequest(); });
#endif
    connect(&m_receiver, &ExternalApkReceiver::requested, this, [this](const QString &path) {
        if (this->showGui()) emit fileRequested(path);
        else qWarning("Cannot display an incoming file request.");
    });
    connect(&m_receiver, &ExternalApkReceiver::rejected, this, [this](const QString &message) {
        emit fileRejected(message);
    });
    connect(&m_worker, &SharedMicrogSupervisor::workerDied,
            &m_provider, &SharedMicrogProviderObject::revokeAllChannels);
    m_microgRestart.setSingleShot(true);
    connect(&m_worker, &SharedMicrogSupervisor::workerDied, this, [this]() {
        finishSharedMicrogWaiters(false, QStringLiteral("The shared microG worker stopped."));
        if (m_microgBackground) m_microgRestart.start(30000);
    });
    connect(&m_worker, &SharedMicrogSupervisor::workerReady, this, [this]() {
        finishSharedMicrogWaiters(true, QString());
    });
    connect(&m_microgRestart, &QTimer::timeout, this, [this]() {
        if (!m_microgBackground) return;
        QString error;
        if (!m_worker.startRetainedAsync(&error)) {
            qWarning("Cannot start the background microG worker: %s", qPrintable(error));
            finishSharedMicrogWaiters(false, error);
            if (m_microgBackground) m_microgRestart.start(30000);
        }
    });
    m_provider.setWorkerReadyHandler([this](const SharedMicrogProviderObject::WorkerReadyCompletion &completion) {
        ensureSharedMicrogReady(completion);
    });
    connect(&m_worker, &SharedMicrogSupervisor::channelDisconnected,
            &m_provider, &SharedMicrogProviderObject::releaseChannelById);
    connect(&m_worker, &SharedMicrogSupervisor::authenticationUiChanged, this,
            [this](quint64 channelId, bool active) {
        if (active) {
            if (m_authUiChannel && m_authUiChannel != channelId) {
                m_worker.sendBack(channelId);
                return;
            }
            if (!this->showGui()) {
                m_worker.sendBack(channelId);
                return;
            }
            m_authUiChannel = channelId;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
            m_authGpuState->setDmaBufOwner(channelId, m_worker.authenticationGeneration(channelId));
            m_authGpuFrameSize = QSize();
            m_authScene.clear();
            m_pendingAuthScene.clear();
            m_authSceneSize = QSize();
            m_pendingAuthSceneSize = QSize();
            m_pendingAuthSceneGeneration = 0;
            if (m_authSceneComposition) m_authSceneComposition->setFrame(PreviewSceneFrame());
#endif
            m_authFrame = QImage();
            m_pendingAuthFrame = QImage();
            m_authViewport = QSize();
            m_authDensity = 0;
            m_authFrameCurrent = false;
            m_authFramePath = NoFramePath;
            m_authViewportPending = false;
            m_authAwaitingViewportFrame = false;
            m_authOrientationPending = false;
            m_authFrameSurfaceEpoch = 0;
            m_pendingAuthFrameEpoch = 0;
            m_authResizeEpoch = 0;
            emit authenticationFrameChanged();
            emit authenticationUiChanged();
            return;
        }
        closeAuthenticationUi(channelId);
    });
    connect(&m_worker, &SharedMicrogSupervisor::authenticationFrameChanged, this,
            [this](quint64 channelId, const QImage &frame, quint64 surfaceEpoch) {
        acceptAuthenticationFrame(channelId, frame, surfaceEpoch);
    });
    connect(&m_worker, &SharedMicrogSupervisor::authenticationKeyboardRequested, this,
            [this](quint64 channelId, int kind, int flags, int enter) {
        if (m_authUiChannel == channelId && m_authKeyboard)
            m_authKeyboard->showKeyboard(kind, flags, enter);
    });
    connect(&m_worker, &SharedMicrogSupervisor::authenticationKeyboardHidden, this,
            [this](quint64 channelId) {
        if (m_authUiChannel == channelId && m_authKeyboard)
            m_authKeyboard->hideKeyboard();
    });
    connect(&m_worker, &SharedMicrogSupervisor::webViewRequest, this,
            [this](quint64 channel, quint64 generation, int operation, int id,
                   const QString &payload) {
        if (channel != m_authUiChannel || generation != m_worker.authenticationGeneration(channel) ||
            id <= 0) return;
        if (operation == 9) m_authWebViewIds.insert(id);
        if (operation == 12) {
            if (m_authWebViewProfileRequests.contains(id)) {
                qWarning("Shared microG WebView: duplicate profile request");
                return;
            }
            const quint64 serial = ++m_authWebViewProfileSerial;
            m_authWebViewProfileRequests.insert(id, serial);
            QTimer::singleShot(10000, this, [this, channel, generation, id, serial]() {
                if (m_authUiChannel == channel &&
                    m_worker.authenticationGeneration(channel) == generation &&
                    m_authWebViewProfileRequests.value(id) == serial) {
                    m_authWebViewProfileRequests.remove(id);
                    qWarning("Shared microG WebView: profile request expired");
                }
            });
        }
        emit authenticationWebViewRequest(channel, generation, operation, id, payload);
    });
    connect(&m_worker, &SharedMicrogSupervisor::workerDied, this, [this]() {
        closeAuthenticationUi(m_authUiChannel);
    });
    connect(&m_worker, &SharedMicrogSupervisor::channelDisconnected, this,
            [this](quint64 channelId) { closeAuthenticationUi(channelId); });
}

void ManagerLifecycle::acceptAuthenticationFrame(quint64 channelId, const QImage &frame, quint64 surfaceEpoch)
{
    if (m_authUiChannel != channelId) return;
    if (m_authOrientationPending && surfaceEpoch != m_authOrientationEpoch) return;
    if (m_authViewportPending) {
        m_pendingAuthFrame = frame;
        m_pendingAuthFrameEpoch = surfaceEpoch;
        return;
    }
    if (!m_authViewport.isEmpty() && frame.size() != m_authViewport) return;
    if (m_authFramePath != CpuFramePath) {
        qInfo("Shared microG frame received: cpu");
        qInfo("Shared microG frame fallback: %s", m_worker.gpuTransportAvailable()
              ? "GPU frame unavailable" : "GPU transport unavailable");
        m_authFramePath = CpuFramePath;
    }
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    ++m_authFrameRevision;
    m_authGpuFrameSize = QSize();
    m_authGpuState->clear();
    m_authScene.clear();
    m_authSceneSize = QSize();
    if (m_authSceneComposition) m_authSceneComposition->setFrame(PreviewSceneFrame());
    if (m_authSurface) QMetaObject::invokeMethod(m_authSurface, "requestGpuFrame", Qt::QueuedConnection);
#endif
    const bool firstFrame = m_authFrame.isNull() && !frame.isNull();
    m_authFrame = frame;
    m_authFrameSurfaceEpoch = surfaceEpoch;
    m_authFrameCurrent = !frame.isNull();
    m_authAwaitingViewportFrame = false;
    if (firstFrame) {
        quint64 nonzero = 0;
        for (int row = 0; row < frame.height(); ++row) {
            const unsigned char *pixels = frame.constScanLine(row);
            for (int i = 0; i < frame.width() * 4; ++i)
                if (pixels[i]) ++nonzero;
        }
        qInfo("Shared microG UI frame ready: channel=%llu, size=%dx%d, nonzero_bytes=%llu",
              static_cast<unsigned long long>(channelId),
              frame.width(), frame.height(), static_cast<unsigned long long>(nonzero));
    }
    if (m_authKeyboard && m_authSurface)
        m_authKeyboard->setSurface(m_authSurface, frame.size());
    emit authenticationFrameChanged();
}

ManagerLifecycle::~ManagerLifecycle()
{
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    rejectPendingAuthenticationGpuFrame();
#endif
    if (m_authKeyboard) m_authKeyboard->stop();
    m_provider.revokeAllChannels();
    m_worker.stop();
}

void ManagerLifecycle::closeAuthenticationUi(quint64 channelId)
{
    if (!channelId || m_authUiChannel != channelId) return;
    const QList<int> webViewIds = m_authWebViews.keys();
    for (int id : webViewIds) setNativeWebViewItem(id, nullptr);
    m_authWebViewIds.clear();
    m_authWebViewProfileRequests.clear();
    m_authUiChannel = 0;
    m_microgSettingsUi = false;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    ++m_authFrameRevision;
    rejectPendingAuthenticationGpuFrame();
    m_authGpuState->setDmaBufOwner(0, 0);
    m_authGpuFrameSize = QSize();
    m_authScene.clear();
    m_pendingAuthScene.clear();
    m_authSceneSize = QSize();
    m_pendingAuthSceneSize = QSize();
    m_pendingAuthSceneGeneration = 0;
    if (m_authSceneComposition) m_authSceneComposition->setFrame(PreviewSceneFrame());
    if (m_authSurface) QMetaObject::invokeMethod(m_authSurface, "requestGpuFrame", Qt::QueuedConnection);
#endif
    m_authFrame = QImage();
    m_pendingAuthFrame = QImage();
    m_authViewport = QSize();
    m_authDensity = 0;
    m_authFrameCurrent = false;
    m_authFramePath = NoFramePath;
    m_authViewportPending = false;
    m_authAwaitingViewportFrame = false;
    m_authOrientationPending = false;
    m_authFrameSurfaceEpoch = 0;
    m_pendingAuthFrameEpoch = 0;
    m_authResizeEpoch = 0;
    if (m_authKeyboard) m_authKeyboard->hideKeyboard();
    if (m_authKeyboard && m_authSurface)
        m_authKeyboard->setSurface(nullptr, QSize());
    m_authSurface.clear();
    emit authenticationFrameChanged();
    emit authenticationUiChanged();
}

QSize ManagerLifecycle::authenticationFrameSize() const
{
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    if (!m_authSceneSize.isEmpty()) return m_authSceneSize;
    if (!m_authGpuFrameSize.isEmpty()) return m_authGpuFrameSize;
#endif
    return m_authFrame.size();
}

bool ManagerLifecycle::authenticationSceneAvailable() const
{
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    return !m_authSceneSize.isEmpty();
#else
    return false;
#endif
}

int ManagerLifecycle::authenticationSceneWidth() const
{
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    return m_authSceneSize.width();
#else
    return 0;
#endif
}

int ManagerLifecycle::authenticationSceneHeight() const
{
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    return m_authSceneSize.height();
#else
    return 0;
#endif
}

void ManagerLifecycle::attachNativeSceneComposition(QObject *item)
{
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    PreviewSceneComposition *composition = qobject_cast<PreviewSceneComposition *>(item);
    if (!composition) {
        qWarning("Shared microG scene composition is invalid.");
        return;
    }
    if (m_authSceneComposition && m_authSceneComposition != composition)
        m_authSceneComposition->setFrame(PreviewSceneFrame());
    m_authSceneComposition = composition;
    composition->setFrame(m_authScene);
    submitPendingAuthenticationScene();
#else
    Q_UNUSED(item);
#endif
}

void ManagerLifecycle::detachNativeSceneComposition(QObject *item)
{
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    if (m_authSceneComposition == item) {
        m_authSceneComposition->setFrame(PreviewSceneFrame());
        m_authSceneComposition = nullptr;
    }
#else
    Q_UNUSED(item);
#endif
}

#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
void ManagerLifecycle::submitPendingAuthenticationScene()
{
    if (m_pendingAuthSceneSize.isEmpty()) return;
    if (m_authOrientationPending && m_pendingAuthSceneEpoch != m_authOrientationEpoch) {
        m_pendingAuthScene.clear();
        m_pendingAuthSceneSize = QSize();
        m_pendingAuthSceneGeneration = 0;
        m_pendingAuthSceneEpoch = 0;
        return;
    }
    if (!m_authUiChannel ||
        m_worker.authenticationGeneration(m_authUiChannel) != m_pendingAuthSceneGeneration) {
        m_pendingAuthScene.clear();
        m_pendingAuthSceneSize = QSize();
        m_pendingAuthSceneGeneration = 0;
        return;
    }
    if (!m_authSurface || !m_authSceneComposition || m_authViewportPending) return;
    if (!m_authViewport.isEmpty() && m_authViewport != m_pendingAuthSceneSize) {
        m_pendingAuthScene.clear();
        m_pendingAuthSceneSize = QSize();
        m_pendingAuthSceneGeneration = 0;
        return;
    }
    m_authScene.swap(m_pendingAuthScene);
    m_pendingAuthScene.clear();
    m_authSceneSize = m_pendingAuthSceneSize;
    m_authFrameSurfaceEpoch = m_pendingAuthSceneEpoch;
    m_pendingAuthSceneEpoch = 0;
    m_pendingAuthSceneSize = QSize();
    m_pendingAuthSceneGeneration = 0;
    ++m_authFrameRevision;
    m_authFrame = QImage();
    m_authGpuFrameSize = QSize();
    m_authGpuState->clear();
    if (!QMetaObject::invokeMethod(m_authSurface, "requestGpuFrame", Qt::QueuedConnection))
        qWarning("Shared microG GPU surface could not be refreshed for native scene.");
    m_authSceneComposition->setFrame(m_authScene);
    m_authFrameCurrent = true;
    m_authAwaitingViewportFrame = false;
    if (m_authFramePath != GpuFramePath) {
        qInfo("Shared microG frame received: native scene");
        m_authFramePath = GpuFramePath;
    }
    if (m_authKeyboard && m_authSurface)
        m_authKeyboard->setSurface(m_authSurface, m_authSceneSize);
    emit authenticationFrameChanged();
}

void ManagerLifecycle::rejectPendingAuthenticationGpuFrame()
{
    m_pendingAuthGpuTimer.stop();
    if (!m_pendingAuthGpuFrame) return;
    const quint64 id = m_pendingAuthGpuFrame->id;
    m_pendingAuthGpuFrame.reset();
    const std::function<void(quint64, bool)> completion = m_pendingAuthGpuCompletion;
    m_pendingAuthGpuCompletion = {};
    completion(id, false);
}

void ManagerLifecycle::submitPendingAuthenticationGpuFrame()
{
    if (!m_pendingAuthGpuFrame) return;
    const AuroraDmaBufFrame &pending = *m_pendingAuthGpuFrame;
    if (m_authOrientationPending && pending.surfaceEpoch != m_authOrientationEpoch) {
        const quint64 id = pending.id;
        const std::function<void(quint64, bool)> completion = m_pendingAuthGpuCompletion;
        m_pendingAuthGpuTimer.stop();
        m_pendingAuthGpuFrame.reset();
        m_pendingAuthGpuCompletion = {};
        completion(id, true);
        return;
    }
    if (m_authUiChannel != pending.channel ||
        m_worker.authenticationGeneration(pending.channel) != pending.generation) {
        rejectPendingAuthenticationGpuFrame();
        return;
    }
    if (!m_authSurface || m_authViewportPending) return;
    if (!m_authViewport.isEmpty() && QSize(pending.width, pending.height) != m_authViewport) {
        rejectPendingAuthenticationGpuFrame();
        return;
    }
    const quint64 id = pending.id, channel = pending.channel, generation = pending.generation;
    const quint64 revision = ++m_authFrameRevision;
    m_authSubmittedGpuEpoch = pending.surfaceEpoch;
    const int width = pending.width, height = pending.height;
    std::unique_ptr<AuroraDmaBufFrame> frame = std::move(m_pendingAuthGpuFrame);
    const std::function<void(quint64, bool)> completion = m_pendingAuthGpuCompletion;
    m_pendingAuthGpuCompletion = {};
    m_pendingAuthGpuTimer.stop();
    QPointer<ManagerLifecycle> self(this);
    if (!m_authGpuState->submitDmaBuf(std::move(*frame), m_authSurface,
        [self, completion, channel, generation, revision, width, height](quint64 frameId, bool accepted) {
            if (accepted && (!self || !QMetaObject::invokeMethod(self, "authenticationGpuAccepted",
                Qt::QueuedConnection, Q_ARG(quint64, channel), Q_ARG(quint64, generation),
                Q_ARG(quint64, revision), Q_ARG(int, width), Q_ARG(int, height))))
                accepted = false;
            completion(frameId, accepted);
        }))
        completion(id, false);
}

void ManagerLifecycle::authenticationGpuAccepted(quint64 channel, quint64 generation, quint64 revision,
                                                 int width, int height)
{
    const QSize size(width, height);
    if (m_authUiChannel != channel || m_worker.authenticationGeneration(channel) != generation ||
        m_authFrameRevision != revision ||
        (m_authOrientationPending && m_authSubmittedGpuEpoch != m_authOrientationEpoch) ||
        m_authViewportPending || (!m_authViewport.isEmpty() && m_authViewport != size))
        return;
    m_authFrame = QImage();
    m_authScene.clear();
    m_authSceneSize = QSize();
    if (m_authSceneComposition) m_authSceneComposition->setFrame(PreviewSceneFrame());
    m_authGpuFrameSize = size;
    m_authFrameSurfaceEpoch = m_authSubmittedGpuEpoch;
    if (m_authFramePath != GpuFramePath) {
        qInfo("Shared microG frame received: gpu");
        m_authFramePath = GpuFramePath;
    }
    m_authFrameCurrent = true;
    m_authAwaitingViewportFrame = false;
    if (m_authKeyboard && m_authSurface) m_authKeyboard->setSurface(m_authSurface, size);
    emit authenticationFrameChanged();
}
#endif

void ManagerLifecycle::setAuthenticationKeyboard(PreviewKeyboard *keyboard)
{
    if (m_authKeyboard == keyboard) return;
    if (m_authKeyboard) {
        disconnect(m_authKeyboard, nullptr, this, nullptr);
        m_authKeyboard->stop();
    }
    m_authKeyboard = keyboard;
    if (!keyboard) return;
    keyboard->setRemote(true);
    keyboard->start();
    connect(keyboard, &PreviewKeyboard::textCommitted, this,
            [this](const QString &text) { sendAuthenticationText(text); });
    connect(keyboard, &PreviewKeyboard::textKey, this,
            [this](int key) { sendAuthenticationTextKey(key); });
    connect(keyboard, &PreviewKeyboard::keyboardClosed, this,
            [this]() { sendAuthenticationKeyboardClosed(); });
    connect(keyboard, &PreviewKeyboard::keyboardHeight, this,
            [this](int height) { sendAuthenticationKeyboardHeight(height); });
}

bool ManagerLifecycle::authenticationTouch(int phase, int x, int y)
{
    if (!m_authUiChannel || !m_authFrameCurrent || !m_worker.sendTouch(m_authUiChannel, phase, 0, x, y))
        return false;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    if (m_authSceneComposition && !m_authSceneSize.isEmpty())
        m_authSceneComposition->mirrorTouch(phase, QPointF(x, y), 0);
#endif
    return true;
}

void ManagerLifecycle::authenticationBack()
{
    if (!m_authUiChannel) return;
    if (m_authKeyboard && m_authKeyboard->back()) return;
    m_worker.sendBack(m_authUiChannel);
}

bool ManagerLifecycle::cancelAuthentication()
{
    if (!m_authUiChannel || m_microgSettingsUi) return false;
    if (m_worker.closeAuthenticationUi(m_authUiChannel)) return true;
    qWarning("Shared microG sign-in: could not send close request.");
    return false;
}

bool ManagerLifecycle::closeMicrogSettings()
{
    if (!m_authUiChannel || !m_microgSettingsUi) return false;
    if (m_worker.closeAuthenticationUi(m_authUiChannel)) return true;
    qWarning("Shared microG settings: could not send close request.");
    return false;
}

QString ManagerLifecycle::requestGoogleAccount()
{
    if (m_microgVaultPaused)
        return tr("The shared microG worker is paused.");
    if (m_authUiChannel || m_authRequestPending)
        return tr("Finish the current sign-in before adding another Google account.");
    if (!m_worker.isReady()) {
        if (!m_microgBackendConfigured && !m_microgPreparing)
            return tr("The shared microG worker is not configured.");
        m_authRequestPending = true;
        emit microgUiRequestPendingChanged();
        QTimer::singleShot(0, this, [this]() {
            ensureSharedMicrogReady([this](bool ready, const QString &reason) {
                m_authRequestPending = false;
                emit microgUiRequestPendingChanged();
                QString error = reason;
                if (ready && m_worker.requestGoogleAccount(&error)) return;
                qWarning().noquote() << "Could not request Google account sign-in:" << error;
                emit authenticationRequestFailed(tr("Could not open Google account sign-in: %1").arg(error));
            });
        });
        return QString();
    }
    QString error;
    if (!m_worker.requestGoogleAccount(&error)) {
        qWarning().noquote() << "Could not request Google account sign-in:" << error;
        return tr("Could not open Google account sign-in: %1").arg(error);
    }
    return QString();
}

QString ManagerLifecycle::requestMicrogSettings()
{
    if (m_microgVaultPaused)
        return tr("The shared microG worker is paused.");
    if (m_authUiChannel || m_authRequestPending)
        return tr("Finish the current Google services screen first.");
    if (!m_microgBackendConfigured && !m_microgPreparing)
        return tr("The shared microG worker is not configured.");
    m_authRequestPending = true;
    emit microgUiRequestPendingChanged();
    qInfo("Shared microG settings: waiting for the worker.");
    QTimer::singleShot(0, this, [this]() {
        ensureSharedMicrogReady([this](bool ready, const QString &reason) {
            auto completed = [this](bool success, const QString &error) {
                m_authRequestPending = false;
                emit microgUiRequestPendingChanged();
                if (success) {
                    qInfo("Shared microG settings: worker accepted the request.");
                    return;
                }
                m_microgSettingsUi = false;
                emit authenticationUiChanged();
                qWarning().noquote() << "Could not open microG settings:" << error;
                emit authenticationRequestFailed(tr("Could not open microG settings: %1").arg(error));
            };
            if (!ready) {
                completed(false, reason);
                return;
            }
            QString error;
            m_microgSettingsUi = true;
            if (!m_worker.requestSettingsAsync(completed, &error))
                completed(false, error);
        });
    });
    return QString();
}

void ManagerLifecycle::finishSharedMicrogWaiters(bool ready, const QString &error)
{
    const auto waiters = m_microgWaiters;
    m_microgWaiters.clear();
    for (const auto &waiter : waiters) waiter(ready, error);
}

void ManagerLifecycle::queueSharedMicrogWaiter(
    const SharedMicrogProviderObject::WorkerReadyCompletion &completion)
{
    const quint64 id = m_nextMicrogWaiter++;
    m_microgWaiters.insert(id, completion);
    QTimer::singleShot(12000, this, [this, id]() {
        const auto it = m_microgWaiters.find(id);
        if (it == m_microgWaiters.end()) return;
        const auto waiter = it.value();
        m_microgWaiters.erase(it);
        waiter(false, QStringLiteral("Timed out waiting for shared microG."));
    });
}

void ManagerLifecycle::ensureSharedMicrogReady(
    const SharedMicrogProviderObject::WorkerReadyCompletion &completion)
{
    if (m_microgVaultPaused) {
        completion(false, QStringLiteral("The shared microG worker is paused."));
        return;
    }
    if (!m_microgBackendConfigured) {
        if (m_microgPreparing) {
            queueSharedMicrogWaiter(completion);
            return;
        }
        completion(false, QStringLiteral("The shared microG worker is not configured."));
        return;
    }
    if (m_microgRestart.isActive() && m_microgRestart.remainingTime() > 0) {
        completion(false, QStringLiteral("The shared microG worker is waiting to retry."));
        return;
    }
    QString error;
    if (!(m_microgBackground ? m_worker.startRetainedAsync(&error) : m_worker.startAsync(&error))) {
        if (m_microgBackground) m_microgRestart.start(30000);
        completion(false, error);
        return;
    }
    m_microgRestart.stop();
    if (m_worker.isReady()) completion(true, QString());
    else queueSharedMicrogWaiter(completion);
}

void ManagerLifecycle::setAuthenticationSurface(QObject *surface, int pixelWidth, int pixelHeight)
{
    QQuickItem *item = qobject_cast<QQuickItem *>(surface);
    m_authSurface = item;
    for (auto it = m_authWebViews.begin(); it != m_authWebViews.end(); ++it) {
        if (it.value()) {
            it.value()->setParentItem(item);
            it.value()->setPosition(QPointF(0, 0));
            it.value()->setSize(item ? QSizeF(item->width(), item->height()) : QSizeF());
        }
    }
    if (m_authKeyboard)
        m_authKeyboard->setSurface(item, authenticationFrameSize().isEmpty()
                                   ? QSize(qMax(0, pixelWidth), qMax(0, pixelHeight))
                                   : authenticationFrameSize());
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    submitPendingAuthenticationGpuFrame();
    submitPendingAuthenticationScene();
#endif
}

bool ManagerLifecycle::nativeUiAction(int id, int action, int value)
{
    return m_authUiChannel && m_authWebViewIds.contains(id) &&
            action >= 1 && action <= 7 && value >= 0 && value <= 0xffff &&
            m_worker.sendWebViewAction(m_authUiChannel, id, action, value);
}

bool ManagerLifecycle::nativeUiTextAction(int id, const QString &payload)
{
    return m_authUiChannel && m_authWebViewIds.contains(id) &&
            m_worker.sendWebViewText(m_authUiChannel, id, payload);
}

void ManagerLifecycle::nativeUiClosed(int id)
{
    setNativeWebViewItem(id, nullptr);
    m_authWebViewIds.remove(id);
}

bool ManagerLifecycle::setNativeWebViewItem(int id, QObject *object)
{
    if (!m_authUiChannel || id <= 0 || (object && !m_authWebViewIds.contains(id))) return false;
    QQuickItem *browser = qobject_cast<QQuickItem *>(object);
    if (object && !browser) return false;
    if (browser && (!nativeWebViewGpuCheck() || !nativeWebViewGpuCheck()(browser))) {
        qWarning("Shared microG WebView: accelerated rendering unavailable");
        return false;
    }
    if (!browser) {
        QPointer<QQuickItem> previous = m_authWebViews.take(id);
        if (auto *input = m_authWebViewInputs.take(id).data()) {
            input->send({{QStringLiteral("operation"), QStringLiteral("blur")}});
            delete input;
        }
        if (previous) previous->setParentItem(nullptr);
        return true;
    }
    m_authWebViews.insert(id, browser);
    if (!m_authWebViewInputs.value(id)) {
        m_authWebViewInputs.insert(id, new NativeWebViewInput(browser, [this, id](const QJsonObject &state) {
            if (!nativeUiTextAction(id,
                    QString::fromUtf8(QJsonDocument(state).toJson(QJsonDocument::Compact))))
                qWarning("Shared microG WebView: editor state could not be delivered");
        }));
    }
    browser->setParentItem(m_authSurface);
    browser->setPosition(QPointF(0, 0));
    browser->setSize(m_authSurface ? QSizeF(m_authSurface->width(), m_authSurface->height())
                                   : QSizeF());
    browser->setZ(2); // Above SharedMicrogAuthSurface's GPU frame.
    return true;
}

QObject *ManagerLifecycle::nativeWebViewInputSourceFor(int id)
{
    QQuickItem *browser = m_authWebViews.value(id);
    QObject *source = browser && nativeWebViewInputSource()
            ? nativeWebViewInputSource()(browser) : nullptr;
    if (source) QQmlEngine::setObjectOwnership(source, QQmlEngine::CppOwnership);
    return source;
}

bool ManagerLifecycle::nativeWebViewInput(int id, const QVariantMap &command)
{
    NativeWebViewInput *input = m_authWebViewInputs.value(id).data();
    if (input && input->send(QJsonObject::fromVariantMap(command))) return true;
    qWarning("Shared microG WebView: input rejected for an inactive or changed editor");
    if (input) input->refresh();
    return false;
}

bool ManagerLifecycle::nativeWebViewTouch(int id, const QString &phase, int pointer,
                                          qreal x, qreal y)
{
    if (id <= 0 || pointer < 0 || pointer > 31 || !std::isfinite(double(x)) ||
        !std::isfinite(double(y)))
        return false;
    NativeWebViewTouchPhase nativePhase;
    if (phase == QStringLiteral("press")) nativePhase = NativeWebViewTouchPhase::Press;
    else if (phase == QStringLiteral("move")) nativePhase = NativeWebViewTouchPhase::Move;
    else if (phase == QStringLiteral("release")) nativePhase = NativeWebViewTouchPhase::Release;
    else if (phase == QStringLiteral("cancel")) nativePhase = NativeWebViewTouchPhase::Cancelled;
    else return false;
    QQuickItem *browser = m_authWebViews.value(id);
    NativeWebViewTouchSender sender = nativeWebViewTouchSender();
    return browser && sender && sender(browser, nativePhase, pointer, double(x), double(y));
}

bool ManagerLifecycle::nativeWebViewWheel(int id, qreal x, qreal y,
                                          qreal vertical, qreal horizontal)
{
    QQuickItem *browser = m_authWebViews.value(id);
    NativeWebViewWheelSender sender = nativeWebViewWheelSender();
    return browser && sender && browser->contains(QPointF(x, y)) &&
            std::isfinite(double(vertical)) && std::isfinite(double(horizontal)) &&
            qAbs(vertical) <= 100000 && qAbs(horizontal) <= 100000 &&
            sender(browser, x, y, vertical, horizontal);
}

void ManagerLifecycle::nativeWebViewInputState(int id, bool visible)
{
    if (m_authWebViewInputs.value(id)) m_authWebViewInputs.value(id)->setVisible(visible);
}

void ManagerLifecycle::nativeWebViewInputRefresh(int id)
{
    if (m_authWebViewInputs.value(id)) m_authWebViewInputs.value(id)->refresh();
}

bool ManagerLifecycle::nativeWebViewProfileRequest(int id, const QString &request)
{
    const QByteArray bytes = request.toUtf8();
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
    if (!m_authUiChannel || !m_authWebViewProfileRequests.contains(id) || bytes.size() > 128 * 1024 ||
        parseError.error != QJsonParseError::NoError || !document.isObject())
        return false;
    NativeWebViewProfileHandler handler = nativeWebViewProfileHandler();
    if (!handler) {
        qWarning("Shared microG WebView: profile operation unavailable");
        return false;
    }
    const quint64 channel = m_authUiChannel;
    const quint64 generation = m_worker.authenticationGeneration(channel);
    const quint64 serial = m_authWebViewProfileRequests.value(id);
    QPointer<ManagerLifecycle> self(this);
    handler(document.object(), [self, channel, generation, id, serial](const QJsonObject &result) {
        QByteArray payload = QJsonDocument(result).toJson(QJsonDocument::Compact);
        if (payload.size() > 128 * 1024) payload = "{\"ok\":false}";
        if (!self || !QMetaObject::invokeMethod(self.data(),
                "deliverAuthenticationWebViewProfileResult", Qt::QueuedConnection,
                Q_ARG(int, id), Q_ARG(quint64, channel), Q_ARG(quint64, generation),
                Q_ARG(quint64, serial),
                Q_ARG(QString, QString::fromUtf8(payload))))
            qWarning("Shared microG WebView: profile result could not be queued");
    });
    return true;
}

void ManagerLifecycle::deliverAuthenticationWebViewProfileResult(int id, quint64 channel,
                                                                  quint64 generation, quint64 requestSerial,
                                                                  const QString &reply)
{
    if (m_authUiChannel != channel || m_worker.authenticationGeneration(channel) != generation ||
        m_authWebViewProfileRequests.value(id) != requestSerial || !requestSerial)
        return;
    if (!nativeWebViewProfileResult(id, reply))
        qWarning("Shared microG WebView: profile result could not be delivered");
}

bool ManagerLifecycle::nativeWebViewProfileResult(int id, const QString &reply)
{
    if (!m_authUiChannel || !m_authWebViewProfileRequests.contains(id)) return false;
    m_authWebViewProfileRequests.remove(id);
    return m_worker.sendWebViewProfileResult(m_authUiChannel, id, reply);
}

QString ManagerLifecycle::nativeWebViewCall(int id, const QString &request)
{
    const QByteArray payload = request.toUtf8();
    const QJsonDocument call = QJsonDocument::fromJson(payload);
    if (!m_authUiChannel || !m_authWebViewIds.contains(id) ||
        payload.size() > 128 * 1024 || !call.isObject() ||
        call.object().value(QStringLiteral("sessionId")).toInt(-1) != id) {
        qWarning("Shared microG WebView: bridge request rejected");
        return QString();
    }
    return m_worker.webViewCall(m_authUiChannel, id, request);
}

void ManagerLifecycle::setAuthenticationViewport(const QSize &pixels, int density, int rotation)
{
    if (!m_authUiChannel || pixels.isEmpty()) return;
    const bool unchanged = m_authViewport == pixels && m_authDensity == density && m_authRotation == rotation;
    if (unchanged && (!m_authOrientationPending || m_authResizeEpoch == m_authOrientationEpoch)) {
        m_authViewportPending = false;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
        submitPendingAuthenticationGpuFrame();
        submitPendingAuthenticationScene();
#endif
        const QImage pending = m_pendingAuthFrame;
        const quint64 pendingEpoch = m_pendingAuthFrameEpoch;
        m_pendingAuthFrame = QImage();
        m_pendingAuthFrameEpoch = 0;
        if (!m_authAwaitingViewportFrame && !pending.isNull() && pending.size() == pixels) {
            acceptAuthenticationFrame(m_authUiChannel, pending, pendingEpoch);
            return;
        }
        m_authFrameCurrent = !m_authAwaitingViewportFrame && authenticationFrameSize() == pixels;
        return;
    }
    const bool reuseInitial = !m_authDensity && !m_pendingAuthFrame.isNull() &&
                              m_pendingAuthFrame.size() == pixels;
    if (m_authOrientationPending && !unchanged)
        m_authOrientationEpoch = m_authOrientationEpoch == 2147483647 ? 1 : m_authOrientationEpoch + 1;
    const bool mustWait = m_authOrientationPending || authenticationFrameSize().isEmpty() || authenticationFrameSize() != pixels ||
                          (m_authDensity && (m_authDensity != density || m_authRotation != rotation));
    if (mustWait) {
        m_authFrameCurrent = false;
        m_authAwaitingViewportFrame = true;
    }
    if (!m_worker.sendUiResize(m_authUiChannel, pixels.width(), pixels.height(), density, rotation,
                               m_authOrientationPending ? m_authOrientationEpoch : 0)) {
        m_authFrameCurrent = false;
        qWarning("Shared microG UI viewport update failed.");
        return;
    }
    m_authViewport = pixels;
    m_authDensity = density;
    m_authRotation = rotation;
    m_authResizeEpoch = m_authOrientationPending ? m_authOrientationEpoch : 0;
    m_authViewportPending = false;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    submitPendingAuthenticationGpuFrame();
    submitPendingAuthenticationScene();
#endif
    const QImage pending = m_pendingAuthFrame;
    const quint64 pendingEpoch = m_pendingAuthFrameEpoch;
    m_pendingAuthFrame = QImage();
    m_pendingAuthFrameEpoch = 0;
    if (reuseInitial) acceptAuthenticationFrame(m_authUiChannel, pending, pendingEpoch);
}

bool ManagerLifecycle::beginAuthenticationOrientationFrame()
{
    if (!m_authUiChannel) return false;
    m_authOrientationEpoch = m_authOrientationEpoch == 2147483647 ? 1 : m_authOrientationEpoch + 1;
    m_authOrientationPending = true;
    m_authFrameSurfaceEpoch = 0;
    m_authAwaitingViewportFrame = true;
    invalidateAuthenticationViewport();
    qInfo("Orientation transition: waiting for new frame");
    return true;
}

void ManagerLifecycle::finishAuthenticationOrientationFrame(quint64 epoch)
{
    if (!m_authOrientationPending || epoch != m_authOrientationEpoch ||
        m_authFrameSurfaceEpoch != epoch) return;
    m_authOrientationPending = false;
    qInfo("Orientation transition: new frame ready");
}

void ManagerLifecycle::invalidateAuthenticationViewport()
{
    if (!m_authUiChannel) return;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    ++m_authFrameRevision;
#endif
    m_authViewportPending = true;
    m_authFrameCurrent = false;
}

bool ManagerLifecycle::sendAuthenticationText(const QString &text)
{
    if (!m_authUiChannel) return false;
    return m_worker.sendText(m_authUiChannel, text.toUtf8());
}

bool ManagerLifecycle::sendAuthenticationTextKey(int key)
{
    return m_authUiChannel && m_worker.sendTextKey(m_authUiChannel, key);
}

void ManagerLifecycle::sendAuthenticationKeyboardClosed()
{
    if (m_authUiChannel) m_worker.sendKeyboardClosed(m_authUiChannel);
}

void ManagerLifecycle::sendAuthenticationKeyboardHeight(int height)
{
    if (m_authUiChannel) m_worker.sendKeyboardHeight(m_authUiChannel, height);
}

bool ManagerLifecycle::configureSharedMicrogWorker(const QString &program,
                                                   const QStringList &arguments,
                                                   const SharedMicrogProviderObject::PackageResolver &packageResolver,
                                                   QString *error)
{
    if (!packageResolver) {
        if (error) *error = QStringLiteral("A trusted shared microG package resolver is required.");
        return false;
    }
    if (!m_worker.configure(program, arguments, error)) return false;
    if (!m_provider.setPackageResolver(packageResolver, error)) return false;
    m_appsDirectory.clear();
    for (const QString &argument : arguments) {
        if (argument.startsWith(QStringLiteral("--apps-dir="))) {
            m_appsDirectory = argument.mid(QStringLiteral("--apps-dir=").size());
            break;
        }
    }
    const SharedMicrogProviderObject::ChannelHandler open =
        [this](const QString &, const QString &package, const QByteArray &appMetadata,
               int uid, int pid, quint64 channelId,
               const QDBusUnixFileDescriptor &server, QString *workerError) {
            if (!server.isValid()) {
                if (workerError) *workerError = QStringLiteral("Invalid shared microG stream.");
                return false;
            }
            if (!appMetadata.isEmpty() &&
                !publishClientAppMetadata(package, appMetadata, channelId, workerError))
                return false;
            if (m_worker.openChannel(package, uid, pid, channelId,
                                     server.fileDescriptor(), workerError))
                return true;
            releaseClientAppMetadata(channelId);
            return false;
        };
    const SharedMicrogProviderObject::ChannelReleaseHandler close =
        [this](const QString &, quint64 channelId) {
            m_worker.closeChannel(channelId);
            releaseClientAppMetadata(channelId);
        };
    if (!m_provider.setChannelHandlers(open, close, error)) return false;
    m_microgBackendConfigured = true;
    return true;
}

bool ManagerLifecycle::publishClientAppMetadata(const QString &package, const QByteArray &payload,
                                               quint64 channelId, QString *error)
{
    if (error) error->clear();
    static const QRegularExpression packagePattern(QStringLiteral(
        "\\A[A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z_][A-Za-z0-9_]*)+\\z"));
    if (m_appsDirectory.isEmpty() || !packagePattern.match(package).hasMatch() ||
        payload.isEmpty() || payload.size() > maxAppMetadataBytes || m_clientAppChannels.contains(channelId)) {
        if (error) *error = QStringLiteral("Invalid or oversized shared microG client metadata.");
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(payload, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) *error = QStringLiteral("The shared microG client metadata is malformed.");
        return false;
    }
    const QJsonObject metadata = document.object();
    auto safeField = [](QString value) {
        value.replace(QLatin1Char('\t'), QLatin1Char(' '));
        value.replace(QLatin1Char('\r'), QLatin1Char(' '));
        value.replace(QLatin1Char('\n'), QLatin1Char(' '));
        return value;
    };
    const QString activity = safeField(metadata.value(QStringLiteral("activity")).toString());
    const QString label = safeField(metadata.value(QStringLiteral("label")).toString());
    const QString version = safeField(metadata.value(QStringLiteral("versionName")).toString());
    const QString versionCode = metadata.value(QStringLiteral("versionCode")).toString();
    const QJsonValue activitiesValue = metadata.value(QStringLiteral("activities"));
    if (metadata.value(QStringLiteral("package")).toString() != package ||
        activity.size() > 200 || label.size() > 1024 || version.size() > 256 ||
        versionCode.size() > 32 || !QRegularExpression(QStringLiteral("\\A[0-9]+\\z"))
            .match(versionCode).hasMatch() || !activitiesValue.isObject()) {
        if (error) *error = QStringLiteral("The shared microG client metadata does not match the caller.");
        return false;
    }
    const QByteArray activities = QJsonDocument(activitiesValue.toObject()).toJson(QJsonDocument::Compact);
    if (activities.isEmpty() || activities.size() > maxAppMetadataBytes) {
        if (error) *error = QStringLiteral("The shared microG APK activities exceed the metadata limit.");
        return false;
    }
    const QJsonObject activityInfo = activitiesValue.toObject();
    const QJsonArray certificates = activityInfo.value(QStringLiteral("certificates")).toArray();
    if (activityInfo.value(QStringLiteral("package")).toString() != package ||
        certificates.isEmpty() || certificates.size() > 8) {
        if (error) *error = QStringLiteral("The shared microG APK description is invalid.");
        return false;
    }
    for (const QJsonValue &certificate : certificates) {
        const QString hex = certificate.toString();
        if (certificate.type() != QJsonValue::String || hex.isEmpty() || hex.size() > 32768 ||
            (hex.size() & 1) || !QRegularExpression(QStringLiteral("\\A[0-9A-Fa-f]+\\z"))
                .match(hex).hasMatch()) {
            if (error) *error = QStringLiteral("The shared microG APK certificate data is invalid.");
            return false;
        }
    }

    const QByteArray appsLine = (package + QLatin1Char('\t') + activity + QLatin1Char('\t') +
                                 label + QLatin1Char('\t') + version + QLatin1Char('\t') +
                                 versionCode + QLatin1Char('\n')).toUtf8();
    auto existing = m_clientAppMetadata.find(package);
    if (existing != m_clientAppMetadata.end()) {
        if (existing->payload != payload) {
            if (error) *error = QStringLiteral("A different APK version of this package is already connected to shared microG.");
            return false;
        }
        existing->channels.insert(channelId);
        m_clientAppChannels.insert(channelId, package);
        return true;
    }

    if (QFileInfo(m_appsDirectory).isSymLink() || !QDir().mkpath(m_appsDirectory)) {
        if (error) *error = QStringLiteral("The shared microG apps directory is unavailable.");
        return false;
    }
    ClientAppMetadata state;
    state.payload = payload;
    state.appsLine = appsLine;
    const QString appsPath = QDir(m_appsDirectory).filePath(QStringLiteral("apps.txt"));
    QByteArray appsText;
    if (!readBoundedFile(appsPath, maxAppsListBytes, &appsText, &state.hadAppsFile, error))
        return false;
    const QList<QByteArray> lines = appsText.split('\n');
    for (const QByteArray &line : lines) {
        if (line.left(line.indexOf('\t') < 0 ? line.size() : line.indexOf('\t')) == package.toUtf8())
            state.previousAppsLines.append(line + (line.isEmpty() ? QByteArray() : QByteArray("\n")));
    }
    QByteArray previousActivities;
    const QString packageDirectory = QDir(m_appsDirectory).filePath(package);
    const QString activitiesPath = QDir(packageDirectory).filePath(QStringLiteral("activities.json"));
    if (QFileInfo(packageDirectory).isSymLink() ||
        (QFileInfo(packageDirectory).exists() && !QFileInfo(packageDirectory).isDir()) ||
        !readBoundedFile(activitiesPath, maxAppMetadataBytes, &previousActivities,
                         &state.hadActivities, error)) {
        if (error && error->isEmpty())
            *error = QStringLiteral("The shared microG package metadata path is unsafe.");
        return false;
    }
    state.previousActivities = previousActivities;
    if (!QDir().mkpath(packageDirectory) ||
        !writeAtomicFile(activitiesPath, activities, error)) return false;

    state.channels.insert(channelId);
    m_clientAppMetadata.insert(package, state);
    m_clientAppChannels.insert(channelId, package);
    if (!writeClientAppsList(error)) {
        m_clientAppChannels.remove(channelId);
        m_clientAppMetadata.remove(package);
        if (state.hadActivities)
            writeAtomicFile(activitiesPath, state.previousActivities, nullptr);
        else if (QFileInfo::exists(activitiesPath) && !QFile::remove(activitiesPath))
            qWarning("Cannot remove rejected shared microG APK metadata: %s", qPrintable(activitiesPath));
        return false;
    }
    return true;
}

bool ManagerLifecycle::writeClientAppsList(QString *error)
{
    if (m_appsDirectory.isEmpty() || QFileInfo(m_appsDirectory).isSymLink()) {
        if (error) *error = QStringLiteral("The shared microG apps directory is unavailable.");
        return false;
    }
    const QString path = QDir(m_appsDirectory).filePath(QStringLiteral("apps.txt"));
    QByteArray current;
    bool exists = false;
    if (!readBoundedFile(path, maxAppsListBytes, &current, &exists, error)) return false;
    QByteArray updated;
    const QList<QByteArray> lines = current.split('\n');
    for (const QByteArray &line : lines) {
        if (line.isEmpty()) continue;
        const int tab = line.indexOf('\t');
        const QByteArray package = line.left(tab < 0 ? line.size() : tab);
        if (!m_clientAppMetadata.contains(QString::fromUtf8(package)))
            updated += line + '\n';
    }
    for (auto it = m_clientAppMetadata.constBegin(); it != m_clientAppMetadata.constEnd(); ++it)
        updated += it->appsLine;
    if (updated.size() > maxAppsListBytes) {
        if (error) *error = QStringLiteral("The shared microG apps list exceeds the metadata limit.");
        return false;
    }
    if (updated.isEmpty() && !exists) return true;
    return writeAtomicFile(path, updated, error);
}

void ManagerLifecycle::releaseClientAppMetadata(quint64 channelId)
{
    const auto channel = m_clientAppChannels.find(channelId);
    if (channel == m_clientAppChannels.end()) return;
    const QString package = channel.value();
    m_clientAppChannels.erase(channel);
    auto state = m_clientAppMetadata.find(package);
    if (state == m_clientAppMetadata.end()) return;
    state->channels.remove(channelId);
    if (!state->channels.isEmpty()) return;

    const ClientAppMetadata previous = state.value();
    const QString appsPath = QDir(m_appsDirectory).filePath(QStringLiteral("apps.txt"));
    QByteArray appsText;
    bool exists = false;
    QString error;
    if (readBoundedFile(appsPath, maxAppsListBytes, &appsText, &exists, &error)) {
        const QList<QByteArray> lines = appsText.split('\n');
        QByteArray restored;
        bool replacedInjectedLine = false;
        for (const QByteArray &line : lines) {
            if (line.isEmpty()) continue;
            if (line + '\n' == previous.appsLine) {
                if (!replacedInjectedLine) {
                    for (const QByteArray &oldLine : previous.previousAppsLines)
                        restored += oldLine;
                    replacedInjectedLine = true;
                }
            } else {
                restored += line + '\n';
            }
        }
        if (replacedInjectedLine && restored.isEmpty() && !previous.hadAppsFile) {
            if (QFileInfo::exists(appsPath) && !QFile::remove(appsPath))
                qWarning("Cannot remove temporary shared microG apps list: %s", qPrintable(appsPath));
        } else if ((!restored.isEmpty() || exists) && !writeAtomicFile(appsPath, restored, &error)) {
            qWarning("Cannot restore shared microG apps list: %s", qPrintable(error));
        }
    } else {
        qWarning("Cannot restore shared microG apps list: %s", qPrintable(error));
    }

    const QString activitiesPath = QDir(m_appsDirectory).filePath(
        package + QStringLiteral("/activities.json"));
    QByteArray activities;
    bool activitiesExist = false;
    if (!QFileInfo(QDir(m_appsDirectory).filePath(package)).isSymLink() &&
        readBoundedFile(activitiesPath, maxAppMetadataBytes, &activities,
                        &activitiesExist, &error) &&
        activitiesExist) {
        const QJsonObject metadata = QJsonDocument::fromJson(previous.payload).object();
        const QByteArray injected = QJsonDocument(metadata.value(QStringLiteral("activities")).toObject())
                                       .toJson(QJsonDocument::Compact);
        if (activities == injected) {
            if (previous.hadActivities) {
                if (!writeAtomicFile(activitiesPath, previous.previousActivities, &error))
                    qWarning("Cannot restore shared microG APK description: %s", qPrintable(error));
            } else if (!QFile::remove(activitiesPath)) {
                qWarning("Cannot remove temporary shared microG APK description: %s", qPrintable(activitiesPath));
            }
        }
    } else if (!error.isEmpty()) {
        qWarning("Cannot restore shared microG APK description: %s", qPrintable(error));
    }
    m_clientAppMetadata.erase(state);
}

void ManagerLifecycle::disableSharedMicrogWorker()
{
    m_microgBackground = false;
    m_microgBackendConfigured = false;
    finishSharedMicrogWaiters(false, QStringLiteral("The shared microG worker was disabled."));
    m_resumeMicrogAfterVault = false;
    m_microgRestart.stop();
    m_worker.releaseRetention();
    m_provider.revokeAllChannels();
    m_worker.stop();
    QString error;
    if (!m_provider.clearBackend(&error))
        qWarning("Cannot disable shared microG backend: %s", qPrintable(error));
}

void ManagerLifecycle::enableSharedMicrogBackground()
{
    if (m_microgVaultPaused) {
        m_resumeMicrogAfterVault = true;
        return;
    }
    m_microgBackground = true;
    m_microgRestart.start(0);
}

void ManagerLifecycle::setSharedMicrogPreparing(bool preparing, const QString &error)
{
    m_microgPreparing = preparing;
    m_provider.setWorkerPreparationPending(preparing);
    if (!preparing && !error.isEmpty())
        finishSharedMicrogWaiters(false, error);
}

bool ManagerLifecycle::pauseSharedMicrogForVaultPreview(QString *error)
{
    if (error) error->clear();
    if (m_microgVaultPaused) {
        if (error) *error = QStringLiteral("The shared microG vault is already in use.");
        return false;
    }
    if (!m_provider.setChannelRequestsEnabled(false, error)) return false;
    m_microgVaultPaused = true;
    m_resumeMicrogAfterVault = m_microgBackground;
    m_microgBackground = false;
    finishSharedMicrogWaiters(false, QStringLiteral("The shared microG worker is paused."));
    m_microgRestart.stop();
    m_worker.releaseRetention();
    m_worker.stop();
    return true;
}

void ManagerLifecycle::resumeSharedMicrogAfterVaultPreview()
{
    if (!m_microgVaultPaused) return;
    m_microgVaultPaused = false;
    QString error;
    if (!m_provider.setChannelRequestsEnabled(true, &error))
        qWarning("Cannot reopen shared microG channels: %s", qPrintable(error));
    const bool restart = m_resumeMicrogAfterVault;
    m_resumeMicrogAfterVault = false;
    if (restart) enableSharedMicrogBackground();
}

SharedMicrogProviderObject::PackageResolver ManagerLifecycle::registryPackageResolver(
    const QString &identityDirectory)
{
    return [identityDirectory](const QString &executable, const QString &identityKey, QString *error) {
        if (error) error->clear();
        if (identityKey.isEmpty()) {
            if (error) *error = QStringLiteral("Caller identity is incomplete.");
            return QString();
        }
        const QString appId = StandaloneDiagnosticRegistry::appIdFromExecutable(executable);
        if (appId.isEmpty()) {
            if (error) *error = QStringLiteral("Caller is not a registered standalone app.");
            return QString();
        }
        const QString package = StandaloneDiagnosticRegistry::lookup(identityDirectory, appId);
        if (package.isEmpty() && error)
            *error = QStringLiteral("No exported package mapping exists for this caller.");
        return package;
    };
}

bool ManagerLifecycle::showGui()
{
    if (!m_showGui || !m_showGui()) return false;
    m_background = false;
    m_idle.stop();
    return true;
}

void ManagerLifecycle::noteRequest()
{
    if (m_background && !m_keepAlive) m_idle.start();
}

void ManagerLifecycle::setKeepAlive(bool keepAlive)
{
    m_keepAlive = keepAlive;
    if (keepAlive) m_idle.stop();
    else if (m_background) m_idle.start();
}

bool ManagerLifecycle::start(bool background, QString *error)
{
    if (error) error->clear();
    if (!m_receiver.start(error)) return false;
    if (!m_receiver.ownsLegacyService()) {
        if (background) {
            if (error) *error = QStringLiteral("The manager D-Bus service is unavailable.");
            return false;
        }
        qWarning("Shared microG provider service is unavailable: manager D-Bus name not owned.");
        return true;
    }

    QString providerError;
    if (!m_provider.start(&providerError)) {
        if (background) {
            if (error) *error = providerError;
            return false;
        }
        qWarning("Shared microG provider service is unavailable: %s", qPrintable(providerError));
    }
    m_background = background;
    if (background && !m_keepAlive) m_idle.start();
    return true;
}

SharedMicrogAuthSurface::SharedMicrogAuthSurface(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    setAcceptedMouseButtons(Qt::LeftButton);
    setFlag(ItemHasContents, true);
    m_viewportTimer.setSingleShot(true);
    connect(&m_viewportTimer, &QTimer::timeout, this, &SharedMicrogAuthSurface::updateViewport);
    connect(this, &QQuickItem::windowChanged, this, [this](QQuickWindow *window) {
        disconnect(m_screenConnection);
        ++m_orientationWaitSerial;
        disconnect(m_orientationSyncConnection);
        disconnect(m_orientationSwapConnection);
        m_orientationSyncConnection = QMetaObject::Connection();
        m_orientationSwapConnection = QMetaObject::Connection();
        m_orientationCandidateEpoch = 0;
        if (window)
            m_screenConnection = connect(window, &QQuickWindow::screenChanged,
                                         this, [this](QScreen *) { scheduleViewport(); });
        scheduleViewport();
        updateOrientationFrame();
    });
}

void SharedMicrogAuthSurface::setHost(QObject *host)
{
    ManagerLifecycle *lifecycle = qobject_cast<ManagerLifecycle *>(host);
    if (m_host == lifecycle) return;
    if (m_host) disconnect(m_host, nullptr, this, nullptr);
    ++m_orientationWaitSerial;
    disconnect(m_orientationSyncConnection);
    disconnect(m_orientationSwapConnection);
    m_orientationSyncConnection = QMetaObject::Connection();
    m_orientationSwapConnection = QMetaObject::Connection();
    if (m_orientationFramePending) {
        m_orientationFramePending = false;
        emit orientationFramePendingChanged();
    }
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    delete m_gpuItem;
    m_gpuItem = nullptr;
#endif
    m_host = lifecycle;
    if (m_host) {
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
        m_gpuItem = new PreviewGpuItem(m_host->authenticationGpuState(), this);
        m_gpuItem->setSize(QSizeF(width(), height()));
        m_gpuItem->setZ(1);
#endif
        connect(m_host, &ManagerLifecycle::authenticationFrameChanged, this,
                [this]() { update(); updateOrientationFrame(); });
        connect(m_host, &ManagerLifecycle::authenticationUiChanged, this,
                [this]() {
                    if (m_orientationFramePending && !m_host->authenticationUiActive()) {
                        ++m_orientationWaitSerial;
                        disconnect(m_orientationSyncConnection);
                        disconnect(m_orientationSwapConnection);
                        m_orientationSyncConnection = QMetaObject::Connection();
                        m_orientationSwapConnection = QMetaObject::Connection();
                        m_orientationFramePending = false;
                        emit orientationFramePendingChanged();
                    }
                    update(); scheduleViewport();
                });
    }
    update();
    scheduleViewport();
    emit hostChanged();
}

void SharedMicrogAuthSurface::setPageOrientation(int orientation)
{
    if (m_pageOrientation == orientation) return;
    if (m_host && m_pageOrientation != Qt::PrimaryOrientation && orientation != Qt::PrimaryOrientation &&
        m_host->beginAuthenticationOrientationFrame()) {
        ++m_orientationWaitSerial;
        disconnect(m_orientationSyncConnection);
        disconnect(m_orientationSwapConnection);
        m_orientationSyncConnection = QMetaObject::Connection();
        m_orientationSwapConnection = QMetaObject::Connection();
        if (!m_orientationFramePending) {
            m_orientationFramePending = true;
            emit orientationFramePendingChanged();
        }
    }
    m_pageOrientation = orientation;
    scheduleViewport();
}

void SharedMicrogAuthSurface::updateOrientationFrame()
{
    if (!m_orientationFramePending || !m_host || !window()) return;
    const quint64 epoch = m_host->authenticationOrientationEpoch();
    if (!epoch || m_host->authenticationFrameSurfaceEpoch() != epoch) return;
    if (m_orientationSyncConnection && m_orientationCandidateEpoch == epoch) return;
    if (m_orientationSyncConnection) {
        ++m_orientationWaitSerial;
        disconnect(m_orientationSyncConnection);
        disconnect(m_orientationSwapConnection);
    }
    m_orientationCandidateEpoch = epoch;
    const quint64 serial = m_orientationWaitSerial;
    const auto synchronized = std::make_shared<std::atomic_bool>(false);
    m_orientationSyncConnection = connect(window(), &QQuickWindow::beforeSynchronizing, this,
        [this, serial, epoch, synchronized]() {
            synchronized->store(m_orientationFramePending && m_orientationWaitSerial == serial && m_host &&
                                m_host->authenticationOrientationEpoch() == epoch &&
                                m_host->authenticationFrameSurfaceEpoch() == epoch,
                                std::memory_order_release);
        }, Qt::DirectConnection);
    m_orientationSwapConnection = connect(window(), &QQuickWindow::frameSwapped, this,
        [this, serial, epoch, synchronized]() {
            if (synchronized->exchange(false, std::memory_order_acq_rel) &&
                !QMetaObject::invokeMethod(this, "orientationFrameSwapped", Qt::QueuedConnection,
                                           Q_ARG(qulonglong, serial), Q_ARG(qulonglong, epoch)))
                qWarning("Orientation transition: cannot report shared microG frame");
        }, Qt::DirectConnection);
    window()->update();
}

void SharedMicrogAuthSurface::orientationFrameSwapped(qulonglong serial, qulonglong epoch)
{
    if (!m_orientationFramePending || m_orientationWaitSerial != serial || !m_host ||
        m_host->authenticationOrientationEpoch() != epoch ||
        m_host->authenticationFrameSurfaceEpoch() != epoch) return;
    disconnect(m_orientationSyncConnection);
    disconnect(m_orientationSwapConnection);
    m_orientationSyncConnection = QMetaObject::Connection();
    m_orientationSwapConnection = QMetaObject::Connection();
    m_host->finishAuthenticationOrientationFrame(epoch);
    m_orientationFramePending = false;
    emit orientationFramePendingChanged();
}

void SharedMicrogAuthSurface::setKeyboardInset(qreal inset)
{
    if (!qIsFinite(inset) || inset < 0) {
        qWarning("Shared microG: invalid keyboard inset");
        return;
    }
    if (m_keyboardInset == inset) return;
    m_keyboardInset = inset;
    emit keyboardInsetChanged();
    scheduleViewport();
}

void SharedMicrogAuthSurface::geometryChanged(const QRectF &geometry, const QRectF &oldGeometry)
{
    QQuickPaintedItem::geometryChanged(geometry, oldGeometry);
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    if (m_gpuItem) m_gpuItem->setSize(geometry.size());
#endif
    if (geometry.size() != oldGeometry.size()) scheduleViewport();
}

#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
void SharedMicrogAuthSurface::requestGpuFrame()
{
    if (m_gpuItem) m_gpuItem->update();
}
#endif

void SharedMicrogAuthSurface::scheduleViewport()
{
    if (m_pressed && m_host) {
        m_host->authenticationTouch(2, m_lastGuestX, m_lastGuestY);
        m_pressed = false;
    }
    if (m_host && window() && width() > 0 && height() > 0)
        m_host->invalidateAuthenticationViewport();
    if (m_orientationFramePending) {
        ++m_orientationWaitSerial;
        disconnect(m_orientationSyncConnection);
        disconnect(m_orientationSwapConnection);
        m_orientationSyncConnection = QMetaObject::Connection();
        m_orientationSwapConnection = QMetaObject::Connection();
        m_orientationCandidateEpoch = 0;
    }
    m_viewportTimer.start(0);
}

void SharedMicrogAuthSurface::updateViewport()
{
    if (!m_host || !window() || width() <= 0 || height() <= 0) return;
    const PreviewViewport viewport = authenticationViewport(width(), height(), m_keyboardInset,
                                                           window()->devicePixelRatio());
    QScreen *screen = window()->screen();
    if (screen) {
        const Qt::ScreenOrientation native = previewNativeOrientation(
            screen->nativeOrientation(), QGuiApplication::platformName().startsWith(QLatin1String("wayland")));
        const int rotation = previewDisplayRotation(native, static_cast<Qt::ScreenOrientation>(m_pageOrientation));
        if (rotation >= 0) m_rotation = rotation;
    }
    m_host->setAuthenticationViewport(viewport.pixels, viewport.density, m_rotation);
    updateOrientationFrame();
}

void SharedMicrogAuthSurface::paint(QPainter *painter)
{
    if (m_host && m_host->authenticationSceneAvailable()) return;
    painter->fillRect(boundingRect(), Qt::black);
    if (!m_host) return;
    const QImage frame = m_host->authenticationFrame();
    if (frame.isNull()) return;
    painter->drawImage(imageTarget(frame.size()), frame);
}

QRectF SharedMicrogAuthSurface::imageTarget(const QSize &frame) const
{
    if (frame.isEmpty() || width() <= 0 || height() <= 0) return QRectF();
    const QSizeF scaled = QSizeF(frame).scaled(QSizeF(width(), height()), Qt::KeepAspectRatio);
    return QRectF((width() - scaled.width()) / 2, (height() - scaled.height()) / 2,
                  scaled.width(), scaled.height());
}

bool SharedMicrogAuthSurface::sendTouch(int phase, const QPointF &point)
{
    if (!m_host) return false;
    const QSize frame = m_host->authenticationFrameSize();
    if (frame.isEmpty()) return false;
    const QRectF target = imageTarget(frame);
    if (target.isEmpty() || (phase == 0 && !target.contains(point))) return false;
    const int x = qBound(0, qRound((point.x() - target.left()) * frame.width() / target.width()),
                         frame.width() - 1);
    const int y = qBound(0, qRound((point.y() - target.top()) * frame.height() / target.height()),
                         frame.height() - 1);
    if (!m_host->authenticationTouch(phase, x, y)) return false;
    m_lastGuestX = x;
    m_lastGuestY = y;
    return true;
}

void SharedMicrogAuthSurface::mousePressEvent(QMouseEvent *event)
{
    m_lastTouch = event->localPos();
    m_pressed = event->button() == Qt::LeftButton && sendTouch(0, m_lastTouch);
    event->setAccepted(m_pressed);
}

void SharedMicrogAuthSurface::mouseMoveEvent(QMouseEvent *event)
{
    m_lastTouch = event->localPos();
    event->setAccepted(m_pressed && sendTouch(1, m_lastTouch));
}

void SharedMicrogAuthSurface::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_pressed) sendTouch(2, event->localPos());
    m_pressed = false;
    event->accept();
}

void SharedMicrogAuthSurface::mouseUngrabEvent()
{
    if (m_pressed) sendTouch(2, m_lastTouch);
    m_pressed = false;
}

QStringList ManagerLifecycle::launchFileArguments(const QStringList &arguments)
{
    // Aurora debug launches can leave the desktop Exec field code unexpanded.
    if (arguments.size() == 1 && arguments.first() == QLatin1String("%u"))
        return QStringList();
    return arguments;
}

ManagerLifecycle::ForwardResult ManagerLifecycle::forwardToRunningManager(
    const QStringList &arguments, QString *error)
{
    if (error) error->clear();
    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()) {
        if (error) *error = QStringLiteral("Session D-Bus is unavailable.");
        return Unavailable;
    }
    const QDBusReply<bool> registered = bus.interface()->isServiceRegistered(QString::fromLatin1(ServiceName));
    if (!registered.isValid()) {
        if (error) *error = registered.error().message();
        return Unavailable;
    }
    if (!registered.value()) return NoOwner;
    QDBusMessage message = QDBusMessage::createMethodCall(
        QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QStringLiteral("activate"));
    message.setAutoStartService(false);
    message << arguments;
    const QDBusReply<bool> result = bus.call(message, QDBus::Block, 5000);
    if (!result.isValid()) {
        if (error) *error = result.error().name() + QStringLiteral(": ") + result.error().message();
        return Failed;
    }
    if (!result.value()) {
        if (error) *error = QStringLiteral("The running manager could not open its window.");
        return Failed;
    }
    return Delivered;
}
