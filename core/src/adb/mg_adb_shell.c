/*
 * The adb daemon's shell (docs/ADB.md): `adb shell`, with a command or without, and `adb exec-out`.
 *
 * There is no /system/bin/sh to run, nor processes to run it in: the commands are Megler's own, done here in the app's
 * process, on the guest's paths as the app sees them. A line is words (quoted as sh quotes them), commands joined by `;`,
 * `&&`, `||` and `|` (what a command writes is the next one's input, whole), with `>`, `>>`, `2>&1` and `2>/dev/null`.
 * Assignments and `export` are taken and forgotten; `exec` runs what follows.
 *
 * shell_v2 (the feature adb asks for since Android 7): what goes each way is packets -- an id (0 stdin, 1 stdout, 2 stderr,
 * 3 the exit status, 4 stdin closed, 5 the window's size) and a little-endian length -- and the command's status reaches
 * `adb shell`. The old `shell:` and `exec:` are the bytes alone. With a pty (an interactive `adb shell`) the shell echoes
 * what is typed, takes backspace, Ctrl-C and Ctrl-D, and ends its lines with "\r\n", as a terminal's line discipline does.
 */
#include "mg_adb_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../apk/mg_apk.h"
#include "../bionic/mg_bionic.h"
#include "../bionic/mg_fd.h"
#include "../run/mg_run.h"

enum { OUT_V2, OUT_RAW, OUT_BUF };

struct adb_out {
    int mode;
    adb_stream *s;
    bool pty;                          /* "\n" said as "\r\n" */
    char *buf;                         /* OUT_BUF: what a command of a pipe or a redirection wrote */
    size_t n, cap;
    adb_out *err_to;                   /* OUT_BUF: where its stderr goes (NULL: nowhere) */
    bool err_to_out;                   /* 2>&1 */
    bool gone;
};

/* What a command reads: the host's stdin, or what the command before it in a pipe wrote. */
typedef struct adb_in {
    adb_stream *s;
    bool v2;
    bool eof;
    u32 left;                          /* v2: bytes of the stdin packet not read yet */
    const char *buf;                   /* a pipe's */
    size_t n, at;
} adb_in;

typedef struct sh {
    adb_out *out;
    adb_in *in;
    char cwd[512];
    int status;
    bool exit_asked;
} sh;

/* ------------------------------------------------------------------------------------------------------ output */

static bool raw_write(adb_out *o, const void *buf, size_t n)
{
    if (o->gone) return false;
    if (!adb_stream_write(o->s, buf, n)) o->gone = true;
    return !o->gone;
}

static bool packet(adb_out *o, int id, const void *buf, size_t n)
{
    const u8 *p = (const u8 *)buf;
    u8 *pk;
    bool ok = true;
    do {
        size_t k = n > 65536 ? 65536 : n;
        pk = (u8 *)mg_alloc(k + 5);
        pk[0] = (u8)id;
        pk[1] = (u8)k;
        pk[2] = (u8)(k >> 8);
        pk[3] = (u8)(k >> 16);
        pk[4] = (u8)(k >> 24);
        memcpy(pk + 5, p, k);
        ok = raw_write(o, pk, k + 5);
        free(pk);
        p += k;
        n -= k;
    } while (ok && n);
    return ok;
}

bool adb_out_gone(adb_out *o)
{
    if (o->mode == OUT_BUF) return o->err_to && adb_out_gone(o->err_to);
    return o->gone || (o->s && adb_stream_gone(o->s));
}

bool adb_out_buffered(adb_out *o) { return o->mode == OUT_BUF; }

static bool out_bytes(adb_out *o, int fd, const void *buf, size_t n)
{
    if (o->mode == OUT_BUF) {
        if (fd == 2 && !o->err_to_out) return o->err_to ? adb_out_write(o->err_to, 2, buf, n) : true;
        if (o->n + n + 1 > o->cap) {
            o->cap = (o->n + n + 1) * 2;
            o->buf = (char *)mg_realloc(o->buf, o->cap);
        }
        memcpy(o->buf + o->n, buf, n);
        o->n += n;
        o->buf[o->n] = 0;
        return true;
    }
    if (o->mode == OUT_V2) return packet(o, fd == 2 ? 2 : 1, buf, n);
    return raw_write(o, buf, n);
}

bool adb_out_write(adb_out *o, int fd, const void *buf, size_t n)
{
    const char *p = (const char *)buf, *nl;
    if (!n) return !o->gone;
    if (!o->pty || o->mode == OUT_BUF) return out_bytes(o, fd, buf, n);
    /* A terminal's "\n" is "\r\n". */
    while (n && (nl = (const char *)memchr(p, '\n', n))) {
        size_t k = (size_t)(nl - p);
        if (k && !out_bytes(o, fd, p, k)) return false;
        if (!out_bytes(o, fd, "\r\n", 2)) return false;
        p = nl + 1;
        n -= k + 1;
    }
    return !n || out_bytes(o, fd, p, n);
}

bool adb_out_printf(adb_out *o, int fd, const char *fmt, ...)
{
    char small[1024], *big = NULL;
    va_list ap;
    int n;
    bool ok;
    va_start(ap, fmt);
    n = vsnprintf(small, sizeof(small), fmt, ap);
    va_end(ap);
    if (n < 0) return true;
    if ((size_t)n >= sizeof(small)) {
        big = (char *)mg_alloc((size_t)n + 1);
        va_start(ap, fmt);
        vsnprintf(big, (size_t)n + 1, fmt, ap);
        va_end(ap);
    }
    ok = adb_out_write(o, fd, big ? big : small, (size_t)n);
    free(big);
    return ok;
}

#define OUT(...) adb_out_printf(S->out, 1, __VA_ARGS__)
#define ERR(...) adb_out_printf(S->out, 2, __VA_ARGS__)

/* ------------------------------------------------------------------------------------------------------ input */

/* The next byte of stdin, -1 at its end. */
static int in_getc(adb_in *in)
{
    u8 c, h[5];
    if (!in) return -1;
    if (in->buf) return in->at < in->n ? (u8)in->buf[in->at++] : -1;
    if (in->eof || !in->s) return -1;
    if (!in->v2) {
        if (!adb_stream_read(in->s, &c, 1)) {
            in->eof = true;
            return -1;
        }
        return c;
    }
    while (!in->left) {
        u32 len;
        if (!adb_stream_read_full(in->s, h, 5)) {
            in->eof = true;
            return -1;
        }
        len = (u32)h[1] | (u32)h[2] << 8 | (u32)h[3] << 16 | (u32)h[4] << 24;
        if (h[0] == 0) {
            in->left = len;
        } else {
            /* The window's size, or anything else: read past it. Stdin closed: the end. */
            while (len) {
                u8 skip[64];
                u32 k = len > sizeof(skip) ? (u32)sizeof(skip) : len;
                if (!adb_stream_read_full(in->s, skip, k)) break;
                len -= k;
            }
            if (h[0] == 4) {
                in->eof = true;
                return -1;
            }
        }
    }
    if (!adb_stream_read(in->s, &c, 1)) {
        in->eof = true;
        return -1;
    }
    in->left--;
    return c;
}

