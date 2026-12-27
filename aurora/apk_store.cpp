#include "apk_store.h"
#include "app_storage_lock.h"
#include "app_storage_permissions.h"

#include <QDir>
#include <QDebug>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QLockFile>
#include <QLocale>
#include <QObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QUuid>

#include "../core/include/megler.h"
#include "../core/src/apk/mg_apk.h"
#include "../core/src/apk/mg_bundle.h"

#include <algorithm>
#include <limits>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace {

bool validPackage(const QString &package)
{
    static const QRegularExpression pattern(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z_][A-Za-z0-9_]*)+$"));
    return package.size() <= 255 && pattern.match(package).hasMatch();
}

QJsonObject report(const QString &path, const QString &splits, QString *error)
{
    const QByteArray utf8 = path.toUtf8();
    const QByteArray splitUtf8 = splits.toUtf8();
    char *raw = splits.isEmpty() ? megler_apk_report(utf8.constData())
                                 : megler_apk_report_splits(utf8.constData(), splitUtf8.constData());
    if (!raw) {
        *error = QObject::tr("Not enough memory to inspect the APK.");
        return QJsonObject();
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(QByteArray(raw), &parseError);
    megler_free(raw);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        *error = QObject::tr("Could not read the APK inspection result.");
        return QJsonObject();
    }
    const QJsonObject object = doc.object();
    if (!object.value(QStringLiteral("ok")).toBool()) {
        *error = object.value(QStringLiteral("error")).toString(QObject::tr("Invalid APK."));
        return QJsonObject();
    }
    return object;
}

bool readLaunchCount(const QString &path, quint64 *count, QString *error)
{
    *count = 0;
    if (QFileInfo(path).isSymLink()) {
        *error = QObject::tr("App usage file is a symbolic link.");
        return false;
    }
    QFile file(path);
    if (!file.exists()) return true;
    if (!file.open(QIODevice::ReadOnly)) {
        *error = QObject::tr("Cannot read app usage: %1").arg(file.errorString());
        return false;
    }
    const QByteArray bytes = file.read(64);
    if (file.error() != QFile::NoError || !file.atEnd()) {
        *error = QObject::tr("Cannot read app usage: %1").arg(file.errorString());
        return false;
    }
    bool ok = false;
    *count = QString::fromLatin1(bytes.trimmed()).toULongLong(&ok);
    if (!ok) *error = QObject::tr("Invalid app usage file: %1").arg(path);
    return ok;
}

QString cachePath(const QString &root, const QString &package)
{
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (cache.isEmpty()) return {};
    const QByteArray key = QCryptographicHash::hash(
        QDir::cleanPath(QFileInfo(root).absoluteFilePath()).toUtf8(), QCryptographicHash::Sha256).toHex();
    const QString metadata = QDir(cache).filePath(QStringLiteral("library-metadata"));
    const QString directory = QDir(metadata).filePath(QString::fromLatin1(key));
    if (QFileInfo(cache).isSymLink() || QFileInfo(metadata).isSymLink() || QFileInfo(directory).isSymLink()) {
        qWarning("Cannot safely access library metadata cache.");
        return {};
    }
    return QDir(directory).filePath(package + QStringLiteral(".json"));
}

bool addFileIdentity(const QString &path, QJsonArray *files)
{
    struct stat value;
    if (::lstat(QFile::encodeName(path).constData(), &value) != 0 || !S_ISREG(value.st_mode))
        return false;
    QJsonObject item;
    item.insert(QStringLiteral("name"), QFileInfo(path).fileName());
    item.insert(QStringLiteral("device"), QString::number(static_cast<qulonglong>(value.st_dev)));
    item.insert(QStringLiteral("inode"), QString::number(static_cast<qulonglong>(value.st_ino)));
    item.insert(QStringLiteral("size"), QString::number(static_cast<qlonglong>(value.st_size)));
    item.insert(QStringLiteral("mtime"), QString::number(static_cast<qlonglong>(value.st_mtim.tv_sec)) +
                QLatin1Char(':') + QString::number(value.st_mtim.tv_nsec));
    item.insert(QStringLiteral("ctime"), QString::number(static_cast<qlonglong>(value.st_ctim.tv_sec)) +
                QLatin1Char(':') + QString::number(value.st_ctim.tv_nsec));
    files->append(item);
    return true;
}

