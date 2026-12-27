#include <QCoreApplication>
#include "rpm_standalone.h"
#include "app_storage_lock.h"

#include "apk_store.h"
#include "rpm_icon.h"
#include "rpm_writer.h"
#include "runtime_settings.h"
#include "shared_runtime.h"
#include "permission_settings.h"
#include "standalone_app_mapping.h"
#include "standalone_diagnostic_registry.h"
#include "standalone_rpm_version.h"
#include "../core/include/megler.h"
#include "../core/src/apk/mg_apk.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSettings>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef F_GET_SEALS
#define F_GET_SEALS 1034
#define F_SEAL_SEAL 0x0001
#define F_SEAL_SHRINK 0x0002
#define F_SEAL_GROW 0x0004
#define F_SEAL_WRITE 0x0008
#endif

namespace {

bool inside(const QString &path, const QString &directory)
{
    return !directory.isEmpty() &&
        (path == directory || path.startsWith(directory + QLatin1Char('/')));
}

bool readApkRpmVersion(const QString &apk, const QString &package,
                       QByteArray *version, QByteArray *release, QString *error)
{
    const QByteArray path = QFile::encodeName(apk);
    char *raw = megler_apk_report(path.constData());
    if (!raw) {
        *error = QCoreApplication::translate("RpmStandalone", "Cannot inspect the APK version.");
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(QByteArray(raw), &parseError);
    megler_free(raw);
    const QJsonObject object = document.object();
    const QJsonValue code = object.value(QStringLiteral("versionCode"));
    if (parseError.error != QJsonParseError::NoError || !document.isObject() ||
        !object.value(QStringLiteral("ok")).toBool() ||
        object.value(QStringLiteral("package")).toString() != package ||
        !object.value(QStringLiteral("versionName")).isString() || !code.isDouble() ||
        code.toDouble() != double(code.toInt())) {
        *error = QCoreApplication::translate("RpmStandalone", "Cannot inspect the APK version.");
        return false;
    }
    if (!StandaloneRpmVersion::fromApk(object.value(QStringLiteral("versionName")).toString(),
                                       static_cast<quint32>(code.toInt()), version, release)) {
        *error = QCoreApplication::translate("RpmStandalone", "The APK version is too long for an RPM.");
        return false;
    }
    return true;
}

void addBytes(std::vector<RpmWriter::StreamFile> *files, const QString &path, const QByteArray &bytes)
{
    RpmWriter::StreamFile file;
    file.path = path.toUtf8().toStdString();
    file.content.assign(bytes.constData(), size_t(bytes.size()));
    files->push_back(file);
}

void hashValue(QCryptographicHash *hash, const QByteArray &value)
{
    hash->addData(QByteArray::number(value.size()));
    hash->addData(":", 1);
    hash->addData(value);
}

QByteArray fileHash(const QString &path)
{
    QFile file(path);
    if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file) || file.error() != QFile::NoError) return {};
    return hash.result();
}

bool hashTree(QCryptographicHash *hash, const QString &path, const QString &relative,
              const QString &privateData, QSet<QString> *ancestors)
{
    const QFileInfo info(path);
    const QString resolved = info.canonicalFilePath();
    if (resolved.isEmpty() || inside(resolved, privateData)) return false;
    hashValue(hash, relative.toUtf8());
    if (info.isFile()) {
        const QByteArray digest = fileHash(resolved);
        if (digest.isEmpty()) return false;
        hashValue(hash, QByteArray("file"));
        hashValue(hash, digest);
        return true;
    }
    if (!info.isDir() || !info.isReadable() || ancestors->contains(resolved)) return false;
    hashValue(hash, QByteArray("directory"));
    ancestors->insert(resolved);
    const QFileInfoList children = QDir(resolved).entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::Name);
    for (const QFileInfo &child : children)
        if (!hashTree(hash, child.filePath(), relative + QLatin1Char('/') + child.fileName(),
                      privateData, ancestors)) return false;
    ancestors->remove(resolved);
    return true;
}

QString cachePath(const QString &directory)
{
    return QDir(directory).filePath(QStringLiteral(".rpm-cache.json"));
}

}