/* ------------------------------------------------------------------------------------------------------ helpers */

static const char *prop_or(const char *name, const char *fallback)
{
    const char *v = mg_sysprop(name);
    return v && v[0] ? v : fallback;
}

static const char *own_package(void)
{
    const char *p = adb_options()->package;
    if (p && p[0]) return p;
    p = mg_fs_package();
    return p && p[0] ? p : NULL;
}

static char *full(sh *S, const char *path) { return adb_path_join(S->cwd, path); }

/* The host path of an argument, against the shell's folder; NULL with the message said: "<cmd>: <arg>: No such file or directory". */
static char *host_or_say(sh *S, const char *cmd, const char *arg)
{
    char *g = full(S, arg), *h = adb_host_path(g);
    free(g);
    if (!h) ERR("%s: %s: No such file or directory\n", cmd, arg);
    return h;
}

static bool flag_in(const char *arg, char f) { return arg[0] == '-' && arg[1] != '-' && strchr(arg + 1, f); }

/* ------------------------------------------------------------------------------------------------------ commands */

static int c_echo(sh *S, int argc, char **argv)
{
    int i = 1;
    bool nl = true;
    if (argc > 1 && !strcmp(argv[1], "-n")) {
        nl = false;
        i++;
    }
    for (; i < argc; i++) OUT("%s%s", argv[i], i + 1 < argc ? " " : "");
    if (nl) OUT("\n");
    return 0;
}

static int c_id(sh *S, int argc, char **argv)
{
    (void)argc;
    if (!strcmp(argv[0], "whoami")) OUT("u0_a100\n");
    else OUT("uid=10100(u0_a100) gid=10100(u0_a100) groups=10100(u0_a100),3003(inet),9997(everybody),50100(all_a100) context=u:r:untrusted_app:s0\n");
    return 0;
}

static int c_pwd(sh *S, int argc, char **argv)
{
    (void)argc;
    (void)argv;
    OUT("%s\n", S->cwd);
    return 0;
}

static int c_cd(sh *S, int argc, char **argv)
{
    const char *to = argc > 1 ? argv[1] : "/";
    char *g = full(S, to), *h = adb_host_path(g);
    mg_stat st;
    if (!h || !mg_path_stat(h, &st, NULL) || !st.is_dir) {
        ERR("cd: %s: %s\n", to, h ? "Not a directory" : "No such file or directory");
        free(g);
        free(h);
        return 1;
    }
    mg_strlcpy(S->cwd, g, sizeof(S->cwd));
    free(g);
    free(h);
    return 0;
}

static const char *machine(void)
{
#if MG_ARCH_ARM32
    return "armv7l";
#elif MG_ARCH_ARM64
    return "aarch64";
#elif MG_ARCH_X86_64
    return "x86_64";
#else
    return "i686";
#endif
}

static int c_uname(sh *S, int argc, char **argv)
{
    bool all = argc > 1 && flag_in(argv[1], 'a');
    if (argc > 1 && flag_in(argv[1], 'm') && !all) OUT("%s\n", machine());
    else if (argc > 1 && flag_in(argv[1], 'r') && !all) OUT("4.4.0-megler\n");
    else if (all) OUT("Linux localhost 4.4.0-megler #1 SMP PREEMPT %s Toybox\n", machine());
    else OUT("Linux\n");
    return 0;
}

typedef struct names {
    char **v;
    int n, cap;
} names;

static void names_add(names *ns, const char *s)
{
    if (ns->n == ns->cap) {
        ns->cap = ns->cap ? ns->cap * 2 : 32;
        ns->v = (char **)mg_realloc(ns->v, (size_t)ns->cap * sizeof(char *));
    }
    ns->v[ns->n++] = mg_strdup(s);
}

static void names_free(names *ns)
{
    int i;
    for (i = 0; i < ns->n; i++) free(ns->v[i]);
    free(ns->v);
    ns->v = NULL;
    ns->n = ns->cap = 0;
}

static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static void prop_name(const void *name, void *user) { names_add((names *)user, (const char *)name); }

static int c_getprop(sh *S, int argc, char **argv)
{
    names ns = { NULL, 0, 0 };
    int i;
    if (argc > 1) {
        const char *v = mg_sysprop(argv[1]);
        OUT("%s\n", v ? v : argc > 2 ? argv[2] : "");
        return 0;
    }
    mg_sysprop_foreach(prop_name, &ns);
    qsort(ns.v, (size_t)ns.n, sizeof(char *), cmp_str);
    for (i = 0; i < ns.n; i++) {
        const char *v = mg_sysprop(ns.v[i]);
        if (!OUT("[%s]: [%s]\n", ns.v[i], v ? v : "")) break;
    }
    names_free(&ns);
    return 0;
}

static int c_setprop(sh *S, int argc, char **argv)
{
    (void)argc;
    (void)argv;
    ERR("setprop: failed to set property: an app may not set the phone's properties\n");
    return 1;
}

/* ls */
typedef struct entry {
    char *name;
    mg_stat st;
} entry;

typedef struct entries {
    entry *v;
    int n, cap;
    bool all;
} entries;

static void MG_HOSTCB list_one(const char *name, const mg_stat *st, void *user)
{
    entries *es = (entries *)user;
    if (!strcmp(name, ".") || (!es->all && name[0] == '.')) return;
    if (es->n == es->cap) {
        es->cap = es->cap ? es->cap * 2 : 64;
        es->v = (entry *)mg_realloc(es->v, (size_t)es->cap * sizeof(entry));
    }
    es->v[es->n].name = mg_strdup(name);
    es->v[es->n].st = *st;
    es->n++;
}

static int cmp_entry(const void *a, const void *b) { return strcmp(((const entry *)a)->name, ((const entry *)b)->name); }

/*
 * A folder as the app's own opendir lists it (the layer's C library, by the names guest code binds against): one that only
 * leads to mounts and has no folder of the host's behind it -- "/", "/data", "/storage" -- or one of the layer's own
 * (/proc). Each entry's kind from its d_type; no sizes or times. bionic's dirent is the same on every ABI: d_type at 18,
 * d_name at 19.
 */
