#include "preview.h"
#include "back_preview_size.h"
#include "cef_cookie_store.h"
#include "native_webview_gpu.h"
#include "native_webview_input.h"
#include "native_scene_timings.h"
#include "google_services_runtime.h"
#include "shared_microg_apk_metadata.h"
#include "../core/src/drivers/mg_java.h"
#include "../core/src/drivers/mg_java_gfx.h"
#include "../core/src/drivers/mg_java_gl.h"
#include "../core/src/run/mg_run.h"
#include "../core/src/drivers/mg_java_shortcuts.h"
#include "../core/src/ndk/mg_media.h"

#include <QCoreApplication>
#include <auroraapp.h>
#include <QAtomicInt>
#include <QBuffer>
#include <QDateTime>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFocusEvent>
#include <QHoverEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QMutexLocker>
#include <QOffscreenSurface>
#include <QOpenGLFunctions>
#include <QPainter>
#include <QQuickWindow>
#include <QQuickItemGrabResult>
#include <QSGNode>
#include <QRegularExpression>
#include <QQmlEngine>
#include <QScreen>
#include <QGuiApplication>
#include <QMetaObject>
#include <QMetaMethod>
#include <QStandardPaths>
#include <QThread>
#include "preview_orientation.h"
#include <QTimer>
#include <QTouchEvent>
#include <QUrl>
#include <QWheelEvent>

#include <cstdlib>
#include <cmath>
#include <atomic>
#include <thread>
#include <unistd.h>

#include "preview_text.h"
#include "preview_theme_icon.h"
#include "preview_frame.h"
#include "preview_frame_export.h"
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
#include "preview_scene_surfaces.h"
#endif
#include "preview_keyboard.h"
#include "native_text_input.h"
#include <QJsonDocument>
#include <QJsonObject>
#include "audio_output.h"
#include "microphone_host.h"
#include "audio_mp3_codec.h"
#include "codec_audio.h"
#include "media_mp3_host.h"
#include "camera_host.h"
#include "bluetooth_host.h"
#include "nfc_host.h"
#include "wifi_host.h"
#include "sensor_host.h"
#include "location_host.h"
#include "picker_host.h"
#include "shared_folders.h"
#include "install_request_host.h"
#include "preview_viewport.h"
#include "preview_wheel.h"
#include "runtime_settings.h"
#include "log_channel.h"
#include "error_log.h"
#include "../core/include/megler.h"

static bool MEGLER_CB diagnosticCaptureEnabled()
{
    return ErrorLog::detailedCaptureEnabled();
}

#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
#include "../core/src/ndk/mg_egl.h"
#include "preview_gpu.h"
#endif
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
#include "preview_gpu_canvas.h"
#include "preview_scene_composition.h"
#endif
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
#include "embedded_gpu_transport.h"
#endif

namespace {
constexpr long long MediaPause = 2, MediaPlay = 4, MediaPrevious = 16, MediaNext = 32, MediaPlayPause = 512;
constexpr int MediaStopped = 1, MediaPaused = 2, MediaPlaying = 3;

int androidPointerMeta(Qt::KeyboardModifiers modifiers)
{
    return (modifiers.testFlag(Qt::ShiftModifier) ? MEGLER_META_SHIFT : 0) |
           (modifiers.testFlag(Qt::AltModifier) ? MEGLER_META_ALT : 0) |
           (modifiers.testFlag(Qt::ControlModifier) ? MEGLER_META_CTRL : 0) |
           (modifiers.testFlag(Qt::MetaModifier) ? MEGLER_META_META : 0);
}

struct CoverMediaBridge {
    QMutex mutex;
    PreviewPlayer *player = nullptr;
    int state = 0;
    long long actions = 0;
    QString title;
    QString artist;
    QImage art;
    bool metadataChanged = false;
    bool pending = false;
};

CoverMediaBridge &coverMediaBridge()
{
    // The core retains run callbacks until process exit, including after the player is destroyed.
    static CoverMediaBridge *bridge = new CoverMediaBridge;
    return *bridge;
}

int coverToggleKey(int state, long long actions)
{
    if (state == MediaPlaying)
        return (actions & MediaPause) ? 127 : (actions & MediaPlayPause) ? 85 : 0;
    if (state == MediaPaused || state == MediaStopped)
        return (actions & MediaPlay) ? 126 : (actions & MediaPlayPause) ? 85 : 0;
    return 0;
}

QString coverShortcutIconForLabel(const QString &label)
{
    struct IconMapping { const char *english; const char *russian; const char *icon; };
    static const IconMapping mappings[] = {
        {"search", u8"поиск", "search"},
        {"camera", u8"камера", "camera"},
        {"new message", u8"новое сообщение", "compose"},
        {"messages", u8"сообщения", "message"},
        {"settings", u8"настройки", "main-settings"},
        {"favorites", u8"избранное", "favorite"},
        {"contacts", u8"контакты", "people"},
        {"new tab", u8"новая вкладка", "new-tab"},
        {"refresh", u8"обновить", "refresh"}
    };
    const QString normalized = label.simplified().toCaseFolded();
    for (const IconMapping &mapping : mappings) {
        if (normalized == QString::fromLatin1(mapping.english) ||
            normalized == QString::fromUtf8(mapping.russian))
            return QStringLiteral("image://theme/icon-cover-") + QString::fromLatin1(mapping.icon);
    }
    return QString();
}

struct StartupChannelGuard {
    bool &starting;
    const bool &running;
    std::unique_ptr<SharedMicrogClientChannel> &channel;
    ~StartupChannelGuard()
    {
        starting = false;
        if (!running) {
            megler_set_camera_storage_alias(nullptr, false);
            mg_java_close_shared_microg_client();
            channel.reset();
        }
    }
};
void MEGLER_CB coreLog(int level, const char *line, void *user)
{
    const int fd = *static_cast<const int *>(user);
    if (fd >= 0) LogChannel::sendLine(level, line, user);
    ErrorLog::sendCoreLine(level, line);
}
}

class PreviewBackRequest : public QThread
{
public:
    explicit PreviewBackRequest(QObject *parent) : QThread(parent) {}
    int result = MEGLER_BACK_TAKEN;

protected:
    void run() override { result = megler_back(400, 1500); }
};

PreviewPlayer::PreviewPlayer(const QString &root, const QString &data, const QString &apk, QObject *parent)
    : QObject(parent), m_data(data), m_renderCap(RuntimeSettings::renderCap()),
      m_localeUtf8(RuntimeSettings::locale().toUtf8()), m_theme(RuntimeSettings::theme()),
      m_location(RuntimeSettings::location()), m_auroraElements(RuntimeSettings::nativeUi()), m_rootUtf8(root.toUtf8()),
      m_apkUtf8(apk.toUtf8()),
      m_splitsUtf8(QFile::encodeName(QFileInfo(apk).dir().filePath(QStringLiteral("splits")))),
      m_status(tr("Starting Android app..."))
{
    connect(this, &PreviewPlayer::nativeUiHostLost, this, [this]() {
        if (m_nativeTextInput && m_nativeTextInput->pending())
            qWarning("ACL native-ime: host lost with pending input");
        m_nativeTextInput.reset();
    });
    QString frameExportCleanupError;
    if (!PreviewFrameExport::cleanupExpiredPairs(
            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
            QDateTime::currentDateTimeUtc(), &frameExportCleanupError))
        qWarning().noquote() << "Could not remove expired diagnostic frame exports:"
                             << frameExportCleanupError;
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    m_gpuState = std::make_shared<PreviewGpuState>();
#endif
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    if (!m_gpuCanvas.setMetricsEnabled([]() { return ErrorLog::detailedCaptureEnabled(); }))
        qWarning("Could not configure GPU diagnostics.");
    m_gpuCanvas.setNativeTypedSceneFrameCallback([this](const PreviewSceneFrame &commands, int width, int height) {
        return queueNativeTypedSceneFrame(commands, width, height);
    });
#endif
    updateFrameCaptureEnabled();
    m_nativeUiActionTimer = new QTimer(this);
    m_nativeUiActionTimer->setInterval(25);
    connect(m_nativeUiActionTimer, &QTimer::timeout, this, &PreviewPlayer::drainNativeUiActions);
    QTimer *captureLogStateTimer = new QTimer(this);
    connect(captureLogStateTimer, &QTimer::timeout, this, &PreviewPlayer::updateFrameCaptureEnabled);
    captureLogStateTimer->start(500);
}

PreviewPlayer::~PreviewPlayer()
{
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    m_gpuCanvas.setNativeTypedSceneFrameCallback(PreviewGpuCanvasHost::NativeTypedSceneFrame());
#endif
    if (m_backRequest) m_backRequest->wait();
    cancelCoverShortcut();
    CoverMediaBridge &bridge = coverMediaBridge();
    {
        QMutexLocker lock(&bridge.mutex);
        if (bridge.player == this) bridge.player = nullptr;
    }
    if (m_activityFrameRegistered)
        megler_set_activity_frame_observer(this, nullptr);
    if (m_nativeUiHostRegistered)
        megler_set_ui_host(this, nullptr);
}

QString PreviewPlayer::coverAppName() const
{
    return m_coverAppName.isEmpty() ? tr("Android app") : m_coverAppName;
}

QString PreviewPlayer::coverAppIcon() const
{
    if (m_closeOnBackGesture || m_cpuPresentationOnly) return QString();
    const QString id = QString::fromLocal8Bit(qgetenv("AURORA_APP_ID"));
    static const QRegularExpression validId(QStringLiteral("^ru\\.androidcompatibilitylayer\\.[A-Za-z0-9_.]+$"));
    if (!validId.match(id).hasMatch()) return QString();
    const QString path = QStringLiteral("/usr/share/icons/hicolor/128x128/apps/") + id + QStringLiteral(".png");
    return QFileInfo(path).isFile() ? QUrl::fromLocalFile(path).toString() : QString();
}

bool PreviewPlayer::mediaCanToggle() const
{
    return !m_closing && m_running && coverToggleKey(m_mediaState, m_mediaActions);
}

bool PreviewPlayer::mediaCanNext() const
{
    return !m_closing && m_running && m_mediaState != 0 && (m_mediaActions & MediaNext);
}

bool PreviewPlayer::mediaCanPrevious() const
{
    return !m_closing && m_running && m_mediaState != 0 && (m_mediaActions & MediaPrevious);
}

QVariantList PreviewPlayer::coverNotifications() const
{
    return !m_closing && m_running && m_notificationHost
        ? m_notificationHost->coverNotifications() : QVariantList();
}

bool PreviewPlayer::hasActiveNotifications() const
{
    return m_notificationHost && m_notificationHost->hasActiveTransfers();
}

bool PreviewPlayer::hasRecentTransfer() const
{
    return m_notificationHost && m_notificationHost->hasRecentTransfer();
}

QVariantList PreviewPlayer::activeTransfers() const
{
    return m_notificationHost ? m_notificationHost->activeTransfers() : QVariantList();
}

QStringList PreviewPlayer::coverShortcuts() const
{
    return !m_closing && m_running && m_shortcutIndex < 0 &&
           m_shortcutWindowAvailable ? m_coverShortcuts : QStringList();
}

QString PreviewPlayer::coverShortcutIcon(int index) const
{
    if (index < 0 || index >= m_coverShortcuts.size()) return QString();
    return coverShortcutIconForLabel(m_coverShortcuts.at(index));
}

void PreviewPlayer::reportCoverShortcutCount(int count)
{
    if (count < 0 || count > MG_SHORTCUT_LIMIT) {
        qWarning("Cover shortcut: invalid displayed count");
        return;
    }
    if (count == m_reportedCoverShortcutCount) return;
    m_reportedCoverShortcutCount = count;
    qInfo("SHORTCUTS cover-available=%d", count);
}

void PreviewPlayer::updateCoverShortcuts()
{
    mg_shortcut_snapshot snapshot = {};
    const bool running = m_running && !m_closing && megler_running();
    const bool available = running && mg_java_shortcuts_snapshot(&snapshot);
    QStringList labels;
    if (available && snapshot.count >= 0 && snapshot.count <= MG_SHORTCUT_LIMIT) {
        for (int i = 0; i < snapshot.count; ++i)
            labels.append(QString::fromUtf8(snapshot.labels[i]).simplified());
    } else {
        snapshot.generation = 0;
        if (available) qWarning("Cover shortcut: invalid snapshot");
    }
    const bool windowAvailable = m_surface && m_surface->window();
    if (labels != m_coverShortcuts || snapshot.generation != m_shortcutsGeneration ||
        windowAvailable != m_shortcutWindowAvailable) {
        m_coverShortcuts = labels;
        m_shortcutsGeneration = snapshot.generation;
        m_shortcutWindowAvailable = windowAvailable;
        emit coverShortcutsChanged();
    }
    advanceCoverShortcut();
}

void PreviewPlayer::activateCoverShortcut(int index)
{
    if (!m_running || m_closing || !megler_running() ||
        m_shortcutIndex >= 0 || index < 0 || index >= m_coverShortcuts.size()) return;
    mg_shortcut_snapshot snapshot = {};
    if (!mg_java_shortcuts_snapshot(&snapshot) || snapshot.generation != m_shortcutsGeneration ||
        index >= snapshot.count) {
        updateCoverShortcuts();
        return;
    }
    QQuickWindow *window = m_surface ? m_surface->window() : nullptr;
    if (!window) {
        qWarning("Cover shortcut: application window unavailable");
        return;
    }
    m_shortcutIndex = index;
    m_shortcutGeneration = snapshot.generation;
    m_shortcutWindow = window;
    m_shortcutWait.start();
    m_shortcutWindowConnection = connect(window, &QWindow::activeChanged,
                                          this, &PreviewPlayer::advanceCoverShortcut);
    emit coverShortcutsChanged();
    window->showFullScreen();
    window->raise();
    window->requestActivate();
    advanceCoverShortcut();
}

void PreviewPlayer::advanceCoverShortcut()
{
    if (m_shortcutIndex < 0) return;
    mg_shortcut_snapshot snapshot = {};
    if (!m_running || m_closing || !megler_running() || !m_shortcutWindow ||
        !mg_java_shortcuts_snapshot(&snapshot) || snapshot.generation != m_shortcutGeneration ||
        m_shortcutIndex >= snapshot.count) {
        cancelCoverShortcut();
        return;
    }
    if (!m_shortcutToken) {
        if (!m_shortcutWindow->isActive()) {
            if (m_shortcutWait.elapsed() >= 5000) {
                qWarning("Cover shortcut: application activation timed out");
                cancelCoverShortcut();
            }
            return;
        }
        resumeFromBackground();
        m_shortcutToken = mg_java_shortcuts_request(m_shortcutGeneration, m_shortcutIndex);
        if (!m_shortcutToken) {
            qWarning("Cover shortcut: request rejected");
            cancelCoverShortcut();
        }
        return;
    }
    if (!m_shortcutWindow->isActive()) {
        cancelCoverShortcut();
        return;
    }
    const int status = mg_java_shortcuts_status(m_shortcutToken);
    if (status == MG_SHORTCUT_PENDING) return;
    if (status == MG_SHORTCUT_DISPATCHED)
        qInfo("SHORTCUTS launch dispatched");
    else
        qWarning("Cover shortcut: request not dispatched (status %d)", status);
    m_shortcutToken = 0;
    cancelCoverShortcut();
}

void PreviewPlayer::cancelCoverShortcut()
{
    if (m_shortcutIndex < 0) return;
    if (m_shortcutToken && !mg_java_shortcuts_cancel(m_shortcutToken))
        qWarning("Cover shortcut: request could not be cancelled");
    m_shortcutToken = 0;
    m_shortcutIndex = -1;
    m_shortcutGeneration = 0;
    m_shortcutWindow.clear();
    disconnect(m_shortcutWindowConnection);
    m_shortcutWindowConnection = QMetaObject::Connection();
    emit coverShortcutsChanged();
}

void MEGLER_CB PreviewPlayer::mediaStateReceived(void *user, int state, long long actions)
{
    CoverMediaBridge *bridge = static_cast<CoverMediaBridge *>(user);
    QMutexLocker lock(&bridge->mutex);
    if (!bridge->player) return;
    bridge->state = state;
    bridge->actions = state ? actions : 0;
    if (!bridge->pending) {
        bridge->pending = QMetaObject::invokeMethod(bridge->player, "publishMedia", Qt::QueuedConnection);
        if (!bridge->pending) qWarning("Cover media: cannot dispatch state update");
    }
}

void MEGLER_CB PreviewPlayer::mediaMetadataReceived(void *user, const char *title, const char *artist,
                                                    const char *, const uint32_t *art, int width, int height)
{
    CoverMediaBridge *bridge = static_cast<CoverMediaBridge *>(user);
    QMutexLocker lock(&bridge->mutex);
    if (!bridge->player) return;
    bridge->title = QString::fromUtf8(title ? title : "");
    bridge->artist = QString::fromUtf8(artist ? artist : "");
    bridge->art = art && width > 0 && height > 0 && width <= 256 && height <= 256
        ? QImage(reinterpret_cast<const uchar *>(art), width, height, QImage::Format_ARGB32).copy()
        : QImage();
    bridge->metadataChanged = true;
    if (!bridge->pending) {
        bridge->pending = QMetaObject::invokeMethod(bridge->player, "publishMedia", Qt::QueuedConnection);
        if (!bridge->pending) qWarning("Cover media: cannot dispatch metadata update");
    }
}

void PreviewPlayer::publishMedia()
{
    CoverMediaBridge &bridge = coverMediaBridge();
    QImage art;
    bool metadataChanged;
    {
        QMutexLocker lock(&bridge.mutex);
        if (bridge.player != this) return;
        bridge.pending = false;
        metadataChanged = bridge.metadataChanged;
        bridge.metadataChanged = false;
        m_mediaState = bridge.state;
        m_mediaActions = bridge.actions;
        if (metadataChanged) {
            m_mediaTitle = bridge.title;
            m_mediaArtist = bridge.artist;
            art = bridge.art;
        }
    }
    if (metadataChanged) {
        m_mediaArt.clear();
        if (!art.isNull()) {
            QByteArray png;
            QBuffer buffer(&png);
            if (buffer.open(QIODevice::WriteOnly) && art.save(&buffer, "PNG"))
                m_mediaArt = QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.toBase64());
            else
                qWarning("Cover media: artwork encoding failed");
        }
    }
    emit mediaChanged();
}

void PreviewPlayer::mediaToggle()
{
    int key = 0;
    {
        CoverMediaBridge &bridge = coverMediaBridge();
        QMutexLocker lock(&bridge.mutex);
        if (bridge.player == this && !m_closing && m_running && megler_running())
            key = coverToggleKey(bridge.state, bridge.actions);
    }
    if (!key) return;
    megler_key(key, true);
    megler_key(key, false);
}

void PreviewPlayer::mediaNext()
{
    bool available = false;
    {
        CoverMediaBridge &bridge = coverMediaBridge();
        QMutexLocker lock(&bridge.mutex);
        available = bridge.player == this && !m_closing && m_running && megler_running() &&
                    bridge.state != 0 && (bridge.actions & MediaNext);
    }
    if (!available) return;
    megler_key(87, true);
    megler_key(87, false);
}

void PreviewPlayer::mediaPrevious()
{
    bool available = false;
    {
        CoverMediaBridge &bridge = coverMediaBridge();
        QMutexLocker lock(&bridge.mutex);
        available = bridge.player == this && !m_closing && m_running && megler_running() &&
                    bridge.state != 0 && (bridge.actions & MediaPrevious);
    }
    if (!available) return;
    megler_key(88, true);
    megler_key(88, false);
}

void PreviewPlayer::enableStoreWorkerTeardownTrace()
{
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    m_gpuCanvas.enableStoreWorkerTeardownTrace();
#endif
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    m_gpuState->enableStoreWorkerTeardownTrace();
#endif
}

void PreviewPlayer::setStandaloneSettings(const QString &locale, const QString &theme, const QString &location)
{
    m_localeUtf8 = RuntimeSettings::localeForSelection(locale).toUtf8();
    m_theme = theme;
    m_location = location;
}

void PreviewPlayer::setSystemTheme(bool dark, const QColor &accent)
{
    m_systemDark = dark;
    m_systemAccent = accent;
}

QImage PreviewPlayer::frame() const
{
    QMutexLocker lock(&m_frameMutex);
    return m_frame;
}

QImage PreviewPlayer::backPreview() const
{
    QMutexLocker lock(&m_frameMutex);
    return m_backPreview;
}

QSize PreviewPlayer::backPreviewSourceSize() const
{
    QMutexLocker lock(&m_frameMutex);
    return m_backPreviewSourceSize;
}

bool PreviewPlayer::hasActivityFrameFor(int generation, bool gpu) const
{
    QMutexLocker lock(&m_frameMutex);
    if (!generation || m_presentedActivityGeneration != generation || m_externalFramesPending)
        return false;
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    if (m_backPreviewSource == SceneBackPreviewSource)
        return !m_sceneBackSize.isEmpty() && m_sceneBackSize == m_backPreviewViewport &&
               qint64(m_sceneBackSize.width()) * m_sceneBackSize.height() <= 8 * 1024 * 1024;
#endif
    return m_backPreviewSource == (gpu ? GpuBackPreviewSource : CpuBackPreviewSource) &&
           !m_frame.isNull() && m_frame.size() == m_backPreviewViewport &&
           qint64(m_frame.width()) * m_frame.height() <= 8 * 1024 * 1024;
}

bool PreviewPlayer::hasBackPreview() const
{
    QMutexLocker lock(&m_frameMutex);
    return !m_backPreview.isNull();
}

bool PreviewPlayer::hasCurrentBackFrame() const
{
    QMutexLocker lock(&m_frameMutex);
    if (m_awaitingGestureFrame)
        return !m_gestureCurrentBackFrame.isNull();
    if (m_backPreviewSource == GpuBackPreviewSource || m_backPreviewSource == SceneBackPreviewSource)
        return !m_currentBackFrame.isNull();
    return m_backPreviewSource == CpuBackPreviewSource && m_presentedActivityGeneration &&
           !m_frame.isNull() && m_frame.size() == m_backPreviewViewport &&
           qint64(m_frame.width()) * m_frame.height() <= 8 * 1024 * 1024;
}

