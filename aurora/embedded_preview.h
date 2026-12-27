#ifndef ANDROID_COMPATIBILITY_LAYER_EMBEDDED_PREVIEW_H
#define ANDROID_COMPATIBILITY_LAYER_EMBEDDED_PREVIEW_H

#include "preview.h"
#include "preview_sessions.h"
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
#include "embedded_gpu_transport.h"
#endif
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
#include "embedded_scene_resources.h"
#include "embedded_scene_sender.h"
#endif

#include <QAtomicInt>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMutex>
#include <QPointer>
#include <QQuickItemGrabResult>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QWaitCondition>
#include <memory>
#include <QTimer>

class QProcess;
class QEventLoop;
class PreviewKeyboard;
class AuroraPickerHost;
class StandaloneApkExport;

class EmbeddedChannel : public QObject
{
    Q_OBJECT
public:
    explicit EmbeddedChannel(QObject *parent = nullptr);
    void attach(QLocalSocket *socket);
    void reset();
    bool send(const QJsonObject &message);
    // Operation zero returns text to Android; the other supported operations are WebView requests.
    bool sendUiPayload(int operation, int id, const QString &payload);
    bool sendFrame(const QImage &frame, quint64 surfaceEpoch = 0);
    quint64 receivedFrameSurfaceEpoch() const { return m_receivedFrameSurfaceEpoch; }
    bool sendScene(const QByteArray &scene, quint64 surfaceEpoch = 0);
    quint64 receivedSceneSurfaceEpoch() const { return m_receivedSceneSurfaceEpoch; }
    QString createSharedFrames();
    void useSharedFrames(const QString &path);
    void disableSharedFrames();
    bool connected() const;
signals:
    void message(const QJsonObject &message);
    void frame(const QImage &frame);
    void scene(const QByteArray &data);
    void failed(const QString &reason);
private:
    void read();
    void fail(const QString &reason);
    QPointer<QLocalSocket> m_socket;
    QByteArray m_input;
    std::unique_ptr<QTemporaryDir> m_sharedDirectory;
    std::unique_ptr<QTemporaryFile> m_sharedReader;
    QFile m_sharedWriter;
    bool m_failed = false;
    quint64 m_receivedFrameSurfaceEpoch = 0;
    quint64 m_receivedSceneSurfaceEpoch = 0;
};

