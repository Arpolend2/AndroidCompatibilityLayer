#include "../rpm_standalone.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QLockFile>
#include <QSettings>

#include "../apk_store.h"
#include "../install_request_snapshot.h"
#include "../permission_settings.h"
#include "../standalone_app_mapping.h"
#include "../../core/src/apk/mg_apk.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

static QByteArray apkReport = R"({"ok":true,"package":"org.example.app","versionName":"1.0.0","versionCode":1,"targetSdk":28,"permissions":["android.permission.INTERNET","android.permission.CAMERA","android.permission.ACCESS_FINE_LOCATION","android.permission.BLUETOOTH_CONNECT","android.permission.NFC"],"permissionMaxSdk":[0,0,0,0,0]})";
static int splitReportCalls;
static QByteArray lastReportPath;
static bool snapshotNeedsSplit;
extern "C" bool mg_apk_read_info(const char *path, mg_apk_info *info) {
    std::memset(info, 0, sizeof(*info));
    std::strcpy(info->package, "org.example.app");
    info->version_code = 1;
    info->runnable = true;
    info->split_required = snapshotNeedsSplit;
    QFile input(QString::fromLocal8Bit(path));
    if (input.open(QIODevice::ReadOnly) && input.readAll() == "split content")
        std::strcpy(info->split, "config.test");
    return true;
}
extern "C" int mg_apk_list_splits(const char *directory, char ***paths) {
    const QFileInfo info(QString::fromLocal8Bit(directory));
    if (!info.isDir() || info.isSymLink() || !paths) return -1;
    const QFileInfoList entries = QDir(info.filePath()).entryInfoList(
        QStringList() << QStringLiteral("*.apk"), QDir::Files | QDir::NoSymLinks, QDir::Name);
    *paths = entries.isEmpty() ? nullptr : static_cast<char **>(
        std::calloc(size_t(entries.size()), sizeof(char *)));
    if (!entries.isEmpty() && !*paths) return -1;
    for (int i = 0; i < entries.size(); ++i) {
        const QByteArray path = QFile::encodeName(entries.at(i).filePath());
        (*paths)[i] = static_cast<char *>(std::malloc(size_t(path.size()) + 1));
        if (!(*paths)[i]) {
            for (int j = 0; j < i; ++j) std::free((*paths)[j]);
            std::free(*paths);
            *paths = nullptr;
            return -1;
        }
        std::memcpy((*paths)[i], path.constData(), size_t(path.size()) + 1);
    }
    return entries.size();
}
extern "C" void mg_apk_free_list(char **paths, int count) {
    for (int i = 0; i < count; ++i) std::free(paths[i]);
    std::free(paths);
}
extern "C" bool mg_apk_read_app(const char *path, const char *const *, int splitCount,
                                 const char *, mg_apk_info *info) {
    if (!mg_apk_read_info(path, info)) return false;
    info->nsplits = splitCount;
    return true;
}
extern "C" char *megler_apk_report(const char *path) {
    lastReportPath = path;
    QByteArray report = apkReport;
    if (!report.contains("\"versionName\""))
        report.replace("\"package\":\"org.example.app\"",
                       "\"package\":\"org.example.app\",\"versionName\":\"1.0.0\",\"versionCode\":1");
    char *result = static_cast<char *>(std::malloc(size_t(report.size()) + 1));
    if (result) std::memcpy(result, report.constData(), size_t(report.size()) + 1);
    return result;
}
extern "C" char *megler_apk_report_splits(const char *path, const char *) {
    ++splitReportCalls;
    char *result = megler_apk_report(path);
    return result;
}
extern "C" bool megler_apk_icon(const char *, uint8_t **, size_t *) { return false; }
extern "C" bool megler_apk_icon_splits(const char *, const char *, uint8_t **, size_t *) { return false; }
extern "C" void megler_free(void *ptr) { std::free(ptr); }
static int apkUsesWebView;
static QByteArray webViewScanSplits;
extern "C" int megler_apk_uses_webview(const char *, const char *splits) {
    webViewScanSplits = splits ? QByteArray(splits) : QByteArray();
    return apkUsesWebView;
}

