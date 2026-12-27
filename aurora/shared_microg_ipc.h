#ifndef ANDROID_COMPATIBILITY_LAYER_SHARED_MICROG_IPC_H
#define ANDROID_COMPATIBILITY_LAYER_SHARED_MICROG_IPC_H

#include <QDBusConnection>
#include <QDBusPendingReply>
#include <QDBusUnixFileDescriptor>
#include <QDBusVirtualObject>
#include <QHash>
#include <QString>
#include <QTimer>
#include <functional>

class QDBusServiceWatcher;

class SharedMicrogProviderObject : public QDBusVirtualObject
{
public:
    // Runs on the provider's thread. The trusted backend must duplicate or retain
    // the server descriptor and release the channel when its bridge terminates.
    using ChannelHandler = std::function<bool(const QString &sender, const QString &package,
                                               const QByteArray &appMetadata,
                                               int uid, int pid, quint64 channelId,
                                               const QDBusUnixFileDescriptor &server, QString *error)>;
    using ChannelReleaseHandler = std::function<void(const QString &sender, quint64 channelId)>;
    using PackageResolver = std::function<QString(const QString &executable,
                                                   const QString &identityKey, QString *error)>;
    using WorkerReadyCompletion = std::function<void(bool, const QString &)>;
    using WorkerReadyHandler = std::function<void(const WorkerReadyCompletion &)>;
    explicit SharedMicrogProviderObject(const QDBusConnection &bus, QObject *parent = nullptr,
                                       const std::function<void()> &onRequest = {},
                                       const QString &identityDirectory = QString(),
                                       const ChannelHandler &channelHandler = {},
                                       const PackageResolver &packageResolver = {});
    ~SharedMicrogProviderObject() override;

    bool start(QString *error);
    bool setChannelHandlers(const ChannelHandler &channelHandler,
                            const ChannelReleaseHandler &releaseHandler, QString *error);
    bool setPackageResolver(const PackageResolver &packageResolver, QString *error);
    void setWorkerCheckHandler(const std::function<bool(QString *)> &handler)
    { m_workerCheckHandler = handler; }
    void setWorkerReadyHandler(const WorkerReadyHandler &handler)
    { m_workerReadyHandler = handler; }
    void setWorkerPreparationPending(bool pending) { m_workerPreparationPending = pending; }
    void setSharedRoot(const QString &path) { m_sharedRoot = path; }
    bool clearBackend(QString *error);
    QString introspect(const QString &path) const override;
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override;
    // Invoke on the provider's thread; stale channel IDs cannot revoke a replacement.
    void releaseChannel(const QString &sender, quint64 channelId);
    void releaseChannelById(quint64 channelId);
    void revokeAllChannels();
    void refreshProviderSetting();
    bool setChannelRequestsEnabled(bool enabled, QString *error);

private:
    bool readProviderSetting(QString *provider, QString *error) const;
    struct Channel {
        quint64 id;
        QDBusUnixFileDescriptor server;
        bool workerAccepted;
    };
    void revokeChannel(const QString &sender);
    void openChannel(const QDBusMessage &message, const QDBusConnection &connection,
                     const QString &sender, const QString &package, const QByteArray &appMetadata,
                     int uid, int pid,
                     bool withIdentity, bool ready = false);

    QDBusConnection m_bus;
    bool m_registered = false;
    bool m_channelRequestsEnabled = true;
    bool m_workerPreparationPending = false;
    int m_pendingIdentifications = 0;
    int m_pendingWorkerRequests = 0;
    int m_nextVirtualPid = 50000;
    QHash<QString, int> m_virtualPids;
    quint64 m_nextChannelId = 1;
    QHash<QString, Channel> m_channels;
    QTimer m_providerCheck;
    QDBusServiceWatcher *m_senderWatcher;
    QString m_identityDirectory;
    QString m_sharedRoot;
    std::function<void()> m_onRequest;
    ChannelHandler m_channelHandler;
    ChannelReleaseHandler m_channelReleaseHandler;
    PackageResolver m_packageResolver;
    std::function<bool(QString *)> m_workerCheckHandler;
    WorkerReadyHandler m_workerReadyHandler;
};

QDBusPendingReply<QString> requestSharedMicrogProvider(const QDBusConnection &bus, bool autoStart = true);
bool readSharedMicrogProvider(const QDBusPendingReply<QString> &reply, QString *provider, QString *error);

// Transport only: the caller must authenticate and authorize the peer separately.
bool createSharedMicrogStreamPair(QDBusUnixFileDescriptor *local, QDBusUnixFileDescriptor *peer,
                                  QString *error);
int takeSharedMicrogStream(QDBusUnixFileDescriptor *descriptor, QString *error);

// Allocate stable guest UIDs for manager-validated packages. This does not authenticate a caller.
bool sharedMicrogUidForPackage(const QString &directory, const QString &package,
                              int *uid, QString *error);

#endif