int PreviewPlayer::backNavigationRootState() const
{
    QMutexLocker lock(&m_frameMutex);
    return m_backNavigationRootState;
}

void PreviewPlayer::setBackNavigationRootState(int state)
{
    if (state < MEGLER_BACK_ROOT_UNKNOWN || state > MEGLER_BACK_ROOT_YES) {
        qWarning("Ignoring invalid Back navigation root state.");
        return;
    }
    {
        QMutexLocker lock(&m_frameMutex);
        if (m_backNavigationRootState == state) return;
        m_backNavigationRootState = state;
    }
    emit backNavigationRootChanged();
}

QImage PreviewPlayer::currentBackFrame() const
{
    QImage frame;
    {
        QMutexLocker lock(&m_frameMutex);
        if (m_awaitingGestureFrame)
            return m_gestureCurrentBackFrame;
        if (m_backPreviewSource == GpuBackPreviewSource || m_backPreviewSource == SceneBackPreviewSource)
            return m_currentBackFrame;
        if (m_backPreviewSource != CpuBackPreviewSource || !m_presentedActivityGeneration ||
            m_frame.isNull() || m_frame.size() != m_backPreviewViewport ||
            qint64(m_frame.width()) * m_frame.height() > 8 * 1024 * 1024)
            return QImage();
        frame = m_frame;
    }
    return frame.scaled(backPreviewSize(frame.size()), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

void PreviewPlayer::reportCurrentBackFrame()
{
    if (m_currentBackFrameReported.testAndSetOrdered(0, 1)) {
        QMutexLocker lock(&m_frameMutex);
        qInfo("%s", m_backPreviewSource == SceneBackPreviewSource
              ? "Back preview: current native scene"
              : m_backPreviewSource == GpuBackPreviewSource
              ? "Back preview: current GPU frame" : "Back preview: current CPU frame");
    }
}

void PreviewPlayer::publishBackPreview()
{
    emit backPreviewChanged();
}

void PreviewPlayer::invalidateBackPreview()
{
    quint64 request;
    {
        QMutexLocker lock(&m_frameMutex);
        m_backPreview = QImage();
        m_backPreviewSourceSize = QSize();
        m_backHistory.clear();
        m_backHistorySourceSizes.clear();
        m_backHistoryRequestIds.clear();
        m_backHistoryDiscarded = 0;
        m_currentBackFrame = QImage();
        m_gestureCurrentBackFrame = QImage();
        ++m_externalFrameRevision;
        m_presentedActivityGeneration = 0;
        m_backPreviewSource = NoBackPreviewSource;
        m_backPreviewIsCanvas = false;
        m_backCaptureCompleted = m_backCaptureRequest;
        request = m_backCaptureRequest;
        m_backCaptureWait.wakeAll();
    }
    QMetaObject::invokeMethod(this, "cancelBackPreviewCapture", Qt::QueuedConnection,
                              Q_ARG(qulonglong, request));
    QMetaObject::invokeMethod(this, "publishBackPreview", Qt::QueuedConnection);
}

void PreviewPlayer::beginExternalFrame()
{
    QMutexLocker lock(&m_frameMutex);
    const bool hadCurrentFrame = m_backPreviewSource != NoBackPreviewSource;
    ++m_externalFrameRevision;
    ++m_externalFramesPending;
    m_currentBackFrame = QImage();
    m_presentedActivityGeneration = 0;
    m_backPreviewSource = NoBackPreviewSource;
    m_backPreviewIsCanvas = false;
    if (hadCurrentFrame)
        QMetaObject::invokeMethod(this, "publishBackPreview", Qt::QueuedConnection);
}

void PreviewPlayer::endExternalFrame()
{
    QMutexLocker lock(&m_frameMutex);
    ++m_externalFrameRevision;
    --m_externalFramesPending;
    m_presentedActivityGeneration = 0;
    m_backPreviewSource = NoBackPreviewSource;
    m_backPreviewIsCanvas = false;
}

void MEGLER_CB PreviewPlayer::activityFrame(void *user, int generation, int transition)
{
    static_cast<PreviewPlayer *>(user)->activityFrameChanged(generation, transition);
}

void PreviewPlayer::activityFrameChanged(int generation, int transition)
{
    QMutexLocker lock(&m_frameMutex);
    if (generation == m_activityFrameGeneration) return;
    const bool forward = transition == MEGLER_FRAME_PUSH;
    const bool push = forward || transition == MEGLER_FRAME_PUSH_UNAVAILABLE;
    const bool preserveDuringBack = m_awaitingGestureFrame && transition < 0;
    if (transition < 0) {
        popBackPreviewHistory(m_backHistory, m_backHistorySourceSizes, &m_backHistoryRequestIds,
                              m_backHistoryDiscarded, -qint64(transition));
    } else if (!push) {
        m_backHistory.clear();
        m_backHistorySourceSizes.clear();
        m_backHistoryRequestIds.clear();
        m_backHistoryDiscarded = 0;
    }
    if (!preserveDuringBack) {
        m_backPreview = QImage();
        m_backPreviewSourceSize = QSize();
    }
    bool saved = false;
    bool asyncCapture = false;
    bool releaseNativeSceneHold = false;
    bool releaseCanvasHold = false;
    quint64 asyncRequest = 0;
    const BackPreviewSource captureSource = m_backPreviewSource;
    const bool captureCanvas = m_backPreviewIsCanvas;
    const char *failure = nullptr;
    BackPreviewSource savedSource = NoBackPreviewSource;
    QSize frameSize = m_frame.size();
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    if (m_backPreviewSource == SceneBackPreviewSource) frameSize = m_sceneBackSize;
#endif
    if (forward && m_backCaptureAsync)
        failure = "Back preview reason: previous capture still pending";
    if (forward) {
        if (m_externalFramesPending)
            failure = "Back preview reason: external frame pending";
        else if (!m_activityFrameGeneration || m_presentedActivityGeneration != m_activityFrameGeneration ||
                 m_backPreviewSource == NoBackPreviewSource)
            failure = "Back preview reason: frame not current";
        else if (frameSize.isEmpty() || frameSize != m_backPreviewViewport ||
                 qint64(frameSize.width()) * frameSize.height() > 8 * 1024 * 1024)
            failure = "Back preview reason: frame size invalid";
    }
    auto captureGpuBackPreview = [&]() {
        const quint64 request = ++m_backCaptureRequest;
        m_backCaptureFailure = "Back preview reason: capture stale or invalid";
        m_backCaptureGeneration = m_activityFrameGeneration;
        m_backCaptureRevision = m_externalFrameRevision;
        m_backCaptureSource = captureSource;
        m_backCaptureAsync = false;
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
        m_backCaptureSceneRevision = m_nativeSceneRevision;
#endif
        if (QMetaObject::invokeMethod(this, "requestBackPreviewCapture", Qt::QueuedConnection,
                                      Q_ARG(qulonglong, request))) {
            QElapsedTimer timer;
            timer.start();
            while (m_backCaptureCompleted < request && timer.elapsed() < 500)
                m_backCaptureWait.wait(&m_frameMutex,
                    static_cast<unsigned long>(qMax(1, 500 - int(timer.elapsed()))));
            saved = m_backCaptureCompleted >= request && !m_backPreview.isNull();
            if (saved) savedSource = m_backPreviewSource;
            else failure = m_backCaptureCompleted < request
                ? "Back preview reason: capture timeout" : m_backCaptureFailure;
        } else {
            failure = "Back preview reason: capture scheduling failed";
        }
        if (!saved) {
            m_backCaptureCompleted = qMax(m_backCaptureCompleted, request);
            QMetaObject::invokeMethod(this, "cancelBackPreviewCapture", Qt::QueuedConnection,
                                      Q_ARG(qulonglong, request));
        }
    };
    if (forward && !m_backCaptureAsync &&
        m_presentedActivityGeneration == m_activityFrameGeneration &&
        m_activityFrameGeneration && !m_externalFramesPending && !frameSize.isEmpty() &&
        frameSize == m_backPreviewViewport &&
        qint64(frameSize.width()) * frameSize.height() <= 8 * 1024 * 1024) {
        if (m_backPreviewSource == CpuBackPreviewSource) {
            m_backPreview = m_frame.scaled(backPreviewSize(frameSize), Qt::IgnoreAspectRatio,
                                           Qt::SmoothTransformation);
            saved = !m_backPreview.isNull();
            if (saved) savedSource = CpuBackPreviewSource;
            else failure = "Back preview reason: current frame scaling failed";
        }
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
        else if (m_backPreviewSource == SceneBackPreviewSource ||
                 (m_backPreviewSource == GpuBackPreviewSource && captureCanvas)) {
            asyncRequest = ++m_backCaptureRequest;
            m_backCaptureFailure = "Back preview reason: capture stale or invalid";
            m_backCaptureGeneration = m_activityFrameGeneration;
            m_backCaptureRevision = m_externalFrameRevision;
            m_backCaptureSource = captureSource;
            m_backCaptureAsync = true;
            m_backCaptureTimer.start();
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
            if (captureSource == SceneBackPreviewSource) {
                m_backCaptureSceneRevision = m_nativeSceneRevision;
                holdNativeScene(m_activityFrameGeneration);
            } else {
                m_backCaptureCanvasHold = m_gpuState->holdCanvasFrame();
                if (!m_backCaptureCanvasHold) {
                    m_backCaptureAsync = false;
                    m_backCaptureSource = NoBackPreviewSource;
                    captureGpuBackPreview();
                }
            }
#endif
            if (m_backCaptureAsync && QMetaObject::invokeMethod(
                    this, "requestBackPreviewCapture", Qt::QueuedConnection, Q_ARG(qulonglong, asyncRequest))) {
                asyncCapture = true;
            } else if (m_backCaptureAsync) {
                m_backCaptureAsync = false;
                failure = "Back preview reason: capture scheduling failed";
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
                releaseNativeSceneHold = captureSource == SceneBackPreviewSource;
                releaseCanvasHold = captureSource == GpuBackPreviewSource && m_backCaptureCanvasHold;
                m_backCaptureCanvasHold = false;
#endif
                m_backCaptureSource = NoBackPreviewSource;
            }
        } else if (m_backPreviewSource == GpuBackPreviewSource) {
            captureGpuBackPreview();
        }
#endif
    }
    if (push) {
        m_backHistory.append(saved ? m_backPreview : QImage());
        m_backHistorySourceSizes.append(saved ? frameSize : QSize());
        m_backHistoryRequestIds.append(asyncCapture ? asyncRequest : 0);
        trimBackPreviewHistory(m_backHistory, m_backHistorySourceSizes, &m_backHistoryRequestIds,
                               m_backHistoryDiscarded);
        m_backPreviewSourceSize = saved ? frameSize : QSize();
        if (!saved) m_backPreview = QImage();
        qInfo("Back preview: history push");
    } else if (transition < 0) {
        if (!preserveDuringBack && !m_backHistory.isEmpty()) {
            m_backPreview = m_backHistory.last();
            m_backPreviewSourceSize = m_backHistorySourceSizes.last();
        }
        qInfo("Back preview: history pop");
    }
    m_activityFrameGeneration = generation;
    m_currentBackFrame = QImage();
    m_presentedActivityGeneration = 0;
    m_backPreviewSource = NoBackPreviewSource;
    m_backPreviewIsCanvas = false;
    if (forward && !asyncCapture)
        qInfo("%s", !saved ? "Back preview: previous frame unavailable"
                           : savedSource == CpuBackPreviewSource ? "Back preview: previous CPU frame saved"
                           : savedSource == SceneBackPreviewSource ? "Back preview: previous native scene saved"
                                                                : "Back preview: previous GPU frame saved");
    if (asyncCapture)
        qInfo("Back preview: asynchronous %s capture started",
              captureSource == SceneBackPreviewSource ? "native scene" : "GPU Canvas");
    if (forward && !saved && failure)
        qInfo("%s", failure);
    QMetaObject::invokeMethod(this, "publishBackPreview", Qt::QueuedConnection);
    lock.unlock();
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    if (releaseNativeSceneHold) this->releaseNativeSceneHold();
    if (releaseCanvasHold) releaseGpuCanvasFrameHold();
#else
    Q_UNUSED(releaseNativeSceneHold);
    Q_UNUSED(releaseCanvasHold);
#endif
}

void PreviewPlayer::requestBackPreviewCapture(qulonglong requested)
{
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    const quint64 request = requested;
    QSize size;
    bool scene = false;
    bool asyncCapture = false;
    bool canvasHold = false;
    bool validSourceSize = false;
    int timeoutMs = 0;
    {
        QMutexLocker lock(&m_frameMutex);
        if (request != m_backCaptureRequest || m_backCaptureCompleted >= request) return;
        asyncCapture = m_backCaptureAsync;
        if (asyncCapture)
            timeoutMs = qMax(1, 400 - int(m_backCaptureTimer.elapsed()));
        scene = m_backCaptureSource == SceneBackPreviewSource;
        canvasHold = m_backCaptureCanvasHold;
        size = m_frame.size();
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
        if (scene) size = m_sceneBackSize;
        Q_UNUSED(requested);
#endif
        validSourceSize = !size.isEmpty() && size == m_backPreviewViewport &&
                          qint64(size.width()) * size.height() <= 8 * 1024 * 1024;
    }
    if (asyncCapture) {
        // The transition observer runs on a non-Qt thread, so the deadline is armed here on the GUI thread.
        QTimer::singleShot(timeoutMs, this, [this, request]() {
            bool pending = false;
            {
                QMutexLocker lock(&m_frameMutex);
                pending = m_backCaptureAsync && m_backCaptureRequest == request &&
                          m_backCaptureCompleted < request;
            }
            if (pending) {
                finishAsyncBackPreviewCapture(request, QImage(), "Back preview reason: capture timeout");
                cancelBackPreviewCapture(request);
            }
        });
    }
    const char *failure = nullptr;
    QQuickItem *captureItem = m_surface;
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    if (scene) captureItem = nativeSceneCaptureItem();
#endif
    if (!validSourceSize)
        failure = "Back preview reason: frame size invalid";
    else if (!captureItem || !captureItem->window())
        failure = "Back preview reason: surface unavailable";
    else if (m_backGrab)
        failure = "Back preview reason: capture busy";
    else if (!asyncCapture) {
        switch (m_gpuState->backCaptureStatus()) {
        case PreviewGpuState::BackCaptureReady: break;
        case PreviewGpuState::BackCaptureNoCanvas:
            failure = "Back preview reason: GPU canvas unavailable"; break;
        case PreviewGpuState::BackCapturePending:
            failure = "Back preview reason: GPU composition pending"; break;
        case PreviewGpuState::BackCaptureLayers:
            failure = "Back preview reason: GPU layers present"; break;
        }
    }
    if (failure) {
        if (asyncCapture) {
            finishAsyncBackPreviewCapture(request, QImage(), failure);
            return;
        }
        QMutexLocker lock(&m_frameMutex);
        if (request == m_backCaptureRequest && m_backCaptureCompleted < request)
            m_backCaptureFailure = failure;
        m_backCaptureCompleted = qMax(m_backCaptureCompleted, request);
        m_backCaptureWait.wakeAll();
        return;
    }
    const QSize sourceSize = size;
    size = backPreviewSize(sourceSize);
    QPointer<QQuickItem> capturedItem = captureItem;
    m_backGrab = captureItem->grabToImage(size);
    if (!m_backGrab) {
        if (asyncCapture) {
            finishAsyncBackPreviewCapture(request, QImage(),
                                          "Back preview reason: grab request failed");
            return;
        }
        QMutexLocker lock(&m_frameMutex);
        if (request == m_backCaptureRequest && m_backCaptureCompleted < request)
            m_backCaptureFailure = "Back preview reason: grab request failed";
        m_backCaptureCompleted = qMax(m_backCaptureCompleted, request);
        m_backCaptureWait.wakeAll();
        return;
    }
    m_backGrabRequest = request;
    connect(m_backGrab.data(), &QQuickItemGrabResult::ready, this,
            [this, request, sourceSize, size, scene, asyncCapture, canvasHold, capturedItem]() {
        const QSharedPointer<QQuickItemGrabResult> grab = m_backGrab;
        const QImage image = grab->image();
        m_backGrab.clear();
        m_backGrabRequest = 0;
        bool safe = !asyncCapture && !scene && m_gpuState->canCaptureSingleCanvas();
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
        if (scene)
            safe = capturedItem && capturedItem == nativeSceneCaptureItem();
        else if (asyncCapture && canvasHold)
            safe = m_gpuState->canvasFrameHeld();
#endif
        if (asyncCapture) {
            finishAsyncBackPreviewCapture(request, safe ? image : QImage(),
                                          safe ? nullptr : "Back preview reason: capture stale or invalid");
            return;
        }
        QMutexLocker lock(&m_frameMutex);
        if (m_backCaptureCompleted < request && request == m_backCaptureRequest &&
            m_activityFrameGeneration == m_backCaptureGeneration &&
            m_externalFrameRevision == m_backCaptureRevision && !m_externalFramesPending && safe &&
            sourceSize == m_backPreviewViewport && sourceSize == m_frame.size() &&
            (!scene || m_backPreviewSource == SceneBackPreviewSource) &&
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
            (!scene || m_nativeSceneRevision == m_backCaptureSceneRevision) &&
#endif
            !image.isNull() && image.size() == size)
            m_backPreview = image;
        m_backCaptureCompleted = qMax(m_backCaptureCompleted, request);
        m_backCaptureWait.wakeAll();
    });
#endif
}

void PreviewPlayer::finishAsyncBackPreviewCapture(quint64 request, const QImage &image, const char *failure)
{
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    bool releaseSceneHold = false;
    bool releaseCanvasHold = false;
    bool saved = false;
    bool publish = false;
    int elapsed = 0;
    BackPreviewSource captureSource = NoBackPreviewSource;
    {
        QMutexLocker lock(&m_frameMutex);
        if (!m_backCaptureAsync || request != m_backCaptureRequest ||
            m_backCaptureCompleted >= request)
            return;
        elapsed = m_backCaptureTimer.isValid() ? int(m_backCaptureTimer.elapsed()) : 0;
        const int slot = m_backHistoryRequestIds.indexOf(request);
        captureSource = m_backCaptureSource;
        const bool scene = captureSource == SceneBackPreviewSource;
        const bool canvas = captureSource == GpuBackPreviewSource && m_backCaptureCanvasHold;
        const QSize sourceSize = scene ? m_sceneBackSize : m_frame.size();
        const bool sourceCurrent = scene
            ? m_nativeSceneRevision == m_backCaptureSceneRevision
            : canvas && m_gpuState->canvasFrameHeld();
        const bool current = m_externalFrameRevision == m_backCaptureRevision && !m_externalFramesPending &&
            sourceCurrent && sourceSize == m_backPreviewViewport &&
            !image.isNull() && image.size() == backPreviewSize(sourceSize);
        if (current && slot >= 0) {
            m_backHistory[slot] = image;
            m_backHistorySourceSizes[slot] = sourceSize;
            m_backHistoryRequestIds[slot] = 0;
            saved = true;
            if (slot == m_backHistory.size() - 1) {
                m_backPreview = image;
                m_backPreviewSourceSize = sourceSize;
                publish = true;
            }
        } else {
            if (slot >= 0) m_backHistoryRequestIds[slot] = 0;
            if (!failure)
                failure = slot < 0 ? "Back preview reason: history slot expired"
                                   : "Back preview reason: capture stale or invalid";
        }
        m_backCaptureAsync = false;
        m_backCaptureCompleted = request;
        m_backCaptureFailure = failure;
        releaseSceneHold = scene;
        releaseCanvasHold = canvas;
        m_backCaptureCanvasHold = false;
        m_backCaptureSource = NoBackPreviewSource;
    }
    if (releaseSceneHold) releaseNativeSceneHold();
    if (releaseCanvasHold) releaseGpuCanvasFrameHold();
    if (saved)
        qInfo("%s", captureSource == SceneBackPreviewSource
              ? "Back preview: previous native scene saved"
              : "Back preview: previous GPU frame saved");
    else if (failure)
        qInfo("%s", failure);
    qInfo("Back preview: snapshot_ms=%d", elapsed);
    if (publish)
        QMetaObject::invokeMethod(this, "publishBackPreview", Qt::QueuedConnection);
#else
    Q_UNUSED(request);
    Q_UNUSED(image);
    Q_UNUSED(failure);
#endif
}

void PreviewPlayer::cancelBackPreviewCapture(qulonglong request)
{
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    bool releaseSceneHold = false;
    bool releaseCanvasHold = false;
    {
        QMutexLocker lock(&m_frameMutex);
        if (m_backCaptureAsync && m_backCaptureRequest == request) {
            m_backCaptureAsync = false;
            m_backCaptureCompleted = qMax(m_backCaptureCompleted, quint64(request));
            releaseSceneHold = m_backCaptureSource == SceneBackPreviewSource;
            releaseCanvasHold = m_backCaptureCanvasHold;
            m_backCaptureSource = NoBackPreviewSource;
            m_backCaptureCanvasHold = false;
        }
    }
    if (m_backGrab && m_backGrabRequest == request) {
        disconnect(m_backGrab.data(), nullptr, this, nullptr);
        m_backGrab.clear();
        m_backGrabRequest = 0;
    }
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    if (releaseSceneHold) releaseNativeSceneHold();
    if (releaseCanvasHold) releaseGpuCanvasFrameHold();
#else
    Q_UNUSED(releaseSceneHold);
    Q_UNUSED(releaseCanvasHold);
#endif
#else
    Q_UNUSED(request);
#endif
}

#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
void PreviewPlayer::releaseGpuCanvasFrameHold()
{
    m_gpuState->releaseCanvasFrameHold();
    if (!QMetaObject::invokeMethod(this, "requestGpuFrame", Qt::QueuedConnection))
        qWarning("Could not schedule GPU Canvas publication after Back capture");
}
#endif

void PreviewPlayer::requestCurrentBackFrameCapture()
{
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    int generation;
    quint64 revision;
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    quint64 sceneRevision = 0;
#endif
    quint64 captureSequence;
    QSize size;
    bool scene = false;
    {
        QMutexLocker lock(&m_frameMutex);
        scene = m_backPreviewSource == SceneBackPreviewSource;
        if ((m_backPreviewSource != GpuBackPreviewSource && !scene) ||
            !m_presentedActivityGeneration || !m_backPreview.isNull() || m_awaitingGestureFrame ||
            m_externalFramesPending)
            return;
        generation = m_presentedActivityGeneration;
        revision = m_externalFrameRevision;
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
        if (scene) {
            size = m_sceneBackSize;
            sceneRevision = m_nativeSceneRevision;
        } else
#endif
        {
            if (m_frame.size() != m_backPreviewViewport ||
                qint64(m_frame.width()) * m_frame.height() > 8 * 1024 * 1024)
                return;
            size = m_frame.size();
        }
        if (size.isEmpty() || size != m_backPreviewViewport ||
            qint64(size.width()) * size.height() > 8 * 1024 * 1024)
            return;
        size = backPreviewSize(size);
    }
    QQuickItem *captureItem = m_surface;
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    if (scene) captureItem = nativeSceneCaptureItem();
#endif
    if (m_currentBackGrab || m_backGrab || !captureItem || !captureItem->window() ||
        (!scene && !m_gpuState->canCaptureSingleCanvas()) ||
        (m_currentBackCaptureTimer.isValid() && m_currentBackCaptureTimer.elapsed() < 250))
        return;
    m_currentBackCaptureTimer.start();
    captureSequence = ++m_currentBackCaptureSequence;
    m_currentBackGrab = captureItem->grabToImage(size);
    if (!m_currentBackGrab) {
        qWarning("Back preview: unable to capture current frame");
        return;
    }
    QTimer::singleShot(500, this, [this, captureSequence]() {
        if (captureSequence != m_currentBackCaptureSequence || !m_currentBackGrab)
            return;
        ++m_currentBackCaptureSequence;
        m_currentBackGrab.clear();
        qWarning("Back preview: current-frame capture timed out");
    });
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    QPointer<QQuickItem> capturedItem = captureItem;
    connect(m_currentBackGrab.data(), &QQuickItemGrabResult::ready, this,
            [this, generation, revision, sceneRevision, size, scene, captureSequence, capturedItem]() {
#else
    connect(m_currentBackGrab.data(), &QQuickItemGrabResult::ready, this,
            [this, generation, revision, size, scene, captureSequence]() {
#endif
        if (captureSequence != m_currentBackCaptureSequence) return;
        const QImage image = m_currentBackGrab->image();
        m_currentBackGrab.clear();
        bool safe = !scene && m_gpuState->canCaptureSingleCanvas();
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
        if (scene) safe = capturedItem && capturedItem == nativeSceneCaptureItem();
#endif
        {
            QMutexLocker lock(&m_frameMutex);
            if (!safe || image.isNull() || image.size() != size ||
                m_backPreviewSource != (scene ? SceneBackPreviewSource : GpuBackPreviewSource) ||
                m_presentedActivityGeneration != generation || m_externalFrameRevision != revision ||
                m_externalFramesPending
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
                || (scene && m_nativeSceneRevision != sceneRevision)
#endif
                )
                return;
            m_currentBackFrame = image;
        }
        emit backPreviewChanged();
    });
#endif
}

void PreviewPlayer::setStatus(const QString &status)
{
    if (!m_running) m_startupFailed = true;
    m_status = status;
    emit statusChanged();
}

void PreviewPlayer::setFrameCaptureStatus(const QString &status)
{
    if (m_frameCaptureStatus == status) return;
    m_frameCaptureStatus = status;
    emit frameCaptureStatusChanged();
}

void PreviewPlayer::updateFrameCaptureEnabled()
{
    const bool enabled = ErrorLog::detailedCaptureEnabled();
    if (m_frameCaptureEnabled != enabled) {
        m_frameCaptureEnabled = enabled;
        emit frameCaptureEnabledChanged();
    }
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    if (!enabled && m_frameCapturePending) {
        m_gpuState->cancelFramePairCapture(m_frameCaptureSequence, QStringLiteral("Detailed logging was stopped."));
        finishFrameCapture();
        if (m_frameCapturePending) {
            m_frameCapturePending = false;
            setFrameCaptureStatus(tr("Enable logging to capture diagnostic frames."));
        }
    }
#endif
}

void PreviewPlayer::captureFramePair()
{
    updateFrameCaptureEnabled();
    if (!m_frameCaptureEnabled) {
        setFrameCaptureStatus(tr("Enable logging to capture diagnostic frames."));
        return;
    }
    if (m_frameCapturePending) {
        setFrameCaptureStatus(tr("A frame-pair capture is already waiting for a GL frame."));
        return;
    }
    if (!m_running || m_closing) {
        setFrameCaptureStatus(tr("Start the Android preview before capturing a frame pair."));
        return;
    }
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    if (m_cpuPresentationOnly) {
        setFrameCaptureStatus(tr("The CPU-only preview path cannot provide a pre-transfer GL frame."));
        return;
    }
    ++m_frameCaptureSequence;
    if (!m_frameCaptureSequence) ++m_frameCaptureSequence;
    if (!m_gpuState->requestFramePairCapture(m_frameCaptureSequence)) {
        setFrameCaptureStatus(tr("A previous frame-pair capture is still completing."));
        return;
    }
    const quint64 sequence = m_frameCaptureSequence;
    m_frameCapturePending = true;
    setFrameCaptureStatus(tr("Waiting for the next GL frame to capture."));
    QTimer::singleShot(5000, this, [this, sequence]() {
        finishFrameCapture();
        if (!m_frameCapturePending || m_frameCaptureSequence != sequence) return;
        m_gpuState->cancelFramePairCapture(
            sequence, QStringLiteral("No native EGL GL frame arrived before the capture timed out."));
        finishFrameCapture();
        if (!m_frameCapturePending || m_frameCaptureSequence != sequence) return;
        m_frameCapturePending = false;
        setFrameCaptureStatus(
            tr("No native EGL GL frame arrived. This rendering path may use CPU or DMA-BUF frames instead."));
    });
#else
    setFrameCaptureStatus(tr("This build does not enable the native EGL/GPU preview path."));
#endif
}

void PreviewPlayer::start()
{
    if (m_closing || m_running || m_starting) return;
    m_startupFailed = false;
    m_nativeSceneRendererActive = false;
    m_nativeSceneTouchLogged = false;
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    const EGLDisplay qtDisplay = m_cpuPresentationOnly ? EGL_NO_DISPLAY : m_gpuState->qtDisplay();
    if (qtDisplay != EGL_NO_DISPLAY) {
        if (!mg_egl_set_native_display(qtDisplay))
            qWarning("Could not select Qt's EGL display before Android EGL initialization");
    } else if (!m_cpuPresentationOnly && m_surface && m_surface->window() && m_gpuDisplayWaits < 20) {
        ++m_gpuDisplayWaits;
        m_surface->requestGpuFrame();
        QTimer::singleShot(25, this, &PreviewPlayer::start);
        return;
    }
#endif
    m_starting = true;
    const StartupChannelGuard startupGuard{m_starting, m_running, m_sharedMicrog};
    const QByteArray data = m_data.toUtf8();
    const QString sharedStorage = Aurora::Application::organizationFilesDir(false).path();
    if (sharedStorage.isEmpty() || !QDir().mkpath(sharedStorage)) {
        setStatus(tr("Could not prepare the company shared storage."));
        ErrorLog::record(QStringLiteral("Android"), m_status, true);
        return;
    }
    const QByteArray storage = sharedStorage.toUtf8();
    megler_config config = {};
    config.data_dir = data.constData();
    config.storage_dir = storage.constData();
    config.package_dir = m_rootUtf8.constData();
    static int logSocket = LogChannel::openSender(QString::fromLocal8Bit(qgetenv("ANDROID_COMPATIBILITY_LAYER_CORE_LOG_SOCKET")));
    QString logError;
    if (!ErrorLog::startCoreChannel(&logError))
        qWarning().noquote() << "Android error log channel unavailable:" << logError;
    config.log = &coreLog;
    config.log_user = &logSocket;
    if (logSocket < 0 && !qgetenv("ANDROID_COMPATIBILITY_LAYER_CORE_LOG_SOCKET").isEmpty()) {
        qWarning() << "Core log display unavailable; application output remains in the IDE";
    }
    if (!megler_init(&config)) {
        setStatus(tr("Android runtime initialization failed."));
        ErrorLog::record(QStringLiteral("Android"), m_status, true);
        return;
    }

    megler_set_diagnostic_capture_query(&diagnosticCaptureEnabled);
    megler_set_locale(m_localeUtf8.constData());
    megler_set_native_ui(m_auroraElements);
    const bool dark = m_theme == QLatin1String("dark") ||
                      (m_theme.isEmpty() && m_systemDark);
    megler_set_theme(m_systemAccent.isValid() ? m_systemAccent.rgba() : 0, dark);
    previewInstallThemeIcons();
    megler_run_config run = {};
    mg_apk_info cameraInfo = {};
    if (!mg_apk_read_info(m_apkUtf8.constData(), &cameraInfo)) {
        setStatus(tr("Could not inspect the Android app's camera storage permissions."));
        ErrorLog::record(QStringLiteral("Android"), m_status, true);
        return;
    }
    const QString label = !m_closeOnBackGesture && !m_cpuPresentationOnly
        ? QGuiApplication::applicationDisplayName().simplified() : QString::fromUtf8(cameraInfo.label).simplified();
    m_coverAppName = label.isEmpty() ? QString::fromUtf8(cameraInfo.package).simplified() : label;
    emit coverIdentityChanged();
    if (cameraInfo.target_sdk < 0 || cameraInfo.min_sdk < 0) {
        mg_apk_info_free(&cameraInfo);
        setStatus(tr("Invalid Android camera storage metadata."));
        ErrorLog::record(QStringLiteral("Android"), m_status, true);
        return;
    }
    bool requestsCamera = false, requestsStorageWrite = false;
    for (int i = 0; i < cameraInfo.npermissions; ++i) {
        if (cameraInfo.permission_max_sdk[i] != 0 && cameraInfo.permission_max_sdk[i] < 34) continue;
        const QByteArray permission(cameraInfo.permissions[i]);
        requestsCamera = requestsCamera || permission == "android.permission.CAMERA";
        requestsStorageWrite = requestsStorageWrite || permission == "android.permission.WRITE_EXTERNAL_STORAGE";
    }
    const QString cameraPackage = QString::fromUtf8(cameraInfo.package);
    const int cameraTargetSdk = cameraInfo.target_sdk > 0 ? cameraInfo.target_sdk :
                                cameraInfo.min_sdk > 0 ? cameraInfo.min_sdk : 1;
    const bool modernMediaStore = cameraTargetSdk >= 29;
    mg_apk_info_free(&cameraInfo);
    const bool cameraDestination = requestsCamera && !m_deniedPermissions.contains(QStringLiteral("camera"));
    const bool ordinaryStorage = !m_deniedPermissions.contains(QStringLiteral("storage")) &&
                                 !m_deniedPermissions.contains(QStringLiteral("read_media_visual")) &&
                                 !m_deniedPermissions.contains(QStringLiteral("read_media_aural"));
    if (cameraDestination) {
        if (!ordinaryStorage) m_storage = AuroraStorageHost(QStringList());
        const bool cameraWrite = modernMediaStore ||
                                 (requestsStorageWrite && !m_deniedPermissions.contains(QStringLiteral("storage")));
        QString storageError;
        if (!m_storage.configureCameraPictures(cameraPackage, cameraWrite, &storageError)) {
            setStatus(tr("Could not prepare camera picture storage: %1").arg(storageError));
            ErrorLog::record(QStringLiteral("Android"), m_status, true);
            return;
        }
    }
    if (!megler_set_camera_storage_alias(cameraPackage.toUtf8().constData(), cameraDestination)) {
        setStatus(tr("Could not configure the camera directory while Android is running."));
        ErrorLog::record(QStringLiteral("Android"), m_status, true);
        return;
    }
    GoogleServicesRuntime googleServices(QString::fromUtf8(m_rootUtf8), m_sharedMicrogRoot);
    QString googleError;
    bool sharedMicrogReady = false;
    if (m_sharedMicrogEnabled) {
        // Google services are optional: without a reachable shared microG the app still starts.
        mg_apk_info info = {};
        if (!mg_apk_read_info(m_apkUtf8.constData(), &info)) {
            googleError = QStringLiteral("Could not inspect the shared microG client APK.");
        } else {
            const QString package = QString::fromUtf8(info.package);
            mg_apk_info_free(&info);
            m_sharedMicrog.reset(new SharedMicrogClientChannel);
            const QByteArray metadata = readSharedMicrogApkMetadata(
                QString::fromUtf8(m_apkUtf8), package, &googleError);
            sharedMicrogReady = !metadata.isEmpty() &&
                                m_sharedMicrog->openClientWithMetadata(package, metadata, &googleError);
        }
        if (m_closing) return;
        if (sharedMicrogReady) {
            qInfo("Shared microG client channel ready.");
            if (googleServices.applySharedModule(run, SharedMicrogModule::path(m_sharedMicrogRoot), &googleError))
                qInfo("Shared microG module APK ready.");
            else {
                qWarning("Shared microG module APK unavailable: %s", qPrintable(googleError));
                sharedMicrogReady = false;
            }
        }
        if (!sharedMicrogReady) {
            m_sharedMicrog.reset();
            qWarning("Shared microG unavailable; effective provider is none.");
            ErrorLog::record(QStringLiteral("Android"),
                             tr("Google services are unavailable, starting without them: %1").arg(googleError),
                             true);
        }
    } else {
        bool microgNotInstalled = false;
        if (!googleServices.apply(run, &googleError, &microgNotInstalled)) {
            qWarning().noquote() << "Google services:" << googleError;
            if (microgNotInstalled) {
                qInfo("Google services provider: none");
                ErrorLog::record(QStringLiteral("Android"),
                                 tr("Google services are unavailable, starting without them: %1").arg(googleError),
                                 true);
            } else {
                setStatus(tr("Google services: %1").arg(googleError));
                return;
            }
        } else qInfo("Google services provider: microg");
    }
    run.apk_path = m_apkUtf8.constData();
    run.android_root = m_rootUtf8.constData();
    run.splits_dir = m_splitsUtf8.constData();
    run.width = m_surfaceWidth;
    run.height = m_surfaceHeight;
    run.density_dpi = m_density;
    run.rotation = m_displayRotation;
    run.display.user = this;
    run.display.window_awake = windowAwakeRequested;
    run.gfx = previewGraphics();
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    bool gpuCanvasReady = false;
    bool remoteGpuCanvasReady = false;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    const bool gpuChannelConnected = m_remoteGpuTransport && m_remoteGpuTransport->connected();
    const auto logGbmProbe = [&](const QString &result) {
        qInfo().noquote() << QStringLiteral("Embedded GPU GBM probe: gpu_channel=%1; %2")
                                 .arg(QLatin1String(gpuChannelConnected ? "connected" : "unavailable"),
                                      result);
    };
    if (m_cpuPresentationOnly && m_remoteGpuCanvasPresent) {
        QOpenGLContext *context = new QOpenGLContext(this);
        QSurfaceFormat format = QSurfaceFormat::defaultFormat();
        format.setRenderableType(QSurfaceFormat::OpenGLES);
        format.setVersion(2, 0);
        context->setFormat(format);
        QString exportError;
        bool exportAvailable = false;
        bool gbmAvailable = false;
        if (context->create() && context->isOpenGLES()) {
            QOffscreenSurface probeSurface;
            probeSurface.setFormat(context->format());
            probeSurface.create();
            if (probeSurface.isValid() && context->makeCurrent(&probeSurface)) {
                exportAvailable = EmbeddedGpuTransport::canExportDmaBuf(&exportError);
                if (!exportAvailable) {
                    logGbmProbe(EmbeddedGpuTransport::probeGbmRenderTarget(run.width, run.height, {},
                                                                           &gbmAvailable));
                } else {
                    logGbmProbe(QStringLiteral("skipped: EGL DMA-BUF export is available"));
                }
                context->doneCurrent();
            } else {
                exportError = tr("Could not make the worker EGL context current for the DMA-BUF capability probe.");
                logGbmProbe(QStringLiteral("skipped: worker EGL context could not be made current"));
            }
        } else {
            exportError = tr("Could not create the worker GLES context.");
            logGbmProbe(QStringLiteral("skipped: worker GLES context unavailable"));
        }
        if (exportAvailable || gbmAvailable) {
            remoteGpuCanvasReady = m_gpuCanvas.prepareRemotePresentation(
                context, presentRemoteGpuCanvas, releaseRemoteGpuCanvas, this);
            gpuCanvasReady = remoteGpuCanvasReady;
        }
        if (!gpuCanvasReady) {
            delete context;
            if (exportError.isEmpty())
                exportError = tr("The DMA-BUF GPU Canvas could not be initialized.");
            // GPU readback still needs a working EGL binding on the drawing thread.
            qWarning().noquote() << "Embedded GPU DMA-BUF presentation unavailable; using CPU Canvas:"
                                 << exportError;
        }
    } else if (m_cpuPresentationOnly) {
        logGbmProbe(QStringLiteral("skipped: GPU channel was not negotiated"));
    }
#endif
    if (!m_cpuPresentationOnly) {
        gpuCanvasReady = m_gpuCanvas.prepare(m_gpuState->qtContext(), presentGpuCanvas, releaseGpuCanvas, this);
    }
    if (gpuCanvasReady) {
        const bool webviewGpuReady = m_gpuCanvas.enableNativeEglTextures() &&
            (!remoteGpuCanvasReady || mg_egl_set_native_display(m_gpuCanvas.nativeEglDisplay()));
        run.gfx = previewGraphics(&m_gpuCanvas);
        if (webviewGpuReady) {
            qInfo("WebView GPU: native EGL texture capture ready");
        } else {
            run.gfx.texture_egl_frame = nullptr;
            qWarning("WebView GPU: native EGL texture capture unavailable; software fallback");
        }
        if (remoteGpuCanvasReady)
            qInfo("Embedded GPU DMA-BUF producer is ready; waiting for the first live frame");
        else
            qInfo("Experimental GPU Canvas active; Android 2D draws into a shared GLES texture");
    } else if (!m_cpuPresentationOnly) {
        qWarning("Experimental GPU Canvas unavailable");
    }
#endif
#if !defined(MG_EXPERIMENTAL_GPU_CANVAS) && !defined(ACL_TEST_ALLOW_NO_NATIVE_SCENE)
    if (!m_cpuPresentationOnly) {
        setStatus(tr("Native scene renderer is unavailable in this build."));
        return;
    }
#elif defined(MG_EXPERIMENTAL_GPU_CANVAS)
    if (nativeSceneRendererRequested() && !gpuCanvasReady) {
        qWarning("Native scene renderer could not be initialized; Android app will not use the bitmap fallback");
        setStatus(tr("Native scene renderer could not be initialized; Android app was not started."));
        return;
    }
    if (!nativeSceneRendererRequested()) {
        run.gfx.canvas_new_scene = nullptr;
        run.gfx.begin_scene_frame = nullptr;
        run.gfx.present_scene_frame = nullptr;
        run.gfx.scene_operation_identity = nullptr;
        run.gfx.draw_native_control = nullptr;
        run.gfx.begin_native_control_fallback = nullptr;
        run.gfx.end_native_control_fallback = nullptr;
    } else {
        m_nativeSceneRendererActive = true;
        emit nativeSceneChanged();
    }
#endif
    if (m_audio) run.audio = m_audio->callbacks();
    if (!m_deniedPermissions.contains(QStringLiteral("microphone")))
        run.microphone = auroraMicrophoneHost();
#ifdef ACL_WITH_FFMPEG7_MEDIA
    run.codec = auroraMediaCodecCallbacks();
    mg_java_media_set_checked_drain(auroraMediaCodecDrainChecked);
    mg_media_set_demux_host(auroraDemuxCallbacks());
#else
    run.codec = auroraMp3CodecCallbacks();
    mg_java_media_set_checked_drain(nullptr);
#endif
    mg_java_media_set_host(&run.codec);
    run.media = auroraMp3MediaCallbacks();
    const bool cameraAllowed = !m_deniedPermissions.contains(QStringLiteral("camera"));
    if (cameraAllowed) run.camera = auroraCameraHost();
    megler_camera_capture_host captureHost = cameraAllowed ? auroraCameraCaptureHost() : megler_camera_capture_host{};
    if (!megler_set_camera_capture_host(cameraAllowed ? &captureHost : nullptr)) {
        setStatus(tr("Could not configure camera still capture."));
        ErrorLog::record(QStringLiteral("Android"), m_status, true);
        return;
    }
    run.sensors = auroraSensorHost();
    if (!m_deniedPermissions.contains(QStringLiteral("nearby_devices"))) run.bluetooth = auroraBluetoothHost();
    run.wifi = auroraWifiHost();
    if (ordinaryStorage || cameraDestination) run.storage = m_storage.host();
    if (!m_deniedPermissions.contains(QStringLiteral("location"))) run.location = auroraLocationHost();
    if (!m_deniedPermissions.contains(QStringLiteral("location"))) {
        if (m_location.isEmpty()) {
            auroraLocationUseDeviceLocation();
        } else {
            double latitude = 0, longitude = 0;
            if (!RuntimeSettings::parseLocation(m_location, &latitude, &longitude) ||
                !auroraLocationSetFixedLocation(latitude, longitude)) {
                setStatus(tr("Could not configure the location."));
                ErrorLog::record(QStringLiteral("Android"), m_status, true);
                return;
            }
        }
    }
    if (m_hasSystemHost) {
        run.system = m_systemHost;
        run.apps_dir = m_appsDirUtf8.constData();
    } else if (m_installHost) {
        run.system = m_installHost->host();
        run.apps_dir = m_appsDirUtf8.constData();
    } else if (m_picker) {
        run.system = m_picker->host();
    }
    if (!m_deniedPermissions.contains(QStringLiteral("notifications"))) {
        // The core can retain host callbacks until the process exits.
        if (!m_notificationHost) {
            m_notificationHost = new NotificationHost;
            connect(m_notificationHost, &NotificationHost::coverNotificationsChanged,
                    this, &PreviewPlayer::coverNotificationsChanged);
            connect(m_notificationHost, &NotificationHost::activeTransfersChanged,
                    this, &PreviewPlayer::activeTransfersChanged);
        }
        run.notifications = m_notificationHost->host();
    }
    if (m_keyboard) {
        m_keyboard->start();
        run.keyboard = m_keyboard->host();
    } else if (m_hasRemoteKeyboard) run.keyboard = m_remoteKeyboard;
    // Aurora owns display orientation; Android Activity requests must not reach the host.
    run.window.user = this;
    run.window.present_pixels = presentPixels;
    if (!m_cpuPresentationOnly && !m_closeOnBackGesture) {
        CoverMediaBridge &bridge = coverMediaBridge();
        {
            QMutexLocker lock(&bridge.mutex);
            bridge.player = this;
            bridge.state = 0;
            bridge.actions = 0;
            bridge.title.clear();
            bridge.artist.clear();
            bridge.art = QImage();
            bridge.metadataChanged = bridge.pending = false;
        }
        run.media_session.user = &bridge;
        run.media_session.state = mediaStateReceived;
        run.media_session.metadata = mediaMetadataReceived;
    }
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    if (!m_cpuPresentationOnly) {
        run.present_egl_window = presentEglWindow;
    }
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    if (!m_cpuPresentationOnly || usesNativeSceneRenderer()) {
#else
    if (!m_cpuPresentationOnly) {
#endif
        run.present_egl_layer = presentEglLayer;
        run.present_egl_views = presentEglViews;
        run.place_egl_layer = placeEglLayer;
    }
#endif
    run.on_exit = appExited;
    run.user = this;
    if (sharedMicrogReady) {
        QString error;
        const int fd = m_sharedMicrog->takeStream(&error);
        const QByteArray package = m_sharedMicrog->package().toUtf8();
        if (fd < 0 || !mg_java_set_shared_microg_client(fd, m_sharedMicrog->uid(),
                                                      m_sharedMicrog->pid(), package.constData())) {
            if (fd >= 0) ::close(fd);
            run.gms_apk_path = nullptr;
            run.vending_apk_path = nullptr;
            m_sharedMicrog.reset();
            sharedMicrogReady = false;
            ErrorLog::record(QStringLiteral("Android"),
                             tr("Google services are unavailable, starting without them: %1").arg(
                                 error.isEmpty() ? QStringLiteral("Invalid client bootstrap.") : error),
                             true);
        }
    }
    if (m_sharedMicrogEnabled)
        qInfo("Google services provider: %s", sharedMicrogReady ? "microg" : "none");
    if (!m_closeOnBackGesture && !m_cpuPresentationOnly) {
        m_activityFrameRegistered = megler_set_activity_frame_observer(this, activityFrame);
        if (!m_activityFrameRegistered)
            qWarning("Back preview: activity frame observer is already in use");
    }
    m_nativeUiHostRegistered = megler_set_ui_host(this, requestNativeUi);
    if (!m_nativeUiHostRegistered)
        qWarning("Native UI host is already in use");
    const megler_nfc_host nfc = auroraNfcHost();
    megler_nfc_set_host(&nfc);
    if (!megler_run(&run)) {
        CoverMediaBridge &bridge = coverMediaBridge();
        {
            QMutexLocker lock(&bridge.mutex);
            if (bridge.player == this) bridge.player = nullptr;
        }
        if (m_activityFrameRegistered) {
            megler_set_activity_frame_observer(this, nullptr);
            m_activityFrameRegistered = false;
        }
        if (m_nativeUiHostRegistered) {
            megler_set_ui_host(this, nullptr);
            m_nativeUiHostRegistered = false;
        }
        emit nativeUiHostLost();
        if (m_keyboard) m_keyboard->stop();
        setStatus(tr("Could not start Android app: %1").arg(QString::fromUtf8(megler_last_error())));
        ErrorLog::record(QStringLiteral("Android"), m_status, true);
        return;
    }
    m_running = true;
    if (m_orientationFramePending)
        expectOrientationFrame(coreSurfaceSequence());
    emit pointerCapabilitiesChanged(megler_scroll_supported(), megler_hover_supported());
    emit mediaChanged();
    emit coverNotificationsChanged();
    if (!m_cpuPresentationOnly && !m_closeOnBackGesture) {
        if (!m_shortcutTimer) {
            m_shortcutTimer = new QTimer(this);
            m_shortcutTimer->setInterval(100);
            connect(m_shortcutTimer, &QTimer::timeout, this, &PreviewPlayer::updateCoverShortcuts);
        }
        m_shortcutTimer->start();
        updateCoverShortcuts();
    }
    setStatus(tr("Waiting for the first frame..."));
}

void PreviewPlayer::setAudio(AuroraAudioOutput *audio)
{
    m_audio = audio;
}

void PreviewPlayer::setPicker(AuroraPickerHost *picker)
{
    m_picker = picker;
}

void PreviewPlayer::setNativeUiReady(bool ready)
{
    if (!ready) {
        resetNativeWebViewProfileRequests();
        megler_webview_profile_result(0, nullptr);
    }
    int lostId = 0;
    int lostAppBar = 0;
    QSet<int> lostToasts;
    QSet<int> lostWebViews;
    {
        QMutexLocker lock(&m_nativeUiMutex);
        m_nativeUiReady.storeRelease(ready ? 1 : 0);
        if (!ready) {
            lostId = m_nativeUiId.fetchAndStoreOrdered(0);
            lostAppBar = m_nativeAppBarId.fetchAndStoreOrdered(0);
            lostToasts.swap(m_nativeToastIds);
            lostWebViews.swap(m_nativeWebViewIds);
        }
    }
    if (lostId && m_running && !m_closing) {
        m_nativeUiActions.enqueue({lostId, MEGLER_UI_FAILED, 0});
    }
    if (lostAppBar && m_running && !m_closing)
        m_nativeUiActions.enqueue({lostAppBar, MEGLER_UI_FAILED, 0});
    if (m_running && !m_closing)
        for (int id : lostToasts) m_nativeUiActions.enqueue({id, MEGLER_UI_FAILED, 0});
    for (int id : lostWebViews) {
        setNativeWebViewItem(id, nullptr);
        if (m_running && !m_closing) m_nativeUiActions.enqueue({id, MEGLER_UI_FAILED, 0});
    }
    if (lostId || lostAppBar || !lostToasts.isEmpty() || !lostWebViews.isEmpty()) drainNativeUiActions();
}

bool PreviewPlayer::nativeUiAction(int id, int action, int value)
{
    if (action == MEGLER_UI_WEBVIEW_PROFILE) {
        QMutexLocker lock(&m_nativeUiMutex);
        return m_running && !m_closing && m_nativeWebViewIds.contains(id)
                && value >= 0 && value <= 7 && megler_ui_action(id, action, value);
    }
    if (deferNativeTextAction(id, action, value)) return true;
    if (!m_running || m_closing || id <= 0 || action < MEGLER_UI_SELECT || action > MEGLER_UI_FAILED)
        return false;
    if (m_nativeUiId.loadAcquire() != id && m_nativeAppBarId.loadAcquire() != id) {
        QMutexLocker lock(&m_nativeUiMutex);
        if (!m_nativeToastIds.contains(id) && !m_nativeWebViewIds.contains(id)) return false;
    }
    m_nativeUiActions.enqueue({id, action, value});
    drainNativeUiActions();
    return true;
}

bool PreviewPlayer::nativeUiTextAction(int id, const QString &payload)
{
    if (!m_running || m_closing || id <= 0 || payload.toUtf8().size() > MEGLER_UI_MAX_PAYLOAD_BYTES)
        return false;
    if (m_nativeUiId.loadAcquire() != id && m_nativeAppBarId.loadAcquire() != id) {
        QMutexLocker lock(&m_nativeUiMutex);
        if (!m_nativeWebViewIds.contains(id)) return false;
    }
    m_nativeUiActions.enqueue({id, 5, 0, payload});
    drainNativeUiActions();
    return true;
}

bool PreviewPlayer::nativeWebViewProfileRequest(int id, const QString &request)
{
    const QByteArray bytes = request.toUtf8();
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(bytes, &error);
    if (id <= 0 || bytes.size() > MEGLER_UI_MAX_PAYLOAD_BYTES || error.error != QJsonParseError::NoError
            || !document.isObject()) return false;
    QPointer<PreviewPlayer> self(this);
    const int epoch = m_nativeWebViewProfileEpoch;
    NativeWebViewProfileHandler handler = nativeWebViewProfileHandler();
    if (!handler) {
        qWarning("Native WebView: profile operation unavailable");
        return false;
    }
    handler(document.object(), [self, id, epoch](const QJsonObject &result) {
        if (!self) return;
        QByteArray payload = QJsonDocument(result).toJson(QJsonDocument::Compact);
        if (!result.value(QStringLiteral("ok")).toBool())
            qWarning("Native WebView: profile operation failed");
        if (payload.size() > MEGLER_UI_MAX_PAYLOAD_BYTES) {
            qWarning("Native WebView: profile result exceeds transport limit");
            payload = "{\"ok\":false}";
        }
        if (!QMetaObject::invokeMethod(self.data(), "deliverNativeWebViewProfileResult", Qt::QueuedConnection,
                                      Q_ARG(int, id), Q_ARG(int, epoch),
                                      Q_ARG(QString, QString::fromUtf8(payload))))
            qWarning("Native WebView: profile result could not be queued");
    });
    return true;
}

bool PreviewPlayer::nativeWebViewProfileResult(int id, const QString &reply)
{
    const QByteArray bytes = reply.toUtf8();
    return id > 0 && bytes.size() <= MEGLER_UI_MAX_PAYLOAD_BYTES
            && megler_webview_profile_result(id, bytes.constData());
}

void PreviewPlayer::resetNativeWebViewProfileRequests()
{
    m_nativeWebViewProfileEpoch = m_nativeWebViewProfileEpoch == 2147483647 ? 1 : m_nativeWebViewProfileEpoch + 1;
}

void PreviewPlayer::deliverNativeWebViewProfileResult(int id, int epoch, const QString &reply)
{
    if (epoch == m_nativeWebViewProfileEpoch) nativeWebViewProfileResult(id, reply);
}

bool PreviewPlayer::attachNativeTextInput(QObject *editor, int id, const QVariantMap &state)
{
    if (!editor || id <= 0) return false;
    if (m_nativeTextInput && m_nativeTextInput->id() == id) return m_nativeTextInput->owns(editor);
    m_nativeTextInput.reset(new NativeTextInput(editor, id, QJsonObject::fromVariantMap(state),
        [this, id](const QString &payload) { return nativeUiTextAction(id, payload); },
        [this, id](int action, int value) { nativeUiAction(id, action, value); },
        [this, id]() { nativeUiAction(id, MEGLER_UI_FAILED, 0); }, this));
    return true;
}

void PreviewPlayer::nativeTextImeAction(int id)
{
    if (m_nativeTextInput && m_nativeTextInput->id() == id) m_nativeTextInput->imeAction();
}

bool PreviewPlayer::deferNativeTextAction(int id, int action, int value)
{
    return action != MEGLER_UI_FAILED && m_nativeTextInput && m_nativeTextInput->id() == id
            && m_nativeTextInput->finish(action, value);
}

void PreviewPlayer::updateNativeTextInput(int operation, int id, const QString &payload)
{
    if (!m_nativeTextInput || m_nativeTextInput->id() != id) return;
    if (operation == MEGLER_UI_CLOSE) {
        if (m_nativeTextInput->pending()) qWarning("ACL native-ime: Android closed editor with pending input");
        m_nativeTextInput.reset();
    } else if (operation == MEGLER_UI_UPDATE) {
        const QJsonDocument model = QJsonDocument::fromJson(payload.toUtf8());
        if (model.isObject()) m_nativeTextInput->update(model.object().value(QStringLiteral("editor")).toObject());
    }
}

void PreviewPlayer::drainNativeUiActions()
{
    if (!m_running || m_closing || !megler_running()) {
        if (!m_nativeUiActions.isEmpty()) qWarning("Native UI actions abandoned because the Android app stopped");
        m_nativeUiActions.clear();
        m_nativeUiActionTimer->stop();
        return;
    }
    while (!m_nativeUiActions.isEmpty()) {
        const NativeUiAction &item = m_nativeUiActions.head();
        const bool accepted = item.action == 5 ? megler_ui_text_action(item.id, item.payload.toUtf8().constData())
                                              : megler_ui_action(item.id, item.action, item.value);
        if (!accepted) {
            if (!m_nativeUiActionTimer->isActive()) {
                qWarning("Native UI action queue is busy; retrying delivery");
                m_nativeUiActionTimer->start();
            }
            return;
        }
        m_nativeUiActions.dequeue();
    }
    m_nativeUiActionTimer->stop();
}

void PreviewPlayer::nativeUiClosed(int id)
{
    if (m_nativeTextInput && m_nativeTextInput->id() == id) m_nativeTextInput.reset();
    if (m_nativeUiId.testAndSetOrdered(id, 0)) return;
    if (m_nativeAppBarId.testAndSetOrdered(id, 0)) return;
    QMutexLocker lock(&m_nativeUiMutex);
    if (m_nativeWebViewIds.remove(id)) return;
    if (!m_nativeToastIds.remove(id)) qWarning("Native UI closure has a stale request id");
}

bool MEGLER_CB PreviewPlayer::requestNativeUi(void *user, int operation, int id, const char *payload)
{
    PreviewPlayer *self = static_cast<PreviewPlayer *>(user);
    QMutexLocker lock(&self->m_nativeUiMutex);
    if (operation == MEGLER_UI_WEBVIEW_PROFILE_REQUEST)
        return self->m_nativeUiReady.loadAcquire() && QMetaObject::invokeMethod(self, "dispatchNativeUiRequest",
                Qt::QueuedConnection, Q_ARG(int, operation), Q_ARG(int, id),
                Q_ARG(QString, QString::fromUtf8(payload)));
    const bool toast = operation == MEGLER_UI_TOAST_OPEN || operation == MEGLER_UI_TOAST_CLOSE;
    const bool appbar = operation == MEGLER_UI_APPBAR_OPEN || operation == MEGLER_UI_APPBAR_UPDATE
                        || operation == MEGLER_UI_APPBAR_CLOSE;
    const bool webview = operation == MEGLER_UI_WEBVIEW_OPEN || operation == MEGLER_UI_WEBVIEW_UPDATE
                         || operation == MEGLER_UI_WEBVIEW_CLOSE;
    if (!self->m_nativeUiReady.loadAcquire()) {
        if (operation != MEGLER_UI_CLOSE && operation != MEGLER_UI_TOAST_CLOSE
                && operation != MEGLER_UI_APPBAR_CLOSE && operation != MEGLER_UI_WEBVIEW_CLOSE) return false;
        if (toast) self->m_nativeToastIds.remove(id);
        else if (appbar) self->m_nativeAppBarId.testAndSetOrdered(id, 0);
        else if (webview) self->m_nativeWebViewIds.remove(id);
        else self->m_nativeUiId.testAndSetOrdered(id, 0);
        return true;
    }
    if (operation == MEGLER_UI_WEBVIEW_OPEN) {
        if (self->m_nativeWebViewIds.contains(id)) return false;
        self->m_nativeWebViewIds.insert(id);
    } else if (operation == MEGLER_UI_WEBVIEW_UPDATE) {
        if (!self->m_nativeWebViewIds.contains(id)) return false;
    } else if (operation == MEGLER_UI_WEBVIEW_CLOSE) {
        if (!self->m_nativeWebViewIds.contains(id)) return true;
    } else if (operation == MEGLER_UI_TOAST_OPEN) {
        if (self->m_nativeToastIds.size() >= 64 || self->m_nativeToastIds.contains(id)) return false;
        self->m_nativeToastIds.insert(id);
    } else if (operation == MEGLER_UI_TOAST_CLOSE) {
        if (!self->m_nativeToastIds.contains(id)) return true;
    } else if (operation == MEGLER_UI_APPBAR_OPEN) {
        if (!self->m_nativeAppBarId.testAndSetOrdered(0, id)) return false;
    } else if (appbar) {
        if (self->m_nativeAppBarId.loadAcquire() != id) return operation == MEGLER_UI_APPBAR_CLOSE;
    } else if (operation == MEGLER_UI_OPEN) {
        if (!self->m_nativeUiId.testAndSetOrdered(0, id)) return false;
    } else if (self->m_nativeUiId.loadAcquire() != id) {
        return operation == MEGLER_UI_CLOSE;
    }
    const bool queued = QMetaObject::invokeMethod(self, "dispatchNativeUiRequest", Qt::QueuedConnection,
                                                  Q_ARG(int, operation), Q_ARG(int, id),
                                                  Q_ARG(QString, QString::fromUtf8(payload)));
    if (!queued && operation == MEGLER_UI_OPEN) self->m_nativeUiId.testAndSetOrdered(id, 0);
    if (!queued && operation == MEGLER_UI_APPBAR_OPEN) self->m_nativeAppBarId.testAndSetOrdered(id, 0);
    if (!queued && operation == MEGLER_UI_TOAST_OPEN) self->m_nativeToastIds.remove(id);
    if (!queued && operation == MEGLER_UI_WEBVIEW_OPEN) self->m_nativeWebViewIds.remove(id);
    return queued;
}

void PreviewPlayer::dispatchNativeUiRequest(int operation, int id, const QString &payload)
{
    if (!m_nativeUiReady.loadAcquire()) return;
    if (operation == MEGLER_UI_WEBVIEW_PROFILE_REQUEST) {
        emit nativeUiRequest(operation, id, payload);
        return;
    }
    if (operation == MEGLER_UI_TOAST_OPEN || operation == MEGLER_UI_TOAST_CLOSE) {
        QMutexLocker lock(&m_nativeUiMutex);
        if (!m_nativeToastIds.contains(id)) return;
    } else if (operation == MEGLER_UI_WEBVIEW_OPEN || operation == MEGLER_UI_WEBVIEW_UPDATE
               || operation == MEGLER_UI_WEBVIEW_CLOSE) {
        QMutexLocker lock(&m_nativeUiMutex);
        if (!m_nativeWebViewIds.contains(id)) return;
    } else if (operation == MEGLER_UI_APPBAR_OPEN || operation == MEGLER_UI_APPBAR_UPDATE
               || operation == MEGLER_UI_APPBAR_CLOSE) {
        if (m_nativeAppBarId.loadAcquire() != id) return;
    } else if (m_nativeUiId.loadAcquire() != id) return;
    updateNativeTextInput(operation, id, payload);
    emit nativeUiRequest(operation, id, payload);
}

bool PreviewPlayer::setNativeWebViewItem(int id, QQuickItem *browser)
{
    if (browser && m_nativeWebViews.value(id) == browser) return true;
    if (browser && (!nativeWebViewGpuCheck() || !nativeWebViewGpuCheck()(browser))) {
        qWarning("Native WebView: accelerated rendering unavailable");
        return false;
    }
    if (browser) {
        m_nativeWebViews.insert(id, browser);
        if (!m_nativeWebViewInputs.value(id)) {
            const QPointer<PreviewPlayer> self(this);
            m_nativeWebViewInputs.insert(id, new NativeWebViewInput(browser, [self, id](const QJsonObject &state) {
                if (!self) return;
                const QString payload = QString::fromUtf8(QJsonDocument(state).toJson(QJsonDocument::Compact));
                if (!self->nativeUiTextAction(id, payload))
                    qWarning("Native WebView: editor state could not be delivered");
            }));
        }
    } else {
        delete m_nativeWebViewInputs.take(id).data();
        m_nativeWebViews.remove(id);
    }
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    if (m_nativeSceneComposition) m_nativeSceneComposition->setWebViewItem(id, browser);
#endif
    if (browser) qInfo("Native WebView: accelerated browser attached");
    return true;
}

QObject *PreviewPlayer::nativeWebViewInputSourceFor(int id)
{
    QQuickItem *browser = m_nativeWebViews.value(id);
    QObject *source = browser && ::nativeWebViewInputSource() ? ::nativeWebViewInputSource()(browser) : nullptr;
    // QML must not adopt a browser-owned extension returned by a Q_INVOKABLE.
    if (source) QQmlEngine::setObjectOwnership(source, QQmlEngine::CppOwnership);
    return source;
}

bool PreviewPlayer::nativeWebViewInput(int id, const QVariantMap &command)
{
    NativeWebViewInput *input = m_nativeWebViewInputs.value(id);
    if (input && input->send(QJsonObject::fromVariantMap(command))) return true;
    qWarning("Native WebView: input rejected for an inactive or changed editor");
    if (input) input->refresh();
    return false;
}

bool PreviewPlayer::nativeWebViewTouch(int id, const QString &phase, int pointer, qreal x, qreal y)
{
    if (id <= 0 || pointer < 0 || pointer > 31 ||
        !std::isfinite(double(x)) || !std::isfinite(double(y)))
        return false;

    NativeWebViewTouchPhase nativePhase;
    if (phase == QStringLiteral("press")) nativePhase = NativeWebViewTouchPhase::Press;
    else if (phase == QStringLiteral("move")) nativePhase = NativeWebViewTouchPhase::Move;
    else if (phase == QStringLiteral("release")) nativePhase = NativeWebViewTouchPhase::Release;
    else if (phase == QStringLiteral("cancel")) nativePhase = NativeWebViewTouchPhase::Cancelled;
    else return false;

    NativeWebViewTouchSender sender = nativeWebViewTouchSender();
    QQuickItem *browser = m_nativeWebViews.value(id);
    return sender && browser && sender(browser, nativePhase, pointer, double(x), double(y));
}

bool PreviewPlayer::nativeWebViewWheel(int id, qreal x, qreal y, qreal vertical, qreal horizontal)
{
    QQuickItem *browser = m_nativeWebViews.value(id);
    NativeWebViewWheelSender sender = nativeWebViewWheelSender();
    return browser && sender && browser->contains(QPointF(x, y)) &&
            qAbs(vertical) <= 100000 && qAbs(horizontal) <= 100000 &&
            sender(browser, x, y, vertical, horizontal);
}

void PreviewPlayer::nativeWebViewInputState(int id, bool visible)
{
    if (m_nativeWebViewInputs.value(id)) m_nativeWebViewInputs.value(id)->setVisible(visible);
}

void PreviewPlayer::nativeWebViewInputRefresh(int id)
{
    if (m_nativeWebViewInputs.value(id)) m_nativeWebViewInputs.value(id)->refresh();
}

static void MEGLER_CB receiveNativeWebViewReply(void *user, const char *reply)
{
    *static_cast<QString *>(user) = QString::fromUtf8(reply);
}

QString PreviewPlayer::nativeWebViewCall(int id, const QString &request)
{
    const QByteArray payload = request.toUtf8();
    if (id <= 0 || payload.isEmpty() || payload.size() > MEGLER_UI_MAX_PAYLOAD_BYTES)
        return QString();
    const QJsonDocument call = QJsonDocument::fromJson(payload);
    if (!call.isObject() || call.object().value(QStringLiteral("sessionId")).toInt(-1) != id) {
        qWarning("Native WebView: bridge request does not belong to this browser");
        return QString();
    }
    {
        QMutexLocker lock(&m_nativeUiMutex);
        if (!m_running || m_closing || !m_nativeWebViewIds.contains(id)) return QString();
    }
    QString reply;
    bool succeeded = false;
    QEventLoop loop;
    QPointer<PreviewPlayer> self(this);
    // App callbacks can synchronously ask the Qt host for cookies/settings.
    std::thread worker([&]() {
        succeeded = megler_webview_call(payload.constData(), 5000, receiveNativeWebViewReply, &reply);
        QMetaObject::invokeMethod(&loop, "quit", Qt::QueuedConnection);
    });
    loop.exec();
    worker.join();
    if (!self || !succeeded) return QString();
    QMutexLocker lock(&m_nativeUiMutex);
    return m_nativeWebViewIds.contains(id) ? reply : QString();
}

void PreviewPlayer::setInstallHost(InstallRequestHost *host)
{
    m_installHost = host;
    if (!m_hasSystemHost)
        m_appsDirUtf8 = host ? host->appsDir().toUtf8() : QByteArray();
}

void PreviewPlayer::setSystemHost(const megler_system_host &host, const QString &appsDir)
{
    m_systemHost = host;
    m_hasSystemHost = true;
    m_appsDirUtf8 = appsDir.toUtf8();
}

void PreviewPlayer::setKeyboard(PreviewKeyboard *keyboard)
{
    m_keyboard = keyboard;
    if (m_keyboard) m_keyboard->setSurface(m_surface, QSize(m_surfaceWidth, m_surfaceHeight));
}

void PreviewPlayer::setRemoteKeyboard(const megler_keyboard_host &keyboard)
{
    m_remoteKeyboard = keyboard;
    m_hasRemoteKeyboard = true;
}

void PreviewPlayer::setSurface(PreviewSurface *surface)
{
    if (m_surface != surface && m_orientationFramePending)
        expectOrientationFrame(m_orientationSurfaceSequence);
    m_surface = surface;
    if (m_keyboard) m_keyboard->setSurface(surface, QSize(m_surfaceWidth, m_surfaceHeight));
}

void PreviewPlayer::setNativeSceneFrame(const QVariantList &commands, int width, int height)
{
    if (width <= 0 || height <= 0)
        return;
    const bool wasAvailable = m_nativeSceneAvailable;
    m_nativeSceneCommands = commands;
    m_nativeSceneWidth = width;
    m_nativeSceneHeight = height;
    m_nativeSceneAvailable = true;
    {
        NativeSceneTimedScope timing(NativeSceneTimings::Publish);
        emit nativeSceneChanged();
    }
    if (!wasAvailable)
        emit statusChanged();
}

bool PreviewPlayer::nativeSceneReadyForSynchronization() const
{
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    return m_nativeSceneAvailable && m_nativeSceneComposition && m_surface &&
        m_nativeSceneComposition->window() &&
        m_nativeSceneComposition->window() == m_surface->window() &&
        m_nativeSceneComposition->isVisible() &&
        m_nativeSceneWidth > 0 && m_nativeSceneHeight > 0 &&
        m_nativeSceneWidth == m_surfaceWidth && m_nativeSceneHeight == m_surfaceHeight &&
        m_nativeSceneComposition->width() > 0 && m_nativeSceneComposition->height() > 0;
#else
    return false;
#endif
}

bool PreviewPlayer::queueNativeSceneFrame(const QVariantList &commands, int width, int height)
{
    bool enqueue = false;
    {
        QMutexLocker lock(&m_nativeSceneMutex);
        m_pendingNativeSceneCommands = commands;
        m_pendingNativeSceneWidth = width;
        m_pendingNativeSceneHeight = height;
        if (!m_nativeSceneUpdateQueued) {
            m_nativeSceneUpdateQueued = true;
            enqueue = true;
        }
    }
    if (!enqueue)
        return true;
    if (QMetaObject::invokeMethod(this, "publishNativeSceneFrame", Qt::QueuedConnection))
        return true;
    QMutexLocker lock(&m_nativeSceneMutex);
    m_nativeSceneUpdateQueued = false;
    return false;
}

void PreviewPlayer::publishNativeSceneFrame()
{
    QVariantList commands;
    int width = 0;
    int height = 0;
    {
        QMutexLocker lock(&m_nativeSceneMutex);
        commands = m_pendingNativeSceneCommands;
        width = m_pendingNativeSceneWidth;
        height = m_pendingNativeSceneHeight;
        m_nativeSceneUpdateQueued = false;
    }
    setNativeSceneFrame(commands, width, height);
}

#ifdef MG_EXPERIMENTAL_GPU_CANVAS
void PreviewPlayer::attachNativeSceneComposition(QObject *item)
{
    PreviewSceneComposition *composition = qobject_cast<PreviewSceneComposition *>(item);
    if (!composition) {
        qWarning("Native scene could not attach its composition item");
        return;
    }
    m_nativeSceneComposition = composition;
    for (auto it = m_nativeWebViews.constBegin(); it != m_nativeWebViews.constEnd(); ++it)
        composition->setWebViewItem(it.key(), it.value());
    if (m_nativeSceneAvailable)
        composition->setFrame(m_nativeTypedSceneCommands);
}

void PreviewPlayer::detachNativeSceneComposition(QObject *item)
{
    if (m_nativeSceneComposition == item)
        m_nativeSceneComposition.clear();
}

QQuickItem *PreviewPlayer::nativeSceneCaptureItem() const
{
    return m_nativeSceneComposition.data();
}

void PreviewPlayer::holdNativeScene(int generation)
{
    QMutexLocker lock(&m_nativeSceneMutex);
    if (!m_nativeSceneHoldCount)
        m_nativeSceneHoldGeneration = generation;
    ++m_nativeSceneHoldCount;
}

void PreviewPlayer::releaseNativeSceneHold()
{
    bool enqueue = false;
    {
        QMutexLocker lock(&m_nativeSceneMutex);
        if (!m_nativeSceneHoldCount) return;
        if (--m_nativeSceneHoldCount || !m_nativeSceneHoldPending) return;
        m_pendingNativeTypedSceneCommands = m_heldNativeTypedSceneCommands;
        m_pendingNativeSceneWidth = m_heldNativeSceneWidth;
        m_pendingNativeSceneHeight = m_heldNativeSceneHeight;
        m_pendingNativeSceneGeneration = m_heldNativeSceneGeneration;
        m_pendingNativeSceneSurfaceSequence = m_heldNativeSceneSurfaceSequence;
        m_pendingNativeSceneExternalRevision = m_heldNativeSceneExternalRevision;
        m_heldNativeTypedSceneCommands.clear();
        m_nativeSceneHoldPending = false;
        if (!m_nativeSceneUpdateQueued) {
            m_nativeSceneUpdateQueued = true;
            enqueue = true;
        }
    }
    if (enqueue && !QMetaObject::invokeMethod(this, "publishNativeTypedSceneFrame", Qt::QueuedConnection)) {
        QMutexLocker lock(&m_nativeSceneMutex);
        m_nativeSceneUpdateQueued = false;
        qWarning("Cannot schedule held native scene publication.");
    }
}

bool PreviewPlayer::queueNativeTypedSceneFrame(const PreviewSceneFrame &commands, int width, int height)
{
    const int generation = megler_current_activity_frame();
    const quint64 surfaceSequence = mg_java_gfx_presented_surface_sequence();
    quint64 externalRevision;
    {
        QMutexLocker lock(&m_frameMutex);
        externalRevision = m_externalFrameRevision;
    }
    bool enqueue = false;
    {
        QMutexLocker lock(&m_nativeSceneMutex);
        if (m_nativeSceneHoldCount && generation != m_nativeSceneHoldGeneration) {
            m_heldNativeTypedSceneCommands = commands;
            m_heldNativeSceneWidth = width;
            m_heldNativeSceneHeight = height;
            m_heldNativeSceneGeneration = generation;
            m_heldNativeSceneSurfaceSequence = surfaceSequence;
            m_heldNativeSceneExternalRevision = externalRevision;
            m_nativeSceneHoldPending = true;
            return true;
        }
        m_pendingNativeTypedSceneCommands = commands;
        m_pendingNativeSceneWidth = width;
        m_pendingNativeSceneHeight = height;
        m_pendingNativeSceneGeneration = generation;
        m_pendingNativeSceneSurfaceSequence = surfaceSequence;
        m_pendingNativeSceneExternalRevision = externalRevision;
        if (!m_nativeSceneUpdateQueued) {
            m_nativeSceneUpdateQueued = true;
            enqueue = true;
        }
    }
    if (!enqueue)
        return true;
    if (QMetaObject::invokeMethod(this, "publishNativeTypedSceneFrame", Qt::QueuedConnection))
        return true;
    QMutexLocker lock(&m_nativeSceneMutex);
    m_nativeSceneUpdateQueued = false;
    return false;
}

void PreviewPlayer::publishNativeTypedSceneFrame()
{
    PreviewSceneFrame commands;
    int width = 0;
    int height = 0;
    int generation = 0;
    quint64 surfaceSequence = 0;
    quint64 externalRevision = 0;
    {
        QMutexLocker lock(&m_nativeSceneMutex);
        if (m_nativeSceneHoldCount &&
            m_pendingNativeSceneGeneration != m_nativeSceneHoldGeneration) {
            m_heldNativeTypedSceneCommands = m_pendingNativeTypedSceneCommands;
            m_heldNativeSceneWidth = m_pendingNativeSceneWidth;
            m_heldNativeSceneHeight = m_pendingNativeSceneHeight;
            m_heldNativeSceneGeneration = m_pendingNativeSceneGeneration;
            m_heldNativeSceneSurfaceSequence = m_pendingNativeSceneSurfaceSequence;
            m_heldNativeSceneExternalRevision = m_pendingNativeSceneExternalRevision;
            m_nativeSceneHoldPending = true;
            m_nativeSceneUpdateQueued = false;
            return;
        }
        commands = m_pendingNativeTypedSceneCommands;
        width = m_pendingNativeSceneWidth;
        height = m_pendingNativeSceneHeight;
        generation = m_pendingNativeSceneGeneration;
        surfaceSequence = m_pendingNativeSceneSurfaceSequence;
        externalRevision = m_pendingNativeSceneExternalRevision;
        m_nativeSceneUpdateQueued = false;
    }
    if (width <= 0 || height <= 0) return;
    {
        QMutexLocker lock(&m_frameMutex);
        if (!m_remoteNativeSceneRequested && generation && generation != m_activityFrameGeneration)
            return;
    }
    m_nativeBaseSceneCommands = commands;
    m_nativeBaseSceneWidth = width;
    m_nativeBaseSceneHeight = height;
    m_nativeBaseSceneGeneration = generation;
    m_nativeBaseSurfaceSequence = surfaceSequence;
    rebuildSceneSurfaceLayers();
    {
        QMutexLocker lock(&m_frameMutex);
        ++m_nativeSceneRevision;
        m_sceneBackSize = QSize(width, height);
        m_presentedActivityGeneration = !m_externalFramesPending &&
            m_externalFrameRevision == externalRevision &&
            (m_remoteNativeSceneRequested || generation == m_activityFrameGeneration)
            ? generation : 0;
        m_backPreviewSource = m_presentedActivityGeneration ? SceneBackPreviewSource : NoBackPreviewSource;
        m_backPreviewIsCanvas = false;
        if (m_awaitingGestureFrame && (!generation || generation == m_activityFrameGeneration)) {
            if (!m_gestureFrameChanged) qInfo("Back preview: native scene frame after Back");
            m_gestureFrameChanged = true;
        }
    }
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    requestCurrentBackFrameCapture();
#endif
    emit frameChanged();
}

void PreviewPlayer::publishSceneSurfaceLayers()
{
    m_surfaceSceneUpdateQueued.storeRelease(0);
    quint64 revision;
    {
        QMutexLocker lock(&m_frameMutex);
        revision = m_externalFrameRevision;
    }
    if (!rebuildSceneSurfaceLayers()) return;
    {
        QMutexLocker lock(&m_frameMutex);
        ++m_nativeSceneRevision;
        m_sceneBackSize = QSize(m_nativeBaseSceneWidth, m_nativeBaseSceneHeight);
        m_presentedActivityGeneration = !m_externalFramesPending && m_externalFrameRevision == revision &&
            (m_remoteNativeSceneRequested || m_nativeBaseSceneGeneration == m_activityFrameGeneration)
            ? m_nativeBaseSceneGeneration : 0;
        m_backPreviewSource = m_presentedActivityGeneration ? SceneBackPreviewSource : NoBackPreviewSource;
        m_backPreviewIsCanvas = false;
        if (m_awaitingGestureFrame && (!m_nativeBaseSceneGeneration ||
                                       m_nativeBaseSceneGeneration == m_activityFrameGeneration))
            m_gestureFrameChanged = true;
    }
    emit frameChanged();
}

bool PreviewPlayer::rebuildSceneSurfaceLayers()
{
    if (m_nativeBaseSceneWidth <= 0 || m_nativeBaseSceneHeight <= 0) return false;
    {
        QMutexLocker lock(&m_frameMutex);
        if (!m_remoteNativeSceneRequested && m_nativeBaseSceneGeneration &&
            m_nativeBaseSceneGeneration != m_activityFrameGeneration)
            return false;
    }
    {
        QMutexLocker lock(&m_nativeSceneMutex);
        if (m_nativeSceneHoldCount && m_nativeBaseSceneGeneration != m_nativeSceneHoldGeneration)
            return false;
    }
    bool unsupported = false;
    int ignoredClears = 0;
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    const QVector<PreviewGpuState::SceneLayer> layers = m_gpuState->sceneLayers();
    const PreviewSceneFrame composed = PreviewSceneSurfaces::compose(
        m_nativeBaseSceneCommands, layers, m_nativeBaseSceneWidth,
        m_nativeBaseSceneHeight, &unsupported, &ignoredClears);
    if (m_orientationFramePending &&
        m_nativeBaseSurfaceSequence == m_orientationSurfaceSequence &&
        !PreviewSceneSurfaces::orientationTracked(layers, m_nativeBaseSceneWidth,
                                                 m_nativeBaseSceneHeight)) {
        qInfo("Orientation transition: untracked SurfaceView; keeping legacy presentation");
        cancelOrientationFrameWait();
    }
    const bool layersReady = !m_orientationFramePending ||
        m_nativeBaseSurfaceSequence != m_orientationSurfaceSequence ||
        PreviewSceneSurfaces::orientationReady(layers, m_nativeBaseSceneWidth,
                                               m_nativeBaseSceneHeight, m_nativeBaseSurfaceSequence);
    if (!layersReady && m_orientationLayerWaitLoggedSequence != m_orientationSurfaceSequence) {
        m_orientationLayerWaitLoggedSequence = m_orientationSurfaceSequence;
        qInfo("Orientation transition: waiting for SurfaceView frames");
    }
#else
    const QPainterPath noSurface;
    const PreviewSceneFrame composed = PreviewSceneSurfaces::applyClears(
        m_nativeBaseSceneCommands, &unsupported, &noSurface, &ignoredClears);
#endif
    if (ignoredClears > 0) {
        static QAtomicInt logged = Q_BASIC_ATOMIC_INITIALIZER(0);
        if (logged.testAndSetOrdered(0, 1))
            qInfo("Native scene SurfaceView: clear outside SurfaceView kept app drawing");
    }
    if (unsupported != m_surfaceClipUnsupported) {
        m_surfaceClipUnsupported = unsupported;
        if (unsupported)
            qWarning("Native scene SurfaceView: unsupported partial control clipping");
        else
            qInfo("Native scene SurfaceView: control clipping supported again");
    }
    setNativeTypedSceneFrame(composed, m_nativeBaseSceneWidth, m_nativeBaseSceneHeight,
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
                             layersReady ? m_nativeBaseSurfaceSequence : 0);
#else
                             m_nativeBaseSurfaceSequence);
#endif
    return true;
}

void PreviewPlayer::setNativeTypedSceneFrame(const PreviewSceneFrame &commands, int width, int height,
                                             quint64 surfaceSequence)
{
    if (width <= 0 || height <= 0) return;
    const bool wasAvailable = m_nativeSceneAvailable;
    m_nativeTypedSceneCommands = commands;
    m_nativeSceneWidth = width;
    m_nativeSceneHeight = height;
    m_nativeSceneSurfaceSequence = surfaceSequence;
    m_nativeSceneAvailable = true;
    {
        NativeSceneTimedScope timing(NativeSceneTimings::Publish);
        if (m_nativeSceneComposition) {
            m_nativeSceneComposition->setFrame(commands);
            NativeSceneTimings::instance().scenePublished(commands.size());
        }
        emit nativeSceneChanged();
    }
    acceptOrientationFrame(surfaceSequence, width, height, true);
    if (!wasAvailable)
        emit statusChanged();
}

void PreviewPlayer::clearNativeTypedSceneFrame()
{
    m_nativeBaseSceneCommands.clear();
    m_nativeBaseSceneWidth = m_nativeBaseSceneHeight = m_nativeBaseSceneGeneration = 0;
    m_nativeBaseSurfaceSequence = 0;
    m_nativeSceneSurfaceSequence = 0;
    if (!m_nativeSceneAvailable && m_nativeTypedSceneCommands.isEmpty()) return;
    m_nativeTypedSceneCommands.clear();
    m_nativeSceneWidth = 0;
    m_nativeSceneHeight = 0;
    m_nativeSceneAvailable = false;
    if (m_nativeSceneComposition) m_nativeSceneComposition->setFrame(PreviewSceneFrame());
    emit nativeSceneChanged();
    emit statusChanged();
}
#endif

void PreviewPlayer::beginOrientationFrameWait()
{
    bool untracked = false;
    if (!usesNativeSceneRenderer()) {
        QMutexLocker lock(&m_frameMutex);
        untracked = !m_frame.isNull() && !m_frameSurfaceSequence;
    }
#if defined(MG_EXPERIMENTAL_GPU_CANVAS) && defined(MG_EXPERIMENTAL_GPU_COMPOSITION)
    else {
        untracked = !PreviewSceneSurfaces::orientationTracked(
            m_gpuState->sceneLayers(), m_nativeBaseSceneWidth, m_nativeBaseSceneHeight);
    }
#endif
    if (untracked) {
        qInfo("Orientation transition: untracked renderer; keeping legacy presentation");
        cancelOrientationFrameWait();
        return;
    }
    expectOrientationFrame(0);
    if (m_orientationFramePending) return;
    m_orientationFramePending = true;
    qInfo("Orientation transition: waiting for new frame");
    emit orientationFramePendingChanged();
}

void PreviewPlayer::cancelOrientationFrameWait()
{
    expectOrientationFrame(0);
    if (!m_orientationFramePending) return;
    m_orientationFramePending = false;
    emit orientationFramePendingChanged();
}

void PreviewPlayer::expectOrientationFrame(quint64 sequence)
{
    ++m_orientationWaitSerial;
    disconnect(m_orientationSyncConnection);
    disconnect(m_orientationSwapConnection);
    m_orientationSyncConnection = QMetaObject::Connection();
    m_orientationSwapConnection = QMetaObject::Connection();
    m_orientationSurfaceSequence = sequence;
}

quint64 PreviewPlayer::frameSurfaceSequence(const QImage &frame) const
{
    QMutexLocker lock(&m_frameMutex);
    return !frame.isNull() && frame.cacheKey() == m_frame.cacheKey()
        ? m_frameSurfaceSequence : 0;
}

quint64 PreviewPlayer::coreSurfaceSequence() const
{
    mg_surface surface;
    mg_run_surface(&surface);
    return quint64(surface.seq) + 1;
}

void PreviewPlayer::acceptOrientationFrame(quint64 sequence, int width, int height, bool nativeScene)
{
    if (!m_orientationFramePending || !m_orientationSurfaceSequence)
        return;
    if (nativeScene != usesNativeSceneRenderer())
        return;
    if (sequence != m_orientationSurfaceSequence ||
        width != m_surfaceWidth || height != m_surfaceHeight) {
        if (m_orientationSyncConnection)
            expectOrientationFrame(m_orientationSurfaceSequence);
        return;
    }
    if (m_orientationSyncConnection) {
        if (m_orientationCandidateNativeScene == nativeScene) return;
        expectOrientationFrame(sequence);
    }
    QQuickWindow *window = m_surface ? m_surface->window() : nullptr;
    if (!window) return;
    m_orientationCandidateNativeScene = nativeScene;
    const quint64 serial = m_orientationWaitSerial;
    const auto synchronized = std::make_shared<std::atomic_bool>(false);
    m_orientationSyncConnection = connect(window, &QQuickWindow::beforeSynchronizing, this,
        [this, serial, sequence, width, height, nativeScene, synchronized]() {
            synchronized->store(m_orientationFramePending && m_orientationWaitSerial == serial &&
                                m_orientationSurfaceSequence == sequence &&
                                usesNativeSceneRenderer() == nativeScene &&
                                m_surfaceWidth == width && m_surfaceHeight == height,
                                std::memory_order_release);
        }, Qt::DirectConnection);
    m_orientationSwapConnection = connect(window, &QQuickWindow::frameSwapped, this,
        [this, serial, synchronized]() {
            if (synchronized->exchange(false, std::memory_order_acq_rel) &&
                !QMetaObject::invokeMethod(this, "orientationFrameSwapped", Qt::QueuedConnection,
                                           Q_ARG(qulonglong, serial)))
                qWarning("Orientation transition: cannot report presented frame");
        }, Qt::DirectConnection);
    window->update();
}

void PreviewPlayer::orientationFrameSwapped(qulonglong serial)
{
    if (!m_orientationFramePending || serial != m_orientationWaitSerial) return;
    expectOrientationFrame(0);
    m_orientationFramePending = false;
    qInfo("Orientation transition: new frame ready");
    emit orientationFramePendingChanged();
}

void PreviewPlayer::setViewport(qreal width, qreal height, qreal pixelRatio, int rotation)
{
    if (width <= 0 || height <= 0 || pixelRatio <= 0) return;
    if (rotation < -1 || rotation > 3) {
        qWarning() << "Invalid Android viewport rotation:" << rotation;
        return;
    }
    if (rotation < 0) rotation = m_displayRotation;
    // Android display density does not change when the application window is resized.
    const PreviewViewport viewport = previewViewport(width, height, pixelRatio, m_renderCap,
                                                     m_running && m_hasViewport ? m_density : 0);
    const int surfaceWidth = viewport.pixels.width();
    const int surfaceHeight = viewport.pixels.height();
    const int density = viewport.density;
    m_hasViewport = true;
    if (surfaceWidth == m_surfaceWidth && surfaceHeight == m_surfaceHeight &&
        density == m_density && rotation == m_displayRotation) {
        if (m_orientationFramePending && !m_orientationSurfaceSequence && m_running && !m_closing &&
            mg_run_request_surface_frame())
            expectOrientationFrame(coreSurfaceSequence());
        return;
    }
    invalidateBackPreview();
    {
        QMutexLocker lock(&m_frameMutex);
        m_backPreviewViewport = QSize(surfaceWidth, surfaceHeight);
    }
    m_surfaceWidth = surfaceWidth;
    m_surfaceHeight = surfaceHeight;
    m_density = density;
    m_displayRotation = rotation;
    if (m_keyboard) m_keyboard->setSurface(m_surface, QSize(surfaceWidth, surfaceHeight));
    if (m_running && !m_closing) {
        megler_set_surface(surfaceWidth, surfaceHeight, density, m_displayRotation);
        if (m_orientationFramePending)
            expectOrientationFrame(coreSurfaceSequence());
    }
}

void PreviewPlayer::setDisplayRotation(int rotation)
{
    if (rotation < 0 || rotation > 3) {
        qWarning() << "Invalid Android display rotation:" << rotation;
        return;
    }
    if (m_displayRotation == rotation) return;
    invalidateBackPreview();
    m_displayRotation = rotation;
    if (m_running && !m_closing)
        megler_set_surface(m_surfaceWidth, m_surfaceHeight, m_density, rotation);
}

void MEGLER_CB PreviewPlayer::presentPixels(void *user, const void *pixels, int width, int height, int stride)
{
    PreviewPlayer *self = static_cast<PreviewPlayer *>(user);
    self->submitPixels(pixels, width, height, stride);
}

bool PreviewPlayer::submitPixels(const void *pixels, int width, int height, int stride)
{
    QImage copy = previewCopyFrame(pixels, width, height, stride);
    if (copy.isNull()) return false;
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    m_gpuState->clear();
#endif
    QMutexLocker lock(&m_frameMutex);
    if (m_awaitingGestureFrame)
        m_gestureFrameChanged = (copy != m_gestureFrame);
    m_frame = copy;
    m_frameSurfaceSequence = mg_java_gfx_presented_surface_sequence();
    m_currentBackFrame = QImage();
    m_presentedActivityGeneration = m_externalFramesPending ? 0 : megler_current_activity_frame();
    m_backPreviewSource = m_presentedActivityGeneration ? CpuBackPreviewSource : NoBackPreviewSource;
    m_backPreviewIsCanvas = false;
    if (!m_presentedActivityGeneration) ++m_externalFrameRevision;
    if (!m_framePending) {
        m_framePending = true;
        QMetaObject::invokeMethod(this, "publishFrame", Qt::QueuedConnection);
    }
    return true;
}

#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
bool MEGLER_CB PreviewPlayer::presentRemoteGpuCanvas(void *user, uint32_t texture, int width, int height)
{
    PreviewPlayer *self = static_cast<PreviewPlayer *>(user);
    const bool transportAccepted = !self->m_remoteGpuCanvasFailed.loadAcquire() &&
        self->m_remoteGpuCanvasPresent &&
        self->m_remoteGpuCanvasPresent(self->m_remoteGpuCanvasUser, texture, width, height);
    if (!transportAccepted)
        self->m_remoteGpuCanvasFailed.storeRelease(1);
    if (self->m_remoteGpuCanvasFailed.loadAcquire()) {
        if (width <= 0 || height <= 0 || width > INT_MAX / 4 ||
            quint64(width) * quint64(height) > 8 * 1024 * 1024)
            return false;
        QOpenGLContext *context = QOpenGLContext::currentContext();
        if (!context || !context->isValid()) return false;
        QOpenGLFunctions *gl = context->functions();
        QImage pixels(width, height, QImage::Format_RGB32);
        if (pixels.isNull()) return false;
        QByteArray rgba(width * height * 4, char(0));
        for (int i = 0; i < 16 && gl->glGetError() != GL_NO_ERROR; ++i) {}
        GLint previousFramebuffer = 0;
        GLuint framebuffer = 0;
        gl->glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previousFramebuffer);
        gl->glGenFramebuffers(1, &framebuffer);
        if (!framebuffer) return false;
        gl->glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        gl->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        const bool complete = gl->glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        if (complete) {
            gl->glFinish();
            gl->glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        }
        const GLenum glError = gl->glGetError();
        gl->glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previousFramebuffer));
        gl->glDeleteFramebuffers(1, &framebuffer);
        if (!complete || glError != GL_NO_ERROR) return false;
        for (int y = 0; y < height; ++y) {
            const uchar *source = reinterpret_cast<const uchar *>(rgba.constData()) +
                                  (height - 1 - y) * width * 4;
            uchar *destination = pixels.scanLine(y);
            for (int x = 0; x < width; ++x) {
                destination[x * 4 + 0] = source[x * 4 + 2];
                destination[x * 4 + 1] = source[x * 4 + 1];
                destination[x * 4 + 2] = source[x * 4 + 0];
                destination[x * 4 + 3] = source[x * 4 + 3];
            }
        }
        return self->submitPixels(pixels.constBits(), width, height, pixels.bytesPerLine());
    }
    QImage placeholder(width, height, QImage::Format_RGB32);
    if (placeholder.isNull()) return false;
    placeholder.fill(Qt::black);
    {
        QMutexLocker lock(&self->m_frameMutex);
        self->m_frame = placeholder;
        self->m_frameSurfaceSequence = 0;
        self->m_presentedActivityGeneration = !self->m_externalFramesPending
            ? megler_current_activity_frame() : 0;
        self->m_backPreviewSource = self->m_presentedActivityGeneration
            ? GpuBackPreviewSource : NoBackPreviewSource;
        self->m_backPreviewIsCanvas = false;
        if (self->m_awaitingGestureFrame)
            self->m_gestureFrameChanged = true;
        if (!self->m_framePending) {
            self->m_framePending = true;
            QMetaObject::invokeMethod(self, "publishFrame", Qt::QueuedConnection);
        }
    }
    return true;
}

bool MEGLER_CB PreviewPlayer::releaseRemoteGpuCanvas(void *, uint32_t)
{
    return true;
}

bool MEGLER_CB PreviewPlayer::presentGpuCanvas(void *user, uint32_t texture, int width, int height)
{
    PreviewPlayer *self = static_cast<PreviewPlayer *>(user);
    QImage placeholder;
    quint64 externalRevision;
    {
        QMutexLocker lock(&self->m_frameMutex);
        externalRevision = self->m_externalFrameRevision;
        if (self->m_frame.size() != QSize(width, height)) {
            placeholder = QImage(width, height, QImage::Format_RGB32);
            if (placeholder.isNull())
                return false;
            placeholder.fill(Qt::black);
        }
    }
    if (!self->m_gpuState->presentCanvas(texture, width, height, self)) {
        static QAtomicInt warned = Q_BASIC_ATOMIC_INITIALIZER(0);
        if (warned.testAndSetOrdered(0, 1))
            qWarning("Experimental GPU Canvas presentation failed; using the CPU frame fallback");
        return false;
    }
    QMutexLocker lock(&self->m_frameMutex);
    if (!placeholder.isNull())
        self->m_frame = placeholder;
    self->m_frameSurfaceSequence = mg_java_gfx_presented_surface_sequence();
    self->m_presentedActivityGeneration = !self->m_externalFramesPending &&
        self->m_externalFrameRevision == externalRevision ? megler_current_activity_frame() : 0;
    self->m_backPreviewSource = self->m_presentedActivityGeneration ? GpuBackPreviewSource : NoBackPreviewSource;
    self->m_backPreviewIsCanvas = true;
    if (self->m_awaitingGestureFrame)
        self->m_gestureFrameChanged = true;
    if (!self->m_framePending) {
        self->m_framePending = true;
        QMetaObject::invokeMethod(self, "publishFrame", Qt::QueuedConnection);
    }
    return true;
}

bool MEGLER_CB PreviewPlayer::releaseGpuCanvas(void *user, uint32_t texture)
{
    PreviewPlayer *self = static_cast<PreviewPlayer *>(user);
    bool invalidated = false;
    const bool released = self->m_gpuState->releaseCanvasTexture(texture, self, [&]() {
        self->beginExternalFrame();
        invalidated = true;
    });
    if (invalidated) self->endExternalFrame();
    return released;
}
#endif

int MEGLER_CB PreviewPlayer::presentEglWindow(void *user, void *display, void *surface, int width, int height)
{
    PreviewPlayer *self = static_cast<PreviewPlayer *>(user);
    QMutexLocker submitLock(&self->m_nativeWindowSubmitMutex);
    const quint64 surfaceSequence = mg_egl_presented_surface_sequence();
    // Another native frame can finish while this one waits for the submit lock.
    if (surfaceSequence && surfaceSequence != self->coreSurfaceSequence())
        return 1;
    self->beginExternalFrame();
    const int result = self->m_gpuState->submit(display, surface, width, height, self);
    self->endExternalFrame();
    self->queueFrameCaptureResult();
    if (result != 1) {
        static QAtomicInt warned = Q_BASIC_ATOMIC_INITIALIZER(0);
        if (result == 0 && warned.testAndSetOrdered(0, 1)) {
            const QString reason = self->m_gpuState->lastFailure();
            qWarning().noquote() << "Experimental GPU presentation unavailable:"
                                 << (reason.isEmpty() ? QStringLiteral("unknown reason") : reason)
                                 << "; using CPU fallback";
        }
        return result;
    }
    {
        QMutexLocker lock(&self->m_frameMutex);
        if (self->m_frame.size() != QSize(width, height)) {
            self->m_frame = QImage(width, height, QImage::Format_RGB32);
            if (self->m_frame.isNull()) {
                lock.unlock();
                self->m_gpuState->clear();
                return 0;
            }
            self->m_frame.fill(Qt::black);
        }
        self->m_frameSurfaceSequence = surfaceSequence;
        if (!self->m_framePending) {
            self->m_framePending = true;
            QMetaObject::invokeMethod(self, "publishFrame", Qt::QueuedConnection);
        }
    }
    static QAtomicInt reported = Q_BASIC_ATOMIC_INITIALIZER(0);
    if (reported.testAndSetOrdered(0, 1))
        qInfo("Experimental GPU presentation active; Qt consumed an EGLImage");
    return 1;
}

int MEGLER_CB PreviewPlayer::presentEglLayer(void *user, int layer, void *display, void *surface, int width, int height)
{
    PreviewPlayer *self = static_cast<PreviewPlayer *>(user);
    self->beginExternalFrame();
    int result;
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    if (self->usesNativeSceneRenderer()) {
        if (self->m_gpuCanvas.nativeEglDisplay() != display) {
            qWarning("Native scene SurfaceView: EGL displays do not match");
            result = 0;
        } else {
            result = self->m_gpuState->submitScene(display, surface, width, height, layer,
                                                   mg_java_gl_presented_surface_sequence());
            static QAtomicInt logged = Q_BASIC_ATOMIC_INITIALIZER(0);
            if (result == PreviewGpuState::SceneFrameDropped) {
                static QAtomicInt dropped = Q_BASIC_ATOMIC_INITIALIZER(0);
                if (dropped.testAndSetOrdered(0, 1))
                    qInfo("Native scene SurfaceView: stale frame dropped; requesting another frame");
                self->endExternalFrame();
                self->queueFrameCaptureResult();
                return MEGLER_EGL_LAYER_FRAME_RETRY;
            }
            if (result > 0 && logged.testAndSetOrdered(0, 1))
                qInfo("Native scene SurfaceView: first GPU frame captured");
        }
    } else
#endif
        result = self->m_gpuState->submit(display, surface, width, height, self, layer);
    self->endExternalFrame();
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    if (result > 0 && self->usesNativeSceneRenderer() &&
        self->m_surfaceSceneUpdateQueued.testAndSetOrdered(0, 1) &&
        !QMetaObject::invokeMethod(self, "publishSceneSurfaceLayers", Qt::QueuedConnection)) {
        self->m_surfaceSceneUpdateQueued.storeRelease(0);
        qWarning("Native scene SurfaceView: could not schedule frame publication");
        result = 0;
    }
#endif
    if (result <= 0)
        qWarning().noquote() << "SurfaceView GPU frame rejected for layer" << layer
                             << ":" << self->m_gpuState->lastFailure();
    self->queueFrameCaptureResult();
    return result;
}

void PreviewPlayer::queueFrameCaptureResult()
{
    if (!m_gpuState->framePairCaptureReady() ||
        !m_frameCaptureResultQueued.testAndSetOrdered(0, 1))
        return;
    if (!QMetaObject::invokeMethod(this, "finishFrameCapture", Qt::QueuedConnection)) {
        m_frameCaptureResultQueued.storeRelease(0);
        qWarning("Could not schedule the diagnostic frame-pair export");
    }
}
#endif

void PreviewPlayer::finishFrameCapture()
{
    m_frameCaptureResultQueued.storeRelease(0);
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    PreviewGpuFrameCapture capture;
    if (!m_gpuState->takeFramePairCapture(&capture)) return;
    if (!m_frameCapturePending || capture.sequence != m_frameCaptureSequence) return;
    m_frameCapturePending = false;
    if (!ErrorLog::detailedCaptureEnabled()) {
        setFrameCaptureStatus(tr("Enable logging to capture diagnostic frames."));
        return;
    }
    if (!capture.failure.isEmpty()) {
        setFrameCaptureStatus(tr("Frame-pair capture unavailable: %1").arg(capture.failure));
        return;
    }
    if (capture.beforeTransfer.isNull() || capture.composedAfter.isNull()) {
        setFrameCaptureStatus(tr("Frame-pair capture unavailable: one of the image stages is empty."));
        return;
    }
    const QDateTime capturedAt = capture.capturedAt.isValid()
        ? capture.capturedAt : QDateTime::currentDateTimeUtc();
    QString savedDirectory;
    QString error;
    if (!PreviewFrameExport::savePair(
            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
            capture.sequence, capturedAt, capture.beforeTransfer, capture.composedAfter,
            QDateTime::currentDateTimeUtc(), &savedDirectory, &error)) {
        setFrameCaptureStatus(tr("Frame pair could not be saved: %1").arg(error));
        return;
    }
    setFrameCaptureStatus(
        tr("Saved to Documents/AndroidCompatibilityLayer-Frames/%1 (kept for up to 7 days).")
            .arg(QFileInfo(savedDirectory).fileName()));
#endif
}

#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
bool MEGLER_CB PreviewPlayer::presentEglViews(void *user, const void *pixels, int width, int height, int stride)
{
    PreviewPlayer *self = static_cast<PreviewPlayer *>(user);
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    if (self->usesNativeSceneRenderer()) {
        qWarning("Native scene SurfaceView: unexpected bitmap view frame rejected");
        return false;
    }
#endif
    self->beginExternalFrame();
    const bool accepted = self->m_gpuState->setViews(pixels, width, height, stride, self);
    self->endExternalFrame();
    if (!accepted) return false;
    QMutexLocker lock(&self->m_frameMutex);
    if (self->m_frame.size() != QSize(width, height)) {
        self->m_frame = QImage(width, height, QImage::Format_RGB32);
        if (self->m_frame.isNull()) {
            lock.unlock();
            self->m_gpuState->clear();
            return false;
        }
        self->m_frame.fill(Qt::black);
    }
    self->m_frameSurfaceSequence = mg_java_gfx_presented_surface_sequence();
    if (!self->m_framePending) {
        self->m_framePending = true;
        QMetaObject::invokeMethod(self, "publishFrame", Qt::QueuedConnection);
    }
    return true;
}

void MEGLER_CB PreviewPlayer::placeEglLayer(void *user, int layer, int x, int y, int width, int height, int flags)
{
    PreviewPlayer *self = static_cast<PreviewPlayer *>(user);
    self->beginExternalFrame();
    self->m_gpuState->place(layer, x, y, width, height, flags, self);
    self->endExternalFrame();
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    if (self->usesNativeSceneRenderer() && self->m_surfaceSceneUpdateQueued.testAndSetOrdered(0, 1) &&
        !QMetaObject::invokeMethod(self, "publishSceneSurfaceLayers", Qt::QueuedConnection)) {
        self->m_surfaceSceneUpdateQueued.storeRelease(0);
        qWarning("Native scene SurfaceView: could not schedule layer placement");
    }
#endif
}

void PreviewPlayer::requestGpuFrame()
{
    if (m_surface) m_surface->requestGpuFrame();
}
#endif

void PreviewPlayer::publishFrame()
{
    quint64 surfaceSequence;
    QSize frameSize;
    {
        QMutexLocker lock(&m_frameMutex);
        m_framePending = false;
        surfaceSequence = m_frameSurfaceSequence;
        frameSize = m_frame.size();
    }
    if (!surfaceSequence && !usesNativeSceneRenderer() && m_orientationFramePending) {
        qInfo("Orientation transition: untracked frame; keeping legacy presentation");
        cancelOrientationFrameWait();
    } else {
        acceptOrientationFrame(surfaceSequence, frameSize.width(), frameSize.height());
    }
    requestCurrentBackFrameCapture();
    emit backPreviewChanged();
    if (m_running && !m_closing && m_status != tr("Android app is running."))
        setStatus(tr("Android app is running."));
    emit frameChanged();
}

void MEGLER_CB PreviewPlayer::appExited(void *user, int status, const char *reason)
{
    PreviewPlayer *self = static_cast<PreviewPlayer *>(user);
    QMetaObject::invokeMethod(self, "ended", Qt::QueuedConnection,
                              Q_ARG(int, status), Q_ARG(QString, QString::fromUtf8(reason ? reason : "")));
}

void MEGLER_CB PreviewPlayer::windowAwakeRequested(void *user, bool requested)
{
    PreviewPlayer *self = static_cast<PreviewPlayer *>(user);
    if (!QMetaObject::invokeMethod(self, "applyWindowAwakeRequest", Qt::QueuedConnection,
                                   Q_ARG(bool, requested)))
        qWarning("ACL display: could not deliver screen-on request");
}

void PreviewPlayer::applyWindowAwakeRequest(bool requested)
{
    if (m_running && !m_closing) setScreenAwakeRequested(requested);
}

void PreviewPlayer::setScreenAwakeRequested(bool requested)
{
    if (m_screenAwakeRequested == requested) return;
    m_screenAwakeRequested = requested;
    qInfo("ACL display: Android window keep-screen-on %s", requested ? "requested" : "released");
    emit screenAwakeRequestedChanged();
}

void PreviewPlayer::ended(int status, const QString &reason)
{
    m_running = false;
    setScreenAwakeRequested(false);
    cancelOrientationFrameWait();
    emit pointerCapabilitiesChanged(false, false);
    if (m_shortcutTimer) m_shortcutTimer->stop();
    cancelCoverShortcut();
    m_coverShortcuts.clear();
    m_shortcutsGeneration = 0;
    emit coverShortcutsChanged();
    {
        CoverMediaBridge &bridge = coverMediaBridge();
        QMutexLocker lock(&bridge.mutex);
        if (bridge.player == this) bridge.player = nullptr;
    }
    m_mediaState = 0;
    m_mediaActions = 0;
    m_mediaTitle.clear();
    m_mediaArtist.clear();
    m_mediaArt.clear();
    emit mediaChanged();
    emit coverNotificationsChanged();
    auroraMicrophoneStop();
    invalidateBackPreview();
    if (m_activityFrameRegistered) {
        megler_set_activity_frame_observer(this, nullptr);
        m_activityFrameRegistered = false;
    }
    if (m_nativeUiHostRegistered) {
        megler_set_ui_host(this, nullptr);
        m_nativeUiHostRegistered = false;
    }
    emit nativeUiHostLost();
    // AppRunner's finally has closed the guest session before the exit callback.
    m_sharedMicrog.reset();
    m_exitStatus = status;
    if (m_picker) m_picker->stop();
    if (m_keyboard) m_keyboard->stop();
    if (!m_closing) {
        setStatus(reason.isEmpty() ? tr("Android app ended (status %1).").arg(status)
                                   : tr("Android app ended: %1").arg(reason));
        if (status != 0) ErrorLog::record(QStringLiteral("Android"), m_status, true);
    }
    if (m_closing || m_closeOnExit) emit finished();
}

void PreviewPlayer::mirrorNativeSceneTouch(int phase, float x, float y, int pointer)
{
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    if (m_nativeSceneComposition)
        m_nativeSceneComposition->mirrorTouch(phase, QPointF(x, y), pointer);
#else
    Q_UNUSED(phase); Q_UNUSED(x); Q_UNUSED(y); Q_UNUSED(pointer);
#endif
}

bool PreviewPlayer::touch(int phase, float x, float y, int pointer)
{
    if (!m_running || m_closing || m_backgrounded) return false;
    if (phase != 3) {
        if (m_nativeSceneRendererActive) {
            if (!m_nativeSceneAvailable || m_nativeSceneWidth != m_surfaceWidth ||
                m_nativeSceneHeight != m_surfaceHeight)
                return false;
        } else {
            QMutexLocker lock(&m_frameMutex);
            if (m_frame.size() != QSize(m_surfaceWidth, m_surfaceHeight)) return false;
        }
    }
    megler_touch(phase, pointer, x, y);
    if (m_nativeSceneRendererActive)
        mirrorNativeSceneTouch(phase, x, y, pointer);
    if (m_nativeSceneRendererActive && phase == 0 && !m_nativeSceneTouchLogged) {
        m_nativeSceneTouchLogged = true;
        qInfo("Native scene input: touch forwarded to Android");
    }
    return true;
}

bool PreviewPlayer::mouseSupported() const
{
    return m_running && !m_closing && !m_backgrounded && megler_mouse_supported();
}

bool PreviewPlayer::mouse(int what, float x, float y, float amount)
{
    if (!mouseSupported()) return false;
    megler_mouse(what, x, y, amount);
    static bool loggedMouseButtons = false;
    if (what == MEGLER_MOUSE_BUTTONS && amount != 0 && !loggedMouseButtons) {
        loggedMouseButtons = true;
        qInfo("ACL input: forwarded physical mouse buttons as Android SOURCE_MOUSE events");
    }
    return true;
}

bool PreviewPlayer::physicalKey(int androidKeyCode, bool down, int repeatCount, int metaState, int scanCode)
{
    if (!m_running || m_closing || (down && m_backgrounded)) return false;
    megler_key_event(androidKeyCode, down, repeatCount, metaState, scanCode);
    static bool loggedPhysicalKeyboard = false;
    if (down && !loggedPhysicalKeyboard) {
        loggedPhysicalKeyboard = true;
        qInfo("ACL input: forwarded physical keyboard key events");
    }
    return true;
}

bool PreviewPlayer::hasCurrentInputFrame()
{
    if (m_nativeSceneRendererActive)
        return m_nativeSceneAvailable && m_nativeSceneWidth == m_surfaceWidth &&
               m_nativeSceneHeight == m_surfaceHeight;
    QMutexLocker lock(&m_frameMutex);
    return m_frame.size() == QSize(m_surfaceWidth, m_surfaceHeight);
}

bool PreviewPlayer::scroll(float x, float y, float vertical, float horizontal, int metaState)
{
    if (!m_running || m_closing || m_backgrounded) return false;
    return hasCurrentInputFrame() && megler_scroll(x, y, vertical, horizontal, metaState);
}

bool PreviewPlayer::hover(bool leaving, float x, float y, int metaState)
{
    if (!m_running || m_closing || m_backgrounded) return false;
    return (leaving || hasCurrentInputFrame()) && megler_hover(leaving, x, y, metaState);
}

void PreviewPlayer::back()
{
    if (!m_running || m_closing || m_backgrounded) return;
    if (m_keyboard && m_keyboard->back()) return;
    megler_key(4, true);
    megler_key(4, false);
}

bool PreviewPlayer::gestureBack()
{
    if (!m_running || m_closing || m_backgrounded) return false;
    const QImage currentPreview = hasBackPreview() ? QImage() : currentBackFrame();
    {
        QMutexLocker lock(&m_frameMutex);
        m_gestureFrame = m_frame;
        m_gestureCurrentBackFrame = currentPreview;
        m_gestureFrameChanged = false;
        m_awaitingGestureFrame = true;
    }
    back();
    return true;
}

bool PreviewPlayer::requestGestureBack()
{
    if (!m_running || m_closing || m_backgrounded || m_backRequest) return false;
    if (m_keyboard && m_keyboard->back()) return false;
    const QImage currentPreview = hasBackPreview() ? QImage() : currentBackFrame();
    {
        QMutexLocker lock(&m_frameMutex);
        m_gestureFrame = m_frame;
        m_gestureCurrentBackFrame = currentPreview;
        m_gestureFrameChanged = false;
        m_awaitingGestureFrame = true;
    }
    PreviewBackRequest *request = new PreviewBackRequest(this);
    m_backRequest = request;
    connect(request, &QThread::finished, this, [this, request]() {
        const int result = request->result;
        m_backRequest = nullptr;
        request->deleteLater();
        if (result == MEGLER_BACK_LEAVE) qInfo("Back gesture: app requested background");
        if (m_running && !m_closing) emit gestureBackResult(result);
    });
    request->start();
    return true;
}

bool PreviewPlayer::setBackWindowPaused(bool paused)
{
    if (!m_running || m_closing || m_backgrounded) return false;
    megler_set_paused(paused);
    return true;
}

bool PreviewPlayer::minimizeAfterBack()
{
    QQuickWindow *window = m_surface ? m_surface->window() : nullptr;
    if (!window) {
        qWarning("Back gesture: cannot minimize because the preview window is unavailable");
        return false;
    }
    if (!isSignalConnected(QMetaMethod::fromSignal(&PreviewPlayer::windowDeactivationRequested))) {
        qWarning("Back gesture: cannot minimize because the Silica window is unavailable");
        return false;
    }
    if (m_backVisibilityConnection) disconnect(m_backVisibilityConnection);
    if (m_backActivationConnection) disconnect(m_backActivationConnection);
    const quint64 serial = ++m_backMinimizeSerial;
    m_backVisibilityConnection = connect(window, &QWindow::visibilityChanged, this,
                                         [this, window](QWindow::Visibility visibility) {
        if (visibility == QWindow::Minimized) {
            ++m_backMinimizeSerial;
            if (!m_backWindowPaused && setBackWindowPaused(true)) {
                m_backWindowPaused = true;
                qInfo("Back gesture: window deactivated");
            }
        } else if (visibility != QWindow::Hidden && window->isActive() && m_backWindowPaused) {
            setBackWindowPaused(false);
            m_backWindowPaused = false;
            disconnect(m_backVisibilityConnection);
            disconnect(m_backActivationConnection);
            qInfo("Back gesture: window reactivated");
        }
    });
    m_backActivationConnection = connect(window, &QWindow::activeChanged, this, [this, window]() {
        if (!window->isActive()) {
            ++m_backMinimizeSerial;
            if (!m_backWindowPaused && setBackWindowPaused(true)) {
                m_backWindowPaused = true;
                qInfo("Back gesture: window deactivated");
            }
        } else if (m_backWindowPaused) {
            setBackWindowPaused(false);
            m_backWindowPaused = false;
            disconnect(m_backVisibilityConnection);
            disconnect(m_backActivationConnection);
            qInfo("Back gesture: window reactivated");
        }
    });
    emit windowDeactivationRequested();
    qInfo("Back gesture: minimize requested");
    const QPointer<QQuickWindow> observedWindow(window);
    QTimer::singleShot(2000, this, [this, observedWindow, serial]() {
        if (serial == m_backMinimizeSerial && observedWindow && observedWindow->isActive())
            qWarning("Back gesture: window is still active after minimize request");
    });
    return true;
}

bool PreviewPlayer::hasFrameAfterGestureBack() const
{
    QMutexLocker lock(&m_frameMutex);
    return m_awaitingGestureFrame && m_gestureFrameChanged;
}

void PreviewPlayer::endGestureFrameWait()
{
    {
        QMutexLocker lock(&m_frameMutex);
        m_awaitingGestureFrame = false;
        m_gestureFrameChanged = false;
        m_gestureFrame = QImage();
        m_gestureCurrentBackFrame = QImage();
        m_backPreview = m_backHistory.isEmpty() ? QImage() : m_backHistory.last();
        m_backPreviewSourceSize = m_backHistorySourceSizes.isEmpty() ? QSize() : m_backHistorySourceSizes.last();
    }
    emit backPreviewChanged();
}

void PreviewPlayer::closeToManager()
{
    if (!m_closeOnBackGesture || m_closing) return;
    emit returnToManagerRequested();
    close();
}

void PreviewPlayer::close()
{
    if (m_closing) return;
    cancelCoverShortcut();
    invalidateBackPreview();
    if (m_closeToBackground && !m_backgroundFinished && m_running) {
        m_backgrounded = true;
        if (m_keyboard) m_keyboard->hideKeyboard();
        megler_set_paused(true);
        if (!m_backgroundMonitor) {
            m_backgroundMonitor = new QTimer(this);
            m_backgroundMonitor->setInterval(1000);
            connect(m_backgroundMonitor, &QTimer::timeout, this, [this]() {
                if (!m_backgrounded || !m_running || megler_background_work_active()) return;
                m_backgroundMonitor->stop();
                m_backgrounded = false;
                m_backgroundFinished = true;
                close();
            });
        }
        m_backgroundMonitor->start();
        setStatus(tr("Android app is running in the background."));
        return;
    }
    m_closing = true;
    setScreenAwakeRequested(false);
    emit mediaChanged();
    emit coverNotificationsChanged();
    if (m_starting && m_sharedMicrog) m_sharedMicrog->close();
    if (m_picker) m_picker->stop();
    if (m_keyboard) m_keyboard->stop();
    if (!m_running) {
        emit finished();
        return;
    }
    setStatus(tr("Stopping Android app..."));
    QTimer::singleShot(5000, this, [this]() {
        if (m_running) {
            qCritical() << "Test app did not stop in time.";
            std::_Exit(EXIT_FAILURE);
        }
    });
    megler_stop();
}

void PreviewPlayer::resumeFromBackground()
{
    if (!m_backgrounded || !m_running) return;
    if (m_backgroundMonitor) m_backgroundMonitor->stop();
    m_backgrounded = false;
    m_backgroundFinished = false;
    megler_set_paused(false);
}

PreviewSurface::PreviewSurface(QQuickItem *parent) : QQuickPaintedItem(parent),
    m_wheelTimer(new QTimer(this)), m_viewportTimer(new QTimer(this))
{
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton | Qt::MiddleButton | Qt::BackButton | Qt::ForwardButton);
    setAcceptHoverEvents(true);
    setActiveFocusOnTab(true);
    connect(this, &QQuickItem::visibleChanged, this, [this]() { if (!isVisible()) cancelHover(); });
    m_wheelTimer->setInterval(16);
    connect(m_wheelTimer, &QTimer::timeout, this, &PreviewSurface::advanceWheelGesture);
    m_viewportTimer->setSingleShot(true);
    m_viewportTimer->setInterval(0);
    connect(m_viewportTimer, &QTimer::timeout, this, &PreviewSurface::updateViewport);
    connect(this, &QQuickItem::windowChanged, this, [this](QQuickWindow *window) {
        cancelWheelGesture();
        cancelTouches();
        if (m_hoverWindow) m_hoverWindow->removeEventFilter(this);
        m_hoverWindow = window;
        m_mouseCanHover = true;
        if (window) {
            window->installEventFilter(this);
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
            if (!m_backPreview && !window->property("_nativeSceneTimingConnected").toBool()) {
                window->setProperty("_nativeSceneTimingConnected", true);
                connect(window, &QQuickWindow::beforeSynchronizing, window, []() {
                    auroraGpuFrameBegin();
                    NativeSceneTimings::instance().begin(NativeSceneTimings::Sync);
                }, Qt::DirectConnection);
                connect(window, &QQuickWindow::afterSynchronizing, window, []() {
                    NativeSceneTimings::instance().end(NativeSceneTimings::Sync);
                }, Qt::DirectConnection);
                connect(window, &QQuickWindow::beforeRendering, window, []() {
                    NativeSceneTimings::instance().begin(NativeSceneTimings::Render);
                }, Qt::DirectConnection);
                connect(window, &QQuickWindow::afterRendering, window, []() {
                    NativeSceneTimings::instance().end(NativeSceneTimings::Render);
                    NativeSceneTimings::instance().gpuFrame(auroraGpuFrameEnd());
                }, Qt::DirectConnection);
                connect(window, &QQuickWindow::frameSwapped, window, []() {
                    u64 nanos = 0, count = 0;
                    mg_java_gfx_take_scene_record_timing(&nanos, &count);
                    NativeSceneTimings &timings = NativeSceneTimings::instance();
                    if (count) timings.addAggregate(NativeSceneTimings::Record, nanos, count);
                    timings.frameSwapped();
                }, Qt::DirectConnection);
                qInfo("Native scene performance: frame timing collection active");
            }
#endif
            connect(window, &QWindow::screenChanged, this, [this, window]() {
                if (window == this->window()) { cancelWheelGesture(); cancelTouches(); scheduleViewport(); }
            });
            connect(window, &QWindow::activeChanged, this, [this, window]() {
                if (window == this->window() && !window->isActive()) {
                    cancelWheelGesture();
                    cancelTouches();
                    cancelPhysicalKeys();
                }
            });
        }
        scheduleViewport();
    });
}

