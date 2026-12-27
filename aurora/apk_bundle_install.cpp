#include "application_executables.h"
#include "apk_bundle_install.h"
#include "worker_process.h"

#include "apk_store.h"
#include "app_expansion_publication.h"
#include "app_storage_lock.h"
#include "app_storage_permissions.h"
#include "install_request_commit.h"
#include "install_request_snapshot.h"
#include "standalone_update_guard.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QLockFile>
#include <QTemporaryDir>
#include <QThread>
#include <QSaveFile>
#include <QTimer>
#include <QUuid>

#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifndef MFD_CLOEXEC
#define MFD_CLOEXEC 0x0001U
#define MFD_ALLOW_SEALING 0x0002U
#endif
#ifndef F_ADD_SEALS
#define F_ADD_SEALS 1033
#define F_SEAL_SEAL 0x0001
#define F_SEAL_SHRINK 0x0002
#define F_SEAL_GROW 0x0004
#define F_SEAL_WRITE 0x0008
#endif

namespace {
int makeSealedSnapshot(const QString &path)
{
#if defined(SYS_memfd_create)
    const QByteArray encodedPath = QFile::encodeName(path);
    const int input = open(encodedPath.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    struct stat before, after;
    if (input < 0 || fstat(input, &before) != 0 || !S_ISREG(before.st_mode) ||
        before.st_size <= 0 || before.st_size > 512ll * 1024 * 1024) {
        if (input >= 0) close(input);
        return -1;
    }
    const int output = static_cast<int>(syscall(
        SYS_memfd_create, "android-compatibility-layer-bundle-update", MFD_CLOEXEC | MFD_ALLOW_SEALING));
    if (output < 0) {
        close(input);
        return -1;
    }
    char buffer[65536];
    off_t copied = 0;
    bool ok = true;
    while (copied < before.st_size) {
        const ssize_t count = read(input, buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0 || count > before.st_size - copied) { ok = false; break; }
        for (ssize_t offset = 0; offset < count;) {
            const ssize_t written = write(output, buffer + offset, static_cast<size_t>(count - offset));
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) { ok = false; break; }
            offset += written;
        }
        if (!ok) break;
        copied += count;
    }
    if (!ok || copied != before.st_size || fstat(input, &after) != 0 ||
        before.st_dev != after.st_dev || before.st_ino != after.st_ino ||
        before.st_size != after.st_size || before.st_mtim.tv_sec != after.st_mtim.tv_sec ||
        before.st_mtim.tv_nsec != after.st_mtim.tv_nsec || lseek(output, 0, SEEK_SET) != 0 ||
        fcntl(output, F_ADD_SEALS, F_SEAL_SEAL | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE) != 0) {
        close(output);
        close(input);
        return -1;
    }
    close(input);
    return output;
#else
    Q_UNUSED(path);
    return -1;
#endif
}

void invalidateRpmCache(const QString &appPath)
{
    const QString cachePath = QDir(appPath).filePath(QStringLiteral("standalone-rpm"));
    const QFileInfo cacheInfo(cachePath);
    if (!cacheInfo.exists()) return;
    if (cacheInfo.isSymLink() || !cacheInfo.isDir()) {
        qWarning("Could not safely invalidate the standalone RPM cache.");
        return;
    }
    QDir cache(cachePath);
    for (const QString &name : cache.entryList({QStringLiteral("*.rpm"),
                                                QStringLiteral(".rpm-cache.json")},
                                               QDir::Files | QDir::Hidden | QDir::NoSymLinks)) {
        if (!QFile::remove(cache.filePath(name)))
            qWarning("Could not remove an obsolete standalone RPM cache file.");
    }
}

class BundleSnapshotThread : public QThread
{
public:
    QString source, destination, extension, error;
    QByteArray fingerprint;
    void run() override
    {
        InstallRequestSnapshot snapshot;
        const QFileInfo file(source);
        std::string why;
        if (!snapshot.capture(file.absolutePath().toUtf8().toStdString(),
                              source.toUtf8().toStdString(),
                              ("handoff." + extension).toUtf8().toStdString(),
                              512u * 1024 * 1024, &why, true)) {
            error = QString::fromStdString(why);
            return;
        }
        QFile input(QString::fromStdString(snapshot.path()));
        QSaveFile output(destination);
        if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly)) {
            error = QObject::tr("Cannot prepare the shared APK bundle.");
            return;
        }
        char buffer[65536];
        QCryptographicHash hash(QCryptographicHash::Sha256);
        for (;;) {
            const qint64 n = input.read(buffer, sizeof(buffer));
            if (n < 0 || (n > 0 && output.write(buffer, n) != n)) {
                error = QObject::tr("Cannot copy the shared APK bundle.");
                return;
            }
            if (!n) break;
            hash.addData(buffer, static_cast<int>(n));
        }
        if (!output.commit()) error = QObject::tr("Cannot save the shared APK bundle.");
        else fingerprint = hash.result().toHex();
    }
};

