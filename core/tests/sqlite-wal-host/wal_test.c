#include <assert.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define mg_sqlite_read_wal checked_read_wal
#include "../../src/drivers/mg_java_sqlite.c"
#undef mg_sqlite_read_wal

bool mg_sqlite_read_wal(void *handle);
static bool fail_wal_setup;
bool checked_read_wal(void *handle)
{
    return !fail_wal_setup && mg_sqlite_read_wal(handle);
}

const char *megler_data_dir(void) { return "/tmp"; }
char *mg_fs_app_path_host(const char *path) { (void)path; return NULL; }
static const char *host_path;
char *mg_fs_host_path(const char *path)
{
    return !strcmp(path, "/data/data/test/probe.db") ? strdup(host_path) : NULL;
}
static const char *db_path;
const char *mg_dvm_string_utf8(mg_jobj *string) { (void)string; return db_path; }

static void check_open(const char *path, int flags)
{
    sqlite3 *db = NULL;
    sqlite3_stmt *stmt = NULL;
    mg_jvalue args[2] = {{0}};
    mg_jcall call = {0};
    int rc;
    host_path = path;
    db_path = "/data/data/test/probe.db";
    args[1].i = flags;
    call.args = args;
    Sqlite_open(&call);
    db = (sqlite3 *)(mg_addr)call.ret.j;
    assert(db);
    rc = sqlite3_prepare_v2(db, "SELECT value FROM probe", -1, &stmt, NULL);
    if (rc != SQLITE_OK) fprintf(stderr, "prepare: %s\n", sqlite3_errmsg(db));
    assert(rc == SQLITE_OK);
    assert(sqlite3_step(stmt) == SQLITE_ROW && sqlite3_column_int(stmt, 0) == 13);
    assert(sqlite3_step(stmt) == SQLITE_DONE);
    assert(sqlite3_finalize(stmt) == SQLITE_OK);
    args[0].j = call.ret.j;
    Sqlite_close(&call);
}

int main(int argc, char **argv)
{
    mg_jvalue args[2] = {{0}};
    mg_jcall call = {0};
    assert(argc == 4);
    check_open(argv[1], 1);
    check_open(argv[2], 0);
    host_path = argv[3];
    fail_wal_setup = true;
    args[1].i = 1;
    call.args = args;
    Sqlite_open(&call);
    assert(call.ret.j == 0);
    assert(strstr(g_open_error, "WAL") != NULL);
    puts("SQLite WAL guest VFS check passed");
    return 0;
}