static bool guest_list(const char *g, entries *es)
{
    void *(*od)(const char *) = (void *(*)(const char *))mg_bionic_find("opendir");
    const u8 *(*rd)(void *) = (const u8 *(*)(void *))mg_bionic_find("readdir");
    int (*cd)(void *) = (int (*)(void *))mg_bionic_find("closedir");
    void *d;
    const u8 *e;
    if (!od || !rd || !cd || !(d = od(g))) return false;
    while ((e = rd(d)) != NULL) {
        mg_stat st;
        memset(&st, 0, sizeof(st));
        st.is_dir = e[18] == 4;
        st.mtime_ns = (i64)mg_time_realtime_ns();
        if (strcmp((const char *)e + 19, "..")) list_one((const char *)e + 19, &st, es);
    }
    cd(d);
    return true;
}

/* A file as the app's own open and read have it -- one of the layer's own (/proc/cpuinfo, /proc/meminfo) -- to `out`. */
static bool guest_cat(adb_out *out, const char *g)
{
    int (*open2)(const char *, int) = (int (*)(const char *, int))mg_bionic_find("__open_2");
    char buf[4096];
    i32 n;
    int fd;
    if (!open2 || (fd = open2(g, 0)) < 0) return false;
    while ((n = mg_fd_read(fd, buf, sizeof(buf))) > 0)
        if (!adb_out_write(out, 1, buf, (size_t)n)) break;
    mg_fd_close(fd);
    return n >= 0;
}

static bool ls_line(sh *S, const char *name, const mg_stat *st, bool longf)
{
    char when[24];
    if (!longf) return OUT("%s\n", name);
    adb_say_date(st->mtime_ns, when, sizeof(when));
    return OUT("%s 1 u0_a100 u0_a100 %8llu %s %s\n", st->is_dir ? "drwxrwx--x" : st->read_only ? "-r--r-----" : "-rw-rw----",
               (unsigned long long)(st->is_dir ? 4096 : st->size), when, name);
}

static int c_ls(sh *S, int argc, char **argv)
{
    bool longf = false, all = false, dirself = false;
    int i, status = 0, paths = 0;
    for (i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1]) {
            if (flag_in(argv[i], 'l')) longf = true;
            if (flag_in(argv[i], 'a')) all = true;
            if (flag_in(argv[i], 'd')) dirself = true;
        } else {
            paths++;
        }
    }
    for (i = 0; i < argc; i++) {
        const char *arg;
        char *g, *h;
        mg_stat st;
        int err = 0;
        if (i == 0) {
            if (paths) continue;
            arg = ".";
        } else if (argv[i][0] == '-' && argv[i][1]) {
            continue;
        } else {
            arg = argv[i];
        }
        g = full(S, arg);
        h = adb_host_path(g);
        if (!h || !mg_path_stat(h, &st, &err)) {
            entries es;
            int k;
            memset(&es, 0, sizeof(es));
            es.all = all;
            if (guest_list(g, &es)) {
                if (paths > 1) OUT("%s:\n", arg);
                qsort(es.v, (size_t)es.n, sizeof(entry), cmp_entry);
                for (k = 0; k < es.n; k++)
                    if (!ls_line(S, es.v[k].name, &es.v[k].st, longf)) break;
            } else {
                ERR("ls: %s: %s\n", arg, adb_strerror(h ? adb_errno_of(err) : 2));
                status = 1;
            }
            for (k = 0; k < es.n; k++) free(es.v[k].name);
            free(es.v);
        } else if (!st.is_dir || dirself) {
            ls_line(S, arg, &st, longf);
        } else {
            entries es;
            int k;
            memset(&es, 0, sizeof(es));
            es.all = all;
            if (!mg_path_list_stat(h, list_one, &es, &err)) {
                ERR("ls: %s: %s\n", arg, adb_strerror(adb_errno_of(err)));
                status = 1;
            } else {
                if (paths > 1) OUT("%s:\n", arg);
                if (longf) OUT("total %d\n", es.n);
                qsort(es.v, (size_t)es.n, sizeof(entry), cmp_entry);
                for (k = 0; k < es.n; k++)
                    if (!ls_line(S, es.v[k].name, &es.v[k].st, longf)) break;
                if (paths > 1) OUT("\n");
            }
            for (k = 0; k < es.n; k++) free(es.v[k].name);
            free(es.v);
        }
        free(g);
        free(h);
    }
    return status;
}

static int c_cat(sh *S, int argc, char **argv)
{
    int i, status = 0;
    if (argc < 2) {
        char buf[4096];
        size_t n = 0;
        int c;
        while ((c = in_getc(S->in)) >= 0) {
            buf[n++] = (char)c;
            if (n == sizeof(buf)) {
                if (!adb_out_write(S->out, 1, buf, n)) return 0;
                n = 0;
            }
        }
        if (n) adb_out_write(S->out, 1, buf, n);
        return 0;
    }
    for (i = 1; i < argc; i++) {
        char *g = full(S, argv[i]), *h = adb_host_path(g);
        mg_file *f = NULL;
        int err = 0;
        if (!h || !(f = mg_file_open(h, MG_O_READ, &err))) {
            /* One of the layer's own files (/proc/cpuinfo), which only the app's own open has. */
            if (!guest_cat(S->out, g)) {
                ERR("cat: %s: %s\n", argv[i], adb_strerror(h ? adb_errno_of(err) : 2));
                status = 1;
            }
        } else {
            char *buf = (char *)mg_alloc(64 * 1024);
            i64 r;
            mg_stat st;
            if (mg_file_stat(f, &st) && st.is_dir) {
                ERR("cat: %s: Is a directory\n", argv[i]);
                status = 1;
            } else {
                while ((r = mg_file_read(f, buf, 64 * 1024, &err)) > 0)
                    if (!adb_out_write(S->out, 1, buf, (size_t)r)) break;
            }
            free(buf);
            mg_file_close(f);
        }
        free(g);
        free(h);
    }
    return status;
}

static int c_ps(sh *S, int argc, char **argv)
{
    const char *p = own_package();
    (void)argc;
    (void)argv;
    OUT("USER           PID  PPID     VSZ    RSS WCHAN            ADDR S NAME                       \n");
    OUT("u0_a100       4242     1       0      0 0                   0 S %s\n", p ? p : "megler");
    return 0;
}

static int c_pidof(sh *S, int argc, char **argv)
{
    const char *p = own_package();
    if (argc > 1 && p && !strcmp(argv[1], p)) {
        OUT("4242\n");
        return 0;
    }
    return 1;
}

static int c_mkdir(sh *S, int argc, char **argv)
{
    bool parents = false;
    int i, status = 0;
    for (i = 1; i < argc; i++) {
        char *g, *h;
        int err = 0;
        if (argv[i][0] == '-') {
            if (flag_in(argv[i], 'p')) parents = true;
            continue;
        }
        g = full(S, argv[i]);
        h = host_or_say(S, "mkdir", argv[i]);
        if (h && !(parents ? mg_path_mkdirs(h) : mg_path_mkdir(h, &err))) {
            ERR("mkdir: '%s': %s\n", argv[i], adb_strerror(adb_errno_of(err)));
            status = 1;
        }
        if (!h) status = 1;
        free(g);
        free(h);
    }
    return status;
}

