#include "../standalone_cleanup.h"
#include "../app_storage_lock.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLockFile>
#include <QTemporaryDir>

static bool writeFile(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir temporary;
    if (!temporary.isValid()) return 1;
    const QString apps = temporary.path() + QStringLiteral("/apps");
    const QString descriptions = temporary.path() + QStringLiteral("/phone-apps");
    const QString stateRoot = temporary.path() + QStringLiteral("/state");
    const QString package = QStringLiteral("org.example.app");
    const QString directory = QDir(apps).filePath(package);
    const QString active = QDir(directory).filePath(QStringLiteral("active"));
    const QString data = QDir(directory).filePath(QStringLiteral("data"));
    const QString rpm = QDir(directory).filePath(QStringLiteral("standalone-rpm"));
    const QString description = QDir(descriptions).filePath(package);
    for (const QString &path : {active + QStringLiteral("/splits"), data, rpm, description})
        if (!QDir().mkpath(path)) return 1;
    if (!writeFile(active + QStringLiteral("/base.apk"), "apk") ||
        !writeFile(active + QStringLiteral("/splits/config.apk"), "split") ||
        !writeFile(data + QStringLiteral("/saved"), "user data") ||
        !writeFile(rpm + QStringLiteral("/cached.rpm"), "rpm") ||
        !writeFile(description + QStringLiteral("/activities.json"), "{}")) return 1;
    using Result = StandaloneCleanup::Result;
    using Status = StandaloneCleanup::Status;
    Status current = Status::Absent;
    const auto status = [&current](const QString &) { return current; };
    const auto process = [&]() {
        QString error;
        const Result result = StandaloneCleanup::process(apps, descriptions, stateRoot, package, status, &error);
        if (result == Result::Failed) qWarning("%s", qPrintable(error));
        return result;
    };
    if (process() != Result::Unchanged || !QFile::exists(active + QStringLiteral("/base.apk"))) return 1;
    current = Status::Installed;
    QLockFile runningLock(appStorageLockPath(apps, package));
    runningLock.setStaleLockTime(0);
    if (!runningLock.tryLock(0) || process() != Result::Observed) return 1;
    runningLock.unlock();
    if (process() != Result::Unchanged) return 1;
    const QString evidence = QDir(stateRoot).filePath(QStringLiteral("standalone-observed/") +
        StandaloneDiagnosticRegistry::idForPackage(package));
    if (!writeFile(evidence, StandaloneDiagnosticRegistry::idForPackage(package).toLatin1() +
                   '\n' + package.toUtf8() + "\n0:0\n")) return 1;
    current = Status::Absent;
    if (process() != Result::Unchanged || !QFile::exists(active + QStringLiteral("/base.apk"))) return 1;
    current = Status::Installed;
    if (process() != Result::Observed) return 1;
    current = Status::Unknown;
    if (process() != Result::Unavailable || !QFile::exists(active + QStringLiteral("/base.apk"))) return 1;
    current = Status::Absent;
    int statusChecks = 0;
    QString raceError;
    if (StandaloneCleanup::process(apps, descriptions, stateRoot, package,
            [&statusChecks](const QString &) {
                return ++statusChecks == 1 ? Status::Absent : Status::Installed;
            }, &raceError) != Result::Unchanged ||
        !QFile::exists(active + QStringLiteral("/base.apk"))) return 1;
    QLockFile lock(appStorageLockPath(apps, package));
    lock.setStaleLockTime(0);
    int prematureNotifications = 0;
    QString lockedError;
    if (!lock.tryLock(0) ||
        StandaloneCleanup::process(apps, descriptions, stateRoot, package, status, &lockedError,
            [&](const QString &) { ++prematureNotifications; }) != Result::Unchanged ||
        prematureNotifications != 0 ||
        !QFile::exists(active + QStringLiteral("/base.apk"))) return 1;
    lock.unlock();
    const QString updatePending = QDir(directory).filePath(QStringLiteral(".standalone-update"));
    if (!QDir().mkdir(updatePending) || process() != Result::Unchanged ||
        !QFile::exists(active + QStringLiteral("/base.apk")) || !QDir().rmdir(updatePending)) return 1;
    const QString pending = QDir(directory).filePath(QStringLiteral(".standalone-removing"));
    if (!QDir().mkpath(pending) || !writeFile(pending + QStringLiteral("/old.apk"), "old") ||
        process() != Result::Failed || !QFile::exists(active + QStringLiteral("/base.apk")) ||
        !QDir(pending).removeRecursively()) return 1;
    if (!QDir(description).removeRecursively() || !writeFile(description, "not a directory")) return 1;
    int detachedCount = 0;
    QString cleanupError;
    const Result failed = StandaloneCleanup::process(apps, descriptions, stateRoot, package, status, &cleanupError,
        [&](const QString &detachedPackage) {
            if (detachedPackage == package && !QFileInfo::exists(active) &&
                QFileInfo::exists(pending + QStringLiteral("/base.apk")) &&
                QFileInfo::exists(data + QStringLiteral("/saved")))
                ++detachedCount;
        });
    if (failed != Result::Failed || detachedCount != 1 || cleanupError.isEmpty() ||
        QFileInfo::exists(active) || !QFileInfo::exists(data + QStringLiteral("/saved")) ||
        !QFile::remove(description)) return 1;
    if (process() != Result::Removed || QFileInfo::exists(active) || QFileInfo::exists(pending) || QFileInfo::exists(rpm) ||
        QFileInfo::exists(description) || !QFileInfo::exists(data + QStringLiteral("/saved")) ||
        process() != Result::Unchanged) return 1;

    const QString untracked = QStringLiteral("org.example.untracked");
    const QString untrackedPath = QDir(apps).filePath(untracked + QStringLiteral("/active"));
    if (!QDir().mkpath(untrackedPath) || !writeFile(untrackedPath + QStringLiteral("/base.apk"), "apk")) return 1;
    QString error;
    if (StandaloneCleanup::process(apps, descriptions, stateRoot, untracked, status, &error) != Result::Unchanged ||
        !QFileInfo::exists(untrackedPath + QStringLiteral("/base.apk"))) return 1;
    return 0;
}