QJsonObject cacheIdentity(const QString &apk, const QString &splits, bool hasSplits)
{
    QJsonArray files;
    if (!addFileIdentity(apk, &files)) return {};
    if (hasSplits) {
        const QFileInfoList entries = QDir(splits).entryInfoList(
            QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::Name);
        for (const QFileInfo &entry : entries)
            if (!addFileIdentity(entry.absoluteFilePath(), &files)) return {};
    }
    QJsonObject identity;
    identity.insert(QStringLiteral("version"), 1);
    identity.insert(QStringLiteral("locale"), QLocale().name());
    identity.insert(QStringLiteral("splits"), hasSplits);
    identity.insert(QStringLiteral("files"), files);
    return identity;
}

bool readCachedApp(const QString &path, const QString &package, const QJsonObject &identity, QVariantMap *app)
{
    if (path.isEmpty() || identity.isEmpty()) return false;
    const QFileInfo info(path);
    if (!info.exists() && !info.isSymLink()) return false;
    if (info.isSymLink() || !info.isFile() || info.size() > 8 * 1024 * 1024) {
        qWarning("Cannot safely read library metadata cache.");
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning("Cannot read library metadata cache: %s", qPrintable(file.errorString()));
        return false;
    }
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
    const QJsonObject object = doc.object();
    if (file.error() != QFile::NoError || error.error != QJsonParseError::NoError ||
        !doc.isObject() || !object.value(QStringLiteral("app")).isObject()) {
        qWarning("Invalid library metadata cache.");
        return false;
    }
    if (object.value(QStringLiteral("identity")).toObject() != identity) return false;
    const QVariantMap cached = object.value(QStringLiteral("app")).toObject().toVariantMap();
    if (cached.value(QStringLiteral("package")).toString() != package) {
        qWarning("Library metadata cache package mismatch.");
        return false;
    }
    *app = cached;
    return true;
}

void writeCachedApp(const QString &path, const QJsonObject &identity, const QVariantMap &app)
{
    if (path.isEmpty() || identity.isEmpty()) {
        qWarning("Library metadata cache is unavailable.");
        return;
    }
    const QFileInfo fileInfo(path);
    const QString directory = fileInfo.absolutePath();
    const QString parent = QFileInfo(directory).absolutePath();
    if (QFileInfo(parent).isSymLink() || QFileInfo(directory).isSymLink() ||
        fileInfo.isSymLink() || !QDir().mkpath(directory)) {
        qWarning("Cannot safely create library metadata cache.");
        return;
    }
    QJsonObject object;
    object.insert(QStringLiteral("identity"), identity);
    object.insert(QStringLiteral("app"), QJsonObject::fromVariantMap(app));
    const QByteArray data = QJsonDocument(object).toJson(QJsonDocument::Compact);
    if (data.size() > 8 * 1024 * 1024) {
        qWarning("Library metadata is too large to cache.");
        return;
    }
    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly) || output.write(data) != data.size() || !output.commit())
        qWarning("Cannot write library metadata cache: %s", qPrintable(output.errorString()));
}

}

ApkStore::ApkStore(const QString &root) : m_root(root) {}

QString ApkStore::apkPath(const QString &package) const
{
    if (m_root.isEmpty() || !validPackage(package)) return QString();
    return QDir(appPath(package)).filePath(QStringLiteral("active/base.apk"));
}

QString ApkStore::appPath(const QString &package) const
{
    if (m_root.isEmpty() || !validPackage(package)) return QString();
    return QDir(m_root).filePath(package);
}