static void MG_HOSTCB rm_child(const char *name, bool is_dir, void *user)
{
    names *ns = (names *)user;
    char *p = mg_sprintf("%c%s", is_dir ? 'd' : 'f', name);
    names_add(ns, p);
    free(p);
}

static bool rm_tree(const char *h, int *err)
{
    names ns = { NULL, 0, 0 };
    int i;
    bool ok = true;
    mg_path_list(h, rm_child, &ns, err);
    for (i = 0; i < ns.n && ok; i++) {
        char *c = mg_sprintf("%s/%s", h, ns.v[i] + 1);
        ok = ns.v[i][0] == 'd' ? rm_tree(c, err) : mg_path_remove(c, err);
        free(c);
    }
    names_free(&ns);
    return ok && mg_path_rmdir(h, err);
}

static int c_rm(sh *S, int argc, char **argv)
{
    bool recursive = false, force = false, dir = !strcmp(argv[0], "rmdir");
    int i, status = 0;
    for (i = 1; i < argc; i++) {
        char *g, *h;
        mg_stat st;
        int err = 0;
        bool ok;
        if (argv[i][0] == '-' && argv[i][1]) {
            if (flag_in(argv[i], 'r') || flag_in(argv[i], 'R')) recursive = true;
            if (flag_in(argv[i], 'f')) force = true;
            continue;
        }
        g = full(S, argv[i]);
        h = adb_host_path(g);
        if (!h || !mg_path_stat(h, &st, &err)) {
            if (!force) {
                ERR("%s: %s: No such file or directory\n", argv[0], argv[i]);
                status = 1;
            }
        } else {
            if (st.is_dir) ok = recursive ? rm_tree(h, &err) : dir ? mg_path_rmdir(h, &err) : (err = MG_E_ISDIR, false);
            else ok = dir ? (err = MG_E_NOTDIR, false) : mg_path_remove(h, &err);
            if (!ok) {
                ERR("%s: %s: %s\n", argv[0], argv[i], adb_strerror(adb_errno_of(err)));
                status = 1;
            }
        }
        free(g);
        free(h);
    }
    return status;
}

static int c_mv(sh *S, int argc, char **argv)
{
    char *g1, *g2, *h1, *h2;
    int err = 0, status = 0;
    mg_stat st;
    if (argc != 3) {
        ERR("usage: mv SOURCE DEST\n");
        return 1;
    }
    g1 = full(S, argv[1]);
    g2 = full(S, argv[2]);
    h1 = adb_host_path(g1);
    h2 = adb_host_path(g2);
    if (h2 && mg_path_stat(h2, &st, NULL) && st.is_dir) {
        const char *base = strrchr(g1, '/');
        char *in = mg_sprintf("%s/%s", h2, base ? base + 1 : g1);
        free(h2);
        h2 = in;
    }
    if (!h1 || !h2 || !mg_path_rename(h1, h2, &err)) {
        ERR("mv: %s: %s\n", argv[1], adb_strerror(h1 && h2 ? adb_errno_of(err) : 2));
        status = 1;
    }
    free(g1);
    free(g2);
    free(h1);
    free(h2);
    return status;
}

static int c_touch(sh *S, int argc, char **argv)
{
    int i, status = 0;
    for (i = 1; i < argc; i++) {
        char *g, *h;
        mg_file *f;
        int err = 0;
        if (argv[i][0] == '-') continue;
        g = full(S, argv[i]);
        h = host_or_say(S, "touch", argv[i]);
        if (h && (f = mg_file_open(h, MG_O_WRITE | MG_O_CREATE, &err))) {
            mg_file_close(f);
            mg_path_set_times(h, (i64)mg_time_realtime_ns(), (i64)mg_time_realtime_ns(), &err);
        } else {
            if (h) ERR("touch: '%s': %s\n", argv[i], adb_strerror(adb_errno_of(err)));
            status = 1;
        }
        free(g);
        free(h);
    }
    return status;
}

static int c_date(sh *S, int argc, char **argv)
{
    char when[40];
    (void)argc;
    (void)argv;
    adb_say_date((i64)mg_time_realtime_ns(), when, sizeof(when));
    OUT("%s\n", when);
    return 0;
}

static int c_sleep(sh *S, int argc, char **argv)
{
    double secs = argc > 1 ? strtod(argv[1], NULL) : 0;
    u64 until = mg_time_monotonic_ns() + (u64)(secs * 1e9);
    while (mg_time_monotonic_ns() < until && !adb_out_gone(S->out)) mg_sleep_ns(50000000ull);
    return 0;
}

/* What it reads: its files, or its input. */
static char *read_input(sh *S, const char *cmd, int argc, char **argv, int first, size_t *len)
{
    size_t n = 0, cap = 4096;
    char *all = (char *)mg_alloc(cap);
    int i, c;
    bool files = false;
    for (i = first; i < argc; i++) {
        char *g, *h;
        size_t size = 0;
        u8 *data;
        files = true;
        g = full(S, argv[i]);
        h = host_or_say(S, cmd, argv[i]);
        data = h ? mg_file_read_all(h, &size) : NULL;
        if (data) {
            if (n + size + 1 > cap) {
                cap = n + size + 1;
                all = (char *)mg_realloc(all, cap);
            }
            memcpy(all + n, data, size);
            n += size;
            free(data);
        }
        free(g);
        free(h);
    }
    if (!files) {
        while ((c = in_getc(S->in)) >= 0) {
            if (n + 2 > cap) {
                cap *= 2;
                all = (char *)mg_realloc(all, cap);
            }
            all[n++] = (char)c;
        }
    }
    all[n] = 0;
    *len = n;
    return all;
}

static bool contains(const char *line, size_t n, const char *pat, bool icase)
{
    size_t m = strlen(pat), i, j;
    if (!m) return true;
    for (i = 0; i + m <= n; i++) {
        for (j = 0; j < m; j++) {
            char a = line[i + j], b = pat[j];
            if (icase) {
                if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
                if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
            }
            if (a != b) break;
        }
        if (j == m) return true;
    }
    return false;
}

