#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_H

#include <QByteArray>
#include <QAtomicInt>
#include <QColor>
#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QMap>
#include <QMutex>
#include <QObject>
#include <QPointer>
#include <QQueue>
#include <QSet>
#include <QQuickPaintedItem>
#include <QSharedPointer>
#include <QString>
#include <QStringList>
#include <QWaitCondition>
#include <QVariantList>
#include <QVariantMap>
#include <memory>
#include "shared_microg_client.h"

#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
#include <memory>
class PreviewGpuState;
class PreviewGpuItem;
#endif
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
#include "preview_gpu_canvas.h"
typedef bool (MEGLER_CB *PreviewRemoteGpuCanvasPresent)(void *user, uint32_t texture, int width, int height);
class EmbeddedGpuTransport;
#endif

#include "../core/include/megler.h"
#include "shared_folders.h"
#include "notification_host.h"

class PreviewKeyboard;
class NativeTextInput;
class NativeWebViewInput;
class PreviewSurface;
class QQuickItem;
class QFocusEvent;
class QKeyEvent;
class AuroraAudioOutput;
class AuroraPickerHost;
class InstallRequestHost;
class QTimer;
class QWheelEvent;
class QQuickItemGrabResult;
class QQuickWindow;
class PreviewBackRequest;
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
class PreviewSceneComposition;
#endif

class PreviewPlayer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool showStatus READ showStatus NOTIFY statusChanged)
    Q_PROPERTY(bool startupFailed READ startupFailed NOTIFY statusChanged)
    Q_PROPERTY(QString frameCaptureStatus READ frameCaptureStatus NOTIFY frameCaptureStatusChanged)
    Q_PROPERTY(bool frameCapturePending READ frameCapturePending NOTIFY frameCaptureStatusChanged)
    Q_PROPERTY(bool frameCaptureEnabled READ frameCaptureEnabled NOTIFY frameCaptureEnabledChanged)
    Q_PROPERTY(int backGestureEdgeDp READ backGestureEdgeDp CONSTANT)
    Q_PROPERTY(bool closeOnBackGesture READ closeOnBackGesture CONSTANT)
    Q_PROPERTY(bool backLeaveToManager READ backLeaveToManager CONSTANT)
    Q_PROPERTY(int orientationMask READ orientationMask NOTIFY orientationMaskChanged)
    Q_PROPERTY(bool hasBackPreview READ hasBackPreview NOTIFY backPreviewChanged)
    Q_PROPERTY(bool hasCurrentBackFrame READ hasCurrentBackFrame NOTIFY backPreviewChanged)
    Q_PROPERTY(int backNavigationRootState READ backNavigationRootState NOTIFY backNavigationRootChanged)
    // Whether the app uses Android elements without Aurora replacements.
    Q_PROPERTY(bool androidUiOnly READ androidUiOnly CONSTANT)
    Q_PROPERTY(QString coverAppName READ coverAppName NOTIFY coverIdentityChanged)
    Q_PROPERTY(QString coverAppIcon READ coverAppIcon NOTIFY coverIdentityChanged)
    Q_PROPERTY(QString mediaTitle READ mediaTitle NOTIFY mediaChanged)
    Q_PROPERTY(QString mediaArtist READ mediaArtist NOTIFY mediaChanged)
    Q_PROPERTY(QString mediaArt READ mediaArt NOTIFY mediaChanged)
    Q_PROPERTY(int mediaState READ mediaState NOTIFY mediaChanged)
    Q_PROPERTY(bool mediaCanToggle READ mediaCanToggle NOTIFY mediaChanged)
    Q_PROPERTY(bool mediaCanNext READ mediaCanNext NOTIFY mediaChanged)
    Q_PROPERTY(bool mediaCanPrevious READ mediaCanPrevious NOTIFY mediaChanged)
    Q_PROPERTY(QVariantList coverNotifications READ coverNotifications NOTIFY coverNotificationsChanged)
    Q_PROPERTY(QStringList coverShortcuts READ coverShortcuts NOTIFY coverShortcutsChanged)
    Q_PROPERTY(QVariantList nativeSceneCommands READ nativeSceneCommands NOTIFY nativeSceneChanged)
    Q_PROPERTY(int nativeSceneWidth READ nativeSceneWidth NOTIFY nativeSceneChanged)
    Q_PROPERTY(int nativeSceneHeight READ nativeSceneHeight NOTIFY nativeSceneChanged)
    Q_PROPERTY(bool nativeSceneAvailable READ nativeSceneAvailable NOTIFY nativeSceneChanged)
    Q_PROPERTY(bool orientationFramePending READ orientationFramePending NOTIFY orientationFramePendingChanged)
    Q_PROPERTY(bool screenAwakeRequested READ screenAwakeRequested NOTIFY screenAwakeRequestedChanged)