QString ApkStore::dataPath(const QString &package) const
{
    if (m_root.isEmpty() || !validPackage(package)) return QString();
    return QDir(m_root).filePath(package + QStringLiteral("/data"));
}

QString ApkStore::lockPath(const QString &package) const
{
    if (m_root.isEmpty() || !validPackage(package)) return QString();
    return appStorageLockPath(m_root, package);
}

bool ApkStore::validSplitDirectory(const QString &path, QString *error)
{
    if (error) error->clear();
    const QFileInfo directory(path);
    if (!directory.exists() && !directory.isSymLink()) return true;
    if (directory.isSymLink() || !directory.isDir()) {
        if (error) *error = QObject::tr("The APK splits directory is unsafe.");
        return false;
    }
    for (const QFileInfo &entry : QDir(path).entryInfoList(
             QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::Name)) {
        const bool metadata = entry.fileName() == QLatin1String(MG_BUNDLE_RECORD) ||
                              entry.fileName() == QLatin1String(MG_BUNDLE_ICON);
        if (entry.isSymLink() || !entry.isFile() ||
            (!metadata && entry.suffix().compare(QLatin1String("apk"), Qt::CaseInsensitive) != 0)) {
            if (error) *error = QObject::tr("The APK splits directory contains an unsafe entry.");
            return false;
        }
    }
    return true;
}

bool ApkStore::validSplitName(const QString &name)
{
    static const QRegularExpression pattern(QStringLiteral("\\A[A-Za-z0-9_][A-Za-z0-9._]{0,94}\\z"));
    return !name.contains(QLatin1String("..")) && pattern.match(name).hasMatch();
}

