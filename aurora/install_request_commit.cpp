#include "install_request_commit.h"
#include "app_expansion_publication.h"
#include "app_storage_lock.h"
#include "standalone_update_guard.h"
#include "../core/src/apk/mg_bundle.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QObject>
#include <QRegularExpression>
#include <QStringList>
#include <QUuid>

#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace {
class ScopedFd
{
public:
    explicit ScopedFd(int fd) : m_fd(fd) {}
    ~ScopedFd() { if (m_fd >= 0) close(m_fd); }
    ScopedFd(const ScopedFd &) = delete;
    ScopedFd &operator=(const ScopedFd &) = delete;
    int get() const { return m_fd; }
private:
    int m_fd;
};

bool identicalFiles(int first, int second, const std::atomic<bool> &canceled, bool *identical)
{
    *identical = false;
    struct stat a, b;
    if (fstat(first, &a) != 0 || fstat(second, &b) != 0) return false;
    if (a.st_size != b.st_size) return true;
    char left[65536], right[65536];
    off_t offset = 0;
    while (offset < a.st_size) {
        if (canceled.load()) return false;
        const size_t size = size_t(qMin<off_t>(sizeof(left), a.st_size - offset));
        const ssize_t n = pread(first, left, size, offset);
        const ssize_t m = pread(second, right, size, offset);
        if (n <= 0 || m != n) return false;
        if (std::memcmp(left, right, size_t(n)) != 0) return true;
        offset += n;
    }
    *identical = true;
    return true;
}

