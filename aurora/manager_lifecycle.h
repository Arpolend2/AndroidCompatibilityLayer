#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_MANAGER_LIFECYCLE_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_MANAGER_LIFECYCLE_H

#include "external_apk_receiver.h"
#include "shared_microg_ipc.h"
#include "shared_microg_supervisor.h"

#include <QHash>
#include <QImage>
#include <QList>
#include <QPointer>
#include <QPointF>
#include <QQuickPaintedItem>
#include <QSet>
#include <QTimer>
#include <QVariantMap>
#include <functional>
#include <memory>

class PreviewKeyboard;
class NativeWebViewInput;
class QMouseEvent;
class QPainter;
class QQuickItem;
class QRectF;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
class PreviewGpuState;
class PreviewGpuItem;
#endif

class ManagerLifecycle : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool authenticationUiActive READ authenticationUiActive NOTIFY authenticationUiChanged)
    Q_PROPERTY(bool authenticationFrameAvailable READ authenticationFrameAvailable NOTIFY authenticationFrameChanged)
    Q_PROPERTY(QImage authenticationFrame READ authenticationFrame NOTIFY authenticationFrameChanged)
public:
    enum ForwardResult { NoOwner, Delivered, Unavailable, Failed };

    explicit ManagerLifecycle(const std::function<bool()> &showGui, QObject *parent = nullptr,
                              int idleMilliseconds = 60000);
    ~ManagerLifecycle() override;
    bool start(bool background, QString *error);
    bool configureSharedMicrogWorker(const QString &program, const QStringList &arguments,
                                     const SharedMicrogProviderObject::PackageResolver &packageResolver,
                                     QString *error);
    bool configureSharedMicrogWorker(const QString &program, const QStringList &arguments,
                                     const SharedMicrogProviderObject::PackageResolver &packageResolver,
                                     const SharedMicrogProviderObject::ApkMetadataResolver &metadataResolver,
                                     QString *error);
    void disableSharedMicrogWorker();
    void enableSharedMicrogBackground();
    bool pauseSharedMicrogForVaultPreview(QString *error);
    void resumeSharedMicrogAfterVaultPreview();
    static SharedMicrogProviderObject::PackageResolver registryPackageResolver(
        const QString &identityDirectory);
    void setKeepAlive(bool keepAlive);
    void setSharedMicrogAndroidRoot(const QString &path) { m_provider.setAndroidRoot(path); }
    void refreshSharedMicrogProvider() { m_provider.refreshProviderSetting(); }
    bool submit(const QStringList &arguments) { return m_receiver.submit(arguments); }
    bool recordStoreResult(const QString &path, bool installed, const QByteArray &fingerprint)
    { return m_receiver.recordStoreResult(path, installed, fingerprint); }
    void setLibraryApps(const QString &contents) { m_receiver.setLibraryApps(contents); }
    bool authenticationUiActive() const { return m_authUiChannel != 0; }
    bool authenticationFrameAvailable() const { return !authenticationFrameSize().isEmpty(); }
    QImage authenticationFrame() const { return m_authFrame; }
    QSize authenticationFrameSize() const;
    void setAuthenticationKeyboard(PreviewKeyboard *keyboard);
    Q_INVOKABLE bool authenticationTouch(int phase, int x, int y);
    Q_INVOKABLE void authenticationBack();
    Q_INVOKABLE void cancelAuthentication();
    Q_INVOKABLE void setAuthenticationSurface(QObject *surface, int pixelWidth, int pixelHeight);
    Q_INVOKABLE bool nativeUiAction(int id, int action, int value);
    Q_INVOKABLE bool nativeUiTextAction(int id, const QString &payload);
    Q_INVOKABLE void nativeUiClosed(int id);
    Q_INVOKABLE bool setNativeWebViewItem(int id, QObject *browser);
    Q_INVOKABLE QObject *nativeWebViewInputSourceFor(int id);
    Q_INVOKABLE bool nativeWebViewInput(int id, const QVariantMap &command);
    Q_INVOKABLE bool nativeWebViewTouch(int id, const QString &phase,
                                        int pointer, qreal x, qreal y);
    Q_INVOKABLE bool nativeWebViewWheel(int id, qreal x, qreal y,
                                        qreal vertical, qreal horizontal);
    Q_INVOKABLE void nativeWebViewInputState(int id, bool visible);
    Q_INVOKABLE void nativeWebViewInputRefresh(int id);
    Q_INVOKABLE bool nativeWebViewProfileRequest(int id, const QString &request);
    Q_INVOKABLE bool nativeWebViewProfileResult(int id, const QString &reply);
    Q_INVOKABLE QString nativeWebViewCall(int id, const QString &request);
    Q_INVOKABLE void deliverAuthenticationWebViewProfileResult(int id, quint64 channel,
                                                               quint64 generation,
                                                               const QString &reply);
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    std::shared_ptr<PreviewGpuState> authenticationGpuState() const { return m_authGpuState; }
    Q_INVOKABLE void authenticationGpuAccepted(quint64 channel, quint64 generation, quint64 revision,
                                               int width, int height);
