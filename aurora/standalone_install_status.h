#ifndef ACL_STANDALONE_INSTALL_STATUS_H
#define ACL_STANDALONE_INSTALL_STATUS_H

#include "standalone_diagnostic_registry.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSet>

#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace StandaloneInstallStatus {

enum class State { Unknown, Absent, Installed };
enum class VersionState { Missing, Invalid, Known };

struct RpmVersion {
    QString version;
    QString release;
    VersionState state = VersionState::Missing;
    bool known() const { return state == VersionState::Known; }
};

inline bool removeConfirmedRpmCache(const QString &appPath, const QString &package,
                                    const RpmVersion &installed, QString *error)
{
    if (error) error->clear();
    const QString id = StandaloneDiagnosticRegistry::idForPackage(package);
    if (!installed.known() || id.isEmpty() || appPath.isEmpty()) return true;
    const QFileInfo app(appPath);
    const QDir cache(QDir(appPath).filePath(QStringLiteral("standalone-rpm")));
    const QFileInfo directory(cache.path());
    if (!directory.exists() && !directory.isSymLink()) return true;
    auto fail = [error]() {
        if (error) *error = QStringLiteral("Could not remove the confirmed standalone RPM cache.");
        return false;
    };
    if (app.isSymLink() || directory.isSymLink() || !directory.isDir() || !directory.isReadable())
        return fail();
    const QString prefix = id + QLatin1Char('-') + installed.version + QLatin1Char('-') +
        installed.release + QLatin1Char('.');
    bool removed = false;
    for (const QString &abi : {QStringLiteral("aarch64"), QStringLiteral("armv7hl"), QStringLiteral("x86_64")}) {
        const QString path = cache.filePath(prefix + abi + QStringLiteral(".rpm"));
        const QFileInfo rpm(path);
        if (!rpm.exists() && !rpm.isSymLink()) continue;
        if (rpm.isSymLink() || !rpm.isFile() || !QFile::remove(path)) return fail();
        removed = true;
    }
    if (removed) {
        const QString metadata = cache.filePath(QStringLiteral(".rpm-cache.json"));
        const QFileInfo file(metadata);
        if ((file.exists() || file.isSymLink()) &&
            (file.isSymLink() || !file.isFile() || !QFile::remove(metadata)))
            return fail();
    }
    return true;
}

class UninstallVisibility {
public:
    bool observe(const QString &package, State state)
    {
        if (state == State::Installed) {
            m_installed.insert(package);
            return m_hidden.remove(package);
        }
        if (state == State::Absent && m_installed.remove(package)) {
            m_hidden.insert(package);
            return true;
        }
        return false;
    }

    bool hidden(const QString &package) const { return m_hidden.contains(package); }
    QSet<QString> hiddenPackages() const { return m_hidden; }
    void forget(const QString &package) { m_installed.remove(package); m_hidden.remove(package); }

private:
    QSet<QString> m_installed;
    QSet<QString> m_hidden;
};

class Directory {
public:
    explicit Directory(int fd) : m_fd(fd) {}
    ~Directory() { if (m_fd >= 0) ::close(m_fd); }
    Directory(const Directory &) = delete;
    Directory &operator=(const Directory &) = delete;
    int get() const { return m_fd; }
private:
    int m_fd;
};

inline bool readFile(int directory, const char *name, int limit, QByteArray *result, int *failure)
{
    const int fd = ::openat(directory, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) {
        *failure = errno;
        return false;
    }
    Directory file(fd);
    struct stat statBuffer;
    if (::fstat(fd, &statBuffer) != 0 || !S_ISREG(statBuffer.st_mode)) return false;
    result->clear();
    char buffer[256];
    for (;;) {
        const ssize_t count = ::read(fd, buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) return false;
        if (count == 0) return true;
        result->append(buffer, int(count));
        if (result->size() > limit) return false;
    }
}

inline State query(const QString &package, const QString &organizationRoot,
                   const QByteArray &managerCertificateId, const QByteArray &signingCertificate,
                   RpmVersion *rpmVersion = nullptr)
{
    if (rpmVersion) *rpmVersion = {};
    const QString id = StandaloneDiagnosticRegistry::idForPackage(package);
    if (id.isEmpty() || organizationRoot.isEmpty() ||
        managerCertificateId != "1d8521d0b43315e104e30ed29c4a668343d6b3421438e21a3275139644b61e10" ||
        QCryptographicHash::hash(signingCertificate, QCryptographicHash::Sha256).toHex() !=
            "2ad68fead24760f9dc2a56274c2fd77ee3426ecdc7360890af459d81b8e2af86")
        return State::Unknown;
    Directory root(::open(QFile::encodeName(organizationRoot).constData(),
                          O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
    if (root.get() < 0) return State::Unknown;
    Directory manager(::openat(root.get(), "appmanager", O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
    if (manager.get() < 0) return State::Unknown;
    Directory runtime(::openat(manager.get(), "android-runtime", O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
    if (runtime.get() < 0) return State::Unknown;
    QByteArray bytes;
    int failure = 0;
    if (!readFile(runtime.get(), ".standalone-abi", 16, &bytes, &failure)) return State::Unknown;
    static const QRegularExpression abi(QStringLiteral("\\A[1-9][0-9]{0,8}\\z"));
    if (!abi.match(QString::fromLatin1(bytes.trimmed())).hasMatch()) return State::Unknown;
    const QByteArray appName = id.mid(29).toLatin1();
    const int fd = ::openat(root.get(), appName.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return errno == ENOENT ? State::Absent : State::Unknown;
    Directory markerDirectory(fd);
    failure = 0;
    if (!readFile(markerDirectory.get(), "installed", 512, &bytes, &failure))
        return failure == ENOENT ? State::Absent : State::Unknown;
    const QByteArray identity = package.toLatin1() + '\n';
    if (!bytes.startsWith(identity)) return State::Unknown;
    if (rpmVersion && bytes != identity) {
        rpmVersion->state = VersionState::Invalid;
        const QList<QByteArray> fields = bytes.split('\n');
        static const QRegularExpression component(QStringLiteral("\\A[0-9A-Za-z._+~]{1,128}\\z"));
        if (fields.size() == 4 && fields.last().isEmpty()) {
            const QString version = QString::fromLatin1(fields.at(1));
            const QString release = QString::fromLatin1(fields.at(2));
            if (component.match(version).hasMatch() && component.match(release).hasMatch()) {
                rpmVersion->version = version;
                rpmVersion->release = release;
                rpmVersion->state = VersionState::Known;
            }
        }
    }
    return State::Installed;
}

}
#endif
