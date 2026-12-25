/*
 * The host layer on an Android device, beyond mg_host_posix.c (mg_host_android.h says what and why).
 */
#if defined(MG_HOST_ANDROID) && !defined(_WIN32) && !defined(MG_CORE_ELF)

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "mg_host_android.h"

#include <dlfcn.h>
#include <sched.h>
#include <errno.h>
#include <fcntl.h>
#include <net/if.h>
#include <netinet/in.h>
#include <netpacket/packet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <sys/system_properties.h>
#include <unistd.h>

/* ------------------------------------------------------- later Androids */

typedef struct later_entry {
    const char *name;
    void *fn;
    struct later_entry *next;
} later_entry;
static later_entry *volatile g_later;
static pthread_mutex_t g_later_lock = PTHREAD_MUTEX_INITIALIZER;

void *mg_android_later(const char *name)
{
    later_entry *e;
    void *fn;
    for (e = g_later; e; e = e->next)
        if (e->name == name || !strcmp(e->name, name)) return e->fn;
    /* RTLD_DEFAULT: every library the process has, the device's libc first. */
    fn = dlsym(RTLD_DEFAULT, name);
    pthread_mutex_lock(&g_later_lock);
    e = (later_entry *)calloc(1, sizeof(*e));
    if (e) {
        e->name = name;
        e->fn = fn;
        e->next = g_later;
        __atomic_store_n(&g_later, e, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&g_later_lock);
    return fn;
}

int mg_android_api_level(void)
{
    static int level = -1;
    if (level < 0) {
        char v[PROP_VALUE_MAX] = "";
        level = __system_property_get("ro.build.version.sdk", v) > 0 ? atoi(v) : 0;
    }
    return level;
}

/* ------------------------------------------------- what Android 4.4 lacks */

int mg_android_epoll_create1(int flags)
{
    int fd;
#ifdef __NR_epoll_create1
    fd = (int)syscall(__NR_epoll_create1, flags);
    if (fd >= 0 || errno != ENOSYS) return fd;
#endif
    fd = epoll_create(1);
    if (fd >= 0 && (flags & O_CLOEXEC)) fcntl(fd, F_SETFD, FD_CLOEXEC);
    return fd;
}

int mg_android_accept4(int fd, struct sockaddr *addr, socklen_t *len, int flags)
{
    typedef int (*fn_accept4)(int, struct sockaddr *, socklen_t *, int);
    fn_accept4 real = (fn_accept4)mg_android_later("accept4");
    int s;
    if (real) return real(fd, addr, len, flags);
    s = accept(fd, addr, len);
    if (s < 0) return s;
    if (flags & SOCK_CLOEXEC) fcntl(s, F_SETFD, FD_CLOEXEC);
    if (flags & SOCK_NONBLOCK) fcntl(s, F_SETFL, fcntl(s, F_GETFL) | O_NONBLOCK);
    return s;
}

typedef int (*fn_timedwait)(pthread_cond_t *, pthread_mutex_t *, const struct timespec *);

/* Before Android 5.0 a condition waited on the realtime clock alone, and bionic had a wait of its own on the monotonic
   one, pthread_cond_timedwait_monotonic_np, until Android 8.0 took it away (it is not in a later one's libc). */
static fn_timedwait monotonic_np(void)
{
    static fn_timedwait np;
    static int looked;
    if (!looked) {
        np = (fn_timedwait)mg_android_later("pthread_cond_timedwait_monotonic_np");
        if (!np) np = (fn_timedwait)mg_android_later("pthread_cond_timedwait_monotonic");
        looked = 1;
    }
    return np;
}

bool mg_android_condattr_monotonic(pthread_condattr_t *a)
{
    typedef int (*fn_setclock)(pthread_condattr_t *, clockid_t);
    fn_setclock setclock = (fn_setclock)mg_android_later("pthread_condattr_setclock");
    if (setclock && setclock(a, CLOCK_MONOTONIC) == 0) return true;
    return monotonic_np() != NULL;
}

int mg_android_cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *abstime, bool monotonic)
{
    /* (A condition made by mg_android_condattr_monotonic with pthread_condattr_setclock takes its monotonic time in
       pthread_cond_timedwait itself; one made where that is missing, in the _np wait.) */
    if (monotonic && !mg_android_later("pthread_condattr_setclock") && monotonic_np()) return monotonic_np()(c, m, abstime);
    return pthread_cond_timedwait(c, m, abstime);
}