class EmbeddedPreview : public PreviewPlayer, public EmbeddedEndpoint
{
    Q_OBJECT
    Q_PROPERTY(QString status READ remoteStatus NOTIFY remoteStatusChanged)
    Q_PROPERTY(bool showStatus READ remoteShowStatus NOTIFY remoteStatusChanged)
    Q_PROPERTY(bool splashPresented READ splashPresented NOTIFY splashPresentedChanged)
    Q_PROPERTY(QVariantList storeDownloads READ storeDownloads NOTIFY storeDownloadsChanged)
public:
    explicit EmbeddedPreview(QObject *parent = nullptr);
    ~EmbeddedPreview() override { cancelWebViewCalls(); }
    void setCpuFrameTransportOnly()
    {
        m_cpuFrameTransportOnly = true;
    }
    bool listen(QProcess *process, QString *error) override;
    QString endpoint() const override;
    bool stopping() const override { return m_stopping; }
    bool nativeSceneRendererRequested() const override
    {
#ifdef ACL_TEST_LEGACY_EMBEDDED_GPU
        if (m_testLegacyGpu) return false;
#endif
        return !m_cpuFrameTransportOnly;
    }
#ifdef ACL_TEST_LEGACY_EMBEDDED_GPU
    void useLegacyGpuForTest() { m_testLegacyGpu = true; }
#endif
    bool usesNativeSceneRenderer() const override
    {
        return nativeSceneRendererRequested() && nativeSceneAvailable();
    }
    bool usesGpuSurface() const override
    {
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION)
        return !m_cpuFrameTransportOnly;
#else
        return false;
#endif
    }
    void setRemoteKeyboard(PreviewKeyboard *keyboard);
    Q_INVOKABLE void setRemoteTheme(bool dark, const QColor &accent);
    Q_INVOKABLE QString nativeWebViewCall(int id, const QString &request) override;
    Q_INVOKABLE bool nativeWebViewProfileResult(int id, const QString &reply) override;
    QString remoteStatus() const { return m_status; }
    bool remoteShowStatus() const { return !m_status.isEmpty(); }
    bool splashPresented() const { return m_splashPresented; }
    QVariantList storeDownloads() const { return m_storeDownloads; }
    void setSurface(PreviewSurface *surface) override;
    QImage frame() const override { return m_frame; }
    QImage backPreview() const override { return m_remoteBackPreview; }
    QSize backPreviewSourceSize() const override { return m_remoteBackPreviewSourceSize; }
    bool hasBackPreview() const override { return !m_remoteBackPreview.isNull(); }
    Q_INVOKABLE bool hasFrameAfterGestureBack() const override;
    Q_INVOKABLE void endGestureFrameWait() override;
    void beginBackFrameWait();
    bool touch(int phase, float x, float y, int pointer = 1) override;
    bool scroll(float x, float y, float vertical, float horizontal, int metaState) override;
    bool hover(bool leaving, float x, float y, int metaState) override;
    void back() override;
    Q_INVOKABLE bool requestGestureBack() override;
    Q_INVOKABLE void returnToManagerAfterBack();
    Q_INVOKABLE bool setStorePageActive(bool active);
    Q_INVOKABLE void closeStoreWhenIdle();
    Q_INVOKABLE void cancelStoreCloseWhenIdle();
    void setViewport(qreal width, qreal height, qreal ratio, int rotation = -1) override;
    void setDisplayRotation(int rotation) override;
    void expectRestart();
    Q_INVOKABLE void close() override;
    Q_INVOKABLE void closeToManager() override;
    Q_INVOKABLE void stop();
    Q_INVOKABLE void setUiReady(bool ready);
    Q_INVOKABLE void setNativeUiReady(bool ready) override;
    Q_INVOKABLE bool nativeUiAction(int id, int action, int value) override;
    Q_INVOKABLE bool nativeUiTextAction(int id, const QString &payload) override;
    Q_INVOKABLE void nativeUiClosed(int id) override;
    Q_INVOKABLE void selected(const QString &token, const QString &path);
    Q_INVOKABLE void selectedMany(const QString &token, const QStringList &paths);
    Q_INVOKABLE void validatePhoto(const QString &token, const QString &path);
    Q_INVOKABLE void confirmPhoto(const QString &token);
    Q_INVOKABLE void canceled(const QString &token);
    Q_INVOKABLE void showFailed(const QString &token);
    Q_INVOKABLE bool completeUninstall(const QString &packageName);
signals:
    void remoteStatusChanged();
    void splashPresentedChanged();
    void showPicker(const QString &token, const QStringList &filters, bool multiple);
    void showUninstallInstructions(const QString &packageName);
    void uninstallCheckFailed(const QString &packageName);
    void showPhoto(const QString &token, const QString &path);
    void closePhoto(const QString &token);
    void photoValidated(const QString &token, bool valid);
    void channelError(const QString &reason);
    void shutdownComplete();
    void storeAutoCloseInterrupted();
    void storeDownloadsChanged();
