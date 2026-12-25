#include <assert.h>
#include <pthread.h>
#include <stdarg.h>
#include "../../src/bionic/mg_libc_io.c"
#undef mg_lock_acquire

static int lock_calls;
static int last_errno;
static bool guest;
static mg_gthread test_thread;
static int logged_made_tid, logged_made_scope, logged_closed_tid, logged_closed_scope;

void mg_lock_acquire(mg_lock *lock)
{
    __atomic_add_fetch(&lock_calls, 1, __ATOMIC_RELAXED);
    assert(pthread_mutex_lock(&lock->m) == 0);
}

void mg_lock_release(mg_lock *lock)
{
    assert(pthread_mutex_unlock(&lock->m) == 0);
}

bool mg_mem_lock_mine(void) { return false; }
void mg_log(int level, const char *fmt, ...)
{
    va_list ap;
    (void)level;
    if (!strstr(fmt, "not open (EBADF)")) return;
    assert(pthread_mutex_trylock(&g_io_lock.m) == 0);
    assert(pthread_mutex_unlock(&g_io_lock.m) == 0);
    va_start(ap, fmt);
    (void)va_arg(ap, int);
    (void)va_arg(ap, int);
    (void)va_arg(ap, int);
    logged_made_tid = va_arg(ap, int);
    logged_made_scope = va_arg(ap, int);
    logged_closed_tid = va_arg(ap, int);
    logged_closed_scope = va_arg(ap, int);
    va_end(ap);
}
i32 mg_atomic_add(volatile i32 *p, i32 delta) { return __atomic_add_fetch(p, delta, __ATOMIC_RELAXED); }
void *mg_alloc(size_t n) { void *p = calloc(1, n); assert(p); return p; }
void mg_cond_signal(mg_cond *c) { (void)c; assert(0); }
void mg_signalfd_watch(u64 old_mask, u64 new_mask) { (void)old_mask; (void)new_mask; assert(0); }
void mg_file_close(mg_file *f) { (void)f; assert(0); }
void mg_section_close(mg_section *s) { (void)s; assert(0); }
void *mg_guest_tp_get(void) { return guest ? &test_thread : NULL; }
int mg_ld_scope(void) { return guest ? 4 : 0; }
mg_gthread *mg_gthread_self(void) { assert(guest); return &test_thread; }
int mg_bionic_process_pid(int scope) { (void)scope; assert(0); return 0; }
void mg_set_errno(int error) { last_errno = error; }

static void *read_tags(void *unused)
{
    int i;
    (void)unused;
    for (i = 0; i < 10000; i++) {
        u64 tag = g_fdsan_get_owner_tag(4);
        assert(tag == 1 || tag == 2);
    }
    return NULL;
}

int main(void)
{
    pthread_t reader;
    int i, before;
    gobj source = {0}, target = {0}, reserved = {0}, replacement = {0}, closed = {0};
    g_fdsan_exchange_owner_tag(4, 0, 1);
    before = lock_calls;
    assert(g_fdsan_get_owner_tag(4) == 1);
    assert(lock_calls == before + 1);
    assert(pthread_create(&reader, NULL, read_tags, NULL) == 0);
    for (i = 0; i < 10000; i++) {
        g_fdsan_exchange_owner_tag(4, 1, 2);
        g_fdsan_exchange_owner_tag(4, 2, 1);
    }
    assert(pthread_join(reader, NULL) == 0);
    assert(g_fdsan_get_owner_tag(-1) == 0);
    assert(g_fdsan_get_owner_tag(MAX_FDS) == 0);
    g_io_inited = true;
    source.refs = target.refs = 2;
    g_fds[10] = &source;
    g_fds[11] = &target;
    g_fd_tags[10] = 123;
    g_fd_tags[11] = 456;
    assert(g_dup2(10, 11) == 11);
    assert(g_fd_tags[10] == 123);
    assert(g_fd_tags[11] == 0);
    assert(g_dup2(10, 10) == 10);
    assert(g_fd_tags[10] == 123);
    assert(mg_fd_close_held(11, &target) == -1);
    assert(last_errno == GE_BADF && g_fds[11] == &source);
    assert(g_fd_tags[11] == 0);

    source.type = OBJ_FILE;
    reserved.type = OBJ_EXT;
    g_fds[12] = &reserved;
    g_fd_tags[12] = 789;
    mg_fd_fork_child();
    assert(g_fds[10] == &source && g_fds[11] == &source);
    assert(!g_fds[12] && g_fork_fd_unavailable[12]);
    before = lock_calls;
    assert(fd_lookup_error(12) == GE_OPNOTSUPP);
    assert(lock_calls == before + 1);
    assert(fd_lookup_error(-1) == GE_BADF);
    assert(mg_fd_close_held(12, &reserved) == -1 && last_errno == GE_BADF);
    assert(g_fork_fd_unavailable[12] && g_fd_tags[12] == 789);
    assert(mg_fd_close_held(12, NULL) == -1 && last_errno == GE_BADF);
    mg_lock_acquire(&g_io_lock);
    assert(fd_alloc_locked(&replacement, 12) == 13);
    mg_lock_release(&g_io_lock);
    assert(g_close(12) == 0);
    assert(!g_fork_fd_unavailable[12] && g_fd_tags[12] == 0);
    assert(fd_lookup_error(12) == GE_BADF);
    g_fd_tags[12] = 999;
    mg_lock_acquire(&g_io_lock);
    assert(fd_alloc_locked(&reserved, 12) == 12);
    mg_lock_release(&g_io_lock);
    assert(g_fd_tags[12] == 0);

    guest = true;
    test_thread.tid = 42;
    closed.refs = 2;
    g_fds[15] = &closed;
    g_fd_made_tid[15] = 13;
    g_fd_made_scope[15] = 7;
    g_fd_tags[15] = 19;
    assert(g_close(15) == 0);
    assert(g_fd_tags[15] == 0 && g_fd_closed_tid[15] == 42 && g_fd_closed_scope[15] == 4);
    assert(g_close(15) == -1 && last_errno == GE_BADF);
    assert(logged_made_tid == 13 && logged_made_scope == 7);
    assert(logged_closed_tid == 42 && logged_closed_scope == 4);
    return 0;
}
