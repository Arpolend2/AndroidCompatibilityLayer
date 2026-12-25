/*
 * `sync:`, the file service of `adb push`, `pull` and `ls` (docs/ADB.md), as AOSP's SYNC.TXT describes it: requests of
 * an id and a length (four letters and a little-endian word) and a path; STAT and its second form STA2/LST2, LIST and
 * LIS2, SEND (push) and RECV (pull) in pieces of 64 KB, QUIT. On the guest's paths as the app sees them: /sdcard, the
 * app's /data/data/<package>, /data/local/tmp.
 */
#include "mg_adb_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MKID(a, b, c, d) ((u32)(a) | (u32)(b) << 8 | (u32)(c) << 16 | (u32)(d) << 24)
#define ID_STAT MKID('S', 'T', 'A', 'T')
#define ID_STA2 MKID('S', 'T', 'A', '2')
#define ID_LST2 MKID('L', 'S', 'T', '2')
#define ID_LIST MKID('L', 'I', 'S', 'T')
#define ID_LIS2 MKID('L', 'I', 'S', '2')
#define ID_DENT MKID('D', 'E', 'N', 'T')
#define ID_DNT2 MKID('D', 'N', 'T', '2')
#define ID_SEND MKID('S', 'E', 'N', 'D')
#define ID_RECV MKID('R', 'E', 'C', 'V')
#define ID_DONE MKID('D', 'O', 'N', 'E')
#define ID_DATA MKID('D', 'A', 'T', 'A')
#define ID_OKAY MKID('O', 'K', 'A', 'Y')
#define ID_FAIL MKID('F', 'A', 'I', 'L')
#define ID_QUIT MKID('Q', 'U', 'I', 'T')
#define SYNC_DATA_MAX (64 * 1024)
#define PATH_MAX_LEN 1024

#define S_IFDIR 0040000u
#define S_IFREG 0100000u

static void put32(u8 *p, u32 v)
{
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
}
static void put64(u8 *p, u64 v)
{
    put32(p, (u32)v);
    put32(p + 4, (u32)(v >> 32));
}
static u32 get32(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }

static u32 mode_of(const mg_stat *st)
{
    if (st->is_dir) return S_IFDIR | 0771;
    return S_IFREG | (st->read_only ? 0440 : 0660);
}

static bool fail(adb_stream *s, const char *fmt, const char *path, int e)
{
    char msg[1200];
    u8 h[8];
    int n = snprintf(msg, sizeof(msg), fmt, path, adb_strerror(e));
    if (n < 0) n = 0;
    if (n >= (int)sizeof(msg)) n = (int)sizeof(msg) - 1;
    put32(h, ID_FAIL);
    put32(h + 4, (u32)n);
    return adb_stream_write(s, h, 8) && adb_stream_write(s, msg, (size_t)n);
}

/* The host path of a request's guest path, and its stat: false (with *e Linux's errno) where there is nothing. */
static char *look(const char *guest, mg_stat *st, int *e)
{
    char *h = adb_host_path(guest);
    int err = 0;
    if (!h) {
        *e = 2;
        return NULL;
    }
    if (!mg_path_stat(h, st, &err)) {
        *e = adb_errno_of(err);
        return h;
    }
    *e = 0;
    return h;
}

/* struct sync_stat_v2 and the fields of struct sync_dent_v2 after its id: error, dev, ino, mode, nlink, uid, gid, size, atime, mtime, ctime. */
static void stat_v2(u8 *p, int e, const mg_stat *st)
{
    memset(p, 0, 68);
    put32(p, (u32)e);
    if (e) return;
    put64(p + 4, 0x6d67);              /* dev: the same for all */
    put64(p + 12, st->id);
    put32(p + 20, mode_of(st));
    put32(p + 24, 1);
    put32(p + 28, 10100);              /* the app's uid and gid, as id says them */
    put32(p + 32, 10100);
    put64(p + 36, st->is_dir ? 4096 : st->size);
    put64(p + 44, (u64)(st->atime_ns / 1000000000));
    put64(p + 52, (u64)(st->mtime_ns / 1000000000));
    put64(p + 60, (u64)(st->ctime_ns / 1000000000));
}