PreviewSurface::~PreviewSurface()
{
    // QQuickItem detaches from its window during base destruction, after our members are gone.
    disconnect(this, nullptr, this, nullptr);
    if (m_hoverWindow) m_hoverWindow->removeEventFilter(this);
    cancelWheelGesture();
    cancelTouches();
    cancelPhysicalKeys();
}

void PreviewPlayer::setScreenOrientations(int natural, int actual)
{
    if (m_naturalOrientation == natural && m_actualOrientation == actual) return;
    m_naturalOrientation = natural;
    m_actualOrientation = actual;
    updateOrientationMask();
}

void MEGLER_CB PreviewPlayer::orientationRequested(void *user, int requested)
{
    PreviewPlayer *self = static_cast<PreviewPlayer *>(user);
    if (!QMetaObject::invokeMethod(self, "setRequestedOrientation", Qt::QueuedConnection,
                                   Q_ARG(int, requested)))
        qWarning() << "Unable to queue Android orientation request" << requested;
}

void PreviewPlayer::setRequestedOrientation(int requested)
{
    if (requested < MEGLER_ORIENTATION_UNSPECIFIED || requested > MEGLER_ORIENTATION_LOCKED) {
        qWarning() << "Unsupported Android orientation request:" << requested;
        return;
    }
    if (requested == MEGLER_ORIENTATION_BEHIND) return;
    m_requestedOrientation = requested;
    updateOrientationMask();
}