/* grep [-i] [-v] [-c] [-F] PATTERN [FILE]...: the pattern a string, as -F takes it. */
static int c_grep(sh *S, int argc, char **argv)
{
    bool icase = false, invert = false, count = false;
    const char *pat = NULL;
    int i, found = 0;
    size_t len, at = 0;
    char *all;
    for (i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1] && !pat) {
            if (flag_in(argv[i], 'i')) icase = true;
            if (flag_in(argv[i], 'v')) invert = true;
            if (flag_in(argv[i], 'c')) count = true;
            continue;
        }
        if (!pat) {
            pat = argv[i];
            i++;
            break;
        }
    }
    if (!pat) {
        ERR("usage: grep [-icvF] PATTERN [FILE]...\n");
        return 2;
    }
    all = read_input(S, "grep", argc, argv, i, &len);
    while (at < len) {
        char *nl = (char *)memchr(all + at, '\n', len - at);
        size_t n = nl ? (size_t)(nl - (all + at)) : len - at;
        if (contains(all + at, n, pat, icase) != invert) {
            found++;
            if (!count) {
                adb_out_write(S->out, 1, all + at, n);
                OUT("\n");
            }
        }
        at += n + 1;
    }
    if (count) OUT("%d\n", found);
    free(all);
    return found ? 0 : 1;
}

static int c_wc(sh *S, int argc, char **argv)
{
    size_t len, i, lines = 0, words = 0;
    bool in_word = false;
    int first = 1;
    char *all;
    bool only_lines = argc > 1 && !strcmp(argv[1], "-l");
    if (only_lines) first = 2;
    all = read_input(S, "wc", argc, argv, first, &len);
    for (i = 0; i < len; i++) {
        char c = all[i];
        if (c == '\n') lines++;
        if (c == ' ' || c == '\n' || c == '\t' || c == '\r') in_word = false;
        else if (!in_word) {
            in_word = true;
            words++;
        }
    }
    free(all);
    if (only_lines) OUT("%u\n", (unsigned)lines);
    else OUT("%7u %7u %7u\n", (unsigned)lines, (unsigned)words, (unsigned)len);
    return 0;
}

static int c_head_tail(sh *S, int argc, char **argv)
{
    long want = 10;
    int first = 1;
    size_t len, at, n = 0, starts_cap = 0;
    size_t *starts = NULL;
    char *all;
    bool head = !strcmp(argv[0], "head");
    if (argc > 2 && !strcmp(argv[1], "-n")) {
        want = strtol(argv[2], NULL, 10);
        first = 3;
    } else if (argc > 1 && argv[1][0] == '-' && argv[1][1] >= '0' && argv[1][1] <= '9') {
        want = strtol(argv[1] + 1, NULL, 10);
        first = 2;
    }
    all = read_input(S, argv[0], argc, argv, first, &len);
    for (at = 0; at < len;) {
        char *nl = (char *)memchr(all + at, '\n', len - at);
        if (n == starts_cap) {
            starts_cap = starts_cap ? starts_cap * 2 : 256;
            starts = (size_t *)mg_realloc(starts, starts_cap * sizeof(size_t));
        }
        starts[n++] = at;
        at = nl ? (size_t)(nl - all) + 1 : len;
    }
    if (want < 0) want = 0;
    if (n) {
        size_t from = head ? 0 : (n > (size_t)want ? n - (size_t)want : 0);
        size_t to = head ? ((size_t)want < n ? (size_t)want : n) : n;
        if (from < to) adb_out_write(S->out, 1, all + starts[from], (to < n ? starts[to] : len) - starts[from]);
    }
    free(starts);
    free(all);
    return 0;
}

/* The phone's apps, from apps.txt (megler_run_config.apps_dir): package, launcher activity, label, version name, code. */
static void each_app(void (*fn)(const char *package, void *user), void *user)
{
    const char *dir = adb_options()->apps_dir, *own = own_package();
    bool own_seen = false;
    if (dir) {
        char *path = mg_sprintf("%s/apps.txt", dir), *line, *next;
        size_t size = 0;
        u8 *data = mg_file_read_all(path, &size);
        free(path);
        for (line = (char *)data; line && *line; line = next) {
            size_t n;
            next = strchr(line, '\n');
            if (next) *next++ = 0;
            n = strcspn(line, "\t\r");
            line[n] = 0;
            if (!n) continue;
            if (own && !strcmp(line, own)) own_seen = true;
            fn(line, user);
        }
        free(data);
    }
    if (own && !own_seen) fn(own, user);
}

typedef struct pm_list {
    sh *S;
    bool files;
    const char *filter;
    const char *find;
    bool found;
} pm_list;

static void pm_list_one(const char *package, void *user)
{
    pm_list *l = (pm_list *)user;
    sh *S = l->S;
    if (l->find) {
        if (!strcmp(package, l->find)) l->found = true;
        return;
    }
    if (l->filter && !strstr(package, l->filter)) return;
    if (l->files) OUT("package:/data/app/%s-1/base.apk=%s\n", package, package);
    else OUT("package:%s\n", package);
}

/* The version code apps.txt has for a package: its fifth field; -1 where the app is not there. */
static long listed_version(const char *apps_dir, const char *package)
{
    char *path = mg_sprintf("%s/apps.txt", apps_dir), *line, *next;
    size_t size = 0, n = strlen(package);
    u8 *data = mg_file_read_all(path, &size);
    long version = -1;
    free(path);
    for (line = (char *)data; line && *line && version < 0; line = next) {
        int field;
        const char *p = line;
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (strncmp(line, package, n) || line[n] != '\t') continue;
        for (field = 0; field < 4 && p; field++) {
            p = strchr(p, '\t');
            if (p) p++;
        }
        version = p ? strtol(p, NULL, 10) : 0;
    }
    free(data);
    return version;
}

/*
 * pm install [-r -t -d -g] <file> (adb install pushes the APK to /data/local/tmp and asks for this, the device having no
 * `cmd`): the APK handed to Megler's installer as an app hands one, and the answer waited for as long as the installer
 * takes -- on Windows 10 Mobile it makes a package for the app (minutes), and Megler may ask the user first. "Success" once
 * the phone's apps (apps.txt) have it at the APK's version; "Failure [...]" with what the installer wrote of it.
 */