bool ApkStore::addSplits(const QString &package, quint32 version, const QString &incoming, QString *error) const
{
    const auto fail = [error](const QString &message) {
        if (error) *error = message;
        return false;
    };
    const QString app = appPath(package);
    if (app.isEmpty() || incoming.isEmpty() || QFileInfo(m_root).isSymLink())
        return fail(QObject::tr("The APK component package is invalid."));
    QLockFile lock(lockPath(package));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0))
        return fail(QObject::tr("The app is running or its data is in use."));
    const QString base = apkPath(package);
    const QString active = QFileInfo(base).absolutePath();
    const QString splits = QDir(active).filePath(QStringLiteral("splits"));
    if (QFileInfo(app).isSymLink() || QFileInfo(active).isSymLink() ||
        !QFileInfo(base).isFile() || QFileInfo(base).isSymLink() ||
        !validSplitDirectory(splits, error) || !validSplitDirectory(incoming, error) ||
        !QFileInfo(incoming).isDir())
        return fail(QObject::tr("The installed APK or the incoming split set cannot be opened safely."));
    if (appStorageHasPendingUpdate(app))
        return fail(QObject::tr("The app has an unfinished update."));
    mg_apk_info info;
    if (!mg_apk_read_info(QFile::encodeName(base).constData(), &info) || info.split[0] ||
        QString::fromUtf8(info.package) != package || quint32(info.version_code) != version)
        return fail(QObject::tr("The split APKs must match the installed app and version."));

    QTemporaryDir staged(QDir(app).filePath(QStringLiteral(".splits-XXXXXX")));
    if (!staged.isValid())
        return fail(QObject::tr("Cannot stage the APK split set."));
    struct Split {
        bool feature;
        QString parent;
    };
    QHash<QString, Split> set;
    int added = 0;
    for (const QString &directory : {splits, incoming}) {
        const bool current = directory == splits;
        for (const QFileInfo &entry : QDir(directory).entryInfoList(
                 QDir::Files | QDir::Hidden | QDir::System, QDir::Name)) {
            QString name = entry.fileName();
            const QByteArray source = QFile::encodeName(entry.absoluteFilePath());
            if (entry.suffix().compare(QLatin1String("apk"), Qt::CaseInsensitive) == 0) {
                if (name.startsWith(QLatin1Char('.')) || !mg_apk_read_info(source.constData(), &info) ||
                    QString::fromUtf8(info.package) != package ||
                    quint32(info.version_code) != version || !validSplitName(QString::fromUtf8(info.split)))
                    return fail(QObject::tr("The split APKs must match the installed app and version."));
                const QString split = QString::fromUtf8(info.split);
                if (set.contains(split))
                    return fail(QObject::tr("The APK component %1 is already in the set.").arg(split));
                if (set.size() >= MG_APK_MAX_SPLITS)
                    return fail(QObject::tr("The APK split set exceeds the runtime limit."));
                const QString parent = QString::fromUtf8(info.feature_split ? info.uses_split : info.config_for_split);
                if (info.feature_split && info.uses_split_declared && parent.isEmpty())
                    return fail(QObject::tr("An APK component has an invalid feature dependency."));
                set.insert(split, Split{info.feature_split, parent});
                if (!current) {
                    ++added;
                    name = QStringLiteral("split_%1.apk").arg(split);
                    const int file = open(source.constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
                    struct stat status;
                    const bool saved = file >= 0 && fstat(file, &status) == 0 && S_ISREG(status.st_mode) &&
                        fchmod(file, 0640) == 0 && fsync(file) == 0;
                    if (file >= 0) close(file);
                    if (!saved) return fail(QObject::tr("Cannot save an APK component."));
                }
            } else if (!current) {
                return fail(QObject::tr("The incoming split set contains a non-APK file."));
            }
            const QByteArray destination = QFile::encodeName(QDir(staged.path()).filePath(name));
            if (link(source.constData(), destination.constData()) != 0)
                return fail(QObject::tr("Cannot stage the complete APK split set."));
        }
    }
    if (!added) return fail(QObject::tr("The APK component session is empty."));
    for (auto it = set.constBegin(); it != set.constEnd(); ++it) {
        QString parent = it.value().parent;
        for (int depth = 0; !parent.isEmpty(); ++depth) {
            const auto feature = set.constFind(parent);
            if (depth >= set.size() || feature == set.constEnd() || !feature.value().feature)
                return fail(QObject::tr("The APK split set has an invalid feature dependency."));
            parent = feature.value().parent;
        }
    }
#if defined(SYS_renameat2)
    const QByteArray path = QFile::encodeName(staged.path());
    const int stagedFd = open(path.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    const int activeFd = open(QFile::encodeName(active).constData(),
                              O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    const int appFd = open(QFile::encodeName(app).constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    const bool replacing = QFileInfo(splits).isDir();
    const bool exchanged = stagedFd >= 0 && activeFd >= 0 && appFd >= 0 &&
        fchmod(stagedFd, 02770) == 0 && fsync(stagedFd) == 0 &&
        syscall(SYS_renameat2, AT_FDCWD, path.constData(), activeFd, "splits", replacing ? 2 : 1) == 0;
    const bool saved = exchanged && fsync(activeFd) == 0 && fsync(appFd) == 0;
    if (exchanged && !saved) {
        const bool restored = replacing
            ? syscall(SYS_renameat2, AT_FDCWD, path.constData(), activeFd, "splits", 2) == 0
            : renameat(activeFd, "splits", AT_FDCWD, path.constData()) == 0;
        if (!restored) {
            staged.setAutoRemove(false);
            qWarning("Cannot restore the APK split set; the previous directory was preserved.");
        } else if (fsync(activeFd) != 0 || fsync(appFd) != 0) {
            qWarning("Cannot durably confirm APK split set rollback.");
        }
    }
    if (stagedFd >= 0) close(stagedFd);
    if (activeFd >= 0) close(activeFd);
    if (appFd >= 0) close(appFd);
    if (saved) {
        qInfo("APK components: published %d split APKs for %s without rebuilding the RPM.", added, qPrintable(package));
        return true;
    }
#endif
    return fail(QObject::tr("The APK split set could not be published atomically."));
}

bool ApkStore::prepareSharedStore(const QString &sharedRoot, QString *error)
{
    if (error) error->clear();
    auto fail = [error](const QString &message) {
        if (error) *error = message;
        return false;
    };
    if (sharedRoot.isEmpty() || !QDir::isAbsolutePath(sharedRoot))
        return fail(QObject::tr("The app storage directory is unavailable."));
    const QString destination = QDir::cleanPath(sharedRoot);
    if (QFileInfo(destination).isSymLink() || !QDir().mkpath(destination) ||
        !setSharedAppDirectoryPermissions(destination))
        return fail(QObject::tr("Cannot create the shared app storage directory."));
    QLockFile storageLock(QDir(destination).filePath(QStringLiteral(".store-migration.lock")));
    storageLock.setStaleLockTime(0);
    if (!storageLock.tryLock(0))
        return fail(QObject::tr("The shared app storage is being prepared by another manager."));

    QDir sharedStore(destination);
    auto prepareActivePermissions = [&](const QString &package, const QString &activePath) {
        const QFileInfo base(QDir(activePath).filePath(QStringLiteral("base.apk")));
        if (!QFileInfo(activePath).isDir() || QFileInfo(activePath).isSymLink() ||
            !base.isFile() || base.isSymLink() ||
            !validSplitDirectory(QDir(activePath).filePath(QStringLiteral("splits")), error) ||
            !setSharedAppDirectoryPermissions(activePath) ||
            !setSharedApkFilePermissions(base.filePath())) {
            if (error && error->isEmpty())
                *error = QObject::tr("The APK set for %1 cannot be shared safely.").arg(package);
            return false;
        }
        const QString splits = QDir(activePath).filePath(QStringLiteral("splits"));
        if (QFileInfo(splits).isDir()) {
            if (!setSharedAppDirectoryPermissions(splits)) {
                if (error) *error = QObject::tr("Cannot prepare the shared APK splits for %1.").arg(package);
                return false;
            }
            for (const QFileInfo &split : QDir(splits).entryInfoList(
                     QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::Name)) {
                if (!setSharedApkFilePermissions(split.filePath())) {
                    if (error) *error = QObject::tr("Cannot prepare a shared APK split for %1.").arg(package);
                    return false;
                }
            }
        }
        return true;
    };
    for (const QFileInfo &entry : sharedStore.entryInfoList(
             QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name)) {
        if (!validPackage(entry.fileName())) continue;
        QDir packageDir(entry.filePath());
        const QFileInfo active(packageDir.filePath(QStringLiteral("active")));
        const QFileInfo oldApk(packageDir.filePath(QStringLiteral("base.apk")));
        const QFileInfo oldSplits(packageDir.filePath(QStringLiteral("splits")));
        if (active.exists() || active.isSymLink()) {
            if (!active.isDir() || active.isSymLink())
                return fail(QObject::tr("The active APK set for %1 is unsafe.").arg(entry.fileName()));
            if (oldApk.exists() || oldApk.isSymLink() || oldSplits.exists() || oldSplits.isSymLink())
                qWarning("APK storage: unsupported old files for %s were left untouched",
                         qPrintable(entry.fileName()));
            if (!setSharedAppDirectoryPermissions(entry.filePath()))
                return fail(QObject::tr("Cannot prepare shared app storage for %1.").arg(entry.fileName()));
            if (!prepareActivePermissions(entry.fileName(), active.filePath()))
                return false;
            continue;
        }
        if (!oldApk.exists() && !oldApk.isSymLink() && !oldSplits.exists() && !oldSplits.isSymLink()) continue;
        qWarning("APK storage: unsupported old layout for %s was left untouched",
                 qPrintable(entry.fileName()));
    }
    return true;
}

bool ApkStore::recordLaunch(const QString &package, QString *message)
{
    const QString apk = apkPath(package);
    const QFileInfo dir(appPath(package));
    if (apk.isEmpty() || dir.isSymLink() || !dir.isDir() || !QFileInfo(apk).isFile()) {
        *message = QObject::tr("Cannot record app use: installed app was not found.");
        return false;
    }
    const QString path = QDir(dir.filePath()).filePath(QStringLiteral(".launch-count"));
    quint64 count;
    if (!readLaunchCount(path, &count, message)) return false;
    QSaveFile file(path);
    const QByteArray value = QByteArray::number(count == std::numeric_limits<quint64>::max() ? count : count + 1);
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(value) != value.size() ||
        !file.commit()) {
        *message = QObject::tr("Could not save app usage: %1").arg(file.errorString());
        return false;
    }
    return true;
}

bool ApkStore::remove(const QString &package, QString *message)
{
    const QString apk = apkPath(package);
    const QString lockName = lockPath(package);
    if (apk.isEmpty() || lockName.isEmpty()) {
        *message = QObject::tr("Invalid app package.");
        return false;
    }
    QDir root(m_root);
    QLockFile lock(lockName);
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) {
        *message = QObject::tr("The app is running or its data is in use.");
        return false;
    }
    if (appStorageHasPendingUpdate(root.filePath(package))) {
        *message = QObject::tr("The app has an unfinished update.");
        return false;
    }
    const QFileInfo appDir(root.filePath(package));
    if (appDir.isSymLink() || !appDir.isDir() || !QFileInfo(apk).isFile()) {
        *message = QObject::tr("Installed app was not found.");
        return false;
    }
    const QString removed = QStringLiteral(".removed-") + QUuid::createUuid().toString();
    if (!root.rename(package, removed)) {
        *message = QObject::tr("Could not remove the app from the library.");
        return false;
    }
    const QString metadataPath = cachePath(m_root, package);
    if (!metadataPath.isEmpty() && (QFileInfo(metadataPath).exists() || QFileInfo(metadataPath).isSymLink()) &&
        !QFile::remove(metadataPath))
        qWarning("Could not remove the cached library metadata.");
    if (!QDir(root.filePath(removed)).removeRecursively()) {
        *message = QObject::tr("The app was removed from the library, but some data could not be deleted: %1")
                       .arg(root.filePath(removed));
        return false;
    }
    *message = QObject::tr("Removed %1 and its data.").arg(package);
    return true;
}

bool ApkStore::install(const QString &source, QString *message, QString *installedPackage)
{
    if (installedPackage) installedPackage->clear();
    qInfo("APK library import: stage=open");
    if (m_root.isEmpty()) {
        *message = QObject::tr("App storage is unavailable.");
        return false;
    }
    QFile input(source);
    if (!input.open(QIODevice::ReadOnly)) {
        *message = QObject::tr("Cannot open APK: %1").arg(input.errorString());
        return false;
    }
    if (!QDir().mkpath(m_root) || QFileInfo(m_root).isSymLink() ||
        !setSharedAppDirectoryPermissions(m_root)) {
        *message = QObject::tr("Cannot create the app storage directory.");
        return false;
    }
    qInfo("APK library import: stage=copy");
    QTemporaryFile copy(QDir(m_root).filePath(QStringLiteral(".import-XXXXXX")));
    if (!copy.open()) {
        *message = QObject::tr("Cannot create a temporary APK: %1").arg(copy.errorString());
        return false;
    }
    QByteArray buffer(65536, Qt::Uninitialized);
    for (;;) {
        const qint64 size = input.read(buffer.data(), buffer.size());
        if (size < 0) {
            *message = QObject::tr("Cannot read APK: %1").arg(input.errorString());
            return false;
        }
        if (!size) break;
        if (copy.write(buffer.constData(), size) != size) {
            *message = QObject::tr("Cannot copy APK: %1").arg(copy.errorString());
            return false;
        }
    }
    if (!copy.flush()) {
        *message = QObject::tr("Cannot save APK: %1").arg(copy.errorString());
        return false;
    }
    qInfo("APK library import: stage=inspect");
    const QJsonObject info = report(copy.fileName(), QString(), message);
    if (info.isEmpty()) return false;
    const QString package = info.value(QStringLiteral("package")).toString();
    if (!validPackage(package)) {
        *message = QObject::tr("The APK has an invalid package name.");
        return false;
    }
    if (!info.value(QStringLiteral("runnable")).toBool()) {
        *message = QObject::tr("This APK cannot be started: %1").arg(info.value(QStringLiteral("reason")).toString());
        return false;
    }
    qInfo("APK library import: stage=install");
    const QString lockName = lockPath(package);
    if (lockName.isEmpty()) {
        *message = QObject::tr("Invalid app package.");
        return false;
    }
    QLockFile lock(lockName);
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) {
        *message = QObject::tr("The app is running or its data is in use.");
        return false;
    }
    QDir root(m_root);
    if (!root.mkdir(package)) {
        *message = root.exists(package)
            ? QObject::tr("This app is already installed; updates are not supported yet.")
            : QObject::tr("Cannot create the app directory.");
        return false;
    }
    if (!setSharedAppDirectoryPermissions(root.filePath(package))) {
        root.rmdir(package);
        *message = QObject::tr("Cannot prepare the shared app directory.");
        return false;
    }
    const QString activeDir = QDir(appPath(package)).filePath(QStringLiteral("active"));
    if (!QDir().mkdir(activeDir) || !setSharedAppDirectoryPermissions(activeDir) ||
        !setSharedApkFilePermissions(copy.fileName()) || !copy.rename(apkPath(package))) {
        *message = QObject::tr("Cannot install APK: %1").arg(copy.errorString());
        QDir(appPath(package)).rmdir(QStringLiteral("active"));
        root.rmdir(package);
        return false;
    }
    copy.setAutoRemove(false);
    qInfo("APK library import: result=success");
    if (installedPackage) *installedPackage = package;
    *message = QObject::tr("Added %1 to the library. Compatibility is not guaranteed.").arg(package);
    return true;
}