QString RpmStandalone::appIdForPackage(const QString &package)
{
    return StandaloneDiagnosticRegistry::idForPackage(package);
}

QByteArray RpmStandalone::cacheFingerprint(const QString &package, const QString &label, const QImage &icon,
                                           const QString &storeRoot, const QString &runtimeRoot,
                                           const QString &qmlRoot, const QString &executable,
                                           const QString &webViewExecutable, bool fileDiagnostics,
                                           const QString &managerVersion)
{
    const ApkStore store(storeRoot);
    const QString apk = store.apkPath(package);
    const QString appPath = store.appPath(package);
    const QFileInfo appDir(appPath);
    const QString abi = SharedRuntime::version(runtimeRoot);
    if (apk.isEmpty() || appDir.isSymLink() || !appDir.isDir() ||
        abi != QLatin1String(STANDALONE_RUNTIME_ABI) || icon.isNull() || managerVersion.isEmpty()) return {};
    QStringList denied;
    QString error;
    if (!PermissionSettings::read(appDir.filePath(), &denied, &error)) return {};
    denied.sort();
    const QString dataPath = store.dataPath(package);
    QString privateData = QFileInfo(dataPath).canonicalFilePath();
    if (privateData.isEmpty())
        privateData = QDir(appDir.canonicalFilePath()).filePath(QStringLiteral("data"));
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (const QByteArray &value : {QByteArray("standalone-rpm-cache-v26"), managerVersion.toUtf8(),
         package.toUtf8(), label.toUtf8(),
         abi.toUtf8(), RuntimeSettings::selectedLocale().toUtf8(), RuntimeSettings::theme().toUtf8(),
         RuntimeSettings::location().toUtf8(), QJsonDocument(QJsonArray::fromStringList(denied)).toJson(QJsonDocument::Compact),
         QByteArray("microg"),
         QByteArray(fileDiagnostics ? "1" : "0"), QByteArray(RuntimeSettings::androidUiOnly() ? "android-ui" : "native-ui")})
        hashValue(&hash, value);
    QByteArray image;
    QBuffer buffer(&image);
    if (!buffer.open(QIODevice::WriteOnly) || !icon.save(&buffer, "PNG")) return {};
    hashValue(&hash, image);
    QSet<QString> ancestors;
    if (!hashTree(&hash, apk, QStringLiteral("apk"), privateData, &ancestors) ||
        !hashTree(&hash, executable, QStringLiteral("launcher"), privateData, &ancestors) ||
        !hashTree(&hash, webViewExecutable, QStringLiteral("webview-launcher"), privateData, &ancestors) ||
        !hashTree(&hash, qmlRoot, QStringLiteral("qml"), privateData, &ancestors)) return {};
    const QString splits = QDir(QFileInfo(apk).absolutePath()).filePath(QStringLiteral("splits"));
    if (QFileInfo(splits).exists() || QFileInfo(splits).isSymLink()) {
        if (!hashTree(&hash, splits, QStringLiteral("splits"), privateData, &ancestors)) return {};
    } else {
        hashValue(&hash, QByteArray("no-splits"));
    }
    return hash.result().toHex();
}

QString RpmStandalone::cachedRpm(const QString &directory, const QByteArray &fingerprint)
{
    if (fingerprint.size() != 64 || QFileInfo(directory).isSymLink() ||
        !QFileInfo(directory).isDir() || QFileInfo(cachePath(directory)).isSymLink()) return {};
    QFile metadata(cachePath(directory));
    if (!metadata.open(QIODevice::ReadOnly) || metadata.size() > 4096) return {};
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(metadata.readAll(), &error);
    if (metadata.error() != QFile::NoError || error.error != QJsonParseError::NoError || !document.isObject()) return {};
    const QJsonObject object = document.object();
    const QString id = StandaloneAppMapping::read(directory);
    const QString name = object.value(QStringLiteral("file")).toString();
    if (!StandaloneAppMapping::validRpmFilename(name, id) ||
        object.value(QStringLiteral("inputs")).toString().toLatin1() != fingerprint) return {};
    const QString path = QDir(directory).filePath(name);
    const QFileInfo rpm(path);
    if (rpm.isSymLink() || !rpm.isFile() ||
        fileHash(path).toHex() != object.value(QStringLiteral("sha256")).toString().toLatin1()) return {};
    return path;
}