/*
 * getifaddrs, which bionic has from Android 7.0: before it, the interfaces with an IPv4 address from SIOCGIFCONF, each
 * one's flags, netmask and hardware address from its ioctls, and the IPv6 addresses from /proc/net/if_inet6. The list is
 * made of nodes this frees, each with its addresses in the same block.
 */
typedef struct own_ifaddr {
    struct ifaddrs ifa;
    char name[IF_NAMESIZE];
    struct sockaddr_storage addr, mask;
} own_ifaddr;

static own_ifaddr *own_node(struct ifaddrs ***tail, const char *name, unsigned flags)
{
    own_ifaddr *n = (own_ifaddr *)calloc(1, sizeof(*n));
    if (!n) return NULL;
    snprintf(n->name, sizeof(n->name), "%s", name);
    n->ifa.ifa_name = n->name;
    n->ifa.ifa_flags = flags;
    **tail = &n->ifa;
    *tail = &n->ifa.ifa_next;
    return n;
}

static unsigned own_flags(int probe, const char *name)
{
    struct ifreq rq;
    memset(&rq, 0, sizeof(rq));
    snprintf(rq.ifr_name, sizeof(rq.ifr_name), "%s", name);
    return ioctl(probe, SIOCGIFFLAGS, &rq) == 0 ? (unsigned)(unsigned short)rq.ifr_flags : 0;
}

