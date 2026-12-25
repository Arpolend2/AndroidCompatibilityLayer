#include "../../src/drivers/mg_java.c"
#include <assert.h>

void mg_lock_acquire(mg_lock *lock) { pthread_mutex_lock(&lock->m); }
void mg_lock_release(mg_lock *lock) { pthread_mutex_unlock(&lock->m); }
i32 mg_atomic_xchg(volatile i32 *value, i32 replacement) { return __atomic_exchange_n(value, replacement, __ATOMIC_SEQ_CST); }

static const char *zip_data;
static mg_zip_entry zip_entry;
static char fd_bytes[64];
static size_t fd_size;
const mg_zip_entry *mg_zip_find(const mg_zip *zip, const char *name)
{
    (void)zip; (void)name;
    zip_entry.usize = strlen(zip_data);
    return &zip_entry;
}
u8 *mg_zip_read(const mg_zip *zip, const mg_zip_entry *entry, size_t limit, size_t *size)
{
    (void)zip; (void)entry;
    *size = strlen(zip_data);
    assert(*size <= limit);
    return (u8 *)strdup(zip_data);
}
bool mg_zip_stored_at(const mg_zip *zip, const mg_zip_entry *entry, u64 *offset)
{ (void)zip; (void)entry; (void)offset; return false; }
int mg_fd_open_host(const char *path, int flags) { (void)path; (void)flags; return -1; }
int mg_fd_shm_create(const char *name, u64 size)
{ assert(!strcmp(name, "acl-theme-icon") && size <= sizeof(fd_bytes)); fd_size = 0; return 7; }
i32 mg_fd_write(int fd, const void *buf, u32 n)
{ assert(fd == 7 && n <= sizeof(fd_bytes)); memcpy(fd_bytes, buf, n); fd_size = n; return (i32)n; }
i64 mg_fd_seek(int fd, i64 offset, int whence)
{ assert(fd == 7 && offset == 0 && whence == 0); return 0; }
int mg_fd_close(int fd) { assert(fd == 7); return 0; }
void mg_log(int level, const char *fmt, ...) { (void)level; (void)fmt; }

mg_jobj *mg_dvm_new_array(const char *name, i32 length)
{
    assert((!strcmp(name, "[B") || !strcmp(name, "[I")) && length > 0);
    mg_jobj *array = calloc(1, sizeof(*array));
    assert(array);
    array->u.arr.data = malloc((size_t)length * (!strcmp(name, "[I") ? sizeof(i32) : 1));
    assert(array->u.arr.data);
    array->u.arr.len = (u32)length;
    return array;
}

const char *mg_dvm_string_utf8(mg_jobj *string) { return (const char *)string; }

static bool MEGLER_CB source(void *user, const char *icon_name, megler_gfx_write write, void *sink)
{
    assert(user == (void *)1);
    if (!strcmp(icon_name, "icon-m-search")) return write(sink, "ab", 2) && write(sink, "cd", 2);
    if (!strcmp(icon_name, "icon-m-search@48x64")) return write(sink, "scaled-png", 10);
    if (!strcmp(icon_name, "icon-m-add")) return write(sink, "x", 4 * 1024 * 1024 + 1);
    if (!strcmp(icon_name, "icon-m-close")) { write(sink, "a", 1); return false; }
    if (!strcmp(icon_name, "icon-m-share")) return write(sink, NULL, 1);
    return false;
}

static mg_jobj *read_icon(const char *icon_name)
{
    mg_jvalue arg = { .l = (mg_jobj *)icon_name };
    mg_jcall call = { 0 };
    call.args = &arg;
    SystemThemeIcons_read(&call);
    return call.ret.l;
}

static mg_jobj *read_material_colors(void)
{
    mg_jcall call = { 0 };
    Native_materialYouColors(&call);
    return call.ret.l;
}