void removeRpmCache(int appDir)
{
    const int cache = openat(appDir, "standalone-rpm", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (cache < 0) return;
    const int mapping = openat(cache, ".last-created-app-id", O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    char value[128];
    const ssize_t length = mapping < 0 ? -1 : read(mapping, value, sizeof(value));
    if (mapping >= 0) close(mapping);
    const QByteArray id = length > 0 ? QByteArray(value, int(length)) : QByteArray();
    static const QRegularExpression pattern(
        QStringLiteral("\\Aru\\.androidcompatibilitylayer\\.Android[0-9a-f]{24}\\z"));
    if (pattern.match(QString::fromLatin1(id)).hasMatch()) {
        const QRegularExpression rpmPattern(
            QStringLiteral("\\A") + QRegularExpression::escape(QString::fromLatin1(id)) +
            QStringLiteral("-[A-Za-z0-9][A-Za-z0-9._+~]{0,127}-[A-Za-z0-9][A-Za-z0-9._+~]{0,127}\\.(?:aarch64|armv7hl|x86_64)\\.rpm\\z"));
        const int scanFd = fcntl(cache, F_DUPFD_CLOEXEC, 0);
        DIR *directory = scanFd < 0 ? nullptr : fdopendir(scanFd);
        if (!directory) {
            if (scanFd >= 0) close(scanFd);
            qWarning("Could not inspect obsolete cached RPMs.");
        } else {
            for (;;) {
                errno = 0;
                dirent *entry = readdir(directory);
                if (!entry) {
                    if (errno) qWarning("Could not inspect all obsolete cached RPMs.");
                    break;
                }

                if (!rpmPattern.match(QString::fromLatin1(entry->d_name)).hasMatch()) continue;
                struct stat file;
                if (fstatat(cache, entry->d_name, &file, AT_SYMLINK_NOFOLLOW) != 0 ||
                    !S_ISREG(file.st_mode) || unlinkat(cache, entry->d_name, 0) != 0)
                    qWarning("Could not remove an obsolete cached RPM.");
            }
            closedir(directory);
        }
    }
    if (unlinkat(cache, ".rpm-cache.json", 0) != 0 && errno != ENOENT)
        qWarning("Could not remove obsolete RPM cache metadata.");
    close(cache);
}

bool copySplitSet(const QString &sourcePath, int stagedDir, QStringList *copied, QString *error)
{
    const QFileInfo sourceInfo(sourcePath);
    if (sourceInfo.isSymLink() || !sourceInfo.isDir()) {
        if (error && error->isEmpty()) *error = QObject::tr("The APK splits directory is unsafe.");
        return false;
    }
    if (mkdirat(stagedDir, "splits", 02770) != 0) {
        if (error) *error = QObject::tr("Cannot stage the APK split set.");
        return false;
    }
    const int splitDir = openat(stagedDir, "splits", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (splitDir < 0 || fchmod(splitDir, 02770) != 0) {
        if (splitDir >= 0) close(splitDir);
        if (error) *error = QObject::tr("Cannot stage the APK split set.");
        return false;
    }
    const QFileInfoList entries = QDir(sourcePath).entryInfoList(
        QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::Name);
    bool ok = true;
    for (const QFileInfo &entry : entries) {
        const QString name = entry.fileName();
        const bool metadata = name == QLatin1String(MG_BUNDLE_RECORD) || name == QLatin1String(MG_BUNDLE_ICON);
        if (entry.isSymLink() || !entry.isFile() || name.contains(QLatin1Char('/')) ||
            name.contains(QLatin1Char('\\')) ||
            (!metadata && QFileInfo(name).suffix().compare(QLatin1String("apk"), Qt::CaseInsensitive) != 0)) {
            ok = false;
            break;
        }
        const QByteArray encodedName = QFile::encodeName(name);
        const QByteArray source = QFile::encodeName(QDir(sourcePath).filePath(name));
        const ScopedFd input(open(source.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
        struct stat before, after;
        if (input.get() < 0 || fstat(input.get(), &before) != 0 || !S_ISREG(before.st_mode)) {
            ok = false;
            break;
        }
        copied->append(name);
        const ScopedFd output(openat(splitDir, encodedName.constData(),
            O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0640));
        if (output.get() < 0 || fchmod(output.get(), 0640) != 0) {
            ok = false;
            break;
        }
        char buffer[65536];
        off_t total = 0;
        for (;;) {
            const ssize_t count = read(input.get(), buffer, sizeof(buffer));
            if (count < 0 && errno == EINTR) continue;
            if (count < 0) { ok = false; break; }
            if (!count) break;
            for (ssize_t offset = 0; offset < count;) {
                const ssize_t written = write(output.get(), buffer + offset,
                                              static_cast<size_t>(count - offset));
                if (written < 0 && errno == EINTR) continue;
                if (written <= 0) { ok = false; break; }
                offset += written;
            }
            if (!ok) break;
            total += count;
        }
        if (!ok || fstat(input.get(), &after) != 0 || before.st_size != total ||
            before.st_dev != after.st_dev || before.st_ino != after.st_ino ||
            before.st_size != after.st_size || before.st_mtim.tv_sec != after.st_mtim.tv_sec ||
            before.st_mtim.tv_nsec != after.st_mtim.tv_nsec || fsync(output.get()) != 0) {
            ok = false;
            break;
        }
    }
    if (ok) ok = fsync(splitDir) == 0;
    close(splitDir);
    if (!ok && error) *error = QObject::tr("Cannot copy the complete APK split set safely.");
    return ok;
}

QString updateChildPath(int directory, const char *name)
{
    return QStringLiteral("/proc/self/fd/%1/").arg(directory) + QString::fromLatin1(name);
}

bool removeUpdateTree(int directory, const char *name)
{
    struct stat status;
    if (fstatat(directory, name, &status, AT_SYMLINK_NOFOLLOW) != 0) return errno == ENOENT;
    return S_ISDIR(status.st_mode) && QDir(updateChildPath(directory, name)).removeRecursively();
}

bool removeUpdateExpansions(int pending)
{
    return removeUpdateTree(pending, "expansions") &&
        (unlinkat(pending, "expansion-count", 0) == 0 || errno == ENOENT);
}

bool readExpansionCount(int pending, int *count)
{
    *count = 0;
    const ScopedFd file(openat(pending, "expansion-count", O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    if (file.get() < 0) {
        if (errno != ENOENT) return false;
        struct stat status;
        return fstatat(pending, "expansions", &status, AT_SYMLINK_NOFOLLOW) != 0 && errno == ENOENT;
    }
    char buffer[16];
    struct stat status;
    if (fstat(file.get(), &status) != 0 || !S_ISREG(status.st_mode) ||
        status.st_size <= 0 || status.st_size >= static_cast<off_t>(sizeof(buffer)) ||
        read(file.get(), buffer, sizeof(buffer)) != status.st_size)
        return false;
    const QByteArray value(buffer, static_cast<int>(status.st_size));
    bool number = false;
    *count = value.toInt(&number);
    return number && *count > 0 && value == QByteArray::number(*count);
}

void removeStagedApk(int appDir, const QByteArray &name)
{
    const int staged = openat(appDir, name.constData(),
                              O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (staged >= 0) {
        if (unlinkat(staged, "base.apk", 0) != 0 && errno != ENOENT)
            qWarning("Could not remove a staged APK.");
        close(staged);
    }
    if (unlinkat(appDir, name.constData(), AT_REMOVEDIR) != 0 && errno != ENOENT)
        qWarning("Could not remove a staged APK directory.");
}
}

InstallRequestCommit::InstallRequestCommit(const QString &source, const QString &root, const QString &package,
                                           bool allowUpdate)
    : m_source(source), m_root(root), m_package(package), m_canceled(false), m_file(-1), m_rootFd(-1),
      m_allowUpdate(allowUpdate),
      m_updateGuard([root](const QString &package, const QString &apk, QString *error, bool *rejected) {
          return StandaloneUpdateGuard::checkCurrentWithInstalled(root, package, apk, error, rejected);
      }),
      m_prepareGuard([root](const QString &package, const QString &apk, QString *error, bool *rejected) {
          return StandaloneUpdateGuard::checkCanPrepareWithInstalled(root, package, apk, error, rejected);
      }) {}

InstallRequestCommit::~InstallRequestCommit()
{
    cancel();
    wait();
    if (m_file >= 0) close(m_file);
    if (m_rootFd >= 0) close(m_rootFd);
}

void InstallRequestCommit::cancel()
{
    m_canceled.store(true);
}

void InstallRequestCommit::run()
{
    if (!QDir().mkpath(m_root)) {
        m_error = QObject::tr("Cannot create the app storage directory.");
        return;
    }
    const QByteArray root = m_root.toUtf8();
    m_rootFd = open(root.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (m_rootFd < 0 || fchmod(m_rootFd, 02770) != 0) {
        m_error = QObject::tr("Cannot open the app storage directory safely.");
        return;
    }
#ifdef O_TMPFILE
    m_file = openat(m_rootFd, ".", O_TMPFILE | O_RDWR | O_CLOEXEC, 0640);
#endif
    if (m_file < 0 || fchmod(m_file, 0640) != 0) {
        m_error = QObject::tr("This filesystem cannot stage an installation safely: %1.")
                      .arg(QString::fromLocal8Bit(std::strerror(errno)));
        return;
    }
    const QByteArray path = m_source.toUtf8();
    const int input = open(path.constData(), O_RDONLY | O_CLOEXEC);
    if (input < 0) {
        m_error = QObject::tr("Cannot open the approved APK snapshot.");
        return;
    }
    char buffer[65536];
    while (!m_canceled.load()) {
        const ssize_t n = read(input, buffer, sizeof(buffer));
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) {
            m_error = QObject::tr("Cannot read the approved APK snapshot.");
            break;
        }
        if (!n) break;
        for (ssize_t offset = 0; offset < n;) {
            const ssize_t written = write(m_file, buffer + offset, static_cast<size_t>(n - offset));
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) {
                m_error = QObject::tr("Cannot stage the approved APK.");
                break;
            }
            offset += written;
        }
        if (!m_error.isEmpty()) break;
    }
    close(input);
    if (m_canceled.load()) m_error = QObject::tr("Installation was canceled.");
    else if (m_error.isEmpty() && fsync(m_file) != 0) m_error = QObject::tr("Cannot save the approved APK.");
}

bool InstallRequestCommit::prepareStandaloneUpdate(QString *error, bool *versionRejected,
                                                    const QString &rpmPath, const QString &splitDirectory,
                                                    const QString &expansionDirectory, int expansionCount)
{
    if (error) error->clear();
    if (versionRejected) *versionRejected = false;
    static const QRegularExpression packagePattern(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z_][A-Za-z0-9_]*)+$"));
    if (isRunning() || m_canceled.load() || !m_error.isEmpty() || m_file < 0 || m_rootFd < 0 ||
        !m_allowUpdate || expansionCount < 0 || m_package.size() > 255 || !packagePattern.match(m_package).hasMatch()) {
        if (error) *error = m_error.isEmpty() ? QObject::tr("Installation is not ready.") : m_error;
        return false;
    }
    QLockFile lock(appStorageLockPath(m_root, m_package));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) {
        if (error) *error = QObject::tr("The app is running or its data is in use.");
        return false;
    }
    const QByteArray package = m_package.toUtf8();
    const int appDir = openat(m_rootFd, package.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    const int active = appDir < 0 ? -1 : openat(appDir, "active", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat oldApk, splits;
    const bool validBase = active >= 0 &&
        fstatat(active, "base.apk", &oldApk, AT_SYMLINK_NOFOLLOW) == 0 && S_ISREG(oldApk.st_mode);
    const int splitStatus = active < 0 ? -1 : fstatat(active, "splits", &splits, AT_SYMLINK_NOFOLLOW);
    const bool validSplits = active >= 0 &&
        ((splitStatus == 0 && S_ISDIR(splits.st_mode)) || (splitStatus != 0 && errno == ENOENT));
    const bool validActive = validBase && validSplits;
    if (active >= 0) close(active);
    if (!validActive) {
        if (appDir >= 0) close(appDir);
        if (error) *error = QObject::tr("The installed APK cannot be updated safely.");
        return false;
    }
    const QString candidate = QStringLiteral("/proc/self/fd/") + QString::number(m_file);
    if (!m_prepareGuard || !m_prepareGuard(m_package, candidate, error, versionRejected)) {
        close(appDir);
        if (error && error->isEmpty()) *error = QObject::tr("The APK update is unavailable.");
        return false;
    }
    if (m_canceled.load()) {
        close(appDir);
        if (error) *error = QObject::tr("Installation was canceled.");
        return false;
    }
    if (mkdirat(appDir, ".standalone-update", 02770) != 0) {
        const int reason = errno;
        close(appDir);
        if (error) *error = reason == EEXIST ? QObject::tr("The app has an unfinished update.")
                                             : QObject::tr("Cannot stage the APK set safely.");
        return false;
    }
    const int pending = openat(appDir, ".standalone-update",
                               O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    int staged = -1;
    bool linked = false;
    bool retained = false;
    bool splitSetSaved = true;
    bool expansionsSaved = expansionCount == 0;
    bool rpmSaved = rpmPath.isEmpty();
    bool ready = false;
    QStringList stagedSplitNames;
    if (pending >= 0 && fchmod(pending, 02770) == 0 &&
        mkdirat(pending, "new", 02770) == 0) {
        staged = openat(pending, "new", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (staged >= 0 && fchmod(staged, 02770) == 0 && !m_canceled.load()) {
            const QByteArray source = QByteArray("/proc/self/fd/") + QByteArray::number(m_file);
            linked = linkat(AT_FDCWD, source.constData(), staged, "base.apk", AT_SYMLINK_FOLLOW) == 0;
            if (linked) retained = linkat(staged, "base.apk", pending, "candidate", 0) == 0;
            if (retained && !splitDirectory.isEmpty())
                splitSetSaved = copySplitSet(splitDirectory, staged, &stagedSplitNames, error);
        }
        if (retained && splitSetSaved && !expansionsSaved && !m_canceled.load() &&
            ExpansionPublication::stage(expansionDirectory, m_package, pending, expansionCount, error)) {
            const QByteArray count = QByteArray::number(expansionCount);
            const ScopedFd file(openat(pending, "expansion-count",
                O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0640));
            expansionsSaved = file.get() >= 0 &&
                write(file.get(), count.constData(), static_cast<size_t>(count.size())) == count.size() &&
                fsync(file.get()) == 0;
            if (!expansionsSaved && error) *error = QObject::tr("Cannot save the pending XAPK expansion count.");
        }
    }
    if (retained && splitSetSaved && expansionsSaved && !rpmPath.isEmpty() && !m_canceled.load()) {
        const ScopedFd input(open(QFile::encodeName(rpmPath).constData(),
                                  O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
        struct stat info;
        if (input.get() >= 0 && fstat(input.get(), &info) == 0 && S_ISREG(info.st_mode) && info.st_size > 0) {
            const ScopedFd output(openat(pending, "update.rpm",
                O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0640));
            if (output.get() >= 0 && fchmod(output.get(), 0640) == 0) {
                rpmSaved = true;
                char buffer[65536];
                off_t copied = 0;
                while (!m_canceled.load()) {
                    const ssize_t count = read(input.get(), buffer, sizeof(buffer));
                    if (count < 0 && errno == EINTR) continue;
                    if (count < 0) { rpmSaved = false; break; }
                    if (count == 0) break;
                    if (count > info.st_size - copied) { rpmSaved = false; break; }
                    for (ssize_t offset = 0; offset < count;) {
                        const ssize_t written = write(output.get(), buffer + offset,
                                                      static_cast<size_t>(count - offset));
                        if (written < 0 && errno == EINTR) continue;
                        if (written <= 0) { rpmSaved = false; break; }
                        offset += written;
                    }
                    if (!rpmSaved) break;
                    copied += count;
                }
                struct stat finalInfo;
                if (m_canceled.load() || copied != info.st_size || fstat(input.get(), &finalInfo) != 0 ||
                    finalInfo.st_size != info.st_size || finalInfo.st_mtim.tv_sec != info.st_mtim.tv_sec ||
                    finalInfo.st_mtim.tv_nsec != info.st_mtim.tv_nsec || fsync(output.get()) != 0)
                    rpmSaved = false;
            }
        }
    }
    if (retained && splitSetSaved && expansionsSaved && rpmSaved && !m_canceled.load() &&
        fsync(staged) == 0 && fsync(pending) == 0) {
        const ScopedFd marker(openat(pending, "ready", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0640));
        if (marker.get() >= 0) {
            ready = true;
            ready = fsync(marker.get()) == 0;
        }
    }
    const bool saved = ready && !m_canceled.load() && fsync(pending) == 0 && fsync(appDir) == 0;
    if (!saved) {
        bool removed = true;
        if (pending >= 0 && unlinkat(pending, "ready", 0) != 0 && errno != ENOENT) removed = false;
        if (pending >= 0 && unlinkat(pending, "update.rpm", 0) != 0 && errno != ENOENT) removed = false;
        if (pending >= 0 && !removeUpdateExpansions(pending)) removed = false;
        if (retained && unlinkat(pending, "candidate", 0) != 0) removed = false;
        for (const QString &name : stagedSplitNames) {
            const QByteArray path = QByteArray("splits/") + QFile::encodeName(name);
            if (staged >= 0 && unlinkat(staged, path.constData(), 0) != 0 && errno != ENOENT) removed = false;
        }
        if (staged >= 0 && unlinkat(staged, "splits", AT_REMOVEDIR) != 0 && errno != ENOENT) removed = false;
        if (linked && unlinkat(staged, "base.apk", 0) != 0) removed = false;
        if (staged >= 0) close(staged);
        if (pending >= 0) {
            if (unlinkat(pending, "new", AT_REMOVEDIR) != 0 && errno != ENOENT) removed = false;
            close(pending);
        }
        if (unlinkat(appDir, ".standalone-update", AT_REMOVEDIR) != 0 && errno != ENOENT) removed = false;
        if (fsync(appDir) != 0) removed = false;
        if (!removed) qWarning("Could not fully remove the interrupted APK update preparation.");
        close(appDir);
        if (error && m_canceled.load()) *error = QObject::tr("Installation was canceled.");
        else if (error && error->isEmpty()) *error =
            (retained && !rpmSaved) ? QObject::tr("Cannot save the RPM for the pending APK update.")
                                    : QObject::tr("Cannot stage the APK set safely.");
        return false;
    }
    close(staged);
    close(pending);
    close(appDir);
    return true;
}

bool InstallRequestCommit::cancelStandaloneUpdateBeforeHandoff(
    const QString &root, const QString &package, QString *error)
{
    if (error) error->clear();
    const auto fail = [error]() {
        if (error) *error = QObject::tr("The APK update could not be canceled safely.");
        return false;
    };
    static const QRegularExpression packagePattern(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z_][A-Za-z0-9_]*)+$"));
    if (root.isEmpty() || package.size() > 255 || !packagePattern.match(package).hasMatch()) return fail();
    QLockFile lock(appStorageLockPath(root, package));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) return fail();
    const ScopedFd rootDir(open(QFile::encodeName(root).constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    const ScopedFd appDir(rootDir.get() < 0 ? -1 :
        openat(rootDir.get(), package.toUtf8().constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    const ScopedFd pending(appDir.get() < 0 ? -1 :
        openat(appDir.get(), ".standalone-update", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    const ScopedFd staged(pending.get() < 0 ? -1 :
        openat(pending.get(), "new", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    const ScopedFd base(staged.get() < 0 ? -1 :
        openat(staged.get(), "base.apk", O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
    const ScopedFd candidate(pending.get() < 0 ? -1 :
        openat(pending.get(), "candidate", O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
    const ScopedFd ready(pending.get() < 0 ? -1 :
        openat(pending.get(), "ready", O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
    struct stat baseInfo, candidateInfo, readyInfo, publishedInfo;
    if (base.get() < 0 || candidate.get() < 0 || ready.get() < 0 ||
        fstat(base.get(), &baseInfo) != 0 || !S_ISREG(baseInfo.st_mode) ||
        fstat(candidate.get(), &candidateInfo) != 0 || !S_ISREG(candidateInfo.st_mode) ||
        baseInfo.st_dev != candidateInfo.st_dev || baseInfo.st_ino != candidateInfo.st_ino ||
        fstat(ready.get(), &readyInfo) != 0 || !S_ISREG(readyInfo.st_mode) ||
        readyInfo.st_size != 0 || readyInfo.st_nlink != 1 ||
        fstatat(pending.get(), "published", &publishedInfo, AT_SYMLINK_NOFOLLOW) == 0 || errno != ENOENT)
        return fail();
    const QString candidatePath = QStringLiteral("/proc/self/fd/") + QString::number(candidate.get());
    QString confirmationError;
    if (StandaloneUpdateGuard::installedCandidateStatus(package, candidatePath, &confirmationError) !=
        StandaloneUpdateGuard::Confirmation::Pending)
        return fail();
    if (unlinkat(pending.get(), "ready", 0) != 0 || fsync(pending.get()) != 0) return fail();
    return true;
}

bool InstallRequestCommit::finishStandaloneUpdate(
    const QString &root, const QString &package, QString *error,
    const std::function<bool(const QString &, const QString &, QString *, bool *)> &confirm,
    bool *retryLater)
{
    if (error) error->clear();
    if (retryLater) *retryLater = false;
    const auto fail = [error](const QString &message) {
        if (error) *error = message;
        return false;
    };
    static const QRegularExpression packagePattern(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z_][A-Za-z0-9_]*)+$"));
    if (root.isEmpty() || package.size() > 255 || !packagePattern.match(package).hasMatch())
        return fail(QObject::tr("Installation is not ready."));
    QLockFile lock(appStorageLockPath(root, package));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) {
        if (retryLater) *retryLater = true;
        return fail(QObject::tr("The app is running or its data is in use."));
    }

    const ScopedFd rootDir(open(QFile::encodeName(root).constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    const ScopedFd appDir(rootDir.get() < 0 ? -1 :
        openat(rootDir.get(), package.toUtf8().constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    const ScopedFd pending(appDir.get() < 0 ? -1 :
        openat(appDir.get(), ".standalone-update", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    const ScopedFd active(appDir.get() < 0 ? -1 :
        openat(appDir.get(), "active", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    if (pending.get() < 0 || active.get() < 0)
        return fail(QObject::tr("The installed APK set cannot be updated safely."));
    const ScopedFd activeBase(openat(active.get(), "base.apk", O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
    struct stat activeInfo, candidateInfo, stagedInfo;
    if (activeBase.get() < 0 || fstat(activeBase.get(), &activeInfo) != 0 || !S_ISREG(activeInfo.st_mode))
        return fail(QObject::tr("The installed APK cannot be updated safely."));
    struct stat readyInfo;
    if (fstatat(pending.get(), "ready", &readyInfo, AT_SYMLINK_NOFOLLOW) != 0 && errno == ENOENT) {
        struct stat publishedInfo;
        if (fstatat(pending.get(), "published", &publishedInfo, AT_SYMLINK_NOFOLLOW) == 0 || errno != ENOENT)
            return fail(QObject::tr("The APK update could not be completed safely."));
        if (!removeUpdateTree(pending.get(), "new") || !removeUpdateExpansions(pending.get()) ||
            (unlinkat(pending.get(), "candidate", 0) != 0 && errno != ENOENT) ||
            (unlinkat(pending.get(), "update.rpm", 0) != 0 && errno != ENOENT) ||
            fsync(pending.get()) != 0 ||
            unlinkat(appDir.get(), ".standalone-update", AT_REMOVEDIR) != 0 ||
            fsync(appDir.get()) != 0)
            return fail(QObject::tr("The interrupted APK update could not be removed safely."));
        return fail(QObject::tr("The interrupted APK update was removed. Please try again."));
    }
    const ScopedFd candidate(openat(pending.get(), "candidate", O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
    const int candidateError = errno;
    const auto validMarker = [&](const char *name) {
        const ScopedFd marker(openat(pending.get(), name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
        struct stat info;
        return marker.get() >= 0 && fstat(marker.get(), &info) == 0 && S_ISREG(info.st_mode) &&
            info.st_size == 0 && info.st_nlink == 1;
    };
    if (!validMarker("ready"))
        return fail(QObject::tr("The APK update could not be completed safely."));
    const auto removeCompleted = [&]() {
#if defined(SYS_renameat2)
        if (!removeUpdateExpansions(pending.get()) ||
            (unlinkat(pending.get(), "update.rpm", 0) != 0 && errno != ENOENT) ||
            fsync(pending.get()) != 0)
            return false;
        const QByteArray complete = (QStringLiteral(".standalone-update-complete-") +
                                     QUuid::createUuid().toString()).toUtf8();
        if (syscall(SYS_renameat2, appDir.get(), ".standalone-update",
                    appDir.get(), complete.constData(), 1) != 0 || fsync(appDir.get()) != 0)
            return false;
        if (unlinkat(pending.get(), "published", 0) != 0 || unlinkat(pending.get(), "ready", 0) != 0 ||
            unlinkat(appDir.get(), complete.constData(), AT_REMOVEDIR) != 0 || fsync(appDir.get()) != 0)
            return false;
        return true;
#else
        return false;
#endif
    };
    if (candidate.get() < 0) {
        struct stat leftover;
        const int leftoverStatus = fstatat(pending.get(), "new", &leftover, AT_SYMLINK_NOFOLLOW);
        const int leftoverError = errno;
        if (candidateError != ENOENT || leftoverStatus == 0 || leftoverError != ENOENT ||
            !validMarker("published"))
            return fail(QObject::tr("The APK update could not be completed safely."));
    } else if (fstat(candidate.get(), &candidateInfo) != 0 || !S_ISREG(candidateInfo.st_mode)) {
        return fail(QObject::tr("The APK update could not be completed safely."));
    }
    bool rejected = false;
    const int verifyFd = candidate.get() >= 0 ? candidate.get() : activeBase.get();
    const QString verifyPath = QStringLiteral("/proc/self/fd/") + QString::number(verifyFd);
    const auto status = confirm
        ? (confirm(package, verifyPath, error, &rejected) ? StandaloneUpdateGuard::Confirmation::Confirmed
                                                         : StandaloneUpdateGuard::Confirmation::Pending)
        : StandaloneUpdateGuard::installedCandidateStatus(package, verifyPath, error);
    if (status != StandaloneUpdateGuard::Confirmation::Confirmed) {
        if (retryLater) *retryLater = status == StandaloneUpdateGuard::Confirmation::Pending;
        if (error && error->isEmpty())
            *error = QObject::tr("The standalone RPM installation was not confirmed; the APK was not updated.");
        return false;
    }

    if (candidate.get() < 0) {
        if (!removeCompleted())
            return fail(QObject::tr("The APK update could not be completed safely."));
        removeRpmCache(appDir.get());
        return true;
    }
    const auto sameFile = [](const struct stat &a, const struct stat &b) {
        return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
    };
    bool activeIsCandidate = sameFile(activeInfo, candidateInfo);
    const bool alreadyPublished = validMarker("published");
    const int stagedStatus = fstatat(pending.get(), "new", &stagedInfo, AT_SYMLINK_NOFOLLOW);
    if ((stagedStatus == 0 && !S_ISDIR(stagedInfo.st_mode)) || (stagedStatus != 0 && errno != ENOENT))
        return fail(QObject::tr("The APK update could not be completed safely."));
    ExpansionPublication expansions;
    int expansionCount = 0;
    if (!alreadyPublished) {
        if (!readExpansionCount(pending.get(), &expansionCount))
            return fail(QObject::tr("The staged XAPK expansion files are incomplete."));
        if (expansionCount && !expansions.prepare(updateChildPath(pending.get(), "expansions"),
                                                 package, appDir.get(), error, expansionCount))
            return false;
    }
    if (!activeIsCandidate) {
        if (alreadyPublished) return fail(QObject::tr("The APK update could not be completed safely."));
        const ScopedFd staged(stagedStatus == 0 ?
            openat(pending.get(), "new", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC) : -1);
        const ScopedFd stagedBase(staged.get() < 0 ? -1 :
            openat(staged.get(), "base.apk", O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
        struct stat stagedBaseInfo;
        if (stagedBase.get() < 0 || fstat(stagedBase.get(), &stagedBaseInfo) != 0 ||
            !S_ISREG(stagedBaseInfo.st_mode) || !sameFile(stagedBaseInfo, candidateInfo))
            return fail(QObject::tr("The APK update could not be completed safely."));
#if defined(SYS_renameat2)
        if (syscall(SYS_renameat2, pending.get(), "new", appDir.get(), "active", 2) != 0)
            return fail(QObject::tr("This filesystem cannot atomically replace the APK set."));
#else
        return fail(QObject::tr("This platform cannot atomically replace the APK set."));
#endif
        activeIsCandidate = true;
    }
    if (!activeIsCandidate || fsync(pending.get()) != 0 || fsync(appDir.get()) != 0)
        return fail(QObject::tr("The APK update could not be completed safely."));
    expansions.commit();
    if (!alreadyPublished) {
        const ScopedFd marker(openat(pending.get(), "published",
                                     O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0640));
        if (marker.get() < 0 || fsync(marker.get()) != 0 || fsync(pending.get()) != 0)
            return fail(QObject::tr("The APK update could not be completed safely."));
        if (expansionCount)
            qInfo("APK update: XAPK expansion files added: %d; existing kept: %d.",
                  expansions.addedCount(), expansions.keptCount());
    }
    if ((stagedStatus == 0 && !removeUpdateTree(pending.get(), "new")) ||
        !removeUpdateExpansions(pending.get()) || fsync(pending.get()) != 0 ||
        unlinkat(pending.get(), "candidate", 0) != 0 || fsync(pending.get()) != 0 || !removeCompleted())
        return fail(QObject::tr("The APK update could not be completed safely."));
    removeRpmCache(appDir.get());
    return true;
}

bool InstallRequestCommit::commit(QString *error, bool *versionRejected, bool *standaloneRequired)
{
    if (versionRejected) *versionRejected = false;
    if (standaloneRequired) *standaloneRequired = false;
    static const QRegularExpression packagePattern(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z_][A-Za-z0-9_]*)+$"));
    if (isRunning() || m_canceled.load() || !m_error.isEmpty() || m_file < 0 || m_rootFd < 0 ||
        m_package.size() > 255 || !packagePattern.match(m_package).hasMatch()) {
        if (error) *error = m_error.isEmpty() ? QObject::tr("Installation is not ready.") : m_error;
        return false;
    }
    QLockFile lock(appStorageLockPath(m_root, m_package));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) {
        if (error) *error = QObject::tr("The app is running or its data is in use.");
        return false;
    }
    const QByteArray package = m_package.toUtf8();
    const bool newPackage = mkdirat(m_rootFd, package.constData(), 02770) == 0;
    if (!newPackage && errno != EEXIST) {
        if (error) *error = QObject::tr("Cannot create the app directory.");
        return false;
    }
    const int appDir = openat(m_rootFd, package.constData(),
                              O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (appDir < 0) {
        if (newPackage) unlinkat(m_rootFd, package.constData(), AT_REMOVEDIR);
        if (error) *error = QObject::tr("Cannot open the app directory safely.");
        return false;
    }
    if (fchmod(appDir, 02770) != 0) {
        close(appDir);
        if (newPackage) unlinkat(m_rootFd, package.constData(), AT_REMOVEDIR);
        if (error) *error = QObject::tr("Cannot prepare the shared app directory.");
        return false;
    }
    struct stat pending;
    const int pendingStatus = fstatat(appDir, ".standalone-update", &pending, AT_SYMLINK_NOFOLLOW);
    if (pendingStatus == 0 || errno != ENOENT) {
        close(appDir);
        if (error) *error = QObject::tr("The app has an unfinished update.");
        return false;
    }
    const int active = openat(appDir, "active", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    const int activeError = errno;
    if (active < 0 && activeError != ENOENT) {
        close(appDir);
        if (newPackage) unlinkat(m_rootFd, package.constData(), AT_REMOVEDIR);
        if (error) *error = QObject::tr("The installed APK set cannot be updated safely.");
        return false;
    }
    if (active >= 0 && !m_allowUpdate) {
        close(active);
        close(appDir);
        if (error) *error = QObject::tr("This app is already installed.");
        return false;
    }
    if (active < 0 && m_allowUpdate) {
        close(appDir);
        if (newPackage) unlinkat(m_rootFd, package.constData(), AT_REMOVEDIR);
        if (error) *error = QObject::tr("The app library changed while the APK was being prepared.");
        return false;
    }
    if (active < 0) {
        struct stat legacy;
        const int baseStatus = fstatat(appDir, "base.apk", &legacy, AT_SYMLINK_NOFOLLOW);
        const int baseError = errno;
        const int splitStatus = fstatat(appDir, "splits", &legacy, AT_SYMLINK_NOFOLLOW);
        const int splitError = errno;
        if (baseStatus == 0 || baseError != ENOENT || splitStatus == 0 || splitError != ENOENT) {
            close(appDir);
            if (newPackage) unlinkat(m_rootFd, package.constData(), AT_REMOVEDIR);
            if (error) *error = QObject::tr("The previous APK set must be migrated before installation.");
            return false;
        }
    }
    if (active >= 0) {
        struct stat splits;
        const int splitStatus = fstatat(active, "splits", &splits, AT_SYMLINK_NOFOLLOW);
        const bool hasSplits = splitStatus == 0;
        if ((hasSplits && !S_ISDIR(splits.st_mode)) || (!hasSplits && errno != ENOENT)) {
            close(active);
            close(appDir);
            if (error) *error = QObject::tr("The installed APK splits cannot be updated safely.");
            return false;
        }
        struct stat existing;
        if (fstatat(active, "base.apk", &existing, AT_SYMLINK_NOFOLLOW) != 0 ||
            !S_ISREG(existing.st_mode)) {
            close(active);
            close(appDir);
            if (error) *error = QObject::tr("The installed APK cannot be updated safely.");
            return false;
        }
        const int oldApk = openat(active, "base.apk", O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
        bool identical = false;
        const bool compared = oldApk >= 0 && identicalFiles(oldApk, m_file, m_canceled, &identical);
        if (oldApk >= 0) close(oldApk);
        if (!compared || m_canceled.load()) {
            close(active);
            close(appDir);
            if (error) *error = QObject::tr("Cannot compare the installed APK safely.");
            return false;
        }
        const QString candidate = QStringLiteral("/proc/self/fd/") + QString::number(m_file);
        bool rejected = false;
        if (!m_updateGuard || !m_updateGuard(m_package, candidate, error, &rejected)) {
            if (versionRejected) *versionRejected = rejected;
            if (standaloneRequired && !rejected && m_updateGuard && m_prepareGuard) {
                QString ignored;
                bool prepareRejected = false;
                *standaloneRequired = m_prepareGuard(m_package, candidate, &ignored, &prepareRejected);
            }
            close(active);
            close(appDir);
            if (error && error->isEmpty()) *error = QObject::tr("The APK update is unavailable.");
            return false;
        }
        if (identical && !hasSplits) {
            close(active);
            close(appDir);
            return true;
        }
    }

    const QByteArray stagedName = (QStringLiteral(".active-") + QUuid::createUuid().toString()).toUtf8();
    if (active >= 0) close(active);
    if (mkdirat(appDir, stagedName.constData(), 02770) != 0) {
        if (newPackage) {
            close(appDir);
            unlinkat(m_rootFd, package.constData(), AT_REMOVEDIR);
        } else {
            close(appDir);
        }
        if (error) *error = QObject::tr("Cannot stage the APK set safely.");
        return false;
    }
    const int staged = openat(appDir, stagedName.constData(),
                              O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    const QByteArray stagedFile = QByteArray("/proc/self/fd/") + QByteArray::number(m_file);
    if (staged < 0 || fchmod(staged, 02770) != 0 || m_canceled.load() ||
        linkat(AT_FDCWD, stagedFile.constData(), staged, "base.apk", AT_SYMLINK_FOLLOW) != 0 ||
        fsync(staged) != 0) {
        if (staged >= 0) {
            unlinkat(staged, "base.apk", 0);
            close(staged);
        }
        unlinkat(appDir, stagedName.constData(), AT_REMOVEDIR);
        if (newPackage) {
            close(appDir);
            unlinkat(m_rootFd, package.constData(), AT_REMOVEDIR);
        } else {
            close(appDir);
        }
        if (error) *error = m_canceled.load() ? QObject::tr("Installation was canceled.")
                                              : QObject::tr("Cannot stage the APK safely.");
        return false;
    }
    close(staged);

    if (active < 0) {
#if defined(SYS_renameat2)
        const bool renamed = syscall(SYS_renameat2, appDir, stagedName.constData(),
                                     appDir, "active", 1) == 0;
#else
        const bool renamed = false;
#endif
        if (!renamed || fsync(appDir) != 0 || fsync(m_rootFd) != 0) {
            removeStagedApk(appDir, renamed ? QByteArray("active") : stagedName);
            close(appDir);
            if (newPackage) unlinkat(m_rootFd, package.constData(), AT_REMOVEDIR);
            if (error) *error = QObject::tr("Installation could not be saved reliably; check the app library.");
            return false;
        }
        close(appDir);
        return true;
    }

#if defined(SYS_renameat2)
    const unsigned exchange = 2;
    if (m_canceled.load() ||
        syscall(SYS_renameat2, appDir, stagedName.constData(), appDir, "active", exchange) != 0) {
        removeStagedApk(appDir, stagedName);
        close(appDir);
        if (error) *error = QObject::tr("This filesystem cannot atomically replace the APK set.");
        return false;
    }
    if (fsync(appDir) != 0) {
        const bool restored = syscall(SYS_renameat2, appDir, stagedName.constData(),
                                      appDir, "active", exchange) == 0;
        if (restored) {
            removeStagedApk(appDir, stagedName);
        }
        if (!restored || fsync(appDir) != 0)
            qWarning("APK update rollback could not be fully confirmed; inspect the app library.");
        close(appDir);
        if (error) *error = QObject::tr("The APK update could not be saved reliably; check the app library.");
        return false;
    }
    const QString oldSet = QStringLiteral("/proc/self/fd/%1/%2")
        .arg(appDir).arg(QString::fromUtf8(stagedName));
    if (!QDir(oldSet).removeRecursively() || fsync(appDir) != 0)
        qWarning("The APK updated, but its previous version could not be fully removed.");
    removeRpmCache(appDir);
    close(appDir);
    return true;
#else
    removeStagedApk(appDir, stagedName);
    close(appDir);
    if (error) *error = QObject::tr("This platform cannot atomically replace the APK set.");
    return false;
#endif
}