static int pm_install(sh *S, const char *arg)
{
    const mg_adbd_options *o = adb_options();
    char *h = host_or_say(S, "pm install", arg), *said = NULL, *name;
    mg_apk_info *info;
    u64 started = mg_time_realtime_ns(), now_ns = mg_time_monotonic_ns(), until = now_ns + 1200000000000ull, settled = now_ns + 10000000000ull;
    long was;
    int status = 1;
    if (!h) return 1;
    info = (mg_apk_info *)mg_alloc(sizeof(*info));
    name = strrchr(h, '/') ? strrchr(h, '/') + 1 : h;
    if (!mg_apk_read_info(h, info) || !info->package[0]) {
        OUT("Failure [INSTALL_FAILED_INVALID_APK: %s]\n", info->error[0] ? info->error : "not an APK");
    } else if (!o->install_apk || !o->apps_dir) {
        OUT("Failure [INSTALL_FAILED_INTERNAL_ERROR: Megler's installer cannot be reached from this process]\n");
    } else {
        was = listed_version(o->apps_dir, info->package);
        mg_info("adb: pm install of %s (%s, version %d), handed to Megler's installer", name, info->package, info->version_code);
        if (!o->install_apk(o->install_user, h, name)) {
            OUT("Failure [INSTALL_FAILED_ABORTED: Megler's installer did not take it]\n");
        } else {
            char *record = mg_sprintf("%s/installs/%s.txt", o->apps_dir, name);
            for (;;) {
                long now = listed_version(o->apps_dir, info->package);
                mg_stat st;
                /* (An APK of the version the phone has already changes nothing there: ten seconds with no failure said is its success.) */
                if (now >= info->version_code && (now != was || mg_time_monotonic_ns() > settled)) {
                    OUT("Success\n");
                    status = 0;
                    break;
                }
                if (mg_path_stat(record, &st, NULL) && st.mtime_ns >= (i64)started - 2000000000) {
                    size_t size = 0;
                    said = (char *)mg_file_read_all(record, &size);
                    if (said) {
                        /* "<when>\t<what>\t<why>": declined, incompatible, failed or busy. */
                        char *what = strchr(said, '\t'), *why = what ? strchr(what + 1, '\t') : NULL;
                        if (why) *why++ = 0;
                        if (why) why[strcspn(why, "\r\n")] = 0;
                        OUT("Failure [INSTALL_FAILED_%s: %s]\n", what ? (!strcmp(what + 1, "declined") ? "ABORTED" : !strcmp(what + 1, "incompatible")
                                                                         ? "NO_MATCHING_ABIS" : "INTERNAL_ERROR") : "INTERNAL_ERROR", why ? why : "");
                        break;
                    }
                }
                if (mg_time_monotonic_ns() > until) {
                    OUT("Failure [INSTALL_FAILED_INTERNAL_ERROR: no word from Megler's installer in twenty minutes]\n");
                    break;
                }
                if (adb_out_gone(S->out)) break;
                mg_sleep_ns(500000000ull);
            }
            free(record);
        }
    }
    mg_apk_info_free(info);
    free(info);
    free(said);
    free(h);
    return status;
}

static int c_pm(sh *S, int argc, char **argv)
{
    pm_list l;
    int i;
    memset(&l, 0, sizeof(l));
    l.S = S;
    if (argc > 2 && !strcmp(argv[1], "install")) {
        for (i = 2; i < argc - 1; i++) {
            /* -r -t -d -g, and those that take a word: what an install on Megler is, is the installer's. */
            if (!strcmp(argv[i], "-i") || !strcmp(argv[i], "--user") || !strcmp(argv[i], "--install-location") || !strcmp(argv[i], "-S")) i++;
        }
        return pm_install(S, argv[argc - 1]);
    }
    if (argc > 2 && !strcmp(argv[1], "list") && !strcmp(argv[2], "packages")) {
        for (i = 3; i < argc; i++) {
            if (argv[i][0] == '-') {
                if (flag_in(argv[i], 'f')) l.files = true;
            } else {
                l.filter = argv[i];
            }
        }
        each_app(pm_list_one, &l);
        return 0;
    }
    if (argc > 2 && !strcmp(argv[1], "path")) {
        l.find = argv[2];
        each_app(pm_list_one, &l);
        if (!l.found) return 1;
        OUT("package:/data/app/%s-1/base.apk\n", argv[2]);
        return 0;
    }
    ERR("pm %s: not in Megler's adb yet (docs/ADB.md, phase 2)\n", argc > 1 ? argv[1] : "");
    return 1;
}

static int c_later(sh *S, int argc, char **argv)
{
    (void)argc;
    ERR("%s: not in Megler's adb yet (docs/ADB.md, phase 2)\n", argv[0]);
    return 1;
}

static int c_logcat(sh *S, int argc, char **argv) { return adb_logcat(S->out, argc, argv); }
static int c_true(sh *S, int argc, char **argv) { (void)S; (void)argc; (void)argv; return 0; }
static int c_false(sh *S, int argc, char **argv) { (void)S; (void)argc; (void)argv; return 1; }

static int c_exit(sh *S, int argc, char **argv)
{
    S->exit_asked = true;
    return argc > 1 ? atoi(argv[1]) : S->status;
}

static int c_which(sh *S, int argc, char **argv);
static int c_help(sh *S, int argc, char **argv);

typedef struct command {
    const char *name;
    int (*fn)(sh *S, int argc, char **argv);
} command;

static const command k_commands[] = {
    { "am", c_later },        { "cat", c_cat },       { "cd", c_cd },           { "cmd", c_later },     { "date", c_date },
    { "dumpsys", c_later },   { "echo", c_echo },     { "exit", c_exit },       { "false", c_false },   { "getprop", c_getprop },
    { "grep", c_grep },       { "head", c_head_tail }, { "help", c_help },      { "id", c_id },         { "input", c_later },
    { "logcat", c_logcat },   { "ls", c_ls },         { "mkdir", c_mkdir },     { "mv", c_mv },         { "pidof", c_pidof },
    { "pm", c_pm },           { "ps", c_ps },         { "pwd", c_pwd },         { "rm", c_rm },         { "rmdir", c_rm },
    { "run-as", c_later },    { "screencap", c_later }, { "setprop", c_setprop }, { "sleep", c_sleep }, { "tail", c_head_tail },
    { "touch", c_touch },     { "true", c_true },     { "uname", c_uname },     { "wc", c_wc },         { "which", c_which },
    { "whoami", c_id },
};

static const command *find_command(const char *name)
{
    size_t i;
    const char *base = strrchr(name, '/');
    if (base) name = base + 1;
    for (i = 0; i < MG_COUNT(k_commands); i++)
        if (!strcmp(k_commands[i].name, name)) return &k_commands[i];
    return NULL;
}

static int c_which(sh *S, int argc, char **argv)
{
    int i, status = 0;
    for (i = 1; i < argc; i++) {
        if (find_command(argv[i])) OUT("/system/bin/%s\n", argv[i]);
        else status = 1;
    }
    return status;
}

static int c_help(sh *S, int argc, char **argv)
{
    size_t i;
    (void)argc;
    (void)argv;
    OUT("Megler's adb shell: its own commands, run in the app's process (docs/ADB.md):\n");
    for (i = 0; i < MG_COUNT(k_commands); i++) OUT("%s%s", k_commands[i].name, i + 1 < MG_COUNT(k_commands) ? " " : "\n");
    return 0;
}

/* ------------------------------------------------------------------------------------------------------ the line */

