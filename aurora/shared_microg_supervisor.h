#ifndef ANDROID_COMPATIBILITY_LAYER_SHARED_MICROG_SUPERVISOR_H
#define ANDROID_COMPATIBILITY_LAYER_SHARED_MICROG_SUPERVISOR_H

#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <functional>

#include <sys/types.h>
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
#include "embedded_gpu_transport.h"
#include "embedded_scene_resources.h"
#endif

class QSocketNotifier;
class QEventLoop;

class SharedMicrogSupervisor : public QObject
{
    Q_OBJECT
public:
    explicit SharedMicrogSupervisor(QObject *parent = nullptr);
    ~SharedMicrogSupervisor() override;

    bool configure(const QString &program, const QStringList &arguments, QString *error);
    bool isConfigured() const { return !m_program.isEmpty(); }
    bool openChannel(const QString &package, int uid, int pid, quint64 channelId,
                     int serverFd, QString *error);
    bool requestGoogleAccount(QString *error);
    bool requestSettingsAsync(const std::function<void(bool, const QString &)> &completion,
                              QString *error);
    bool sendTouch(quint64 channelId, int phase, int pointer, int x, int y);
    bool sendBack(quint64 channelId);
    bool closeAuthenticationUi(quint64 channelId);
    bool sendText(quint64 channelId, const QByteArray &text);
    bool sendTextKey(quint64 channelId, int key);
    bool sendKeyboardClosed(quint64 channelId);
    bool sendKeyboardHeight(quint64 channelId, int height);
    bool sendUiResize(quint64 channelId, int width, int height, int density, int rotation,
                      quint64 surfaceEpoch = 0);
    bool sendWebViewAction(quint64 channelId, int id, int action, int value);
    bool sendWebViewText(quint64 channelId, int id, const QString &payload);
    bool sendWebViewProfileResult(quint64 channelId, int id, const QString &payload);
    QString webViewCall(quint64 channelId, int id, const QString &payload);
    bool webViewReply(quint64 channelId, int id, bool succeeded, const QString &payload);
    quint64 authenticationGeneration(quint64 channel) const
    { return channel == m_authUiChannel ? m_authUiGeneration : 0; }
    bool startRetained(QString *error);
    bool startRetainedAsync(QString *error);
    bool startAsync(QString *error);
    bool isReady() const { return m_ready; }
    void releaseRetention();
    void closeChannel(quint64 channelId);
    void stop();
    bool gpuTransportAvailable() const
    {
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
        return m_gpuTransport.connected();
#else
        return false;
#endif
    }
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    typedef std::function<bool(AuroraDmaBufFrame &&, const std::function<void(quint64, bool)> &)> GpuFrameHandler;
    void setGpuFrameHandler(const GpuFrameHandler &handler) { m_gpuFrameHandler = handler; }
#endif

signals:
    void workerDied();
    void workerReady();
    void channelDisconnected(quint64 channelId);
    void authenticationUiChanged(quint64 channelId, bool active);
    void authenticationFrameChanged(quint64 channelId, const QImage &frame, quint64 surfaceEpoch);
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    void authenticationSceneChanged(quint64 channelId, quint64 generation,
                                    const PreviewSceneFrame &commands, int width, int height, quint64 surfaceEpoch);
#endif
    void authenticationKeyboardRequested(quint64 channelId, int kind, int flags, int enter);
    void authenticationKeyboardHidden(quint64 channelId);
    void webViewRequest(quint64 channelId, quint64 generation, int operation,
                        int webViewId, const QString &payload);

private:
    enum MessageType { Ready = 1, Open = 2, Close = 3, Stop = 4, Ack = 5, Nack = 6,
                       Disconnected = 7, UiStarted = 8, UiFinished = 9,
                       KeyboardShow = 10, KeyboardHide = 11, Touch = 12, Back = 13,
                       TextCommit = 14, TextKey = 15, KeyboardClosed = 16,
                       KeyboardHeight = 17, FrameDelivered = 18,
                       FrameSuppressed = 19, FrameSendFailed = 20, UiResize = 21,
                       WebViewRequest = 22, WebViewCall = 23, WebViewCallResult = 24,
                       WebViewAction = 25, WebViewText = 26, WebViewProfileResult = 27,
                       RequestGoogleAccount = 29, RequestSettings = 30, CloseAuthenticationUi = 31 };
    struct Message {
        MessageType type;
        quint64 channelId;
        quint32 uid;
        quint32 pid;
        quint32 packageLength;
        QByteArray payload;
    };