static int own_getifaddrs(struct ifaddrs **list)
{
    struct ifaddrs *head = NULL, **tail = &head;
    char names[32][IF_NAMESIZE];
    int nnames = 0, probe, i;
    struct ifconf conf;
    char buf[32 * sizeof(struct ifreq)];
    FILE *f;
    *list = NULL;
    probe = socket(AF_INET, SOCK_DGRAM, 0);
    if (probe < 0) return -1;
    conf.ifc_len = sizeof(buf);
    conf.ifc_buf = buf;
    if (ioctl(probe, SIOCGIFCONF, &conf) == 0) {
        struct ifreq *rq;
        for (rq = (struct ifreq *)buf; (char *)(rq + 1) <= buf + conf.ifc_len; rq++) {
            own_ifaddr *n;
            struct ifreq q;
            if (rq->ifr_addr.sa_family != AF_INET) continue;
            n = own_node(&tail, rq->ifr_name, own_flags(probe, rq->ifr_name));
            if (!n) break;
            memcpy(&n->addr, &rq->ifr_addr, sizeof(struct sockaddr_in));
            n->ifa.ifa_addr = (struct sockaddr *)&n->addr;
            memset(&q, 0, sizeof(q));
            snprintf(q.ifr_name, sizeof(q.ifr_name), "%s", rq->ifr_name);
            if (ioctl(probe, SIOCGIFNETMASK, &q) == 0) {
                memcpy(&n->mask, &q.ifr_netmask, sizeof(struct sockaddr_in));
                n->mask.ss_family = AF_INET;
                n->ifa.ifa_netmask = (struct sockaddr *)&n->mask;
            }
            for (i = 0; i < nnames && strcmp(names[i], rq->ifr_name); i++) {}
            if (i == nnames && nnames < (int)(sizeof(names) / sizeof(names[0]))) snprintf(names[nnames++], IF_NAMESIZE, "%s", rq->ifr_name);
        }
    }
    /* /proc/net/if_inet6: the address as 32 hex digits, the index, the prefix, the scope, the flags, the name. */
    f = fopen("/proc/net/if_inet6", "re");
    if (f) {
        char line[256], hex[33], name[IF_NAMESIZE + 1];
        unsigned index, prefix, scope, fl;
        while (fgets(line, sizeof(line), f)) {
            own_ifaddr *n;
            struct sockaddr_in6 *a, *m;
            unsigned bits;
            if (sscanf(line, "%32s %x %x %x %x %16s", hex, &index, &prefix, &scope, &fl, name) != 6) continue;
            n = own_node(&tail, name, own_flags(probe, name));
            if (!n) break;
            a = (struct sockaddr_in6 *)&n->addr;
            a->sin6_family = AF_INET6;
            for (i = 0; i < 16; i++) {
                unsigned b;
                sscanf(hex + 2 * i, "%2x", &b);
                a->sin6_addr.s6_addr[i] = (unsigned char)b;
            }
            if (IN6_IS_ADDR_LINKLOCAL(&a->sin6_addr)) a->sin6_scope_id = index;
            m = (struct sockaddr_in6 *)&n->mask;
            m->sin6_family = AF_INET6;
            for (bits = 0; bits < prefix && bits < 128; bits++) m->sin6_addr.s6_addr[bits / 8] |= (unsigned char)(0x80u >> (bits % 8));
            n->ifa.ifa_addr = (struct sockaddr *)a;
            n->ifa.ifa_netmask = (struct sockaddr *)m;
            for (i = 0; i < nnames && strcmp(names[i], name); i++) {}
            if (i == nnames && nnames < (int)(sizeof(names) / sizeof(names[0]))) snprintf(names[nnames++], IF_NAMESIZE, "%s", name);
        }
        fclose(f);
    }
    /* Each interface's hardware address, as getifaddrs gives it: an AF_PACKET address of its own. */
    for (i = 0; i < nnames; i++) {
        struct ifreq q;
        own_ifaddr *n;
        struct sockaddr_ll *ll;
        memset(&q, 0, sizeof(q));
        snprintf(q.ifr_name, sizeof(q.ifr_name), "%s", names[i]);
        if (ioctl(probe, SIOCGIFHWADDR, &q) != 0) continue;
        n = own_node(&tail, names[i], own_flags(probe, names[i]));
        if (!n) break;
        ll = (struct sockaddr_ll *)&n->addr;
        ll->sll_family = AF_PACKET;
        ll->sll_ifindex = (int)if_nametoindex(names[i]);
        ll->sll_hatype = q.ifr_hwaddr.sa_family;
        ll->sll_halen = 6;
        memcpy(ll->sll_addr, q.ifr_hwaddr.sa_data, 6);
        n->ifa.ifa_addr = (struct sockaddr *)ll;
    }
    close(probe);
    *list = head;
    return 0;
}

static void own_freeifaddrs(struct ifaddrs *list)
{
    while (list) {
        struct ifaddrs *next = list->ifa_next;
        free(list); /* (the node's own block: ifa is its first member) */
        list = next;
    }
}

typedef int (*fn_getifaddrs)(struct ifaddrs **);
typedef void (*fn_freeifaddrs)(struct ifaddrs *);

int mg_android_getifaddrs(struct ifaddrs **list)
{
    fn_getifaddrs real = (fn_getifaddrs)mg_android_later("getifaddrs");
    return real && mg_android_later("freeifaddrs") ? real(list) : own_getifaddrs(list);
}

void mg_android_freeifaddrs(struct ifaddrs *list)
{
    fn_freeifaddrs real = (fn_freeifaddrs)mg_android_later("freeifaddrs");
    if (real && mg_android_later("getifaddrs")) real(list);
    else own_freeifaddrs(list);
}

/* ------------------------------------------------------- shared memory */

#define MG_ASHMEM_NAME_LEN 256
#define MG_ASHMEM_SET_NAME _IOW(0x77, 1, char[MG_ASHMEM_NAME_LEN])
#define MG_ASHMEM_SET_SIZE _IOW(0x77, 3, size_t)

