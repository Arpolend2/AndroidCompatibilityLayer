/*
 * dalvik.system.DexFile's cookie as Android 9's ART makes it (art/runtime/native/dalvik_system_DexFile.cc,
 * ConvertDexFilesToJavaArray): a long[] of 1 + n, [0] the OatFile the DEX files were opened from (null where there is
 * none, as here: Megler serves no .odex or .oat of the app's), [1..n] each DEX file's art::DexFile -- the runtime's own
 * object, whose begin_ is where the file's bytes are in memory. libcore passes the cookie to the runtime's natives only;
 * an app's native code that reads it (AppGuard, Ark ReCode's protection: the DexFile of its APK's base.apk, then [1]'s
 * begin_, then the DEX's own bytes) reads ART's object.
 *
 * Here each art::DexFile is an object in Android 9's layout (art/libdexfile/dex/dex_file.h) whose fields are this DEX
 * file's: begin_ its bytes as the runtime has them (its own view where the file is viewed whole, else a view of the whole
 * file), size_ its size, location_ its location as ART names it, location_checksum_ the CRC-32 of its bytes (its zip
 * entry's, for a DEX of an APK), header_ and the id tables where they are in those bytes. One is made the first time the
 * cookie is read by an app's code -- JNI's GetObjectField or Field.get of mCookie or mInternalCookie -- and kept for good,
 * as ART keeps a DEX file open; until then the cookie's slot holds -(index + 1) of the runtime's DEX file, which only
 * libcore's code passes on to the runtime's natives, unread. A DEX file viewed without its code (docs/JAVA.md, "The code
 * left out of a DEX file's view") would leave a hole in begin_'s bytes, so such a file is viewed whole for it, once.
 *
 * The layout, in words W of the guest's pointer size (4 or 8): [0] the vtable (none: no virtual method of ART's runs
 * here, and none is called on it by the runtime; 0), [W] begin_, [2W] size_, [3W] data_begin_ (begin_: a standard DEX
 * file's data is the file), [4W] data_size_, [5W..8W) location_ (libc++'s std::string: capacity | 1, size, data, its
 * long form), [8W] location_checksum_ (32 bits), [9W] header_, [10W] string_ids_, [11W] type_ids_, [12W] field_ids_,
 * [13W] method_ids_, [14W] proto_ids_, [15W] class_defs_, [16W] method_handles_, [17W] num_method_handles_, [18W]
 * call_site_ids_, [19W] num_call_site_ids_ (from the file's map list, 0 where it has none), [20W] oat_dex_file_ (null:
 * no oat file), [21W] container_ (null: the view is the runtime's own), [22W] is_compact_dex_ (false),
 * is_platform_dex_ (false); 23W bytes in all.
 */
#include "mg_dvm_internal.h"

#include <stdio.h>
#include "zlib.h"

#include "../mg_core.h"
#include "../ld/mg_ld.h"

#define W ((size_t)(MG_GUEST_LP64 ? 8 : 4))
#define ART_DEXFILE_SIZE (23 * W)

static mg_lock g_art_lock = MG_LOCK_INIT;
static mg_dvm_field *volatile g_cookie_fields[2];

static void put_word(u8 *obj, size_t at, u64 v)
{
    if (W == 8) memcpy(obj + at, &v, 8);
    else {
        u32 v32 = (u32)v;
        memcpy(obj + at, &v32, 4);
    }
}

/* The map list's entry of `type` in DEX file bytes `b` of `size`: its offset and count, false where it has none. */
static bool map_item(const u8 *b, size_t size, u16 type, u32 *off, u32 *count)
{
    u32 map = mg_dvm_rd32(b + 0x34), n, i;
    if (!map || (u64)map + 4 > size) return false;
    n = mg_dvm_rd32(b + map);
    if ((u64)map + 4 + (u64)n * 12 > size) return false;
    for (i = 0; i < n; i++) {
        const u8 *e = b + map + 4 + i * 12;
        if ((u16)(e[0] | e[1] << 8) != type) continue;
        *count = mg_dvm_rd32(e + 4);
        *off = mg_dvm_rd32(e + 8);
        return *off && *off < size;
    }
    return false;
}