void PreviewPlayer::updateOrientationMask()
{
    const int portrait = int(Qt::PortraitOrientation);
    const int landscape = int(Qt::LandscapeOrientation);
    const int portraitInverted = int(Qt::InvertedPortraitOrientation);
    const int landscapeInverted = int(Qt::InvertedLandscapeOrientation);
    const int all = portrait | landscape | portraitInverted | landscapeInverted;
    int next = -1;
    switch (m_requestedOrientation) {
    case MEGLER_ORIENTATION_UNSPECIFIED:
    case MEGLER_ORIENTATION_USER:
    case MEGLER_ORIENTATION_FULL_USER:
        break;
    case MEGLER_ORIENTATION_LANDSCAPE:
        next = landscape;
        break;
    case MEGLER_ORIENTATION_PORTRAIT:
        next = portrait;
        break;
    case MEGLER_ORIENTATION_SENSOR:
    case MEGLER_ORIENTATION_FULL_SENSOR:
        next = all;
        break;
    case MEGLER_ORIENTATION_NOSENSOR:
        if (m_naturalOrientation == portrait || m_naturalOrientation == landscape ||
            m_naturalOrientation == portraitInverted || m_naturalOrientation == landscapeInverted)
            next = m_naturalOrientation;
        else {
            qWarning() << "Cannot apply NOSENSOR orientation without a known native direction";
            return;
        }
        break;
    case MEGLER_ORIENTATION_SENSOR_LANDSCAPE:
    case MEGLER_ORIENTATION_USER_LANDSCAPE:
        next = landscape | landscapeInverted;
        break;
    case MEGLER_ORIENTATION_SENSOR_PORTRAIT:
    case MEGLER_ORIENTATION_USER_PORTRAIT:
        next = portrait | portraitInverted;
        break;
    case MEGLER_ORIENTATION_REVERSE_LANDSCAPE:
        next = landscapeInverted;
        break;
    case MEGLER_ORIENTATION_REVERSE_PORTRAIT:
        next = portraitInverted;
        break;
    case MEGLER_ORIENTATION_LOCKED:
        if (m_actualOrientation == portrait || m_actualOrientation == landscape ||
            m_actualOrientation == portraitInverted || m_actualOrientation == landscapeInverted)
            next = m_actualOrientation;
        else {
            qWarning() << "Cannot apply LOCKED orientation without a known current direction";
            return;
        }
        break;
    default:
        qWarning() << "Unsupported Android orientation request:" << m_requestedOrientation;
        return;
    }
    if (m_orientationMask == next) return;
    m_orientationMask = next;
    emit orientationMaskChanged();
}

