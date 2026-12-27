#include "../install_request_candidate.h"
#include "../apk_store.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QTemporaryDir>

#include <cstdio>

static bool checkInheritedSplits(const QDir &fixtures, const QString &root)
{
    const QString package = QStringLiteral("org.example.splitfixture");
    ApkStore store(root);
    QString error;
    if (!QDir().mkpath(root) || !store.install(fixtures.filePath(QStringLiteral("base.apk")), &error)) {
        std::fprintf(stderr, "Cannot create the inherit fixture: %s\n", qPrintable(error));
        return false;
    }
    QTemporaryDir incoming(root + QStringLiteral("/.incoming-XXXXXX"));
    const QString staged = QDir(incoming.path()).filePath(QStringLiteral("part.apk"));
    const QString base = store.apkPath(package);
    const QString splits = QFileInfo(base).absolutePath() + QStringLiteral("/splits");
    const QString installed = QDir(splits).filePath(QStringLiteral("split_config.en.apk"));
    const auto read = [](const QString &path) {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    const QByteArray original = read(base);
    if (original.isEmpty() || !incoming.isValid()) return false;
    for (const QString &name : {QStringLiteral("wrong-version.apk"), QStringLiteral("missing-parent.apk")}) {
        if (!QFile::copy(fixtures.filePath(name), staged) || store.addSplits(package, 7, incoming.path(), &error) ||
            error.isEmpty() || QFileInfo::exists(installed) || !QFile::remove(staged))
            return false;
    }
    if (!QFile::copy(fixtures.filePath(QStringLiteral("split.apk")), staged)) return false;
    QLockFile lock(store.lockPath(package));
    if (!lock.tryLock(0) || store.addSplits(package, 7, incoming.path(), &error) || QFileInfo::exists(installed))
        return false;
    lock.unlock();
    return store.addSplits(package, 7, incoming.path(), &error) && read(installed) == read(staged) &&
        !store.addSplits(package, 7, incoming.path(), &error) && read(base) == original &&
        !QDir(store.appPath(package)).exists(QStringLiteral(".standalone-update")) &&
        !QDir(store.appPath(package)).exists(QStringLiteral("standalone-rpm"));
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc < 2 || argc > 4) return 2;
    QTemporaryDir directory;
    const QString apk = directory.path() + QStringLiteral("/base.apk");
    if (!directory.isValid() || !QFile::copy(QString::fromLocal8Bit(argv[1]), apk)) return 1;
    InstallRequestCandidate candidate;
    QString error;
    if (!candidate.prepare(directory.path(), apk, QStringLiteral("app.apk"), 512u * 1024 * 1024, &error)) {
        std::fprintf(stderr, "Inspection failed: %s\n", qPrintable(error));
        return 1;
    }
    const QString expected = argc >= 3 ? QString::fromLocal8Bit(argv[2]) : QStringLiteral("megler.test.hello");
    if (candidate.package() != expected) return 1;
    if (!QFile::remove(apk)) return 1;
    QVariantList stagedPermissions, stagedMaxSdk, installedPermissions, installedMaxSdk;
    if (!ApkStore::permissionsFromApk(candidate.package(), candidate.path(),
                                      &stagedPermissions, &stagedMaxSdk, &error)) {
        std::fprintf(stderr, "Snapshot permission inspection failed: %s\n", qPrintable(error));
        return 1;
    }
    ApkStore store(directory.path() + QStringLiteral("/store"));
    if (!store.install(candidate.path(), &error)) {
        std::fprintf(stderr, "Installation failed: %s\n", qPrintable(error));
        return 1;
    }
    if (store.apps().size() != 1 || !QFile::exists(store.apkPath(candidate.package()))) return 1;
    if (!store.permissions(candidate.package(), &installedPermissions, &installedMaxSdk, &error) ||
        stagedPermissions != installedPermissions || stagedMaxSdk != installedMaxSdk) return 1;
    if (store.install(candidate.path(), &error)) return 1;
    if (argc == 4 && !checkInheritedSplits(QDir(QString::fromLocal8Bit(argv[3])),
                                          directory.path() + QStringLiteral("/inherit-store"))) {
        std::fprintf(stderr, "Inherited split publication failed\n");
        return 1;
    }
    std::puts("Real APK snapshot installation OK");
    return 0;
}