public:
    PreviewPlayer(const QString &root, const QString &data, const QString &apk = QString(), QObject *parent = nullptr);
    ~PreviewPlayer() override;
    void enableStoreWorkerTeardownTrace();
    QString status() const { return m_status; }
    bool showStatus() const { return !m_running || m_closing || (!m_nativeSceneAvailable && frame().isNull()); }
    bool startupFailed() const { return m_startupFailed; }
    QString frameCaptureStatus() const { return m_frameCaptureStatus; }
    bool frameCapturePending() const { return m_frameCapturePending; }
    bool frameCaptureEnabled() const { return m_frameCaptureEnabled; }
    int renderCap() const { return m_renderCap; }
    int backGestureEdgeDp() const { return m_backGestureEdgeDp; }
    void setBackGestureEdgeDp(int width) { m_backGestureEdgeDp = width; }
    bool closeOnBackGesture() const { return m_closeOnBackGesture; }
    bool backLeaveToManager() const { return m_backLeaveToManager; }
    int orientationMask() const { return m_orientationMask; }
    int exitStatus() const { return m_exitStatus; }
    void setCloseOnBackGesture(bool enabled) { m_closeOnBackGesture = enabled; }
    void setBackLeaveToManager(bool enabled) { m_backLeaveToManager = enabled; }
    void setCloseOnExit(bool enabled) { m_closeOnExit = enabled; }
    void setCloseToBackground(bool enabled) { m_closeToBackground = enabled; }
    void resumeFromBackground();
    void setSharedMicrog(bool enabled) { m_sharedMicrogEnabled = enabled; }
    void setSharedMicrogRoot(const QString &root) { m_sharedMicrogRoot = root; }
    void setStandaloneSettings(const QString &locale, const QString &theme, const QString &location);
    void setNativeUi(bool enabled) { m_auroraElements = enabled; }
    bool androidUiOnly() const { return !m_auroraElements; }
    void setDeniedPermissions(const QStringList &denied) { m_deniedPermissions = denied; }
    void setSystemTheme(bool dark, const QColor &accent);
    virtual QImage frame() const;
    quint64 frameSurfaceSequence(const QImage &frame) const;
    virtual QImage backPreview() const;
    virtual QSize backPreviewSourceSize() const;
    bool hasActivityFrameFor(int generation, bool gpu) const;
    virtual bool hasBackPreview() const;
    bool hasCurrentBackFrame() const;
    int backNavigationRootState() const;
    QString coverAppName() const;
    QString coverAppIcon() const;
    QString mediaTitle() const { return m_mediaState ? m_mediaTitle : QString(); }
    QString mediaArtist() const { return m_mediaState ? m_mediaArtist : QString(); }
    QString mediaArt() const { return m_mediaState ? m_mediaArt : QString(); }
    int mediaState() const { return m_mediaState; }
    QVariantList coverNotifications() const;
    QVariantList activeTransfers() const;
    bool notificationActivityKnown() const { return m_notificationHost != nullptr; }
    bool hasActiveNotifications() const;
    bool hasRecentTransfer() const;
    QStringList coverShortcuts() const;
    QVariantList nativeSceneCommands() const { return m_nativeSceneCommands; }
    int nativeSceneWidth() const { return m_nativeSceneWidth; }
    int nativeSceneHeight() const { return m_nativeSceneHeight; }
    bool nativeSceneAvailable() const { return m_nativeSceneAvailable; }
    bool orientationFramePending() const { return m_orientationFramePending; }
    bool screenAwakeRequested() const { return m_screenAwakeRequested; }
    quint64 orientationSurfaceSequence() const { return m_orientationSurfaceSequence; }
    void beginOrientationFrameWait();
    void cancelOrientationFrameWait();
    void expectOrientationFrame(quint64 sequence);
    void acceptOrientationFrame(quint64 sequence, int width, int height, bool nativeScene = false);
    quint64 coreSurfaceSequence() const;
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    void holdNativeScene(int generation);
    void releaseNativeSceneHold();
