#include "standalone_background.h"
#include "standalone_background_finish.h"
#include "standalone_paths.h"
#include "app_storage_lock.h"
#include "shared_runtime.h"
#include "shared_microg_client.h"
#include "shared_microg_apk_metadata.h"
#include "shared_microg_module.h"
#include "google_services_runtime.h"
#include "preview_text.h"
#include "preview_theme_icon.h"
#include "notification_host.h"
#include "network_host.h"
#include "error_log.h"

#include <auroraapp.h>
#include <RuntimeManager/RuntimeDispatcher>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QLibraryInfo>
#include <QLockFile>
#include <QPainterPath>
#include <QPluginLoader>
#include <QRawFont>
#include <QStandardPaths>
#include <QTimer>
#include <clocale>
#include <memory>

namespace {
bool MEGLER_CB diagnosticCaptureEnabled()
{
    return ErrorLog::detailedCaptureEnabled();
}

struct Delivery {
    Delivery(QGuiApplication *application, const QStringList &permissions)
        : app(application), denied(permissions), completion([this](int status) {
            const bool success = status == 0 && !fcmUnavailable;
            if (success)
                qInfo("ACL background: task delivery completed");
            else
                qWarning("ACL background: task delivery failed; pending retained");
            app->exit(success ? 0 : 1);
        }, application) {}
    QGuiApplication *app;
    QStringList denied;
    bool fcmUnavailable = false;
    StandaloneBackgroundFinish completion;

    bool finished() const { return completion.finished(); }
    void finish(int status) { completion.finish(status); }
    static void complete(void *user, bool success) {
        static_cast<Delivery *>(user)->finish(success ? 0 : 1);
    }
    static void MEGLER_CB exited(void *user, int status, const char *reason) {
        Delivery *self = static_cast<Delivery *>(user);
        if (self->finished()) return;
        qWarning("ACL background: Android runtime ended before delivery completion (status %d): %s",
                 status, reason ? reason : "no completion");
        self->finish(1);
    }
    static int MEGLER_CB permission(void *user, const char *group, bool) {
        const Delivery *self = static_cast<Delivery *>(user);
        return !group || self->denied.contains(QString::fromUtf8(group))
            ? MEGLER_PERMISSION_DENIED_FIXED : MEGLER_PERMISSION_GRANTED;
    }
    static void MEGLER_CB log(int level, const char *line, void *) {
        ErrorLog::record(QStringLiteral("Android"), QString::fromUtf8(line ? line : ""),
                         level >= MEGLER_LOG_ERROR);
    }
};
}

