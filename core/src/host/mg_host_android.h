/*
 * The host layer on an Android device (MG_HOST_ANDROID, docs/ANDROID.md): Megler's core in an ordinary Android app,
 * loaded by the device's own linker, its host the device's own bionic -- of the oldest Android Megler runs on, 4.4
 * (API 19) for the 32-bit ABIs and 5.0 (API 21) for the 64-bit ones.
 *
 * mg_host_posix.c is that host layer as it is for Linux; this is what it needs on such a device beyond it, included by
 * it alone, after the system's headers:
 *
 *   - functions bionic has only from a later Android than the oldest (epoll_create1, accept4: 5.0; getifaddrs: 7.0;
 *     pthread_condattr_setclock: 5.0): each the device's own where it has it (mg_android_later), else done another way;
 *   - shared memory where the kernel has no memfd_create (before Linux 3.17: most phones of Android 4.4 to 6): ashmem;
 *   - the places of the three words the patched guest code reads at a fixed offset from the host's thread pointer (the
 *     guest's thread pointer, its stack guard, the patcher's scratch word). On Linux they are thread-locals of the
 *     initial-exec model; a library the device's linker loads has no such thing before Android 10 (no ELF TLS at all:
 *     its thread-locals are emulated, each found by a call). So each is a pthread key of its own, whose value bionic
 *     keeps in the thread's own block at the same offset from the thread pointer in every thread -- found once, by
 *     setting the key and looking for the value there, and checked on a second thread (mg_android_slots_init). Where that
 *     place is out of the patched code's reach (Android 10 and later keep the values before the thread pointer), on
 *     32-bit ARM the words are a block of each thread's that TPIDRURW points at instead.
 */
#ifndef MG_HOST_ANDROID_H
#define MG_HOST_ANDROID_H

#if defined(MG_HOST_ANDROID)

#include <ifaddrs.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/socket.h>
#include <time.h>

/* (EPOLL_CLOEXEC is O_CLOEXEC; <sys/epoll.h> takes it away before API 21, so it is given again below.) */
/* A function of a later Android than the one this is built for, as the device's own libraries have it: NULL where it
   has none. Looked up once a name (dlsym in the libraries already loaded: libc, libm, libdl, liblog, libandroid). */
void *mg_android_later(const char *name);
/* The API level of the device (ro.build.version.sdk), 0 when it cannot be read. */
int mg_android_api_level(void);

int mg_android_epoll_create1(int flags);
int mg_android_accept4(int fd, struct sockaddr *addr, socklen_t *len, int flags);
/* Makes the attribute's condition wait on the monotonic clock: true when mg_android_cond_timedwait of a condition made
   with it then takes a time of CLOCK_MONOTONIC (pthread_condattr_setclock, or before Android 5.0 bionic's
   pthread_cond_timedwait_monotonic_np), false when it takes one of CLOCK_REALTIME. */
bool mg_android_condattr_monotonic(pthread_condattr_t *a);
int mg_android_cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *abstime, bool monotonic);
int mg_android_getifaddrs(struct ifaddrs **list);
void mg_android_freeifaddrs(struct ifaddrs *list);

/* A file of shared memory of `size` bytes, its descriptor close-on-exec, -1 when none can be made. *ashmem says it is
   ashmem's, whose private views (MAP_PRIVATE) are not copies of it and are made by copying (mg_host_posix.c). */
int mg_android_shared_memory(const char *name, uint64_t size, bool *ashmem);

/* The host's thread pointer: TPIDRURO on 32-bit ARM, TPIDR_EL0 on ARM64, the segment's own address on the x86s. */
char *mg_android_tp(void);
enum { MG_ANDROID_SLOT_TP = 0, MG_ANDROID_SLOT_GUARD, MG_ANDROID_SLOT_SCRATCH, MG_ANDROID_SLOTS };
/* Finds the three words' places, once (later calls say what the first found). False: `why` says why not, and guest code
   that reads its thread pointer cannot run (mg_core.c says so). */
bool mg_android_slots_init(char *why, size_t size);
/* The word of `slot` on this thread, once mg_android_slots_init has said true; NULL before (and, with TPIDRURW's block,
   on a thread that has none yet). Safe in a signal handler. */
uintptr_t *mg_android_slot(int slot);
/* The same, the thread's block made first where the words are one (TPIDRURW's): for the thread about to run guest code. */
uintptr_t *mg_android_slot_make(int slot);
/* Where the patched code finds it, as mg_host.h's mg_guest_tp_where says it: the register (opc2: 3 TPIDRURO, 2 TPIDRURW on
   32-bit ARM; the segment's prefix on the x86s; 0 TPIDR_EL0 on ARM64) and the offset from what it holds. */
bool mg_android_slot_where(int slot, unsigned *opc2, unsigned *offset);
/* Its offset from the thread pointer (the keys' way). */
intptr_t mg_android_slot_offset(int slot);
/* How the words were placed, for the log. */
const char *mg_android_slots_kind(void);

/*
 * Names, where this is a phone: bionic's getaddrinfo asks Android's netd (its socket /dev/socket/dnsproxyd), which knows the
 * phone's networks and their name servers; a bionic program on plain Linux (the tests under qemu) has no netd, nor do
 * Android's files of /etc. Whether netd is there; and the phone's name servers, net.dns1.. (until Android 8, which keeps
 * them to netd), in their order, each once.
 */
bool mg_android_has_netd(void);
int mg_android_dns_servers(char (*out)[48], int max);

#if __ANDROID_API__ < 21
#ifndef EPOLL_CLOEXEC
#define EPOLL_CLOEXEC 02000000
#endif
#define epoll_create1 mg_android_epoll_create1
#define accept4 mg_android_accept4
#endif
#if __ANDROID_API__ < 24
#define getifaddrs mg_android_getifaddrs
#define freeifaddrs mg_android_freeifaddrs
#endif

#endif /* MG_HOST_ANDROID */
#endif