#endif
    bool nativeSceneReadyForSynchronization() const;
    bool mediaCanToggle() const;
    bool mediaCanNext() const;
    bool mediaCanPrevious() const;
    QImage currentBackFrame() const;
    void reportCurrentBackFrame();
    void start();
    void setAudio(AuroraAudioOutput *audio);
    void setPicker(AuroraPickerHost *picker);
    void setInstallHost(InstallRequestHost *host);
    void setSystemHost(const megler_system_host &host, const QString &appsDir);
    void setKeyboard(PreviewKeyboard *keyboard);
    void setRemoteKeyboard(const megler_keyboard_host &keyboard);
    void setCpuPresentationOnly(bool enabled) { m_cpuPresentationOnly = enabled; }
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    void setRemoteNativeSceneRequested(bool enabled) { m_remoteNativeSceneRequested = enabled; }
    PreviewSceneFrame nativeTypedSceneFrame() const { return m_nativeTypedSceneCommands; }
    quint64 nativeSceneSurfaceSequence() const { return m_nativeSceneSurfaceSequence; }
    void setNativeTypedSceneFrame(const PreviewSceneFrame &commands, int width, int height,
                                  quint64 surfaceSequence = 0);
    void clearNativeTypedSceneFrame();
    void setRemoteGpuCanvasPresentation(PreviewRemoteGpuCanvasPresent present, void *user,
                                        EmbeddedGpuTransport *transport)
    {
        m_remoteGpuCanvasPresent = present;
        m_remoteGpuCanvasUser = user;
        m_remoteGpuTransport = transport;
        m_remoteGpuCanvasFailed.storeRelease(0);
    }
