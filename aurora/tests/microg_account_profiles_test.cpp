#include "../microg_account_profiles.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>

#include <cstdio>
#include <cstdlib>

static void check(bool condition, const char *message)
{
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir temporary;
    check(temporary.isValid(), "temporary directory");
    const QDir root(temporary.path());
    const QString services = QStringLiteral("services/data/services/data-microg/com.google.android.gms");
    check(root.mkpath(services + QStringLiteral("/databases")) &&
          root.mkpath(services + QStringLiteral("/cache/a")), "profile directories");
    const QString database = root.filePath(services + QStringLiteral("/databases/pluscontacts.db"));
    {
        QLibrary library(QStringLiteral("libsqlite3.so.0"));
        const auto openDb = reinterpret_cast<decltype(&sqlite3_open_v2)>(library.resolve("sqlite3_open_v2"));
        const auto execute = reinterpret_cast<decltype(&sqlite3_exec)>(library.resolve("sqlite3_exec"));
        const auto closeDb = reinterpret_cast<decltype(&sqlite3_close)>(library.resolve("sqlite3_close"));
        check(openDb && execute && closeDb, "load SQLite");
        sqlite3 *db = nullptr;
        check(openDb(QFile::encodeName(database).constData(), &db,
                     SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) == SQLITE_OK, "create database");
        check(execute(db, "CREATE TABLE owners (_id INTEGER, account_name TEXT, display_name TEXT, avatar TEXT)",
                      nullptr, nullptr, nullptr) == SQLITE_OK, "create table");
        check(execute(db, "INSERT INTO owners VALUES "
              "(1,'a@example.test','Old',NULL),"
              "(2,'a@example.test','Alice','https://lh3.googleusercontent.com/photo=s96-c'),"
              "(3,'b@example.test','Bob','https://example.test/other'),"
              "(4,'unrelated@example.test','Other',NULL),"
              "(5,'nul@example.test','Unsafe' || char(0) || 'name',NULL)", nullptr, nullptr, nullptr) == SQLITE_OK,
              "insert profiles");
        check(closeDb(db) == SQLITE_OK, "close fixture database");
    }
    const QString image = root.filePath(services + QStringLiteral("/cache/a/photo=s96-c"));
    QFile file(image);
    check(file.open(QIODevice::WriteOnly) && file.write("image") == 5, "create cached image");
    file.close();

    bool failed = true;
    const QStringList accounts = {QStringLiteral("a@example.test"), QStringLiteral("b@example.test"),
                                  QStringLiteral("missing@example.test")};
    QVariantList profiles = MicrogAccountProfiles::read(root.absolutePath(), accounts, &failed);
    check(!failed && profiles.size() == 3, "read profiles");
    const QVariantMap a = profiles.at(0).toMap();
    const QVariantMap b = profiles.at(1).toMap();
    const QVariantMap missing = profiles.at(2).toMap();
    check(a.value(QStringLiteral("displayName")).toString() == QLatin1String("Alice") &&
          a.value(QStringLiteral("photo")).toUrl() == QUrl::fromLocalFile(image), "name and cached photo");
    check(b.value(QStringLiteral("displayName")).toString() == QLatin1String("Bob") &&
          b.value(QStringLiteral("photo")).toUrl().isEmpty(), "reject non-Google avatar");
    check(missing.value(QStringLiteral("email")).toString() == accounts.at(2) &&
          missing.value(QStringLiteral("displayName")).toString().isEmpty() &&
          missing.value(QStringLiteral("photo")).toUrl().isEmpty(), "missing profile fallback");
    const QVariantList invalidName = MicrogAccountProfiles::read(root.absolutePath(),
        {QStringLiteral("nul@example.test")}, &failed);
    check(!failed && invalidName.at(0).toMap().value(QStringLiteral("displayName")).toString().isEmpty(),
          "reject control characters after embedded NUL");
    check(QFile::remove(image), "remove cached photo");
    profiles = MicrogAccountProfiles::read(root.absolutePath(), accounts, &failed);
    check(!failed && profiles.at(0).toMap().value(QStringLiteral("photo")).toUrl().isEmpty(),
          "uncached photo fallback");
    check(QFile::remove(database), "remove database");
    profiles = MicrogAccountProfiles::read(root.absolutePath(), accounts, &failed);
    check(!failed && profiles.size() == 3, "missing profile database fallback");
    QFile invalid(database);
    check(invalid.open(QIODevice::WriteOnly) && invalid.write("invalid") == 7, "create corrupt database");
    invalid.close();
    profiles = MicrogAccountProfiles::read(root.absolutePath(), accounts, &failed);
    check(failed && profiles.size() == 3, "invalid database reported");
    return 0;
}
