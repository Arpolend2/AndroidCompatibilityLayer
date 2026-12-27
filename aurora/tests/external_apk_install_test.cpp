#include "../external_apk_install.h"
#include "../app_storage_lock.h"
#include "../../core/src/apk/mg_apk.h"

#include <QChildEvent>
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QLockFile>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static void check(bool ok, const char *description)
{
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", description);
        std::exit(1);
    }
}

extern "C" bool mg_apk_read_info(const char *path, mg_apk_info *info)
{
    QFile file(QString::fromUtf8(path));
    if (!file.open(QIODevice::ReadOnly)) return false;
    const QByteArray contents = file.readAll();
    if (contents == "invalid") return false;
    std::memset(info, 0, sizeof(*info));
    std::strcpy(info->package, "org.example.app");
    std::strcpy(info->label, "Example");
    info->version_code = 42;
    info->runnable = true;
    info->split_required = contents == "split";
    return true;
}

static void writeFile(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    check(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "open input");
    check(file.write(contents) == contents.size(), "write input");
}

class TrackingExternalInstall : public ExternalApkInstall
{
public:
    using ExternalApkInstall::ExternalApkInstall;
    std::atomic<int> commitStarts{0};
    std::atomic<bool> commitOnMainThread{false};

protected:
    void childEvent(QChildEvent *event) override
    {
        ExternalApkInstall::childEvent(event);
        auto *thread = event->added() ? qobject_cast<QThread *>(event->child()) : nullptr;
        if (!thread || thread->objectName() != QLatin1String("externalApkCommitWorker")) return;
        QObject::connect(thread, &QThread::started, this, [this]() {
            ++commitStarts;
            if (QThread::currentThread() == QCoreApplication::instance()->thread())
                commitOnMainThread = true;
        }, Qt::DirectConnection);
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    check(directory.isValid(), "temporary root");
    const QString apk = directory.path() + QStringLiteral("/base.apk");
    const QString store = directory.path() + QStringLiteral("/store");
    TrackingExternalInstall install(store);
    QString mode;
    install.setUpdateGuard([&mode](const QString &, const QString &, QString *error, bool *versionRejected) {
        if (mode == QLatin1String("update-same-version")) {
            if (error) *error = QStringLiteral("same version installed");
            if (versionRejected) *versionRejected = true;
            return false;
        }
        if (mode != QLatin1String("update-blocked")) return true;
        if (error) *error = QStringLiteral("RPM installation was not confirmed");
        return false;
    });
    bool prompted = false, completed = false, installed = false, versionNotice = false;
    QString message;
    QEventLoop loop;
    QObject::connect(&install, &ExternalApkInstall::confirmationRequested, &loop,
                     [&](const QString &label, const QString &package, quint32 version) {
        prompted = true;
        check(label == QLatin1String("Example") && package == QLatin1String("org.example.app") &&
              version == 42, "reviewed metadata");
        const bool updating = mode.startsWith(QLatin1String("update-"));
        check(install.isUpdate() == updating, "update confirmation state");
        check(QFile::exists(store + QStringLiteral("/org.example.app/active/base.apk")) ==
              updating, "existing APK is retained until approval");
        if (mode == QLatin1String("accept") || mode == QLatin1String("update-approved"))
            writeFile(apk, "changed");
        if (mode == QLatin1String("unavailable")) install.unavailable();
        else install.decision(mode == QLatin1String("accept") || mode == QLatin1String("update-approved") ||
                              mode == QLatin1String("update-identical") || mode == QLatin1String("update-same-version") ||
                              mode == QLatin1String("update-locked") ||
                              mode == QLatin1String("update-blocked"));
    });
    QObject::connect(&install, &ExternalApkInstall::finished, &loop,
                     [&](bool ok, const QString &text) {
        completed = true;
        installed = ok;
        message = text;
        loop.quit();
    });
    QObject::connect(&install, &ExternalApkInstall::versionBlocked, &loop,
                     [&](const QString &text) { versionNotice = text == QLatin1String("same version installed"); });

    const QString cacheDir = store + QStringLiteral("/org.example.app/standalone-rpm");
    const QString cacheId = QStringLiteral("ru.androidcompatibilitylayer.Android0123456789abcdef01234567");
    const QString cacheRpm = cacheDir + QLatin1Char('/') + cacheId + QStringLiteral("-1.0.0-1.aarch64.rpm");
    const QString existingData = store + QStringLiteral("/org.example.app/sdcard/Android/data/saved");
    QLockFile appLock(appStorageLockPath(store, QStringLiteral("org.example.app")));
    appLock.setStaleLockTime(0);
    check(QDir().mkpath(QFileInfo(existingData).absolutePath()), "create existing shared app data");
    writeFile(existingData, "saved");
    for (const QString &next : {QStringLiteral("cancel"), QStringLiteral("decline"), QStringLiteral("unavailable"),
                                QStringLiteral("invalid"), QStringLiteral("split"),
                                QStringLiteral("symlink"), QStringLiteral("wrong-package"), QStringLiteral("accept"),
                                QStringLiteral("update"), QStringLiteral("update-invalid"), QStringLiteral("update-declined"),
                                QStringLiteral("update-identical"), QStringLiteral("update-same-version"),
                                QStringLiteral("update-locked"),
                                QStringLiteral("update-blocked"), QStringLiteral("update-approved")}) {
        mode = next;
        prompted = completed = installed = versionNotice = false;
        message.clear();
        writeFile(apk, (mode == QLatin1String("update-approved") || mode == QLatin1String("update-blocked")) ? "update payload" :
                       mode == QLatin1String("split") ? "split" :
                       (mode == QLatin1String("invalid") || mode == QLatin1String("update-invalid")) ? "invalid" : "original");
        const QString source = mode == QLatin1String("symlink")
            ? directory.path() + QStringLiteral("/link.apk") : apk;
        if (mode == QLatin1String("symlink")) check(QFile::link(apk, source), "create symlink");
        if (mode == QLatin1String("update-locked")) check(appLock.tryLock(0), "lock existing app");
        const int previousCommitStarts = install.commitStarts.load();
        QString error;
        check(install.start(source, &error, mode == QLatin1String("wrong-package")
                            ? QStringLiteral("org.example.other")
                            : QString(), mode.startsWith(QLatin1String("update-"))), "start request");
        check(!install.start(apk, &error) && !error.isEmpty(), "concurrent request refused");
        if (mode == QLatin1String("cancel")) install.cancel();
        QTimer timer;
        timer.setSingleShot(true);
        QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
        timer.start(5000);
        loop.exec();
        check(completed && !message.isEmpty(), "request completed with explicit result");
        check(prompted == (mode == QLatin1String("decline") || mode == QLatin1String("unavailable") ||
                           mode == QLatin1String("accept") ||
                           (mode.startsWith(QLatin1String("update-")) && mode != QLatin1String("update-invalid"))),
              "only compatible APK is prompted");
        check(installed == (mode == QLatin1String("accept") || mode == QLatin1String("update-approved") ||
                            mode == QLatin1String("update-identical")),
              "only approval commits");
        const bool committed = mode == QLatin1String("accept") || mode == QLatin1String("update-approved") ||
                               mode == QLatin1String("update-identical") || mode == QLatin1String("update-same-version") ||
                               mode == QLatin1String("update-locked") ||
                               mode == QLatin1String("update-blocked");
        check(install.commitStarts.load() == previousCommitStarts + (committed ? 1 : 0) &&
              !install.commitOnMainThread.load(), "APK publication runs off the main thread");
        if (mode == QLatin1String("update-locked")) {
            check(!installed && message.contains(QStringLiteral("in use")), "locked app reports an error");
            appLock.unlock();
        }
        if (mode == QLatin1String("update-blocked"))
            check(!installed && message.contains(QStringLiteral("not confirmed")), "unconfirmed RPM reports an error");
        if (mode == QLatin1String("update-same-version"))
            check(!installed && versionNotice && message == QLatin1String("same version installed"),
                  "same-version rejection emits a notification and preserves the APK");
        QFile existing(existingData);
        check(existing.open(QIODevice::ReadOnly) && existing.readAll() == "saved",
              "installation preserves existing shared app data");
        QFile result(store + QStringLiteral("/org.example.app/active/base.apk"));
        if (mode == QLatin1String("accept") || mode.startsWith(QLatin1String("update"))) {
            check(result.open(QIODevice::ReadOnly) &&
                  result.readAll() == (mode == QLatin1String("update-approved") ? "update payload" : "original"),
                  "commit contains reviewed snapshot");
        } else {
            check(!result.exists(), "no unapproved installation");
        }
        if (mode == QLatin1String("accept")) {
            check(QDir().mkpath(cacheDir), "create cache directory");
            writeFile(cacheDir + QStringLiteral("/.last-created-app-id"), cacheId.toLatin1());
            writeFile(cacheDir + QStringLiteral("/.rpm-cache.json"), "metadata");
            writeFile(cacheRpm, "cached rpm");
            writeFile(cacheDir + QStringLiteral("/unrelated.rpm"), "unrelated");
            check(QDir().mkpath(store + QStringLiteral("/org.example.app/data")), "create app data");
            writeFile(store + QStringLiteral("/org.example.app/data/user"), "data");
        } else if (mode.startsWith(QLatin1String("update"))) {
            const bool retained = mode != QLatin1String("update-approved");
            check(QFile::exists(cacheRpm) == retained &&
                  QFile::exists(cacheDir + QStringLiteral("/.rpm-cache.json")) == retained,
                  "cache retained on rejection or identical update and removed on changed update");
            check(QFile::exists(cacheDir + QStringLiteral("/unrelated.rpm")) &&
                  QFile::exists(store + QStringLiteral("/org.example.app/data/user")),
                  "unrelated package and app data retained");
        }
    }
    std::puts("External APK installation OK");
    return 0;
}
