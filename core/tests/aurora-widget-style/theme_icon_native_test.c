#include "../../src/drivers/mg_java.c"
#include <assert.h>

void mg_lock_acquire(mg_lock *lock) { pthread_mutex_lock(&lock->m); }
void mg_lock_release(mg_lock *lock) { pthread_mutex_unlock(&lock->m); }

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

int main(void)
{
    check_material_colors();
    assert(read_icon("icon-m-search") == NULL);
    megler_set_theme_icon_source((void *)1, source);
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