bool RpmStandalone::saveCache(const QString &directory, const QString &rpm, const QByteArray &fingerprint)
{
    const QFileInfo dir(directory), file(rpm);
    if (fingerprint.size() != 64 || dir.isSymLink() || !dir.isDir() || file.isSymLink() ||
        !file.isFile() || QDir::cleanPath(file.absolutePath()) != QDir::cleanPath(dir.absoluteFilePath()) ||
        QFileInfo(cachePath(directory)).isSymLink()) return false;
    const QByteArray digest = fileHash(rpm);
    if (digest.isEmpty()) return false;
    QJsonObject object;
    object.insert(QStringLiteral("file"), file.fileName());
    object.insert(QStringLiteral("inputs"), QString::fromLatin1(fingerprint));
    object.insert(QStringLiteral("sha256"), QString::fromLatin1(digest.toHex()));
    const QByteArray bytes = QJsonDocument(object).toJson(QJsonDocument::Compact);
    QSaveFile metadata(cachePath(directory));
    return metadata.open(QIODevice::WriteOnly) && metadata.write(bytes) == bytes.size() && metadata.commit();
}

bool RpmStandalone::reuseOrGenerate(const std::function<QString()> &lookup,
                                    const std::function<bool(QString *)> &generate,
                                    QString *output, bool *cacheHit)
{
    *output = lookup();
    *cacheHit = !output->isEmpty();
    return *cacheHit || generate(output);
}

