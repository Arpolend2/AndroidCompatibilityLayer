/* Guest file descriptors, for the parts of the layer that are not libc: the looper, assets, sockets. */
#ifndef MG_FD_H
#define MG_FD_H

#include "../mg_base.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Android's struct pollfd. */
typedef struct mg_pollfd {
    int fd;
    i16 events, revents;
} mg_pollfd;

#define MG_POLLIN 1
#define MG_POLLOUT 4
#define MG_POLLERR 8
#define MG_POLLHUP 0x10

/* poll() over guest descriptors: -1 waits forever, 0 does not wait. */
int mg_fd_poll(mg_pollfd *fds, int count, int timeout_ms);

i32 mg_fd_read(int fd, void *buf, u32 n);
i32 mg_fd_write(int fd, const void *buf, u32 n);
i32 mg_fd_pread(int fd, void *buf, u32 n, u64 offset);
/*
 * A descriptor's open file, held apart from the descriptor, which the app may close meanwhile: what a shared file mapping
 * writes back to (mg_libc_mem.c). NULL for a descriptor that is not open. Let go with mg_fd_let_go.
 */
void *mg_fd_hold(int fd);
/* Another hold of a held file (NULL for NULL), let go with mg_fd_let_go: a write-back's own, as the mapping that held it may go meanwhile. */
void *mg_fd_held_ref(void *held);
i32 mg_fd_held_pwrite(void *held, const void *buf, u32 n, u64 offset);
i32 mg_fd_held_pread(void *held, void *buf, u32 n, u64 offset);
/* Whether two held files are one: the same open file, or files of the same guest path (another descriptor of it). */
bool mg_fd_held_same(const void *a, const void *b);
void mg_fd_let_go(void *held);
/*
 * A descriptor passed over a socket (SCM_RIGHTS, mg_net.c): mg_fd_ref holds its open file, whatever it is, apart from the
 * descriptor (NULL with errno EBADF when it is not open), as the kernel holds a file in flight; mg_fd_install makes a new
 * descriptor of such a hold, the lowest free one, which then owns it (-1 with errno EMFILE, the hold still the caller's).
 * A hold never installed is let go with mg_fd_let_go.
 */
void *mg_fd_ref(int fd);
int mg_fd_install(void *ref, bool cloexec);
/* Data went through a held socket: an edge-triggered epoll set reports it anew (mg_libc_io.c, epoll_check). */
void mg_fd_moved(void *held);
i64 mg_fd_seek(int fd, i64 offset, int whence);
int mg_fd_close(int fd);
/* Close a descriptor only if it still refers to the object held by the caller. */
int mg_fd_close_held(int fd, void *held);
/* Descriptor `fd` is the process of linker scope `ld_scope`'s own from now on (0: the app's own), as one handed to it is. */
void mg_fd_set_process(int fd, int ld_scope);
/* That process has ended: its own sockets that no live process shares are shut, as the kernel's close of a dead process's
   last descriptor of them shuts them (their numbers stay taken); how many. */
int mg_fd_close_process(int ld_scope);
/* shutdown(fd, SHUT_RDWR) of a socket (mg_net.c): its peer hears its end. 0, or -1 for a descriptor that is no socket. */
int mg_net_shutdown_fd(int fd);
/* An open and a close that bionic makes inside its C library for an app's call (fopen's, fclose's...): through libc.so's
   open and close, and so through __openat and ___close, where an app may hook them (mg_libc_io.c). */
int mg_guest_open(const char *path, int flags, int mode);
int mg_guest_close(int fd);
/* The guest path a regular file open as `fd` was opened by (malloc'd), and its inode; NULL for any other descriptor. */
char *mg_fd_file_path(int fd, u32 *ino);
/*
 * mmap(MAP_SHARED) of shared memory (ashmem, memfd, ASharedMemory): a view of the same pages as every other mapping of it,
 * at an address of its own. *writable says whether the view may be written; *base and *mapped are what
 * mg_section_unmap takes. NULL with errno ENODEV when the descriptor is not shared memory. With `code` (PROT_EXEC without
 * PROT_WRITE) the view is one that may be run, read-only (mg_section_map_code), where the host gives one.
 */
/*
 * A read-only view of [offset, offset + len) of a regular file opened read-only, backed by the file (mg_file_map), as
 * mg_fd_shm_map gives: NULL with GE_NODEV for anything else, or where the range is past the file's end.
 */
void *mg_fd_file_map(int fd, u64 offset, size_t len, void **base, size_t *mapped);
/* A private copy-on-write view of a regular file's bytes (mg_file_map_cow), opened for reading; NULL with errno ENODEV for any other. */
void *mg_fd_file_map_cow(int fd, u64 offset, size_t len, void **base, size_t *mapped);
/*
 * A readable and writable shared view of a regular file opened for reading and writing (mg_file_map_shared): what is
 * written into it is the file's at once. NULL with errno ENODEV for any other descriptor, or where the range is past the
 * file's end.
 */