static bool do_stat(adb_stream *s, u32 id, const char *path)
{
    mg_stat st;
    int e;
    char *h = look(path, &st, &e);
    u8 r[72];
    free(h);
    if (id == ID_STAT) {
        put32(r, ID_STAT);
        put32(r + 4, e ? 0 : mode_of(&st));
        put32(r + 8, e ? 0 : (u32)(st.is_dir ? 4096 : st.size));
        put32(r + 12, e ? 0 : (u32)(st.mtime_ns / 1000000000));
        return adb_stream_write(s, r, 16);
    }
    put32(r, id);
    stat_v2(r + 4, e, &st);
    return adb_stream_write(s, r, 72);
}

typedef struct listing {
    char **names;
    mg_stat *st;
    int n, cap;
} listing;

static void MG_HOSTCB list_one(const char *name, const mg_stat *st, void *user)
{
    listing *l = (listing *)user;
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 64;
        l->names = (char **)mg_realloc(l->names, (size_t)l->cap * sizeof(char *));
        l->st = (mg_stat *)mg_realloc(l->st, (size_t)l->cap * sizeof(mg_stat));
    }
    l->names[l->n] = mg_strdup(name);
    l->st[l->n] = *st;
    l->n++;
}

static bool do_list(adb_stream *s, bool v2, const char *path)
{
    listing l;
    mg_stat dir;
    int e, i, err = 0;
    char *h = look(path, &dir, &e);
    bool ok = true;
    u8 r[76];
    memset(&l, 0, sizeof(l));
    if (h && !e && dir.is_dir && mg_path_list_stat(h, list_one, &l, &err)) {
        /* readdir's "." (which the listing gives first) and "..", as adbd sends them. */
        bool dotdot = false;
        for (i = 0; i <= l.n && ok; i++) {
            const char *name = i < l.n ? l.names[i] : "..";
            const mg_stat *st = i < l.n ? &l.st[i] : &dir;
            size_t len = strlen(name);
            if (i == l.n && dotdot) break;
            if (!strcmp(name, "..")) dotdot = true;
            if (v2) {
                put32(r, ID_DNT2);
                stat_v2(r + 4, 0, st);
                put32(r + 72, (u32)len);
                ok = adb_stream_write(s, r, 76) && adb_stream_write(s, name, len);
            } else {
                put32(r, ID_DENT);
                put32(r + 4, mode_of(st));
                put32(r + 8, (u32)(st->is_dir ? 4096 : st->size));
                put32(r + 12, (u32)(st->mtime_ns / 1000000000));
                put32(r + 16, (u32)len);
                ok = adb_stream_write(s, r, 20) && adb_stream_write(s, name, len);
            }
        }
    }
    for (i = 0; i < l.n; i++) free(l.names[i]);
    free(l.names);
    free(l.st);
    free(h);
    if (!ok) return false;
    memset(r, 0, sizeof(r));
    put32(r, ID_DONE);
    return adb_stream_write(s, r, v2 ? 76 : 20);
}

/* RECV: the file in pieces, then DONE. */
static bool do_recv(adb_stream *s, const char *path)
{
    mg_stat st;
    int e, err = 0;
    char *h = look(path, &st, &e);
    mg_file *f = NULL;
    u8 *buf;
    i64 r;
    bool ok = true;
    if (!h || e || st.is_dir || !(f = mg_file_open(h, MG_O_READ, &err))) {
        if (!e && h) e = st.is_dir ? 21 : adb_errno_of(err);
        free(h);
        return fail(s, "remote object '%s' does not exist or cannot be read: %s", path, e);
    }
    free(h);
    buf = (u8 *)mg_alloc(8 + SYNC_DATA_MAX);
    while (ok && (r = mg_file_read(f, buf + 8, SYNC_DATA_MAX, &err)) > 0) {
        put32(buf, ID_DATA);
        put32(buf + 4, (u32)r);
        ok = adb_stream_write(s, buf, 8 + (size_t)r);
    }
    mg_file_close(f);
    if (ok) {
        put32(buf, ID_DONE);
        put32(buf + 4, 0);
        ok = adb_stream_write(s, buf, 8);
    }
    free(buf);
    return ok;
}

