#include "standalone_cleanup.h"

#include "app_storage_lock.h"
#include "rpm_test_keys.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QSaveFile>

#include <sys/stat.h>
#include <utility>

namespace {
bool removeDirectory(const QString &path, QString *error)
{
    const QFileInfo info(path);
    if (!info.exists() && !info.isSymLink()) return true;
    if (info.isSymLink() || !info.isDir() || !QDir(path).removeRecursively()) {
        if (error) *error = QStringLiteral("Cannot remove standalone files: %1").arg(path);
        return false;
    }
    return true;
}
}

StandaloneCleanup::StandaloneCleanup(const QString &appsRoot, const QString &descriptionsRoot,
                                     const QString &stateRoot, const QString &organizationRoot,
                                     const QByteArray &certificate, DetachedCallback detached)
    : m_appsRoot(appsRoot), m_descriptionsRoot(descriptionsRoot),
      m_stateRoot(stateRoot), m_organizationRoot(organizationRoot), m_certificate(certificate),
      m_detached(std::move(detached))
{
}

StandaloneCleanup::Result StandaloneCleanup::process(
    const QString &appsRoot, const QString &descriptionsRoot, const QString &stateRoot, const QString &package,
    const StatusReader &status, QString *error, const DetachedCallback &detached)
{
    if (error) error->clear();
    const QString id = StandaloneDiagnosticRegistry::idForPackage(package);
    const QFileInfo root(appsRoot), descriptions(descriptionsRoot), state(stateRoot);
    if (id.isEmpty() || appsRoot.isEmpty() || descriptionsRoot.isEmpty() || stateRoot.isEmpty() ||
        root.isSymLink() || !root.isDir() || descriptions.isSymLink() || state.isSymLink() ||
        !QDir().mkpath(stateRoot) || QFileInfo(stateRoot).isSymLink() || !QFileInfo(stateRoot).isDir()) {
        if (error) *error = QStringLiteral("Invalid standalone cleanup storage.");
        return Result::Failed;
    }
    const QString appPath = QDir(appsRoot).filePath(package);
    const QFileInfo app(appPath);
    if (app.isSymLink() || !app.isDir()) {
        if (error) *error = QStringLiteral("Unsafe standalone cleanup directory: %1").arg(appPath);
        return Result::Failed;
    }
    Status installState = status(package);
    if (installState == Status::Unknown) return Result::Unavailable;
    QLockFile lock(appStorageLockPath(appsRoot, package));
    lock.setStaleLockTime(0);
    if (installState == Status::Absent) {
        if (!lock.tryLock(0)) return Result::Unchanged;
        installState = status(package);
        if (installState == Status::Unknown) return Result::Unavailable;
        if (installState != Status::Absent) return Result::Unchanged;
        if (appStorageHasPendingUpdate(appPath)) return Result::Unchanged;
    }

    struct stat directoryStat;
    if (::lstat(QFile::encodeName(appPath).constData(), &directoryStat) != 0 || !S_ISDIR(directoryStat.st_mode)) {
        if (error) *error = QStringLiteral("Cannot identify standalone app directory: %1").arg(appPath);
        return Result::Failed;
    }
    const QString evidenceDir = QDir(stateRoot).filePath(QStringLiteral("standalone-observed"));
    if (QFileInfo(evidenceDir).isSymLink() || !QDir().mkpath(evidenceDir)) {
        if (error) *error = QStringLiteral("Cannot access standalone cleanup state.");
        return Result::Failed;
    }
    const QString markerPath = QDir(evidenceDir).filePath(id);
    const QFileInfo marker(markerPath);
    if (marker.isSymLink()) {
        if (error) *error = QStringLiteral("Unsafe standalone cleanup marker: %1").arg(markerPath);
        return Result::Failed;
    }
    const QByteArray evidence = id.toLatin1() + '\n' + package.toUtf8() + '\n' +
        QByteArray::number(static_cast<qulonglong>(directoryStat.st_dev)) + ':' +
        QByteArray::number(static_cast<qulonglong>(directoryStat.st_ino)) + '\n';
    if (marker.exists()) {
        QFile input(markerPath);
        if (!marker.isFile() || !input.open(QIODevice::ReadOnly)) {
            if (error) *error = QStringLiteral("Invalid standalone cleanup marker: %1").arg(markerPath);
            return Result::Failed;
        }
        const QByteArray stored = input.read(1024);
        if (!input.atEnd() || input.error() != QFile::NoError ||
            !stored.startsWith(id.toLatin1() + '\n' + package.toUtf8() + '\n')) {
            if (error) *error = QStringLiteral("Invalid standalone cleanup marker: %1").arg(markerPath);
            return Result::Failed;
        }
        input.close();
        if (stored != evidence) {
            if (!QFile::remove(markerPath)) {
                if (error) *error = QStringLiteral("Cannot clear outdated standalone cleanup state: %1").arg(markerPath);
                return Result::Failed;
            }
            if (installState == Status::Absent) return Result::Unchanged;
            QSaveFile output(markerPath);
            if (!output.open(QIODevice::WriteOnly) || output.write(evidence) != evidence.size() || !output.commit()) {
                if (error) *error = QStringLiteral("Cannot record standalone installation: %1").arg(output.errorString());
                return Result::Failed;
            }
            return Result::Observed;
        }
    } else {
        if (installState != Status::Installed) return Result::Unchanged;
        QSaveFile output(markerPath);
        if (!output.open(QIODevice::WriteOnly) || output.write(evidence) != evidence.size() || !output.commit()) {
            if (error) *error = QStringLiteral("Cannot record standalone installation: %1").arg(output.errorString());
            return Result::Failed;
        }
        return Result::Observed;
    }
    if (installState != Status::Absent) return Result::Unchanged;

    const QString active = QDir(appPath).filePath(QStringLiteral("active"));
    const QString pending = QDir(appPath).filePath(QStringLiteral(".standalone-removing"));
    const QFileInfo activeInfo(active), pendingInfo(pending);
    if (activeInfo.isSymLink() || pendingInfo.isSymLink() ||
        (activeInfo.exists() && (!activeInfo.isDir() || pendingInfo.exists()))) {
        if (error) *error = QStringLiteral("Unsafe or conflicting standalone APK set: %1").arg(appPath);
        return Result::Failed;
    }
    if (activeInfo.exists() && !QDir(appPath).rename(QStringLiteral("active"), QStringLiteral(".standalone-removing"))) {
        if (error) *error = QStringLiteral("Cannot detach standalone APK set: %1").arg(appPath);
        return Result::Failed;
    }
    if (detached) detached(package);
    if (!removeDirectory(pending, error) ||
        !removeDirectory(QDir(appPath).filePath(QStringLiteral("standalone-rpm")), error) ||
        !removeDirectory(QDir(descriptionsRoot).filePath(package), error))
        return Result::Failed;
    if (!QFile::remove(markerPath)) {
        if (error) *error = QStringLiteral("Cannot remove standalone cleanup marker: %1").arg(markerPath);
        return Result::Failed;
    }
    return Result::Removed;
}

void StandaloneCleanup::run()
{
    const QFileInfo root(m_appsRoot);
    if (m_organizationRoot.isEmpty() || m_certificate.isEmpty() || m_stateRoot.isEmpty() ||
        root.isSymLink() || !root.isDir() || !root.isReadable()) {
        errors << QStringLiteral("Standalone cleanup storage or package identity is unavailable.");
        return;
    }
    const QFileInfoList apps = QDir(m_appsRoot).entryInfoList(
        QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name);
    if (apps.size() > 4096) {
        errors << QStringLiteral("Standalone cleanup library is too large.");
        return;
    }
    for (const QFileInfo &app : apps) {
        const QString package = app.fileName();
        if (StandaloneDiagnosticRegistry::idForPackage(package).isEmpty()) continue;
        QString error;
        const Result result = process(m_appsRoot, m_descriptionsRoot, m_stateRoot, package,
            [this](const QString &name) {
                return StandaloneInstallStatus::query(name, m_organizationRoot, m_certificate, kTestCertPem);
            }, &error, m_detached);
        if (result == Result::Removed) removed << package;
        else if (result == Result::Observed) ++observed;
        else if (result == Result::Unavailable) unavailable = true;
        else if (result == Result::Failed) errors << error;
    }
}
