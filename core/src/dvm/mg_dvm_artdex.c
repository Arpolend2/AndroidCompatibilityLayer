/*
 * Android 9 DexFile cookies contain an oat pointer followed by art::DexFile
 * pointers. Until a guest reads a cookie, negative slots hold runtime indices.
 */
#include "mg_dvm_internal.h"
#include "../mg_core.h"
#include "zlib.h"

#define WORD_SIZE ((size_t)(MG_GUEST_LP64 ? 8 : 4))
#define ART_DEXFILE_SIZE (23 * WORD_SIZE)

static mg_lock g_art_lock = MG_LOCK_INIT;
static mg_dvm_field *volatile g_cookie_fields[2];

static void put_word(u8 *obj, size_t offset, u64 value)
{
    if (WORD_SIZE == 8) memcpy(obj + offset, &value, 8);
    else {
        u32 value32 = (u32)value;
        memcpy(obj + offset, &value32, 4);
    }
}

static bool map_item(const u8 *bytes, size_t size, u16 type, u32 *offset, u32 *count)
{
    u32 map = mg_dvm_rd32(bytes + 0x34), n, i;
    if (!map || (u64)map + 4 > size) return false;
    n = mg_dvm_rd32(bytes + map);
    if ((u64)map + 4 + (u64)n * 12 > size) return false;
    for (i = 0; i < n; i++) {
        const u8 *entry = bytes + map + 4 + i * 12;
        if ((u16)(entry[0] | entry[1] << 8) != type) continue;
        *count = mg_dvm_rd32(entry + 4);
        *offset = mg_dvm_rd32(entry + 8);
        return *offset && *offset < size;
    }
    return false;
}

static char *dex_location(const mg_dvm_dex *dex, const char *source, const u8 *bytes)
{
    const char *bang = strchr(dex->name, '!');
    if (!source) return mg_sprintf("Anonymous-DexFile@%p-%p", (const void *)bytes, (const void *)(bytes + dex->size));
    if (bang && strcmp(bang + 1, "classes.dex")) return mg_sprintf("%s!%s", source, bang + 1);
    return mg_strdup(source);
}

/* The object uses ART 9's guest-word layout and libc++ long-string representation. */
static void *art_dexfile(mg_dvm_dex *dex, const char *source)
{
    const u8 *bytes;
    u8 *obj;
    char *location, *text;
    size_t len, cap;
    u32 off = 0, count = 0, crc;
    if (dex->art_dexfile) return dex->art_dexfile;
    if (dex->lazy && !mg_dvm_dex_ready(dex)) return NULL;
    bytes = dex->b;
    if (!bytes) return NULL;
    obj = (u8 *)mg_alloc(ART_DEXFILE_SIZE);
    memset(obj, 0, ART_DEXFILE_SIZE);
    put_word(obj, 1 * WORD_SIZE, (u64)(mg_addr)bytes);
    put_word(obj, 2 * WORD_SIZE, dex->size);
    put_word(obj, 3 * WORD_SIZE, (u64)(mg_addr)bytes);
    put_word(obj, 4 * WORD_SIZE, dex->size);
    location = dex_location(dex, source, bytes);
    len = strlen(location);
    cap = (len + 16) & ~(size_t)15;
    text = (char *)mg_alloc(cap);
    memset(text, 0, cap);
    memcpy(text, location, len);
    put_word(obj, 5 * WORD_SIZE, cap | 1);
    put_word(obj, 6 * WORD_SIZE, len);
    put_word(obj, 7 * WORD_SIZE, (u64)(mg_addr)text);
    crc = (u32)crc32(0, bytes, (uInt)dex->size);
    memcpy(obj + 8 * WORD_SIZE, &crc, sizeof(crc));
    put_word(obj, 9 * WORD_SIZE, (u64)(mg_addr)bytes);
    put_word(obj, 10 * WORD_SIZE, (u64)(mg_addr)(bytes + mg_dvm_rd32(bytes + 0x3c)));
    put_word(obj, 11 * WORD_SIZE, (u64)(mg_addr)(bytes + mg_dvm_rd32(bytes + 0x44)));
    put_word(obj, 12 * WORD_SIZE, (u64)(mg_addr)(bytes + mg_dvm_rd32(bytes + 0x54)));
    put_word(obj, 13 * WORD_SIZE, (u64)(mg_addr)(bytes + mg_dvm_rd32(bytes + 0x5c)));
    put_word(obj, 14 * WORD_SIZE, (u64)(mg_addr)(bytes + mg_dvm_rd32(bytes + 0x4c)));
    put_word(obj, 15 * WORD_SIZE, (u64)(mg_addr)(bytes + mg_dvm_rd32(bytes + 0x64)));
    if (map_item(bytes, dex->size, 0x0008, &off, &count)) {
        put_word(obj, 16 * WORD_SIZE, (u64)(mg_addr)(bytes + off));
        put_word(obj, 17 * WORD_SIZE, count);
    }
    if (map_item(bytes, dex->size, 0x0007, &off, &count)) {
        put_word(obj, 18 * WORD_SIZE, (u64)(mg_addr)(bytes + off));
        put_word(obj, 19 * WORD_SIZE, count);
    }
    mg_info("dvm: %s: art::DexFile at %p, begin %p, %u bytes, location %s", dex->name,
            (void *)obj, (const void *)bytes, (unsigned)dex->size, location);
    mg_info("ACL loader: ART DexFile cookie exposed");
    free(location);
    dex->art_dexfile = obj;
    return obj;
}