/* SEND: "path,mode", the pieces, DONE with the file's time; OKAY or FAIL after all of it is read. */
static bool do_send(adb_stream *s, char *spec)
{
    char *comma = strrchr(spec, ','), *h, *dir, *slash;
    mg_file *f = NULL;
    int err = 0, e = 0;
    u8 hdr[8], *buf;
    u32 mtime = 0;
    u64 total = 0;
    bool ok = true;
    mg_stat st;
    if (comma) *comma = 0;
    h = adb_host_path(spec);
    if (!h) {
        e = 2;
    } else if (mg_path_stat(h, &st, NULL) && st.is_dir) {
        e = 21;
    } else {
        /* fixed_push_mkdir: the folders the file is in are made. */
        dir = mg_strdup(h);
        slash = strrchr(dir, '/');
        if (slash && slash != dir) {
            *slash = 0;
            mg_path_mkdirs(dir);
        }
        free(dir);
        f = mg_file_open(h, MG_O_WRITE | MG_O_CREATE | MG_O_TRUNC, &err);
        if (!f) e = adb_errno_of(err);
    }
    buf = (u8 *)mg_alloc(SYNC_DATA_MAX);
    for (;;) {
        u32 id, len;
        if (!adb_stream_read_full(s, hdr, 8)) {
            ok = false;
            break;
        }
        id = get32(hdr);
        len = get32(hdr + 4);
        if (id == ID_DONE) {
            mtime = len;
            break;
        }
        if (id != ID_DATA || len > SYNC_DATA_MAX) {
            if (f) mg_file_close(f);
            f = NULL;
            ok = false;
            fail(s, "invalid data message for '%s': %s", spec, 22);
            break;
        }
        if (!adb_stream_read_full(s, buf, len)) {
            ok = false;
            break;
        }
        /* After a failure the rest is read all the same, and the failure said at its end, as adbd does. */
        if (f && !e && mg_file_write(f, buf, len, &err) != (i64)len) e = adb_errno_of(err);
        total += len;
    }
    free(buf);
    if (f) mg_file_close(f);
    if (ok && h && !e && mtime) mg_path_set_times(h, MG_TIME_KEEP, (i64)mtime * 1000000000, &err);
    if (ok && e && h && f) mg_path_remove(h, &err);
    free(h);
    if (!ok) return false;
    if (e) return fail(s, "couldn't create file '%s': %s", spec, e);
    mg_info("adb: pushed %llu bytes to %s", (unsigned long long)total, spec);
    put32(hdr, ID_OKAY);
    put32(hdr + 4, 0);
    return adb_stream_write(s, hdr, 8);
}

void adb_service_sync(adb_stream *s)
{
    for (;;) {
        u8 h[8];
        u32 id, len;
        char *path;
        bool ok;
        if (!adb_stream_read_full(s, h, 8)) return;
        id = get32(h);
        len = get32(h + 4);
        if (id == ID_QUIT) return;
        if (len > PATH_MAX_LEN) {
            fail(s, "path too long: %s%s", "", 36);
            return;
        }
        path = (char *)mg_alloc(len + 1);
        if (!adb_stream_read_full(s, path, len)) {
            free(path);
            return;
        }
        path[len] = 0;
        /* A path that is not absolute is taken from "/", adbd's own folder (not from the app's, the layer's own cwd). */
        if (path[0] != '/') {
            char *abs = adb_path_join("/", path);
            free(path);
            path = abs;
        }
        switch (id) {
        case ID_STAT:
        case ID_STA2:
        case ID_LST2:
            ok = do_stat(s, id, path);
            break;
        case ID_LIST:
        case ID_LIS2:
            ok = do_list(s, id == ID_LIS2, path);
            break;
        case ID_RECV:
            ok = do_recv(s, path);
            break;
        case ID_SEND:
            ok = do_send(s, path);
            break;
        default:
            mg_info("adb: sync: a request %08x this daemon does not have (\"%s\")", id, path);
            fail(s, "unknown sync request for '%s': %s", path, 22);
            ok = false;
            break;
        }
        free(path);
        if (!ok) return;
    }
}