/* The bytes of `d` whole, as the runtime's object points at them: its view where it is viewed whole, else a view of the file. */
static const u8 *whole_bytes(mg_dvm_dex *d)
{
    mg_file *f;
    void *base = NULL;
    size_t mapped = 0;
    const u8 *b;
    int err = 0;
    if (d->lazy && !mg_dvm_dex_ready(d)) return NULL;
    if (!d->hole_hi) return d->b;
    if (d->art_whole) return d->art_whole;
    f = d->map_path ? mg_file_open(d->map_path, MG_O_READ, &err) : NULL;
    b = f ? (const u8 *)mg_file_read_view(f, d->map_at, d->size, &base, &mapped) : NULL;
    if (f) mg_file_close(f);
    if (!b || mg_dvm_rd32(b + 32) != d->size || mg_dvm_rd32(b + 8) != d->checksum) {
        mg_warn("dvm: %s: the art::DexFile an app asked for could not view the file whole (%s at %llu)", d->name,
                d->map_path ? d->map_path : "-", (unsigned long long)d->map_at);
        if (b) mg_section_unmap(base, mapped);
        return NULL;
    }
    d->art_whole = b;
    mg_info("dvm: %s: viewed whole too (%u KB) for the art::DexFile an app reads, its view without its code being the runtime's",
            d->name, (unsigned)(d->size >> 10));
    return b;
}

/*
 * The location ART gives the DEX file of runtime index `idx` opened from `source` (a DexFile's mFileName; NULL for one
 * from memory): the file's path, and for an APK's classes<N>.dex after the first "<path>!classes<N>.dex" (DexFileLoader::
 * GetMultiDexLocation); from memory "Anonymous-DexFile@<begin>-<end>" (DexFile_createCookieWithDirectBuffer).
 */
static char *location_of(const mg_dvm_dex *d, const char *source, const u8 *b)
{
    const char *bang = strchr(d->name, '!');
    if (!source) return mg_sprintf("Anonymous-DexFile@%p-%p", (const void *)b, (const void *)(b + d->size));
    if (bang && strcmp(bang + 1, "classes.dex")) return mg_sprintf("%s!%s", source, bang + 1);
    return mg_strdup(source);
}

/*
 * An art::DexFile of the `size` bytes at `b`, named `location`, its location checksum `checksum`: what ART 9's OpenCommon
 * makes (above, the fields). Kept for good, as ART keeps a DEX file open. NULL where the bytes are no DEX file's.
 */
static void *dexfile_object(const u8 *b, size_t size, const char *location, size_t len, u32 checksum)
{
    u8 *obj;
    char *text;
    size_t cap;
    u32 mh_off = 0, mh_n = 0, cs_off = 0, cs_n = 0;
    if (!b || size < 0x70 || memcmp(b, "dex\n", 4)) return NULL;
    obj = (u8 *)mg_alloc(ART_DEXFILE_SIZE);
    memset(obj, 0, ART_DEXFILE_SIZE);
    put_word(obj, 1 * W, (u64)(mg_addr)b);
    put_word(obj, 2 * W, size);
    put_word(obj, 3 * W, (u64)(mg_addr)b);
    put_word(obj, 4 * W, size);
    /* location_: libc++'s long form, its data on the heap as std::string allocates it (capacity a multiple of 16). */
    cap = (len + 16) & ~(size_t)15;
    text = (char *)mg_alloc(cap);
    memset(text, 0, cap);
    memcpy(text, location, len);
    put_word(obj, 5 * W, cap | 1);
    put_word(obj, 6 * W, len);
    put_word(obj, 7 * W, (u64)(mg_addr)text);
    memcpy(obj + 8 * W, &checksum, 4);
    put_word(obj, 9 * W, (u64)(mg_addr)b);
    put_word(obj, 10 * W, (u64)(mg_addr)(b + mg_dvm_rd32(b + 0x3c)));
    put_word(obj, 11 * W, (u64)(mg_addr)(b + mg_dvm_rd32(b + 0x44)));
    put_word(obj, 12 * W, (u64)(mg_addr)(b + mg_dvm_rd32(b + 0x54)));
    put_word(obj, 13 * W, (u64)(mg_addr)(b + mg_dvm_rd32(b + 0x5c)));
    put_word(obj, 14 * W, (u64)(mg_addr)(b + mg_dvm_rd32(b + 0x4c)));
    put_word(obj, 15 * W, (u64)(mg_addr)(b + mg_dvm_rd32(b + 0x64)));
    if (map_item(b, size, 0x0008, &mh_off, &mh_n)) {
        put_word(obj, 16 * W, (u64)(mg_addr)(b + mh_off));
        put_word(obj, 17 * W, mh_n);
    }
    if (map_item(b, size, 0x0007, &cs_off, &cs_n)) {
        put_word(obj, 18 * W, (u64)(mg_addr)(b + cs_off));
        put_word(obj, 19 * W, cs_n);
    }
    return obj;
}

