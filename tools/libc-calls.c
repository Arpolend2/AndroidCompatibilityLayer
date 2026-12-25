/*
 * The functions of Megler's libc.so that are code of its own rather than a stub of tools/libc-so.py's: bionic 9's open()
 * and openat() and their kin, which make their system call through __openat, and close(), through ___close, as bionic's
 * libc/bionic/open.cpp and close.cpp do. An app that hooks __openat or ___close inline where it finds them in libc.so's
 * .symtab -- AppGuard, Ark ReCode's protection -- so sees every open and close an app's code makes, as on Android.
 * __openat and ___close themselves are stubs (libc.S), hookable, that go on to the core's openat and close.
 *
 * tools/build-libc.sh compiles this with the NDK's clang for each ABI and links it with libc.S, with
 * -Bsymbolic-functions: a call here to __openat, ___close or __errno is a call of libc.so's own function, never through
 * a PLT entry. Nothing else of a C library is used, and nothing is imported.
 */

#define AT_FDCWD (-100)
#define O_CREAT 0100
#define O_WRONLY 01
#define O_TRUNC 01000
#define EINTR 4
#if defined(__arm__) || defined(__aarch64__)
#define O_DIRECTORY 040000
#define O_LARGEFILE 0400000
#else
#define O_DIRECTORY 0200000
#define O_LARGEFILE 0100000
#endif
#define O_TMPFILE (020000000 | O_DIRECTORY)

/* libc.S's: the system calls' stubs, and errno's place (the core's). */
extern int __openat(int dirfd, const char *path, int flags, int mode);
extern int ___close(int fd);
extern int *__errno(void);

static inline int force_O_LARGEFILE(int flags)
{
#if defined(__LP64__)
    return flags;
#else
    return flags | O_LARGEFILE;
#endif
}

static inline int needs_mode(int flags) { return (flags & O_CREAT) == O_CREAT || (flags & O_TMPFILE) == O_TMPFILE; }

/*
 * open(path, flags, ...) and openat(dirfd, path, flags, ...): their mode taken as the next argument of the integer
 * registers' (the stack's on x86) -- where every ABI here passes a variadic int as it passes a named one -- and read only
 * where the flags ask for one, as bionic's va_arg reads it. So open goes on to __openat by a jump, not a call, on all but
 * x86: the return address the core's function sees is the app's, as it was when open was a stub (the flags
 * trace-files-<library> know a caller by it).
 */
int open(const char *path, int flags, int mode)
{
    return __openat(AT_FDCWD, path, force_O_LARGEFILE(flags), needs_mode(flags) ? mode : 0);
}
int open64(const char *path, int flags, int mode) __attribute__((alias("open")));

/* (bionic's ends the process when the flags ask for a mode that _FORTIFY_SOURCE's caller did not give; the core's
   __open_2 gave none and went on, and so does this.) */
int __open_2(const char *path, int flags) { return __openat(AT_FDCWD, path, force_O_LARGEFILE(flags), 0); }

int openat(int dirfd, const char *path, int flags, int mode)
{
    return __openat(dirfd, path, force_O_LARGEFILE(flags), needs_mode(flags) ? mode : 0);
}
int openat64(int dirfd, const char *path, int flags, int mode) __attribute__((alias("openat")));

int __openat_2(int dirfd, const char *path, int flags) { return __openat(dirfd, path, force_O_LARGEFILE(flags), 0); }

int creat(const char *path, int mode) { return open(path, O_CREAT | O_TRUNC | O_WRONLY, mode); }
int creat64(const char *path, int mode) __attribute__((alias("creat")));

/* A close that a signal interrupted has closed the descriptor all the same (bionic's close.cpp). */
int close(int fd)
{
    int rc = ___close(fd);
    if (rc == -1 && *__errno() == EINTR) return 0;
    return rc;
}
