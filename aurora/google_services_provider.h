#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_GOOGLE_SERVICES_PROVIDER_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_GOOGLE_SERVICES_PROVIDER_H

#include "shared_microg_module.h"

#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QString>

#ifndef Q_OS_WIN
#include <cerrno>
#include <sys/stat.h>
#endif

namespace GoogleServicesProvider {
inline bool read(QSettings &settings, QString *provider, QString *error,
                 const QString &sharedRoot = QString(), QString *apkPath = nullptr)
{
    settings.sync();
    if (settings.status() != QSettings::NoError) {
        if (error) *error = QStringLiteral("Cannot read the manager settings.");
        return false;
    }
    const QString saved = settings.value(QStringLiteral("googleServices/provider"),
                                         QStringLiteral("microg")).toString();
    if (settings.status() != QSettings::NoError) {
        if (error) *error = QStringLiteral("Cannot read the manager settings.");
        return false;
    }
    if (saved != QLatin1String("none") && saved != QLatin1String("microg")) {
        if (error) *error = QStringLiteral("Invalid Google services provider setting.");
        return false;
    }
    const QString selected = settings.value(QStringLiteral("googleServices/gmsApkPath")).toString();
    if (settings.status() != QSettings::NoError) {
        if (error) *error = QStringLiteral("Cannot read the manager settings.");
        return false;
    }
    const QString path = SharedMicrogModule::selectedGmsCore(selected, sharedRoot);
    if (apkPath) *apkPath = path;
    if (!path.isEmpty()) {
#ifndef Q_OS_WIN
        struct stat info;
        if (::lstat(QFile::encodeName(path).constData(), &info) != 0) {
            if (errno == ENOENT) {
                if (provider) *provider = QStringLiteral("none");
                if (error) error->clear();
                return true;
            }
            if (error) *error = QStringLiteral("Cannot inspect the selected microG APK.");
            return false;
        }
#else
        if (!QFileInfo::exists(path) && !QFileInfo(path).isSymLink()) {
            if (provider) *provider = QStringLiteral("none");
            if (error) error->clear();
            return true;
        }
#endif
        const QFileInfo file(path);
        if (!file.isFile() || !file.isReadable() ||
            (path == SharedMicrogModule::path(sharedRoot) &&
             (file.isSymLink() || QFileInfo(file.absolutePath()).isSymLink()))) {
            if (error) *error = QStringLiteral("The selected microG APK is not a readable file.");
            return false;
        }
    }
    if (provider) *provider = QStringLiteral("microg");
    if (error) error->clear();
    return true;
}
}

#endif