class BundleUpdatePrepareWorker : public QThread
{
public:
    BundleUpdatePrepareWorker(InstallRequestCommit *commit, const QString &rpmPath,
                              const QDir &staging, int expansionCount)
        : m_commit(commit), m_rpmPath(rpmPath), m_staging(staging), m_expansionCount(expansionCount) {}
    bool prepared = false;
    bool versionRejected = false;
    QString error;
protected:
    void run() override
    {
        prepared = m_commit->prepareStandaloneUpdate(
            &error, &versionRejected, m_rpmPath, m_staging.filePath(QStringLiteral("splits")),
            m_staging.filePath(QStringLiteral("data")), m_expansionCount);
    }
private:
    InstallRequestCommit *m_commit;
    QString m_rpmPath;
    QDir m_staging;
    int m_expansionCount;
};
}

ApkBundleInstall::ApkBundleInstall(const QString &storeRoot, const QString &androidRoot, int densityDpi,
                                   const QString &languages, QObject *parent)
    : QObject(parent), m_storeRoot(storeRoot), m_androidRoot(androidRoot),
      m_densityDpi(densityDpi > 0 ? densityDpi : 160), m_languages(languages),
      m_temporaryDirectory(nullptr), m_process(nullptr),
      m_updateGuard([storeRoot](const QString &package, const QString &apk, QString *error, bool *rejected) {
          return StandaloneUpdateGuard::checkCurrentWithInstalled(storeRoot, package, apk, error, rejected);
      })
{
}

ApkBundleInstall::~ApkBundleInstall()
{
    if (m_snapshotWorker) {
        m_snapshotWorker->wait();
        delete m_snapshotWorker;
    }
    if (m_commitWorker) {
        m_commitWorker->wait();
        delete m_commitWorker;
    }
    if (m_commit) {
        m_commit->cancel();
        m_commit->wait();
        delete m_commit;
    }
    if (m_snapshotFd >= 0) close(m_snapshotFd);
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->kill();
        m_process->waitForFinished();
    }
    delete m_temporaryDirectory;
}

