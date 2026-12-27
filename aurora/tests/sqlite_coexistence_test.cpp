#include <QCoreApplication>
#include <QDir>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QVariant>

#include <cstdio>
#include <cstring>
#include <dlfcn.h>

static bool systemSqlite(const QString &path)
{
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("system"));
    db.setDatabaseName(path);
    if (!db.open()) return false;
    QSqlQuery query(db);
    return query.exec(QStringLiteral("PRAGMA journal_mode=WAL")) && query.next() &&
        query.value(0).toString().compare(QStringLiteral("wal"), Qt::CaseInsensitive) == 0 &&
        query.exec(QStringLiteral("CREATE TABLE owners (name TEXT)")) &&
        query.exec(QStringLiteral("INSERT INTO owners VALUES ('Alice')"));
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc != 3 || (std::strcmp(argv[2], "system-first") && std::strcmp(argv[2], "runtime-first")))
        return 2;
    QTemporaryDir directory;
    if (!directory.isValid()) return 1;
    const QDir root(directory.path());
    const bool systemFirst = std::strcmp(argv[2], "system-first") == 0;
    if (systemFirst &&
        (!dlopen("libsqlite3.so.0", RTLD_NOW | RTLD_GLOBAL) ||
         !systemSqlite(root.filePath(QStringLiteral("system.db"))))) return 1;
    void *library = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);
    if (!library) {
        std::fprintf(stderr, "dlopen failed: %s\n", dlerror());
        return 1;
    }
    if (dlsym(library, "sqlite3_open_v2")) {
        std::fprintf(stderr, "embedded SQLite is exported\n");
        return 1;
    }
    typedef int (*TestRuntimeSqlite)(const char *);
    TestRuntimeSqlite run = reinterpret_cast<TestRuntimeSqlite>(dlsym(library, "test_runtime_sqlite"));
    const QByteArray runtimePath = root.filePath(QStringLiteral("runtime.db")).toLocal8Bit();
    if (!run || run(runtimePath.constData()) != 0) {
        std::fprintf(stderr, "embedded SQLite test failed\n");
        return 1;
    }
    if (!systemFirst && !systemSqlite(root.filePath(QStringLiteral("system.db")))) return 1;
    const QByteArray secondRuntimePath = root.filePath(QStringLiteral("runtime-second.db")).toLocal8Bit();
    if (run(secondRuntimePath.constData()) != 0) return 1;
    {
        QSqlQuery query(QSqlDatabase::database(QStringLiteral("system")));
        if (!query.exec(QStringLiteral("SELECT name FROM owners")) || !query.next() ||
            query.value(0).toString() != QLatin1String("Alice"))
            return 1;
    }
    QSqlDatabase::removeDatabase(QStringLiteral("system"));
    std::puts("Both SQLite implementations work independently");
    return 0;
}
