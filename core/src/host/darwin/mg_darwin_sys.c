/*
 * The calls into iOS that the two calling conventions lay out differently
 * (mg_darwin_sys.h). This file alone is compiled the way iOS expects
 * (SYS_CFLAGS): here an off_t and a struct stat are what iOS means by them.
 * Nothing of it elsewhere: every other host's build compiles each file of the core.
 */
#if defined(__APPLE__)
#include "mg_darwin_sys.h"

#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <mach/mach.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <unistd.h>

/* Checked here, where the compiler is Apple's: the layout the core's compiler gives it is checked in mg_host_darwin.c. */
_Static_assert(sizeof(mg_sys_stat) == 80, "mg_sys_stat is laid out alike by both conventions");
_Static_assert(__builtin_offsetof(mg_sys_stat, size) == 8 && __builtin_offsetof(mg_sys_stat, blocks) == 48, "mg_sys_stat");

static off_t off_of(uint32_t lo, uint32_t hi) { return (off_t)(((uint64_t)hi << 32) | lo); }

void *mg_sys_mmap(void *addr, uint32_t len, int prot, int flags, int fd, uint32_t off_lo, uint32_t off_hi)
{
    return mmap(addr, len, prot, flags, fd, off_of(off_lo, off_hi));
}

int32_t mg_sys_pread(int fd, void *buf, uint32_t n, uint32_t off_lo, uint32_t off_hi)
{
    return (int32_t)pread(fd, buf, n, off_of(off_lo, off_hi));
}

int32_t mg_sys_pwrite(int fd, const void *buf, uint32_t n, uint32_t off_lo, uint32_t off_hi)
{
    return (int32_t)pwrite(fd, buf, n, off_of(off_lo, off_hi));
}

int64_t mg_sys_lseek(int fd, uint32_t off_lo, uint32_t off_hi, int whence)
{
    return (int64_t)lseek(fd, off_of(off_lo, off_hi), whence);
}

int mg_sys_ftruncate(int fd, uint32_t size_lo, uint32_t size_hi) { return ftruncate(fd, off_of(size_lo, size_hi)); }

static int64_t ns_of(struct timespec t) { return (int64_t)t.tv_sec * 1000000000ll + t.tv_nsec; }

static void fill(const struct stat *s, mg_sys_stat *out)
{
    memset(out, 0, sizeof(*out));
    out->mode = s->st_mode;
    out->nlink = s->st_nlink;
    out->size = (uint64_t)s->st_size;
    out->ino = (uint64_t)s->st_ino;
    out->mtime_ns = ns_of(s->st_mtimespec);
    out->atime_ns = ns_of(s->st_atimespec);
    out->ctime_ns = ns_of(s->st_ctimespec);
    out->blocks = (uint64_t)s->st_blocks;
    out->uid = s->st_uid;
    out->gid = s->st_gid;
    out->dev = (uint32_t)s->st_dev;
    out->rdev = (uint32_t)s->st_rdev;
    out->blksize = (uint32_t)s->st_blksize;
}

int mg_sys_fstat(int fd, mg_sys_stat *out)
{
    struct stat s;
    if (fstat(fd, &s) != 0) return -1;
    fill(&s, out);
    return 0;
}

int mg_sys_path_stat(const char *path, mg_sys_stat *out, int follow)
{
    struct stat s;
    if ((follow ? stat(path, &s) : lstat(path, &s)) != 0) return -1;
    fill(&s, out);
    return 0;
}

int mg_sys_space(const char *path, uint64_t *total, uint64_t *available)
{
    struct statfs s;
    if (statfs(path, &s) != 0) return -1;
    *total = (uint64_t)s.f_blocks * s.f_bsize;
    *available = (uint64_t)s.f_bavail * s.f_bsize;
    return 0;
}

void *mg_sys_opendir(const char *path, int *err_no)
{
    DIR *d = opendir(path);
    if (!d && err_no) *err_no = errno;
    return d;
}

void *mg_sys_fdopendir(int fd, int *err_no)
{
    /*
     * fdopendir came with iOS 8: looked up, so that the program still loads on iOS 6. Before it, the directory is opened
     * again by the path the descriptor has (F_GETPATH), and the descriptor, which fdopendir would have taken over, closed.
     */
    DIR *(*fn)(int) = (DIR * (*)(int)) dlsym(RTLD_DEFAULT, "fdopendir");
    DIR *d;
    char path[1024];
    if (fn) {
        d = fn(fd);
        if (!d && err_no) *err_no = errno;
        return d;
    }
    if (fcntl(fd, F_GETPATH, path) != 0) {
        if (err_no) *err_no = errno;
        return NULL;
    }
    d = opendir(path);
    if (!d) {
        if (err_no) *err_no = errno;
        return NULL;
    }
    close(fd);
    return d;
}