private slots:
    void splashFrameSwapped(int generation);
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    void gpuFrameReady(int width, int height, quint64 surfaceEpoch);
#endif
private:
    struct PendingWebViewCall {
        QEventLoop *loop = nullptr;
        QString reply;
        bool succeeded = false;
        bool completed = false;
    };
    void cancelWebViewCalls();
    void setSplashWindow(QQuickWindow *window);
    bool setBackWindowPaused(bool paused) override;
    void acceptPending();
    void receive(const QJsonObject &message);
    void noteRemoteFrame(bool changed);
    void clearRemoteBackHistory();
    void prepareRemoteBackHistory(int request, int transition, bool capture, bool asynchronous);
    void finishRemoteBackHistory(int request, bool commit);
    void replyRemoteBackHistory(int request);
    void updateRemoteBackPreview();
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    void receiveGpuFrame(AuroraDmaBufFrame &&frame);
#endif
    void command(const QString &type, const QJsonObject &values = QJsonObject());
    QTemporaryDir m_directory;
    QLocalServer m_server;
    QTimer m_connectionTimer;
    EmbeddedChannel m_channel;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    EmbeddedGpuTransport m_gpuTransport;
    EmbeddedSceneResources m_sceneResources;
    bool m_sceneMode = false;
    bool m_sceneLogged = false;
    QString m_gpuEndpoint;
    QAtomicInt m_suppressCpuFrames = 0;
#endif
    QPointer<QProcess> m_process;
    QPointer<PreviewKeyboard> m_keyboard;
    QImage m_frame;
    QVector<QImage> m_remoteBackHistory;
    QVector<QSize> m_remoteBackHistorySourceSizes;
    qint64 m_remoteBackHistoryDiscarded = 0;
    QImage m_remoteBackPreview;
    QSize m_remoteBackPreviewSourceSize;
    QImage m_remoteBackStagedFrame;
    QSize m_remoteBackStagedSourceSize;
    QSharedPointer<QQuickItemGrabResult> m_remoteBackGrab;
    quint64 m_remoteFrameRevision = 0;
    int m_remoteBackStageRequest = 0;
    int m_remoteBackStageTransition = 0;
    bool m_remoteBackStageReplied = false;
    bool m_remoteBackStageAsync = false;
    QElapsedTimer m_remoteBackCaptureTimer;
    bool m_remoteBackStageGpu = false;
    bool m_remoteBackStageScene = false;
    bool m_remoteBackWaitingForFrame = false;
    bool m_remoteBackFrameChanged = false;
    bool m_remoteFrameCurrent = false;
    bool m_splashPresented = false;
    int m_splashGeneration = 1;
    QMetaObject::Connection m_splashSurfaceConnection;
    QMetaObject::Connection m_splashSyncConnection;
    QMetaObject::Connection m_splashSwapConnection;
    bool m_cpuFrameTransportOnly = false;
#ifdef ACL_TEST_LEGACY_EMBEDDED_GPU
    bool m_testLegacyGpu = false;
#endif
    QString m_status;
    QVariantList m_storeDownloads;
    qreal m_width = 0, m_height = 0, m_ratio = 1;
    int m_orientationEpoch = 0;
    bool m_stopping = false;
    bool m_restarting = false;
    bool m_ready = false;
    bool m_remoteScrollSupported = false;
    bool m_remoteHoverSupported = false;
    bool m_nativeUiRemoteReady = false;
    QHash<int, PendingWebViewCall *> m_pendingWebViewCalls;
    int m_webViewCallSerial = 0;
    int m_backRequestSerial = 0;
    int m_pendingBackRequest = 0;
    bool m_ignorePendingBackResult = false;
    bool m_remoteWindowPaused = false;
    bool m_storeBackgroundNotified = false;
    bool m_storeAutoClosePending = false;
    int m_storeAutoCloseSerial = 0;
    int m_storeAutoCloseCommit = 0;
    bool m_dark = false;
    QColor m_accent;
};