int mg_android_shared_memory(const char *name, uint64_t size, bool *ashmem)
{
    int fd = -1;
    *ashmem = false;
#ifdef __NR_memfd_create
    fd = (int)syscall(__NR_memfd_create, name, 1u /* MFD_CLOEXEC */);
    if (fd >= 0) {
        if (ftruncate(fd, (off_t)size) == 0) return fd;
        close(fd);
        return -1;
    }
#endif
    if (size > (uint64_t)SIZE_MAX) return -1;
    {
        /* Android 8.0's own: ashmem behind libandroid (a later Android refuses /dev/ashmem to an app that targets it). */
        typedef int (*fn_create)(const char *, size_t);
        fn_create create = (fn_create)mg_android_later("ASharedMemory_create");
        if (create) {
            fd = create(name, (size_t)size);
            if (fd >= 0) {
                fcntl(fd, F_SETFD, FD_CLOEXEC);
                *ashmem = true;
                return fd;
            }
        }
    }
    fd = open("/dev/ashmem", O_RDWR | O_CLOEXEC);
    if (fd < 0) return -1;
    {
        char n[MG_ASHMEM_NAME_LEN];
        snprintf(n, sizeof(n), "%s", name);
        ioctl(fd, MG_ASHMEM_SET_NAME, n);
    }
    if (ioctl(fd, MG_ASHMEM_SET_SIZE, (size_t)size) < 0) {
        close(fd);
        return -1;
    }
    *ashmem = true;
    return fd;
}

/* ------------------------------------------- the words of the patched code */

char *mg_android_tp(void)
{
#if defined(__x86_64__)
    char *tp;
    __asm__ volatile("movq %%fs:0, %0" : "=r"(tp));
    return tp;
#elif defined(__i386__)
    char *tp;
    __asm__ volatile("movl %%gs:0, %0" : "=r"(tp));
    return tp;
#else
    return (char *)__builtin_thread_pointer();
#endif
}

static pthread_key_t g_keys[MG_ANDROID_SLOTS];
static intptr_t g_offsets[MG_ANDROID_SLOTS];
static volatile int g_slots_state; /* 0 not looked for, 1 found, -1 not found */
/* Where the words are: SLOTS_KEYS, pthread keys' values at g_offsets from the thread pointer; SLOTS_RW (32-bit ARM),
   a block of the thread's own that TPIDRURW points at. */
enum { SLOTS_KEYS = 1, SLOTS_RW = 2 };
static int g_slots_mode;
static char g_slots_why[160];
static pthread_mutex_t g_slots_lock = PTHREAD_MUTEX_INITIALIZER;

/* How far from the thread pointer a key's value is looked for, each way. bionic before Android 10 keeps the values in the
   thread's own pthread_internal_t, next to the slots the thread pointer points at (Android 4.4: in those very slots);
   Android 10 and later in its bionic_tls, which is in the thread's static TLS a few pages from them. */
#define SLOT_REACH (64 * 1024)

/* Copies `size` bytes that may not all be mapped, through a pipe: write(2) says EFAULT where a page is not there instead
   of the read faulting. */
static bool read_safely(int fds[2], const char *from, char *to, size_t size)
{
    return write(fds[1], from, size) == (ssize_t)size && read(fds[0], to, size) == (ssize_t)size;
}

/* Where in [tp - SLOT_REACH, tp + SLOT_REACH) the word `value` is, at a word's alignment: up to `max` offsets, how many.
   (The thread's stack may be in that range too -- before Android 10 a thread's block is at the top of its stack's
   mapping -- and the value may be in a frame there: the caller tells the key's place from such copies by changing it.) */