mg_jobj *mg_dvm_cookie_new(const u32 *indices, u32 n)
{
    mg_jobj *cookie = mg_dvm_new_array("[J", (i32)(1 + n));
    u32 i;
    if (!cookie) return NULL;
    ((i64 *)cookie->u.arr.data)[0] = 0;
    for (i = 0; i < n; i++) ((i64 *)cookie->u.arr.data)[i + 1] = -(i64)indices[i] - 1;
    return cookie;
}

void mg_dvm_cookie_fields_known(void)
{
    mg_dvm_class *c;
    if (g_cookie_fields[0]) return;
    c = mg_dvm_find_class("dalvik/system/DexFile");
    if (!c) return;
    g_cookie_fields[1] = mg_dvm_find_field(c, "mInternalCookie", false);
    g_cookie_fields[0] = mg_dvm_find_field(c, "mCookie", false);
}

bool mg_dvm_cookie_field(const mg_dvm_field *field)
{
    return field && (field == g_cookie_fields[0] || field == g_cookie_fields[1]);
}

void mg_dvm_cookie_seen(mg_jobj *dexfile, mg_jobj *cookie)
{
    mg_dvm_class *c;
    mg_dvm_field *name;
    const char *source = NULL;
    i64 *slots;
    i32 i;
    bool failed = false;
    if (!cookie || cookie->kind != MG_J_PRIM_ARRAY || cookie->u.arr.etype != 'J' || cookie->u.arr.len < 2) return;
    slots = (i64 *)cookie->u.arr.data;
    c = dexfile ? mg_dvm_class_of(dexfile) : NULL;
    name = c ? mg_dvm_find_field(c, "mFileName", false) : NULL;
    if (name) source = mg_dvm_string_utf8(mg_dvm_slots(dexfile)[name->slot].l);
    mg_dvm_lock();
    mg_lock_acquire(&g_art_lock);
    for (i = 1; i < (i32)cookie->u.arr.len; i++) {
        mg_dvm_dex *dex;
        void *obj;
        u64 index;
        if (slots[i] >= 0) continue;
        index = (u64)(-(slots[i] + 1));
        dex = index < mg_dvm_dex_count() ? mg_dvm_dex_at((u32)index) : NULL;
        obj = dex ? art_dexfile(dex, source) : NULL;
        if (!obj) {
            failed = true;
            break;
        }
        slots[i] = (i64)(mg_addr)obj;
    }
    mg_lock_release(&g_art_lock);
    mg_dvm_unlock();
    if (failed) mg_dvm_throw("java/lang/InternalError", "Cannot materialize DexFile cookie");
}

mg_dvm_dex *mg_dvm_cookie_dex(mg_jobj *cookie, i32 slot)
{
    i64 value;
    u32 i, n;
    if (!cookie || cookie->kind != MG_J_PRIM_ARRAY || cookie->u.arr.etype != 'J' || slot < 1 || slot >= (i32)cookie->u.arr.len) return NULL;
    value = ((i64 *)cookie->u.arr.data)[slot];
    if (value < 0) return -(value + 1) < (i64)mg_dvm_dex_count() ? mg_dvm_dex_at((u32)(-(value + 1))) : NULL;
    for (i = 0, n = mg_dvm_dex_count(); value && i < n; i++) {
        mg_dvm_dex *dex = mg_dvm_dex_at(i);
        if (dex && (i64)(mg_addr)dex->art_dexfile == value) return dex;
    }
    return NULL;
}
