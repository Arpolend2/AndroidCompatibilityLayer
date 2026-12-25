/*
 * The system's libc.so as an app's code finds it (ld/mg_ld.c, "the system's libc.so"; tools/libc-so.py): a library of its
 * own, mapped from /system/lib/libc.so (lib64 on the 64-bit ABIs), and every way of asking about it saying the same.
 *
 * Linked against that libc.so itself (tools/build-guest.sh), so that its imports carry Android's symbol versions -- LIBC,
 * LIBC_N, LIBC_O, LIBC_P -- as an app's built with the NDK do.
 */
#include "t_abi.h"

extern int open(const char *, int, ...);
extern int close(int);
extern ssize_t read(int, void *, size_t);
extern ssize_t pread(int, void *, size_t, long);
extern int memcmp(const void *, const void *, size_t);
extern size_t strlen(const char *);
extern char *strstr(const char *, const char *);
extern char *strchr(const char *, int);
extern int strcmp(const char *, const char *);
extern unsigned long strtoul(const char *, char **, int);
extern void *dlopen(const char *, int);
extern void *dlsym(void *, const char *);
/* Versioned imports: LIBC_N, LIBC_O, LIBC_P (the versions the NDK's libc.so of API level 28 gives them). */
extern ssize_t __write_chk(int, const void *, size_t, size_t);
extern int __system_property_read_callback(const void *, void (*)(void *, const char *, const char *, unsigned), void *);
extern void *aligned_alloc(size_t, size_t);
extern ssize_t getrandom(void *, size_t, unsigned);

typedef struct t_dl_info {
    const char *fname;
    void *fbase;
    const char *sname;
    void *saddr;
} t_dl_info;
extern int dladdr(const void *, t_dl_info *);

typedef struct t_phdr_info {
    t_word addr;
    const char *name;
    const void *phdr;
    unsigned short phnum;
} t_phdr_info;
extern int dl_iterate_phdr(int (*)(t_phdr_info *, size_t, void *), void *);

#if defined(__LP64__)
#define LIBC_PATH "/system/lib64/libc.so"
#else
#define LIBC_PATH "/system/lib/libc.so"
#endif

/* libc.so's lines of /proc/self/maps: where each is, its access and its offset in the file. */
typedef struct t_map_line {
    t_word lo, hi, offset;
    char perms[5];
} t_map_line;

static int lines_of(const char *file, t_map_line *out, int cap);
static int libc_lines(t_map_line *out, int cap) { return lines_of(LIBC_PATH, out, cap); }

/* `file`'s lines of /proc/self/maps. */
static int lines_of(const char *file, t_map_line *out, int cap)
{
    static char text[256 * 1024];
    int fd = open("/proc/self/maps", 0), n = 0;
    ssize_t got, total = 0;
    char *line, *next;
    if (fd < 0) return -1;
    while (total < (ssize_t)sizeof(text) - 1 && (got = read(fd, text + total, sizeof(text) - 1 - total)) > 0) total += got;
    close(fd);
    text[total] = 0;
    for (line = text; *line && n < cap; line = next) {
        char *p = line;
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        else next = line + strlen(line);
        if (!strstr(line, file) || strcmp(strstr(line, file), file)) continue;
        out[n].lo = strtoul(p, &p, 16);
        out[n].hi = strtoul(p + 1, &p, 16);
        out[n].perms[0] = p[1];
        out[n].perms[1] = p[2];
        out[n].perms[2] = p[3];
        out[n].perms[3] = p[4];
        out[n].perms[4] = 0;
        out[n].offset = strtoul(p + 6, &p, 16);
        n++;
    }
    return n;
}

static int in_line(const t_map_line *l, int n, const void *p, char perm)
{
    int i;
    for (i = 0; i < n; i++)
        if ((t_word)(size_t)p >= l[i].lo && (t_word)(size_t)p < l[i].hi && (!perm || strchr(l[i].perms, perm))) return 1;
    return 0;
}

typedef struct t_found {
    t_word addr;
    int at, n;
} t_found;

static int found_libc(t_phdr_info *info, size_t size, void *data)
{
    t_found *f = (t_found *)data;
    (void)size;
    f->n++;
    if (info->name && !strcmp(info->name, LIBC_PATH) && !f->at) {
        f->addr = info->addr;
        f->at = f->n;
    }
    return 0;
}

/*
 * 0, or the step that failed: 1-3 maps' lines of libc.so (none; no r-xp one; none at offset 0), 4-5 the file read at each
 * line of its not written (the headers and symbols, the code) against memory, 6-7 the GOT's entries of imports (open,
 * strlen) in libc.so's code, 8 dladdr of open, 9 dl_iterate_phdr, 10 dlopen("libc.so") and dlsym on it, 11-15 the
 * versioned imports bound into libc.so's code and working.
 */
