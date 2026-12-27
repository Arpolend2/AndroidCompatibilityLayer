#include "../microg_watchdog.h"
#include "../shared_microg_ipc.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>
#include <cstring>

namespace {
const char managerService[] = "ru.androidcompatibilitylayer.appmanager";

bool runWatchdog(bool expectedSuccess = true)
{
    QProcess process;
    process.start(QCoreApplication::applicationFilePath(),
                  QStringList() << QStringLiteral("--microg-watchdog"));
    if (!process.waitForStarted(3000) || !process.waitForFinished(15000) ||
        process.exitStatus() != QProcess::NormalExit ||
        (process.exitCode() == 0) != expectedSuccess) {
        std::fprintf(stderr, "Watchdog failed: %s\n", process.readAllStandardError().constData());
        return false;
    }
    return true;
}

bool runConcurrentWatchdogs()
{
    QProcess first, second;
    const QStringList args = QStringList() << QStringLiteral("--microg-watchdog");
    first.start(QCoreApplication::applicationFilePath(), args);
    second.start(QCoreApplication::applicationFilePath(), args);
    return first.waitForStarted(3000) && second.waitForStarted(3000) &&
        first.waitForFinished(15000) && second.waitForFinished(15000) &&
        first.exitStatus() == QProcess::NormalExit && second.exitStatus() == QProcess::NormalExit &&
        first.exitCode() == 0 && second.exitCode() == 0;
}
}

int main(int argc, char **argv)
{
    if (argc > 1 && std::strcmp(argv[1], "--microg-watchdog") == 0)
        return runMicrogWatchdog(argc, argv);
    QCoreApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("ru.androidcompatibilitylayer"));
    app.setApplicationName(QStringLiteral("appmanager"));
    if (argc > 1 && std::strcmp(argv[1], "--microg-service") == 0) {
        QFile marker(QString::fromLocal8Bit(qgetenv("XDG_CONFIG_HOME")) + QStringLiteral("/launches"));
        if (!marker.open(QIODevice::Append) || marker.write("1\n") != 2) return 1;
        marker.close();
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (!bus.registerService(QString::fromLatin1(managerService))) return 1;
        SharedMicrogProviderObject provider(bus);
        provider.setSharedRoot(QString::fromLocal8Bit(qgetenv("XDG_CONFIG_HOME")));
        bool running = false;
        int pending = 0;
        provider.setWorkerReadyHandler([&running, &pending, &provider](
                const SharedMicrogProviderObject::WorkerReadyCompletion &completion) {
            if (++pending == 2) {
                QFile overlap(QString::fromLocal8Bit(qgetenv("XDG_CONFIG_HOME")) + QStringLiteral("/overlap"));
                if (overlap.open(QIODevice::WriteOnly)) overlap.write("1");
            }
            QTimer::singleShot(500, &provider, [&running, &pending, completion]() {
                --pending;
                if (QFile::exists(QString::fromLocal8Bit(qgetenv("XDG_CONFIG_HOME")) + QStringLiteral("/fail-worker"))) {
                    completion(false, QStringLiteral("Simulated worker failure."));
                    return;
                }
                if (!running) {
                    QFile starts(QString::fromLocal8Bit(qgetenv("XDG_CONFIG_HOME")) + QStringLiteral("/worker-starts"));
                    if (!starts.open(QIODevice::Append) || starts.write("1\n") != 2) {
                        completion(false, QStringLiteral("Cannot record the worker start."));
                        return;
                    }
                    running = true;
                }
                completion(true, QString());
            });
        });
        QString error;
        if (!provider.start(&error)) return 1;
        QTimer::singleShot(5000, &app, &QCoreApplication::quit);
        return app.exec();
    }

    QTemporaryDir directory;
    if (!directory.isValid()) return 1;
    qputenv("XDG_CONFIG_HOME", directory.path().toLocal8Bit());
    QSettings settings;
    const QString apkPath = QDir(directory.path()).filePath(QStringLiteral("microg.apk"));
    settings.setValue(QStringLiteral("googleServices/gmsApkPath"), apkPath);
    settings.setValue(QStringLiteral("googleServices/provider"), QStringLiteral("none"));
    settings.sync();
    const QString markerPath = QDir(directory.path()).filePath(QStringLiteral("launches"));
    if (settings.status() != QSettings::NoError || !runWatchdog() || QFile::exists(markerPath)) return 1;
    QFile apk(apkPath);
    if (!apk.open(QIODevice::WriteOnly)) return 1;
    apk.close();
    if (!runWatchdog() || !QFile::exists(markerPath)) return 1;

    settings.setValue(QStringLiteral("googleServices/provider"), QStringLiteral("microg"));
    settings.sync();
    if (settings.status() != QSettings::NoError || !runConcurrentWatchdogs() ||
        !QFile::exists(QDir(directory.path()).filePath(QStringLiteral("overlap"))) ||
        !runWatchdog()) return 1;
    QFile marker(markerPath);
    if (!marker.open(QIODevice::ReadOnly) || marker.readAll() != "1\n") return 1;
    marker.close();
    QFile starts(QDir(directory.path()).filePath(QStringLiteral("worker-starts")));
    if (!starts.open(QIODevice::ReadOnly) || starts.readAll() != "1\n") return 1;
    starts.close();
    QFile failure(QDir(directory.path()).filePath(QStringLiteral("fail-worker")));
    if (!failure.open(QIODevice::WriteOnly)) return 1;
    failure.close();
    if (!runWatchdog(false)) return 1;
    QEventLoop wait;
    QTimer::singleShot(5500, &wait, &QEventLoop::quit);
    wait.exec();
    QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface();
    const QDBusReply<bool> registered = bus
        ? bus->isServiceRegistered(QString::fromLatin1(managerService)) : QDBusReply<bool>();
    if (!registered.isValid() || registered.value()) return 1;
    settings.setValue(QStringLiteral("googleServices/gmsApkPath"), QString());
    settings.sync();
    if (settings.status() != QSettings::NoError || !runWatchdog()) return 1;
    if (!starts.open(QIODevice::ReadOnly) || starts.readAll() != "1\n") return 1;
    return 0;
}