static int find_words(char *tp, uintptr_t value, int fds[2], intptr_t *out, int max)
{
    enum { CHUNK = 1024 };
    char buf[CHUNK];
    int n = 0;
    char *p;
    for (p = tp - SLOT_REACH; p < tp + SLOT_REACH && n < max; p += CHUNK) {
        size_t i;
        if (!read_safely(fds, p, buf, CHUNK)) continue;
        for (i = 0; i + sizeof(uintptr_t) <= CHUNK && n < max; i += sizeof(uintptr_t)) {
            uintptr_t w;
            memcpy(&w, buf + i, sizeof(w));
            if (w == value) out[n++] = (intptr_t)(p + i - tp);
        }
    }
    return n;
}

/* Of the offsets, those that hold `value` now; how many are left. */
static int keep_holding(char *tp, intptr_t *offs, int n, uintptr_t value)
{
    int i, kept = 0;
    for (i = 0; i < n; i++) {
        uintptr_t w;
        memcpy(&w, tp + offs[i], sizeof(w));
        if (w == value) offs[kept++] = offs[i];
    }
    return kept;
}

/* What the patched code can reach: ldr's offset of 12 bits on 32-bit ARM, ldr's scaled unsigned one on ARM64, a 32-bit
   displacement from the segment on the x86s. */
static bool reachable(intptr_t off)
{
#if defined(__arm__)
    return off >= 0 && off <= 4095 && !(off & 3);
#elif defined(__aarch64__)
    return off >= 0 && off <= 32760 && !(off & 7);
#else
    return off >= INT32_MIN && off <= INT32_MAX;
#endif
}

typedef struct slots_check {
    uintptr_t values[MG_ANDROID_SLOTS];
    bool ok;
} slots_check;

/* On a thread of its own: each key set there is found where it was found on the first. */
static void *check_thread(void *arg)
{
    slots_check *c = (slots_check *)arg;
    char *tp = mg_android_tp();
    int i;
    c->ok = true;
    for (i = 0; i < MG_ANDROID_SLOTS; i++) {
        uintptr_t w;
        pthread_setspecific(g_keys[i], (void *)c->values[i]);
        memcpy(&w, tp + g_offsets[i], sizeof(w));
        if (w != c->values[i]) c->ok = false;
        pthread_setspecific(g_keys[i], NULL);
    }
    return NULL;
}

#if defined(__arm__)
/*
 * 32-bit ARM's other thread register, TPIDRURW (c13, c0, 2): user code may write it, bionic leaves it alone (its thread
 * pointer is TPIDRURO's), and Linux keeps it with each thread (since 3.14; every Android 10's kernel is later). Where the
 * keys' values are out of the patched code's reach -- Android 10 and later keep them in bionic_tls, before the thread
 * pointer -- the three words are a block of each thread's own that TPIDRURW points at, and the patched code reads it
 * (the island's mrc with opc2 2, as it reads Windows' TEB on a phone).
 */
static uintptr_t *rw_get(void)
{
    uintptr_t *b;
    __asm__ volatile("mrc p15, 0, %0, c13, c0, 2" : "=r"(b));
    return b;
}

static void rw_set(uintptr_t *b) { __asm__ volatile("mcr p15, 0, %0, c13, c0, 2" : : "r"(b)); }

/*
 * This thread's block, made the first time (never freed: four words a thread that ran guest code). A new thread starts
 * with its creator's TPIDRURW -- Linux copies it at clone, as qemu-user does -- so a block says whose it is (its last
 * word, the thread's id): one of another thread's is not this one's, and this one gets its own.
 */
#define RW_OWNER MG_ANDROID_SLOTS
static uintptr_t *rw_block(void)
{
    uintptr_t *b = rw_get();
    uintptr_t me = (uintptr_t)gettid();
    if (!b || b[RW_OWNER] != me) {
        b = (uintptr_t *)calloc(MG_ANDROID_SLOTS + 1, sizeof(uintptr_t));
        if (b) {
            b[RW_OWNER] = me;
            rw_set(b);
        }
    }
    return b;
}