static bool createUnsignedInput(const QString &package, const QString &label, const QImage &icon,
                                const QString &storeRoot, const QString &runtimeRoot,
                                const QString &qmlRoot, const QString &executable,
                                const QString &webViewExecutable,
                                const QString &outputDirectory, QString *output, QString *error,
                                bool fileDiagnostics, const QString &snapshot,
                                const QString &splitDirectory)
{
    if (output) output->clear();
    if (error) error->clear();
    QString localError;
    QString *problem = error ? error : &localError;
    const ApkStore store(storeRoot);
    const QString apk = snapshot.isEmpty() ? store.apkPath(package) : snapshot;
    const QString appPath = store.appPath(package);
    const QString lockPath = store.lockPath(package);
    const QString appId = RpmStandalone::appIdForPackage(package);
    if (appId.isEmpty() || apk.isEmpty() || lockPath.isEmpty() || !QFileInfo(apk).isFile() ||
        !QFileInfo(executable).isFile() || outputDirectory.isEmpty() || icon.isNull()) {
        *problem = QCoreApplication::translate("RpmStandalone", "Standalone package input is missing or invalid.");
        return false;
    }
    const QString apkFile = snapshot.isEmpty() ? QFileInfo(apk).canonicalFilePath() : snapshot;
    const QString binaryFile = QFileInfo(executable).canonicalFilePath();
    const QString dataPath = store.dataPath(package);
    QString privateData = QFileInfo(dataPath).canonicalFilePath();
    if (privateData.isEmpty()) {
        const QString appDirectory = QFileInfo(QFileInfo(dataPath).absolutePath()).canonicalFilePath();
        if (!appDirectory.isEmpty()) privateData = QDir(appDirectory).filePath(QStringLiteral("data"));
    }
    if (apkFile.isEmpty() || binaryFile.isEmpty() ||
        inside(apkFile, privateData) || inside(binaryFile, privateData)) {
        *problem = QCoreApplication::translate("RpmStandalone", "Cannot package inaccessible files or private app data.");
        return false;
    }
    QLockFile lock(lockPath);
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) {
        *problem = QCoreApplication::translate("RpmStandalone", "Close the Android app before creating its RPM.");
        return false;
    }
    if (appStorageHasPendingUpdate(appPath)) {
        *problem = QCoreApplication::translate("RpmStandalone", "The app has an unfinished update.");
        return false;
    }
    QByteArray rpmVersion, rpmRelease;
    if (!readApkRpmVersion(apk, package, &rpmVersion, &rpmRelease, problem)) return false;
    QStringList deniedPermissions;
    if (!PermissionSettings::read(appPath, &deniedPermissions, problem))
        return false;
    QVariantList requestedPermissions, permissionMaxSdk;
    if (!ApkStore::permissionsFromApk(package, apk, &requestedPermissions, &permissionMaxSdk, problem,
                                      splitDirectory))
        return false;
    const QVariantList permissionGroups = PermissionSettings::requested(requestedPermissions, permissionMaxSdk,
                                                                         deniedPermissions);
    QSet<QString> allowedGroups;
    for (const QVariant &entry : permissionGroups) {
        const QVariantMap group = entry.toMap();
        if (group.value(QStringLiteral("allowed")).toBool())
            allowedGroups.insert(group.value(QStringLiteral("group")).toString());
    }
    bool cameraOwnPictures = false;
    if (allowedGroups.contains(QStringLiteral("camera")) && !allowedGroups.contains(QStringLiteral("storage"))) {
        const QByteArray apkBytes = apk.toUtf8();
        const QString splitsPath = splitDirectory.isEmpty()
            ? QFileInfo(apk).dir().filePath(QStringLiteral("splits")) : splitDirectory;
        const QFileInfo splitsInfo(splitsPath);
        if (splitsInfo.isSymLink()) {
            *problem = QCoreApplication::translate("RpmStandalone", "Could not inspect camera picture-storage permissions.");
            return false;
        }
        const QByteArray splitBytes = splitsInfo.filePath().toUtf8();
        char *raw = splitsInfo.isDir() ? megler_apk_report_splits(apkBytes.constData(), splitBytes.constData())
                                      : megler_apk_report(apkBytes.constData());
        if (!raw) {
            *problem = QCoreApplication::translate("RpmStandalone", "Could not inspect camera picture-storage permissions.");
            return false;
        }
        QJsonParseError parseError;
        const QJsonDocument report = QJsonDocument::fromJson(QByteArray(raw), &parseError);
        megler_free(raw);
        const QJsonObject cameraInfo = report.object();
        const QJsonValue targetSdk = cameraInfo.value(QStringLiteral("targetSdk"));
        if (parseError.error != QJsonParseError::NoError || !report.isObject() ||
            !cameraInfo.value(QStringLiteral("ok")).toBool() ||
            cameraInfo.value(QStringLiteral("package")).toString() != package ||
            !targetSdk.isDouble() || targetSdk.toInt(-1) < 0 ||
            targetSdk.toDouble() != targetSdk.toInt(-1)) {
            *problem = QCoreApplication::translate("RpmStandalone", "Invalid camera picture-storage metadata.");
            return false;
        }
        int effectiveSdk = targetSdk.toInt();
        if (effectiveSdk == 0) {
            const QJsonValue minSdk = cameraInfo.value(QStringLiteral("minSdk"));
            if (!minSdk.isDouble() || minSdk.toInt(-1) < 0 || minSdk.toDouble() != minSdk.toInt(-1)) {
                *problem = QCoreApplication::translate("RpmStandalone", "Invalid camera picture-storage metadata.");
                return false;
            }
            effectiveSdk = minSdk.toInt() > 0 ? minSdk.toInt() : 1;
        }
        cameraOwnPictures = effectiveSdk >= 29;
    }
    // Decided once here, not at every launch: only apps whose DEX references android.webkit.WebView get the
    // CEF-linked minimal launcher; all others keep the CEF-free runtime and never load the engine.
    int usesWebView = -1;
    {
        const QByteArray apkBytes = apkFile.toUtf8();
        const QFileInfo splitsInfo(QFileInfo(apk).dir().filePath(QStringLiteral("splits")));
        const QByteArray splitBytes = splitsInfo.isDir() && !splitsInfo.isSymLink()
            ? splitsInfo.filePath().toUtf8() : QByteArray();
        usesWebView = megler_apk_uses_webview(apkBytes.constData(), splitBytes.constData());
    }
    if (usesWebView < 0) {
        *problem = QCoreApplication::translate("RpmStandalone", "Could not inspect the app's use of WebView.");
        return false;
    }
    QString launcherFile = binaryFile;
    if (usesWebView > 0) {
        launcherFile = QFileInfo(webViewExecutable).isFile() ? QFileInfo(webViewExecutable).canonicalFilePath()
                                                             : QString();
        if (launcherFile.isEmpty() || inside(launcherFile, privateData)) {
            *problem = QCoreApplication::translate("RpmStandalone", "The WebView launcher is unavailable.");
            return false;
        }
    }
    const QString organization = QStringLiteral("ru.androidcompatibilitylayer");
    const QString dataRoot = QStringLiteral("/usr/share/") + appId;
    const QString binaryPath = QStringLiteral("/usr/bin/") + appId;
    std::vector<RpmWriter::StreamFile> files;
    RpmWriter::StreamFile binary;
    binary.path = binaryPath.toStdString();
    binary.sourcePath = launcherFile.toUtf8().toStdString();
    binary.mode = 0755;
    files.push_back(binary);
    const QString runtimeVersion = SharedRuntime::version(runtimeRoot);
    if (runtimeVersion.isEmpty()) {
        *problem = QCoreApplication::translate("RpmStandalone", "The shared Android runtime is unavailable.");
        return false;
    }
    if (runtimeVersion != QLatin1String(STANDALONE_RUNTIME_ABI)) {
        *problem = QCoreApplication::translate("RpmStandalone",
            "The manager and shared Android runtime are incompatible. Restart the manager after updating it.");
        return false;
    }
    for (const QString &name : {QStringLiteral("NativeRuntimeError.qml"),
                                QStringLiteral("StandaloneRuntimeError.qml"),
                                QStringLiteral("AuroraOrientation.js"),
                                QStringLiteral("androidcompatibilitylayer_ru.qm")}) {
        const QFileInfo source(QDir(qmlRoot).filePath(name));
        const QString resolved = source.canonicalFilePath();
        if (resolved.isEmpty() || !source.isFile() || !source.isReadable() || inside(resolved, privateData)) {
            *problem = QCoreApplication::translate("RpmStandalone",
                "Required standalone error resource is missing or inaccessible: %1").arg(name);
            return false;
        }
        RpmWriter::StreamFile file;
        file.path = (dataRoot + QStringLiteral("/qml/") + name).toUtf8().toStdString();
        file.sourcePath = resolved.toUtf8().toStdString();
        files.push_back(file);
    }
    QString title = label.trimmed();
    title.replace(QRegularExpression(QStringLiteral("[\\r\\n\\t]+")), QStringLiteral(" "));
    if (title.isEmpty()) title = package;
    title = title.left(512);
    const bool sharedMicrog = package != QLatin1String("com.google.android.gms");
    QJsonObject metadata;
    metadata.insert(QStringLiteral("appId"), appId);
    metadata.insert(QStringLiteral("sharedRuntimeAbi"), runtimeVersion);
    metadata.insert(QStringLiteral("standaloneSnapshots"), true);
    metadata.insert(QStringLiteral("fileDiagnostics"), fileDiagnostics);
    metadata.insert(QStringLiteral("sharedMicrog"), sharedMicrog);
    metadata.insert(QStringLiteral("webView"), usesWebView > 0);
    metadata.insert(QStringLiteral("package"), package);
    metadata.insert(QStringLiteral("sharedApps"), true);
    metadata.insert(QStringLiteral("sharedQml"), true);
    metadata.insert(QStringLiteral("displayName"), title);
    metadata.insert(QStringLiteral("locale"), RuntimeSettings::selectedLocale());
    metadata.insert(QStringLiteral("theme"), RuntimeSettings::theme());
    metadata.insert(QStringLiteral("androidUiOnly"), RuntimeSettings::androidUiOnly());
    metadata.insert(QStringLiteral("location"), RuntimeSettings::location());
    metadata.insert(QStringLiteral("deniedPermissions"), QJsonArray::fromStringList(deniedPermissions));
    addBytes(&files, dataRoot + QStringLiteral("/standalone.json"),
             QJsonDocument(metadata).toJson(QJsonDocument::Compact));
    const auto requests = [&](const char *name) {
        const QString permission = QStringLiteral("android.permission.") + QLatin1String(name);
        for (int i = 0; i < requestedPermissions.size(); ++i) {
            const int max = i < permissionMaxSdk.size() ? permissionMaxSdk.at(i).toInt() : 0;
            if ((max == 0 || max >= 34) && requestedPermissions.at(i).toString() == permission)
                return true;
        }
        return false;
    };
    QStringList osPermissions;
    if (requests("INTERNET")) osPermissions << QStringLiteral("Internet");
    osPermissions << QStringLiteral("Audio");
    osPermissions << QStringLiteral("ru.androidcompatibilitylayer.appmanager.log@ru.androidcompatibilitylayer.appmanager");
    osPermissions << QStringLiteral("ru.androidcompatibilitylayer.appmanager@ru.androidcompatibilitylayer.appmanager");
    if (sharedMicrog) {
        osPermissions << QStringLiteral("ru.androidcompatibilitylayer.appmanager.microg@ru.androidcompatibilitylayer.appmanager");
        osPermissions << QStringLiteral("ru.omp.am.Identify@ru.omp.am");
    }
    if (allowedGroups.contains(QStringLiteral("camera"))) osPermissions << QStringLiteral("Camera");
    if (requests("NFC")) osPermissions << QStringLiteral("NFC");
    if (allowedGroups.contains(QStringLiteral("nearby_devices")) &&
        (requests("BLUETOOTH") || requests("BLUETOOTH_ADMIN") || requests("BLUETOOTH_SCAN") ||
         requests("BLUETOOTH_CONNECT") || requests("BLUETOOTH_ADVERTISE")))
        osPermissions << QStringLiteral("Bluetooth");
    if (allowedGroups.contains(QStringLiteral("location"))) osPermissions << QStringLiteral("Location");
    // The system WebView documents DeviceInfo as a requirement; network and user files stay tied to Android grants.
    if (usesWebView > 0) osPermissions << QStringLiteral("DeviceInfo");
    if (allowedGroups.contains(QStringLiteral("microphone"))) osPermissions << QStringLiteral("Microphone");
    if (allowedGroups.contains(QStringLiteral("phone")) &&
        (requests("CALL_PHONE") || requests("ANSWER_PHONE_CALLS"))) osPermissions << QStringLiteral("Call");
    if (allowedGroups.contains(QStringLiteral("sensors")) ||
        allowedGroups.contains(QStringLiteral("activity_recognition"))) osPermissions << QStringLiteral("Sensors");
    if (allowedGroups.contains(QStringLiteral("storage"))) {
        osPermissions << QStringLiteral("UserDirs");
    } else {
        if (allowedGroups.contains(QStringLiteral("read_media_visual"))) {
            if (requests("READ_MEDIA_IMAGES") || requests("READ_MEDIA_VISUAL_USER_SELECTED"))
                osPermissions << QStringLiteral("Pictures");
            if (requests("READ_MEDIA_VIDEO") || requests("READ_MEDIA_VISUAL_USER_SELECTED"))
                osPermissions << QStringLiteral("Videos");
        }
        if (cameraOwnPictures && !osPermissions.contains(QStringLiteral("Pictures")))
            osPermissions << QStringLiteral("Pictures");
        if (allowedGroups.contains(QStringLiteral("read_media_aural"))) osPermissions << QStringLiteral("Music");
    }
    QStringList taskPermissions;
    taskPermissions << QStringLiteral("org.freedesktop.Notifications@org.freedesktop.Notifications");
    for (const QString &permission : osPermissions) {
        if (permission == QLatin1String("Internet") || permission.contains(QLatin1Char('@')))
            taskPermissions << permission;
    }
    const QString desktop = QStringLiteral(
        "[Desktop Entry]\nType=Application\nX-Nemo-Application-Type=silica-qt5\n"
        "Icon=%1\nExec=%2 --standalone\nName=%3\n\n[X-Application]\n"
        "Permissions=%4\n"
        "Intents=Start;X-ACLStartActivity\n"
        "OrganizationName=%5\nApplicationName=%6\n\n"
        "[X-Aurora-Application]\nIconMode=Crop\n\n"
        "[X-Task BackgroundDelivery]\nType=periodic\nExec=%2 --standalone-background\n"
        "Permissions=%7\n\n"
        "[X-Task BackgroundAlarm]\nType=worker\nExec=%2 --standalone-background\n"
        "Permissions=%7\n")
        .arg(appId, binaryPath, title, osPermissions.join(QLatin1Char(';')),
             organization, appId.mid(organization.size() + 1), taskPermissions.join(QLatin1Char(';')));
    addBytes(&files, QStringLiteral("/usr/share/applications/") + appId + QStringLiteral(".desktop"),
             desktop.toUtf8());
    const QString installedMarker = QStringLiteral("/usr/share/common/") + organization + QLatin1Char('/') +
        appId.mid(organization.size() + 1) + QStringLiteral("/installed");
    addBytes(&files, installedMarker,
             package.toLatin1() + '\n' + rpmVersion + '\n' + rpmRelease + '\n');
    const int sizes[] = {86, 108, 128, 172};
    for (int size : sizes) {
        const QByteArray png = RpmIcon::png(icon, size);
        if (png.isEmpty()) {
            *problem = QCoreApplication::translate("RpmStandalone", "Cannot create the application icon.");
            return false;
        }
        addBytes(&files, QStringLiteral("/usr/share/icons/hicolor/%1x%1/apps/").arg(size)
                 + appId + QStringLiteral(".png"), png);
    }
    if (!QDir().mkpath(outputDirectory)) {
        *problem = QCoreApplication::translate("RpmStandalone", "Cannot create the RPM output directory.");
        return false;
    }
    RpmWriter::Package rpm;
    rpm.name = appId.toStdString();
    rpm.version = rpmVersion.toStdString();
    rpm.release = rpmRelease.toStdString();
    rpm.summary = "Standalone Android application";
    rpm.description = "Android application using the manager's shared compatibility runtime.";
    rpm.license = "GPL-3.0-only AND LicenseRef-AndroidApp";
    rpm.buildTime = uint32_t(QDateTime::currentMSecsSinceEpoch() / 1000);
