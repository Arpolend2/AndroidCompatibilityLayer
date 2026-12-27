#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_APP_EXPANSION_PUBLICATION_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_APP_EXPANSION_PUBLICATION_H

#include <QDirIterator>
#include <QFile>
#include <QList>
#include <QObject>

#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

class ExpansionPublication
{
    struct Entry {
        int parent;
        QByteArray name;
        dev_t device;
        ino_t inode;
    };
public:
    ~ExpansionPublication() { discard(); }

    void discard()
    {
        if (!m_committed) {
            for (int i = m_files.size() - 1; i >= 0; --i) {
                const Entry &file = m_files[i];
                struct stat current;
                if (fstatat(file.parent, file.name.constData(), &current, AT_SYMLINK_NOFOLLOW) != 0) {
                    if (errno != ENOENT) qWarning("Could not inspect a shared expansion file during rollback.");
                } else if (!S_ISREG(current.st_mode) || current.st_dev != file.device ||
                           current.st_ino != file.inode || unlinkat(file.parent, file.name.constData(), 0) != 0 ||
                           fsync(file.parent) != 0) {
                    qWarning("Could not roll back a shared expansion file.");
                }
            }
            for (int i = m_directories.size() - 1; i >= 0; --i)
                if (unlinkat(m_directories[i].parent, m_directories[i].name.constData(), AT_REMOVEDIR) != 0 &&
                    errno != ENOENT)
                    qWarning("Could not remove a staged shared expansion directory.");
        }
        for (const Entry &entry : m_files) close(entry.parent);
        for (const Entry &entry : m_directories) close(entry.parent);
        m_files.clear();
        m_directories.clear();
    }

    static bool stage(const QString &sourceRoot, const QString &package, int pending, int expected, QString *error)
    {
        if (expected <= 0) return true;
        QStringList directories{sourceRoot};
        int count = 0;
        if (!scan(sourceRoot, package, error, [&](const QFileInfo &entry, const QStringList &) {
            if (entry.isDir()) {
                directories.append(entry.filePath());
                return true;
            }
            ++count;
            return sync(entry.filePath(), false);
        }) || count != expected) {
            if (error && error->isEmpty()) *error = QObject::tr("Cannot stage all XAPK expansion files.");
            return false;
        }
        for (int i = directories.size() - 1; i >= 0; --i) {
            if (!sync(directories.at(i), true)) {
                if (error) *error = QObject::tr("Cannot save the staged XAPK expansion directory.");
                return false;
            }
        }
        if (renameat(AT_FDCWD, QFile::encodeName(sourceRoot).constData(), pending, "expansions") != 0) {
            if (error) *error = QObject::tr("Cannot stage the XAPK expansion directory.");
            return false;
        }
        return true;
    }

    bool prepare(const QString &sourceRoot, const QString &package, int appDir, QString *error, int expected = -1)
    {
        if (!scan(sourceRoot, package, error, [&](const QFileInfo &entry, const QStringList &parts) {
            return entry.isDir() || publish(entry, parts, appDir, error);
        }))
            return false;
        if (expected >= 0 && addedCount() + keptCount() != expected) {
            if (error) *error = QObject::tr("Not every XAPK expansion file could be published.");
            return false;
        }
        return true;
    }

    void commit() { m_committed = true; }
    int addedCount() const { return m_files.size(); }
    int keptCount() const { return m_kept; }

private:
    static bool sync(const QString &path, bool directory)
    {
        const int fd = open(QFile::encodeName(path).constData(),
                            O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | (directory ? O_DIRECTORY : 0));
        struct stat status;
        const bool ok = fd >= 0 && fstat(fd, &status) == 0 &&
            (directory ? S_ISDIR(status.st_mode) : S_ISREG(status.st_mode)) && fsync(fd) == 0;
        if (fd >= 0) close(fd);
        return ok;
    }

