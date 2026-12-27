#include "../../core/src/sqlite/mg_sqlite.h"
#include <sqlite3.h>
#include <stdbool.h>
#include <stdlib.h>

const char *megler_data_dir(void) { return ""; }
bool mg_flag(const char *name) { (void)name; return false; }
char *mg_fs_app_path_host(const char *path) { (void)path; return NULL; }
char *mg_fs_host_path(const char *path) { (void)path; return NULL; }

int test_runtime_sqlite(const char *path)
{
    sqlite3 *db = NULL;
    sqlite3_stmt *statement = NULL;
    int rc;
    if (!mg_sqlite_start()) return 1;
    rc = sqlite3_open_v2(path, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, "megler");
    if (rc == SQLITE_OK)
        rc = sqlite3_exec(db, "CREATE VIRTUAL TABLE docs USING fts5(body);"
                              "INSERT INTO docs VALUES ('sample');", NULL, NULL, NULL);
    if (rc == SQLITE_OK)
        rc = sqlite3_prepare_v2(db, "SELECT count(*) FROM docs WHERE docs MATCH 'sample'",
                                -1, &statement, NULL);
    if (rc == SQLITE_OK)
        rc = sqlite3_step(statement) == SQLITE_ROW && sqlite3_column_int(statement, 0) == 1
            ? SQLITE_OK : SQLITE_ERROR;
    if (statement) sqlite3_finalize(statement);
    if (db) sqlite3_close(db);
    return rc;
}