#endif
    virtual void setSurface(PreviewSurface *surface);
    virtual void setViewport(qreal width, qreal height, qreal pixelRatio, int rotation = -1);
    virtual void setDisplayRotation(int rotation);
    void setScreenOrientations(int natural, int actual);
    int displayRotation() const { return m_displayRotation; }
    virtual bool usesGpuSurface() const { return true; }
    virtual bool usesNativeSceneRenderer() const { return m_nativeSceneRendererActive; }
    virtual bool nativeSceneRendererRequested() const
    {
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
        return !m_cpuPresentationOnly || m_remoteNativeSceneRequested;
#else
        return !m_cpuPresentationOnly;
#endif
    }
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    std::shared_ptr<PreviewGpuState> gpuState() const { return m_gpuState; }
#endif
    virtual bool touch(int phase, float x, float y, int pointer = 1);
    bool mouseSupported() const;
    bool mouse(int what, float x, float y, float amount);
    bool physicalKey(int androidKeyCode, bool down, int repeatCount, int metaState, int scanCode);
    virtual bool scroll(float x, float y, float vertical, float horizontal, int metaState);
    virtual bool hover(bool leaving, float x, float y, int metaState);
    Q_INVOKABLE virtual void close();
    Q_INVOKABLE virtual void closeToManager();
    Q_INVOKABLE virtual void back();
    Q_INVOKABLE bool gestureBack();
    Q_INVOKABLE virtual bool requestGestureBack();
    Q_INVOKABLE bool minimizeAfterBack();
    Q_INVOKABLE virtual bool hasFrameAfterGestureBack() const;
    Q_INVOKABLE virtual void endGestureFrameWait();
    Q_INVOKABLE void captureFramePair();
    Q_INVOKABLE void mediaToggle();
    Q_INVOKABLE void mediaNext();
    Q_INVOKABLE void mediaPrevious();
    Q_INVOKABLE void activateCoverShortcut(int index);
    Q_INVOKABLE QString coverShortcutIcon(int index) const;
    Q_INVOKABLE void reportCoverShortcutCount(int count);
    Q_INVOKABLE virtual void setNativeUiReady(bool ready);
    Q_INVOKABLE virtual bool nativeUiAction(int id, int action, int value);
    Q_INVOKABLE virtual bool nativeUiTextAction(int id, const QString &payload);
    Q_INVOKABLE bool setNativeWebViewItem(int id, QQuickItem *browser);
    Q_INVOKABLE virtual QString nativeWebViewCall(int id, const QString &request);
    Q_INVOKABLE bool nativeWebViewProfileRequest(int id, const QString &request);
    Q_INVOKABLE virtual bool nativeWebViewProfileResult(int id, const QString &reply);
    Q_INVOKABLE QObject *nativeWebViewInputSourceFor(int id);
    Q_INVOKABLE bool nativeWebViewInput(int id, const QVariantMap &command);
    Q_INVOKABLE bool nativeWebViewTouch(int id, const QString &phase, int pointer, qreal x, qreal y);
    Q_INVOKABLE bool nativeWebViewWheel(int id, qreal x, qreal y, qreal vertical, qreal horizontal);
    Q_INVOKABLE void nativeWebViewInputState(int id, bool visible);
    Q_INVOKABLE void nativeWebViewInputRefresh(int id);
    Q_INVOKABLE bool attachNativeTextInput(QObject *editor, int id, const QVariantMap &state);
    Q_INVOKABLE void nativeTextImeAction(int id);
    Q_INVOKABLE virtual void nativeUiClosed(int id);
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    Q_INVOKABLE void attachNativeSceneComposition(QObject *item);
    Q_INVOKABLE void detachNativeSceneComposition(QObject *item);
#endif

signals:
    void statusChanged();
    void frameCaptureStatusChanged();
    void frameCaptureEnabledChanged();
    void orientationMaskChanged();
    void frameChanged();
    void gestureBackResult(int result);
    void appBackgrounded();
    void windowDeactivationRequested();
    void backPreviewChanged();
    void backNavigationRootChanged();
    void mediaChanged();
    void pointerCapabilitiesChanged(bool scroll, bool hover);
    void coverIdentityChanged();
    void coverNotificationsChanged();
    void activeTransfersChanged();
    void coverShortcutsChanged();
    void nativeSceneChanged();
    void orientationFramePendingChanged();
    void screenAwakeRequestedChanged();
    void nativeUiRequest(int operation, int id, const QString &payload);
    void nativeUiHostLost();
    void finished();
    void returnToManagerRequested();

protected:
    void setScreenAwakeRequested(bool requested);
    void setBackNavigationRootState(int state);
    void resetNativeWebViewProfileRequests();
    bool deferNativeTextAction(int id, int action, int value);
    void updateNativeTextInput(int operation, int id, const QString &payload);
    PreviewSurface *previewSurface() const { return m_surface; }
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    QQuickItem *nativeSceneCaptureItem() const;
#endif
    void mirrorNativeSceneTouch(int phase, float x, float y, int pointer);

