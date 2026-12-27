#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_APP_STORAGE_PERMISSIONS_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_APP_STORAGE_PERMISSIONS_H

#include <QFile>
#include <QString>

#include <sys/stat.h>

inline bool setSharedAppDirectoryPermissions(const QString &path)
{
    const QByteArray encoded = QFile::encodeName(path);
    return chmod(encoded.constData(), 02770) == 0;
}

inline bool setSharedApkFilePermissions(const QString &path)
{
    const QByteArray encoded = QFile::encodeName(path);
    return chmod(encoded.constData(), 0640) == 0;
}

#endif