void *mg_fd_file_map_shared(int fd, u64 offset, size_t len, void **base, size_t *mapped);
/*
 * The same view for a mapping that is private and read-only, where the descriptor is of a file of the host's own
 * (mg_fs_mount_host_file) opened read-only and the range is within it; NULL for anything else, errno left as it was.
 */
void *mg_fd_host_file_map(int fd, u64 offset, size_t len, void **base, size_t *mapped);
void *mg_fd_shm_map(int fd, u64 offset, size_t len, bool code, bool *writable, void **base, size_t *mapped);
/* A descriptor on a host file (MG_O_* flags), for handing the guest a file that has no guest path -- the APK itself. */
int mg_fd_open_host(const char *host_path, int host_flags);
/* Exclusive lock on byte zero of a local file until its descriptor is closed. Returns a guest errno or zero. */
int mg_fd_lock_file(int fd, unsigned wait_ms);
#if !defined(_WIN32) && !defined(MG_CORE_ELF)
/* Duplicate regular files between guest and host descriptor tables; the caller retains its descriptor. */
int mg_fd_dup_native_regular(int fd);
int mg_fd_import_native_regular(int fd);
#endif
int mg_fd_eventfd(unsigned initial, int flags);
/*
 * A timer descriptor on the monotonic clock (timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC)), and its time
 * set to `when_ns` of mg_time_monotonic_ns (0 disarms it; a time past expires at once): readable from then on, the count of
 * its expirations read as 8 bytes.
 */
int mg_fd_timer(void);
int mg_fd_timer_at(int fd, u64 when_ns);
/*
 * Shared memory as a descriptor (ASharedMemory_create, memfd_create): `size` zeroed bytes of a section of the host's, read
 * and written like a file and mapped by mmap (mg_fd_shm_map), every mapping a view of the same pages. The descriptor holds
 * no view of its own: read and write map what they copy for the copy. -1 with errno on failure.
 */
int mg_fd_shm_create(const char *name, u64 size);
/* Its protection (ASharedMemory_setProt): from then on a mapping may be no more than that (G_PROT_* bits). 0, or -1 with errno. */
int mg_fd_shm_set_prot(int fd, int prot);
/* The protection a shared memory descriptor allows, or -1 when the descriptor is not one. */
int mg_fd_shm_prot(int fd);
/* Its size, or -1. */
i64 mg_fd_shm_size(int fd);
/*
 * Whether it is shared memory never written nor mapped shared and writable since it was made: all zero, as it was made.
 * A private mapping of it (mmap) is then fresh memory, with nothing to copy into it.
 */
bool mg_fd_shm_zero(int fd);
/* Whether it is shared memory named `name` (ashmem's name, ASHMEM_SET_NAME or ashmem_create_region's). */
bool mg_fd_shm_named(int fd, const char *name);
/* Its name, malloc'd; NULL for a descriptor that is not shared memory, or one of no name. */
char *mg_fd_shm_name(int fd);

/* A descriptor whose object another module implements. Each call may be NULL. */
typedef struct mg_fd_ops {
    i32 (*read)(void *obj, void *buf, u32 n, bool nonblock);
    i32 (*write)(void *obj, const void *buf, u32 n, bool nonblock);
    /* Which of Android's POLL* bits hold now, of `events` and POLLERR and POLLHUP. Called with the descriptor table locked: it must not block or use descriptors. */
    int (*poll)(void *obj, int events);
    int (*readable)(void *obj);        /* bytes that can be read without blocking */
    void (*set_nonblock)(void *obj, bool on);
    /* Never called with the descriptor table locked. */
    void (*close)(void *obj);
    /* An ioctl other than FIONREAD and FIONBIO: 0, or -1 with errno set. NULL: ENOTTY. */
    int (*ioctl)(void *obj, unsigned request, void *arg);
    /* What fstat says it is: its S_IF* bits (S_IFSOCK); 0 a character device. */
    u32 file_type;
    /* Every change of what `poll` says is followed by mg_fd_notify, so a poll need not look again by itself every few milliseconds. */
    bool announces;
} mg_fd_ops;