private slots:
    void orientationFrameSwapped(qulonglong serial);
    void deliverNativeWebViewProfileResult(int id, int epoch, const QString &reply);
    void publishFrame();
    void publishBackPreview();
    void requestBackPreviewCapture(qulonglong request);
    void requestCurrentBackFrameCapture();
    void cancelBackPreviewCapture(qulonglong request);
    void setRequestedOrientation(int requested);
    void finishFrameCapture();
    void updateFrameCaptureEnabled();
    void publishMedia();
    void dispatchNativeUiRequest(int operation, int id, const QString &payload);
    void updateCoverShortcuts();
    void advanceCoverShortcut();
    bool queueNativeSceneFrame(const QVariantList &commands, int width, int height);
    void setNativeSceneFrame(const QVariantList &commands, int width, int height);
    void publishNativeSceneFrame();
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    bool queueNativeTypedSceneFrame(const PreviewSceneFrame &commands, int width, int height);
    void publishNativeTypedSceneFrame();
    void publishSceneSurfaceLayers();
#endif
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    void requestGpuFrame();
#endif
    void applyWindowAwakeRequest(bool requested);
    void ended(int status, const QString &reason);

private:
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    bool rebuildSceneSurfaceLayers();
#endif
    virtual bool setBackWindowPaused(bool paused);
    bool hasCurrentInputFrame();
    static void MEGLER_CB presentPixels(void *user, const void *pixels, int width, int height, int stride);
    static void MEGLER_CB activityFrame(void *user, int generation, int transition);
    void activityFrameChanged(int generation, int transition);
    void invalidateBackPreview();
    void finishAsyncBackPreviewCapture(quint64 request, const QImage &image, const char *failure);
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    void releaseGpuCanvasFrameHold();
#endif
    void beginExternalFrame();
    void endExternalFrame();
    bool submitPixels(const void *pixels, int width, int height, int stride);
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    static int MEGLER_CB presentEglWindow(void *user, void *display, void *surface, int width, int height);
    static int MEGLER_CB presentEglLayer(void *user, int layer, void *display, void *surface, int width, int height);
    static bool MEGLER_CB presentEglViews(void *user, const void *pixels, int width, int height, int stride);
    static void MEGLER_CB placeEglLayer(void *user, int layer, int x, int y, int width, int height, int flags);
    void queueFrameCaptureResult();
#endif
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    static bool MEGLER_CB presentGpuCanvas(void *user, uint32_t texture, int width, int height);
    static bool MEGLER_CB releaseGpuCanvas(void *user, uint32_t texture);
    static bool MEGLER_CB presentRemoteGpuCanvas(void *user, uint32_t texture, int width, int height);
    static bool MEGLER_CB releaseRemoteGpuCanvas(void *user, uint32_t texture);