    template <typename Visitor>
    static bool scan(const QString &sourceRoot, const QString &package, QString *error, Visitor visit)
    {
        const QFileInfo root(sourceRoot);
        if (!root.isDir() || root.isSymLink()) {
            if (error) *error = QObject::tr("Cannot open the staged expansion files safely.");
            return false;
        }
        const QString appPrefix = QStringLiteral("apps/") + package + QLatin1Char('/');
        const QString common = appPrefix + QStringLiteral("sdcard/Android/");
        const QString obbPrefix = common + QStringLiteral("obb/") + package + QLatin1Char('/');
        const QString dataPrefix = common + QStringLiteral("data/") + package + QLatin1Char('/');
        QDirIterator it(sourceRoot, QDir::AllEntries | QDir::NoDotAndDotDot |
                        QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            const QFileInfo entry = it.fileInfo();
            if (entry.isSymLink() || (!entry.isDir() && !entry.isFile())) {
                if (error) *error = QObject::tr("The imported expansion files contain an unsafe entry.");
                return false;
            }
            QStringList parts;
            if (entry.isFile()) {
                const QString relative = QDir(sourceRoot).relativeFilePath(entry.filePath());
                if (!relative.startsWith(obbPrefix) && !relative.startsWith(dataPrefix)) {
                    if (error) *error = QObject::tr("XAPK expansion files must belong to the imported app.");
                    return false;
                }
                parts = relative.mid(appPrefix.size()).split(QLatin1Char('/'));
                if (parts.size() < 5 || parts.contains(QString()) || parts.contains(QStringLiteral(".")) ||
                    parts.contains(QStringLiteral(".."))) {
                    if (error) *error = QObject::tr("The imported expansion path is invalid.");
                    return false;
                }
            }
            if (!visit(entry, parts)) return false;
        }
        return true;
    }

    bool publish(const QFileInfo &entry, const QStringList &parts, int appDir, QString *error)
    {
        const auto fail = [error](const QString &message) {
            if (error) *error = message;
            return false;
        };
        int current = fcntl(appDir, F_DUPFD_CLOEXEC, 0);
        if (current < 0) return fail(QObject::tr("Cannot open shared expansion storage."));
        for (int i = 0; i + 1 < parts.size(); ++i) {
            const QByteArray name = QFile::encodeName(parts.at(i));
            const bool created = mkdirat(current, name.constData(), 02770) == 0;
            if (!created && errno != EEXIST) {
                close(current);
                return fail(QObject::tr("Cannot create shared expansion storage."));
            }
            if (created) {
                const int parent = fcntl(current, F_DUPFD_CLOEXEC, 0);
                if (parent < 0) {
                    unlinkat(current, name.constData(), AT_REMOVEDIR);
                    close(current);
                    return fail(QObject::tr("Cannot track shared expansion storage."));
                }
                m_directories.append(Entry{parent, name, 0, 0});
            }
            const int next = openat(current, name.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            const bool saved = next >= 0 && (!created || fchmod(next, 02770) == 0) && fsync(current) == 0;
            close(current);
            if (!saved) {
                if (next >= 0) close(next);
                return fail(QObject::tr("Cannot access shared expansion storage safely."));
            }
            current = next;
        }
        const QByteArray source = QFile::encodeName(entry.filePath());
        const int file = open(source.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
        struct stat st;
        const bool data = parts.at(2) == QLatin1String("data");
        if (file < 0 || fstat(file, &st) != 0 || !S_ISREG(st.st_mode) ||
            fchmod(file, data ? 0660 : 0640) != 0 || fsync(file) != 0) {
            if (file >= 0) close(file);
            close(current);
            return fail(QObject::tr("Cannot prepare an imported expansion file."));
        }
        close(file);
        const QByteArray name = QFile::encodeName(parts.last());
        if (linkat(AT_FDCWD, source.constData(), current, name.constData(), 0) == 0) {
            m_files.append(Entry{current, name, st.st_dev, st.st_ino});
            struct stat linked;
            if (fstatat(current, name.constData(), &linked, AT_SYMLINK_NOFOLLOW) != 0 ||
                !S_ISREG(linked.st_mode) || linked.st_dev != st.st_dev || linked.st_ino != st.st_ino ||
                fsync(current) != 0)
                return fail(QObject::tr("Cannot save the shared expansion file."));
        } else {
            struct stat existing;
            const bool kept = errno == EEXIST &&
                fstatat(current, name.constData(), &existing, AT_SYMLINK_NOFOLLOW) == 0 &&
                S_ISREG(existing.st_mode) && fsync(current) == 0;
            close(current);
            if (!kept) return fail(QObject::tr("Cannot publish the shared expansion file safely."));
            ++m_kept;
        }
        return true;
    }

    QList<Entry> m_files, m_directories;
    bool m_committed = false;
    int m_kept = 0;
};

#endif
