/*
 * The calls into iOS that iOS's calling convention and Android's lay out
 * differently, made from code compiled the way iOS expects
 * (mg_darwin_sys.c, SYS_CFLAGS in tools/ios-env.sh) for the core, which is
 * compiled the way Android expects (docs/IOS-ABI.md).
 *
 * The two conventions differ only in where a 64-bit value goes: AAPCS puts it
 * in an even pair of registers, at an 8-aligned place on the stack and at an
 * 8-aligned offset in a structure; Apple's armv7 convention in the next free
 * register or word. So everything declared here is neutral by construction:
 *
 *   - every argument is 32 bits wide (a 64-bit offset is passed as two
 *     halves, low first), which both conventions put in the same register
 *     or stack word;
 *   - a 64-bit result is fine: both return it in r0:r1;
 *   - a structure shared through a pointer has each 64-bit member at an
 *     offset that is a multiple of 8 and a size that is one, so that both
 *     compilers lay it out alike.
 *
 * Nothing here includes an iOS header: the core includes this, and the core
 * must not see iOS's own structures (its struct stat is laid out by Apple's
 * rules, and the core's compiler would lay it out by AAPCS's).
 */
#ifndef MG_DARWIN_SYS_H
#define MG_DARWIN_SYS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mg_sys_stat {
    uint32_t mode;                     /* st_mode */
    uint32_t nlink;
    uint64_t size;                     /* offset 8 */
    uint64_t ino;                      /* 16 */
    int64_t mtime_ns, atime_ns, ctime_ns;   /* 24, 32, 40 */
    uint64_t blocks;                   /* 48: 512-byte blocks */
    uint32_t uid, gid;                 /* 56 */
    uint32_t dev, rdev;                /* 64 */
    uint32_t blksize, pad;             /* 72 */
} mg_sys_stat;                         /* 80 */

/* mmap(2); (void *)-1 on failure with errno set. */
void *mg_sys_mmap(void *addr, uint32_t len, int prot, int flags, int fd, uint32_t off_lo, uint32_t off_hi);
int32_t mg_sys_pread(int fd, void *buf, uint32_t n, uint32_t off_lo, uint32_t off_hi);
int32_t mg_sys_pwrite(int fd, const void *buf, uint32_t n, uint32_t off_lo, uint32_t off_hi);
int64_t mg_sys_lseek(int fd, uint32_t off_lo, uint32_t off_hi, int whence);
int mg_sys_ftruncate(int fd, uint32_t size_lo, uint32_t size_hi);
/* 0, or -1 with errno set. `follow`: stat rather than lstat. */
int mg_sys_fstat(int fd, mg_sys_stat *out);
int mg_sys_path_stat(const char *path, mg_sys_stat *out, int follow);
/* A volume's size and what may still be written to it, in bytes. */
int mg_sys_space(const char *path, uint64_t *total, uint64_t *available);

/* A directory's entries one at a time: 1 with the name and its type (DT_*), 0 at the end, -1 on an error. */
void *mg_sys_opendir(const char *path, int *err_no);
void *mg_sys_fdopendir(int fd, int *err_no);
int mg_sys_readdir(void *dir, char *name, uint32_t size, int *type);
void mg_sys_closedir(void *dir);

/*
 * Memory several mappings can show at once (a Mach memory entry): mg_sys_mem_entry makes it zero-filled, each
 * mg_sys_mem_map is a view of it at an address of the kernel's choice (prot: 1 read, 2 write, 4 execute), mg_sys_mem_free
 * gives the entry back (views stay until unmapped).
 */
uint32_t mg_sys_mem_entry(uint32_t size_lo, uint32_t size_hi);
void *mg_sys_mem_map(uint32_t entry, uint32_t off_lo, uint32_t off_hi, uint32_t size, int prot);
/*
 * A view of an entry at exactly `at` (free), no access until protected; NULL when refused. `copy`: vm_map's copy, the entry's
 * bytes as they are now; else the entry itself, what is written to it later included.
 */
void *mg_sys_mem_map_at(uint32_t entry, uint32_t off_lo, uint32_t off_hi, uint32_t size, void *at, int copy);
/*
 * [at, at + size) of a view of the entry (from its offset off) made the process's own, in place and at once: vm_map's copy
 * of those bytes put over them (VM_FLAGS_OVERWRITE), each part with the access it has. 0, or -1.
 */
int mg_sys_mem_privatize(uint32_t entry, uint32_t off_lo, uint32_t off_hi, void *at, uint32_t size);
void mg_sys_mem_free(uint32_t entry);
/* Bytes of physical memory, and the bytes resident in this process now. */
uint64_t mg_sys_physical_memory(void);
uint64_t mg_sys_resident(void);

/*
 * One conversion of printf, made by iOS's own snprintf: the core's printf (mg_ios_format.c) parses the format and fetches
 * each argument by Android's rules, and hands it here with a format of that one conversion alone. The result is what
 * snprintf returns.
 */
int mg_sys_fmt_i32(char *out, uint32_t n, const char *spec, uint32_t v);
int mg_sys_fmt_i64(char *out, uint32_t n, const char *spec, uint32_t lo, uint32_t hi);
int mg_sys_fmt_f64(char *out, uint32_t n, const char *spec, uint32_t lo, uint32_t hi);
int mg_sys_fmt_ptr(char *out, uint32_t n, const char *spec, const void *p);

#ifdef __cplusplus
}
#endif

#endif