#if defined(Q_PROCESSOR_ARM_64)
    rpm.arch = "aarch64";
#elif defined(__arm__) && defined(__ARM_PCS_VFP)
    rpm.arch = "armv7hl";
#elif defined(Q_PROCESSOR_X86_64)
    rpm.arch = "x86_64";
#else
    *problem = QCoreApplication::translate("RpmStandalone", "Unsupported executable architecture.");
    return false;
#endif
    const char *libraries[] = {
        "libEGL.so.1", "libGLESv2.so.2", "libQt5Core.so.5",
        "libQt5DBus.so.5", "libQt5Gui.so.5", "libQt5Multimedia.so.5",
        "libQt5Network.so.5", "libQt5Positioning.so.5", "libQt5Qml.so.5", "libQt5Quick.so.5",
        "libQt5Sensors.so.5", "libauroraapp.so.2", "libc.so.6",
        "libgcc_s.so.1", "libm.so.6", "libruntime-manager-qt5.so.1",
        "libstdc++.so.6", "nemo-qml-plugin-notifications-qt5", "qt5-plugin-imageformat-jpeg"
    };
    for (const char *name : libraries) {
        RpmWriter::Package::Requirement requirement;
        requirement.name = name;
        if (sizeof(void *) == 8 && requirement.name.find(".so.") != std::string::npos)
            requirement.name += "()(64bit)";
        rpm.requires.push_back(requirement);
    }
    RpmWriter::Package::Requirement silica;
    silica.name = "sailfishsilica-qt5";
    silica.version = "0.10.9";
    silica.flags = 12; // RPMSENSE_GREATER | RPMSENSE_EQUAL
    rpm.requires.push_back(silica);
    if (usesWebView > 0) {
        RpmWriter::Package::Requirement webView;
        webView.name = "ru.auroraos.webview";
        rpm.requires.push_back(webView);
    }
    const QString path = QDir(outputDirectory).filePath(appId + QLatin1Char('-') +
                                                       QString::fromLatin1(rpmVersion) + QLatin1Char('-') +
                                                       QString::fromLatin1(rpmRelease) + QLatin1Char('.')
                                                       + QString::fromStdString(rpm.arch) + QStringLiteral(".rpm"));
    std::string writerError;
    if (!RpmWriter::writeStreaming(rpm, files, path.toUtf8().toStdString(), &writerError)) {
        *problem = QString::fromStdString(writerError);
        return false;
    }
    if (output) *output = path;
    return true;
}