    bool start(QString *error);
    bool startAttempt(bool gpu, QString *error, bool asynchronous = false);
    void finishAsyncStartup();
    bool handleSettingsReply(const Message &message);
    void finishSettingsRequest(bool success, const QString &error);
    bool sendMessage(MessageType type, quint64 channelId, quint32 uid, quint32 pid,
                     const QByteArray &package, int fd, QString *error);
    bool sendWebViewMessage(MessageType type, quint64 channelId, int id, int operation,
                            const QByteArray &payload, QString *error);
    bool waitForReply(MessageType expected, quint64 channelId, QString *error,
                      bool *rejected = nullptr, bool *disconnected = nullptr,
                      bool reportDeath = true);
    bool receiveMessage(Message *message, QString *error, bool *wouldBlock = nullptr);
    bool receiveFrame(QImage *frame, quint64 *channelId, quint64 *generation, quint64 *surfaceEpoch,
                      QString *error, bool *wouldBlock);
    void handleWorkerEvent(const Message &message);
    bool checkChild(bool reportDeath);
    void readUnsolicited();
    void readFrames();
    void handleDisconnected(quint64 channelId);
    void failWorker(bool notify = true);
    void reapChild();
    void closeControlSocket();
    void closeFrameSocket();

    QString m_program;
    QStringList m_arguments;
    pid_t m_pid = -1;
    int m_controlFd = -1;
    int m_frameFd = -1;
    bool m_ready = false;
    bool m_starting = false;
    bool m_asyncMode = false;
    bool m_startingGpu = false;
    bool m_stopping = false;
    bool m_retainWithoutClients = false;
    QSet<quint64> m_channels;
    QSet<quint64> m_usedChannelIds;
    QSet<quint64> m_closedChannelIds;
    QSet<quint64> m_openingChannels;
    QSet<quint64> m_closingChannels;
    QSet<quint64> m_disconnectedChannels;
    QSocketNotifier *m_socketNotifier = nullptr;
    QSocketNotifier *m_frameNotifier = nullptr;
    QTimer m_reaper;
    QTimer m_startupTimer;
    QTimer m_settingsRequestTimer;
    std::function<void(bool, const QString &)> m_settingsRequest;
    quint64 m_frameSequence = 0;
    quint64 m_frameChannel = 0;
    quint64 m_frameGeneration = 0;
    quint64 m_frameSurfaceEpoch = 0;
    QByteArray m_frameBuffer;
    int m_frameWidth = 0;
    int m_frameHeight = 0;
    int m_frameStride = 0;
    quint32 m_frameOffset = 0;
    bool m_frameIsScene = false;
    quint64 m_authUiChannel = 0;
    quint64 m_authUiGeneration = 0;
    quint64 m_lastUiGeneration = 0;
    quint64 m_lastFrameChannel = 0;
    quint64 m_lastFrameGeneration = 0;
    quint64 m_lastFrameSurfaceEpoch = 0;
    QImage m_lastFrame;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    EmbeddedGpuTransport m_gpuTransport;
    EmbeddedSceneResources m_sceneResources;
    GpuFrameHandler m_gpuFrameHandler;
    quint64 m_lastGpuFrameId = 0;
#endif
    struct PendingWebViewCall {
        QEventLoop *loop = nullptr;
        QString result;
        bool completed = false;
        bool succeeded = false;
    };
    QHash<int, PendingWebViewCall *> m_pendingWebViewCalls;
    int m_webViewCallSerial = 0;
};

#endif