enum { T_WORD, T_SEMI, T_AND, T_OR, T_PIPE, T_GT, T_GTGT, T_ERR_GT, T_ERR_OUT, T_LT, T_END };

typedef struct token {
    int kind;
    char *word;
} token;

typedef struct tokens {
    token *v;
    int n, cap;
} tokens;

static void tok_add(tokens *t, int kind, char *word)
{
    if (t->n == t->cap) {
        t->cap = t->cap ? t->cap * 2 : 32;
        t->v = (token *)mg_realloc(t->v, (size_t)t->cap * sizeof(token));
    }
    t->v[t->n].kind = kind;
    t->v[t->n].word = word;
    t->n++;
}

/* Where a word has $?: the status of the command before the one it is a word of, put in as that command is run. */
#define STATUS_MARK '\001'

/* The line into words and operators, as sh quotes: '...' as it is, "..." with \ before " \ $ `, \ outside quotes. */
static bool tokenize(const char *line, tokens *t, const char **why)
{
    const char *p = line;
    for (;;) {
        char *w;
        size_t n = 0, cap;
        bool any = false;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (!*p) break;
        if (p[0] == ';') { tok_add(t, T_SEMI, NULL); p++; continue; }
        if (p[0] == '&' && p[1] == '&') { tok_add(t, T_AND, NULL); p += 2; continue; }
        if (p[0] == '|' && p[1] == '|') { tok_add(t, T_OR, NULL); p += 2; continue; }
        if (p[0] == '|') { tok_add(t, T_PIPE, NULL); p++; continue; }
        if (p[0] == '2' && p[1] == '>' && p[2] == '&' && p[3] == '1') { tok_add(t, T_ERR_OUT, NULL); p += 4; continue; }
        if (p[0] == '2' && p[1] == '>') { tok_add(t, T_ERR_GT, NULL); p += 2; if (*p == '>') p++; continue; }
        if (p[0] == '>' && p[1] == '>') { tok_add(t, T_GTGT, NULL); p += 2; continue; }
        if (p[0] == '>') { tok_add(t, T_GT, NULL); p++; if (*p == '&') p++; continue; }
        if (p[0] == '<') { tok_add(t, T_LT, NULL); p++; continue; }
        if (p[0] == '&') { p++; continue; }           /* (no background here: run in the foreground) */
        cap = strlen(p) + 16;
        w = (char *)mg_alloc(cap);
        while (*p && !strchr(" \t\r\n;&|<>", *p)) {
            any = true;
            if (*p == '\'') {
                const char *e = strchr(p + 1, '\'');
                if (!e) { *why = "unterminated '"; free(w); return false; }
                memcpy(w + n, p + 1, (size_t)(e - p - 1));
                n += (size_t)(e - p - 1);
                p = e + 1;
            } else if (*p == '"') {
                p++;
                while (*p && *p != '"') {
                    if (*p == '\\' && p[1] && strchr("\"\\$`", p[1])) p++;
                    if (*p == '$' && p[1] == '?') {
                        w[n++] = STATUS_MARK;
                        p += 2;
                        continue;
                    }
                    w[n++] = *p++;
                }
                if (*p != '"') { *why = "unterminated \""; free(w); return false; }
                p++;
            } else if (*p == '\\' && p[1]) {
                w[n++] = p[1];
                p += 2;
            } else if (*p == '$' && p[1] == '?') {
                w[n++] = STATUS_MARK;
                p += 2;
            } else {
                w[n++] = *p++;
            }
        }
        w[n] = 0;
        if (any) tok_add(t, T_WORD, w);
        else free(w);
    }
    return true;
}