static bool write(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QString expectedId = QStringLiteral("ru.androidcompatibilitylayer.Androidc208d0f96092618e46ecb9cd");
    if (RpmStandalone::appIdForPackage(QStringLiteral("org.example.app")) != expectedId ||
        RpmStandalone::appIdForPackage(QStringLiteral("org.example.App")) == expectedId ||
        RpmStandalone::appIdForPackage(QStringLiteral("org.example_app")) == expectedId ||
        !RpmStandalone::appIdForPackage(QStringLiteral("../bad")).isEmpty() ||
        !RpmStandalone::appIdForPackage(QString(256, QLatin1Char('a')) + QStringLiteral(".b")).isEmpty()) return 1;
    const bool fingerprintOnly = argc == 3 && QByteArray(argv[2]) == "--fingerprint-only";
    if (argc != 2 && !fingerprintOnly) return 2;
    const QDir root(QString::fromLocal8Bit(argv[1]));
    QCoreApplication::setOrganizationName(QStringLiteral("AndroidCompatibilityLayerTest"));
    QCoreApplication::setApplicationName(QStringLiteral("StandaloneRpm"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.path());
    QSettings settings;
    settings.setValue(QStringLiteral("runtime/locale"), QStringLiteral("de-DE"));
    settings.setValue(QStringLiteral("runtime/theme"), QStringLiteral("dark"));
    settings.sync();
    if (settings.status() != QSettings::NoError) return 1;
    const QString store = root.filePath(QStringLiteral("store"));
    const QString runtime = root.filePath(QStringLiteral("runtime"));
    const QString qml = root.filePath(QStringLiteral("qml"));
    const QString appDir = QDir(store).filePath(QStringLiteral("org.example.app"));
    const QString activeDir = QDir(appDir).filePath(QStringLiteral("active"));
    for (const QString &path : {activeDir + QStringLiteral("/splits"), appDir + QStringLiteral("/data"), runtime, qml})
        if (!QDir().mkpath(path)) return 1;
    if (!write(root.filePath(QStringLiteral("source.apk")), "apk content") ||
        !QFile::link(root.filePath(QStringLiteral("source.apk")), activeDir + QStringLiteral("/base.apk")) ||
        !write(activeDir + QStringLiteral("/splits/config.apk"), "split content") ||
        !write(appDir + QStringLiteral("/data/secret"), "private data must stay private") ||
        !write(runtime + QStringLiteral("/runtime.dex"), "runtime content") ||
        !write(runtime + QStringLiteral("/.standalone-abi"), QByteArray(STANDALONE_RUNTIME_ABI) + "\n") ||
        !write(qml + QStringLiteral("/androidcompatibilitylayer_ru.qm"), "translation catalog content") ||
        !write(qml + QStringLiteral("/NativeRuntimeError.qml"), "native error screen") ||
        !write(qml + QStringLiteral("/StandaloneRuntimeError.qml"), "standalone error screen") ||
        !write(qml + QStringLiteral("/AuroraOrientation.js"), "error screen orientation") ||
        !write(root.filePath(QStringLiteral("qml-source.qml")), "linked qml content") ||
        !write(root.filePath(QStringLiteral("binary-source")), "binary content") ||
        !write(root.filePath(QStringLiteral("webview-binary")), "cef launcher content") ||
        !QFile::link(root.filePath(QStringLiteral("binary-source")), root.filePath(QStringLiteral("binary")))) return 1;
    if (!QDir().mkpath(runtime + QStringLiteral("/etc")) ||
        !write(root.filePath(QStringLiteral("font-source.xml")), "linked runtime font data") ||
        !QFile::link(root.filePath(QStringLiteral("font-source.xml")),
                     runtime + QStringLiteral("/etc/fonts.xml")) ||
        !QFile::link(root.filePath(QStringLiteral("qml-source.qml")),
                     qml + QStringLiteral("/AndroidFilePicker.qml")) ||
        !QFile::link(root.filePath(QStringLiteral("font-source.xml")),
                     activeDir + QStringLiteral("/splits/linked.apk")) ||
        !QFile::link(runtime + QStringLiteral("/etc"), runtime + QStringLiteral("/linked-dir")) ||
        !QFile::link(runtime + QStringLiteral("/etc"), qml + QStringLiteral("/linked-dir")) ||
        !QFile::link(runtime, root.filePath(QStringLiteral("runtime-link"))) ||
        !QFile::link(qml, root.filePath(QStringLiteral("qml-link")))) return 1;
    QImage icon(120, 60, QImage::Format_ARGB32);
    icon.fill(Qt::red);
    QString output, error;
    QStringList denied;
    if (!PermissionSettings::read(appDir, &denied, &error) || !denied.isEmpty() ||
        !PermissionSettings::save(appDir, QStringList() << QStringLiteral("camera") << QStringLiteral("location"), &error) ||
        !PermissionSettings::read(appDir, &denied, &error) ||
        denied != (QStringList() << QStringLiteral("camera") << QStringLiteral("location"))) return 1;
    QVariantList requested = PermissionSettings::requested(
        QVariantList() << QStringLiteral("android.permission.CAMERA")
                       << QStringLiteral("android.permission.ACCESS_FINE_LOCATION")
                       << QStringLiteral("android.permission.READ_CONTACTS"),
        QVariantList() << 0 << 0 << 32, denied);
    if (requested.size() != 2 || requested.at(0).toMap().value(QStringLiteral("allowed")).toBool() ||
        requested.at(1).toMap().value(QStringLiteral("allowed")).toBool()) return 1;
    const QString out = root.filePath(QStringLiteral("out"));
    const QString binary = root.filePath(QStringLiteral("binary"));
    const QString webViewBinary = root.filePath(QStringLiteral("webview-binary"));
    const QString runtimeLink = root.filePath(QStringLiteral("runtime-link"));
    const QString qmlLink = root.filePath(QStringLiteral("qml-link"));
    if (fingerprintOnly) {
        const auto fingerprint = [&]() {
            return RpmStandalone::cacheFingerprint(QStringLiteral("org.example.app"), QStringLiteral("Example"),
                icon, store, runtimeLink, qmlLink, binary, webViewBinary, false, QStringLiteral("1.2.3-1"));
        };
        const QByteArray local = fingerprint();
        settings.setValue(QStringLiteral("googleServices/provider"), QStringLiteral("microg"));
        settings.sync();
        const QByteArray shared = fingerprint();
        settings.setValue(QStringLiteral("googleServices/provider"), QStringLiteral("none"));
        settings.sync();
        if (local.isEmpty() || shared.isEmpty() || local != shared || fingerprint() != local) return 1;
        return write(root.filePath(QStringLiteral("fingerprint.txt")), local + '\n') ? 0 : 1;
    }
    const QString linkedSplit = activeDir + QStringLiteral("/splits/linked.apk");
    if (!QFile::remove(linkedSplit)) return 1;
    if (!RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error) || output.isEmpty()) return 1;
    if (!QFileInfo(output).fileName().startsWith(expectedId + QLatin1Char('-'))) return 1;
    const QString defaultOutput = output;
    const QByteArray defaultReport = apkReport;
    InstallRequestSnapshot snapshot;
    std::string snapshotError;
    if (!snapshot.capture(root.path().toStdString(),
                          root.filePath(QStringLiteral("source.apk")).toStdString(),
                          "update.apk", 1024, &snapshotError)) return 1;
    apkReport = R"({"ok":true,"package":"org.example.app","versionName":"7.2","versionCode":37,"permissions":["android.permission.NFC"],"permissionMaxSdk":[0]})";
    if (!RpmStandalone::createUnsignedFromSnapshot(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, QString::fromStdString(snapshot.path()),
            out, &output, &error) ||
        !QFileInfo(output).fileName().startsWith(expectedId + QStringLiteral("-7.2-37.")) ||
        !lastReportPath.startsWith("/proc/self/fd/")) return 1;
    QFile snapshotRpm(output), activeApk(activeDir + QStringLiteral("/base.apk"));
    if (!snapshotRpm.open(QIODevice::ReadOnly)) return 1;
    const QByteArray snapshotRpmBytes = snapshotRpm.readAll();
    if (!snapshotRpmBytes.contains("org.example.app\n7.2\n37\n") ||
        !snapshotRpmBytes.contains(";NFC\n") ||
        !activeApk.open(QIODevice::ReadOnly) || activeApk.readAll() != "apk content") return 1;
    const QByteArray singleSnapshotReport = apkReport;
    apkReport.replace("\"versionName\":\"7.2\",\"versionCode\":37",
                      "\"versionName\":\"8.2\",\"versionCode\":38");
    const QString splitDirectory = root.filePath(QStringLiteral("snapshot-splits"));
    if (!QDir().mkpath(splitDirectory) ||
        !write(QDir(splitDirectory).filePath(QStringLiteral("feature.apk")), "split content") ||
        !RpmStandalone::createUnsignedFromSnapshot(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, QString::fromStdString(snapshot.path()),
            out, &output, &error, false, splitDirectory) ||
        !QFileInfo(output).fileName().startsWith(expectedId + QStringLiteral("-8.2-38."))) return 1;
    QFile splitRpm(output);
    if (!splitRpm.open(QIODevice::ReadOnly) ||
        !splitRpm.readAll().contains("org.example.app\n8.2\n38\n") || splitReportCalls == 0) return 1;
    apkReport = singleSnapshotReport;
    QFile unsealed(root.filePath(QStringLiteral("source.apk")));
    if (!unsealed.open(QIODevice::ReadOnly)) return 1;
    if (RpmStandalone::createUnsignedFromSnapshot(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary,
            QStringLiteral("/proc/self/fd/") + QString::number(unsealed.handle()), out, &output, &error) ||
        error.isEmpty()) return 1;
    unsealed.close();
    snapshotNeedsSplit = true;
    if (RpmStandalone::createUnsignedFromSnapshot(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, QString::fromStdString(snapshot.path()),
            out, &output, &error) || error.isEmpty()) return 1;
    snapshotNeedsSplit = false;
    snapshot.clear();
    apkReport = defaultReport;
    apkReport.replace("\"versionName\":\"1.0.0\",\"versionCode\":1",
                      "\"versionName\":\" v2/3 beta \",\"versionCode\":19");
    if (!RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error) ||
        !QFileInfo(output).fileName().startsWith(expectedId + QStringLiteral("-v2.3.beta-19."))) return 1;
    QFile versionedRpm(output);
    if (!versionedRpm.open(QIODevice::ReadOnly) ||
        !versionedRpm.readAll().contains("org.example.app\nv2.3.beta\n19\n")) return 1;
    apkReport = defaultReport;
    apkReport.replace("\"versionName\":\"1.0.0\",\"versionCode\":1",
                      "\"versionName\":\"/\",\"versionCode\":23");
    if (!RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error) ||
        !QFileInfo(output).fileName().startsWith(expectedId + QStringLiteral("-23-23."))) return 1;
    apkReport = defaultReport;
    apkReport.replace("\"versionCode\":1", "\"versionCode\":1.5");
    if (RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error) || error.isEmpty()) return 1;
    apkReport = defaultReport;
    output = defaultOutput;
    if (!QFile::link(root.filePath(QStringLiteral("font-source.xml")), linkedSplit)) return 1;
    const QString cacheDir = appDir + QStringLiteral("/standalone-rpm");
    if (!QDir().mkpath(cacheDir)) return 1;
    const QString cached = QDir(cacheDir).filePath(QFileInfo(output).fileName());
    if (!QFile::copy(output, cached) || !StandaloneAppMapping::save(cacheDir, cached)) return 1;
    const auto fingerprintForVersion = [&](const QString &version) {
        return RpmStandalone::cacheFingerprint(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
                                                store, runtimeLink, qmlLink, binary, webViewBinary, false, version);
    };
    const auto fingerprint = [&]() { return fingerprintForVersion(QStringLiteral("1.2.3-1")); };
    const QByteArray original = fingerprint();
    if (original.isEmpty() || !RpmStandalone::cachedRpm(cacheDir, original).isEmpty() ||
        !RpmStandalone::saveCache(cacheDir, cached, original) ||
        RpmStandalone::cachedRpm(cacheDir, fingerprint()) != cached) return 1;
    const QString armCached = QDir(cacheDir).filePath(StandaloneAppMapping::read(cacheDir) +
                                                       QStringLiteral("-1.0.0-1.armv7hl.rpm"));
    if ((armCached != cached && !QFile::copy(output, armCached)) ||
        !RpmStandalone::saveCache(cacheDir, armCached, original) ||
        RpmStandalone::cachedRpm(cacheDir, original) != armCached ||
        !RpmStandalone::saveCache(cacheDir, cached, original)) return 1;
    int generated = 0;
    QString resolved;
    bool hit = false;
    const auto generate = [&](QString *path) {
        ++generated;
        *path = QStringLiteral("generated.rpm");
        return true;
    };
    const auto resolve = [&]() {
        return RpmStandalone::reuseOrGenerate([&]() { return RpmStandalone::cachedRpm(cacheDir, fingerprint()); },
                                               generate, &resolved, &hit);
    };
    if (!resolve() || !hit || generated != 0 || resolved != cached) return 1;
    const QByteArray oldVersion = fingerprintForVersion(QStringLiteral("1.2.2-1"));
    const QByteArray oldRelease = fingerprintForVersion(QStringLiteral("1.2.3-0"));
    const QByteArray newerVersion = fingerprintForVersion(QStringLiteral("1.2.4-1"));
    if (oldVersion.isEmpty() || oldVersion == original || oldRelease.isEmpty() || oldRelease == original ||
        newerVersion.isEmpty() || newerVersion == original ||
        !fingerprintForVersion(QString()).isEmpty() ||
        !RpmStandalone::saveCache(cacheDir, cached, oldVersion) ||
        !resolve() || hit || generated != 1 || resolved != QLatin1String("generated.rpm") ||
        !RpmStandalone::saveCache(cacheDir, cached, oldRelease) ||
        !resolve() || hit || generated != 2 ||
        !RpmStandalone::saveCache(cacheDir, cached, newerVersion) ||
        !resolve() || hit || generated != 3 ||
        !RpmStandalone::saveCache(cacheDir, cached, QByteArray(64, 'a')) ||
        !resolve() || hit || generated != 4 ||
        !RpmStandalone::saveCache(cacheDir, cached, original) ||
        !resolve() || !hit || generated != 4 || resolved != cached) return 1;
    if (!PermissionSettings::save(appDir, QStringList() << QStringLiteral("location") << QStringLiteral("camera"), &error) ||
        fingerprint() != original ||
        !PermissionSettings::save(appDir, QStringList() << QStringLiteral("camera"), &error) ||
        !RpmStandalone::cachedRpm(cacheDir, fingerprint()).isEmpty() ||
        !PermissionSettings::save(appDir, QStringList() << QStringLiteral("camera") << QStringLiteral("location")
                                                         << QStringLiteral("microphone"), &error) ||
        !RpmStandalone::cachedRpm(cacheDir, fingerprint()).isEmpty() ||
        !PermissionSettings::save(appDir, QStringList() << QStringLiteral("camera") << QStringLiteral("location"), &error))
        return 1;
    if (!PermissionSettings::save(appDir, QStringList() << QStringLiteral("camera"), &error)) return 1;
    const QByteArray narrower = fingerprint();
    if (!RpmStandalone::saveCache(cacheDir, cached, narrower) ||
        !PermissionSettings::save(appDir, QStringList() << QStringLiteral("camera") << QStringLiteral("location"), &error) ||
        !RpmStandalone::cachedRpm(cacheDir, fingerprint()).isEmpty() ||
        !RpmStandalone::saveCache(cacheDir, cached, original)) return 1;
    if (!write(root.filePath(QStringLiteral("source.apk")), "apk contenT") ||
        RpmStandalone::cachedRpm(cacheDir, fingerprint()) == cached ||
        !resolve() || hit || generated != 5 || resolved != QLatin1String("generated.rpm") ||
        !write(root.filePath(QStringLiteral("source.apk")), "apk content") ||
        !write(root.filePath(QStringLiteral("binary-source")), "binary contenT") ||
        RpmStandalone::cachedRpm(cacheDir, fingerprint()) == cached ||
        !write(root.filePath(QStringLiteral("binary-source")), "binary content") ||
        !write(webViewBinary, "cef launcher contenT") ||
        RpmStandalone::cachedRpm(cacheDir, fingerprint()) == cached ||
        !write(webViewBinary, "cef launcher content") ||
        RpmStandalone::cachedRpm(cacheDir, fingerprint()) != cached ||
        !write(activeDir + QStringLiteral("/splits/config.apk"), "split contenT") ||
        RpmStandalone::cachedRpm(cacheDir, fingerprint()) == cached ||
        !write(activeDir + QStringLiteral("/splits/config.apk"), "split content") ||
        !write(root.filePath(QStringLiteral("qml-source.qml")), "changed qml content") ||
        !RpmStandalone::cachedRpm(cacheDir, fingerprint()).isEmpty() ||
        !write(root.filePath(QStringLiteral("qml-source.qml")), "linked qml content") ||
        !write(runtime + QStringLiteral("/.standalone-abi"), "999999\n") ||
        !fingerprint().isEmpty() ||
        !write(runtime + QStringLiteral("/.standalone-abi"), QByteArray(STANDALONE_RUNTIME_ABI) + "\n") ||
        RpmStandalone::cachedRpm(cacheDir, fingerprint()) != cached ||
        !write(cached, "corrupt") || !RpmStandalone::cachedRpm(cacheDir, fingerprint()).isEmpty()) return 1;
    if (!QFile::remove(linkedSplit)) return 1;
    QFile rpm(output);
    if (!rpm.open(QIODevice::ReadOnly)) return 1;
    const QByteArray contents = rpm.readAll();
    if (contents.contains("private data must stay private") ||
        !contents.contains(QByteArray("\"appId\":\"") + expectedId.toLatin1() + '"') ||
        !contents.contains(QByteArray("/usr/bin/") + expectedId.toLatin1()) ||
        !contents.contains(QByteArray("/usr/share/") + expectedId.toLatin1() + "/standalone.json") ||
        !contents.contains(QByteArray("/usr/share/applications/") + expectedId.toLatin1() + ".desktop") ||
        !contents.contains(QByteArray("/usr/share/common/ru.androidcompatibilitylayer/") +
                           expectedId.mid(29).toLatin1() + "/installed") ||
        contents.contains(QByteArray("/usr/share/common/ru.androidcompatibilitylayer/") +
                          expectedId.mid(29).toLatin1() + "/installed-version") ||
        !contents.contains("org.example.app\n1.0.0\n1\n") ||
        !contents.contains("org.example.app\n") ||
        !contents.contains(QByteArray("ApplicationName=") + expectedId.mid(29).toLatin1() + '\n') ||
        contents.contains("runtime content") ||
        contents.contains("/android-runtime/") ||
        contents.contains("ru.androidcompatibilitylayer.runtime-abi") ||
        !contents.contains(QByteArray("\"sharedRuntimeAbi\":\"") + STANDALONE_RUNTIME_ABI + "\"") ||
        !contents.contains("translation catalog content") ||
        !contents.contains("\"standaloneSnapshots\":true") ||
        !contents.contains("\"sharedApps\":true") ||
        !contents.contains("\"sharedQml\":true") ||
        !contents.contains("native error screen") || !contents.contains("standalone error screen") ||
        !contents.contains("error screen orientation") || contents.contains("linked qml content") ||
        contents.contains("apk content") || contents.contains("split content") ||
        !contents.contains("\"fileDiagnostics\":false") ||
        !contents.contains("\"webView\":false") || !webViewScanSplits.endsWith("/splits") ||
        !contents.contains("binary content") || contents.contains("cef launcher content") ||
        contents.contains("ru.auroraos.webview") || contents.contains("DeviceInfo") ||
        !contents.contains("[X-Aurora-Application]\nIconMode=Crop\n") ||
        contents.contains("Permissions=Audio;ru.androidcompatibilitylayer.appmanager.log@ru.androidcompatibilitylayer.appmanager;ru.androidcompatibilitylayer.appmanager@ru.androidcompatibilitylayer.appmanager;ru.androidcompatibilitylayer.appmanager.microg@ru.androidcompatibilitylayer.appmanager;ru.omp.am.Identify@ru.omp.am;Documents\n") ||
        !contents.contains("OrganizationName=ru.androidcompatibilitylayer\nApplicationName=Android") ||
        !contents.contains("\"deniedPermissions\":[\"camera\",\"location\"]") ||
        !contents.contains("Permissions=Internet;Audio;ru.androidcompatibilitylayer.appmanager.log@ru.androidcompatibilitylayer.appmanager;ru.androidcompatibilitylayer.appmanager@ru.androidcompatibilitylayer.appmanager;ru.androidcompatibilitylayer.appmanager.microg@ru.androidcompatibilitylayer.appmanager;ru.omp.am.Identify@ru.omp.am;NFC;Bluetooth\n")) return 1;
    if (!contents.contains("Intents=Start;X-ACLStartActivity\n") ||
        !contents.contains("[X-Task BackgroundDelivery]\nType=periodic\nExec=") ||
        !contents.contains("[X-Task BackgroundAlarm]\nType=worker\nExec=") ||
        !contents.contains("--standalone-background\nPermissions=org.freedesktop.Notifications@org.freedesktop.Notifications;Internet;ru.androidcompatibilitylayer.appmanager.log@ru.androidcompatibilitylayer.appmanager;ru.androidcompatibilitylayer.appmanager@ru.androidcompatibilitylayer.appmanager;ru.androidcompatibilitylayer.appmanager.microg@ru.androidcompatibilitylayer.appmanager;ru.omp.am.Identify@ru.omp.am\n")) return 1;
    const QString first = output;
    apkReport = R"({"ok":true,"package":"org.example.app","targetSdk":34,"permissions":["android.permission.CAMERA","android.permission.ACCESS_FINE_LOCATION","android.permission.RECORD_AUDIO","android.permission.BODY_SENSORS","android.permission.READ_MEDIA_IMAGES","android.permission.READ_MEDIA_AUDIO","android.permission.CALL_PHONE","android.permission.INTERNET"],"permissionMaxSdk":[0,0,0,0,0,0,0,28]})";
    if (!PermissionSettings::save(appDir, QStringList(), &error) ||
        !RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error)) return 1;
    QFile selectedRpm(output);
    if (!selectedRpm.open(QIODevice::ReadOnly)) return 1;
    const QByteArray selectedContents = selectedRpm.readAll();
    if (!selectedContents.contains("Permissions=Audio;ru.androidcompatibilitylayer.appmanager.log@ru.androidcompatibilitylayer.appmanager;ru.androidcompatibilitylayer.appmanager@ru.androidcompatibilitylayer.appmanager;ru.androidcompatibilitylayer.appmanager.microg@ru.androidcompatibilitylayer.appmanager;ru.omp.am.Identify@ru.omp.am;Camera;Location;Microphone;Call;Sensors;Pictures;Music\n") ||
        selectedContents.contains(";NFC") ||
        !selectedContents.contains("--standalone-background\nPermissions=org.freedesktop.Notifications@org.freedesktop.Notifications;ru.androidcompatibilitylayer.appmanager.log@ru.androidcompatibilitylayer.appmanager;ru.androidcompatibilitylayer.appmanager@ru.androidcompatibilitylayer.appmanager;ru.androidcompatibilitylayer.appmanager.microg@ru.androidcompatibilitylayer.appmanager;ru.omp.am.Identify@ru.omp.am\n")) return 1;
    apkReport = R"({"ok":true,"package":"org.example.app","targetSdk":34,"permissions":["android.permission.CAMERA"],"permissionMaxSdk":[0]})";
    if (!RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error)) return 1;
    QFile cameraRpm(output);
    if (!cameraRpm.open(QIODevice::ReadOnly) ||
        !cameraRpm.readAll().contains(";Camera;Pictures\n")) return 1;
    const QString singleStore = root.filePath(QStringLiteral("single-store"));
    const QString singleApp = QDir(singleStore).filePath(QStringLiteral("org.example.app"));
    const int previousSplitReportCalls = splitReportCalls;
    if (!QDir().mkpath(singleApp + QStringLiteral("/active")) ||
        !write(singleApp + QStringLiteral("/active/base.apk"), "single-camera-fixture") ||
        !RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            singleStore, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error) ||
        splitReportCalls != previousSplitReportCalls) return 1;
    if (!PermissionSettings::save(appDir, QStringList() << QStringLiteral("camera"), &error) ||
        !RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error)) return 1;
    QFile deniedCameraRpm(output);
    if (!deniedCameraRpm.open(QIODevice::ReadOnly) ||
        deniedCameraRpm.readAll().contains(";Pictures\n")) return 1;
    if (!PermissionSettings::save(appDir, QStringList(), &error)) return 1;
    apkReport = R"({"ok":true,"package":"org.example.app","permissions":["android.permission.CAMERA"],"permissionMaxSdk":[0]})";
    if (RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error) || error.isEmpty()) return 1;
    apkReport = R"({"ok":true,"package":"org.example.app","targetSdk":34.5,"permissions":["android.permission.CAMERA"],"permissionMaxSdk":[0]})";
    if (RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error) || error.isEmpty()) return 1;
    apkReport = R"({"ok":true,"package":"org.example.app","targetSdk":0,"minSdk":34,"permissions":["android.permission.CAMERA"],"permissionMaxSdk":[0]})";
    if (!RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error)) return 1;
    QFile implicitTargetRpm(output);
    if (!implicitTargetRpm.open(QIODevice::ReadOnly) ||
        !implicitTargetRpm.readAll().contains(";Camera;Pictures\n")) return 1;
    apkReport = R"({"ok":true,"package":"org.example.app","permissions":[],"permissionMaxSdk":[]})";
    if (!RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error)) return 1;
    QFile minimalRpm(output);
    if (!minimalRpm.open(QIODevice::ReadOnly) ||
        !minimalRpm.readAll().contains("Permissions=Audio;ru.androidcompatibilitylayer.appmanager.log@ru.androidcompatibilitylayer.appmanager;ru.androidcompatibilitylayer.appmanager@ru.androidcompatibilitylayer.appmanager;ru.androidcompatibilitylayer.appmanager.microg@ru.androidcompatibilitylayer.appmanager;ru.omp.am.Identify@ru.omp.am\n")) return 1;
    apkUsesWebView = 1;
    if (!RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error, true)) return 1;
    QFile diagnosticRpm(output);
    if (!diagnosticRpm.open(QIODevice::ReadOnly)) return 1;
    const QByteArray diagnosticContents = diagnosticRpm.readAll();
    if (!diagnosticContents.contains("\"fileDiagnostics\":true") ||
        !diagnosticContents.contains("\"webView\":true") ||
        !diagnosticContents.contains("cef launcher content") || diagnosticContents.contains("binary content") ||
        !diagnosticContents.contains("ru.auroraos.webview") ||
        !diagnosticContents.contains("ru.omp.am.Identify@ru.omp.am;DeviceInfo\n") ||
        !diagnosticContents.contains("\"standaloneSnapshots\":true") ||
        diagnosticContents.contains("Documents\n")) return 1;
    if (RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, root.filePath(QStringLiteral("missing")), out, &output, &error) ||
        error.isEmpty()) return 1;
    apkUsesWebView = -1;
    if (RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error) || error.isEmpty()) return 1;
    apkUsesWebView = 0;
    apkReport = R"({"ok":true,"package":"org.example.app","permissions":["android.permission.NEARBY_WIFI_DEVICES","android.permission.UWB_RANGING"],"permissionMaxSdk":[0,0]})";
    if (!RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error)) return 1;
    QFile nearbyRpm(output);
    if (!nearbyRpm.open(QIODevice::ReadOnly) ||
        !nearbyRpm.readAll().contains("Permissions=Audio;ru.androidcompatibilitylayer.appmanager.log@ru.androidcompatibilitylayer.appmanager;ru.androidcompatibilitylayer.appmanager@ru.androidcompatibilitylayer.appmanager;ru.androidcompatibilitylayer.appmanager.microg@ru.androidcompatibilitylayer.appmanager;ru.omp.am.Identify@ru.omp.am\n")) return 1;
    apkReport = R"({"ok":true,"package":"org.example.app","permissions":["android.permission.READ_EXTERNAL_STORAGE","android.permission.READ_MEDIA_IMAGES","android.permission.READ_MEDIA_VIDEO","android.permission.READ_MEDIA_AUDIO"],"permissionMaxSdk":[0,0,0,0]})";
    if (!RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error)) return 1;
    QFile storageRpm(output);
    if (!storageRpm.open(QIODevice::ReadOnly)) return 1;
    const QByteArray storageContents = storageRpm.readAll();
    if (!storageContents.contains("\"standaloneSnapshots\":true") ||
        !storageContents.contains("Permissions=Audio;ru.androidcompatibilitylayer.appmanager.log@ru.androidcompatibilitylayer.appmanager;ru.androidcompatibilitylayer.appmanager@ru.androidcompatibilitylayer.appmanager;ru.androidcompatibilitylayer.appmanager.microg@ru.androidcompatibilitylayer.appmanager;ru.omp.am.Identify@ru.omp.am;UserDirs\n")) return 1;
    if (!RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error, true)) return 1;
    QFile diagnosticStorageRpm(output);
    if (!diagnosticStorageRpm.open(QIODevice::ReadOnly) ||
        !diagnosticStorageRpm.readAll().contains("Permissions=Audio;ru.androidcompatibilitylayer.appmanager.log@ru.androidcompatibilitylayer.appmanager;ru.androidcompatibilitylayer.appmanager@ru.androidcompatibilitylayer.appmanager;ru.androidcompatibilitylayer.appmanager.microg@ru.androidcompatibilitylayer.appmanager;ru.omp.am.Identify@ru.omp.am;UserDirs\n")) return 1;
    apkReport = R"({"ok":true,"package":"org.example.app"})";
    if (RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error) || error.isEmpty()) return 1;
    apkReport = R"({"ok":true,"package":"org.example.app","permissions":[],"permissionMaxSdk":[]})";
    if (!RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error) || output != first) return 1;
    const QString errorPage = qml + QStringLiteral("/NativeRuntimeError.qml");
    if (!QFile::remove(errorPage) ||
        RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error) ||
        error.isEmpty() || !QFile::link(appDir + QStringLiteral("/data/secret"), errorPage) ||
        RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error) ||
        error.isEmpty() || !QFile::remove(errorPage) ||
        !write(errorPage, "native error screen")) return 1;
    if (!QFile::remove(runtime + QStringLiteral("/.standalone-abi")) ||
        RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error) ||
        error.isEmpty()) return 1;
    if (!write(runtime + QStringLiteral("/.standalone-abi"),
               QByteArray(STANDALONE_RUNTIME_ABI) == "1" ? "2\n" : "1\n") ||
        RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtimeLink, qmlLink, binary, webViewBinary, out, &output, &error) ||
        !error.contains(QStringLiteral("incompatible"))) return 1;
    ApkStore appStore(store);
    QLockFile lock(appStore.lockPath(QStringLiteral("org.example.app")));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0) ||
        RpmStandalone::createUnsigned(QStringLiteral("org.example.app"), QStringLiteral("Example"), icon,
            store, runtime, qml, binary, webViewBinary, out, &output, &error) || error.isEmpty()) return 1;
    return 0;
}