void PreviewSurface::setPlayer(QObject *object)
{
    PreviewPlayer *player = qobject_cast<PreviewPlayer *>(object);
    if (m_player == player) return;
    cancelWheelGesture();
    cancelTouches();
    cancelPhysicalKeys();
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    delete m_gpuItem;
    m_gpuItem = nullptr;
#endif
    if (m_player) {
        if (!m_backPreview) m_player->setSurface(nullptr);
        disconnect(m_player, nullptr, this, nullptr);
    }
    m_player = player;
    if (m_player) {
        if (!m_backPreview) m_player->setSurface(this);
        connect(m_player, m_backPreview ? &PreviewPlayer::backPreviewChanged : &PreviewPlayer::frameChanged,
                this, [this]() { update(); });
        if (!m_backPreview)
            connect(m_player, &PreviewPlayer::nativeSceneChanged, this, [this]() {
                update();
                scheduleViewport();
            });
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
        if (!m_backPreview && m_player->usesGpuSurface()) {
            m_gpuItem = new PreviewGpuItem(m_player->gpuState(), this,
                                           m_player->nativeSceneRendererRequested());
            connect(m_player, &PreviewPlayer::frameChanged, m_gpuItem, &QQuickItem::update);
        }
#endif
    }
    updateViewport();
    update();
    emit playerChanged();
}