static bool is_assignment(const char *w)
{
    const char *eq = strchr(w, '=');
    const char *c;
    if (!eq || eq == w) return false;
    for (c = w; c < eq; c++)
        if (!((*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_')) return false;
    return true;
}

/* One command of a pipe: its words [from, to) of the tokens, its input and its output. */
static int run_simple(sh *S, tokens *t, int from, int to, adb_in *in, adb_out *out)
{
    char **argv = (char **)mg_alloc(sizeof(char *) * (size_t)(to - from + 1));
    int argc = 0, i, status;
    const char *redirect = NULL, *err_redirect = NULL;
    bool append = false, err_to_out = false;
    adb_out buf, *was_out = S->out;
    adb_in *was_in = S->in, file_in;
    char *in_data = NULL;
    const command *cmd;
    for (i = from; i < to; i++) {
        int k = t->v[i].kind;
        if ((k == T_GT || k == T_GTGT || k == T_ERR_GT || k == T_LT) && i + 1 < to && t->v[i + 1].kind == T_WORD) {
            if (k == T_ERR_GT) err_redirect = t->v[i + 1].word;
            else if (k == T_LT) {
                char *g = full(S, t->v[i + 1].word), *h = adb_host_path(g);
                size_t size = 0;
                in_data = h ? (char *)mg_file_read_all(h, &size) : NULL;
                memset(&file_in, 0, sizeof(file_in));
                file_in.buf = in_data ? in_data : "";
                file_in.n = in_data ? size : 0;
                in = &file_in;
                free(g);
                free(h);
            } else {
                redirect = t->v[i + 1].word;
                append = k == T_GTGT;
            }
            i++;
        } else if (k == T_ERR_OUT) {
            err_to_out = true;
        } else if (k == T_WORD) {
            if (strchr(t->v[i].word, STATUS_MARK)) {
                /* $? now, as the command before this one left it. */
                const char *w = t->v[i].word;
                char *x = (char *)mg_alloc(strlen(w) * 12 + 1), *o = x;
                for (; *w; w++) {
                    if (*w == STATUS_MARK) o += sprintf(o, "%d", S->status);
                    else *o++ = *w;
                }
                *o = 0;
                free(t->v[i].word);
                t->v[i].word = x;
            }
            argv[argc++] = t->v[i].word;
        }
    }
    argv[argc] = NULL;
    /* Assignments, `export`, `exec`: taken and forgotten, the rest run. */
    i = 0;
    while (i < argc && is_assignment(argv[i])) i++;
    if (i < argc && !strcmp(argv[i], "export")) {
        free(argv);
        free(in_data);
        return 0;
    }
    if (i < argc && !strcmp(argv[i], "exec")) i++;
    if (i >= argc) {
        free(argv);
        free(in_data);
        return 0;
    }
    memset(&buf, 0, sizeof(buf));
    buf.mode = OUT_BUF;
    buf.err_to = err_redirect && !strcmp(err_redirect, "/dev/null") ? NULL : out;
    buf.err_to_out = err_to_out;
    if (redirect || err_to_out || err_redirect) S->out = &buf;
    else S->out = out;
    S->in = in;
    cmd = find_command(argv[i]);
    if (cmd) {
        status = cmd->fn(S, argc - i, argv + i);
    } else {
        adb_out_printf(S->out, 2, "/system/bin/sh: %s: inaccessible or not found\n", argv[i]);
        status = 127;
    }
    S->out = was_out;
    S->in = was_in;
    if (redirect) {
        if (!strcmp(redirect, "/dev/null")) {
            /* nothing */
        } else {
            char *g = full(S, redirect), *h = adb_host_path(g);
            mg_file *f;
            int err = 0;
            if (h && (f = mg_file_open(h, MG_O_WRITE | MG_O_CREATE | (append ? MG_O_APPEND : MG_O_TRUNC), &err))) {
                if (append) mg_file_seek(f, 0, 2, &err);
                if (buf.n) mg_file_write(f, buf.buf, buf.n, &err);
                mg_file_close(f);
            } else {
                adb_out_printf(out, 2, "/system/bin/sh: %s: %s\n", redirect, adb_strerror(h ? adb_errno_of(err) : 2));
                status = 1;
            }
            free(g);
            free(h);
        }
    } else if (S->out != out && buf.n) {
        adb_out_write(out, 1, buf.buf, buf.n);
    }
    free(buf.buf);
    free(argv);
    free(in_data);
    return status;
}

/* A pipe: each command's output the next one's input, whole. */
static int run_pipe(sh *S, tokens *t, int from, int to)
{
    int start = from, i, status = 0;
    adb_out carry;
    adb_in pin;
    bool have = false;
    memset(&carry, 0, sizeof(carry));
    for (i = from; i <= to; i++) {
        if (i < to && t->v[i].kind != T_PIPE) continue;
        if (i == to) {
            adb_in *in = S->in;
            if (have) {
                memset(&pin, 0, sizeof(pin));
                pin.buf = carry.buf ? carry.buf : "";
                pin.n = carry.n;
                in = &pin;
            }
            status = run_simple(S, t, start, i, in, S->out);
        } else {
            adb_out next;
            adb_in *in = S->in;
            memset(&next, 0, sizeof(next));
            next.mode = OUT_BUF;
            next.err_to = S->out;
            if (have) {
                memset(&pin, 0, sizeof(pin));
                pin.buf = carry.buf ? carry.buf : "";
                pin.n = carry.n;
                in = &pin;
            }
            run_simple(S, t, start, i, in, &next);
            free(carry.buf);
            carry = next;
            have = true;
            start = i + 1;
        }
    }
    free(carry.buf);
    return status;
}

static int run_line(sh *S, const char *line)
{
    tokens t;
    const char *why = NULL;
    int i, start = 0, op = T_SEMI;
    memset(&t, 0, sizeof(t));
    if (!tokenize(line, &t, &why)) {
        adb_out_printf(S->out, 2, "/system/bin/sh: syntax error: %s\n", why);
        S->status = 2;
    } else {
        for (i = 0; i <= t.n && !S->exit_asked; i++) {
            int k = i < t.n ? t.v[i].kind : T_END;
            if (k != T_SEMI && k != T_AND && k != T_OR && k != T_END) continue;
            if (i > start && (op == T_SEMI || (op == T_AND && S->status == 0) || (op == T_OR && S->status != 0))) S->status = run_pipe(S, &t, start, i);
            op = k;
            start = i + 1;
            if (adb_out_gone(S->out)) break;
        }
    }
    for (i = 0; i < t.n; i++) free(t.v[i].word);
    free(t.v);
    return S->status;
}

/* ------------------------------------------------------------------------------------------------------ interactive */

static void prompt(sh *S)
{
    adb_out_printf(S->out, 1, "%s:%s $ ", prop_or("ro.product.device", "megler"), S->cwd);
}

static void interactive(sh *S, bool echo)
{
    char line[4096];
    size_t n = 0;
    if (echo) prompt(S);
    for (;;) {
        int c = in_getc(S->in);
        if (c < 0) break;
        if (c == '\r' || c == '\n') {
            if (echo) adb_out_write(S->out, 1, "\n", 1);
            line[n] = 0;
            run_line(S, line);
            n = 0;
            if (S->exit_asked || adb_out_gone(S->out)) break;
            if (echo) prompt(S);
        } else if (c == 3) {             /* Ctrl-C: the line goes */
            if (echo) adb_out_write(S->out, 1, "^C\n", 3);
            n = 0;
            if (echo) prompt(S);
        } else if (c == 4) {             /* Ctrl-D on an empty line: the end */
            if (!n) break;
        } else if (c == 127 || c == 8) {
            if (n) {
                n--;
                if (echo) adb_out_write(S->out, 1, "\b \b", 3);
            }
        } else if (c == 27) {
            /* An escape sequence (the arrows): read past it, no history here. */
            int d = in_getc(S->in);
            if (d == '[' || d == 'O')
                while ((d = in_getc(S->in)) >= 0 && !(d >= '@' && d <= '~')) {}
        } else if (n + 1 < sizeof(line) && (c >= 32 || c == '\t')) {
            line[n++] = (char)c;
            if (echo) {
                char ch = (char)c;
                adb_out_write(S->out, 1, &ch, 1);
            }
        }
    }
}

void adb_service_shell(adb_stream *s, const char *name)
{
    sh S;
    adb_out out;
    adb_in in;
    const char *cmd = strchr(name, ':');
    bool v2 = false, pty = false;
    memset(&S, 0, sizeof(S));
    memset(&out, 0, sizeof(out));
    memset(&in, 0, sizeof(in));
    cmd = cmd ? cmd + 1 : "";
    if (!strncmp(name, "shell,", 6)) {
        /* shell,v2,TERM=xterm-256color,pty:  or  shell,v2,raw:ls -l */
        const char *args = name + 5, *end = strchr(name, ':');
        size_t n = end ? (size_t)(end - args) : strlen(args);
        char *a = (char *)mg_alloc(n + 1);
        memcpy(a, args, n);
        a[n] = 0;
        v2 = strstr(a, ",v2") != NULL;
        pty = strstr(a, ",pty") != NULL || (!strstr(a, ",raw") && !cmd[0]);
        free(a);
    } else if (!strncmp(name, "shell:", 6)) {
        pty = !cmd[0];
    }
    out.mode = v2 ? OUT_V2 : OUT_RAW;
    out.s = s;
    out.pty = pty;
    in.s = s;
    in.v2 = v2;
    S.out = &out;
    S.in = &in;
    mg_strlcpy(S.cwd, "/", sizeof(S.cwd));
    if (cmd[0]) run_line(&S, cmd);
    else interactive(&S, pty);
    if (v2 && !out.gone) {
        u8 code = (u8)S.status;
        packet(&out, 3, &code, 1);
    }
}