bool ApkStore::permissions(const QString &package, QVariantList *names, QVariantList *maxSdk, QString *error) const
{
    return permissionsFromApk(package, apkPath(package), names, maxSdk, error);
}

bool ApkStore::permissionsFromApk(const QString &package, const QString &path, QVariantList *names,
                                   QVariantList *maxSdk, QString *error, const QString &splitDirectory)
{
    const QString splits = splitDirectory.isEmpty()
        ? QDir(QFileInfo(path).absolutePath()).filePath(QStringLiteral("splits"))
        : splitDirectory;
    const QFileInfo splitsInfo(splits);
    QString splitError;
    if (path.isEmpty() || !QFileInfo(path).isFile() || !validSplitDirectory(splits, &splitError) ||
        !names || !maxSdk || !error) {
        if (error) *error = QObject::tr("Cannot inspect the app's permissions.");
        return false;
    }
    const QJsonObject info = report(path, splitsInfo.isDir() ? splits : QString(), error);
    if (info.value(QStringLiteral("package")).toString() != package ||
        !info.value(QStringLiteral("permissions")).isArray() ||
        !info.value(QStringLiteral("permissionMaxSdk")).isArray()) {
        if (error->isEmpty()) *error = QObject::tr("Cannot inspect the app's permissions.");
        return false;
    }
    *names = info.value(QStringLiteral("permissions")).toArray().toVariantList();
    *maxSdk = info.value(QStringLiteral("permissionMaxSdk")).toArray().toVariantList();
    return true;
}

