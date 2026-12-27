#ifndef ACL_STANDALONE_DIAGNOSTIC_REGISTRY_H
#define ACL_STANDALONE_DIAGNOSTIC_REGISTRY_H

#include <QDir>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>

namespace StandaloneDiagnosticRegistry {

inline QString appIdFromExecutable(const QString &executable)
{
    static const QRegularExpression installed(QStringLiteral(
        "\\A/opt/app/(ru\\.androidcompatibilitylayer\\.Android[0-9a-f]{24})/"
        "[A-Za-z0-9][A-Za-z0-9.+~_-]*/bin/\\1\\z"));
    static const QRegularExpression direct(QStringLiteral(
        "\\A/usr/bin/(ru\\.androidcompatibilitylayer\\.Android[0-9a-f]{24})\\z"));
    QRegularExpressionMatch match = direct.match(executable);
    if (!match.hasMatch()) match = installed.match(executable);
    return match.hasMatch() ? match.captured(1) : QString();
}

inline bool validId(const QString &id)
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\Aru\\.androidcompatibilitylayer\\.Android[0-9a-f]{24}\\z"));
    return pattern.match(id).hasMatch();
}

inline bool validPackage(const QString &package)
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\A[A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z_][A-Za-z0-9_]*)+\\z"));
    return package.size() <= 255 && pattern.match(package).hasMatch();
}

inline QString idForPackage(const QString &package)
{
    if (!validPackage(package)) return QString();
    const QByteArray digest = QCryptographicHash::hash(
        QByteArray("acl-standalone-id-v1:") + package.toLatin1(), QCryptographicHash::Sha256).toHex();
    return QStringLiteral("ru.androidcompatibilitylayer.Android") + QString::fromLatin1(digest.left(24));
}

inline QString directory(const QString &root)
{
    return QDir(root).filePath(QStringLiteral("standalone-diagnostic-registry"));
}

inline QString lookupInDirectory(const QString &root, const QString &dir, const QString &id)
{
    if (root.isEmpty() || !validId(id) || QFileInfo(root).isSymLink() ||
        QFileInfo(dir).isSymLink()) return QString();
    const QString path = QDir(dir).filePath(id);
    if (QFileInfo(path).isSymLink()) return QString();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return QString();
    const QByteArray data = file.read(256);
    const QString package = QString::fromLatin1(data);
    return file.error() == QFile::NoError && file.atEnd() && validPackage(package)
        ? package : QString();
}

inline QString lookup(const QString &root, const QString &id)
{
    return lookupInDirectory(root, directory(root), id);
}

inline bool store(const QString &root, const QString &dir, const QString &id, const QString &package)
{
    if (root.isEmpty() || !QFileInfo(root).isDir() || QFileInfo(root).isSymLink() ||
        !validId(id) || !validPackage(package))
        return false;
    if (QFileInfo(dir).isSymLink() || !QDir().mkpath(dir)) return false;
    QLockFile lock(QDir(dir).filePath(QStringLiteral(".lock")));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(5000)) return false;
    const QString target = QDir(dir).filePath(id);
    if (QFileInfo(target).exists() || QFileInfo(target).isSymLink())
        return lookupInDirectory(root, dir, id) == package;
    const QByteArray value = package.toLatin1();
    QSaveFile file(target);
    return file.open(QIODevice::WriteOnly) && file.write(value) == value.size() && file.commit();
}

inline bool reserve(const QString &root, const QString &id, const QString &package)
{
    if (root.isEmpty() || !validId(id) || !validPackage(package)) return false;
    const QString existing = QDir(directory(root)).filePath(id);
    if (QFileInfo(directory(root)).isSymLink() ||
        ((QFileInfo(existing).exists() || QFileInfo(existing).isSymLink()) &&
         lookup(root, id) != package)) return false;
    return store(root, QDir(root).filePath(QStringLiteral("standalone-id-reservations")), id, package);
}

inline bool save(const QString &root, const QString &rpmFile, const QString &package)
{
    static const QRegularExpression filename(QStringLiteral(
        "\\A(ru\\.androidcompatibilitylayer\\.Android[0-9a-f]{24})-"
        "[A-Za-z0-9][A-Za-z0-9._+~]{0,127}-[A-Za-z0-9][A-Za-z0-9._+~]{0,127}"
        "\\.(?:aarch64|armv7hl|x86_64)\\.rpm\\z"));
    const QFileInfo rpm(rpmFile);
    const QRegularExpressionMatch match = filename.match(rpm.fileName());
    return rpm.isFile() && !rpm.isSymLink() && match.hasMatch() &&
        store(root, directory(root), match.captured(1), package);
}
}
#endif
