#ifndef ACL_STANDALONE_UPDATE_GUARD_H
#define ACL_STANDALONE_UPDATE_GUARD_H

#include "rpm_test_keys.h"
#include "shared_package_root.h"
#include "standalone_install_status.h"
#include "standalone_rpm_version.h"
#include "../core/src/apk/mg_apk.h"

#include <QFileInfo>
#include <QObject>
#include <QRegularExpression>
#include <functional>

namespace StandaloneUpdateGuard {

using Check = std::function<bool(const QString &, const QString &, QString *, bool *)>;
enum class Confirmation { Confirmed, Pending, Error };

inline bool candidateVersion(const QString &package, const QString &apk,
                             StandaloneInstallStatus::RpmVersion *version, QString *error)
{
    mg_apk_info info;
    const QByteArray path = QFile::encodeName(apk);
    QByteArray rpmVersion, rpmRelease;
    if (!mg_apk_read_info(path.constData(), &info) ||
        QString::fromUtf8(info.package) != package ||
        !StandaloneRpmVersion::fromApk(QString::fromUtf8(info.version_name),
                                       static_cast<quint32>(info.version_code),
                                       &rpmVersion, &rpmRelease)) {
        if (error) *error = QObject::tr("Cannot inspect the APK version; the APK was not updated.");
        return false;
    }
    version->version = QString::fromLatin1(rpmVersion);
    version->release = QString::fromLatin1(rpmRelease);
    version->state = StandaloneInstallStatus::VersionState::Known;
    return true;
}

inline bool markerMatches(StandaloneInstallStatus::State state,
                          const StandaloneInstallStatus::RpmVersion &installed,
                          const StandaloneInstallStatus::RpmVersion &candidate)
{
    return state == StandaloneInstallStatus::State::Installed && installed.known() &&
        candidate.known() && installed.version == candidate.version &&
        installed.release == candidate.release;
}

inline bool canPrepare(StandaloneInstallStatus::State state,
                       const StandaloneInstallStatus::RpmVersion &installed,
                       const StandaloneInstallStatus::RpmVersion &candidate,
                       QString *error, bool *versionRejected = nullptr)
{
    using namespace StandaloneInstallStatus;
    if (versionRejected) *versionRejected = false;
    if (state != State::Installed || !installed.known() || !candidate.known()) {
        if (error) *error = QObject::tr("Cannot verify the standalone installation; the APK was not updated.");
        return false;
    }
    const int order = StandaloneRpmVersion::compare(
        candidate.version.toLatin1(), candidate.release.toLatin1(),
        installed.version.toLatin1(), installed.release.toLatin1());
    if (order > 0) return true;
    if (versionRejected) *versionRejected = true;
    if (error) *error = order == 0
        ? QObject::tr("The same version of this app is already installed.")
        : QObject::tr("A newer version of this app is already installed.");
    return false;
}

inline bool permitted(StandaloneInstallStatus::State state,
                      const StandaloneInstallStatus::RpmVersion &version, QString *error,
                      const StandaloneInstallStatus::RpmVersion *candidate = nullptr,
                      bool *versionRejected = nullptr)
{
    using namespace StandaloneInstallStatus;
    if (versionRejected) *versionRejected = false;
    if (state == State::Absent) return true;
    if (state == State::Installed && version.known() && candidate && candidate->known() &&
        !canPrepare(state, version, *candidate, error, versionRejected)) return false;
    if (error) {
        *error = state == State::Installed && version.known()
            ? QObject::tr("The standalone RPM must be updated before updating this APK. "
                          "Standalone RPM updates are not available yet.")
            : QObject::tr("Cannot verify the standalone installation; the APK was not updated.");
    }
    return false;
}

inline bool checkCurrent(const QString &package, const QString &candidateApk, QString *error, bool *versionRejected)
{
    if (versionRejected) *versionRejected = false;
    std::string rootError, certificate;
    const std::string root = SharedPackageRoot::current(&rootError, &certificate);
    if (root.empty()) {
        if (error) *error = QObject::tr("Cannot verify the standalone installation; the APK was not updated.");
        qWarning("Standalone update verification failed: %s", rootError.c_str());
        return false;
    }
    StandaloneInstallStatus::RpmVersion version;
    const auto state = StandaloneInstallStatus::query(
        package, QFileInfo(QString::fromStdString(root)).dir().path(),
        QByteArray::fromStdString(certificate), kTestCertPem, &version);
    StandaloneInstallStatus::RpmVersion candidate;
    if (state == StandaloneInstallStatus::State::Installed && version.known()) {
        if (!candidateVersion(package, candidateApk, &candidate, error)) return false;
    }
    return permitted(state, version, error, &candidate, versionRejected);
}

inline Confirmation installedCandidateStatus(const QString &package, const QString &candidateApk, QString *error)
{
    if (error) error->clear();
    std::string rootError, certificate;
    const std::string root = SharedPackageRoot::current(&rootError, &certificate);
    StandaloneInstallStatus::RpmVersion installed, candidate;
    if (root.empty()) {
        qWarning("Standalone update verification failed: %s", rootError.c_str());
        if (error) *error = QObject::tr("Cannot verify the standalone installation; the APK was not updated.");
        return Confirmation::Error;
    }
    if (!candidateVersion(package, candidateApk, &candidate, error)) return Confirmation::Error;
    const auto state = StandaloneInstallStatus::query(
        package, QFileInfo(QString::fromStdString(root)).dir().path(),
        QByteArray::fromStdString(certificate), kTestCertPem, &installed);
    if (markerMatches(state, installed, candidate)) return Confirmation::Confirmed;
    if (state == StandaloneInstallStatus::State::Unknown ||
        (state == StandaloneInstallStatus::State::Installed && !installed.known())) {
        if (error) *error = QObject::tr("Cannot verify the standalone installation; the APK was not updated.");
        return Confirmation::Error;
    }
    if (state == StandaloneInstallStatus::State::Installed &&
        StandaloneRpmVersion::compare(installed.version.toLatin1(), installed.release.toLatin1(),
                                      candidate.version.toLatin1(), candidate.release.toLatin1()) >= 0) {
        if (error) *error = QObject::tr("Cannot verify the standalone installation; the APK was not updated.");
        return Confirmation::Error;
    }
    if (error) *error = QObject::tr("The standalone RPM installation was not confirmed; the APK was not updated.");
    return Confirmation::Pending;
}

inline bool checkCanPrepare(const QString &package, const QString &candidateApk, QString *error,
                            bool *versionRejected)
{
    if (error) error->clear();
    if (versionRejected) *versionRejected = false;
    std::string rootError, certificate;
    const std::string root = SharedPackageRoot::current(&rootError, &certificate);
    if (root.empty()) {
        if (error) *error = QObject::tr("Cannot verify the standalone installation; the APK was not updated.");
        qWarning("Standalone update verification failed: %s", rootError.c_str());
        return false;
    }
    StandaloneInstallStatus::RpmVersion installed, candidate;
    const auto state = StandaloneInstallStatus::query(
        package, QFileInfo(QString::fromStdString(root)).dir().path(),
        QByteArray::fromStdString(certificate), kTestCertPem, &installed);
    if (!candidateVersion(package, candidateApk, &candidate, error)) return false;
    return canPrepare(state, installed, candidate, error, versionRejected);
}

inline bool checkApkUpgrade(const QString &storeRoot, const QString &package, const QString &candidateApk,
                            QString *error, bool *versionRejected)
{
    if (error) error->clear();
    if (versionRejected) *versionRejected = false;
    static const QRegularExpression packagePattern(
        QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z_][A-Za-z0-9_]*)+$"));
    if (storeRoot.isEmpty() || package.size() > 255 || !packagePattern.match(package).hasMatch()) {
        if (error) *error = QObject::tr("Cannot inspect the APK version; the APK was not updated.");
        return false;
    }
    StandaloneInstallStatus::RpmVersion installed, candidate;
    StandaloneInstallStatus::Directory root(::open(QFile::encodeName(storeRoot).constData(),
        O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    StandaloneInstallStatus::Directory app(root.get() < 0 ? -1 :
        ::openat(root.get(), package.toUtf8().constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    StandaloneInstallStatus::Directory active(app.get() < 0 ? -1 :
        ::openat(app.get(), "active", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    StandaloneInstallStatus::Directory file(active.get() < 0 ? -1 :
        ::openat(active.get(), "base.apk", O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
    struct stat info;
    if (file.get() < 0 || ::fstat(file.get(), &info) != 0 || !S_ISREG(info.st_mode)) {
        if (error) *error = QObject::tr("Cannot inspect the APK version; the APK was not updated.");
        return false;
    }
    const QString installedApk = QStringLiteral("/proc/self/fd/") + QString::number(file.get());
    if (!candidateVersion(package, installedApk, &installed, error) ||
        !candidateVersion(package, candidateApk, &candidate, error)) return false;
    return canPrepare(StandaloneInstallStatus::State::Installed, installed, candidate, error, versionRejected);
}

inline bool checkCurrentWithInstalled(const QString &storeRoot, const QString &package,
                                      const QString &candidateApk, QString *error, bool *versionRejected)
{
    return checkApkUpgrade(storeRoot, package, candidateApk, error, versionRejected) &&
        checkCurrent(package, candidateApk, error, versionRejected);
}

inline bool checkCanPrepareWithInstalled(const QString &storeRoot, const QString &package,
                                         const QString &candidateApk, QString *error, bool *versionRejected)
{
    return checkApkUpgrade(storeRoot, package, candidateApk, error, versionRejected) &&
        checkCanPrepare(package, candidateApk, error, versionRejected);
}

}
#endif
