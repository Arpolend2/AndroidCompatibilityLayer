#ifndef ANDROID_COMPATIBILITY_LAYER_MICROG_ACCOUNT_PROFILES_H
#define ANDROID_COMPATIBILITY_LAYER_MICROG_ACCOUNT_PROFILES_H

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLibrary>
#include <QStringList>
#include <QUrl>
#include <QVariantList>

#include "sqlite/sqlite3.h"

namespace MicrogAccountProfiles {

class ProfileDatabase {
public:
    ProfileDatabase() : library(QStringLiteral("libsqlite3.so.0")) {}
    ~ProfileDatabase() { if (db) close(db); }

    bool open(const QString &path)
    {
        openDb = reinterpret_cast<decltype(openDb)>(library.resolve("sqlite3_open_v2"));
        close = reinterpret_cast<decltype(close)>(library.resolve("sqlite3_close"));
        busyTimeout = reinterpret_cast<decltype(busyTimeout)>(library.resolve("sqlite3_busy_timeout"));
        prepare = reinterpret_cast<decltype(prepare)>(library.resolve("sqlite3_prepare_v2"));
        bindText = reinterpret_cast<decltype(bindText)>(library.resolve("sqlite3_bind_text"));
        step = reinterpret_cast<decltype(step)>(library.resolve("sqlite3_step"));
        columnText = reinterpret_cast<decltype(columnText)>(library.resolve("sqlite3_column_text"));
        columnBytes = reinterpret_cast<decltype(columnBytes)>(library.resolve("sqlite3_column_bytes"));
        finalize = reinterpret_cast<decltype(finalize)>(library.resolve("sqlite3_finalize"));
        if (!openDb || !close || !busyTimeout || !prepare || !bindText || !step ||
            !columnText || !columnBytes || !finalize)
            return false;
        if (openDb(QFile::encodeName(path).constData(), &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK)
            return false;
        return busyTimeout(db, 50) == SQLITE_OK;
    }

    bool profile(const QString &email, QString *name, QString *avatar)
    {
        sqlite3_stmt *statement = nullptr;
        if (prepare(db, "SELECT display_name, avatar FROM owners WHERE account_name = ? ORDER BY _id DESC LIMIT 1",
                    -1, &statement, nullptr) != SQLITE_OK)
            return false;
        const QByteArray value = email.toUtf8();
        bool ok = bindText(statement, 1, value.constData(), value.size(), SQLITE_TRANSIENT) == SQLITE_OK;
        if (ok) {
            const int result = step(statement);
            ok = result == SQLITE_ROW || result == SQLITE_DONE;
            if (result == SQLITE_ROW) {
                const unsigned char *text = columnText(statement, 0);
                if (text) *name = QString::fromUtf8(reinterpret_cast<const char *>(text), columnBytes(statement, 0));
                text = columnText(statement, 1);
                if (text) *avatar = QString::fromUtf8(reinterpret_cast<const char *>(text), columnBytes(statement, 1));
            }
        }
        if (finalize(statement) != SQLITE_OK) ok = false;
        return ok;
    }

private:
    QLibrary library;
    sqlite3 *db = nullptr;
    decltype(&sqlite3_open_v2) openDb = nullptr;
    decltype(&sqlite3_close) close = nullptr;
    decltype(&sqlite3_busy_timeout) busyTimeout = nullptr;
    decltype(&sqlite3_prepare_v2) prepare = nullptr;
    decltype(&sqlite3_bind_text) bindText = nullptr;
    decltype(&sqlite3_step) step = nullptr;
    decltype(&sqlite3_column_text) columnText = nullptr;
    decltype(&sqlite3_column_bytes) columnBytes = nullptr;
    decltype(&sqlite3_finalize) finalize = nullptr;
};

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

    {
        ProfileDatabase db;
        const bool dbOpen = usable && !accounts.isEmpty() && db.open(dbPath);
        if (usable && !accounts.isEmpty() && !dbOpen && failed) *failed = true;
        for (const QString &email : accounts) {
            QString displayName;
            QUrl photo;
            if (dbOpen) {
                QString avatarValue;
                if (!db.profile(email, &displayName, &avatarValue)) {
                    if (failed) *failed = true;
                } else {
                    displayName = displayName.trimmed();
                    bool validName = displayName.size() <= 512;
                    for (const QChar ch : displayName)
                        if (ch.category() == QChar::Other_Control) { validName = false; break; }
                    if (!validName) displayName.clear();

                    const QUrl avatar(avatarValue);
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
    }
    return result;
}

}
#endif