int t_libc_real(void)
{
    static unsigned char buf[4096];
    t_map_line lines[16];
    t_dl_info info;
    t_found found;
    void *libc, *p;
    int n = libc_lines(lines, 16), i, fd, base_line = -1;
    if (n <= 0) return 1;
    for (i = 0; i < n && !strchr(lines[i].perms, 'x'); i++) { }
    if (i == n) return 2;
    for (i = 0; i < n; i++)
        if (!lines[i].offset) base_line = i;
    if (base_line < 0) return 3;
    /* What the file holds at each line's offset is what is mapped there -- the lines not made writable at any time: the
       headers, symbols and code (the RELRO's r--p is the GOT, relocated). */
    fd = open(LIBC_PATH, 0);
    if (fd < 0) return 4;
    for (i = 0; i < n; i++) {
        t_word at;
        if (strchr(lines[i].perms, 'w') || (!strchr(lines[i].perms, 'x') && i != base_line)) continue;
        for (at = lines[i].lo; at < lines[i].hi; at += sizeof(buf)) {
            ssize_t got = pread(fd, buf, sizeof(buf), (long)(lines[i].offset + (at - lines[i].lo)));
            if (got <= 0) break;                                   /* (the line's last page may be past the file's end) */
            if (memcmp(buf, (const void *)(size_t)at, (size_t)got)) {
                close(fd);
                return 5;
            }
        }
    }
    close(fd);
    /* An import's GOT entry: the address of open as this library takes it (through its GOT), in libc.so's code. */
    if (!in_line(lines, n, (const void *)open, 'x')) return 6;
    if (!in_line(lines, n, (const void *)strlen, 'x') || strlen("libc") != 4) return 7;
    /* (open64 is open's other name, as in bionic: dladdr may give either.) */
    if (!dladdr((const void *)open, &info) || !info.fname || strcmp(info.fname, LIBC_PATH) || !info.sname ||
        (strcmp(info.sname, "open") && strcmp(info.sname, "open64")) || info.saddr != (void *)open ||
        (t_word)(size_t)info.fbase != lines[base_line].lo)
        return 8;
    found.addr = 0;
    found.at = found.n = 0;
    dl_iterate_phdr(found_libc, &found);
    if (!found.at || found.addr != lines[base_line].lo) return 9;
    libc = dlopen("libc.so", 0);
    if (!libc || dlsym(libc, "open") != (void *)open || dlsym(0, "strlen") != (void *)strlen) return 10;
    if (!in_line(lines, n, (const void *)__write_chk, 'x') || __write_chk(1, "", 0, 0) != 0) return 11;
    if (!in_line(lines, n, (const void *)__system_property_read_callback, 'x')) return 12;
    p = aligned_alloc(64, 64);
    if (!in_line(lines, n, (const void *)aligned_alloc, 'x') || !p || ((size_t)p & 63)) return 13;
    if (!in_line(lines, n, (const void *)getrandom, 'x') || getrandom(buf, 16, 0) != 16) return 14;
    if (dlsym(libc, "getrandom") != (void *)getrandom) return 15;
    return 0;
}

/* `n` calls of `fn` (strlen) through a pointer: what one costs, libc.so's stub against the core's function (the tests time it). */
size_t t_libc_calls(size_t (*fn)(const char *), long n)
{
    size_t sum = 0;
    long i;
    for (i = 0; i < n; i++) sum += fn("abc");
    return sum;
}

/* The address this library's import of strlen is bound to: libc.so's export, or the core's function with libc-direct. */
void *t_libc_strlen(void) { return (void *)strlen; }

/*
 * bionic's own system calls behind open() and close(), hooked where an app finds them: AppGuard (Ark ReCode's protection)
 * reads /system/lib/libc.so into memory, takes its SYMTAB section and the last STRTAB section, looks among the FUNCs for
 * __openat and ___close (Android 9's names; ___close is local, no export), and hooks each at libc.so's base in maps plus
 * its value. Done so here: both found, ___close local; each hooked as a hook installer does -- the bytes its jump covers
 * (8 on 32-bit ARM, 16 on ARM64, 14 on x86_64, 5 on x86) copied as they are into a trampoline that jumps back past them,
 * the page made writable, the jump written -- and called through the address found: openat of libc.so itself and close of
 * that descriptor, each reaching its hook, which calls the original through its trampoline. Then put back. dlsym finds
 * neither ___close nor, where Android has it local, __openat. 0, or the step that failed.
 */
extern int mprotect(void *, size_t, int);
extern void *mmap(void *, size_t, int, int, int, long);
extern int munmap(void *, size_t);
extern void *memcpy(void *, const void *, size_t);
extern void *memset(void *, int, size_t);