bool RpmStandalone::createUnsigned(const QString &package, const QString &label, const QImage &icon,
                                   const QString &storeRoot, const QString &runtimeRoot,
                                   const QString &qmlRoot, const QString &executable,
                                   const QString &webViewExecutable, const QString &outputDirectory,
                                   QString *output, QString *error, bool fileDiagnostics)
{
    return createUnsignedInput(package, label, icon, storeRoot, runtimeRoot, qmlRoot, executable,
                               webViewExecutable, outputDirectory, output, error, fileDiagnostics,
                               QString(), QString());
}

bool RpmStandalone::createUnsignedFromSnapshot(const QString &package, const QString &label, const QImage &icon,
                                               const QString &storeRoot, const QString &runtimeRoot,
                                               const QString &qmlRoot, const QString &executable,
                                               const QString &webViewExecutable, const QString &snapshot,
                                               const QString &outputDirectory,
                                               QString *output, QString *error,
                                               bool fileDiagnostics, const QString &splitDirectory)
{
    if (output) output->clear();
    if (error) error->clear();
    static const QRegularExpression snapshotPath(QStringLiteral("\\A/proc/self/fd/[0-9]+\\z"));
    const int fd = snapshotPath.match(snapshot).hasMatch()
        ? open(QFile::encodeName(snapshot).constData(), O_RDONLY | O_CLOEXEC) : -1;
    struct stat info;
    const int seals = fd >= 0 ? fcntl(fd, F_GET_SEALS) : -1;
    const int required = F_SEAL_SEAL | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE;
    if (fd < 0 || fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) ||
        seals < 0 || (seals & required) != required) {
        if (fd >= 0) close(fd);
        if (error) *error = QCoreApplication::translate("RpmStandalone", "The APK snapshot is not sealed.");
        return false;
    }
    const QString heldSnapshot = QStringLiteral("/proc/self/fd/") + QString::number(fd);
    mg_apk_info infoApk;
    const QByteArray apkPath = QFile::encodeName(heldSnapshot);
    bool validSet = mg_apk_read_info(apkPath.constData(), &infoApk) &&
        QString::fromUtf8(infoApk.package) == package;
    if (validSet && splitDirectory.isEmpty()) {
        validSet = infoApk.runnable && !infoApk.split[0] && !infoApk.config_for_split[0] &&
            !infoApk.feature_split && !infoApk.uses_split_declared &&
            !infoApk.split_required && !infoApk.required_split_types[0];
    } else if (validSet) {
        char **splits = nullptr;
        const QByteArray splitPath = QFile::encodeName(splitDirectory);
        const int splitCount = ApkStore::validSplitDirectory(splitDirectory, nullptr)
            ? mg_apk_list_splits(splitPath.constData(), &splits) : -1;
        mg_apk_info appInfo;
        validSet = splitCount >= 0 && mg_apk_read_app(
            apkPath.constData(), const_cast<const char *const *>(splits), splitCount, nullptr, &appInfo) &&
            appInfo.runnable && QString::fromUtf8(appInfo.package) == package &&
            appInfo.nsplits == splitCount;
        for (int i = 0; validSet && i < splitCount; ++i) {
            mg_apk_info splitInfo;
            validSet = mg_apk_read_info(splits[i], &splitInfo) &&
                QString::fromUtf8(splitInfo.package) == package && splitInfo.split[0] &&
                splitInfo.version_code == infoApk.version_code;
        }
        if (splits) mg_apk_free_list(splits, qMax(0, splitCount));
    }
    if (!validSet) {
        close(fd);
        if (error) *error = QCoreApplication::translate(
            "RpmStandalone", "The APK snapshot and split set are incomplete or do not belong to this app.");
        return false;
    }
    const bool result = createUnsignedInput(package, label, icon, storeRoot, runtimeRoot, qmlRoot, executable,
                                            webViewExecutable, outputDirectory, output, error,
                                            fileDiagnostics, heldSnapshot, splitDirectory);
    close(fd);
    return result;
}
