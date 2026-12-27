#include "../standalone_paths.h"
#include "../apk_store.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <cstdint>
#include <cstdlib>
#include <cstring>

extern "C" char *megler_apk_report(const char *path)
{
    QFile file(QFile::decodeName(path));
    if (!file.open(QIODevice::ReadOnly) || file.readAll() != "shared") return nullptr;
    return ::strdup("{\"ok\":true,\"package\":\"org.example.app\",\"runnable\":true}");
}
extern "C" char *megler_apk_report_splits(const char *path, const char *) { return megler_apk_report(path); }
extern "C" bool megler_apk_icon(const char *, uint8_t **, size_t *) { return false; }
extern "C" bool megler_apk_icon_splits(const char *, const char *, uint8_t **, size_t *) { return false; }
extern "C" void megler_free(void *ptr) { std::free(ptr); }

static bool writeFile(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    if (!directory.isValid()) return 1;
    const QDir root(directory.path());
    const QString resources = root.filePath(QStringLiteral("resources"));
    const QString data = root.filePath(QStringLiteral("private"));
    const QString apps = root.filePath(QStringLiteral("apps"));
    const QString runtime = root.filePath(QStringLiteral("runtime"));
    const QString package = QStringLiteral("org.example.app");
    const QString appId = QStringLiteral("ru.androidcompatibilitylayer.Android") + QString::fromLatin1(
        QCryptographicHash::hash(package.toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
    const QString active = QDir(apps).filePath(package + QStringLiteral("/active"));
    if (!QDir().mkpath(resources) || !QDir().mkpath(active) || !QDir().mkpath(runtime) ||
        !writeFile(QDir(active).filePath(QStringLiteral("base.apk")), "shared") ||
        !writeFile(QDir(runtime).filePath(QStringLiteral(".standalone-abi")), "1\n")) return 1;

    QJsonObject metadata;
    metadata.insert(QStringLiteral("appId"), appId);
    metadata.insert(QStringLiteral("package"), package);
    metadata.insert(QStringLiteral("displayName"), QStringLiteral("Example app"));
    metadata.insert(QStringLiteral("sharedApps"), true);
    metadata.insert(QStringLiteral("sharedQml"), true);
    metadata.insert(QStringLiteral("standaloneSnapshots"), true);
    metadata.insert(QStringLiteral("sharedRuntimeAbi"), QStringLiteral("1"));
    metadata.insert(QStringLiteral("locale"), QStringLiteral("zh-Hant-TW"));
    metadata.insert(QStringLiteral("theme"), QStringLiteral("dark"));
    metadata.insert(QStringLiteral("location"), QStringLiteral("55.5,37.5"));
    metadata.insert(QStringLiteral("deniedPermissions"), QJsonArray() << QStringLiteral("camera"));
    const QString metadataPath = QDir(resources).filePath(QStringLiteral("standalone.json"));
    const auto save = [&]() { return writeFile(metadataPath, QJsonDocument(metadata).toJson()); };
    StandalonePaths paths;
    StandaloneRuntimeError runtimeError;
    QString error;
    const auto resolve = [&]() {
        return save() && standalonePaths(appId, appId, resources, data, &paths, &error,
                                         runtime, &runtimeError, apps);
    };
    if (!resolve() || paths.androidRoot != runtime ||
        paths.apk != QDir(active).filePath(QStringLiteral("base.apk")) ||
        paths.data != QDir(data).filePath(QStringLiteral("apps/org.example.app/data")) ||
        paths.lock != ApkStore(apps).lockPath(package) || !paths.sharedQml ||
        paths.locale != QLatin1String("zh-Hant-TW") || paths.theme != QLatin1String("dark") ||
        paths.location != QLatin1String("55.5,37.5") ||
        paths.deniedPermissions != (QStringList() << QStringLiteral("camera"))) return 1;

    if (!QDir().mkpath(QDir(resources).filePath(QStringLiteral("apk"))) ||
        !QDir().mkpath(QDir(resources).filePath(QStringLiteral("android-runtime"))) ||
        !writeFile(QDir(resources).filePath(QStringLiteral("apk/base.apk")), "old")) return 1;
    metadata.remove(QStringLiteral("sharedApps"));
    if (resolve() || error.isEmpty() ||
        !QFileInfo::exists(QDir(resources).filePath(QStringLiteral("apk/base.apk")))) return 1;
    metadata.insert(QStringLiteral("sharedApps"), true);
    metadata.insert(QStringLiteral("sharedQml"), false);
    if (resolve() || error.isEmpty()) return 1;
    metadata.insert(QStringLiteral("sharedQml"), true);
    metadata.remove(QStringLiteral("sharedRuntimeAbi"));
    if (resolve() || error.isEmpty()) return 1;
    metadata.insert(QStringLiteral("sharedRuntimeAbi"), QStringLiteral("2"));
    if (resolve() || runtimeError != StandaloneRuntimeError::Incompatible) return 1;
    metadata.insert(QStringLiteral("sharedRuntimeAbi"), QStringLiteral("1"));
    if (!QFile::remove(QDir(runtime).filePath(QStringLiteral(".standalone-abi"))) ||
        resolve() || runtimeError != StandaloneRuntimeError::Unavailable) return 1;
    if (!writeFile(QDir(runtime).filePath(QStringLiteral(".standalone-abi")), "1\n")) return 1;
    metadata.insert(QStringLiteral("deniedPermissions"), QJsonArray() << QStringLiteral("unknown"));
    if (resolve() || error.isEmpty()) return 1;
    metadata.insert(QStringLiteral("deniedPermissions"), QJsonArray());
    metadata.insert(QStringLiteral("standaloneSnapshots"), true);
    metadata.insert(QStringLiteral("fileDiagnostics"), true);
    metadata.insert(QStringLiteral("webView"), true);
    metadata.insert(QStringLiteral("androidUiOnly"), true);
    if (!resolve() || !paths.standaloneSnapshots || !paths.fileDiagnostics ||
        !paths.webView || !paths.androidUiOnly) return 1;
    for (const QString &field : {QStringLiteral("standaloneSnapshots"), QStringLiteral("fileDiagnostics"),
                                 QStringLiteral("webView"), QStringLiteral("androidUiOnly")}) {
        metadata.insert(field, QStringLiteral("invalid"));
        if (resolve() || error.isEmpty()) return 1;
        metadata.insert(field, true);
    }
    metadata.insert(QStringLiteral("locale"), QStringLiteral("bad--tag"));
    if (resolve() || error.isEmpty()) return 1;
    metadata.insert(QStringLiteral("locale"), QStringLiteral("en"));
    metadata.insert(QStringLiteral("theme"), QStringLiteral("invalid"));
    if (resolve() || error.isEmpty()) return 1;
    metadata.insert(QStringLiteral("theme"), QStringLiteral("dark"));
    metadata.insert(QStringLiteral("location"), QStringLiteral("91,0"));
    if (resolve() || error.isEmpty()) return 1;
    metadata.insert(QStringLiteral("location"), QStringLiteral("55.5,37.5"));
    metadata.insert(QStringLiteral("package"), QStringLiteral("../escape"));
    if (resolve() || error.isEmpty()) return 1;
    metadata.insert(QStringLiteral("package"), package);
    if (!save() || standalonePaths(appId, QStringLiteral("wrong"), resources, data, &paths, &error,
                                   runtime, &runtimeError, apps) || error.isEmpty()) return 1;
    const QString splits = QDir(active).filePath(QStringLiteral("splits"));
    if (!QDir().mkpath(splits) ||
        !QFile::link(QDir(active).filePath(QStringLiteral("base.apk")),
                     QDir(splits).filePath(QStringLiteral("linked.apk"))) ||
        resolve() || error.isEmpty()) return 1;
    if (!QFile::remove(QDir(splits).filePath(QStringLiteral("linked.apk"))) ||
        !QFile::remove(QDir(active).filePath(QStringLiteral("base.apk"))) ||
        resolve() || error.isEmpty()) return 1;
    return 0;
}