void PreviewSurface::setBackPreview(bool enabled)
{
    if (m_backPreview == enabled) return;
    QObject *oldPlayer = m_player.data();
    setPlayer(nullptr);
    m_backPreview = enabled;
    setAcceptedMouseButtons(enabled ? Qt::NoButton :
        Qt::LeftButton | Qt::RightButton | Qt::MiddleButton | Qt::BackButton | Qt::ForwardButton);
    setAcceptHoverEvents(!enabled);
    setPlayer(oldPlayer);
}

void PreviewSurface::geometryChanged(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    if (newGeometry.size() != oldGeometry.size()) { cancelWheelGesture(); cancelTouches(); }
    QQuickPaintedItem::geometryChanged(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size()) scheduleViewport();
}

void PreviewSurface::setPageOrientation(int orientation)
{
    if (m_pageOrientation == orientation) return;
    cancelWheelGesture();
    cancelTouches();
    if (!m_backPreview && m_player && m_pageOrientation != Qt::PrimaryOrientation &&
        orientation != Qt::PrimaryOrientation)
        m_player->beginOrientationFrameWait();
    m_pageOrientation = orientation;
    scheduleViewport();
}

int PreviewSurface::displayRotation()
{
    QScreen *screen = window() ? window()->screen() : nullptr;
    if (!screen || !m_player) return -1;
    const Qt::ScreenOrientation native = screen->nativeOrientation();
    const Qt::ScreenOrientation actual = static_cast<Qt::ScreenOrientation>(m_pageOrientation);
    const Qt::ScreenOrientation effectiveNative =
        previewNativeOrientation(native, QGuiApplication::platformName().startsWith(QLatin1String("wayland")));
    const int rotation = previewDisplayRotation(effectiveNative, actual);
    if (m_loggedNative != int(native) || m_loggedActual != int(actual) ||
        m_loggedPrimary != int(screen->primaryOrientation()) || m_loggedRotation != rotation) {
        m_loggedNative = int(native);
        m_loggedActual = int(actual);
        m_loggedPrimary = int(screen->primaryOrientation());
        m_loggedRotation = rotation;
        if (rotation < 0)
            qWarning() << "Android display orientation unavailable; retaining previous rotation:"
                       << "native" << m_loggedNative << "primary" << m_loggedPrimary
                       << "page" << m_loggedActual << "rotation" << m_player->displayRotation();
        else if (native != effectiveNative)
            qWarning() << "Android display orientation: native unavailable; assuming portrait on Wayland:"
                       << "primary" << m_loggedPrimary << "page" << m_loggedActual
                       << "rotation" << rotation;
        else
            qInfo() << "Android display orientation: native" << m_loggedNative
                    << "primary" << m_loggedPrimary << "page" << m_loggedActual
                    << "rotation" << rotation;
    }
    return rotation;
}