static void *rw_check_thread(void *arg)
{
    /* What a new thread sets is its own: it keeps it, and its creator keeps its own (checked after the join). */
    static uintptr_t mine[MG_ANDROID_SLOTS + 1];
    bool ok;
    (void)arg;
    rw_set(mine);
    sched_yield();
    ok = rw_get() == mine;
    rw_set(NULL);
    return ok ? (void *)1 : NULL;
}

static bool rw_usable(char *why, size_t size)
{
    uintptr_t *before = rw_get(), probe[MG_ANDROID_SLOTS + 1];
    pthread_t t;
    void *ok = NULL;
    if (before) {
        snprintf(why + strlen(why), size - strlen(why), "; TPIDRURW is someone's already (%p)", (void *)before);
        return false;
    }
    rw_set(probe);
    if (rw_get() != probe) {
        rw_set(NULL);
        snprintf(why + strlen(why), size - strlen(why), "; TPIDRURW does not keep what is written");
        return false;
    }
    if (pthread_create(&t, NULL, rw_check_thread, probe) != 0 || pthread_join(t, &ok) != 0 || !ok || rw_get() != probe) {
        rw_set(NULL);
        snprintf(why + strlen(why), size - strlen(why), "; TPIDRURW is not each thread's own");
        return false;
    }
    rw_set(NULL);
    return true;
}
#endif

static bool find_keys(char *why, size_t size);

static bool find_slots(char *why, size_t size)
{
    if (find_keys(why, size)) {
        g_slots_mode = SLOTS_KEYS;
        return true;
    }
#if defined(__arm__)
    if (rw_usable(why, size)) {
        g_slots_mode = SLOTS_RW;
        return true;
    }
#endif
    return false;
}

static bool find_keys(char *why, size_t size)
{
    int fds[2], i;
    char *tp = mg_android_tp();
    if (pipe(fds) != 0) {
        snprintf(why, size, "no pipe to read the thread's block through (errno %d)", errno);
        return false;
    }
    for (i = 0; i < MG_ANDROID_SLOTS; i++) {
        /* Values no word near the thread pointer is likely to hold already, each unlike the others: the one place that
           holds each in turn as the key is set to it is the key's. */
        uintptr_t first = ((uintptr_t)&g_offsets[i] * 2654435761u) ^ (uintptr_t)0x6d65676cu;
        intptr_t offs[16], off;
        int n;
        if (pthread_key_create(&g_keys[i], NULL) != 0) {
            snprintf(why, size, "pthread_key_create failed for word %d", i);
            break;
        }
        pthread_setspecific(g_keys[i], (void *)first);
        n = find_words(tp, first, fds, offs, (int)(sizeof(offs) / sizeof(offs[0])));
        pthread_setspecific(g_keys[i], (void *)~first);
        n = keep_holding(tp, offs, n, ~first);
        pthread_setspecific(g_keys[i], (void *)(first ^ (uintptr_t)0x00ff00ffu));
        n = keep_holding(tp, offs, n, first ^ (uintptr_t)0x00ff00ffu);
        pthread_setspecific(g_keys[i], NULL);
        n = keep_holding(tp, offs, n, 0);
        if (n != 1) {
            snprintf(why, size, "the value of a pthread key is %s near the thread pointer (word %d)", n ? "in more than one place" : "not", i);
            break;
        }
        off = offs[0];
        if (!reachable(off)) {
            snprintf(why, size, "word %d is %+ld bytes from the thread pointer, out of the patched code's reach", i, (long)off);
            break;
        }
        g_offsets[i] = off;
    }
    close(fds[0]);
    close(fds[1]);
    if (i < MG_ANDROID_SLOTS) return false;
    {
        slots_check c;
        pthread_t t;
        for (i = 0; i < MG_ANDROID_SLOTS; i++) c.values[i] = (uintptr_t)0x5a5a0000u + (uintptr_t)i * 0x101u;
        c.ok = false;
        if (pthread_create(&t, NULL, check_thread, &c) != 0 || pthread_join(t, NULL) != 0) {
            snprintf(why, size, "no thread to check the words' places on");
            return false;
        }
        if (!c.ok) {
            snprintf(why, size, "a second thread keeps the keys' values elsewhere (%+ld, %+ld, %+ld on the first)", (long)g_offsets[0],
                     (long)g_offsets[1], (long)g_offsets[2]);
            return false;
        }
    }
    return true;
}

