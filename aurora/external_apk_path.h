#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_EXTERNAL_APK_PATH_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_EXTERNAL_APK_PATH_H

#include <QString>

bool externalApkPath(const QString &argument, QString *path, QString *error, bool allowBundles = false);
bool nativeStoreHelperArchivePath(const QString &guestPath, const QString &archiveType,
                                  const QString &outputDirectory, QString *hostPath);
bool removeNativeStoreDownloadFiles(const QString &outputDirectory, const QString &requestId);

#endif