/* The art::DexFile of `d`, made once (above); NULL where its bytes cannot be had. Called with g_art_lock held. */
static void *art_dexfile(mg_dvm_dex *d, const char *source)
{
    const u8 *b;
    char *location;
    void *obj;
    if (d->art_dexfile) return d->art_dexfile;
    b = whole_bytes(d);
    if (!b) return NULL;
    location = location_of(d, source, b);
    obj = dexfile_object(b, d->size, location, strlen(location), (u32)crc32(0, b, (uInt)d->size));
    if (obj) {
        mg_info("dvm: %s: its art::DexFile made for an app that reads DexFile.mCookie: at %p, begin_ %p, %u bytes, location %s", d->name,
                obj, (const void *)b, (unsigned)d->size, location);
        mg_info("ACL loader: ART DexFile cookie exposed");
    }
    free(location);
    d->art_dexfile = obj;
    return obj;
}

/*
 * The core's part of libart.so's art::DexFileLoader::OpenCommon (tools/libart-calls.cpp): the art::DexFile of the bytes
 * it was given -- by the runtime's open of a DEX file the app opens (mg_dvm_art_open), or by a hook that called it with
 * bytes of its own, or by an app's code that called it.
 */
static void *art_open_common(const u8 *base, size_t size, const char *location, size_t length, u32 checksum)
{
    return dexfile_object(base, size, location ? location : "", location ? length : 0, checksum);
}

void *mg_dvm_art_private(const char *name)
{
    /* (As guest code calls it: mg_host_entry, on iOS a stub that keeps the guest's r9.) */
    if (!strcmp(name, "art_open_common")) return mg_host_entry((void *)art_open_common);
    return NULL;
}

/*
 * A DEX file the app opens while it runs (an in-memory one, a .dex file by its path) opened as ART 9 opens it: through
 * libart.so's art::DexFileLoader::OpenCommon (its megler_art_open_dex, the runtime's call), so that a hook there sees the
 * bytes, location and checksum, and what it hands back is what the runtime loads -- its begin_ and size_, which may be
 * bytes of the hook's own. Without libart.so, the object made here as OpenCommon would. Never with a lock of the
 * runtime's held: the hook is the app's code. NULL where no DEX file came of it.
 */
void *mg_dvm_art_open(const u8 *base, size_t size, const char *location, u32 checksum)
{
    static void *volatile open_dex;
    static volatile i32 looked;
    /* (Looked up once the runtime's libraries are loaded: a DEX file opened before then is opened here.) */
    if (!looked && mg_ld_runtime_libs_loaded()) {
        open_dex = mg_ld_art_symbol("megler_art_open_dex");
        mg_atomic_xchg(&looked, 1);
    }
    if (open_dex)
        return MG_GFN(void *(*)(const u8 *, size_t, const char *, size_t, u32), open_dex)(base, size, location, strlen(location), checksum);
    return art_open_common(base, size, location, strlen(location), checksum);
}

/* An art::DexFile's begin_ and size_ (Android 9's layout, above). */
const u8 *mg_dvm_art_dexfile_bytes(const void *art, size_t *size)
{
    const u8 *obj = (const u8 *)art;
    mg_addr b = 0;
    size_t n = 0;
    if (!obj) return NULL;
    memcpy(&b, obj + 1 * W, W == 8 ? 8 : 4);
    memcpy(&n, obj + 2 * W, W == 8 ? 8 : 4);
    if (size) *size = n;
    return (const u8 *)b;
}