int mg_sys_readdir(void *dir, char *name, uint32_t size, int *type)
{
    struct dirent *e;
    errno = 0;
    e = readdir((DIR *)dir);
    if (!e) return errno ? -1 : 0;
    snprintf(name, size, "%s", e->d_name);
    *type = e->d_type;
    return 1;
}

void mg_sys_closedir(void *dir) { if (dir) closedir((DIR *)dir); }

uint32_t mg_sys_mem_entry(uint32_t size_lo, uint32_t size_hi)
{
    size_t bytes = (size_t)(((uint64_t)size_hi << 32) | size_lo);
    memory_object_size_t size = bytes;
    mach_port_t entry = MACH_PORT_NULL;
    kern_return_t kr;
    /*
     * Anonymous shared memory of that size, then an entry naming it; the first mapping is let go once the entry holds the
     * pages. The memory is mapped readable, writable and executable at once: an entry may give its views no more than
     * the memory it was made of allows, and memory of vm_allocate's may never be executed (seen on an iPad 2 with iOS
     * 6.1.3: the entry was refused with execute, KERN_PROTECTION_FAILURE, and a view for code then could not be made).
     * A jailbroken kernel lets mmap make it so.
     */
    void *at = mmap(NULL, bytes, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_ANON | MAP_SHARED, -1, 0);
    if (at == MAP_FAILED) at = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_ANON | MAP_SHARED, -1, 0);
    if (at == MAP_FAILED) return 0;
    kr = mach_make_memory_entry_64(mach_task_self(), &size, (memory_object_offset_t)(uintptr_t)at, VM_PROT_READ | VM_PROT_WRITE | VM_PROT_EXECUTE,
                                   &entry, MACH_PORT_NULL);
    if (kr != KERN_SUCCESS) {
        /* Without the right to execute: what a view for code then cannot have. */
        size = bytes;
        kr = mach_make_memory_entry_64(mach_task_self(), &size, (memory_object_offset_t)(uintptr_t)at, VM_PROT_READ | VM_PROT_WRITE, &entry, MACH_PORT_NULL);
    }
    munmap(at, bytes);
    return kr == KERN_SUCCESS ? (uint32_t)entry : 0;
}

void *mg_sys_mem_map(uint32_t entry, uint32_t off_lo, uint32_t off_hi, uint32_t size, int prot)
{
    vm_address_t at = 0;
    vm_prot_t p = ((prot & 1) ? VM_PROT_READ : 0) | ((prot & 2) ? VM_PROT_WRITE : 0) | ((prot & 4) ? VM_PROT_EXECUTE : 0);
    kern_return_t kr = vm_map(mach_task_self(), &at, size, 0, VM_FLAGS_ANYWHERE, (mem_entry_name_port_t)entry,
                              (vm_offset_t)(((uint64_t)off_hi << 32) | off_lo), FALSE, p, VM_PROT_ALL, VM_INHERIT_NONE);
    if (kr != KERN_SUCCESS)
        kr = vm_map(mach_task_self(), &at, size, 0, VM_FLAGS_ANYWHERE, (mem_entry_name_port_t)entry, (vm_offset_t)(((uint64_t)off_hi << 32) | off_lo),
                    FALSE, p, p, VM_INHERIT_NONE);
    return kr == KERN_SUCCESS ? (void *)at : NULL;
}

/*
 * vm_map's copy: the view's pages are the entry's until one is written, then a copy of the view's own, and the entry keeps
 * its bytes -- Linux's MAP_PRIVATE of a memfd. With no access until protected (the current protection none, the most the
 * entry allows), at the address asked or not at all.
 */