QVariantList ApkStore::apps(const QString &onlyPackage) const
{
    QVariantList result;
    if (m_root.isEmpty()) return result;
    const QDir root(m_root);
    for (const QFileInfo &dir : root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name)) {
        const QString package = dir.fileName();
        if (!onlyPackage.isEmpty() && package != onlyPackage) continue;
        const QString path = apkPath(package);
        const QFileInfo apkInfo(path);
        if (path.isEmpty() || !apkInfo.isFile() || apkInfo.isSymLink()) continue;
        const QString splitsPath = QDir(QFileInfo(path).absolutePath()).filePath(QStringLiteral("splits"));
        const QFileInfo splitsInfo(splitsPath);
        QString splitError;
        if (!validSplitDirectory(splitsPath, &splitError)) {
            qWarning().noquote() << "Installed app split set is unsafe:" << splitError;
            continue;
        }
        const bool hasSplits = splitsInfo.isDir();
        const QJsonObject identity = cacheIdentity(path, splitsPath, hasSplits);
        const QString metadataPath = cachePath(m_root, package);
        QVariantMap app;
        if (!readCachedApp(metadataPath, package, identity, &app)) {
            QString error;
            const QJsonObject info = report(path, hasSplits ? splitsPath : QString(), &error);
            if (info.isEmpty() || info.value(QStringLiteral("package")).toString() != package) {
                qWarning("Cannot inspect installed APK: %s", qPrintable(error));
                continue;
            }
            app.insert(QStringLiteral("package"), package);
            const QString label = info.value(QStringLiteral("label")).toString();
            app.insert(QStringLiteral("label"), label.isEmpty() ? package : label);
            app.insert(QStringLiteral("displayLabel"), label);
            app.insert(QStringLiteral("versionName"), info.value(QStringLiteral("versionName")).toString());
            app.insert(QStringLiteral("versionCode"), info.value(QStringLiteral("versionCode")).toInt());
            app.insert(QStringLiteral("minSdk"), info.value(QStringLiteral("minSdk")).toInt());
            app.insert(QStringLiteral("targetSdk"), info.value(QStringLiteral("targetSdk")).toInt());
            app.insert(QStringLiteral("permissions"), info.value(QStringLiteral("permissions")).toArray().toVariantList());
            app.insert(QStringLiteral("permissionMaxSdk"), info.value(QStringLiteral("permissionMaxSdk")).toArray().toVariantList());
            uint8_t *icon = nullptr;
            size_t iconSize = 0;
            const QByteArray apk = path.toUtf8();
            const QByteArray splits = splitsPath.toUtf8();
            const bool hasIcon = hasSplits
                ? megler_apk_icon_splits(apk.constData(), splits.constData(), &icon, &iconSize)
                : megler_apk_icon(apk.constData(), &icon, &iconSize);
            if (hasIcon && icon && iconSize > 0 &&
                iconSize <= static_cast<size_t>(std::numeric_limits<int>::max())) {
                const QByteArray bytes(reinterpret_cast<const char *>(icon), static_cast<int>(iconSize));
                const QByteArray mime = bytes.startsWith("\x89PNG") ? "image/png" : "image/webp";
                app.insert(QStringLiteral("icon"), QString::fromLatin1("data:" + mime + ";base64," + bytes.toBase64()));
            }
            if (icon) megler_free(icon);
            if (!identity.isEmpty() && identity == cacheIdentity(path, splitsPath, hasSplits))
                writeCachedApp(metadataPath, identity, app);
        }
        app.insert(QStringLiteral("apkBytes"), apkInfo.size());
        quint64 count = 0;
        QString usageError;
        if (!readLaunchCount(QDir(dir.filePath()).filePath(QStringLiteral(".launch-count")), &count, &usageError))
            qWarning("%s", qPrintable(usageError));
        app.insert(QStringLiteral("launchCount"), QVariant::fromValue(count));
        result.append(app);
    }
    std::sort(result.begin(), result.end(), [](const QVariant &left, const QVariant &right) {
        const QVariantMap a = left.toMap();
        const QVariantMap b = right.toMap();
        const int order = QString::localeAwareCompare(a.value(QStringLiteral("label")).toString().toCaseFolded(),
                                                       b.value(QStringLiteral("label")).toString().toCaseFolded());
        return order != 0 ? order < 0 : a.value(QStringLiteral("package")).toString() < b.value(QStringLiteral("package")).toString();
    });
    return result;
}
