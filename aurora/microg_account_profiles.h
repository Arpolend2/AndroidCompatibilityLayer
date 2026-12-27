#ifndef ANDROID_COMPATIBILITY_LAYER_MICROG_ACCOUNT_PROFILES_H
#define ANDROID_COMPATIBILITY_LAYER_MICROG_ACCOUNT_PROFILES_H

#include <QDir>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStringList>
#include <QUrl>
#include <QUuid>
#include <QVariantList>

namespace MicrogAccountProfiles {

inline bool safePath(const QDir &root, const QStringList &parts, bool lastIsFile)
{
    QString current = root.absolutePath();
    for (int i = 0; i < parts.size(); ++i) {
        current = QDir(current).filePath(parts.at(i));
        const QFileInfo info(current);
        if (info.isSymLink() || !info.exists() ||
            (i == parts.size() - 1 && lastIsFile ? !info.isFile() : !info.isDir()))
            return false;
    }
    return true;
}

inline QVariantList read(const QString &basePath, const QStringList &accounts, bool *failed)
{
    if (failed) *failed = false;
    QVariantList result;
    const QDir base(basePath);
    const QStringList prefix = {QStringLiteral("services"), QStringLiteral("data"),
        QStringLiteral("services"), QStringLiteral("data-microg"), QStringLiteral("com.google.android.gms")};
    QStringList dbParts = prefix;
    dbParts << QStringLiteral("databases") << QStringLiteral("pluscontacts.db");
    const QString dbPath = base.filePath(dbParts.join(QLatin1Char('/')));
    const QFileInfo dbInfo(dbPath);
    const bool present = dbInfo.exists() || dbInfo.isSymLink();
    const bool usable = present && safePath(base, dbParts, true);
    if (present && !usable && failed) *failed = true;

    const QString connection = QStringLiteral("microg-profile-") + QUuid::createUuid().toString();
    {
        QSqlDatabase db;
        if (usable && !accounts.isEmpty()) {
            db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(dbPath);
            db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=50"));
            if (!db.open() && failed) *failed = true;
        }
        for (const QString &email : accounts) {
            QString displayName;
            QUrl photo;
            if (db.isOpen()) {
                QSqlQuery query(db);
                query.prepare(QStringLiteral(
                    "SELECT display_name, avatar FROM owners WHERE account_name = ? ORDER BY _id DESC LIMIT 1"));
                query.addBindValue(email);
                if (!query.exec()) {
                    if (failed) *failed = true;
                } else if (query.next()) {
                    displayName = query.value(0).toString().trimmed();
                    bool validName = displayName.size() <= 512;
                    for (const QChar ch : displayName)
                        if (ch.category() == QChar::Other_Control) { validName = false; break; }
                    if (!validName) displayName.clear();

                    const QUrl avatar(query.value(1).toString());
                    const QString host = avatar.host().toLower();
                    const QString filename = avatar.fileName(QUrl::FullyDecoded);
                    QStringList photoParts = prefix;
                    photoParts << QStringLiteral("cache") << QStringLiteral("a") << filename;
                    if (avatar.scheme() == QLatin1String("https") &&
                        (host == QLatin1String("googleusercontent.com") ||
                         host.endsWith(QLatin1String(".googleusercontent.com"))) &&
                        avatar.userInfo().isEmpty() && (avatar.port() == -1 || avatar.port() == 443) &&
                        !avatar.hasQuery() && !avatar.hasFragment() && !filename.isEmpty() &&
                        filename != QLatin1String(".") && filename != QLatin1String("..") &&
                        !filename.contains(QLatin1Char('/')) && !filename.contains(QLatin1Char('\\')) &&
                        safePath(base, photoParts, true)) {
                        const QString path = base.filePath(photoParts.join(QLatin1Char('/')));
                        if (QFileInfo(path).size() <= 5 * 1024 * 1024)
                            photo = QUrl::fromLocalFile(path);
                    }
                }
            }
            QVariantMap profile;
            profile.insert(QStringLiteral("email"), email);
            profile.insert(QStringLiteral("displayName"), displayName);
            profile.insert(QStringLiteral("photo"), photo);
            result.append(profile);
        }
        if (db.isValid()) db.close();
    }
    if (QSqlDatabase::contains(connection)) QSqlDatabase::removeDatabase(connection);
    return result;
}

}
#endif