bool mg_android_slots_init(char *why, size_t size)
{
    if (!g_slots_state) {
        pthread_mutex_lock(&g_slots_lock);
        if (!g_slots_state) {
            bool ok = find_slots(g_slots_why, sizeof(g_slots_why));
            __atomic_store_n(&g_slots_state, ok ? 1 : -1, __ATOMIC_RELEASE);
        }
        pthread_mutex_unlock(&g_slots_lock);
    }
    if (why && size) snprintf(why, size, "%s", g_slots_state > 0 ? "" : g_slots_why);
    return g_slots_state > 0;
}

uintptr_t *mg_android_slot(int slot)
{
    if (g_slots_state <= 0 || slot < 0 || slot >= MG_ANDROID_SLOTS) return NULL;
#if defined(__arm__)
    if (g_slots_mode == SLOTS_RW) {
        /* (A block this thread was born with is its creator's: none of its own yet. gettid is bionic's cached one.) */
        uintptr_t *b = rw_get();
        return b && b[RW_OWNER] == (uintptr_t)gettid() ? b + slot : NULL;
    }
#endif
    return (uintptr_t *)(mg_android_tp() + g_offsets[slot]);
}

uintptr_t *mg_android_slot_make(int slot)
{
#if defined(__arm__)
    if (g_slots_state > 0 && g_slots_mode == SLOTS_RW && slot >= 0 && slot < MG_ANDROID_SLOTS) {
        uintptr_t *b = rw_block();
        return b ? b + slot : NULL;
    }
#endif
    return mg_android_slot(slot);
}

bool mg_android_slot_where(int slot, unsigned *opc2, unsigned *offset)
{
    if (!mg_android_slots_init(NULL, 0) || slot < 0 || slot >= MG_ANDROID_SLOTS) return false;
#if defined(__arm__)
    if (g_slots_mode == SLOTS_RW) {
        *opc2 = 2;
        *offset = (unsigned)(slot * sizeof(uintptr_t));
        return true;
    }
    *opc2 = 3;
#elif defined(__x86_64__)
    *opc2 = 0x64;
#elif defined(__i386__)
    *opc2 = 0x65;
#else
    *opc2 = 0;
#endif
    *offset = (unsigned)g_offsets[slot];
    return true;
}

intptr_t mg_android_slot_offset(int slot) { return slot >= 0 && slot < MG_ANDROID_SLOTS ? g_offsets[slot] : 0; }

bool mg_android_has_netd(void)
{
    static volatile int known = -1;
    if (known < 0) known = access("/dev/socket/dnsproxyd", F_OK) == 0 ? 1 : 0;
    return known == 1;
}

int mg_android_dns_servers(char (*out)[48], int max)
{
    int n = 0, i, k;
    for (k = 1; k <= 4 && n < max; k++) {
        char name[16], v[PROP_VALUE_MAX];
        bool seen = false;
        snprintf(name, sizeof(name), "net.dns%d", k);
        if (__system_property_get(name, v) <= 0 || !v[0]) continue;
        for (i = 0; i < n && !seen; i++) seen = !strcmp(out[i], v);
        if (seen) continue;
        strncpy(out[n], v, sizeof(out[0]) - 1);
        out[n][sizeof(out[0]) - 1] = 0;
        n++;
    }
    return n;
}

const char *mg_android_slots_kind(void)
{
    return g_slots_state <= 0 ? "none" : g_slots_mode == SLOTS_RW ? "a block of each thread's at TPIDRURW" : "pthread keys' values by the thread pointer";
}

#endif /* MG_HOST_ANDROID */
