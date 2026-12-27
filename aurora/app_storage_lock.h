#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_APP_STORAGE_LOCK_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_APP_STORAGE_LOCK_H

#include <QDir>
#include <QCryptographicHash>
#include <QFile>
#include <QString>

#include <cerrno>
#include <sys/stat.h>

inline QString appStorageLockPath(const QString &root, const QString &package)
{
    const QByteArray hash = QCryptographicHash::hash(package.toUtf8(), QCryptographicHash::Sha256).toHex();
    return QDir(root).filePath(QStringLiteral(".running-") + QString::fromLatin1(hash) + QStringLiteral(".lock"));
}

// Call while holding the app's storage lock.
inline bool appStorageHasPendingUpdate(const QString &appPath)
{
    const QByteArray path = QFile::encodeName(QDir(appPath).filePath(QStringLiteral(".standalone-update")));
    struct stat status;
    return ::lstat(path.constData(), &status) == 0 || errno != ENOENT;
}

#endif