#endif
    static void MEGLER_CB appExited(void *user, int status, const char *reason);
    static void MEGLER_CB orientationRequested(void *user, int requested);
    static void MEGLER_CB windowAwakeRequested(void *user, bool requested);
    static bool MEGLER_CB requestNativeUi(void *user, int operation, int id, const char *payload);
    static void MEGLER_CB mediaStateReceived(void *user, int state, long long actions);
    static void MEGLER_CB mediaMetadataReceived(void *user, const char *title, const char *artist,
                                                const char *album, const uint32_t *art, int width, int height);
    void updateOrientationMask();
    void setStatus(const QString &status);
    void setFrameCaptureStatus(const QString &status);
    void cancelCoverShortcut();

    QString m_data;
    int m_renderCap;
    QByteArray m_localeUtf8;
    QString m_theme;
    QString m_location;
    bool m_auroraElements = true;
    QStringList m_deniedPermissions;
    bool m_systemDark = false;
    QColor m_systemAccent;
    QByteArray m_rootUtf8;
    QByteArray m_apkUtf8;
    QString m_sharedMicrogRoot;
    QByteArray m_splitsUtf8;
    QString m_status;
    QString m_coverAppName;
    QString m_mediaTitle;
    QString m_mediaArtist;
    QString m_mediaArt;
    int m_mediaState = 0;
    long long m_mediaActions = 0;
    QStringList m_coverShortcuts;
    QHash<int, QPointer<QQuickItem>> m_nativeWebViews;
    QHash<int, QPointer<NativeWebViewInput>> m_nativeWebViewInputs;
    int m_nativeWebViewProfileEpoch = 0;
    QSet<int> m_nativeWebViewIds;
    QVariantList m_nativeSceneCommands;
    int m_nativeSceneWidth = 0;
    int m_nativeSceneHeight = 0;
    bool m_orientationFramePending = false;
    bool m_orientationCandidateNativeScene = false;
    quint64 m_orientationSurfaceSequence = 0;
    quint64 m_orientationLayerWaitLoggedSequence = 0;
    quint64 m_orientationWaitSerial = 0;
    QMetaObject::Connection m_orientationSyncConnection;
    QMetaObject::Connection m_orientationSwapConnection;
    QVariantList m_pendingNativeSceneCommands;
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    PreviewSceneFrame m_nativeTypedSceneCommands;
    PreviewSceneFrame m_nativeBaseSceneCommands;
    int m_nativeBaseSceneWidth = 0;
    int m_nativeBaseSceneHeight = 0;
    int m_nativeBaseSceneGeneration = 0;
    quint64 m_nativeSceneSurfaceSequence = 0;
    quint64 m_nativeBaseSurfaceSequence = 0;
    quint64 m_pendingNativeSceneSurfaceSequence = 0;
    quint64 m_heldNativeSceneSurfaceSequence = 0;
    QAtomicInt m_surfaceSceneUpdateQueued = 0;
    bool m_surfaceClipUnsupported = false;
    PreviewSceneFrame m_pendingNativeTypedSceneCommands;
    PreviewSceneFrame m_heldNativeTypedSceneCommands;
    QPointer<PreviewSceneComposition> m_nativeSceneComposition;
    int m_pendingNativeSceneGeneration = 0;
    quint64 m_pendingNativeSceneExternalRevision = 0;
    quint64 m_heldNativeSceneExternalRevision = 0;
    quint64 m_nativeSceneRevision = 0;
    quint64 m_backCaptureSceneRevision = 0;
    QSize m_sceneBackSize;
