#include "standalone_paths.h"

#include "apk_store.h"
#include "runtime_settings.h"
#include "permission_settings.h"
#include "shared_runtime.h"
#include "../core/include/megler.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>

bool standalonePaths(const QString &appId, const QString &executableName,
                     const QString &resourceRoot, const QString &privateRoot,
                     StandalonePaths *paths, QString *error, const QString &sharedRuntimeRoot,
                     StandaloneRuntimeError *runtimeError, const QString &sharedAppsRoot)
{
    if (error) error->clear();
    if (runtimeError) *runtimeError = StandaloneRuntimeError::None;
    auto fail = [error](const QString &message) {
        if (error) *error = message;
        return false;
    };
    static const QRegularExpression identity(QStringLiteral("^ru\\.androidcompatibilitylayer\\.Android[0-9a-f]{24}$"));
    if (!paths || !identity.match(appId).hasMatch() || executableName != appId ||
        resourceRoot.isEmpty() || privateRoot.isEmpty())
        return fail(QStringLiteral("Invalid standalone application identity or storage."));

    QFile metadata(QDir(resourceRoot).filePath(QStringLiteral("standalone.json")));
    if (!metadata.open(QIODevice::ReadOnly))
        return fail(QStringLiteral("Cannot read standalone metadata: %1").arg(metadata.errorString()));
    if (metadata.size() > 4096)
        return fail(QStringLiteral("Standalone metadata is too large."));
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(metadata.readAll(), &parseError);
    if (metadata.error() != QFile::NoError || parseError.error != QJsonParseError::NoError || !doc.isObject())
        return fail(QStringLiteral("Invalid standalone metadata."));
    const QJsonObject object = doc.object();
    const QString package = object.value(QStringLiteral("package")).toString();
    const QJsonValue sharedAppsValue = object.value(QStringLiteral("sharedApps"));
    const QJsonValue sharedQmlValue = object.value(QStringLiteral("sharedQml"));
    const QString displayName = object.value(QStringLiteral("displayName")).toString();
    const QJsonValue localeValue = object.value(QStringLiteral("locale"));
    const QJsonValue themeValue = object.value(QStringLiteral("theme"));
    const QJsonValue locationValue = object.value(QStringLiteral("location"));
    const QString locale = localeValue.toString();
    const QString theme = themeValue.toString();
    const QString location = locationValue.toString();
    const QJsonValue permissionsValue = object.value(QStringLiteral("deniedPermissions"));
    const QJsonValue snapshotsValue = object.value(QStringLiteral("standaloneSnapshots"));
    const QJsonValue diagnosticsValue = object.value(QStringLiteral("fileDiagnostics"));
    const QJsonValue sharedMicrogValue = object.value(QStringLiteral("sharedMicrog"));
    const QJsonValue webViewValue = object.value(QStringLiteral("webView"));
    const QJsonValue androidUiOnlyValue = object.value(QStringLiteral("androidUiOnly"));
    QStringList deniedPermissions;
    const ApkStore privateStore(QDir(privateRoot).filePath(QStringLiteral("apps")));
    const QString data = privateStore.dataPath(package);
    const QString lock = ApkStore(sharedAppsRoot).lockPath(package);
    QString apk;
    const QJsonValue runtimeAbi = object.value(QStringLiteral("sharedRuntimeAbi"));
    if (object.value(QStringLiteral("appId")).toString() != appId || displayName.isEmpty() ||
        displayName.size() > 512 ||
        (!localeValue.isUndefined() && !localeValue.isString()) ||
        (!themeValue.isUndefined() && !themeValue.isString()) ||
        (!locationValue.isUndefined() && !locationValue.isString()) ||
        !snapshotsValue.isBool() || !snapshotsValue.toBool() ||
        (!diagnosticsValue.isUndefined() && !diagnosticsValue.isBool()) ||
        !sharedAppsValue.isBool() || !sharedAppsValue.toBool() ||
        !sharedQmlValue.isBool() || !sharedQmlValue.toBool() ||
        (!sharedMicrogValue.isUndefined() && !sharedMicrogValue.isBool()) ||
        (!webViewValue.isUndefined() && !webViewValue.isBool()) ||
        (!androidUiOnlyValue.isUndefined() && !androidUiOnlyValue.isBool()) ||
        (!permissionsValue.isUndefined() && !PermissionSettings::parse(permissionsValue, &deniedPermissions)) ||
        (!locale.isEmpty() && !RuntimeSettings::validLocale(locale)) ||
        !RuntimeSettings::validTheme(theme) ||
        (!location.isEmpty() && !RuntimeSettings::parseLocation(location, nullptr, nullptr)) ||
        data.isEmpty() || lock.isEmpty() ||
        !runtimeAbi.isString() || !SharedRuntime::validVersion(runtimeAbi.toString()) ||
        sharedAppsRoot.isEmpty())
        return fail(QStringLiteral("Standalone package contents are missing or invalid."));
    if (!sharedAppsRoot.isEmpty()) {
        const ApkStore sharedStore(sharedAppsRoot);
        const QString appPath = sharedStore.appPath(package);
        const QString activePath = QDir(appPath).filePath(QStringLiteral("active"));
        const QFileInfo appInfo(appPath), activeInfo(activePath), sharedApkInfo(sharedStore.apkPath(package));
        if (appInfo.exists() || appInfo.isSymLink()) {
            if (appInfo.isSymLink() || !appInfo.isDir() || activeInfo.isSymLink() ||
                !activeInfo.isDir() || sharedApkInfo.isSymLink() || !sharedApkInfo.isFile())
                return fail(QStringLiteral("The shared APK set is missing or unsafe."));
            const QFileInfo splitsInfo(QDir(activePath).filePath(QStringLiteral("splits")));
            QString splitError;
            if (!ApkStore::validSplitDirectory(splitsInfo.absoluteFilePath(), &splitError))
                return fail(QStringLiteral("The shared APK splits are missing or unsafe."));
            const QByteArray apkBytes = QFile::encodeName(sharedApkInfo.absoluteFilePath());
            const QByteArray splitBytes = QFile::encodeName(splitsInfo.absoluteFilePath());
            char *raw = splitsInfo.isDir()
                ? megler_apk_report_splits(apkBytes.constData(), splitBytes.constData())
                : megler_apk_report(apkBytes.constData());
            if (!raw) return fail(QStringLiteral("Could not inspect the shared APK set."));
            QJsonParseError inspectError;
            const QJsonDocument inspection = QJsonDocument::fromJson(QByteArray(raw), &inspectError);
            megler_free(raw);
            if (inspectError.error != QJsonParseError::NoError || !inspection.isObject() ||
                !inspection.object().value(QStringLiteral("ok")).toBool() ||
                inspection.object().value(QStringLiteral("package")).toString() != package ||
                !inspection.object().value(QStringLiteral("runnable")).toBool())
                return fail(QStringLiteral("The shared APK set does not match the standalone package."));
            apk = sharedApkInfo.absoluteFilePath();
        } else {
            return fail(QStringLiteral("This standalone app is no longer installed in the shared app library."));
        }
    }
    if (!QFileInfo(apk).isFile() || QFileInfo(apk).isSymLink())
        return fail(QStringLiteral("Standalone package contents are missing or invalid."));
    const QString available = SharedRuntime::version(sharedRuntimeRoot);
    if (available.isEmpty()) {
        if (runtimeError) *runtimeError = StandaloneRuntimeError::Unavailable;
        return fail(QStringLiteral("The shared Android runtime is unavailable."));
    }
    if (available != runtimeAbi.toString()) {
        if (runtimeError) *runtimeError = StandaloneRuntimeError::Incompatible;
        return fail(QStringLiteral("The shared Android runtime is incompatible."));
    }
    paths->androidRoot = sharedRuntimeRoot;
    paths->apk = apk;
    paths->splits = QDir(QFileInfo(apk).absolutePath()).filePath(QStringLiteral("splits"));
    paths->data = data;
    paths->lock = lock;
    paths->displayName = displayName;
    paths->locale = locale;
    paths->theme = theme;
    paths->location = location;
    paths->deniedPermissions = deniedPermissions;
    paths->standaloneSnapshots = snapshotsValue.toBool(false);
    paths->fileDiagnostics = diagnosticsValue.toBool(false);
    paths->sharedQml = sharedQmlValue.toBool(false);
    paths->webView = webViewValue.toBool(false);
    paths->androidUiOnly = androidUiOnlyValue.toBool(false);
    // Older exports stored the provider selection at install time; it is not a runtime opt-out.
    paths->sharedMicrog = package != QLatin1String("com.google.android.gms");
    return true;
}
