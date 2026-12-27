#include "../standalone_install_status.h"
#include "../standalone_update_guard.h"
#include "../play_store_updates.h"
#include "../rpm_test_keys.h"

#include <QCoreApplication>
#include <QDir>
#include <QTemporaryDir>

static bool writeFile(const QString &path, const QByteArray &value)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(value) == value.size();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir temporary;
    if (!temporary.isValid()) return 1;
    const QString root = temporary.path();
    const QString runtime = root + QStringLiteral("/appmanager/android-runtime");
    const QString package = QStringLiteral("org.example.app");
    const QString id = StandaloneDiagnosticRegistry::idForPackage(package);
    const QString markerDir = root + QLatin1Char('/') + id.mid(29);
    const QString marker = markerDir + QStringLiteral("/installed");
    const QByteArray certificateId("1d8521d0b43315e104e30ed29c4a668343d6b3421438e21a3275139644b61e10");
    const auto status = [&]() {
        return StandaloneInstallStatus::query(package, root, certificateId, kTestCertPem);
    };
    using StandaloneInstallStatus::State;
    StandaloneInstallStatus::UninstallVisibility visibility;
    const QString other = QStringLiteral("org.example.other");
    if (visibility.observe(package, State::Absent) || visibility.hidden(package) ||
        visibility.observe(package, State::Installed) ||
        visibility.observe(other, State::Installed) ||
        visibility.observe(package, State::Unknown) || visibility.hidden(package) ||
        !visibility.observe(package, State::Absent) || !visibility.hidden(package) ||
        visibility.hidden(other) || visibility.observe(package, State::Unknown) ||
        visibility.observe(package, State::Absent) || !visibility.hidden(package) ||
        !visibility.observe(package, State::Installed) || visibility.hidden(package)) return 1;
    visibility.forget(package);
    if (visibility.observe(package, State::Absent) || visibility.hidden(package)) return 1;
    if (status() != State::Unknown || !QDir().mkpath(runtime) ||
        !writeFile(runtime + QStringLiteral("/.standalone-abi"), "2\n") ||
        status() != State::Absent ||
        StandaloneInstallStatus::query(package, root, QByteArray("wrong"), kTestCertPem) != State::Unknown ||
        StandaloneInstallStatus::query(package, root, certificateId, QByteArray("wrong")) != State::Unknown ||
        StandaloneInstallStatus::query(QStringLiteral("../bad"), root, certificateId, kTestCertPem) != State::Unknown ||
        !QDir().mkpath(markerDir) || status() != State::Absent ||
        !writeFile(marker, "org.example.other\n") || status() != State::Unknown ||
        !writeFile(marker, "org.example.app\n") || status() != State::Installed) return 1;
    StandaloneInstallStatus::RpmVersion installedVersion;
    const auto versionStatus = [&]() {
        return StandaloneInstallStatus::query(package, root, certificateId, kTestCertPem, &installedVersion);
    };
    QString updateError;
    if (versionStatus() != State::Installed || installedVersion.known() ||
        StandaloneUpdateGuard::permitted(State::Installed, installedVersion, &updateError) ||
        !StandaloneUpdateGuard::permitted(State::Absent, installedVersion, &updateError) ||
        StandaloneUpdateGuard::permitted(State::Unknown, installedVersion, &updateError) || updateError.isEmpty() ||
        !writeFile(marker, "org.example.app\n1.2.3\n1\n") ||
        versionStatus() != State::Installed || installedVersion.version != QLatin1String("1.2.3") ||
        status() != State::Installed ||
        installedVersion.release != QLatin1String("1") ||
        !installedVersion.known() ||
        StandaloneUpdateGuard::permitted(State::Installed, installedVersion, &updateError) ||
        !writeFile(marker, "org.example.app\n1.2.3\n1\nextra\n") ||
        versionStatus() != State::Installed || installedVersion.known() ||
        installedVersion.state != StandaloneInstallStatus::VersionState::Invalid ||
        StandaloneUpdateGuard::permitted(State::Installed, installedVersion, &updateError) ||
        !writeFile(marker, "org.example.other\n1.2.3\n1\n") ||
        versionStatus() != State::Unknown ||
        !writeFile(marker, "org.example.app\n1.2.3\nbad-release\n") ||
        versionStatus() != State::Installed || installedVersion.known() ||
        !writeFile(marker, "org.example.app\n1.2.3\n1\n")) return 1;
    using StandaloneRpmVersion::compare;
    if (compare("1.10", "1", "1.9", "99") <= 0 ||
        compare("1.02", "1", "1.2", "1") != 0 ||
        compare("1.2~rc1", "1", "1.2", "1") >= 0 ||
        compare("1.2", "10", "1.2", "9") <= 0 ||
        compare("1.a", "1", "1.1", "1") >= 0 ||
        compare("1.0", "1", "1.0.0", "1") >= 0) return 1;
    StandaloneInstallStatus::RpmVersion known;
    known.version = QStringLiteral("1.2.3");
    known.release = QStringLiteral("2");
    known.state = StandaloneInstallStatus::VersionState::Known;
    StandaloneInstallStatus::RpmVersion candidate = known;
    if (!writeFile(marker, "org.example.app\n1.2.3\n2\n") ||
        !StandaloneUpdateGuard::markerMatches(versionStatus(), installedVersion, candidate) ||
        !writeFile(marker, "org.example.app\n1.2.3\n2\nextra\n") ||
        StandaloneUpdateGuard::markerMatches(versionStatus(), installedVersion, candidate) ||
        !writeFile(marker, "org.example.app\n1.2.3\n1\n") ||
        !StandaloneUpdateGuard::markerMatches(State::Installed, known, candidate) ||
        StandaloneUpdateGuard::markerMatches(State::Unknown, known, candidate) ||
        StandaloneUpdateGuard::markerMatches(State::Absent, known, candidate)) return 1;
    candidate.version = QStringLiteral("1.2.03");
    if (StandaloneUpdateGuard::markerMatches(State::Installed, known, candidate)) return 1;
    candidate = known;
    candidate.state = StandaloneInstallStatus::VersionState::Missing;
    if (StandaloneUpdateGuard::markerMatches(State::Installed, known, candidate)) return 1;
    candidate = known;
    candidate.release = QStringLiteral("1");
    if (StandaloneUpdateGuard::markerMatches(State::Installed, known, candidate)) return 1;
    updateError.clear();
    bool downgrade = false;
    if (StandaloneUpdateGuard::canPrepare(State::Installed, known, candidate, &updateError, &downgrade) ||
        !downgrade || updateError != QObject::tr("A newer version of this app is already installed.")) return 1;
    updateError.clear();
    if (StandaloneUpdateGuard::permitted(State::Installed, known, &updateError, &candidate, &downgrade) ||
        !downgrade ||
        updateError != QObject::tr("A newer version of this app is already installed.")) return 1;
    candidate.release = QStringLiteral("2");
    updateError.clear();
    if (StandaloneUpdateGuard::canPrepare(State::Installed, known, candidate, &updateError, &downgrade) ||
        !downgrade || updateError != QObject::tr("The same version of this app is already installed.")) return 1;
    updateError.clear();
    if (StandaloneUpdateGuard::permitted(State::Installed, known, &updateError, &candidate, &downgrade) ||
        !downgrade ||
        updateError != QObject::tr("The same version of this app is already installed.")) return 1;
    candidate.release = QStringLiteral("3");
    updateError.clear();
    if (!StandaloneUpdateGuard::canPrepare(State::Installed, known, candidate, &updateError, &downgrade) ||
        downgrade || !updateError.isEmpty() ||
        StandaloneUpdateGuard::canPrepare(State::Unknown, known, candidate, &updateError, &downgrade) ||
        downgrade || updateError.isEmpty()) return 1;
    updateError.clear();
    if (StandaloneUpdateGuard::permitted(State::Installed, known, &updateError, &candidate, &downgrade) ||
        downgrade ||
        !updateError.contains(QStringLiteral("not available yet"))) return 1;
    const QVariantList apps{
        QVariantMap{{QStringLiteral("package"), package}, {QStringLiteral("versionCode"), 5}},
        QVariantMap{{QStringLiteral("package"), QStringLiteral("org.example.absent")}, {QStringLiteral("versionCode"), 2}},
        QVariantMap{{QStringLiteral("package"), QStringLiteral("../invalid")}, {QStringLiteral("versionCode"), 3}}
    };
    const auto query = [&](const QString &name) {
        return StandaloneInstallStatus::query(name, root, certificateId, kTestCertPem);
    };
    int unavailable = 0;
    const QVariantMap requested = PlayStoreUpdates::installedVersions(apps, query, &unavailable);
    if (requested.size() != 1 || requested.value(package).toLongLong() != 5 || unavailable != 1) return 1;
    if (!QFile::remove(marker) || status() != State::Absent) return 1;
    const QVariantMap current = PlayStoreUpdates::installedVersions(apps, query, &unavailable, &requested);
    QVariantMap updates;
    int unchecked = 0;
    const QJsonArray response{QJsonObject{{QStringLiteral("packageName"), package},
                                         {QStringLiteral("versionCode"), QStringLiteral("6")}}};
    if (!current.isEmpty() || unavailable != 0 ||
        !PlayStoreUpdates::compare(requested, current, response, &updates, &unchecked) ||
        !updates.isEmpty() || unchecked != 1 ||
        !QFile::link(runtime + QStringLiteral("/.standalone-abi"), marker) ||
        status() != State::Unknown ||
        !QFile::remove(marker) || !QFile::remove(runtime + QStringLiteral("/.standalone-abi")) ||
        status() != State::Unknown) return 1;
    const QString appPath = root + QStringLiteral("/saved-app");
    const QString cache = appPath + QStringLiteral("/standalone-rpm");
    const QString rpm = cache + QLatin1Char('/') + id + QStringLiteral("-1.2.3-1.aarch64.rpm");
    const QString newer = cache + QLatin1Char('/') + id + QStringLiteral("-1.2.3-2.aarch64.rpm");
    const QString metadata = cache + QStringLiteral("/.rpm-cache.json");
    const QString mapping = cache + QStringLiteral("/.last-created-app-id");
    QString cleanupError;
    if (!QDir().mkpath(cache) || !writeFile(rpm, "rpm") || !writeFile(newer, "newer") ||
        !writeFile(metadata, "{}") || !writeFile(mapping, id.toLatin1()) ||
        !StandaloneInstallStatus::removeConfirmedRpmCache(appPath, package, {}, &cleanupError) ||
        !QFile::exists(rpm)) return 1;
    known.version = QStringLiteral("1.2.3");
    known.release = QStringLiteral("9");
    if (!StandaloneInstallStatus::removeConfirmedRpmCache(appPath, package, known, &cleanupError) ||
        !QFile::exists(rpm) || !QFile::exists(metadata)) return 1;
    known.release = QStringLiteral("1");
    if (!StandaloneInstallStatus::removeConfirmedRpmCache(appPath, package, known, &cleanupError) ||
        QFile::exists(rpm) || QFile::exists(metadata) || !QFile::exists(newer) || !QFile::exists(mapping) ||
        !StandaloneInstallStatus::removeConfirmedRpmCache(appPath, package, known, &cleanupError) ||
        !QFile::link(newer, rpm) ||
        StandaloneInstallStatus::removeConfirmedRpmCache(appPath, package, known, &cleanupError) ||
        cleanupError.isEmpty() || !QFile::exists(newer)) return 1;
    return 0;
}