bool ApkBundleInstall::start(const QString &path, QString *error, bool storeHandoff,
                             const QString &expectedPackage)
{
    if (error) error->clear();
    if (busy() || m_storeRoot.isEmpty() || m_androidRoot.isEmpty()) {
        if (error) *error = tr("Bundle installation is unavailable or busy.");
        return false;
    }
    m_updating = false;
    m_cancelRequested = false;
    m_standaloneState = StandaloneState::None;
    m_expectedPackage = expectedPackage;

    const QFileInfo source(path);
    const QString suffix = source.suffix().toLower();
    if ((storeHandoff && suffix != QLatin1String("apks") && suffix != QLatin1String("xapk")) ||
        (suffix != QLatin1String("apks") && suffix != QLatin1String("xapk"))) {
        if (error) *error = tr("Only .apks and .xapk bundles are supported.");
        return false;
    }
    if (!source.isFile() || !source.isReadable()) {
        if (error) *error = tr("Cannot read the selected APK bundle.");
        return false;
    }
    if (!QDir().mkpath(m_storeRoot) || QFileInfo(m_storeRoot).isSymLink() ||
        !setSharedAppDirectoryPermissions(m_storeRoot)) {
        if (error) *error = tr("Cannot create the app storage directory.");
        return false;
    }

    m_temporaryDirectory = new QTemporaryDir(QDir(m_storeRoot).filePath(QStringLiteral(".bundle-XXXXXX")));
    if (!m_temporaryDirectory->isValid()) {
        delete m_temporaryDirectory;
        m_temporaryDirectory = nullptr;
        if (error) *error = tr("Cannot create temporary storage for the APK bundle.");
        return false;
    }

    const QDir staging(m_temporaryDirectory->path());
    const QString dataPath = staging.filePath(QStringLiteral("data"));
    if (!QDir().mkpath(dataPath)) {
        delete m_temporaryDirectory;
        m_temporaryDirectory = nullptr;
        if (error) *error = tr("Cannot create temporary app data storage.");
        return false;
    }

    if (storeHandoff) {
        m_storeHandoff = true;
        m_storeSourceName = QStringLiteral(".store-source.%1").arg(suffix);
        BundleSnapshotThread *worker = new BundleSnapshotThread;
        worker->source = source.absoluteFilePath();
        worker->extension = suffix;
        worker->destination = staging.filePath(m_storeSourceName);
        m_snapshotWorker = worker;
        connect(worker, &QThread::finished, this, [this, worker]() {
            m_snapshotWorker = nullptr;
            const QString error = worker->error;
            const QString source = worker->destination;
            const QString extension = worker->extension;
            m_fingerprint = worker->fingerprint;
            worker->deleteLater();
            if (m_cancelRequested) {
                finish(false, tr("Installation was canceled."));
                return;
            }
            if (!error.isEmpty()) {
                finish(false, error);
                return;
            }
            startImporter(source, extension, true);
        });
        worker->start();
        return true;
    }
    startImporter(source.absoluteFilePath(), suffix, false);
    return true;
}

void ApkBundleInstall::startImporter(const QString &source, const QString &suffix, bool storeHandoff)
{
    const QDir staging(m_temporaryDirectory->path());
    const QString dataPath = staging.filePath(QStringLiteral("data"));
    QStringList arguments;
    const QString mode = storeHandoff && suffix == QLatin1String("xapk")
        ? QStringLiteral("--unpack-store-xapk")
        : storeHandoff ? QStringLiteral("--unpack-store-bundle") : QStringLiteral("--unpack-bundle");
    arguments << mode
              << m_androidRoot
              << dataPath
              << source
              << staging.filePath(QStringLiteral(".bundle-input.%1").arg(suffix))
              << staging.filePath(QStringLiteral("base.apk"))
              << staging.filePath(QStringLiteral("splits"))
              << QString::number(m_densityDpi)
              << m_languages;

    m_process = new WorkerProcess(this);
    connect(m_process, &WorkerProcess::finished,
            this, &ApkBundleInstall::processFinished);
    connect(m_process, &WorkerProcess::errorOccurred, this, [this](QProcess::ProcessError processError) {
        if (processError == QProcess::FailedToStart && m_process)
            finish(false, tr("Could not start the APK bundle importer: %1").arg(m_process->errorString()));
    });
    if (storeHandoff) {
        WorkerProcess *process = m_process;
        QTimer::singleShot(10 * 60 * 1000, process, [process]() {
            if (process->state() != QProcess::NotRunning) {
                qWarning("Store APK bundle importer timed out.");
                process->kill();
            }
        });
    }
    m_process->start(ApplicationExecutables::worker(), arguments);
}

