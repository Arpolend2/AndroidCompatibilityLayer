/* What the daemon's files share (docs/ADB.md): a stream to the host, and the services. */
#ifndef MG_ADB_INTERNAL_H
#define MG_ADB_INTERNAL_H

#include "mg_adbd.h"
#include "../host/mg_host.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * One stream of a connection (adb's OPEN ... CLSE), as its service sees it: bytes from the host and to it. Each service
 * runs on a thread of its own; these wait as they must, and fail once the host closed the stream or the connection went.
 */
typedef struct adb_stream adb_stream;

/* The bytes to the host, in writes of the connection's payload limit, each waiting for the host's OKAY. False: gone. */
bool adb_stream_write(adb_stream *s, const void *buf, size_t n);
/* Up to n bytes of what the host wrote, waiting for some: how many, 0 when the host closed the stream (or it went). */
size_t adb_stream_read(adb_stream *s, void *buf, size_t n);
/* Exactly n bytes, or false. */
bool adb_stream_read_full(adb_stream *s, void *buf, size_t n);
/* Whether the host has closed the stream or the connection is gone; never waits. */
bool adb_stream_gone(adb_stream *s);
/* Waits up to `ns` for something from the host (or its end): true when adb_stream_read would not wait. */
bool adb_stream_wait_input(adb_stream *s, u64 ns);
/* The options the daemon runs with. */
const mg_adbd_options *adb_options(void);

/* ---------------------------------------------------------------- services */

/* `shell:`, `shell,v2,...:` and `exec:` (mg_adb_shell.c): `name` the whole service name. */
void adb_service_shell(adb_stream *s, const char *name);
/* `sync:` (mg_adb_sync.c). */
void adb_service_sync(adb_stream *s);

/* ---------------------------------------------------------------- the log (mg_adb_log.c) */

/* The ring of the process's lines begins: from here on every line of the log is kept (the newest 4096). */
void adb_log_start(void);
void adb_log_stop(void);

/* What a command writes to and reads from (mg_adb_shell.c): logcat is a command of the shell. */
typedef struct adb_out adb_out;
bool adb_out_write(adb_out *o, int fd, const void *buf, size_t n);   /* fd 1 or 2; false once the host is gone */
bool adb_out_printf(adb_out *o, int fd, const char *fmt, ...) MG_PRINTF(3, 4);
bool adb_out_gone(adb_out *o);
/* Whether it is a pipe's or a redirection's, kept until the command ends: what follows its input then has it whole. */
bool adb_out_buffered(adb_out *o);
/* A moment as `ls -l` says it, in local time: "2026-11-22 14:03". */
void adb_say_date(i64 ns, char *out, size_t cap);
/* logcat's arguments (argv[0] "logcat"): its status. */
int adb_logcat(adb_out *o, int argc, char **argv);

/* ---------------------------------------------------------------- paths */

/* The guest path made absolute against `cwd` and tidied (no "." or ".." parts, no doubled '/'), malloc'd. */
char *adb_path_join(const char *cwd, const char *path);
/* The host path of a guest path, malloc'd, or NULL where it has no place. */
char *adb_host_path(const char *guest);
/* Linux's errno for a host's MG_E_*. */
int adb_errno_of(int host_err);
const char *adb_strerror(int linux_errno);

#ifdef __cplusplus
}
#endif

#endif
