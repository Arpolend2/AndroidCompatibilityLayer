#include "../shared_microg_ipc.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>

#include <cstdio>
#include <cstring>

static QDBusMessage channelRequest()
{
    QDBusMessage request = QDBusMessage::createMethodCall(
        QStringLiteral("ru.androidcompatibilitylayer.appmanager"),
        QStringLiteral("/ru/androidcompatibilitylayer/appmanager/microg"),
        QStringLiteral("ru.androidcompatibilitylayer.appmanager.microg"),
        QStringLiteral("OpenClientChannelWithMetadata"));
    request << QByteArray("{\"package\":\"example.client\"}");
    return request;
}

class IdentityFixture : public QDBusVirtualObject
{
public:
    QString introspect(const QString &) const override { return QString(); }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        if (message.interface() != QLatin1String("ru.omp.am.Identify") ||
            message.member() != QLatin1String("IdentifyByBusName")) return false;
        return connection.send(message.createReply(QVariantList()
            << QStringLiteral("/fixture/client") << QStringLiteral("identity")));
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc > 1 && std::strcmp(argv[1], "--pending-client") == 0) {
        QDBusPendingCallWatcher reply(QDBusConnection::sessionBus().asyncCall(channelRequest(), 3000));
        QObject::connect(&reply, &QDBusPendingCallWatcher::finished, &app, &QCoreApplication::quit);
        return app.exec();
    }
    app.setOrganizationName(QStringLiteral("microg-test"));
    app.setApplicationName(QStringLiteral("manager"));
    QTemporaryDir directory;
    if (!directory.isValid()) return 1;
    qputenv("XDG_CONFIG_HOME", directory.path().toUtf8());
    const QString apkPath = QDir(directory.path()).filePath(QStringLiteral("gms.apk"));
    QFile apk(apkPath);
    if (!apk.open(QIODevice::WriteOnly)) return 1;
    apk.close();
    QSettings settings;
    settings.setValue(QStringLiteral("googleServices/provider"), QStringLiteral("microg"));
    settings.setValue(QStringLiteral("googleServices/gmsApkPath"), apkPath);
    settings.sync();

    QDBusConnection bus = QDBusConnection::sessionBus();
    IdentityFixture identity;
    if (!bus.isConnected() || !bus.registerService(QStringLiteral("ru.omp.am")) ||
        !bus.registerVirtualObject(QStringLiteral("/ru/omp/am"), &identity) ||
        !bus.registerService(QStringLiteral("ru.androidcompatibilitylayer.appmanager"))) return 1;
    SharedMicrogProviderObject provider(bus, nullptr, {}, directory.path());
    QList<SharedMicrogProviderObject::WorkerReadyCompletion> pending;
    provider.setWorkerPreparationPending(true);
    provider.setWorkerReadyHandler([&pending](const SharedMicrogProviderObject::WorkerReadyCompletion &done) {
        pending.append(done);
    });
    QString error;
    if (!provider.start(&error)) return 1;

    QDBusConnection first = QDBusConnection::connectToBus(QDBusConnection::SessionBus,
                                                           QStringLiteral("microg-first"));
    QDBusConnection second = QDBusConnection::connectToBus(QDBusConnection::SessionBus,
                                                            QStringLiteral("microg-second"));
    if (!first.isConnected() || !second.isConnected()) return 1;
    const QDBusMessage request = channelRequest();
    QDBusPendingCallWatcher firstReply(first.asyncCall(request, 3000));
    QDBusPendingCallWatcher secondReply(second.asyncCall(request, 3000));
    QProcess disconnected;
    disconnected.start(QCoreApplication::applicationFilePath(), QStringList() << QStringLiteral("--pending-client"));
    if (!disconnected.waitForStarted(1000)) return 1;
    bool timerBeforeReady = false;
    int completed = 0;
    int accepted = 0;
    QEventLoop loop;
    auto finished = [&]() {
        ++completed;
        if (completed == 2) loop.quit();
    };
    QObject::connect(&firstReply, &QDBusPendingCallWatcher::finished, &loop, finished);
    QObject::connect(&secondReply, &QDBusPendingCallWatcher::finished, &loop, finished);
    QTimer waitForRequests;
    waitForRequests.setInterval(10);
    QObject::connect(&waitForRequests, &QTimer::timeout, &loop, [&]() {
        if (pending.size() != 3) return;
        waitForRequests.stop();
        timerBeforeReady = completed == 0;
        disconnected.kill();
        disconnected.waitForFinished(1000);
        QTimer::singleShot(150, &loop, [&]() {
            if (!provider.setPackageResolver([](const QString &, const QString &, QString *) {
                    return QStringLiteral("example.client");
                }, &error) ||
                !provider.setChannelHandlers(
                    [&accepted](const QString &, const QString &, const QByteArray &, int, int,
                                quint64, const QDBusUnixFileDescriptor &, QString *) {
                        ++accepted;
                        return true;
                    }, [](const QString &, quint64) {}, &error)) {
                loop.quit();
                return;
            }
            provider.setWorkerPreparationPending(false);
            const auto callbacks = pending;
            pending.clear();
            provider.setWorkerReadyHandler([&provider](
                    const SharedMicrogProviderObject::WorkerReadyCompletion &done) {
                QTimer::singleShot(50, &provider, [done]() { done(true, QString()); });
            });
            for (const auto &done : callbacks) done(true, QString());
        });
    });
    waitForRequests.start();
    QTimer::singleShot(4000, &loop, &QEventLoop::quit);
    loop.exec();
    const bool success = timerBeforeReady && completed == 2 && accepted == 2 &&
        firstReply.reply().type() == QDBusMessage::ReplyMessage &&
        secondReply.reply().type() == QDBusMessage::ReplyMessage;
    if (!success) std::fprintf(stderr, "Deferred IPC failed: pending=%d completed=%d accepted=%d\n",
                               int(timerBeforeReady), completed, accepted);
    return success ? 0 : 1;
}
