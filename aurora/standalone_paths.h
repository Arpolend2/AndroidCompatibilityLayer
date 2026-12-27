#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_STANDALONE_PATHS_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_STANDALONE_PATHS_H

#include <QString>
#include <QStringList>

struct StandalonePaths {
    QString androidRoot;
    QString apk;
    QString splits;
    QString data;
    QString lock;
    QString displayName;
    QString locale;
    QString theme;
    QString location;
    QStringList deniedPermissions;
    bool standaloneSnapshots = false;
    bool fileDiagnostics = false;
    bool sharedMicrog = false;
    bool sharedQml = false;
    bool webView = false;
    bool androidUiOnly = false;
};

enum class StandaloneRuntimeError { None, Unavailable, Incompatible };

bool standalonePaths(const QString &appId, const QString &executableName,
                     const QString &resourceRoot, const QString &privateRoot,
                     StandalonePaths *paths, QString *error,
                     const QString &sharedRuntimeRoot = QString(),
                     StandaloneRuntimeError *runtimeError = nullptr,
                     const QString &sharedAppsRoot = QString());

#endif