int runStandaloneBackground(int argc, char **argv)
{
    if (argc != 2) { qWarning("ACL background: invalid task arguments"); return 2; }
    QStringList pluginPaths = QCoreApplication::libraryPaths();
    pluginPaths.append(QLibraryInfo::location(QLibraryInfo::PluginsPath));
    bool minimal = false;
    for (const QString &path : pluginPaths) {
        QPluginLoader plugin(QDir(path).filePath(QStringLiteral("platforms/libqminimal.so")));
        if (plugin.load()) { minimal = true; break; }
    }
    if (!minimal) { qWarning("ACL background: Qt minimal platform unavailable"); return 1; }
    char option[] = "-platform", platform[] = "minimal:enable_fonts";
    char *guiArgv[] = {argv[0], option, platform, nullptr};
    int guiArgc = 3;
    QGuiApplication app(guiArgc, guiArgv);
    app.setQuitOnLastWindowClosed(false);
    std::setlocale(LC_NUMERIC, "C");
    const QString id = QString::fromLocal8Bit(qgetenv("AURORA_APP_ID"));
    const QString prefix = QStringLiteral("ru.androidcompatibilitylayer.");
    auto *dispatcher = RuntimeManager::RuntimeDispatcher::instance();
    const bool alarmWake = dispatcher->taskId() == QLatin1String("BackgroundAlarm");
    if (!id.startsWith(prefix) || dispatcher->applicationId() != id ||
            (dispatcher->taskId() != QLatin1String("BackgroundDelivery") && !alarmWake) ||
            !standalone_background_instance_matches(id.toUtf8().constData(),
                dispatcher->applicationInstanceId().toUtf8().constData())) {
        qWarning("ACL background: native task identity rejected");
        return 2;
    }
    app.setOrganizationName(QStringLiteral("ru.androidcompatibilitylayer"));
    app.setApplicationName(id.mid(prefix.size()));
    QString error;
    StandalonePaths paths;
    const QString sharedRoot = Aurora::Application::organizationFilesDir(false).path();
    if (sharedRoot.isEmpty()) {
        qWarning("ACL background: company shared storage unavailable");
        return 1;
    }
    if (!standalonePaths(id, QFileInfo(app.applicationFilePath()).fileName(),
            QFileInfo(Aurora::Application::pathTo(QStringLiteral("standalone.json")).toLocalFile()).absolutePath(),
            QStandardPaths::writableLocation(QStandardPaths::AppDataLocation), &paths, &error,
            SharedRuntime::root(), nullptr, QDir(sharedRoot).filePath(QStringLiteral("apps")))) {
        qWarning("ACL background: standalone setup failed: %s", qPrintable(error));
        return 1;
    }
    app.setApplicationDisplayName(paths.displayName);
    if (!ErrorLog::initialize(paths.displayName, &error))
        qWarning("ACL background: error log unavailable: %s", qPrintable(error));
    if (!ErrorLog::startStandaloneSnapshots(sharedRoot, id, &error))
        qWarning("ACL background: snapshots unavailable: %s", qPrintable(error));
    if (!QDir().mkpath(QFileInfo(paths.lock).absolutePath())) {
        qWarning("ACL background: app data directory unavailable");
        return 1;
    }
    QLockFile lock(paths.lock);
    lock.setStaleLockTime(0);
    if (!lock.tryLock(alarmWake ? 2000 : 0)) {
        qWarning("ACL background: task deferred; app data locked, pending retained");
        return 1;
    }
    if (appStorageHasPendingUpdate(QFileInfo(QFileInfo(paths.apk).absolutePath()).dir().absolutePath())) {
        qWarning("ACL background: task deferred; app update is unfinished");
        return 1;
    }
    const QRawFont font = QRawFont::fromFont(QFont());
    if (!font.isValid() || font.pathForGlyph(font.glyphIndexesForString(QStringLiteral("I")).value(0)).isEmpty()) {
        qWarning("ACL background: no usable system font");
        return 1;
    }
    Delivery delivery{&app, paths.deniedPermissions};
    delivery.denied << QStringLiteral("camera") << QStringLiteral("microphone");
    const QByteArray data = paths.data.toUtf8(), root = paths.androidRoot.toUtf8(), apk = paths.apk.toUtf8();
    const QByteArray storage = sharedRoot.toUtf8();
    const QByteArray splits = paths.splits.toUtf8();
    const QByteArray locale = paths.locale.toUtf8();
    megler_config config = {};
    config.data_dir = data.constData();
    config.storage_dir = storage.constData();
    config.package_dir = root.constData();
    config.log = Delivery::log;
    if (!megler_init(&config)) { qWarning("ACL background: runtime initialization failed"); return 1; }
    megler_set_diagnostic_capture_query(&diagnosticCaptureEnabled);
    previewInstallThemeIcons();
    megler_set_locale(locale.constData());
    megler_set_native_ui(!paths.androidUiOnly);
    megler_run_config run = {};
    run.apk_path = apk.constData(); run.android_root = root.constData();
    run.splits_dir = splits.constData();
    run.width = 800; run.height = 480; run.density_dpi = 160;
    run.gfx = previewGraphics();
    run.system.user = &delivery; run.system.permission = Delivery::permission;
    run.user = &delivery; run.on_exit = Delivery::exited;
    NotificationHost notifications;
    if (!paths.deniedPermissions.contains(QStringLiteral("notifications")))
        run.notifications = notifications.host();
    AuroraNetworkHost network;
    GoogleServicesRuntime services(paths.androidRoot, sharedRoot);
    std::unique_ptr<SharedMicrogClientChannel> client;
    QTimer deadline;
    deadline.setSingleShot(true);
    deadline.setTimerType(Qt::PreciseTimer);
    QObject::connect(&deadline, &QTimer::timeout, &app, [&] {
        qWarning("ACL background: task timed out; pending retained");
        delivery.finish(1);
    });
    bool started = false;
    dispatcher->onTaskStarted(dispatcher->taskId(), [&](const QString &) {
        if (started) return;
        started = true;
        QTimer::singleShot(0, &app, [&] {
            if (paths.sharedMicrog) {
                mg_apk_info info = {};
                if (!mg_apk_read_info(apk.constData(), &info)) {
                    qWarning("ACL background: client APK identity unavailable: %s", info.error);
                    mg_apk_info_free(&info);
                    delivery.finish(1);
                    return;
                }
                const QString package = QString::fromUtf8(info.package);
                mg_apk_info_free(&info);
                const QByteArray metadata = readSharedMicrogApkMetadata(paths.apk, package, &error);
                client.reset(new SharedMicrogClientChannel);
                if (metadata.isEmpty() || !client->openClientWithMetadata(package, metadata, &error) ||
                        !services.applySharedModule(run, SharedMicrogModule::path(sharedRoot), &error)) {
                    delivery.fcmUnavailable = true;
                    qWarning("ACL background: FCM channel unavailable; local alarms only: %s", qPrintable(error));
                }
            }
            if (delivery.finished()) return;
            standalone_background_natives(true, &delivery, Delivery::complete);
            qInfo("ACL background: native task started without window");
            if (alarmWake) qInfo("ACL background: alarm wake started without window");
            if (!megler_run_headless(&run)) {
                qWarning("ACL background: headless startup failed: %s", megler_last_error());
                delivery.finish(1);
            }
        });
    });
    deadline.start(50000);
    const int status = app.exec();
    if (megler_running()) megler_stop();
    network.shutdown();
    if (client) client->close();
    return status;
}