#endif
    void setAuthenticationViewport(const QSize &pixels, int density, int rotation);
    void invalidateAuthenticationViewport();
    void setLaunchHandler(const std::function<void(const QString &, const std::function<void(const QString &)> &)> &handler)
    { m_receiver.setLaunchHandler(handler); }
    void setActivityLaunchHandler(const ExternalApkReceiver::ActivityLaunchHandler &handler)
    { m_receiver.setActivityLaunchHandler(handler); }
    static QStringList launchFileArguments(const QStringList &arguments);
    static ForwardResult forwardToRunningManager(const QStringList &arguments, QString *error);

signals:
    void fileRequested(const QString &path);
    void fileRejected(const QString &message);
    void standaloneLaunchFailed(const QString &package, const QString &message);
    void authenticationUiChanged();
    void authenticationFrameChanged();
    void authenticationWebViewRequest(quint64 channelId, quint64 generation,
                                      int operation, int webViewId, const QString &payload);

private:
    struct ClientAppMetadata {
        QByteArray payload;
        QByteArray appsLine;
        QList<QByteArray> previousAppsLines;
        QByteArray previousActivities;
        bool hadAppsFile = false;
        bool hadActivities = false;
        QSet<quint64> channels;
    };
    bool showGui();
    void noteRequest();
    bool publishClientAppMetadata(const QString &package, const QByteArray &payload,
                                  quint64 channelId, QString *error);
    void releaseClientAppMetadata(quint64 channelId);
    bool writeClientAppsList(QString *error);
    void closeAuthenticationUi(quint64 channelId);
    void acceptAuthenticationFrame(quint64 channelId, const QImage &frame);
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    void submitPendingAuthenticationGpuFrame();
    void rejectPendingAuthenticationGpuFrame();
#endif
    bool sendAuthenticationText(const QString &text);
    bool sendAuthenticationTextKey(int key);
    void sendAuthenticationKeyboardClosed();
    void sendAuthenticationKeyboardHeight(int height);

    std::function<bool()> m_showGui;
    bool m_background = false;
    bool m_keepAlive = false;
    QTimer m_idle;
    QTimer m_microgRestart;
    bool m_microgBackground = false;
    bool m_microgVaultPaused = false;
    bool m_resumeMicrogAfterVault = false;
    ExternalApkReceiver m_receiver;
    SharedMicrogSupervisor m_worker;
    SharedMicrogProviderObject m_provider;
    QString m_appsDirectory;
    QHash<QString, ClientAppMetadata> m_clientAppMetadata;
    QHash<quint64, QString> m_clientAppChannels;
    quint64 m_authUiChannel = 0;
    QImage m_authFrame;
    QImage m_pendingAuthFrame;
    QSize m_authViewport;
    int m_authDensity = 0;
    int m_authRotation = 0;
    bool m_authFrameCurrent = false;
    bool m_authViewportPending = false;
    bool m_authAwaitingViewportFrame = false;
    enum AuthenticationFramePath { NoFramePath, CpuFramePath, GpuFramePath };
    AuthenticationFramePath m_authFramePath = NoFramePath;
    QPointer<PreviewKeyboard> m_authKeyboard;
    QPointer<QQuickItem> m_authSurface;
    QHash<int, QPointer<QQuickItem>> m_authWebViews;
    QHash<int, QPointer<NativeWebViewInput>> m_authWebViewInputs;
    QSet<int> m_authWebViewIds;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    std::shared_ptr<PreviewGpuState> m_authGpuState;
    QSize m_authGpuFrameSize;
    quint64 m_authFrameRevision = 0;
    std::unique_ptr<AuroraDmaBufFrame> m_pendingAuthGpuFrame;
    std::function<void(quint64, bool)> m_pendingAuthGpuCompletion;
    QTimer m_pendingAuthGpuTimer;
#endif
};

class SharedMicrogAuthSurface : public QQuickPaintedItem
{
    Q_OBJECT
    Q_PROPERTY(QObject *host READ host WRITE setHost NOTIFY hostChanged)
    Q_PROPERTY(int pageOrientation READ pageOrientation WRITE setPageOrientation)
public:
    explicit SharedMicrogAuthSurface(QQuickItem *parent = nullptr);
    QObject *host() const { return m_host; }
    void setHost(QObject *host);
    int pageOrientation() const { return m_pageOrientation; }
    void setPageOrientation(int orientation);
    void paint(QPainter *painter) override;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    Q_INVOKABLE void requestGpuFrame();
#endif

signals:
    void hostChanged();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void geometryChanged(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    void scheduleViewport();
    void updateViewport();
    bool sendTouch(int phase, const QPointF &point);
    QRectF imageTarget(const QSize &frame) const;
    QPointer<ManagerLifecycle> m_host;
    QPointF m_lastTouch;
    bool m_pressed = false;
    int m_lastGuestX = 0;
    int m_lastGuestY = 0;
    int m_pageOrientation = int(Qt::PrimaryOrientation);
    int m_rotation = 0;
    QTimer m_viewportTimer;
    QMetaObject::Connection m_screenConnection;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    PreviewGpuItem *m_gpuItem = nullptr;
#endif
};

#endif