void PreviewSurface::scheduleViewport()
{
    // QML can update orientation, width and height separately in one event-loop turn.
    m_viewportTimer->start();
}

void PreviewSurface::updateViewport()
{
    if (m_backPreview) return;
    if (width() <= 0 || height() <= 0) return;
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    if (m_gpuItem) {
        m_gpuItem->setWidth(width());
        m_gpuItem->setHeight(height());
        m_gpuItem->update();
    }
#endif
    const qreal ratio = window() ? window()->devicePixelRatio() : 1;
    if (m_player && m_player->usesNativeSceneRenderer())
        setTextureSize(QSize(1, 1));
    else
        setTextureSize(previewViewport(width(), height(), ratio, m_player ? m_player->renderCap() : 0).pixels);
    if (m_player) {
        QScreen *screen = window() ? window()->screen() : nullptr;
        const Qt::ScreenOrientation native = screen ? screen->nativeOrientation() : Qt::PrimaryOrientation;
        const Qt::ScreenOrientation effectiveNative =
            previewNativeOrientation(native, QGuiApplication::platformName().startsWith(QLatin1String("wayland")));
        m_player->setScreenOrientations(int(effectiveNative), m_pageOrientation);
        m_player->setViewport(width(), height(), ratio, displayRotation());
    }
}

