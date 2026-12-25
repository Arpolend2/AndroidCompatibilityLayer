#include "../../src/bionic/mg_libc_io.c"
#include <assert.h>
#include <sys/stat.h>
#undef mg_lock_acquire

void *mg_alloc(size_t n) { void *p = calloc(1, n); assert(p); return p; }
void *mg_realloc(void *p, size_t n) { p = realloc(p, n); assert(p); return p; }
char *mg_strdup(const char *s) { char *p = strdup(s); assert(p); return p; }
void mg_lock_acquire(mg_lock *lock) { (void)lock; }
void mg_lock_release(mg_lock *lock) { (void)lock; }
i32 mg_atomic_xchg(volatile i32 *p, i32 value) { i32 old = *p; *p = value; return old; }
void mg_log(int level, const char *format, ...) { (void)level; (void)format; }

bool mg_path_stat(const char *path, mg_stat *out, int *err)
{
    struct stat st;
    (void)err;
    if (stat(path, &st)) return false;
    memset(out, 0, sizeof(*out));
    out->is_dir = S_ISDIR(st.st_mode);
    out->size = (u64)st.st_size;
    return true;
}

int main(void)
{
    const char *guest = "/system/fonts/Roboto-Regular.ttf";
    const mount *m;
    g_dir dir = {0};
    mg_fs_mount_host_file(guest, "/etc/hosts");
    mg_fs_mount("/system", "/tmp/runtime");
    m = mount_longest(guest);
    assert(m && m->host_file && m->read_only && !strcmp(m->host, "/etc/hosts"));
    dir_add_mounted(&dir, "/system/fonts", guest, m->host, false);
    assert(dir.count == 1 && !strcmp(dir.names[0], "Roboto-Regular.ttf") && dir.types[0] == 8);
    free(dir.names[0]);
    free(dir.names);
    free(dir.types);
    puts("system_font_mount_native_test passed");
    return 0;
}