#endif
    int m_pendingNativeSceneWidth = 0;
    int m_pendingNativeSceneHeight = 0;
    int m_heldNativeSceneWidth = 0;
    int m_heldNativeSceneHeight = 0;
    int m_heldNativeSceneGeneration = 0;
    QMutex m_nativeSceneMutex;
    bool m_nativeSceneUpdateQueued = false;
    bool m_nativeSceneHoldPending = false;
    int m_nativeSceneHoldGeneration = 0;
    int m_nativeSceneHoldCount = 0;
    int m_reportedCoverShortcutCount = -1;
    quint64 m_shortcutsGeneration = 0;
    quint64 m_shortcutGeneration = 0;
    quint64 m_shortcutToken = 0;
    int m_shortcutIndex = -1;
    QPointer<QQuickWindow> m_shortcutWindow;
    QMetaObject::Connection m_shortcutWindowConnection;
    QTimer *m_shortcutTimer = nullptr;
    QElapsedTimer m_shortcutWait;
    bool m_shortcutWindowAvailable = false;
    QString m_frameCaptureStatus;
    quint64 m_frameCaptureSequence = 0;
    bool m_frameCapturePending = false;
    bool m_frameCaptureEnabled = false;
    QAtomicInt m_frameCaptureResultQueued = 0;
    mutable QMutex m_frameMutex;
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    QMutex m_nativeWindowSubmitMutex;
#endif
    int m_backNavigationRootState = MEGLER_BACK_ROOT_UNKNOWN;
    QImage m_frame;
    quint64 m_frameSurfaceSequence = 0;
    QImage m_backPreview;
    QSize m_backPreviewSourceSize;
    QVector<QImage> m_backHistory;
    QVector<QSize> m_backHistorySourceSizes;
    QVector<quint64> m_backHistoryRequestIds;
    qint64 m_backHistoryDiscarded = 0;
    QImage m_currentBackFrame;
    QImage m_gestureCurrentBackFrame;
    QElapsedTimer m_currentBackCaptureTimer;
    QSharedPointer<QQuickItemGrabResult> m_currentBackGrab;
    quint64 m_currentBackCaptureSequence = 0;
    QAtomicInt m_currentBackFrameReported = 0;
    QSize m_backPreviewViewport = QSize(480, 800);
    int m_activityFrameGeneration = 0;
    int m_presentedActivityGeneration = 0;
    enum BackPreviewSource { NoBackPreviewSource, CpuBackPreviewSource, GpuBackPreviewSource, SceneBackPreviewSource };
    BackPreviewSource m_backPreviewSource = NoBackPreviewSource;
    BackPreviewSource m_backCaptureSource = NoBackPreviewSource;
    bool m_backPreviewIsCanvas = false;
    bool m_backCaptureCanvasHold = false;
    quint64 m_backCaptureRequest = 0;
    quint64 m_backCaptureCompleted = 0;
    const char *m_backCaptureFailure = nullptr;
    quint64 m_backCaptureRevision = 0;
    int m_backCaptureGeneration = 0;
    int m_backCaptureHistorySlot = -1;
    bool m_backCaptureAsync = false;
    QElapsedTimer m_backCaptureTimer;
    quint64 m_externalFrameRevision = 0;
    int m_externalFramesPending = 0;
    QWaitCondition m_backCaptureWait;
    QSharedPointer<QQuickItemGrabResult> m_backGrab;
    quint64 m_backGrabRequest = 0;
    bool m_activityFrameRegistered = false;
    QImage m_gestureFrame;
    bool m_framePending = false;
    bool m_awaitingGestureFrame = false;
    bool m_gestureFrameChanged = false;
    PreviewBackRequest *m_backRequest = nullptr;
    QMetaObject::Connection m_backVisibilityConnection;
    QMetaObject::Connection m_backActivationConnection;
    quint64 m_backMinimizeSerial = 0;
    bool m_backWindowPaused = false;
    bool m_running = false;
    bool m_screenAwakeRequested = false;
    bool m_starting = false;
    bool m_startupFailed = false;
    bool m_sharedMicrogEnabled = false;
    std::unique_ptr<SharedMicrogClientChannel> m_sharedMicrog;
    int m_exitStatus = 0;
    bool m_closing = false;
    bool m_backgrounded = false;
    bool m_backgroundFinished = false;
    bool m_closeOnExit = false;
    bool m_closeToBackground = false;
    bool m_closeOnBackGesture = false;
    bool m_backLeaveToManager = false;
    bool m_cpuPresentationOnly = false;
    bool m_remoteNativeSceneRequested = false;
    bool m_nativeSceneRendererActive = false;
    bool m_nativeSceneAvailable = false;
    bool m_nativeSceneTouchLogged = false;
    QMutex m_nativeUiMutex;
    QAtomicInt m_nativeUiReady = 0;
    QAtomicInt m_nativeUiId = 0;
    QAtomicInt m_nativeAppBarId = 0;
    QSet<int> m_nativeToastIds;
    bool m_nativeUiHostRegistered = false;
    struct NativeUiAction {
        int id;
        int action;
        int value;
        QString payload;
    };
    std::unique_ptr<NativeTextInput> m_nativeTextInput;
    QQueue<NativeUiAction> m_nativeUiActions;
    QTimer *m_nativeUiActionTimer = nullptr;
    void drainNativeUiActions();
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    PreviewRemoteGpuCanvasPresent m_remoteGpuCanvasPresent = nullptr;
    EmbeddedGpuTransport *m_remoteGpuTransport = nullptr;
    void *m_remoteGpuCanvasUser = nullptr;
    QAtomicInt m_remoteGpuCanvasFailed = 0;