void *mg_sys_mem_map_at(uint32_t entry, uint32_t off_lo, uint32_t off_hi, uint32_t size, void *at, int copy)
{
    vm_address_t a = (vm_address_t)at;
    vm_offset_t off = (vm_offset_t)(((uint64_t)off_hi << 32) | off_lo);
    kern_return_t kr = vm_map(mach_task_self(), &a, size, 0, VM_FLAGS_FIXED, (mem_entry_name_port_t)entry, off, copy ? TRUE : FALSE, VM_PROT_NONE,
                              VM_PROT_ALL, VM_INHERIT_NONE);
    if (kr != KERN_SUCCESS) {
        a = (vm_address_t)at;
        kr = vm_map(mach_task_self(), &a, size, 0, VM_FLAGS_FIXED, (mem_entry_name_port_t)entry, off, copy ? TRUE : FALSE, VM_PROT_NONE,
                    VM_PROT_READ | VM_PROT_WRITE, VM_INHERIT_NONE);
    }
    if (kr != KERN_SUCCESS) return NULL;
    if (a != (vm_address_t)at) {
        vm_deallocate(mach_task_self(), a, size);
        return NULL;
    }
    return at;
}

int mg_sys_mem_privatize(uint32_t entry, uint32_t off_lo, uint32_t off_hi, void *at, uint32_t size)
{
    vm_address_t a = (vm_address_t)at, end = a + size;
    vm_offset_t off = (vm_offset_t)(((uint64_t)off_hi << 32) | off_lo);
    while (a < end) {
        /* The part from `a` with one access (a region of the map, cut to the range), and the copy put over it with that access. */
        vm_address_t r = a, to;
        vm_size_t rsize = 0;
        vm_region_basic_info_data_t info;
        mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT;
        mach_port_t object = MACH_PORT_NULL;
        vm_prot_t prot = VM_PROT_NONE;
        kern_return_t kr;
        if (vm_region(mach_task_self(), &r, &rsize, VM_REGION_BASIC_INFO, (vm_region_info_t)&info, &count, &object) == KERN_SUCCESS && r <= a) {
            prot = info.protection;
            to = r + rsize < end ? r + rsize : end;
        } else {
            to = end;
        }
        if (object != MACH_PORT_NULL) mach_port_deallocate(mach_task_self(), object);
        r = a;
        kr = vm_map(mach_task_self(), &r, to - a, 0, VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE, (mem_entry_name_port_t)entry, off + (a - (vm_address_t)at), TRUE,
                    prot, VM_PROT_ALL, VM_INHERIT_NONE);
        if (kr != KERN_SUCCESS) {
            r = a;
            kr = vm_map(mach_task_self(), &r, to - a, 0, VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE, (mem_entry_name_port_t)entry, off + (a - (vm_address_t)at),
                        TRUE, prot, prot | VM_PROT_READ | VM_PROT_WRITE, VM_INHERIT_NONE);
        }
        if (kr != KERN_SUCCESS || r != a) return -1;
        a = to;
    }
    return 0;
}

void mg_sys_mem_free(uint32_t entry)
{
    if (entry) mach_port_deallocate(mach_task_self(), (mach_port_t)entry);
}

uint64_t mg_sys_physical_memory(void)
{
    uint64_t mem = 0;
    size_t len = sizeof(mem);
    int mib[2] = { CTL_HW, HW_MEMSIZE };
    if (sysctl(mib, 2, &mem, &len, NULL, 0) != 0) {
        uint32_t small = 0;
        len = sizeof(small);
        mib[1] = HW_PHYSMEM;
        if (sysctl(mib, 2, &small, &len, NULL, 0) != 0) return 0;
        mem = small;
    }
    return mem;
}

uint64_t mg_sys_resident(void)
{
    struct task_basic_info info;
    mach_msg_type_number_t count = TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_BASIC_INFO, (task_info_t)&info, &count) != KERN_SUCCESS) return 0;
    return (uint64_t)info.resident_size;
}

int mg_sys_fmt_i32(char *out, uint32_t n, const char *spec, uint32_t v) { return snprintf(out, n, spec, v); }

int mg_sys_fmt_i64(char *out, uint32_t n, const char *spec, uint32_t lo, uint32_t hi)
{
    return snprintf(out, n, spec, (unsigned long long)(((uint64_t)hi << 32) | lo));
}

int mg_sys_fmt_f64(char *out, uint32_t n, const char *spec, uint32_t lo, uint32_t hi)
{
    uint64_t bits = ((uint64_t)hi << 32) | lo;
    double d;
    memcpy(&d, &bits, sizeof(d));
    return snprintf(out, n, spec, d);
}

int mg_sys_fmt_ptr(char *out, uint32_t n, const char *spec, const void *p) { return snprintf(out, n, spec, p); }

#endif /* __APPLE__ */