static int (*internal_close)(int);
static int (*internal_openat)(int, const char *, int, int);
static int close_hooked, openat_hooked, last_dirfd, last_flags, last_mode;
static int hook_close(int fd) { close_hooked++; return internal_close(fd); }
static int hook_openat(int dirfd, const char *path, int flags, int mode)
{
    openat_hooked++;
    last_dirfd = dirfd;
    last_flags = flags;
    last_mode = mode;
    return internal_openat(dirfd, path, flags, mode);
}

static void code_flush(unsigned char *start, unsigned char *end)
{
#if defined(__arm__)
    void *libc = dlopen("libc.so", 0);
    int (*flush)(long, long, long) = libc ? (int (*)(long, long, long))dlsym(libc, "cacheflush") : 0;
    if (flush) flush((long)start, (long)end, 0);
#elif defined(__aarch64__)
    unsigned char *p;
    for (p = (unsigned char *)((size_t)start & ~(size_t)63); p < end; p += 64) __asm__ volatile("dc cvau, %0" : : "r"(p) : "memory");
    __asm__ volatile("dsb ish" : : : "memory");
    for (p = (unsigned char *)((size_t)start & ~(size_t)63); p < end; p += 64) __asm__ volatile("ic ivau, %0" : : "r"(p) : "memory");
    __asm__ volatile("dsb ish\n isb" : : : "memory");
#else
    (void)start;
    (void)end;
#endif
}

/* The jump to `to` a hook writes at `at` (`thumb`: Thumb state, `to` with its bit); its length. */
static size_t code_jump(unsigned char *at, size_t to, int thumb)
{
#if defined(__arm__)
    unsigned op = 0xe51ff004u;                                      /* ldr pc, [pc, #-4] */
    unsigned short op16[2] = { 0xf8df, 0xf000 };                    /* ldr.w pc, [pc, #0] */
    unsigned addr = (unsigned)to;
    if (thumb) memcpy(at, op16, 4);
    else memcpy(at, &op, 4);
    memcpy(at + 4, &addr, 4);
    return 8;
#elif defined(__aarch64__)
    static const unsigned op[2] = { 0x58000051u, 0xd61f0220u };     /* ldr x17, #8; br x17; the address after them */
    (void)thumb;
    memcpy(at, op, 8);
    memcpy(at + 8, &to, 8);
    return 16;
#elif defined(__x86_64__)
    (void)thumb;
    at[0] = 0xff;                                                   /* jmp *0(%rip), the address after it */
    at[1] = 0x25;
    memset(at + 2, 0, 4);
    memcpy(at + 6, &to, 8);
    return 14;
#else
    int rel = (int)(to - ((size_t)at + 5));                         /* jmp rel32 */
    (void)thumb;
    at[0] = 0xe9;
    memcpy(at + 1, &rel, 4);
    return 5;
#endif
}

/* The hook at `fn` (a function's address, Thumb bit and all) to `to`: the trampoline made, its original in *orig, the jump written. 0, or a step. */
static int hook_at(size_t fn, size_t to, void **orig, unsigned char *tramp, unsigned char *saved, size_t *n)
{
    int thumb = 0;
    unsigned char *code, jump[16];
    void *page;
#if defined(__arm__)
    thumb = (int)(fn & 1);
#endif
    code = (unsigned char *)(fn & ~(size_t)1);
    page = (void *)((size_t)code & ~(size_t)4095);
    *n = code_jump(jump, to, thumb);
    if (((size_t)code & 4095) + *n > 4096 || (thumb && ((size_t)code & 3))) return 1;
    memcpy(saved, code, *n);
    memcpy(tramp, saved, *n);
    code_jump(tramp + *n, ((size_t)(code + *n)) | (size_t)thumb, thumb);
    code_flush(tramp, tramp + 32);
    *orig = (void *)((size_t)tramp | (size_t)thumb);
    if (mprotect(page, 4096, 7)) return 2;
    memcpy(code, jump, *n);
    code_flush(code, code + *n);
    if (mprotect(page, 4096, 5)) return 3;
    return 0;
}

static int unhook_at(size_t fn, const unsigned char *saved, size_t n)
{
    unsigned char *code = (unsigned char *)(fn & ~(size_t)1);
    void *page = (void *)((size_t)code & ~(size_t)4095);
    if (mprotect(page, 4096, 7)) return 1;
    memcpy(code, saved, n);
    code_flush(code, code + n);
    return mprotect(page, 4096, 5) ? 1 : 0;
}

/* ___close and __openat where AppGuard finds them: in the file's SYMTAB, at libc.so's base in maps plus their values. 0,
   or the step that failed (1-7). */
