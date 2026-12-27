#ifndef ANDROID_COMPATIBILITY_LAYER_SHARED_MICROG_MODULE_H
#define ANDROID_COMPATIBILITY_LAYER_SHARED_MICROG_MODULE_H

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QSaveFile>
#include <QSettings>
#include <functional>

#ifndef Q_OS_WIN
#include <cerrno>
#include <sys/stat.h>
#endif

namespace SharedMicrogModule {
enum class Module { GmsCore, Companion };

inline QString path(const QString &sharedRoot, Module module = Module::GmsCore)
{
    return sharedRoot.isEmpty() ? QString() :
        QDir(sharedRoot).filePath(module == Module::Companion ? QStringLiteral("microg/Companion.apk")
                                                              : QStringLiteral("microg/GmsCore.apk"));
}

inline QString selectedGmsCore(const QString &selected, const QString &sharedRoot)
{
    const QString installed = path(sharedRoot);
    if (selected.isEmpty()) return installed;
    if (installed.isEmpty() || selected == installed) return selected;
    const QFileInfo shared(installed);
    if (!shared.isFile() || !shared.isReadable() || shared.isSymLink() ||
        QFileInfo(shared.absolutePath()).isSymLink())
        return selected;
#ifndef Q_OS_WIN
    struct stat info;
    const bool missing = ::lstat(QFile::encodeName(selected).constData(), &info) != 0 && errno == ENOENT;
#else
    const QFileInfo file(selected);
    const bool missing = !file.exists() && !file.isSymLink();
#endif
    return missing ? installed : selected;
}

inline bool remove(const QString &sharedRoot, QSettings &settings, QString *error)
{
    if (error) error->clear();
    auto fail = [error](const QString &message) {
        if (error) *error = message;
        return false;
    };
    const QString destination = path(sharedRoot);
    if (destination.isEmpty())
        return fail(QStringLiteral("The shared microG module directory is unavailable."));
    const QFileInfo target(destination);
    if (target.isSymLink() || QFileInfo(target.absolutePath()).isSymLink() ||
        (target.exists() && !target.isFile()))
        return fail(QStringLiteral("The shared microG module APK path is invalid."));
    if (!QDir().mkpath(target.absolutePath()))
        return fail(QStringLiteral("The shared microG module directory is unavailable."));
    QLockFile lock(destination + QStringLiteral(".lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0))
        return fail(QStringLiteral("Another microG update is in progress."));

    settings.sync();
    if (settings.status() != QSettings::NoError)
        return fail(QStringLiteral("Cannot read the microG update record."));
    const QString pathKey = QStringLiteral("googleServices/gmsApkPath");
    const QString digestKey = QStringLiteral("googleServices/managedSha256");
    const QVariant previousPath = settings.value(pathKey);
    const QVariant previousDigest = settings.value(digestKey);
    const bool hadPath = settings.contains(pathKey);
    const bool hadDigest = settings.contains(digestKey);
    settings.setValue(pathKey, destination);
    settings.remove(digestKey);
    settings.sync();
    if (settings.status() != QSettings::NoError)
        return fail(QStringLiteral("Cannot save the microG configuration."));

    if (QFileInfo::exists(destination) && !QFile::remove(destination)) {
        if (hadPath) settings.setValue(pathKey, previousPath); else settings.remove(pathKey);
        if (hadDigest) settings.setValue(digestKey, previousDigest); else settings.remove(digestKey);
        settings.sync();
        return fail(settings.status() == QSettings::NoError
                    ? QStringLiteral("Cannot remove the shared microG APK.")
                    : QStringLiteral("Cannot remove the shared microG APK or restore its configuration."));
    }
    return true;
}

inline bool publish(const QString &source, const QString &sharedRoot, QString *error,
                    QByteArray *digest = nullptr, Module module = Module::GmsCore,
                    const std::function<bool()> &current = {})
{
    if (error) error->clear();
    if (digest) digest->clear();
    auto fail = [error](const QString &message) {
        if (error) *error = message;
        return false;
    };
    const QString destination = path(sharedRoot, module);
    const QFileInfo sourceInfo(source), targetInfo(destination);
    if (destination.isEmpty() || !sourceInfo.isFile() || sourceInfo.isSymLink() ||
        sourceInfo.size() <= 0 || sourceInfo.size() > 512LL * 1024 * 1024 ||
        targetInfo.isSymLink())
        return fail(QStringLiteral("The shared microG module APK path is invalid."));
    const QString directory = targetInfo.absolutePath();
    if (!QDir().mkpath(directory) || QFileInfo(directory).isSymLink())
        return fail(QStringLiteral("The shared microG module directory is unavailable."));

    QFile input(source);
    if (!input.open(QIODevice::ReadOnly))
        return fail(QStringLiteral("Cannot read the installed microG APK."));
    QCryptographicHash sourceHash(QCryptographicHash::Sha256);
    if (!sourceHash.addData(&input))
        return fail(QStringLiteral("Cannot hash the installed microG APK."));
    const QByteArray expected = sourceHash.result();
    if (sourceInfo.absoluteFilePath() == targetInfo.absoluteFilePath()) {
        if (digest) *digest = expected;
        return true;
    }
    if (targetInfo.isFile() && targetInfo.size() == sourceInfo.size()) {
        QFile current(destination);
        QCryptographicHash currentHash(QCryptographicHash::Sha256);
        if (!current.open(QIODevice::ReadOnly) || !currentHash.addData(&current))
            return fail(QStringLiteral("Cannot read the shared microG module APK."));
        if (currentHash.result() == expected) {
            if (digest) *digest = expected;
            return true;
        }
    }
    if (!input.seek(0))
        return fail(QStringLiteral("Cannot reread the installed microG APK."));
    QSaveFile output(destination);
    output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly))
        return fail(QStringLiteral("Cannot stage the shared microG module APK."));
    QCryptographicHash copiedHash(QCryptographicHash::Sha256);
    qint64 copied = 0;
    while (!input.atEnd()) {
        const QByteArray bytes = input.read(65536);
        if (bytes.isEmpty() || copied > sourceInfo.size() - bytes.size() ||
            output.write(bytes) != bytes.size())
            return fail(QStringLiteral("Cannot copy the installed microG APK."));
        copied += bytes.size();
        copiedHash.addData(bytes);
    }
    if (input.error() != QFile::NoError || copied != sourceInfo.size() ||
        copiedHash.result() != expected)
        return fail(QStringLiteral("The installed microG APK changed during publication."));
    if (current && !current())
        return fail(QStringLiteral("The microG configuration changed."));
    if (!output.commit())
        return fail(QStringLiteral("Cannot publish the shared microG module APK."));
    if (digest) *digest = expected;
    return true;
}

inline bool prepare(const QString &source, const QString &sharedRoot, QSettings &settings,
                    QString *error, QByteArray *digest, const std::function<bool()> &current = {})
{
    const QString destination = path(sharedRoot);
    auto fail = [error](const QString &message) {
        if (error) *error = message;
        return false;
    };
    if (destination.isEmpty() || !QDir().mkpath(QFileInfo(destination).absolutePath()))
        return fail(QStringLiteral("The shared microG module directory is unavailable."));
    QLockFile lock(destination + QStringLiteral(".lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0))
        return fail(QStringLiteral("Another microG update is in progress."));

    settings.sync();
    if (settings.status() != QSettings::NoError)
        return fail(QStringLiteral("Cannot read the microG update record."));
    const QByteArray managed = settings.value(QStringLiteral("googleServices/managedSha256")).toByteArray();
    const QString selected = settings.value(QStringLiteral("googleServices/gmsApkPath")).toString();
    const QFileInfo target(destination), original(source);
    if (!selected.isEmpty() &&
        QFileInfo(selectedGmsCore(selected, sharedRoot)).absoluteFilePath() != original.absoluteFilePath())
        return fail(QStringLiteral("The microG configuration changed."));
    if (!original.isAbsolute() || !original.isFile() || original.isSymLink() ||
        target.isSymLink() || QFileInfo(target.absolutePath()).isSymLink())
        return fail(QStringLiteral("The shared microG module APK path is invalid."));
    if (target.exists() && target.absoluteFilePath() != original.absoluteFilePath()) {
        QFile current(destination), incoming(source);
        QCryptographicHash currentHash(QCryptographicHash::Sha256);
        QCryptographicHash incomingHash(QCryptographicHash::Sha256);
        if (!target.isFile() || !current.open(QIODevice::ReadOnly) ||
            !incoming.open(QIODevice::ReadOnly) || !currentHash.addData(&current) ||
            !incomingHash.addData(&incoming))
            return fail(QStringLiteral("Cannot compare the microG APKs."));
        const QByteArray currentDigest = currentHash.result();
        if (currentDigest != incomingHash.result() &&
            (managed.size() != 64 || currentDigest.toHex() != managed))
            return fail(QStringLiteral("The shared microG APK has no trusted update record; it was not replaced."));
    }

    if (current && !current())
        return fail(QStringLiteral("The microG configuration changed."));
    QByteArray publishedDigest;
    if (!publish(source, sharedRoot, error, &publishedDigest, Module::GmsCore, current)) return false;
    settings.sync();
    if (settings.status() != QSettings::NoError ||
        settings.value(QStringLiteral("googleServices/gmsApkPath")).toString() != selected ||
        (current && !current()))
        return fail(QStringLiteral("The microG configuration changed."));
    settings.setValue(QStringLiteral("googleServices/gmsApkPath"), destination);
    settings.sync();
    if (settings.status() != QSettings::NoError)
        return fail(QStringLiteral("The shared microG APK was published, but its path could not be saved."));

    if (digest) *digest = publishedDigest;
    if (error) error->clear();
    return true;
}
}

#endif