#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
void PreviewSurface::requestGpuFrame()
{
    if (m_gpuItem) m_gpuItem->update();
}
#endif

QSGNode *PreviewSurface::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *data)
{
    if (m_player && !m_backPreview && m_player->usesNativeSceneRenderer()) {
        delete oldNode;
        return nullptr;
    }
    return QQuickPaintedItem::updatePaintNode(oldNode, data);
}

void PreviewSurface::paint(QPainter *painter)
{
    if (!m_player) {
        painter->fillRect(boundingRect(), Qt::black);
        return;
    }
    if (!m_backPreview && m_player->usesNativeSceneRenderer()) {
        painter->setCompositionMode(QPainter::CompositionMode_Source);
        painter->fillRect(boundingRect(), Qt::transparent);
        return;
    }
    QImage image = m_backPreview ? m_player->backPreview() : m_player->frame();
    painter->fillRect(boundingRect(), Qt::black);
    QRectF target = m_backPreview && !m_player->backPreviewSourceSize().isEmpty()
                      ? imageTarget(m_player->backPreviewSourceSize()) : imageTarget(image);
    if (m_backPreview && image.isNull()) {
        image = m_player->currentBackFrame();
        target = imageTarget(image);
        if (!image.isNull()) m_player->reportCurrentBackFrame();
    }
    if (image.isNull()) return;
    painter->setRenderHint(QPainter::SmoothPixmapTransform);
    painter->drawImage(target, image);
}

QRectF PreviewSurface::imageTarget(const QImage &image) const
{
    return imageTarget(image.size());
}

QRectF PreviewSurface::imageTarget(const QSize &source) const
{
    const QSizeF size = source.scaled(boundingRect().size().toSize(), Qt::KeepAspectRatio);
    return QRectF((width() - size.width()) / 2, (height() - size.height()) / 2, size.width(), size.height());
}

bool PreviewSurface::guestPoint(const QPointF &point, bool requireInside, QPointF *out) const
{
    if (!m_player) return false;
    if (!m_backPreview && m_player->usesNativeSceneRenderer()) {
        const int sceneWidth = m_player->nativeSceneWidth();
        const int sceneHeight = m_player->nativeSceneHeight();
        return previewScenePoint(previewSceneTarget(width(), height(), sceneWidth, sceneHeight),
                                 point, sceneWidth, sceneHeight, requireInside, out);
    }
    const QImage image = m_player->frame();
    if (image.isNull() || width() <= 0 || height() <= 0) return false;
    const QRectF target = imageTarget(image);
    if (target.isEmpty()) return false;
    if (requireInside && !target.contains(point)) return false;
    out->setX(qBound(qreal(0), (point.x() - target.left()) * image.width() / target.width(), qreal(image.width() - 1)));
    out->setY(qBound(qreal(0), (point.y() - target.top()) * image.height() / target.height(), qreal(image.height() - 1)));
    return true;
}

bool PreviewSurface::sendTouch(int phase, const QPointF &point, int pointer)
{
    QPointF guest;
    return guestPoint(point, phase == 0, &guest) && m_player->touch(phase, guest.x(), guest.y(), pointer);
}

static int androidMouseButton(Qt::MouseButton button)
{
    switch (button) {
    case Qt::LeftButton: return MEGLER_BUTTON_PRIMARY;
    case Qt::RightButton: return MEGLER_BUTTON_SECONDARY;
    case Qt::MiddleButton: return MEGLER_BUTTON_TERTIARY;
    case Qt::ForwardButton: return MEGLER_BUTTON_FORWARD;
    default: return 0;
    }
}

static int androidKeyCode(int key)
{
    if (key >= Qt::Key_0 && key <= Qt::Key_9) return 7 + key - Qt::Key_0;
    if (key >= Qt::Key_A && key <= Qt::Key_Z) return 29 + key - Qt::Key_A;
    if (key >= Qt::Key_F1 && key <= Qt::Key_F12) return 131 + key - Qt::Key_F1;
    switch (key) {
    case Qt::Key_Back: return 4;
    case Qt::Key_Escape: return 111;
    case Qt::Key_Backspace: return 67;
    case Qt::Key_Tab:
    case Qt::Key_Backtab: return 61;
    case Qt::Key_Return:
    case Qt::Key_Enter: return 66;
    case Qt::Key_Insert: return 124;
    case Qt::Key_Delete: return 112;
    case Qt::Key_Home: return 122;
    case Qt::Key_End: return 123;
    case Qt::Key_Left: return 21;
    case Qt::Key_Up: return 19;
    case Qt::Key_Right: return 22;
    case Qt::Key_Down: return 20;
    case Qt::Key_PageUp: return 92;
    case Qt::Key_PageDown: return 93;
    case Qt::Key_Shift: return 59;
    case Qt::Key_Control: return 113;
    case Qt::Key_Alt: return 57;
    case Qt::Key_Meta: return 117;
    case Qt::Key_CapsLock: return 115;
    case Qt::Key_NumLock: return 143;
    case Qt::Key_ScrollLock: return 116;
    case Qt::Key_Space: return 62;
    case Qt::Key_Menu: return 82;
    case Qt::Key_Search: return 84;
    case Qt::Key_Comma: return 55;
    case Qt::Key_Period: return 56;
    case Qt::Key_Minus: return 69;
    case Qt::Key_Equal: return 70;
    case Qt::Key_BracketLeft: return 71;
    case Qt::Key_BracketRight: return 72;
    case Qt::Key_Backslash: return 73;
    case Qt::Key_Semicolon: return 74;
    case Qt::Key_Apostrophe: return 75;
    case Qt::Key_Slash: return 76;
    case Qt::Key_At: return 77;
    case Qt::Key_Plus: return 81;
    case Qt::Key_QuoteLeft: return 68;
    case Qt::Key_VolumeUp: return 24;
    case Qt::Key_VolumeDown: return 25;
    case Qt::Key_MediaPlay: return 126;
    case Qt::Key_MediaStop: return 86;
    case Qt::Key_MediaNext: return 87;
    case Qt::Key_MediaPrevious: return 88;
    case Qt::Key_MediaRecord: return 130;
    default: return 0;
    }
}

static int androidKeyMetaState(Qt::KeyboardModifiers modifiers)
{
    int state = 0;
    if (modifiers.testFlag(Qt::ShiftModifier)) state |= MEGLER_META_SHIFT;
    if (modifiers.testFlag(Qt::AltModifier) || modifiers.testFlag(Qt::GroupSwitchModifier)) state |= MEGLER_META_ALT;
    if (modifiers.testFlag(Qt::ControlModifier)) state |= MEGLER_META_CTRL;
    if (modifiers.testFlag(Qt::MetaModifier)) state |= MEGLER_META_META;
    return state;
}

static int androidMouseButtons(Qt::MouseButtons buttons)
{
    int state = 0;
    if (buttons & Qt::LeftButton) state |= MEGLER_BUTTON_PRIMARY;
    if (buttons & Qt::RightButton) state |= MEGLER_BUTTON_SECONDARY;
    if (buttons & Qt::MiddleButton) state |= MEGLER_BUTTON_TERTIARY;
    if (buttons & Qt::ForwardButton) state |= MEGLER_BUTTON_FORWARD;
    return state;
}

bool PreviewSurface::sendMouseButtons(int buttons, const QPointF &point)
{
    QPointF guest;
    return m_player && guestPoint(point, false, &guest) &&
            m_player->mouse(MEGLER_MOUSE_BUTTONS, guest.x(), guest.y(), float(buttons));
}

void PreviewSurface::cancelTouches()
{
    cancelHover();
    if (!m_fingers.isEmpty()) {
        if (m_player) m_player->touch(3, 0, 0, m_fingers.constBegin().value());
        m_fingers.clear();
    }
    setKeepTouchGrab(false);
    setKeepMouseGrab(false);
    if (window() && window()->mouseGrabberItem() == this) ungrabMouse();
}

void PreviewSurface::touchUngrabEvent()
{
    cancelTouches();
}

void PreviewSurface::touchEvent(QTouchEvent *event)
{
    if (m_backPreview) { event->ignore(); return; }
    if (event->type() == QEvent::TouchBegin) forceActiveFocus(Qt::MouseFocusReason);
    m_mouseCanHover = false;
    cancelHover();
    if (event->type() == QEvent::TouchCancel) {
        cancelTouches();
        event->accept();
        return;
    }
    cancelWheelGesture();
    if (m_pressed) mouseUngrabEvent();
    const bool hadFingers = !m_fingers.isEmpty();
    for (const QTouchEvent::TouchPoint &point : event->touchPoints()) {
        if (point.state() != Qt::TouchPointPressed || m_fingers.contains(point.id())) continue;
        int pointer = 0;
        for (; pointer < 16; ++pointer) {
            bool used = false;
            for (int finger : m_fingers) used = used || finger == pointer;
            if (!used) break;
        }
        if (pointer == 16 || !sendTouch(0, point.pos(), pointer)) continue;
        if (m_fingers.isEmpty()) {
            const bool outsideEdge = point.pos().x() >= m_edgeZoneWidth &&
                                     point.pos().x() < width() - m_edgeZoneWidth;
            // Qt 5.6 navigation also filters touches through the mouse grab.
            setKeepTouchGrab(outsideEdge);
            setKeepMouseGrab(outsideEdge);
            if (window()) grabMouse();
        }
        m_fingers.insert(point.id(), pointer);
    }
    for (const QTouchEvent::TouchPoint &point : event->touchPoints()) {
        auto finger = m_fingers.find(point.id());
        if (finger == m_fingers.end() || point.state() == Qt::TouchPointPressed) continue;
        if (point.state() == Qt::TouchPointMoved) {
            if (!sendTouch(1, point.pos(), finger.value())) { cancelTouches(); break; }
        } else if (point.state() == Qt::TouchPointReleased) {
            if (!sendTouch(2, point.pos(), finger.value())) { cancelTouches(); break; }
            m_fingers.erase(finger);
        }
    }
    if (m_fingers.isEmpty()) {
        setKeepTouchGrab(false);
        setKeepMouseGrab(false);
        if (window() && window()->mouseGrabberItem() == this) ungrabMouse();
    }
    event->setAccepted(hadFingers || !m_fingers.isEmpty());
}

void PreviewSurface::mousePressEvent(QMouseEvent *event)
{
    if (event->source() != Qt::MouseEventNotSynthesized || !m_fingers.isEmpty()) { event->ignore(); return; }
    if (event->button() == Qt::BackButton) {
        if (!m_backPressed && m_player) {
            m_backPressed = true;
            m_player->back();
        }
        event->accept();
        return;
    }
    m_lastPoint = event->localPos();
    const int changedButton = androidMouseButton(event->button());
    if (!changedButton) { event->ignore(); return; }
    forceActiveFocus(Qt::MouseFocusReason);
    if (m_pressed && !m_mouseSource) { event->accept(); return; }
    int buttons = androidMouseButtons(event->buttons()) | changedButton;
    if (!m_pressed) {
        cancelHover();
        cancelWheelGesture();
    }
    if (m_mouseSource || (m_player && m_player->mouseSupported())) {
        if (sendMouseButtons(buttons, m_lastPoint)) {
            m_mouseSource = true;
            m_pressed = true;
        }
    } else if (changedButton == MEGLER_BUTTON_PRIMARY && !m_pressed) {
        m_pressed = sendTouch(0, m_lastPoint);
    }
    const bool outsideEdge = m_lastPoint.x() >= m_edgeZoneWidth &&
                             m_lastPoint.x() < width() - m_edgeZoneWidth;
    setKeepMouseGrab(outsideEdge || m_pressed);
    if (m_pressed || outsideEdge) event->accept(); else event->ignore();
}

void PreviewSurface::mouseMoveEvent(QMouseEvent *event)
{
    if (event->source() != Qt::MouseEventNotSynthesized || !m_fingers.isEmpty()) { event->ignore(); return; }
    if (!m_pressed) {
        if (keepMouseGrab()) event->accept();
        return;
    }
    m_lastPoint = event->localPos();
    if (m_mouseSource) {
        const int buttons = androidMouseButtons(event->buttons());
        sendMouseButtons(buttons, m_lastPoint);
        m_pressed = buttons != 0;
        if (!m_pressed) m_mouseSource = false;
    } else {
        sendTouch(1, m_lastPoint);
    }
    setKeepMouseGrab(m_pressed);
    event->accept();
}

void PreviewSurface::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->source() != Qt::MouseEventNotSynthesized || !m_fingers.isEmpty()) { event->ignore(); return; }
    if (event->button() == Qt::BackButton) {
        m_backPressed = false;
        event->accept();
        return;
    }
    const int changedButton = androidMouseButton(event->button());
    if (m_mouseSource && changedButton) {
        m_lastPoint = event->localPos();
        const int buttons = androidMouseButtons(event->buttons()) & ~changedButton;
        sendMouseButtons(buttons, m_lastPoint);
        m_pressed = buttons != 0;
        if (!m_pressed) m_mouseSource = false;
        setKeepMouseGrab(m_pressed);
        event->accept();
        return;
    }
    if (!m_pressed) {
        if (keepMouseGrab()) {
            setKeepMouseGrab(false);
            event->accept();
        }
        return;
    }
    if (changedButton != MEGLER_BUTTON_PRIMARY) { event->accept(); return; }
    m_lastPoint = event->localPos();
    sendTouch(2, m_lastPoint);
    m_pressed = false;
    setKeepMouseGrab(false);
    event->accept();
}

void PreviewSurface::mouseUngrabEvent()
{
    cancelHover();
    if (!m_fingers.isEmpty()) cancelTouches();
    m_backPressed = false;
    if (m_mouseSource) sendMouseButtons(0, m_lastPoint);
    else if (m_pressed) sendTouch(3, m_lastPoint);
    m_pressed = false;
    m_mouseSource = false;
    setKeepMouseGrab(false);
}

void PreviewSurface::keyPressEvent(QKeyEvent *event)
{
    if (m_backPreview || !m_player) { event->ignore(); return; }
    const int code = androidKeyCode(event->key());
    if (!code || (code == 4 && event->isAutoRepeat())) { event->ignore(); return; }
    if (code == 4 && m_physicalBackPressed) { event->accept(); return; }
    int repeatCount = 0;
    if (event->isAutoRepeat() && code != 4)
        repeatCount = m_pressedPhysicalKeys.value(code, {0, 0}).repeatCount + 1;
    const int metaState = androidKeyMetaState(event->modifiers());
    const int scanCode = static_cast<int>(event->nativeScanCode());
    if (!m_player->physicalKey(code, true, repeatCount, metaState, scanCode)) { event->ignore(); return; }
    if (code == 4) m_physicalBackPressed = true;
    else {
        m_pressedPhysicalKeys.insert(code, {repeatCount, scanCode});
    }
    event->accept();
}

void PreviewSurface::keyReleaseEvent(QKeyEvent *event)
{
    if (event->isAutoRepeat()) { event->accept(); return; }
    if (m_backPreview || !m_player) { event->ignore(); return; }
    const int code = androidKeyCode(event->key());
    if (!code) { event->ignore(); return; }
    if (code == 4) {
        if (!m_physicalBackPressed) { event->accept(); return; }
        m_physicalBackPressed = false;
    } else {
        if (!m_pressedPhysicalKeys.remove(code)) { event->accept(); return; }
    }
    if (!m_player->physicalKey(code, false, 0, androidKeyMetaState(event->modifiers()),
                               static_cast<int>(event->nativeScanCode()))) {
        event->ignore();
        return;
    }
    event->accept();
}

void PreviewSurface::focusOutEvent(QFocusEvent *event)
{
    cancelPhysicalKeys();
    QQuickPaintedItem::focusOutEvent(event);
}

void PreviewSurface::cancelPhysicalKeys()
{
    const QHash<int, PhysicalKeyState> pressed = m_pressedPhysicalKeys;
    m_pressedPhysicalKeys.clear();
    m_physicalBackPressed = false;
    if (!m_player) return;
    for (auto it = pressed.cbegin(); it != pressed.cend(); ++it)
        m_player->physicalKey(it.key(), false, 0, 0, it.value().scanCode);
}

bool PreviewSurface::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_hoverWindow && !m_backPreview) {
        switch (event->type()) {
        case QEvent::MouseMove:
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick: {
            // Qt Quick's hover event no longer carries the source or pressed buttons of its mouse event.
            const auto *mouse = static_cast<QMouseEvent *>(event);
            m_mouseCanHover = mouse->source() == Qt::MouseEventNotSynthesized && mouse->buttons() == Qt::NoButton;
            if (!m_mouseCanHover) cancelHover();
            break;
        }
        default: break;
        }
    }
    return QQuickPaintedItem::eventFilter(watched, event);
}

void PreviewSurface::hoverEnterEvent(QHoverEvent *event) { sendHover(event); }
void PreviewSurface::hoverMoveEvent(QHoverEvent *event) { sendHover(event); }

void PreviewSurface::hoverLeaveEvent(QHoverEvent *event)
{
    cancelHover();
    event->accept();
}

void PreviewSurface::sendHover(QHoverEvent *event)
{
    QPointF guest;
    if (m_backPreview || !m_mouseCanHover || m_pressed || m_backPressed ||
            !m_fingers.isEmpty() || !guestPoint(event->posF(), true, &guest)) {
        cancelHover();
        event->ignore();
        return;
    }
    const int meta = androidPointerMeta(event->modifiers());
    if (!m_player->hover(false, guest.x(), guest.y(), meta)) {
        cancelHover();
        event->ignore();
        return;
    }
    m_hovering = true;
    m_lastHoverPoint = guest;
    m_lastHoverMeta = meta;
    event->accept();
}

void PreviewSurface::cancelHover()
{
    if (!m_hovering) return;
    m_hovering = false;
    if (m_player) m_player->hover(true, m_lastHoverPoint.x(), m_lastHoverPoint.y(), m_lastHoverMeta);
}

void PreviewSurface::wheelEvent(QWheelEvent *event)
{
    if (m_backPreview || m_pressed || !m_fingers.isEmpty() || event->buttons() != Qt::NoButton || !m_player) {
        event->ignore();
        return;
    }
    const QPointF point = event->posF();
    QPointF guest;
    if (!guestPoint(point, true, &guest)) { event->ignore(); return; }
    QPointF delta = event->pixelDelta().isNull() ? QPointF(event->angleDelta()) / 120.0
                                                 : QPointF(event->pixelDelta()) / 40.0;
    if (delta.isNull()) { event->ignore(); return; }
    const int meta = androidPointerMeta(event->modifiers());
    if (m_player->scroll(guest.x(), guest.y(), delta.y(), delta.x(), meta)) {
        cancelWheelGesture();
        event->accept();
        return;
    }
    const QImage image = m_player->frame();
    if (image.isNull() || !imageTarget(image).contains(point)) { event->ignore(); return; }
    m_wheelPoint = point;
    m_wheelPending.setX(qBound(qreal(-6), m_wheelPending.x() + delta.x(), qreal(6)));
    m_wheelPending.setY(qBound(qreal(-6), m_wheelPending.y() + delta.y(), qreal(6)));
    if (!m_wheelActive) startWheelGesture();
    event->accept();
}

void PreviewSurface::startWheelGesture()
{
    if (!m_player || m_pressed) { cancelWheelGesture(); return; }
    const bool horizontal = qAbs(m_wheelPending.x()) > qAbs(m_wheelPending.y());
    const qreal delta = horizontal ? m_wheelPending.x() : m_wheelPending.y();
    if (qAbs(delta) < 0.25) return;
    const qreal used = qBound(qreal(-1), delta, qreal(1));
    if (horizontal) m_wheelPending.rx() -= used; else m_wheelPending.ry() -= used;
    m_wheelStart = m_wheelPoint;
    if (!previewWheelGesture(imageTarget(m_player->frame()), m_wheelStart, horizontal, used, &m_wheelEnd) ||
        !sendTouch(0, m_wheelStart)) {
        cancelWheelGesture();
        return;
    }
    m_wheelLast = m_wheelStart;
    m_wheelStep = 0;
    m_wheelActive = true;
    m_wheelTimer->start();
}

void PreviewSurface::advanceWheelGesture()
{
    if (!m_wheelActive) return;
    ++m_wheelStep;
    m_wheelLast = m_wheelStart + (m_wheelEnd - m_wheelStart) * (m_wheelStep / 4.0);
    if (!sendTouch(1, m_wheelLast)) { cancelWheelGesture(); return; }
    if (m_wheelStep == 4) {
        sendTouch(2, m_wheelLast);
        m_wheelTimer->stop();
        m_wheelActive = false;
        startWheelGesture();
    }
}

void PreviewSurface::cancelWheelGesture()
{
    m_wheelTimer->stop();
    if (m_wheelActive) sendTouch(3, m_wheelLast);
    m_wheelActive = false;
    m_wheelPending = QPointF();
}