static int libc_internals(size_t *close_out, size_t *openat_out)
{
    static unsigned char file[1 << 20];
    t_map_line lines[16];
    size_t total = 0, shoff, shnum, shentsize, symoff = 0, symsize = 0, strtaboff = 0, i;
    size_t close_at = 0, openat_at = 0;
    int close_local = 0, nlines, fd, k;
    t_word base = 0;
    ssize_t got;
    /* The file, whole. */
    fd = open(LIBC_PATH, 0);
    if (fd < 0) return 1;
    while (total < sizeof(file) && (got = read(fd, file + total, sizeof(file) - total)) > 0) total += (size_t)got;
    close(fd);
    if (total < 64 || memcmp(file, "\177ELF", 4)) return 2;
    /* Its section headers: the SYMTAB, and the last STRTAB, as AppGuard takes them. */
#if defined(__LP64__)
    shoff = (size_t)*(const unsigned long long *)(file + 0x28);
    shentsize = *(const unsigned short *)(file + 0x3a);
    shnum = *(const unsigned short *)(file + 0x3c);
#else
    shoff = *(const unsigned *)(file + 0x20);
    shentsize = *(const unsigned short *)(file + 0x2e);
    shnum = *(const unsigned short *)(file + 0x30);
#endif
    if (!shoff || shoff + shnum * shentsize > total) return 3;
    for (i = 0; i < shnum; i++) {
        const unsigned char *sh = file + shoff + i * shentsize;
        unsigned type = *(const unsigned *)(sh + 4);
#if defined(__LP64__)
        size_t off = (size_t)*(const unsigned long long *)(sh + 0x18), size = (size_t)*(const unsigned long long *)(sh + 0x20);
#else
        size_t off = *(const unsigned *)(sh + 0x10), size = *(const unsigned *)(sh + 0x14);
#endif
        if (type == 2) {
            symoff = off;
            symsize = size;
        } else if (type == 3) {
            strtaboff = off;
        }
    }
    if (!symoff || !strtaboff || symoff + symsize > total) return 4;
    /* The FUNCs of those names, ___close local. */
#if defined(__LP64__)
    for (i = 0; i + 24 <= symsize; i += 24) {
        const unsigned char *s = file + symoff + i;
        unsigned name = *(const unsigned *)s, info = s[4];
        size_t value = (size_t)*(const unsigned long long *)(s + 8);
#else
    for (i = 0; i + 16 <= symsize; i += 16) {
        const unsigned char *s = file + symoff + i;
        unsigned name = *(const unsigned *)s, info = s[12];
        size_t value = *(const unsigned *)(s + 4);
#endif
        const char *sname = (const char *)file + strtaboff + name;
        if ((info & 15) != 2 || strtaboff + name >= total) continue;
        if (!strcmp(sname, "___close")) {
            close_at = value;
            close_local = (info >> 4) == 0;
        } else if (!strcmp(sname, "__openat")) {
            openat_at = value;
        }
    }
    if (!close_at || !openat_at) return 5;
    if (!close_local) return 6;
    /* libc.so's base, its line at offset 0 in maps. */
    nlines = libc_lines(lines, 16);
    for (k = 0; k < nlines; k++)
        if (!lines[k].offset && (!base || lines[k].lo < base)) base = lines[k].lo;
    if (!base) return 7;
    *close_out = close_at + (size_t)base;
    *openat_out = openat_at + (size_t)base;
    return 0;
}

int t_libc_internal_hooks(void)
{
    unsigned char *tramp, saved_close[16], saved_openat[16], magic[4];
    size_t n_close = 0, n_openat = 0, close_at = 0, openat_at = 0;
    int fd, result = libc_internals(&close_at, &openat_at);
    void *libc = dlopen("libc.so", 0);
    if (result) return result;
    /* Neither is dlsym's where Android has it local. */
    if (!libc || dlsym(libc, "___close")) return 8;
#if defined(__LP64__)
    if (dlsym(libc, "__openat")) return 8;
#else
    if (dlsym(libc, "__openat") != (void *)openat_at) return 8;
#endif
    /* Hooked, called through the addresses found, and put back. */
    tramp = mmap(0, 4096, 3, 0x22, -1, 0);
    if (tramp == (void *)-1) return 9;
    memset(tramp, 0, 4096);
    if (hook_at(close_at, (size_t)hook_close, (void **)&internal_close, tramp, saved_close, &n_close) ||
        hook_at(openat_at, (size_t)hook_openat, (void **)&internal_openat, tramp + 64, saved_openat, &n_openat))
        result = 10;
    if (!result && mprotect(tramp, 4096, 5)) result = 11;
    close_hooked = openat_hooked = 0;
    if (!result) {
        fd = ((int (*)(int, const char *, int, int))openat_at)(-100, LIBC_PATH, 0, 0);     /* AT_FDCWD, O_RDONLY */
        if (fd < 0 || openat_hooked != 1) result = 12;
        else if (read(fd, magic, 4) != 4 || memcmp(magic, "\177ELF", 4)) result = 13;
        if (fd >= 0 && (((int (*)(int))close_at)(fd) != 0 || close_hooked != 1)) result = result ? result : 14;
    }
    if (n_close && unhook_at(close_at, saved_close, n_close)) result = result ? result : 15;
    if (n_openat && unhook_at(openat_at, saved_openat, n_openat)) result = result ? result : 15;
    /* Unhooked, as before. */
    if (!result) {
        fd = ((int (*)(int, const char *, int, int))openat_at)(-100, LIBC_PATH, 0, 0);
        if (fd < 0 || ((int (*)(int))close_at)(fd) != 0 || openat_hooked != 1 || close_hooked != 1) result = 16;
    }
    munmap(tramp, 4096);
    return result;
}

/*
 * sigaction and signal hooked inline where dlsym finds them, as Facebook's libdexload hooks them (issue #69): the bytes the
 * hook's jump covers copied as they are into a trampoline that jumps back past them, and each called through its export,
 * which reaches the hook, which calls the original through the trampoline -- the old handler of SIGUSR2 asked, nothing set.
 * Their stubs begin with nops, which run anywhere: a stub's first instruction was its jump through the GOT, relative to the
 * pc, and run from the trampoline it read far past it. Then put back. 0, or the step that failed.
 */
static int (*orig_sigaction)(int, const void *, void *);
static void *(*orig_signal)(int, void *);
static int sigaction_hooked, signal_hooked;
static int hook_sigaction(int sig, const void *act, void *old) { sigaction_hooked++; return orig_sigaction(sig, act, old); }
static void *hook_signal(int sig, void *handler) { signal_hooked++; return orig_signal(sig, handler); }

int t_libc_signal_hooks(void)
{
    unsigned char *tramp, saved_sigaction[16], saved_signal[16];
    unsigned char old[256];
    size_t n_sigaction = 0, n_signal = 0, at_sigaction, at_signal;
    void *libc = dlopen("libc.so", 0), *was;
    int result = 0;
    if (!libc) return 1;
    at_sigaction = (size_t)dlsym(libc, "sigaction");
    at_signal = (size_t)dlsym(libc, "signal");
    if (!at_sigaction || !at_signal) return 2;
    tramp = mmap(0, 4096, 3, 0x22, -1, 0);
    if (tramp == (void *)-1) return 3;
    memset(tramp, 0, 4096);
    if (hook_at(at_sigaction, (size_t)hook_sigaction, (void **)&orig_sigaction, tramp, saved_sigaction, &n_sigaction) ||
        hook_at(at_signal, (size_t)hook_signal, (void **)&orig_signal, tramp + 64, saved_signal, &n_signal))
        result = 4;
    if (!result && mprotect(tramp, 4096, 5)) result = 5;
    sigaction_hooked = signal_hooked = 0;
    if (!result) {
        /* SIGUSR2 (12): its handler asked, nothing set; then signal's, the default put back as it was. */
        memset(old, 0, sizeof(old));
        if (((int (*)(int, const void *, void *))at_sigaction)(12, 0, old) != 0 || sigaction_hooked != 1) result = 6;
        was = ((void *(*)(int, void *))at_signal)(12, 0);                                   /* SIG_DFL */
        if (!result && (was == (void *)-1 || signal_hooked != 1)) result = 7;
        if (!result && ((void *(*)(int, void *))at_signal)(12, was) == (void *)-1) result = 8;
    }
    if (n_sigaction && unhook_at(at_sigaction, saved_sigaction, n_sigaction)) result = result ? result : 9;
    if (n_signal && unhook_at(at_signal, saved_signal, n_signal)) result = result ? result : 9;
    munmap(tramp, 4096);
    return result;
}

/*
 * bionic's call graph through those two, as an app's hooks on them see it: with __openat and ___close hooked as above,
 * the app's open, openat, __open_2, __openat_2 and creat each reach __openat once (AT_FDCWD where it named none, the mode
 * where the flags ask for one, O_LARGEFILE on the 32-bit ABIs), fopen's open too -- the core's stdio opens through
 * libc.so's open -- and close and fclose reach ___close; what was written is read back through each, the originals
 * working under the hooks. Put back, nothing more reaches them. `path`: a file the test may make. 0, or the step.
 */
extern int openat(int, const char *, int, ...);
extern int __open_2(const char *, int);
extern int __openat_2(int, const char *, int);
extern int creat(const char *, int);
extern ssize_t write(int, const void *, size_t);
extern void *fopen(const char *, const char *);
extern size_t fread(void *, size_t, size_t, void *);
extern size_t fwrite(const void *, size_t, size_t, void *);
extern int fclose(void *);
extern int unlink(const char *);

#if defined(__LP64__)
#define T_O_LARGEFILE 0
#elif defined(__arm__)
#define T_O_LARGEFILE 0400000
#else
#define T_O_LARGEFILE 0100000
#endif

/* What the last open that reached the hook was asked with, against what bionic's open() passes on. */
static int opened_as(int count, int dirfd, int flags, int mode)
{
    return openat_hooked == count && last_dirfd == dirfd && last_flags == (flags | T_O_LARGEFILE) && last_mode == mode;
}

/* `fd` read back from its start: `want`'s n bytes. */
static int reads(int fd, const char *want, size_t n)
{
    char got[16];
    return fd >= 0 && n <= sizeof(got) && read(fd, got, n) == (ssize_t)n && !memcmp(got, want, n);
}

int t_libc_hooks_see_opens(const char *path)
{
    unsigned char *tramp, saved_close[16], saved_openat[16];
    size_t n_close = 0, n_openat = 0, close_at = 0, openat_at = 0;
    int fd, result = libc_internals(&close_at, &openat_at);
    void *f;
    char got[8];
    if (result) return result;
    tramp = mmap(0, 4096, 3, 0x22, -1, 0);
    if (tramp == (void *)-1) return 9;
    memset(tramp, 0, 4096);
    if (hook_at(close_at, (size_t)hook_close, (void **)&internal_close, tramp, saved_close, &n_close) ||
        hook_at(openat_at, (size_t)hook_openat, (void **)&internal_openat, tramp + 64, saved_openat, &n_openat))
        result = 10;
    if (!result && mprotect(tramp, 4096, 5)) result = 11;
    close_hooked = openat_hooked = 0;
    /* open with a mode (O_RDWR | O_CREAT | O_TRUNC), written, closed. */
    if (!result) {
        fd = open(path, 02 | 0100 | 01000, 0600);
        if (fd < 0 || !opened_as(1, -100, 02 | 0100 | 01000, 0600)) result = 20;
        else if (write(fd, "megler", 6) != 6) result = 21;
        if (fd >= 0 && (close(fd) != 0 || close_hooked != 1)) result = result ? result : 22;
    }
    /* openat of its directory's descriptor's kind (AT_FDCWD), no mode where none is asked for; __open_2, __openat_2. */
    if (!result) {
        fd = openat(-100, path, 0);
        if (!opened_as(2, -100, 0, 0) || !reads(fd, "megler", 6)) result = 23;
        if (fd >= 0 && (close(fd) != 0 || close_hooked != 2)) result = result ? result : 24;
    }
    if (!result) {
        fd = __open_2(path, 0);
        if (!opened_as(3, -100, 0, 0) || !reads(fd, "megler", 6)) result = 25;
        if (fd >= 0 && (close(fd) != 0 || close_hooked != 3)) result = result ? result : 26;
    }
    if (!result) {
        fd = __openat_2(-100, path, 0);
        if (!opened_as(4, -100, 0, 0) || !reads(fd, "megler", 6)) result = 27;
        if (fd >= 0 && (close(fd) != 0 || close_hooked != 4)) result = result ? result : 28;
    }
    /* creat: open's O_CREAT | O_TRUNC | O_WRONLY. */
    if (!result) {
        fd = creat(path, 0600);
        if (fd < 0 || !opened_as(5, -100, 0100 | 01000 | 01, 0600)) result = 29;
        else if (write(fd, "stdio", 5) != 5) result = 30;
        if (fd >= 0 && (close(fd) != 0 || close_hooked != 5)) result = result ? result : 31;
    }
    /* fopen and fclose: the C library's own open and close, through the same two. */
    if (!result) {
        f = fopen(path, "r");
        if (!f || !opened_as(6, -100, 0, 0)) result = 32;
        else if (fread(got, 1, 5, f) != 5 || memcmp(got, "stdio", 5)) result = 33;
        if (f && (fclose(f) != 0 || close_hooked != 6)) result = result ? result : 34;
    }
    if (!result) {
        f = fopen(path, "w");
        if (!f || openat_hooked != 7) result = 35;
        else if (fwrite("hooked", 1, 6, f) != 6) result = 36;
        if (f && (fclose(f) != 0 || close_hooked != 7)) result = result ? result : 37;
    }
    if (n_close && unhook_at(close_at, saved_close, n_close)) result = result ? result : 15;
    if (n_openat && unhook_at(openat_at, saved_openat, n_openat)) result = result ? result : 15;
    /* Put back: what was written is there, and nothing more reaches the hooks. */
    if (!result) {
        fd = open(path, 0);
        if (!reads(fd, "hooked", 6)) result = 38;
        if (fd >= 0) close(fd);
        if (!result && (openat_hooked != 7 || close_hooked != 7)) result = 39;
    }
    unlink(path);
    munmap(tramp, 4096);
    return result;
}

/* `n` opens and closes of `path` through `op` and `cl` (libc.so's, or the core's own): how many opened (the tests time it). */
long t_libc_open_close(int (*op)(const char *, int, ...), int (*cl)(int), const char *path, long n)
{
    long i, ok = 0;
    for (i = 0; i < n; i++) {
        int fd = op(path, 0);
        if (fd >= 0) ok += cl(fd) == 0;
    }
    return ok;
}

/*
 * The linker as AppGuard (Ark ReCode's protection) finds it: its line in maps ("/linker", executable), its file read whole,
 * its .symtab's FUNCs of the linker's own names -- do_dlopen, dlsym_impl, do_dlopen's failure guard, its __openat, read
 * and __mmap2 (__dl_mmap64 on the 64-bit ABIs), local as the linker's are -- each where the file says in the line of its
 * code; and do_dlopen hooked inline there as a hook installer does, the linker's __loader_dlopen (its .symtab's too)
 * reaching the hook and through it the original, which opens libc.so. 0, or the step.
 */
#if defined(__LP64__)
#define LINKER_PATH "/system/bin/linker64"
#define LINKER_MMAP "__dl_mmap64"
#else
#define LINKER_PATH "/system/bin/linker"
#define LINKER_MMAP "__dl___mmap2"
#endif

/* `name`'s value in the SYMTAB of the ELF file `f` of `total` bytes, and whether it is a local FUNC; 0 where it has none. */
static size_t symtab_value(const unsigned char *f, size_t total, const char *name, int *local)
{
    size_t shoff, shnum, shentsize, symoff = 0, symsize = 0, stroff = 0, i;
#if defined(__LP64__)
    shoff = (size_t)*(const unsigned long long *)(f + 0x28);
    shentsize = *(const unsigned short *)(f + 0x3a);
    shnum = *(const unsigned short *)(f + 0x3c);
#else
    shoff = *(const unsigned *)(f + 0x20);
    shentsize = *(const unsigned short *)(f + 0x2e);
    shnum = *(const unsigned short *)(f + 0x30);
#endif
    if (!shoff || shoff + shnum * shentsize > total) return 0;
    for (i = 0; i < shnum; i++) {
        const unsigned char *sh = f + shoff + i * shentsize;
        unsigned type = *(const unsigned *)(sh + 4);
#if defined(__LP64__)
        size_t off = (size_t)*(const unsigned long long *)(sh + 0x18), size = (size_t)*(const unsigned long long *)(sh + 0x20);
#else
        size_t off = *(const unsigned *)(sh + 0x10), size = *(const unsigned *)(sh + 0x14);
#endif
        if (type == 2) {
            symoff = off;
            symsize = size;
        } else if (type == 3) {
            stroff = off;
        }
    }
#if defined(__LP64__)
    for (i = 0; symoff && i + 24 <= symsize; i += 24) {
        const unsigned char *s = f + symoff + i;
        unsigned nm = *(const unsigned *)s, info = s[4];
        size_t value = (size_t)*(const unsigned long long *)(s + 8);
#else
    for (i = 0; symoff && i + 16 <= symsize; i += 16) {
        const unsigned char *s = f + symoff + i;
        unsigned nm = *(const unsigned *)s, info = s[12];
        size_t value = *(const unsigned *)(s + 4);
#endif
        if ((info & 15) != 2 || stroff + nm >= total || strcmp((const char *)f + stroff + nm, name)) continue;
        *local = (info >> 4) == 0;
        return value;
    }
    return 0;
}

static void *(*linker_original)(const char *, int, const void *, const void *);
static int linker_hooked;
static void *linker_hook(const char *name, int flags, const void *extinfo, const void *caller)
{
    linker_hooked++;
    return linker_original(name, flags, extinfo, caller);
}

int t_linker_real(void)
{
    static unsigned char file[1 << 16];
    static const char *const names[] = { "__dl__Z9do_dlopenPKciPK17android_dlextinfoPKv", "__dl__Z10dlsym_implPvPKcS1_PKv",
                                         "__dl__ZZ9do_dlopenPKciPK17android_dlextinfoPKvENK3$_5clEv", "__dl___openat",
                                         "__dl_read", LINKER_MMAP };
    t_map_line lines[8];
    unsigned char *tramp, saved[16];
    size_t total = 0, at[6], loader = 0, n = 0, k;
    int nl = lines_of(LINKER_PATH, lines, 8), fd, local = 0, i, result = 0;
    t_word base = 0;
    ssize_t got;
    void *handle;
    for (i = 0; i < nl; i++)
        if (!lines[i].offset && (!base || lines[i].lo < base)) base = lines[i].lo;
    if (nl <= 0 || !base) return 1;
    for (i = 0; i < nl && !strchr(lines[i].perms, 'x'); i++) { }
    if (i == nl) return 2;
    fd = open(LINKER_PATH, 0);
    if (fd < 0) return 3;
    while (total < sizeof(file) && (got = read(fd, file + total, sizeof(file) - total)) > 0) total += (size_t)got;
    close(fd);
    if (total < 64 || memcmp(file, "\177ELF", 4)) return 4;
    for (k = 0; k < 6; k++) {
        at[k] = symtab_value(file, total, names[k], &local);
        if (!at[k] || !local) return 5;
        at[k] += (size_t)base;
        for (i = 0; i < nl; i++)
            if (strchr(lines[i].perms, 'x') && (t_word)(at[k] & ~(size_t)1) >= lines[i].lo && (t_word)(at[k] & ~(size_t)1) < lines[i].hi) break;
        if (i == nl) return 6;
    }
    loader = symtab_value(file, total, "__loader_dlopen", &local);
    if (!loader || local) return 7;
    loader += (size_t)base;
    /* do_dlopen hooked, __loader_dlopen called through the address found. */
    tramp = mmap(0, 4096, 3, 0x22, -1, 0);
    if (tramp == (void *)-1) return 8;
    memset(tramp, 0, 4096);
    if (hook_at(at[0], (size_t)linker_hook, (void **)&linker_original, tramp, saved, &n) || mprotect(tramp, 4096, 5)) result = 9;
    linker_hooked = 0;
    if (!result) {
        handle = ((void *(*)(const char *, int, const void *))loader)("libc.so", 0, (const void *)t_linker_real);
        if (!handle || linker_hooked != 1) result = 10;
    }
    if (n && unhook_at(at[0], saved, n)) result = result ? result : 11;
    munmap(tramp, 4096);
    return result;
}

/*
 * /proc/self/task and /proc/self/fd as Linux has them: a folder for each of the process's threads, this one's among them
 * by gettid(), with its comm and its status (Pid its id); a link for each descriptor open, `fd` among them. 0, or the step.
 */
typedef struct t_dirent {
    unsigned long long d_ino;
    long long d_off;
    unsigned short d_reclen;
    unsigned char d_type;
    char d_name[256];
} t_dirent;
extern void *opendir(const char *);
extern t_dirent *readdir(void *);
extern int closedir(void *);
extern int gettid(void);
extern int snprintf(char *, size_t, const char *, ...);
extern int atoi(const char *);

static int listed(const char *dir, const char *name)
{
    void *d = opendir(dir);
    t_dirent *e;
    int found = 0;
    if (!d) return -1;
    while ((e = readdir(d)) != 0)
        if (!strcmp(e->d_name, name)) found = 1;
    closedir(d);
    return found;
}

int t_proc_tasks(void)
{
    char tid[16], path[64], text[2048];
    int fd, mine, n;
    snprintf(tid, sizeof(tid), "%d", gettid());
    if (listed("/proc/self/task", tid) != 1) return 1;
    snprintf(path, sizeof(path), "/proc/self/task/%s", tid);
    if (listed(path, "status") != 1 || listed(path, "comm") != 1) return 2;
    snprintf(path, sizeof(path), "/proc/self/task/%s/comm", tid);
    fd = open(path, 0);
    n = fd >= 0 ? (int)read(fd, text, sizeof(text) - 1) : -1;
    if (fd >= 0) close(fd);
    if (n <= 1 || text[n - 1] != '\n') return 3;
    snprintf(path, sizeof(path), "/proc/self/task/%s/status", tid);
    fd = open(path, 0);
    n = fd >= 0 ? (int)read(fd, text, sizeof(text) - 1) : -1;
    if (fd >= 0) close(fd);
    if (n <= 0) return 4;
    text[n] = 0;
    snprintf(path, sizeof(path), "\nPid:\t%s\n", tid);
    if (!strstr(text, path) || !strstr(text, "\nTgid:\t")) return 5;
    if (listed("/proc/self/task/999999", "comm") != -1) return 6;
    mine = open(LIBC_PATH, 0);
    if (mine < 0) return 7;
    snprintf(tid, sizeof(tid), "%d", mine);
    n = listed("/proc/self/fd", tid);
    close(mine);
    if (n != 1) return 8;
    return listed("/proc/self/fd", tid) == 0 ? 0 : 9;
}
