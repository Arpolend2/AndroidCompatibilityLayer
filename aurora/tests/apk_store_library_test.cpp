#include "../apk_store.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <QTemporaryDir>

#include <cstdlib>
#include <cstring>
#include <cstdint>

static QStringList inspectedPackages;
static int iconCalls = 0;

extern "C" char *megler_apk_report(const char *path)
{
    const QString name = QFile::decodeName(path);
    inspectedPackages.append(name);
    const char *json = name.contains("org.example.zulu")
        ? "{\"ok\":true,\"package\":\"org.example.zulu\",\"label\":\"Zulu\"}"
        : name.contains("org.example.alpha")
        ? "{\"ok\":true,\"package\":\"org.example.alpha\",\"label\":\"alpha\"}"
        : "{\"ok\":true,\"package\":\"org.example.empty\",\"label\":\"\"}";
    return ::strdup(json);
}

extern "C" bool megler_apk_icon(const char *, uint8_t **icon, size_t *size)
{
    ++iconCalls;
    const unsigned char png[] = {0x89, 'P', 'N', 'G'};
    *icon = static_cast<uint8_t *>(std::malloc(sizeof(png)));
    if (!*icon) return false;
    std::memcpy(*icon, png, sizeof(png));
    *size = sizeof(png);
    return true;
}
extern "C" char *megler_apk_report_splits(const char *path, const char *splits)
{
    const QString splitDirectory = QFile::decodeName(splits);
    if (!splitDirectory.isEmpty() &&
        QFile::exists(QDir(splitDirectory).filePath(QStringLiteral("split_config.en.apk")))) {
        inspectedPackages.append(QFile::decodeName(path));
        return ::strdup("{\"ok\":true,\"package\":\"org.example.bundle\",\"label\":\"Bundle\"}");
    }
    return megler_apk_report(path);
}
extern "C" bool megler_apk_icon_splits(const char *path, const char *splits, uint8_t **icon, size_t *size)
{
    Q_UNUSED(path);
    Q_UNUSED(splits);
    Q_UNUSED(icon);
    Q_UNUSED(size);
    return false;
}
extern "C" void megler_free(void *data) { std::free(data); }

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir root;
    if (!root.isValid()) return 1;
    const QString legacy = QDir(root.path()).filePath(QStringLiteral("legacy-apps"));
    const QString shared = QDir(root.path()).filePath(QStringLiteral("shared-apps"));
    const QString oldConflict = QDir(legacy).filePath(QStringLiteral("org.example.conflict"));
    const QString sharedConflict = QDir(shared).filePath(QStringLiteral("org.example.conflict"));
    if (!QDir().mkpath(oldConflict) ||
        !QDir().mkpath(QDir(sharedConflict).filePath(QStringLiteral("active")))) return 1;
    QFile oldConflictApk(QDir(oldConflict).filePath(QStringLiteral("base.apk")));
    QFile sharedConflictApk(QDir(sharedConflict).filePath(QStringLiteral("active/base.apk")));
    if (!oldConflictApk.open(QIODevice::WriteOnly) || oldConflictApk.write("old") != 3 ||
        !sharedConflictApk.open(QIODevice::WriteOnly) || sharedConflictApk.write("new") != 3) return 1;
    oldConflictApk.close();
    sharedConflictApk.close();
    const QString unsupported = QDir(shared).filePath(QStringLiteral("org.example.unsupported"));
    if (!QDir().mkpath(unsupported)) return 1;
    QFile oldSharedApk(QDir(unsupported).filePath(QStringLiteral("base.apk")));
    if (!oldSharedApk.open(QIODevice::WriteOnly) || oldSharedApk.write("old") != 3) return 1;
    oldSharedApk.close();
    QString unsupportedError;
    if (!ApkStore::prepareSharedStore(shared, &unsupportedError) ||
        !oldSharedApk.open(QIODevice::ReadOnly) || oldSharedApk.readAll() != "old" ||
        QFileInfo::exists(QDir(unsupported).filePath(QStringLiteral("active")))) return 1;
    oldSharedApk.close();
    if (!oldSharedApk.remove() || !QDir().rmdir(unsupported)) return 1;
    QString preparationError;
    if (!ApkStore::prepareSharedStore(shared, &preparationError) ||
        !oldConflictApk.open(QIODevice::ReadOnly) || oldConflictApk.readAll() != "old" ||
        !sharedConflictApk.open(QIODevice::ReadOnly) || sharedConflictApk.readAll() != "new") return 1;
    oldConflictApk.close();
    sharedConflictApk.close();
    for (const QString &package : {QStringLiteral("org.example.zulu"), QStringLiteral("org.example.alpha"),
                                   QStringLiteral("org.example.empty"), QStringLiteral("org.example.bundle")}) {
        const QString dir = QDir(root.path()).filePath(package);
        const QString active = QDir(dir).filePath(QStringLiteral("active"));
        if (!QDir().mkpath(active)) return 1;
        QFile apk(QDir(active).filePath(QStringLiteral("base.apk")));
        if (!apk.open(QIODevice::WriteOnly) || apk.write("test") != 4) return 1;
    }
    const QString splits = QDir(root.path()).filePath(QStringLiteral("org.example.bundle/active/splits"));
    if (!QDir().mkpath(splits)) return 1;
    QFile split(QDir(splits).filePath(QStringLiteral("split_config.en.apk")));
    if (!split.open(QIODevice::WriteOnly) || split.write("split") != 5) return 1;
    split.close();
    QFile record(QDir(splits).filePath(QStringLiteral("bundle.json")));
    QFile icon(QDir(splits).filePath(QStringLiteral("icon.png")));
    if (!record.open(QIODevice::WriteOnly) || record.write("{}") != 2 ||
        !icon.open(QIODevice::WriteOnly) || icon.write("icon") != 4) return 1;
    record.close();
    icon.close();
    QString splitError;
    if (!ApkStore::validSplitDirectory(splits, &splitError)) return 1;
    QFile unexpected(QDir(splits).filePath(QStringLiteral("unexpected.txt")));
    if (!unexpected.open(QIODevice::WriteOnly) || unexpected.write("bad") != 3) return 1;
    unexpected.close();
    if (ApkStore::validSplitDirectory(splits, &splitError) || !unexpected.remove()) return 1;
    ApkStore store(root.path());
    QString error;
    if (!store.recordLaunch(QStringLiteral("org.example.zulu"), &error) ||
        !store.recordLaunch(QStringLiteral("org.example.zulu"), &error)) return 1;
    const QVariantList apps = ApkStore(root.path()).apps();
    if (apps.size() != 4 ||
        apps.at(0).toMap().value(QStringLiteral("label")).toString() != QStringLiteral("alpha") ||
        apps.at(1).toMap().value(QStringLiteral("label")).toString() != QStringLiteral("Bundle") ||
        apps.at(2).toMap().value(QStringLiteral("label")).toString() != QStringLiteral("org.example.empty") ||
        !apps.at(2).toMap().value(QStringLiteral("displayLabel")).toString().isEmpty() ||
        apps.at(3).toMap().value(QStringLiteral("label")).toString() != QStringLiteral("Zulu") ||
        apps.at(3).toMap().value(QStringLiteral("launchCount")).toULongLong() != 2) return 1;
    const QString zuluIcon = apps.at(3).toMap().value(QStringLiteral("icon")).toString();
    const int initialIconCalls = iconCalls;
    if (!zuluIcon.startsWith(QStringLiteral("data:image/png;base64,"))) return 1;
    inspectedPackages.clear();
    const QVariantList selected = ApkStore(root.path()).apps(QStringLiteral("org.example.bundle"));
    if (selected.size() != 1 ||
        selected.first().toMap().value(QStringLiteral("package")).toString() != QStringLiteral("org.example.bundle") ||
        !inspectedPackages.isEmpty()) return 1;
    if (!store.recordLaunch(QStringLiteral("org.example.zulu"), &error) ||
        ApkStore(root.path()).apps(QStringLiteral("org.example.zulu")).first().toMap()
            .value(QStringLiteral("launchCount")).toULongLong() != 3 || !inspectedPackages.isEmpty() ||
        iconCalls != initialIconCalls ||
        store.apps(QStringLiteral("org.example.zulu")).first().toMap()
            .value(QStringLiteral("icon")).toString() != zuluIcon) return 1;
    QFile changedBase(QDir(root.path()).filePath(QStringLiteral("org.example.zulu/active/base.apk")));
    if (!changedBase.open(QIODevice::Append) || changedBase.write("x") != 1) return 1;
    changedBase.close();
    if (store.apps(QStringLiteral("org.example.zulu")).size() != 1 ||
        inspectedPackages.size() != 1 || !inspectedPackages.first().contains(QStringLiteral("org.example.zulu"))) return 1;
    inspectedPackages.clear();
    if (!split.open(QIODevice::Append) || split.write("x") != 1) return 1;
    split.close();
    if (store.apps(QStringLiteral("org.example.bundle")).size() != 1 ||
        inspectedPackages.size() != 1 || !inspectedPackages.first().contains(QStringLiteral("org.example.bundle"))) return 1;
    inspectedPackages.clear();
    if (!store.apps(QStringLiteral("org.example.missing")).isEmpty() || !inspectedPackages.isEmpty()) return 1;
    const QString rpmDir = QDir(root.path()).filePath(QStringLiteral("org.example.zulu/standalone-rpm"));
    if (!QDir().mkpath(rpmDir)) return 1;
    const QString rpmPath = QDir(rpmDir).filePath(QStringLiteral("app.rpm"));
    QFile rpm(rpmPath);
    if (!rpm.open(QIODevice::WriteOnly) || rpm.write("rpm") != 3) return 1;
    rpm.close();
    if (!store.remove(QStringLiteral("org.example.zulu"), &error) ||
        QFile::exists(rpmPath) || !QFile::exists(QDir(root.path()).filePath(QStringLiteral("org.example.alpha/active/base.apk"))))
        return 1;
    return 0;
}
