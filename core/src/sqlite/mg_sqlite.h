/*
 * SQLite inside the core.
 *
 * SQLite is not part of this repository. Where its amalgamation has been put
 * (build/sqlite/sqlite3.c and sqlite3.h, tools/sqlite-fetch.sh) the build
 * scripts define MG_HAVE_SQLITE and name that folder as an include path, and
 * mg_sqlite.c compiles the amalgamation into the core with an operating
 * system layer of this core's own under it: files through the host layer
 * (mg_file), so that a database is the same file handled the same way on
 * every host, locks kept for the process's connections and taken on the file
 * for other processes' (Google Play services' databases are every app's), and
 * mutexes that are the host layer's locks. Where it has not, everything here
 * compiles to nothing, mg_sqlite_available is false, and whoever wants a
 * database says so in the log (drivers/mg_java_sqlite.c).
 *
 * Built: thread-safe (serialized), no loading of extensions, no shared
 * libraries of any kind, temporary tables in memory, full-text search (FTS3,
 * FTS4, FTS5) as Android's own build has it. No write-ahead log: that needs
 * memory shared between connections, which this layer does not give; a
 * database asked to use one stays with its rollback journal, which is what
 * SQLite itself does on a file system without shared memory.
 */
#ifndef MG_SQLITE_H
#define MG_SQLITE_H

#include "../mg_base.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Whether this build has SQLite in it. */
bool mg_sqlite_available(void);
/*
 * Makes SQLite ready: its mutexes and its file layer are this core's, said to
 * it before its first use. Safe to call any number of times, from any thread.
 * False where there is no SQLite, or it would not start.
 */
bool mg_sqlite_start(void);
/* How many of this process's connections hold a lock on their database now, which other processes' may be waiting on. */
int mg_sqlite_locks_held(void);
/*
 * The app is being suspended, and Windows will freeze its process as it is: from this call until mg_sqlite_resume no
 * thread begins to read or write a database (it waits, holding no lock), those in the middle of a read or a transaction
 * go on to its end, and a writer waiting for readers does not keep them out while it waits (mg_sqlite.c, "The app
 * suspended"). Waits up to `ms` for the locks held to be let go: true when none is left, and where one is, false, with
 * the log saying which file, at what level, and by which thread.
 */
bool mg_sqlite_settle(int ms);
/* The app is back: the threads that waited go on. (Left uncalled, they go on by themselves after ten seconds of running.) */
void mg_sqlite_resume(void);
/* How many threads wait to begin reading a database now, between the two. */
int mg_sqlite_waiting(void);
/*
 * A connection (an sqlite3 *) just opened only to read a database in the write-ahead log's format, made able to read it
 * without memory shared between connections: exclusive locking mode, the log's index in its own memory, no lock taken
 * and no checkpoint at its close (mg_sqlite.c says why). Before any statement on it; false where that could not be done.
 */
bool mg_sqlite_read_wal(void *handle);

#ifdef __cplusplus
}
#endif

#endif