void ApkBundleInstall::processFinished(int exitCode, QProcess::ExitStatus status)
{
    WorkerProcess *process = m_process;
    if (!process) return;
    const QByteArray output = process->readAllStandardOutput();
    const QString diagnostic = QString::fromUtf8(process->readAllStandardError()).trimmed();
    m_process = nullptr;
    process->deleteLater();

    if (m_cancelRequested) {
        finish(false, tr("Installation was canceled."));
        return;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(output, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        const QString detail = diagnostic.isEmpty() ? QString() : tr(" %1").arg(diagnostic);
        finish(false, tr("The APK bundle importer returned an invalid result.%1").arg(detail));
        return;
    }
    const QJsonObject result = document.object();
    if (!result.value(QStringLiteral("ok")).toBool()) {
        QString error = result.value(QStringLiteral("error")).toString();
        if (error.isEmpty()) error = tr("The APK bundle could not be imported.");
        finish(false, error);
        return;
    }
    if (status != QProcess::NormalExit || exitCode != 0) {
        finish(false, diagnostic.isEmpty() ? tr("The APK bundle importer exited unexpectedly.") : diagnostic);
        return;
    }

    const QJsonArray expansions = result.value(QStringLiteral("expansions")).toArray();
    for (const QJsonValue &item : expansions) {
        if (item.toObject().value(QStringLiteral("to")).toString().isEmpty()) {
            finish(false, tr("An XAPK expansion file could not be placed safely."));
            return;
        }
    }
    const QString package = result.value(QStringLiteral("package")).toString();
    if (!m_expectedPackage.isEmpty() && package != m_expectedPackage) {
        finish(false, tr("The downloaded app package does not match the requested package."));
        return;
    }
    const ApkStore store(m_storeRoot);
    const QString apk = store.apkPath(package);
    const QDir staging(m_temporaryDirectory->path());
    if (m_storeHandoff && !QFile::remove(staging.filePath(m_storeSourceName))) {
        finish(false, tr("Could not remove the temporary APK bundle copy."));
        return;
    }
    const QFileInfo stagedData(staging.filePath(QStringLiteral("data")));
    const QFileInfo stagedApk(staging.filePath(QStringLiteral("base.apk")));
    const QFileInfo stagedSplits(staging.filePath(QStringLiteral("splits")));
    const QFileInfo appInfo(store.appPath(package));
    const QFileInfo activeInfo(QFileInfo(apk).absolutePath());
    const QFileInfo legacyApk(QDir(store.appPath(package)).filePath(QStringLiteral("base.apk")));
    const QFileInfo legacySplits(QDir(store.appPath(package)).filePath(QStringLiteral("splits")));
    const bool inherit = result.value(QStringLiteral("inheritSplits")).toBool();
    if (apk.isEmpty() || (inherit ? (!m_storeHandoff || stagedApk.exists() || !activeInfo.isDir())
                                  : !stagedApk.isFile()) || stagedApk.isSymLink() ||
        !stagedSplits.isDir() || stagedSplits.isSymLink() ||
        !ApkStore::validSplitDirectory(stagedSplits.absoluteFilePath(), nullptr) ||
        !stagedData.isDir() || stagedData.isSymLink() ||
        ((appInfo.exists() || appInfo.isSymLink()) && (appInfo.isSymLink() || !appInfo.isDir())) ||
        (!activeInfo.exists() && (legacyApk.exists() || legacyApk.isSymLink() ||
                                  legacySplits.exists() || legacySplits.isSymLink())) ||
        (activeInfo.isSymLink() || (activeInfo.exists() &&
         (!activeInfo.isDir() || QFileInfo(apk).isSymLink() || !QFileInfo(apk).isFile())))) {
        finish(false, tr("The imported bundle has an invalid app package or is incomplete."));
        return;
    }

    m_package = package;
    m_updating = activeInfo.isDir();
    m_inheritSplits = inherit;
    m_version = quint32(result.value(QStringLiteral("versionCode")).toInt());
    m_expansionCount = expansions.size();
    const int splitCount = result.value(QStringLiteral("splits")).toArray().size();
    if (m_storeHandoff && !inherit && splitCount > 0)
        qInfo("APK session: staged %d split APKs for %s.", splitCount, qPrintable(package));
    m_prompting = true;
    emit confirmationRequested(package, package, m_version);
}

void ApkBundleInstall::cancel()
{
    if (!busy() || m_cancelRequested) return;
    m_cancelRequested = true;
    if (m_standaloneState == StandaloneState::Building) {
        emit standaloneRpmCanceled();
        return;
    }
    if (m_standaloneState == StandaloneState::Waiting) {
        finish(false, tr("The request was canceled, but the APK remains blocked because the RPM may still be installed."));
        return;
    }
    if (m_standaloneState == StandaloneState::Preparing && m_commit) {
        m_commit->cancel();
        return;
    }
    if (m_process && m_process->state() != QProcess::NotRunning)
        m_process->kill();
    else if (!m_snapshotWorker)
        finish(false, tr("Installation was canceled."));
}

void ApkBundleInstall::decision(bool accepted)
{
    if (!m_prompting || !m_temporaryDirectory) return;
    m_prompting = false;
    if (!accepted) {
        finish(false, tr("Bundle import was declined."));
        return;
    }
    const QString package = m_package;
    const ApkStore store(m_storeRoot);
    if (m_inheritSplits) {
        QString error;
        const bool installed = store.addSplits(package, m_version,
            QDir(m_temporaryDirectory->path()).filePath(QStringLiteral("splits")), &error);
        finish(installed, installed ? tr("Added APK components to %1.").arg(package) : error);
        return;
    }
    const QString apk = store.apkPath(package);
    QLockFile lock(store.lockPath(package));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) {
        finish(false, tr("The app is running or its data is in use."));
        return;
    }
    const QString appPath = store.appPath(package);
    const QFileInfo appInfo(appPath);
    const QString activePath = QDir(appPath).filePath(QStringLiteral("active"));
    const QFileInfo activeInfo(activePath);
    const QFileInfo legacyApk(QDir(appPath).filePath(QStringLiteral("base.apk")));
    const QFileInfo legacySplits(QDir(appPath).filePath(QStringLiteral("splits")));
    if (((appInfo.exists() || appInfo.isSymLink()) && (appInfo.isSymLink() || !appInfo.isDir())) ||
        (!activeInfo.exists() && (legacyApk.exists() || legacyApk.isSymLink() ||
                                  legacySplits.exists() || legacySplits.isSymLink())) ||
        activeInfo.isSymLink() || (activeInfo.exists() && !activeInfo.isDir())) {
        finish(false, tr("The installed APK set cannot be replaced safely."));
        return;
    }
    if (appInfo.isDir() && appStorageHasPendingUpdate(appPath)) {
        finish(false, tr("The app has an unfinished update."));
        return;
    }
    const bool updating = activeInfo.isDir();
    if (updating != m_updating) {
        finish(false, tr("The app library changed while the APK bundle was being prepared."));
        return;
    }
    if (updating && (QFileInfo(apk).isSymLink() || !QFileInfo(apk).isFile() ||
        !ApkStore::validSplitDirectory(QDir(activePath).filePath(QStringLiteral("splits")), nullptr))) {
        finish(false, tr("The installed APK set cannot be replaced safely."));
        return;
    }
    QString updateError;
    bool versionRejected = false;
    const QString candidateApk = QDir(m_temporaryDirectory->path()).filePath(QStringLiteral("base.apk"));
    if (updating && (!m_updateGuard || !m_updateGuard(package, candidateApk, &updateError, &versionRejected))) {
        if (versionRejected) {
            if (updateError.isEmpty()) updateError = tr("The APK update is unavailable.");
            emit versionBlocked(updateError);
            finish(false, updateError);
            return;
        }
        QString preparationError;
        bool preparationVersionRejected = false;
        if (!StandaloneUpdateGuard::checkCanPrepareWithInstalled(
                m_storeRoot, package, candidateApk, &preparationError, &preparationVersionRejected)) {
            if (preparationError.isEmpty()) preparationError = tr("The APK update is unavailable.");
            if (preparationVersionRejected) emit versionBlocked(preparationError);
            finish(false, preparationError);
            return;
        }
        m_snapshotFd = makeSealedSnapshot(candidateApk);
        if (m_snapshotFd < 0) {
            finish(false, tr("Cannot create a sealed snapshot of the APK bundle base."));
            return;
        }
        m_standaloneState = StandaloneState::Building;
        emit standaloneRpmRequested(package, m_snapshotFd,
            QDir(m_temporaryDirectory->path()).filePath(QStringLiteral("splits")));
        return;
    }
    const QDir staging(m_temporaryDirectory->path());
    const QString stagedData = staging.filePath(QStringLiteral("data"));
    const bool createdAppDirectory = !appInfo.exists();
    if (!updating && !QDir().mkpath(appPath)) {
        if (createdAppDirectory) QDir(m_storeRoot).rmdir(package);
        finish(false, tr("Cannot create the app library entry."));
        return;
    }
    if (!setSharedAppDirectoryPermissions(appPath) ||
        (updating && !setSharedAppDirectoryPermissions(activePath))) {
        if (createdAppDirectory) QDir(m_storeRoot).rmdir(package);
        finish(false, tr("Cannot prepare the shared APK directory."));
        return;
    }
    const QString stagedName = QStringLiteral(".active-") + QUuid::createUuid().toString();
    const QString stagedSet = QDir(appPath).filePath(stagedName);
    auto rollback = [&]() {
        QDir(stagedSet).removeRecursively();
        if (createdAppDirectory && !QDir(m_storeRoot).rmdir(package))
            qWarning("Could not remove the empty app library entry after a failed installation.");
    };
    if (!QDir().mkdir(stagedSet) || !setSharedAppDirectoryPermissions(stagedSet)) {
        rollback();
        finish(false, tr("Cannot stage the APK bundle safely."));
        return;
    }
    const QString stagedBase = QDir(stagedSet).filePath(QStringLiteral("base.apk"));
    const QString stagedSplits = QDir(stagedSet).filePath(QStringLiteral("splits"));
    if (!QFile::rename(staging.filePath(QStringLiteral("base.apk")), stagedBase) ||
        !QDir().rename(staging.filePath(QStringLiteral("splits")), stagedSplits) ||
        !setSharedApkFilePermissions(stagedBase) ||
        !setSharedAppDirectoryPermissions(stagedSplits)) {
        rollback();
        finish(false, tr("Cannot stage the complete APK bundle."));
        return;
    }
    for (const QFileInfo &split : QDir(stagedSplits).entryInfoList(
             QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::Name)) {
        if (!setSharedApkFilePermissions(split.filePath())) {
            rollback();
            finish(false, tr("Cannot prepare a shared APK split."));
            return;
        }
    }
    const QByteArray appPathBytes = QFile::encodeName(appPath);
    const QByteArray stagedNameBytes = QFile::encodeName(stagedName);
    const int appDir = open(appPathBytes.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (appDir < 0) {
        rollback();
        finish(false, tr("Cannot open the app library entry safely."));
        return;
    }
    ExpansionPublication expansions;
    QString expansionError;
    if (!expansions.prepare(stagedData, package, appDir, &expansionError, m_expansionCount)) {
        expansions.discard();
        close(appDir);
        rollback();
        finish(false, expansionError);
        return;
    }
#if defined(SYS_renameat2)
    const unsigned exchange = 2;
    const long published = updating
        ? syscall(SYS_renameat2, appDir, stagedNameBytes.constData(), appDir, "active", exchange)
        : syscall(SYS_renameat2, appDir, stagedNameBytes.constData(), appDir, "active", 1);
    const int rootDir = updating ? -1 : open(QFile::encodeName(m_storeRoot).constData(),
        O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    const bool durable = published == 0 && fsync(appDir) == 0 &&
        (updating || (rootDir >= 0 && fsync(rootDir) == 0));
    if (rootDir >= 0) close(rootDir);
    if (!durable) {
        if (published == 0) {
            const bool restored = updating
                ? syscall(SYS_renameat2, appDir, stagedNameBytes.constData(), appDir, "active", exchange) == 0
                : renameat(appDir, "active", appDir, stagedNameBytes.constData()) == 0;
            if (!restored) {
                expansions.commit();
                if (updating) invalidateRpmCache(appPath);
                close(appDir);
                finish(false, tr("The APK bundle rollback failed; both APK sets were preserved. Check the app library."));
                return;
            } else if (fsync(appDir) != 0)
                qWarning("APK bundle publication rollback could not be durably confirmed.");
        }
        expansions.discard();
        close(appDir);
        rollback();
        finish(false, tr("The APK bundle could not be published atomically."));
        return;
    }
    expansions.commit();
    qInfo("APK bundle: shared expansion files added: %d; existing kept: %d",
          expansions.addedCount(), expansions.keptCount());
    if (updating) {
        if (!QDir(stagedSet).removeRecursively())
            qWarning("APK bundle updated, but its previous version could not be fully removed.");
        invalidateRpmCache(appPath);
    }
    close(appDir);
#else
    expansions.discard();
    close(appDir);
    rollback();
    finish(false, tr("This platform cannot atomically replace an APK bundle."));
    return;
#endif
    delete m_temporaryDirectory;
    m_temporaryDirectory = nullptr;
    finish(true, updating
        ? tr("Updated %1 from a split APK bundle. Compatibility is not guaranteed.").arg(package)
        : tr("Added %1 from a split APK bundle to the library. Compatibility is not guaranteed.").arg(package));
}

void ApkBundleInstall::standaloneRpmBuilt(const QString &path)
{
    if (!m_temporaryDirectory || m_standaloneState != StandaloneState::Building) return;
    if (path.isEmpty() || m_snapshotFd < 0) {
        standaloneRpmFailed(tr("Could not create the standalone RPM."));
        return;
    }
    m_standaloneRpmPath = path;
    m_standaloneState = StandaloneState::Preparing;
    m_commit = new InstallRequestCommit(
        QStringLiteral("/proc/self/fd/") + QString::number(m_snapshotFd),
        m_storeRoot, m_package, true);
    connect(m_commit, &QThread::finished, this, &ApkBundleInstall::standaloneBaseStaged);
    m_commit->start();
}

void ApkBundleInstall::standaloneBaseStaged()
{
    if (m_standaloneState != StandaloneState::Preparing || !m_commit) return;
    if (!m_commit->error().isEmpty()) {
        const QString error = m_commit->error();
        delete m_commit;
        m_commit = nullptr;
        standaloneRpmFailed(error);
        return;
    }
    auto *worker = new BundleUpdatePrepareWorker(m_commit, m_standaloneRpmPath,
        QDir(m_temporaryDirectory->path()), m_expansionCount);
    m_commitWorker = worker;
    connect(worker, &QThread::finished, this, &ApkBundleInstall::standaloneUpdatePrepared);
    worker->start();
}

void ApkBundleInstall::standaloneUpdatePrepared()
{
    auto *worker = static_cast<BundleUpdatePrepareWorker *>(m_commitWorker);
    m_commitWorker = nullptr;
    if (!worker) return;
    const bool prepared = worker->prepared;
    const QString error = worker->error;
    const bool versionRejected = worker->versionRejected;
    worker->deleteLater();
    delete m_commit;
    m_commit = nullptr;
    close(m_snapshotFd);
    m_snapshotFd = -1;
    if (m_cancelRequested || !prepared) {
        QString message = m_cancelRequested ? tr("Installation was canceled.")
            : error.isEmpty() ? tr("Could not stage the APK bundle update.") : error;
        if (prepared) {
            QString cleanupError;
            if (!InstallRequestCommit::cancelStandaloneUpdateBeforeHandoff(m_storeRoot, m_package, &cleanupError))
                message += QLatin1Char(' ') + cleanupError;
        }
        if (versionRejected) emit versionBlocked(message);
        emit standaloneRpmDiscard(m_standaloneRpmPath);
        m_standaloneRpmPath.clear();
        finish(false, message);
        return;
    }
    m_standaloneState = StandaloneState::Waiting;
    emit standaloneRpmDiscard(m_standaloneRpmPath);
    m_standaloneRpmPath.clear();
    delete m_temporaryDirectory;
    m_temporaryDirectory = nullptr;
    emit standaloneRpmReady(m_package, QDir(m_storeRoot).filePath(
        m_package + QStringLiteral("/.standalone-update/update.rpm")));
}

void ApkBundleInstall::standaloneRpmFailed(const QString &message)
{
    if (m_standaloneState == StandaloneState::None) return;
    if (m_commit && (m_commit->isRunning() || m_commitWorker)) {
        m_commit->cancel();
        return;
    }
    if (m_snapshotFd >= 0) {
        close(m_snapshotFd);
        m_snapshotFd = -1;
    }
    delete m_commit;
    m_commit = nullptr;
    if (!m_standaloneRpmPath.isEmpty()) emit standaloneRpmDiscard(m_standaloneRpmPath);
    m_standaloneRpmPath.clear();
    finish(false, message);
}

void ApkBundleInstall::standaloneRpmPublished(const QString &package)
{
    if (m_standaloneState != StandaloneState::Waiting || package != m_package) return;
    finish(true, tr("Updated %1 from a split APK bundle. Compatibility is not guaranteed.").arg(package));
}

bool ApkBundleInstall::waitingForStandaloneRpm(const QString &package) const
{
    return m_standaloneState == StandaloneState::Waiting && package == m_package;
}

bool ApkBundleInstall::standaloneRpmHandoffFailed(const QString &message)
{
    if (m_standaloneState != StandaloneState::Waiting) return false;
    QString cancelError;
    const bool canceled = InstallRequestCommit::cancelStandaloneUpdateBeforeHandoff(
        m_storeRoot, m_package, &cancelError);
    finish(false, canceled ? message : message + QLatin1Char(' ') + cancelError);
    return canceled;
}

bool ApkBundleInstall::standaloneRpmWaitTimedOut(const QString &package, const QString &message)
{
    if (m_standaloneState != StandaloneState::Waiting || package != m_package) return false;
    finish(false, message);
    return true;
}

void ApkBundleInstall::unavailable()
{
    if (m_prompting) finish(false, tr("The confirmation window is unavailable."));
}

void ApkBundleInstall::finish(bool installed, const QString &message)
{
    const QString package = installed ? m_package : QString();
    const QByteArray fingerprint = installed ? m_fingerprint : QByteArray();
    const bool allowAutomaticRpm = !m_inheritSplits && m_standaloneState != StandaloneState::Waiting;
    if (m_process) {
        m_process->disconnect(this);
        m_process->deleteLater();
        m_process = nullptr;
    }
    if (m_snapshotFd >= 0) {
        close(m_snapshotFd);
        m_snapshotFd = -1;
    }
    delete m_temporaryDirectory;
    m_temporaryDirectory = nullptr;
    m_prompting = false;
    m_storeHandoff = false;
    m_inheritSplits = false;
    m_expansionCount = 0;
    m_updating = false;
    m_cancelRequested = false;
    m_standaloneState = StandaloneState::None;
    m_standaloneRpmPath.clear();
    m_storeSourceName.clear();
    m_package.clear();
    m_expectedPackage.clear();
    m_fingerprint.clear();
    emit finished(installed, message, package, fingerprint, allowAutomaticRpm);
}
