#include "../shared_microg_module.h"

#include <QCoreApplication>
#include <QTemporaryDir>

#include <cstdio>
#include <sys/stat.h>

static bool writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
           file.write(bytes) == bytes.size();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    if (!directory.isValid()) return 1;
    const QDir root(directory.path());
    const QString source = root.filePath(QStringLiteral("installed.apk"));
    const QString shared = root.filePath(QStringLiteral("common"));
    const QString target = SharedMicrogModule::path(shared);
    QString error;
    QByteArray digest;
    if (!writeFile(source, "first") ||
        !SharedMicrogModule::publish(source, shared, &error, &digest) ||
        digest != QCryptographicHash::hash("first", QCryptographicHash::Sha256)) return 1;
    struct stat first = {}, unchanged = {}, replaced = {};
    if (::stat(QFile::encodeName(target).constData(), &first) ||
        !SharedMicrogModule::publish(source, shared, &error) ||
        ::stat(QFile::encodeName(target).constData(), &unchanged) ||
        first.st_ino != unchanged.st_ino) return 1;
    if (!writeFile(source, "other") || !SharedMicrogModule::publish(source, shared, &error) ||
        ::stat(QFile::encodeName(target).constData(), &replaced) ||
        replaced.st_ino == first.st_ino) return 1;
    QFile copied(target);
    if (!copied.open(QIODevice::ReadOnly) || copied.readAll() != "other") return 1;
    copied.close();
    const QString companion = SharedMicrogModule::path(shared, SharedMicrogModule::Module::Companion);
    if (!writeFile(source, "companion") ||
        !SharedMicrogModule::publish(source, shared, &error, nullptr, SharedMicrogModule::Module::Companion))
        return 1;
    QFile companionCopy(companion);
    if (!companionCopy.open(QIODevice::ReadOnly) || companionCopy.readAll() != "companion" ||
        !copied.open(QIODevice::ReadOnly) || copied.readAll() != "other") return 1;
    copied.close();
    if (SharedMicrogModule::publish(root.filePath(QStringLiteral("missing")), shared, &error) ||
        error.isEmpty()) return 1;
    if (!copied.open(QIODevice::ReadOnly) || copied.readAll() != "other") return 1;
    copied.close();
    if (!QFile::remove(target) || !QFile::link(source, target) ||
        SharedMicrogModule::publish(source, shared, &error) || error.isEmpty()) return 1;
    if (!QFile::remove(target)) return 1;

    QSettings settings(root.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    const QByteArray managedDigest = QCryptographicHash::hash("managed", QCryptographicHash::Sha256);
    settings.setValue(QStringLiteral("googleServices/managedSha256"), managedDigest.toHex());
    settings.setValue(QStringLiteral("googleServices/gmsApkPath"), source);
    settings.sync();
    if (!writeFile(source, "managed") ||
        !SharedMicrogModule::prepare(source, shared, settings, &error, &digest) ||
        digest != managedDigest || !QFileInfo::exists(source) ||
        settings.value(QStringLiteral("googleServices/gmsApkPath")).toString() != target)
        return 1;
    if (!SharedMicrogModule::prepare(target, shared, settings, &error, &digest) ||
        digest != managedDigest) return 1;
    settings.remove(QStringLiteral("googleServices/managedSha256"));
    settings.setValue(QStringLiteral("googleServices/gmsApkPath"), root.filePath(QStringLiteral("missing.apk")));
    settings.sync();
    if (!SharedMicrogModule::prepare(target, shared, settings, &error, &digest) ||
        digest != managedDigest || settings.contains(QStringLiteral("googleServices/managedSha256")) ||
        settings.value(QStringLiteral("googleServices/gmsApkPath")).toString() != target)
        return 1;
    settings.setValue(QStringLiteral("googleServices/managedSha256"), managedDigest.toHex());

    const QString external = root.filePath(QStringLiteral("external.apk"));
    settings.setValue(QStringLiteral("googleServices/gmsApkPath"), external);
    settings.sync();
    if (!writeFile(external, "new") ||
        !SharedMicrogModule::prepare(external, shared, settings, &error, &digest) ||
        !QFileInfo::exists(external)) return 1;
    settings.setValue(QStringLiteral("googleServices/gmsApkPath"), external);
    settings.sync();
    if (!writeFile(source, "legacy") || !writeFile(external, "other") ||
        SharedMicrogModule::prepare(external, shared, settings, &error, &digest) ||
        error.isEmpty() || !QFileInfo::exists(source) || !QFileInfo::exists(external))
        return 1;
    if (!copied.open(QIODevice::ReadOnly) || copied.readAll() != "new") return 1;
    copied.close();
    if (!writeFile(external, "new") ||
        !SharedMicrogModule::prepare(external, shared, settings, &error, &digest) ||
        !QFileInfo::exists(source) || !QFileInfo::exists(external)) return 1;
    settings.setValue(QStringLiteral("googleServices/gmsApkPath"), source);
    settings.setValue(QStringLiteral("googleServices/managedSha256"),
                      QCryptographicHash::hash("new", QCryptographicHash::Sha256).toHex());
    settings.sync();
    if (!writeFile(source, "managed") ||
        SharedMicrogModule::prepare(source, shared, settings, &error, &digest,
                                    []() { return false; }) ||
        error.isEmpty() || !QFileInfo::exists(source)) return 1;
    if (!copied.open(QIODevice::ReadOnly) || copied.readAll() != "new") return 1;
    copied.close();
    settings.setValue(QStringLiteral("googleServices/gmsApkPath"), external);
    settings.sync();
    if (SharedMicrogModule::prepare(source, shared, settings, &error, &digest) ||
        error.isEmpty() || !QFileInfo::exists(source)) return 1;
    QLockFile lock(target + QStringLiteral(".lock"));
    if (!lock.tryLock(0) ||
        SharedMicrogModule::prepare(external, shared, settings, &error, &digest) ||
        error.isEmpty()) return 1;
    if (SharedMicrogModule::remove(shared, settings, &error) || error.isEmpty()) return 1;
    lock.unlock();
    const QString accountData = root.filePath(QStringLiteral("account-data"));
    if (!writeFile(accountData, "account") ||
        !SharedMicrogModule::remove(shared, settings, &error) ||
        QFileInfo::exists(target) || !QFileInfo::exists(external) ||
        !QFileInfo::exists(accountData) || !QFileInfo::exists(companion) ||
        settings.value(QStringLiteral("googleServices/gmsApkPath")).toString() != target ||
        settings.contains(QStringLiteral("googleServices/managedSha256"))) return 1;
    if (!QFile::link(external, target) ||
        SharedMicrogModule::remove(shared, settings, &error) || error.isEmpty() ||
        !QFileInfo::exists(external)) return 1;
    std::puts("Shared microG module publication OK");
    return 0;
}