void mg_dvm_dex_set_art(u32 index, void *art)
{
    mg_dvm_dex *d = mg_dvm_dex_at(index);
    if (d && art) {
        mg_lock_acquire(&g_art_lock);
        if (!d->art_dexfile) d->art_dexfile = art;
        mg_lock_release(&g_art_lock);
    }
}

mg_jobj *mg_dvm_cookie_new(const u32 *dex_index, u32 n)
{
    mg_jobj *cookie = mg_dvm_new_array("[J", (i32)(1 + n));
    u32 i;
    if (!cookie) return NULL;
    ((i64 *)cookie->u.arr.data)[0] = 0;
    for (i = 0; i < n; i++) ((i64 *)cookie->u.arr.data)[1 + i] = -(i64)dex_index[i] - 1;
    return cookie;
}

/* DexFile's two cookie fields, found once the class is there. */
static void cookie_fields(void)
{
    mg_dvm_class *c;
    if (g_cookie_fields[0]) return;
    c = mg_dvm_find_class("dalvik/system/DexFile");
    if (!c) return;
    g_cookie_fields[1] = mg_dvm_find_field(c, "mInternalCookie", false);
    g_cookie_fields[0] = mg_dvm_find_field(c, "mCookie", false);
}

bool mg_dvm_cookie_field(const mg_dvm_field *f)
{
    return f && (f == g_cookie_fields[0] || f == g_cookie_fields[1]);
}

void mg_dvm_cookie_fields_known(void) { cookie_fields(); }

void mg_dvm_cookie_seen(mg_jobj *dexfile, mg_jobj *cookie)
{
    mg_dvm_class *c;
    mg_dvm_field *name;
    const char *source = NULL;
    i64 *slot;
    i32 i;
    bool failed = false;
    if (!cookie || cookie->kind != MG_J_PRIM_ARRAY || cookie->u.arr.etype != 'J' || cookie->u.arr.len < 2) return;
    slot = (i64 *)cookie->u.arr.data;
    for (i = 1; i < (i32)cookie->u.arr.len && slot[i] >= 0; i++) { }
    if (i == (i32)cookie->u.arr.len) return;              /* (every slot an art::DexFile already) */
    c = dexfile ? mg_dvm_class_of(dexfile) : NULL;
    name = c ? mg_dvm_find_field(c, "mFileName", false) : NULL;
    if (name) source = mg_dvm_string_utf8(mg_dvm_slots(dexfile)[name->slot].l);
    mg_dvm_lock();
    mg_lock_acquire(&g_art_lock);
    for (i = 1; i < (i32)cookie->u.arr.len; i++) {
        mg_dvm_dex *d;
        void *obj;
        u64 index;
        if (slot[i] >= 0) continue;
        index = (u64)(-(slot[i] + 1));
        d = index < mg_dvm_dex_count() ? mg_dvm_dex_at((u32)index) : NULL;
        obj = d ? art_dexfile(d, source) : NULL;
        if (!obj) {
            failed = true;
            break;
        }
        slot[i] = (i64)(mg_addr)obj;
    }
    mg_lock_release(&g_art_lock);
    mg_dvm_unlock();
    if (failed) mg_dvm_throw("java/lang/InternalError", "Cannot materialize DexFile cookie");
}

mg_dvm_dex *mg_dvm_cookie_dex(mg_jobj *cookie, i32 slot)
{
    i64 v;
    u32 i, n;
    if (!cookie || cookie->kind != MG_J_PRIM_ARRAY || cookie->u.arr.etype != 'J' || slot < 1 || slot >= (i32)cookie->u.arr.len) return NULL;
    v = ((i64 *)cookie->u.arr.data)[slot];
    if (v < 0) return -(v + 1) < (i64)mg_dvm_dex_count() ? mg_dvm_dex_at((u32)(-(v + 1))) : NULL;
    for (i = 0, n = mg_dvm_dex_count(); v && i < n; i++) {
        mg_dvm_dex *d = mg_dvm_dex_at(i);
        if (d && d->art_dexfile && (i64)(mg_addr)d->art_dexfile == v) return d;
    }
    return NULL;
}
