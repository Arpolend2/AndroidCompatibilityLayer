#include "../install_request_commit.h"
#include "../app_storage_lock.h"
#include "../standalone_update_guard.h"
#include "../../core/src/apk/mg_apk.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QTemporaryDir>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <sys/stat.h>

extern "C" bool mg_apk_read_info(const char *path, mg_apk_info *info)
{
    QFile apk(QString::fromLocal8Bit(path));
    if (!apk.open(QIODevice::ReadOnly)) return false;
    const QByteArray bytes = apk.readAll();
    if (bytes != "version-1" && bytes != "version-2" && bytes != "version-3") return false;
    std::memset(info, 0, sizeof(*info));
    std::strcpy(info->package, "org.example.version");
    std::strcpy(info->version_name, "1.0");
    info->version_code = bytes.at(bytes.size() - 1) - '0';
    return true;
}

static void check(bool ok, const char *description)
{
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", description);
        std::exit(1);
    }
}

int main()
{
    QTemporaryDir directory;
    check(directory.isValid(), "temporary directory");
    const QString source = directory.path() + QStringLiteral("/source.apk");
    QFile input(source);
    check(input.open(QIODevice::WriteOnly) && input.write("approved") == 8, "source created");
    input.close();
    const QString root = directory.path() + QStringLiteral("/store");
    const QString versionApp = root + QStringLiteral("/org.example.version/active");
    const QString versionSource = directory.path() + QStringLiteral("/version.apk");
    check(QDir().mkpath(versionApp), "create version comparison fixture");
    QFile installedVersion(versionApp + QStringLiteral("/base.apk"));
    QFile candidateVersion(versionSource);
    check(installedVersion.open(QIODevice::WriteOnly) && installedVersion.write("version-2") == 9,
          "write installed APK version");
    installedVersion.close();
    QString versionError;
    bool rejectedVersion = false;
    for (int version = 1; version <= 3; ++version) {
        const QByteArray bytes = QByteArray("version-") + QByteArray::number(version);
        check(candidateVersion.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
              candidateVersion.write(bytes) == bytes.size(), "write candidate APK version");
        candidateVersion.close();
        const bool allowed = StandaloneUpdateGuard::checkApkUpgrade(
            root, QStringLiteral("org.example.version"), versionSource, &versionError, &rejectedVersion);
        check((version == 3 && allowed && !rejectedVersion) ||
              (version < 3 && !allowed && rejectedVersion &&
               versionError == (version == 2 ? QObject::tr("The same version of this app is already installed.")
                                             : QObject::tr("A newer version of this app is already installed."))),
              "only a newer APK version is accepted");
    }
    check(candidateVersion.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
          candidateVersion.write("invalid") == 7, "write invalid candidate version");
    candidateVersion.close();
    check(!StandaloneUpdateGuard::checkApkUpgrade(
              root, QStringLiteral("org.example.version"), versionSource, &versionError, &rejectedVersion) &&
          !versionError.isEmpty() && !rejectedVersion,
          "unreadable candidate metadata is rejected without a version-mismatch notification");
    const QString existingData = root + QStringLiteral("/org.example.app/sdcard/saved");
    check(QDir().mkpath(QFileInfo(existingData).absolutePath()), "create existing shared app data");
    QFile existing(existingData);
    check(existing.open(QIODevice::WriteOnly) && existing.write("saved") == 5, "save existing shared app data");
    existing.close();
    InstallRequestCommit stage(source, root, QStringLiteral("org.example.app"));
    stage.start();
    stage.wait();
    if (!stage.error().isEmpty()) std::fprintf(stderr, "%s\n", qPrintable(stage.error()));
    check(stage.error().isEmpty(), "staging succeeds");
    check(input.open(QIODevice::WriteOnly | QIODevice::Truncate) && input.write("changed") == 7, "source changed");
    input.close();
    QString error;
    const bool committed = stage.commit(&error);
    if (!committed) std::fprintf(stderr, "%s\n", qPrintable(error));
    check(committed, "commit succeeds");
    QFile stored(root + QStringLiteral("/org.example.app/active/base.apk"));
    check(stored.open(QIODevice::ReadOnly) && stored.readAll() == "approved", "commits staged contents");
    check(QFileInfo(root + QStringLiteral("/org.example.app")).permissions().testFlag(QFile::ExeGroup) &&
          QFileInfo(root + QStringLiteral("/org.example.app/active")).permissions().testFlag(QFile::ExeGroup) &&
          QFileInfo(stored.fileName()).permissions().testFlag(QFile::ReadGroup),
          "published APK is accessible to organization apps");
    check(existing.open(QIODevice::ReadOnly) && existing.readAll() == "saved",
          "first install preserves pre-existing shared data");
    existing.close();
    stored.close();
    check(!stage.commit(&error), "updates rejected");
    const QString data = root + QStringLiteral("/org.example.app/data");
    check(QDir().mkpath(data), "create app data");
    QFile saved(data + QStringLiteral("/saved"));
    check(saved.open(QIODevice::WriteOnly) && saved.write("data") == 4, "write app data");
    saved.close();
    const QString cache = root + QStringLiteral("/org.example.app/standalone-rpm");
    const QByteArray id("ru.androidcompatibilitylayer.Android0123456789abcdef01234567");
    check(QDir().mkpath(cache), "create RPM cache");
    QFile mapping(cache + QStringLiteral("/.last-created-app-id"));
    check(mapping.open(QIODevice::WriteOnly) && mapping.write(id) == id.size(), "write RPM mapping");
    mapping.close();
    const QString armRpm = cache + QLatin1Char('/') + QString::fromLatin1(id) +
                           QStringLiteral("-1.0.0-1.armv7hl.rpm");
    QFile armFile(armRpm);
    check(armFile.open(QIODevice::WriteOnly), "create ARMv7 cached RPM");
    armFile.close();
    const QString versionedRpm = cache + QLatin1Char('/') + QString::fromLatin1(id) +
                                QStringLiteral("-2.4.0-42.aarch64.rpm");
    const QString unrelatedRpm = cache + QStringLiteral("/unrelated-2.4.0-42.aarch64.rpm");
    QFile versionedFile(versionedRpm), unrelatedFile(unrelatedRpm);
    check(versionedFile.open(QIODevice::WriteOnly) && unrelatedFile.open(QIODevice::WriteOnly),
          "create versioned and unrelated RPM files");
    versionedFile.close();
    unrelatedFile.close();
    InstallRequestCommit update(source, root, QStringLiteral("org.example.app"), true);
    update.start();
    update.wait();
    check(update.error().isEmpty(), "update staging succeeds");
    QLockFile lock(appStorageLockPath(root, QStringLiteral("org.example.app")));
    lock.setStaleLockTime(0);
    check(lock.tryLock(0), "lock running app");
    check(!update.commit(&error), "running app update rejected");
    check(!update.prepareStandaloneUpdate(&error), "running app cannot prepare an RPM update");
    bool retryRecovery = false;
    check(!InstallRequestCommit::finishStandaloneUpdate(root, QStringLiteral("org.example.app"),
                                                        &error, {}, &retryRecovery) && retryRecovery,
          "recovery retries without reporting an error while the app lock is held");
    lock.unlock();
    bool prepareChecked = false;
    update.setUpdateGuard([](const QString &, const QString &, QString *reason, bool *) {
        if (reason) *reason = QStringLiteral("RPM required");
        return false;
    });
    update.setPrepareGuard([&](const QString &, const QString &, QString *, bool *) {
        prepareChecked = true;
        check(!lock.tryLock(0), "RPM decision is made while the app lock is held");
        return true;
    });
    bool standaloneRequired = false;
    check(!update.commit(&error, nullptr, &standaloneRequired) && standaloneRequired &&
          prepareChecked && error == QStringLiteral("RPM required"),
          "only a guarded update requests a standalone RPM");
    prepareChecked = false;
    update.setUpdateGuard([](const QString &, const QString &, QString *, bool *rejected) {
        *rejected = true;
        return false;
    });
    rejectedVersion = false;
    check(!update.commit(&error, &rejectedVersion, &standaloneRequired) && rejectedVersion &&
          !standaloneRequired && !prepareChecked,
          "a rejected version does not request RPM preparation");
    const QString pendingUpdate = root + QStringLiteral("/org.example.app/.standalone-update");
    update.setPrepareGuard([](const QString &, const QString &, QString *reason, bool *rejected) {
        if (reason) *reason = QStringLiteral("same version installed");
        if (rejected) *rejected = true;
        return false;
    });
    bool prepareRejected = false;
    check(!update.prepareStandaloneUpdate(&error, &prepareRejected) && prepareRejected &&
          !QFileInfo::exists(pendingUpdate), "version rejection leaves no pending update");
    update.setPrepareGuard([](const QString &, const QString &, QString *, bool *) { return true; });
    {
        InstallRequestCommit missingRpm(source, root, QStringLiteral("org.example.app"), true);
        missingRpm.setPrepareGuard([](const QString &, const QString &, QString *, bool *) { return true; });
        missingRpm.start();
        missingRpm.wait();
        check(missingRpm.error().isEmpty() &&
              !missingRpm.prepareStandaloneUpdate(&error, nullptr, directory.path() + QStringLiteral("/missing.rpm")) &&
              !QFileInfo::exists(pendingUpdate), "missing RPM does not leave a pending update");
    }
    QFile updateRpm(directory.path() + QStringLiteral("/update.rpm"));
    check(updateRpm.open(QIODevice::WriteOnly) && updateRpm.write("signed-rpm") == 10,
          "create RPM fixture");
    updateRpm.close();
    InstallRequestCommit pendingCommit(source, root, QStringLiteral("org.example.app"), true);
    pendingCommit.setPrepareGuard([](const QString &, const QString &, QString *, bool *) { return true; });
    pendingCommit.start();
    pendingCommit.wait();
    check(pendingCommit.error().isEmpty() &&
          pendingCommit.prepareStandaloneUpdate(&error, nullptr, updateRpm.fileName()), "prepare durable APK update");
    QFile savedRpm(pendingUpdate + QStringLiteral("/update.rpm"));
    check(savedRpm.open(QIODevice::ReadOnly) && savedRpm.readAll() == QByteArray("signed-rpm"),
          "pending update retains the RPM for retry after restart");
    savedRpm.close();
    QFile pendingApk(pendingUpdate + QStringLiteral("/new/base.apk"));
    check(pendingApk.open(QIODevice::ReadOnly) && pendingApk.readAll() == "changed",
          "pending update contains the approved snapshot");
    pendingApk.close();
    struct stat retained, staged;
    check(::stat(QFile::encodeName(pendingUpdate + QStringLiteral("/candidate")).constData(), &retained) == 0 &&
          ::stat(QFile::encodeName(pendingApk.fileName()).constData(), &staged) == 0 &&
          retained.st_dev == staged.st_dev && retained.st_ino == staged.st_ino,
          "recovery identity is a hard link, not another APK copy");
    check(!update.commit(&error) &&
          error == QObject::tr("The app has an unfinished update.") &&
          stored.open(QIODevice::ReadOnly) && stored.readAll() == "approved",
          "unfinished RPM update blocks another APK publication");
    stored.close();
    check(QFile::remove(pendingUpdate + QStringLiteral("/ready")) &&
          QFile::remove(savedRpm.fileName()) &&
          QFile::remove(pendingUpdate + QStringLiteral("/candidate")) &&
          QFile::remove(pendingApk.fileName()) &&
          QDir().rmdir(pendingUpdate + QStringLiteral("/new")) &&
          QDir().rmdir(pendingUpdate), "remove pending update fixture");
    update.setUpdateGuard([](const QString &, const QString &candidate, QString *reason, bool *) {
        QFile staged(candidate);
        check(staged.open(QIODevice::ReadOnly) && staged.readAll() == "changed",
              "RPM guard sees the staged APK");
        if (reason) *reason = QStringLiteral("RPM installation was not confirmed");
        return false;
    });
    check(!update.commit(&error) && error.contains(QStringLiteral("not confirmed")),
          "unconfirmed RPM blocks APK update");
    check(stored.open(QIODevice::ReadOnly) && stored.readAll() == "approved",
          "blocked update preserves the installed APK");
    stored.close();
    update.setUpdateGuard([](const QString &, const QString &, QString *reason, bool *downgrade) {
        if (reason) *reason = QStringLiteral("newer version installed");
        if (downgrade) *downgrade = true;
        return false;
    });
    bool downgrade = false;
    check(!update.commit(&error, &downgrade) && downgrade && error.contains(QStringLiteral("newer version")),
          "downgrade rejection reaches the caller");
    update.setUpdateGuard([](const QString &, const QString &, QString *, bool *) { return true; });
    check(update.commit(&error), "update succeeds");
    check(!QFile::exists(armRpm), "update removes stale ARMv7 RPM");
    check(!QFile::exists(versionedRpm) && QFile::exists(unrelatedRpm),
          "update removes only matching versioned RPMs");
    check(stored.open(QIODevice::ReadOnly) && stored.readAll() == "changed", "updates staged contents");
    stored.close();
    check(saved.open(QIODevice::ReadOnly) && saved.readAll() == "data", "update preserves app data");
    saved.close();
    InstallRequestCommit identical(source, root, QStringLiteral("org.example.app"), true);
    identical.setUpdateGuard([](const QString &, const QString &, QString *reason, bool *versionRejected) {
        if (reason) *reason = QStringLiteral("same version installed");
        if (versionRejected) *versionRejected = true;
        return false;
    });
    identical.start();
    identical.wait();
    bool versionRejected = false;
    check(!identical.commit(&error, &versionRejected) && versionRejected &&
          error == QLatin1String("same version installed"),
          "identical APK still checks and reports the version rejection");
    check(stored.open(QIODevice::ReadOnly) && stored.readAll() == "changed",
          "same-version rejection preserves the installed APK");
    stored.close();
    const QString linked = root + QStringLiteral("/org.example.link");
    check(QDir().mkpath(linked), "create linked package");
    check(QDir().mkpath(linked + QStringLiteral("/active")), "create linked APK directory");
    check(QFile::link(stored.fileName(), linked + QStringLiteral("/active/base.apk")), "create linked APK");
    InstallRequestCommit symlink(source, root, QStringLiteral("org.example.link"), true);
    symlink.start();
    symlink.wait();
    check(!symlink.commit(&error), "refuse to update linked APK");
    check(stored.open(QIODevice::ReadOnly) && stored.readAll() == "changed", "linked target remains unchanged");
    stored.close();
    const QString splitApp = root + QStringLiteral("/org.example.bundle");
    check(QDir().mkpath(splitApp + QStringLiteral("/active/splits")), "create split APK set");
    QFile splitBase(splitApp + QStringLiteral("/active/base.apk"));
    QFile splitConfig(splitApp + QStringLiteral("/active/splits/config.apk"));
    check(splitBase.open(QIODevice::WriteOnly) && splitBase.write("changed") == 7 &&
          splitConfig.open(QIODevice::WriteOnly) && splitConfig.write("bundle split") == 12,
          "write existing split APK set");
    splitBase.close();
    splitConfig.close();
    check(QDir().mkpath(splitApp + QStringLiteral("/data")), "create split app data");
    QFile splitData(splitApp + QStringLiteral("/data/saved"));
    check(splitData.open(QIODevice::WriteOnly) && splitData.write("saved") == 5,
          "write split app data");
    splitData.close();
    InstallRequestCommit singleOverBundle(source, root, QStringLiteral("org.example.bundle"), true);
    singleOverBundle.setUpdateGuard([](const QString &, const QString &, QString *, bool *) { return true; });
    singleOverBundle.start();
    singleOverBundle.wait();
    check(singleOverBundle.error().isEmpty() && singleOverBundle.commit(&error),
          "single APK replaces a split APK set even when the base is unchanged");
    check(splitBase.open(QIODevice::ReadOnly) && splitBase.readAll() == "changed" &&
          !QFileInfo::exists(splitApp + QStringLiteral("/active/splits")) &&
          QDir(splitApp).entryList(QStringList() << QStringLiteral(".active-*"),
                                  QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty(),
          "replacement removes the old splits and staged set");
    splitBase.close();
    check(splitData.open(QIODevice::ReadOnly) && splitData.readAll() == "saved",
          "replacement preserves app data");
    splitData.close();
    const QString legacyApp = root + QStringLiteral("/org.example.legacy");
    check(QDir().mkpath(legacyApp), "create legacy app directory");
    QFile legacy(legacyApp + QStringLiteral("/base.apk"));
    check(legacy.open(QIODevice::WriteOnly) && legacy.write("old") == 3, "write legacy APK");
    legacy.close();
    InstallRequestCommit legacyInstall(source, root, QStringLiteral("org.example.legacy"));
    legacyInstall.start();
    legacyInstall.wait();
    check(!legacyInstall.commit(&error) && legacy.open(QIODevice::ReadOnly) &&
          legacy.readAll() == "old" && !QFileInfo::exists(legacyApp + QStringLiteral("/active")),
          "unmigrated APK is preserved");
    legacy.close();
    const QString changedApp = root + QStringLiteral("/org.example.changed");
    check(QDir().mkpath(changedApp + QStringLiteral("/sdcard")), "create data-only app directory");
    InstallRequestCommit missingUpdate(source, root, QStringLiteral("org.example.changed"), true);
    missingUpdate.start();
    missingUpdate.wait();
    check(!missingUpdate.commit(&error) && !QFileInfo::exists(changedApp + QStringLiteral("/active")),
          "reject update when the previously installed APK disappeared");
    check(QFile::link(legacyApp, changedApp + QStringLiteral("/active")), "create linked active directory");
    InstallRequestCommit linkedActive(source, root, QStringLiteral("org.example.changed"));
    linkedActive.start();
    linkedActive.wait();
    check(!linkedActive.commit(&error) && QFileInfo(changedApp + QStringLiteral("/active")).isSymLink() &&
          QFile::exists(legacy.fileName()), "reject linked active directory without touching its target");
    const QString unsafeApp = root + QStringLiteral("/org.example.unsafe");
    check(QDir().mkpath(unsafeApp + QStringLiteral("/active")), "create unsafe APK set");
    QFile unsafeBase(unsafeApp + QStringLiteral("/active/base.apk"));
    check(unsafeBase.open(QIODevice::WriteOnly) && unsafeBase.write("old") == 3,
          "write unsafe app base");
    unsafeBase.close();
    check(QFile::link(data, unsafeApp + QStringLiteral("/active/splits")),
          "create linked splits directory");
    InstallRequestCommit unsafeUpdate(source, root, QStringLiteral("org.example.unsafe"), true);
    unsafeUpdate.start();
    unsafeUpdate.wait();
    check(!unsafeUpdate.commit(&error) && unsafeBase.open(QIODevice::ReadOnly) &&
          unsafeBase.readAll() == "old", "reject a linked splits directory without replacing its APK");
    unsafeBase.close();
    InstallRequestCommit canceled(source, root, QStringLiteral("org.example.other"));
    canceled.start();
    canceled.wait();
    canceled.cancel();
    check(!canceled.commit(&error) && !QFile::exists(root + QStringLiteral("/org.example.other/active/base.apk")),
          "canceled request does not commit");
    for (int interrupted = 0; interrupted != 3; ++interrupted) {
        const QString package = interrupted == 0 ? QStringLiteral("org.example.finish") :
                                interrupted == 1 ? QStringLiteral("org.example.resume") :
                                                   QStringLiteral("org.example.resumecleanup");
        const QString app = root + QLatin1Char('/') + package;
        const QString pending = app + QStringLiteral("/.standalone-update");
        check(QDir().mkpath(app + QStringLiteral("/active/splits")) &&
              QDir().mkpath(app + QStringLiteral("/data")), "create update fixture");
        QFile old(app + QStringLiteral("/active/base.apk"));
        QFile oldSplit(app + QStringLiteral("/active/splits/old.apk"));
        QFile saved(app + QStringLiteral("/data/saved"));
        check(old.open(QIODevice::WriteOnly) && old.write("old") == 3 &&
              oldSplit.open(QIODevice::WriteOnly) && oldSplit.write("split") == 5 &&
              saved.open(QIODevice::WriteOnly) && saved.write("data") == 4, "write update fixture");
        old.close();
        oldSplit.close();
        saved.close();
        const QString candidateSplits = root + QStringLiteral("/candidate-splits");
        QFile candidateSplit(candidateSplits + QStringLiteral("/feature.apk"));
        check(QDir().mkpath(candidateSplits) && candidateSplit.open(QIODevice::WriteOnly) &&
              candidateSplit.write("new split") == 9, "create candidate split fixture");
        candidateSplit.close();
        const QString expansionRoot = directory.path() + QStringLiteral("/expansions");
        const QString obb = QStringLiteral("sdcard/Android/obb/") + package;
        const QString stagedObb = expansionRoot + QStringLiteral("/apps/") + package + QLatin1Char('/') + obb;
        const QString installedObb = app + QLatin1Char('/') + obb;
        const auto writeFile = [](const QString &path, const QByteArray &content) {
            QFile file(path);
            return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
        };
        const auto readFile = [](const QString &path) {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
        };
        check(QDir().mkpath(stagedObb) && QDir().mkpath(installedObb) &&
              writeFile(stagedObb + QStringLiteral("/new.obb"), "expansion") &&
              writeFile(stagedObb + QStringLiteral("/keep.obb"), "replacement") &&
              writeFile(installedObb + QStringLiteral("/keep.obb"), "user content"),
              "stage an expansion and a conflicting existing file");
        InstallRequestCommit update(source, root, package, true);
        update.setPrepareGuard([](const QString &, const QString &, QString *, bool *) { return true; });
        update.start();
        update.wait();
        check(update.error().isEmpty() &&
              update.prepareStandaloneUpdate(&error, nullptr, updateRpm.fileName(), candidateSplits, expansionRoot, 2),
              "prepare update fixture with its complete split set");
        QFile stagedSplit(pending + QStringLiteral("/new/splits/feature.apk"));
        check(stagedSplit.open(QIODevice::ReadOnly) && stagedSplit.readAll() == "new split",
              "stage the candidate split with its base APK");
        const auto deny = [](const QString &, const QString &, QString *reason, bool *) {
            if (reason) *reason = QStringLiteral("not installed");
            return false;
        };
        bool awaitingRpm = false;
        check(!InstallRequestCommit::finishStandaloneUpdate(root, package, &error, deny, &awaitingRpm) &&
              awaitingRpm &&
              QFileInfo::exists(pending + QStringLiteral("/update.rpm")) &&
              !QFileInfo::exists(installedObb + QStringLiteral("/new.obb")) &&
              old.open(QIODevice::ReadOnly) && old.readAll() == "old",
              "unconfirmed RPM preserves the old APK and does not publish the expansion");
        old.close();
        if (interrupted) {
#if defined(SYS_renameat2)
            const QByteArray oldPath = QFile::encodeName(app + QStringLiteral("/active"));
            const QByteArray newPath = QFile::encodeName(pending + QStringLiteral("/new"));
            check(syscall(SYS_renameat2, AT_FDCWD, oldPath.constData(), AT_FDCWD, newPath.constData(), 2) == 0,
                  "simulate interruption after exchange");
#else
            check(false, "renameat2 is required for update recovery");
#endif
        }
        if (interrupted == 2) {
            check(writeFile(installedObb + QStringLiteral("/new.obb"), "expansion"),
                  "simulate an expansion published before the completed marker");
            QFile published(pending + QStringLiteral("/published"));
            check(published.open(QIODevice::WriteOnly), "mark publication before cleanup");
            published.close();
            check(QDir(pending + QStringLiteral("/new")).removeRecursively() &&
                  QFile::remove(pending + QStringLiteral("/candidate")),
                  "simulate interruption during final cleanup");
        }
        const auto confirm = [](const QString &, const QString &path, QString *, bool *) {
            QFile candidate(path);
            return candidate.open(QIODevice::ReadOnly) && candidate.readAll() == "changed";
        };
        if (interrupted == 0) {
            const QString pendingObb = pending + QStringLiteral("/expansions/apps/") + package + QLatin1Char('/') + obb;
            check(QFile::remove(pendingObb + QStringLiteral("/new.obb")) &&
                  !InstallRequestCommit::finishStandaloneUpdate(root, package, &error, confirm, &awaitingRpm) &&
                  !error.isEmpty() && readFile(old.fileName()) == "old" &&
                  !QFileInfo::exists(installedObb + QStringLiteral("/new.obb")),
                  "a confirmed RPM cannot publish an incomplete expansion set");
            check(writeFile(pendingObb + QStringLiteral("/new.obb"), "expansion"), "restore the expansion fixture");
        }
        check(InstallRequestCommit::finishStandaloneUpdate(root, package, &error, confirm, &awaitingRpm) &&
              !awaitingRpm &&
              !QFileInfo::exists(pending), "confirmed update completes and clears the pending marker");
        check(old.open(QIODevice::ReadOnly) && old.readAll() == "changed" &&
              readFile(app + QStringLiteral("/active/splits/feature.apk")) == "new split" &&
              !QFileInfo::exists(oldSplit.fileName()) &&
              readFile(installedObb + QStringLiteral("/new.obb")) == "expansion" &&
              readFile(installedObb + QStringLiteral("/keep.obb")) == "user content" &&
              saved.open(QIODevice::ReadOnly) && saved.readAll() == "data",
              "update publishes the candidate and preserves application data");
        old.close();
        saved.close();
    }
    const QString incomplete = root + QStringLiteral("/org.example.incomplete");
    check(QDir().mkpath(incomplete + QStringLiteral("/active")) &&
          QDir().mkpath(incomplete + QStringLiteral("/.standalone-update")), "create incomplete transaction");
    QFile incompleteBase(incomplete + QStringLiteral("/active/base.apk"));
    check(incompleteBase.open(QIODevice::WriteOnly) && incompleteBase.write("old") == 3,
          "write incomplete transaction fixture");
    incompleteBase.close();
    check(QDir().mkpath(incomplete + QStringLiteral("/.standalone-update/new/splits")) &&
          QDir().mkpath(incomplete + QStringLiteral("/.standalone-update/expansions/apps")),
          "create interrupted preparation");
    QFile interruptedBase(incomplete + QStringLiteral("/.standalone-update/new/base.apk"));
    check(interruptedBase.open(QIODevice::WriteOnly) && interruptedBase.write("new") == 3,
          "write interrupted candidate");
    interruptedBase.close();
    QFile interruptedSplit(incomplete + QStringLiteral("/.standalone-update/new/splits/feature.apk"));
    check(interruptedSplit.open(QIODevice::WriteOnly) && interruptedSplit.write("split") == 5,
          "write interrupted split");
    interruptedSplit.close();
    QFile interruptedRpm(incomplete + QStringLiteral("/.standalone-update/update.rpm"));
    check(interruptedRpm.open(QIODevice::WriteOnly) && interruptedRpm.write("rpm") == 3,
          "write interrupted RPM");
    interruptedRpm.close();
    const auto confirmAnything = [](const QString &, const QString &, QString *, bool *) { return true; };
    check(!InstallRequestCommit::finishStandaloneUpdate(root, QStringLiteral("org.example.incomplete"),
                                                         &error, confirmAnything) &&
          !error.isEmpty() && !QFileInfo::exists(incomplete + QStringLiteral("/.standalone-update")) &&
          incompleteBase.open(QIODevice::ReadOnly) && incompleteBase.readAll() == QByteArray("old"),
          "interrupted preparation is removed without replacing the active APK");
    incompleteBase.close();
    check(QDir().mkpath(incomplete + QStringLiteral("/.standalone-update")),
          "create incomplete ready transaction");
    QFile incompleteReady(incomplete + QStringLiteral("/.standalone-update/ready"));
    check(incompleteReady.open(QIODevice::WriteOnly), "mark incomplete transaction ready");
    incompleteReady.close();
    check(!InstallRequestCommit::finishStandaloneUpdate(root, QStringLiteral("org.example.incomplete"),
                                                         &error, confirmAnything) &&
          QFileInfo::exists(incomplete + QStringLiteral("/.standalone-update")),
          "an incomplete transaction is not reported as successfully published");
    QFile incompletePublished(incomplete + QStringLiteral("/.standalone-update/published"));
    check(incompletePublished.open(QIODevice::WriteOnly), "mark incomplete transaction published");
    incompletePublished.close();
    check(QDir().mkpath(incomplete + QStringLiteral("/.standalone-update/new")) &&
          !InstallRequestCommit::finishStandaloneUpdate(root, QStringLiteral("org.example.incomplete"),
                                                        &error, confirmAnything) &&
          QFileInfo::exists(incomplete + QStringLiteral("/.standalone-update")),
          "unfinished old-set cleanup keeps the application blocked");
    std::puts("Install request commit OK");
    return 0;
}