class EmbeddedPreviewChild : public QObject
{
    Q_OBJECT
public:
    EmbeddedPreviewChild(PreviewPlayer *player, AuroraPickerHost *picker, QObject *parent = nullptr);
    ~EmbeddedPreviewChild() override;
    bool enableBackFrameHistory();
    bool enableBackgroundNotification();
    void setStoreExporter(StandaloneApkExport *exporter);
    bool connectTo(const QString &endpoint, QString *error);
    void notifyShutdownComplete();
    megler_keyboard_host keyboardHost();
signals:
    void ready();
    void failed(const QString &reason);
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    void gpuChannelConnected();
#endif
private slots:
    void showKeyboard(int kind, int flags, int enter);
    void hideKeyboard();
    void notifyAppBackgrounded();
    void notifyBackNavigationRoot(int state);
    void prepareBackHistory(int request, int transition, bool capture, int previousGeneration);
    void finishBackHistory(int request, bool commit);
    void processAsyncBackHistory();
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    void notifyGpuFallback();
#endif
private:
    struct BackHistoryRequest {
        int request;
        int transition;
        bool capture;
        int previousGeneration;
        bool holdScene;
    };
    static void MEGLER_CB activityFrame(void *user, int generation, int transition);
    void activityFrameChanged(int transition, bool capture, int previousGeneration);
    void sendBackHistoryWhenReady();
    static void MEGLER_CB requestShow(void *user, int kind, int flags, int enter);
    static void MEGLER_CB requestHide(void *user);
    static void MEGLER_CB appBackgrounded(void *user);
    static void MEGLER_CB backNavigationRoot(void *user, int state);
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    static bool MEGLER_CB presentGpuCanvas(void *user, uint32_t texture, int width, int height);
#endif
    void receive(const QJsonObject &message);
    void sendFrame();
    void sendStatus();
    void sendStoreDownloads();
    void syncWindowPaused();
    void checkStoreAutoClose();
    void maybeStart();
    void command(const QString &type, const QJsonObject &values = QJsonObject());
    PreviewPlayer *m_player;
    AuroraPickerHost *m_picker;
    QLocalSocket m_socket;
    EmbeddedChannel m_channel;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    EmbeddedGpuTransport m_gpuTransport;
    std::unique_ptr<EmbeddedSceneSender> m_sceneSender;
    QAtomicInt m_gpuPresenting = 0;
    QAtomicInt m_gpuFailed = 0;
    QAtomicInt m_gpuActiveLogged = 0;
#endif
    bool m_frameOutstanding = false;
    quint64 m_orientationSurfaceSequence = 0;
    quint64 m_orientationEpoch = 0;
    QMutex m_orientationMutex;
    bool m_framePending = false;
    qint64 m_sentFrameKey = 0;
    QMutex m_historyMutex;
    QWaitCondition m_historyWait;
    int m_historySequence = 0;
    QQueue<BackHistoryRequest> m_asyncBackHistory;
    QAtomicInt m_historyAsync = 0;
    QAtomicInt m_nativeSceneHistoryAsync = 0;
    int m_asyncBackHistoryActive = 0;
    bool m_asyncBackHistoryActiveHold = false;
    int m_historyGeneration = 0;
    int m_historyWaiting = 0;
    bool m_historyAcknowledged = false;
    int m_historyDeferredRequest = 0;
    int m_historyDeferredTransition = 0;
    bool m_historyDeferredCapture = false;
    bool m_historyObserverRegistered = false;
    bool m_backNavigationRootObserverRegistered = false;
    bool m_statusSent = false;
    bool m_uiReady = false;
    bool m_haveViewport = false;
    bool m_startScheduled = false;
    bool m_stopping = false;
    int m_gestureBackRequest = 0;
    bool m_windowPaused = false;
    bool m_windowPauseApplied = false;
    bool m_backgroundObserverRegistered = false;
    StandaloneApkExport *m_storeExporter = nullptr;
    int m_storeDownloadCountLogged = -1;
    QTimer m_storeCloseTimer;
    int m_storeCloseRequest = 0;
    int m_storeCloseBlockReason = -1;
    uint64_t m_storeObservedActivity = UINT64_MAX;
    QString m_lastStatus;
};

#endif