static void check_material_colors(void)
{
    uint32_t light[MEGLER_MATERIAL_COLOR_COUNT], dark[MEGLER_MATERIAL_COLOR_COUNT];
    assert(!read_material_colors());
    for (int i = 0; i < MEGLER_MATERIAL_COLOR_COUNT; ++i) {
        light[i] = 0xff110000u + (uint32_t)i;
        dark[i] = 0xff220000u + (uint32_t)i;
    }
    megler_set_material_you_colors(light, dark);
    light[0] = 0;
    mg_jobj *snapshot = read_material_colors();
    assert(snapshot && snapshot->u.arr.len == 2 * MEGLER_MATERIAL_COLOR_COUNT);
    uint32_t *colors = snapshot->u.arr.data;
    for (int i = 0; i < MEGLER_MATERIAL_COLOR_COUNT; ++i) {
        assert(colors[i] == 0xff110000u + (uint32_t)i);
        assert(colors[MEGLER_MATERIAL_COLOR_COUNT + i] == dark[i]);
    }
    colors[0] = 1;
    free(colors);
    free(snapshot);
    snapshot = read_material_colors();
    assert(snapshot && ((uint32_t *)snapshot->u.arr.data)[0] == 0xff110000u);
    free(snapshot->u.arr.data);
    free(snapshot);
    megler_set_material_you_colors(NULL, NULL);
    assert(!read_material_colors());
}

static void check_platform_reference(void)
{
    mg_zip_entry entry = { 0 };
    theme_icon_bytes out = { NULL, 0, false };
    zip_data = "ACL-THEME-ICON-1:icon-m-search:48:64\n";
    entry.usize = strlen(zip_data);
    assert(theme_icon_reference(1, &entry, "res/drawable-xhdpi/icon.png", &out) == 1);
    assert(out.size == 10 && !memcmp(out.data, "scaled-png", 10));
    free(out.data);
    J.apk_open[1] = true;
    mg_jobj *file = apk_file(1, "res/drawable-xhdpi/icon.png");
    assert(file && file->u.arr.len == 10 && !memcmp(file->u.arr.data, "scaled-png", 10));
    free(file->u.arr.data);
    free(file);
    assert(apk_length(1, "res/drawable-xhdpi/icon.png") == 10);
    assert(apk_fd(1, "res/drawable-xhdpi/icon.png") == ((i64)7 << 40));
    assert(fd_size == 10 && !memcmp(fd_bytes, "scaled-png", 10));
    memset(&out, 0, sizeof(out));
    assert(theme_icon_reference(0, &entry, "res/drawable-xhdpi/icon.png", &out) == 0);
    zip_data = "ACL-THEME-ICON-1:icon-m-search:0:64\n";
    entry.usize = strlen(zip_data);
    assert(theme_icon_reference(1, &entry, "res/drawable-xhdpi/icon.png", &out) == -1);
    zip_data = "ACL-THEME-ICON-1:icon-m-missing:48:64\n";
    entry.usize = strlen(zip_data);
    assert(theme_icon_reference(1, &entry, "res/drawable-xhdpi/icon.png", &out) == -1);
    zip_data = "ordinary png bytes";
    entry.usize = strlen(zip_data);
    assert(theme_icon_reference(1, &entry, "res/drawable-xhdpi/icon.png", &out) == 0);
}

int main(void)
{
    check_material_colors();
    assert(read_icon("icon-m-search") == NULL);
    megler_set_theme_icon_source((void *)1, source);
    check_platform_reference();
    mg_jobj *bytes = read_icon("icon-m-search");
    assert(bytes && bytes->u.arr.len == 4 && !memcmp(bytes->u.arr.data, "abcd", 4));
    free(bytes->u.arr.data);
    free(bytes);
    assert(read_icon("icon-m-add") == NULL);
    assert(read_icon("icon-m-close") == NULL);
    assert(read_icon("icon-m-share") == NULL);
    megler_set_theme_icon_source(NULL, NULL);
    assert(read_icon("icon-m-search") == NULL);
    puts("theme_icon_native_test passed");
    return 0;
}