int mg_fd_register(const mg_fd_ops *ops, void *obj);
/* The same with the descriptor's flags as Android numbers them: its access mode, O_NONBLOCK, O_CLOEXEC. */
int mg_fd_register_with(const mg_fd_ops *ops, void *obj, int flags);
/* The object behind a descriptor registered with these ops, or NULL. */
void *mg_fd_ext(int fd, const mg_fd_ops *ops);
/*
 * The same, kept for the caller until mg_fd_let_go(*held) whatever the app does to the descriptor meanwhile (another thread may close it while
 * this one waits on it). *flags: the descriptor's O_* flags now (O_NONBLOCK). NULL with errno EBADF when the descriptor is not open and
 * ENOTSOCK when it is something else, sockets being what these are for.
 */
void *mg_fd_ext_hold(int fd, const mg_fd_ops *ops, void **held, int *flags);
/* Wake every wait that looks at an object whose ops announce (a socket): something such an object reports has changed. */
MG_HOSTCB void mg_fd_notify(void);

/*
 * Waiting as the layer's own descriptors wait: under the descriptor table's lock, each thread on a condition of its own, woken by an
 * announcement (mg_fd_notify, mg_fd_notify_locked) -- not by the changes of pipes and eventfds, which wake only their own waiters. A module
 * that looks at its object's state under the lock and then waits misses no announcement made after it looked.
 */
void mg_fd_lock(void);
/* Mark inherited guest-only descriptors whose open descriptions cannot be shared yet. */
void mg_fd_fork_child(void);
void mg_fd_unlock(void);
void mg_fd_notify_locked(void);
/*
 * How many times the descriptors' lock was taken by a thread that held the mappings' lock (mg_libc_mem.c), which is never to
 * be: a fault on a page given back, met under the descriptors' lock, waits for the mappings' lock (mg_libc_io.c, io_lock_wanted).
 */
u32 mg_fd_lock_taken_under_mappings(void);
/* What ended a wait. MG_FD_INTERRUPTED: a handler that did not ask for SA_RESTART ran; MG_FD_HANDLER_RAN: one that did. */
enum { MG_FD_WOKEN = 0, MG_FD_TIMED_OUT, MG_FD_HANDLER_RAN, MG_FD_INTERRUPTED };
/* With the lock held: until something is announced, `timeout_ns` (0: no limit) has passed, or a signal for the thread has been handled (the lock let go of meanwhile). It may end sooner, as a time run out (a look again at most every 200 ms): callers keep their own limits. */
int mg_fd_wait_locked(u64 timeout_ns);

/* Where a prefix of Android's file system is on the host. */
void mg_fs_mount(const char *guest_prefix, const char *host_dir);
void mg_fs_mount_read_only(const char *guest_prefix, const char *host_dir);
/*
 * One file of the host's own under a guest path of its own: a file that is there whether or not Megler is, which nobody
 * here writes, renames or removes -- a font of Windows's. It is not opened for writing (EROFS), and a private read-only
 * mapping of it is a view of the file as a shared one is (mg_fd_host_file_map): a copy of a font for Chinese is 20 MB of
 * the app's own memory for as long as it draws with it.
 */
void mg_fs_mount_host_file(const char *guest_path, const char *host_file);
/*
 * The host's own fonts made part of Android's font list (megler_run_config.host_fonts). `list` is the host path of the
 * Android root's etc/fonts.xml, which is read and not changed; `made` is where the list the app reads is written: the
 * root's, with a family for each of `fonts` whose file is there before its end, in their order, as
 *     <family lang="zh-Hans"><font weight="400" style="normal" index="1">host/0.ttc</font></family>
 * It is mounted as <guest_root>/etc/fonts.xml and each font's file as <guest_root>/fonts/host/<n>.<ttf|ttc|otf|otc>
 * (mg_fs_mount_host_file), where n counts the fonts used; and the first font of Chinese, Japanese and Korean each under
 * Android's own name of its font for that language as well (<guest_root>/fonts/NotoSansSC-Regular.otf, DroidSansFallback.ttf
 * and the rest: mg_libc_io.c, k_android_font_names), unless the root has that file. Returns how many were used -- 0 with nothing mounted as the
 * list where there is no list to add to, no font's file is there, or `made` cannot be written -- and, in `said`, their
 * langs for the log. `made` is written only when it does not hold that list already.
 */
typedef struct mg_fs_font {
    const char *path;                  /* the host's file */
    int index;                         /* the face in a collection */
    const char *langs;                 /* fonts.xml's lang: letters, digits, '-', and spaces between tags */
} mg_fs_font;
int mg_fs_host_fonts(const char *guest_root, const char *list, const char *made, const mg_fs_font *fonts, int count, char *said, size_t said_size);
/*
 * The host's path for a path of the app's under one of its mounts (not "/" alone): /data/data/<package>/..., /sdcard/...;
 * NULL for any other path, the host's own among them. Freed by the caller.
 */
char *mg_fs_app_path_host(const char *path);

#ifdef __cplusplus
}
#endif

#endif