#endif
    bool m_hasRemoteKeyboard = false;
    megler_keyboard_host m_remoteKeyboard = {};
    int m_backGestureEdgeDp = 32;
    int m_surfaceWidth = 480;
    int m_surfaceHeight = 800;
    int m_density = 160;
    bool m_hasViewport = false;
    int m_displayRotation = 0;
    int m_requestedOrientation = MEGLER_ORIENTATION_UNSPECIFIED;
    int m_naturalOrientation = 0;
    int m_actualOrientation = 0;
    int m_orientationMask = -1;
    QPointer<PreviewKeyboard> m_keyboard;
    QPointer<PreviewSurface> m_surface;
    QTimer *m_backgroundMonitor = nullptr;
    AuroraStorageHost m_storage;
    AuroraAudioOutput *m_audio = nullptr;
    AuroraPickerHost *m_picker = nullptr;
    InstallRequestHost *m_installHost = nullptr;
    megler_system_host m_systemHost = {};
    NotificationHost *m_notificationHost = nullptr;
    bool m_hasSystemHost = false;
    QByteArray m_appsDirUtf8;
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    std::shared_ptr<PreviewGpuState> m_gpuState;
    int m_gpuDisplayWaits = 0;
#endif
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    PreviewGpuCanvasHost m_gpuCanvas;
#endif
};

class PreviewSurface : public QQuickPaintedItem
{
    Q_OBJECT
    Q_PROPERTY(QObject *player READ player WRITE setPlayer NOTIFY playerChanged)
    Q_PROPERTY(qreal edgeZoneWidth MEMBER m_edgeZoneWidth)
    Q_PROPERTY(int pageOrientation READ pageOrientation WRITE setPageOrientation)
    Q_PROPERTY(bool backPreview READ isBackPreview WRITE setBackPreview)

public:
    explicit PreviewSurface(QQuickItem *parent = nullptr);
    ~PreviewSurface() override;
    QObject *player() const { return m_player; }
    void setPlayer(QObject *player);
    int pageOrientation() const { return m_pageOrientation; }
    void setPageOrientation(int orientation);
    bool isBackPreview() const { return m_backPreview; }
    void setBackPreview(bool enabled);
    void paint(QPainter *painter) override;
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    void requestGpuFrame();
#endif

signals:
    void playerChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *data) override;
    void touchEvent(QTouchEvent *event) override;
    void touchUngrabEvent() override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void hoverEnterEvent(QHoverEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void hoverLeaveEvent(QHoverEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void geometryChanged(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    bool guestPoint(const QPointF &point, bool requireInside, QPointF *out) const;
    bool sendTouch(int phase, const QPointF &point, int pointer = 1);
    bool sendMouseButtons(int buttons, const QPointF &point);
    void cancelTouches();
    void cancelPhysicalKeys();
    void sendHover(QHoverEvent *event);
    void cancelHover();
    QRectF imageTarget(const QImage &image) const;
    QRectF imageTarget(const QSize &size) const;
    void startWheelGesture();
    void advanceWheelGesture();
    void cancelWheelGesture();
    void scheduleViewport();
    void updateViewport();
    int displayRotation();
    QPointer<PreviewPlayer> m_player;
    bool m_backPreview = false;
    int m_pageOrientation = 0;
    int m_loggedNative = -2;
    int m_loggedActual = -2;
    int m_loggedPrimary = -2;
    int m_loggedRotation = -2;
    bool m_pressed = false;
    bool m_mouseSource = false;
    bool m_hovering = false;
    bool m_mouseCanHover = true;
    QPointer<QQuickWindow> m_hoverWindow;
    QPointF m_lastHoverPoint;
    int m_lastHoverMeta = 0;
    QMap<int, int> m_fingers;
    struct PhysicalKeyState { int repeatCount; int scanCode; };
    QHash<int, PhysicalKeyState> m_pressedPhysicalKeys;
    bool m_physicalBackPressed = false;
    bool m_backPressed = false;
    qreal m_edgeZoneWidth = 32;
    QPointF m_lastPoint;
    QTimer *m_wheelTimer;
    QTimer *m_viewportTimer;
    QPointF m_wheelPoint, m_wheelStart, m_wheelEnd, m_wheelLast;
    QPointF m_wheelPending;
    int m_wheelStep = 0;
    bool m_wheelActive = false;
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
    PreviewGpuItem *m_gpuItem = nullptr;
#endif
};

#endif
