/*
 * Reading a DEX file: its header and tables, strings, types, prototypes, line
 * numbers, and how long each instruction is.
 *
 * The file is used where it lies; nothing here copies it. Its header, its
 * checksum and the bounds of every table are checked when it is added, and
 * every index taken from bytecode is checked against its table before use.
 * What is not checked is the bytecode itself: there is no verifier, so a
 * method whose instructions name registers it does not have is not caught.
 * An app's DEX is as trusted as its native code, which is not checked either.
 */
#include "mg_dvm_internal.h"
#include "../mg_core.h"

#include <stdio.h>

#include "mg_dvm_ops.h"

u32 mg_dvm_uleb(const u8 **pp)
{
    const u8 *p = *pp;
    u32 r = 0;
    int shift = 0;
    for (;;) {
        u8 b = *p++;
        r |= (u32)(b & 0x7f) << shift;
        if (!(b & 0x80)) break;
        shift += 7;
        if (shift > 28) break;
    }
    *pp = p;
    return r;
}

i32 mg_dvm_sleb(const u8 **pp)
{
    const u8 *p = *pp;
    u32 r = 0;
    int shift = 0;
    u8 b;
    do {
        b = *p++;
        r |= (u32)(b & 0x7f) << shift;
        shift += 7;
    } while ((b & 0x80) && shift < 35);
    if (shift < 32 && (b & 0x40)) r |= ~(u32)0 << shift;
    *pp = p;
    return (i32)r;
}

/* Adler-32 over more bytes, from what it was over the ones before (1 to start). */
static u32 adler32_more(u32 sum, const u8 *p, size_t n)
{
    u32 a = sum & 0xFFFF, b = sum >> 16;
    while (n) {
        /* 5552 bytes is the most the two sums can take in before they must be reduced. */
        size_t k = n < 5552 ? n : 5552;
        n -= k;
        while (k--) {
            a += *p++;
            b += a;
        }
        a %= 65521u;
        b %= 65521u;
    }
    return b << 16 | a;
}

static u32 adler32(const u8 *p, size_t n) { return adler32_more(1, p, n); }

static bool table_fits(size_t size, u32 off, u32 count, u32 each)
{
    return count == 0 || (off >= 0x70 && (u64)off + (u64)count * each <= (u64)size);
}

/* The header and the tables' bounds; the checksum when `check` says so. NULL, with the reason in the log, when wrong. */
static mg_dvm_dex *dex_header(const u8 *b, size_t size, const char *label, bool check)
{
    mg_dvm_dex *d;
    u32 file_size;
    if (size < 0x70 || memcmp(b, "dex\n", 4) != 0 || b[7] != 0) {
        mg_warn("dvm: %s is not a DEX file", label);
        return NULL;
    }
    if (b[4] != '0' || b[5] != '3' || b[6] < '5' || b[6] > '9') {
        mg_warn("dvm: %s is DEX version %c%c%c, which this runtime does not read", label, b[4], b[5], b[6]);
        return NULL;
    }
    if (((mg_addr)b & 3) != 0) {
        mg_warn("dvm: %s is not aligned to four bytes in memory", label);
        return NULL;
    }
    file_size = mg_dvm_rd32(b + 32);
    if (file_size > size || file_size < 0x70 || mg_dvm_rd32(b + 36) != 0x70 || mg_dvm_rd32(b + 40) != 0x12345678u) {
        mg_warn("dvm: %s: the header does not fit the file (%u bytes given, %u in the header)", label, (unsigned)size, (unsigned)file_size);
        return NULL;
    }
    if (check && adler32(b + 12, file_size - 12) != mg_dvm_rd32(b + 8)) {
        mg_warn("dvm: %s: the checksum is wrong, the file is damaged", label);
        return NULL;
    }
    d = (mg_dvm_dex *)mg_dvm_meta_alloc_kind(sizeof(*d), DVM_META_DEX);
    d->b = b;
    d->size = file_size;
    d->nstr = mg_dvm_rd32(b + 0x38);
    d->str_off = mg_dvm_rd32(b + 0x3c);
    d->ntype = mg_dvm_rd32(b + 0x40);
    d->type_off = mg_dvm_rd32(b + 0x44);
    d->nproto = mg_dvm_rd32(b + 0x48);
    d->proto_off = mg_dvm_rd32(b + 0x4c);
    d->nfield = mg_dvm_rd32(b + 0x50);
    d->field_off = mg_dvm_rd32(b + 0x54);
    d->nmeth = mg_dvm_rd32(b + 0x58);
    d->meth_off = mg_dvm_rd32(b + 0x5c);
    d->ncls = mg_dvm_rd32(b + 0x60);
    d->cls_off = mg_dvm_rd32(b + 0x64);
    if (!table_fits(d->size, d->str_off, d->nstr, 4) || !table_fits(d->size, d->type_off, d->ntype, 4) || !table_fits(d->size, d->proto_off, d->nproto, 12)
        || !table_fits(d->size, d->field_off, d->nfield, 8) || !table_fits(d->size, d->meth_off, d->nmeth, 8) || !table_fits(d->size, d->cls_off, d->ncls, 32)
        || d->ntype > 0x10000 || d->nproto > 0x10000) {
        mg_warn("dvm: %s: a table lies outside the file", label);
        mg_dvm_meta_free_kind(d, sizeof(*d), DVM_META_DEX);
        return NULL;
    }
    d->checksum = mg_dvm_rd32(b + 8);
    mg_strlcpy(d->name, label, sizeof(d->name));
    return d;
}

static volatile i32 g_cache_bytes;
static volatile i32 g_cache_reported;

u64 mg_dvm_dex_cache_bytes(void) { return (u64)(u32)g_cache_bytes; }

/* A table of a cache of `n` slots: a page's address for each DVM_CACHE_PAGE of them, NULL until the page is made. */
static void *volatile *volatile *cache_table(u32 n)
{
    const size_t bytes = sizeof(void *) * ((size_t)(n >> DVM_CACHE_SHIFT) + 1);
    mg_atomic_add(&g_cache_bytes, (i32)((bytes + 15) & ~(size_t)15));
    return (void *volatile *volatile *)mg_dvm_meta_alloc_kind(bytes, DVM_META_DEX);
}

/* What each index resolved to, filled as code first uses it (mg_dvm_internal.h, "in pages"). */
static void dex_caches(mg_dvm_dex *d)
{
    d->tcache = cache_table(d->ntype);
    d->mcache = cache_table(d->nmeth);
    d->fcache = cache_table(d->nfield);
    d->scache = cache_table(d->nstr);
    d->pcache = cache_table(d->nproto);
    if (mg_atomic_cas(&g_cache_reported, 0, 1) == 0) mg_info("dvm: DEX resolution cache uses lazy pages");
}

void mg_dvm_cache_put(void *volatile *volatile *table, u32 idx, const void *v)
{
    void *volatile *page = table[idx >> DVM_CACHE_SHIFT];
    if (!page) {
        /* (Zero, as the runtime's memory is: published whole by the exchange. Two threads may make one at once: the second's goes back.) */
        const size_t bytes = sizeof(void *) * DVM_CACHE_PAGE;
        void *made = mg_dvm_meta_alloc_kind(bytes, DVM_META_DEX);
        page = (void *volatile *)mg_atomic_cas_ptr((void *volatile *)&table[idx >> DVM_CACHE_SHIFT], NULL, made);
        if (page) {
            mg_dvm_meta_free_kind(made, bytes, DVM_META_DEX);
        } else {
            page = (void *volatile *)made;
            mg_atomic_add(&g_cache_bytes, (i32)bytes);
        }
    }
    page[idx & (DVM_CACHE_PAGE - 1)] = (void *)v;
}

mg_dvm_dex *mg_dvm_dex_open(const u8 *b, size_t size, const char *label)
{
    mg_dvm_dex *d = dex_header(b, size, label, true);
    if (d) dex_caches(d);
    return d;
}

/*
 * Every DEX file of an app was viewed whole from the start, its checksum read over all of it, and its caches made: Yandex
 * Maps' sixteen and Google Play services' fifteen in it were 245 MB of a 32-bit process's 2 GB of addresses, read from the
 * flash at every start, whether a class of them was used or not (package 494). A file is now registered by its classes'
 * names (mg_dvm_classes_add_dex copies them), and viewed when the first of its classes is linked.
 */
mg_dvm_dex *mg_dvm_dex_open_lazy(const u8 *b, size_t size, const char *label, const char *map_path, u64 map_at)
{
    mg_dvm_dex *d;
    if (!map_path) return NULL;
    d = dex_header(b, size, label, false);
    if (!d) return NULL;
    d->b = b;
    d->lazy = true;
    d->map_path = mg_strdup(map_path);
    d->map_at = map_at;
    d->map_size = size;
    return d;
}

char *mg_dvm_dex_names(const u8 *b, size_t size, size_t *pool_size)
{
    mg_dvm_dex *d = dex_header(b, size, "a DEX file", false);
    char *buf, *pool = NULL;
    size_t cap, at = 0;
    u32 i;
    *pool_size = 0;
    if (!d) return NULL;
    cap = (size_t)d->ncls * 48 + 16;
    buf = (char *)malloc(cap);
    for (i = 0; buf && i < d->ncls; i++) {
        const char *desc = mg_dvm_dex_type(d, mg_dvm_rd32(b + d->cls_off + 32 * i));
        size_t n = strlen(desc) + 1;
        if (at + n > cap) {
            char *grown = (char *)realloc(buf, (at + n) * 2);
            if (!grown) {
                free(buf);
                buf = NULL;
                break;
            }
            buf = grown;
            cap = (at + n) * 2;
        }
        memcpy(buf + at, desc, n);
        at += n;
    }
    if (buf) {
        *pool_size = at ? at : 1;
        pool = (char *)mg_dvm_meta_alloc_kind(*pool_size, DVM_META_POOL);
        if (at) memcpy(pool, buf, at);
        else pool[0] = 0;
    }
    free(buf);
    mg_dvm_meta_free_kind(d, sizeof(*d), DVM_META_DEX);
    return pool;
}

/* Another of the runtime's DEX files that is the same bytes of the same file: viewed already, when `viewed` says so. */
static mg_dvm_dex *same_file(const char *map_path, u64 map_at, size_t size, const mg_dvm_dex *not_this, bool viewed)
{
    mg_dvm_dex *o;
    u32 i;
    for (i = 0; (o = mg_dvm_dex_at(i)) != NULL; i++)
        if (o != not_this && o->map_path && o->map_at == map_at && o->map_size == size && !strcmp(o->map_path, map_path) && (!viewed || (!o->lazy && o->b)))
            return o;
    return NULL;
}

bool mg_dvm_dex_known(const char *map_path, u64 map_at, size_t size) { return map_path && same_file(map_path, map_at, size, NULL, false) != NULL; }

mg_dvm_dex *mg_dvm_dex_twin(const mg_dvm_dex *d)
{
    mg_dvm_dex *o;
    if (!d->lazy || !d->map_path) return NULL;
    o = same_file(d->map_path, d->map_at, d->map_size, d, false);
    if (!o || o->checksum != d->checksum || o->size != d->size || o->ncls != d->ncls || o->cls_off != d->cls_off || o->own) return NULL;
    return o->names || (!o->lazy && o->b) ? o : NULL;
}

/*
 * The code left out of a DEX file's view (docs/JAVA.md). A file's section of code items is half of it and more -- 65 of
 * Google Play services' 121 MB, which a game's process links a little of -- and was viewed whole with the rest, in a 32-bit
 * process's 2 GB of addresses: T-Bank's DEX files took 376 MB of them, Asphalt 9's with the Play services it hosts 130, and
 * both ended for want of addresses (0.1.0.836). So a file of an APK, or inflated from one, is viewed as two views at one
 * place, the tables before its code and the data after it (mg_file_map_holed), every offset outside the code where a whole
 * view would have it, and the addresses of its code free; each method's code item is copied from the file as its class is
 * linked (mg_dvm_dex_code, in read_method), the copy its code from then on. What reads a method's code reads it through the
 * method (its instructions, tries and handlers: mg_dvm_code_end bounds them), and nothing else in the file is in that
 * section: what the tables point at in the data -- strings, prototypes' parameters, classes' members, interfaces,
 * annotations and static values -- is checked to lie outside it, else the file is viewed whole (a file a protection made
 * up may put anything anywhere). Its checksum is still taken over all of it, the code read through a window.
 *
 * By default on a 32-bit host whose memory limit, if it has one, is 1.5 GB or more -- where the addresses run out before the
 * memory: the HP Elite x3 (2 GB of both), a PC's 32-bit process -- and for a file of 1 MB of code or more. Where the limit is
 * lower (a Lumia's 900 MB), the copies would count against it where the views do not, and the whole view stays. The flag
 * dex-whole-views keeps every file whole; dex-code-out leaves out what the host can of any (the tests).
 */
static volatile i32 g_code_out = -1;   /* -1 as the host is; 0 never; 1 wherever the host can */
static mg_lock g_code_lock = MG_LOCK_NAMED("the DEX code's lock");
static u64 g_code_left_out, g_code_copied;
static u32 g_code_files;
#define CODE_OUT_LEAST ((u32)1 << 20)

void mg_dvm_dex_set_code_out(int on) { g_code_out = on < 0 ? -1 : on ? 1 : 0; }

void mg_dvm_dex_code_out(u64 *left_out, u64 *copied, u32 *files)
{
    mg_lock_acquire(&g_code_lock);
    *left_out = g_code_left_out;
    *copied = g_code_copied;
    if (files) *files = g_code_files;
    mg_lock_release(&g_code_lock);
}

/* Whether a file whose code is `bytes` is viewed without it. (The flags and the limit looked at once, with the first file.) */
static bool code_out_wanted(u32 bytes)
{
    static volatile i32 by_host = -1;
    int on = g_code_out;
    if (on < 0) {
        if (by_host < 0) {
#if !defined(__QNXNTO__)
            const u64 limit = mg_mem_limit();
#endif
            by_host = mg_flag("dex-whole-views") ? 0 : mg_flag("dex-code-out") ? 1
#if defined(__QNXNTO__)
                      /* On QNX a file is read whole as it is viewed (mg_file_read_view), and its code is read for its checksum
                         anyway: its code left out would be read again a window at a time as each class is linked, under the
                         runtime's lock -- the Play Store's first frame at 32 s on the Leap, 24 s with every file whole and
                         its class loading 17 s of the runtime's threads where it was 70 to 100 (2026-12-18). The addresses
                         are there: 1.7 GB for a process. */
                      : 0;
#else
                      : sizeof(void *) == 4 && (!limit || limit >= ((u64)1536 << 20)) ? 2 : 0;
#endif
        }
        on = by_host;
    }
    return on == 1 || (on == 2 && bytes >= CODE_OUT_LEAST);
}

/*
 * The section of code items of the DEX file at `at` of `f`, `size` bytes, as its map list says: [*lo, *hi), the least start
 * of another section above its own its end; and its call sites' table (whose entries point into the data). False where it
 * has none, or the list does not hold together.
 */
static bool code_section(mg_file *f, u64 at, u32 size, u32 *lo, u32 *hi, u32 *sites_off, u32 *sites)
{
    u8 head[0x70], count[4], *list = NULL;
    u32 map_off, n, i, code = 0, end = size, found = 0;
    int err = 0;
    bool ok = false;
    *sites_off = *sites = 0;
    if (mg_file_pread(f, head, sizeof(head), at, &err) != (i64)sizeof(head)) return false;
    map_off = mg_dvm_rd32(head + 0x34);
    if (map_off < 0x70 || (map_off & 3) || (u64)map_off + 4 > size || mg_file_pread(f, count, 4, at + map_off, &err) != 4) return false;
    n = mg_dvm_rd32(count);
    if (!n || n > 64 || (u64)map_off + 4 + (u64)n * 12 > size) return false;
    list = (u8 *)malloc((size_t)n * 12);
    if (!list || mg_file_pread(f, list, (size_t)n * 12, at + map_off + 4, &err) != (i64)n * 12) goto done;
    for (i = 0; i < n; i++) {
        const u8 *e = list + 12 * i;
        if (mg_dvm_rd16(e) == 0x2001) {
            code = mg_dvm_rd32(e + 8);
            found++;
        } else if (mg_dvm_rd16(e) == 0x0007) {
            *sites = mg_dvm_rd32(e + 4);
            *sites_off = mg_dvm_rd32(e + 8);
        }
    }
    if (found != 1 || code < 0x70 || code >= size || ((u64)*sites_off + (u64)*sites * 4 > size)) goto done;
    for (i = 0; i < n; i++) {
        const u32 o = mg_dvm_rd32(list + 12 * i + 8);
        if (o > code && o < end) end = o;
    }
    *lo = code;
    *hi = end;
    ok = true;
done:
    free(list);
    return ok;
}

/*
 * Whether what the file's tables point at in its data lies outside what its view leaves out: the strings, the prototypes'
 * parameters, each class's interfaces, annotations, members and static values, the call sites. `*what` says which did not.
 */
static bool hole_clear(const mg_dvm_dex *d, u32 sites_off, u32 sites, const char **what)
{
    u32 i;
    for (i = 0; i < d->nstr; i++)
        if (mg_dvm_dex_in_hole(d, mg_dvm_rd32(d->b + d->str_off + 4 * (size_t)i))) {
            *what = "a string";
            return false;
        }
    for (i = 0; i < d->nproto; i++)
        if (mg_dvm_dex_in_hole(d, mg_dvm_rd32(d->b + d->proto_off + 12 * (size_t)i + 8))) {
            *what = "a prototype's parameters";
            return false;
        }
    for (i = 0; i < d->ncls; i++) {
        const u8 *c = d->b + d->cls_off + 32 * (size_t)i;
        if (mg_dvm_dex_in_hole(d, mg_dvm_rd32(c + 12)) || mg_dvm_dex_in_hole(d, mg_dvm_rd32(c + 20)) || mg_dvm_dex_in_hole(d, mg_dvm_rd32(c + 24))
            || mg_dvm_dex_in_hole(d, mg_dvm_rd32(c + 28))) {
            *what = "a class's definition";
            return false;
        }
    }
    for (i = 0; i < sites; i++)
        if (mg_dvm_dex_in_hole(d, sites_off + 4 * i) || mg_dvm_dex_in_hole(d, mg_dvm_rd32(d->b + sites_off + 4 * (size_t)i))) {
            *what = "a call site";
            return false;
        }
    return true;
}

/* Whether [off, off + bytes) of `d` is clear of what its view leaves out. */
static bool clear_of_hole(const mg_dvm_dex *d, u32 off, u64 bytes) { return !bytes || (u64)off + bytes <= d->hole_lo || off >= d->hole_hi; }

/* Whether the file's tables themselves lie outside what its view leaves out (a well-made file's are all before its data). */
static bool tables_clear(const mg_dvm_dex *d, u32 sites_off, u32 sites, const char **what)
{
    if (d->hole_lo < 0x70 || !clear_of_hole(d, d->str_off, (u64)d->nstr * 4) || !clear_of_hole(d, d->type_off, (u64)d->ntype * 4)
        || !clear_of_hole(d, d->proto_off, (u64)d->nproto * 12) || !clear_of_hole(d, d->field_off, (u64)d->nfield * 8)
        || !clear_of_hole(d, d->meth_off, (u64)d->nmeth * 8) || !clear_of_hole(d, d->cls_off, (u64)d->ncls * 32)
        || !clear_of_hole(d, sites_off, (u64)sites * 4)) {
        *what = "a table of its";
        return false;
    }
    return true;
}

static void code_windows_drop(const mg_dvm_dex *d);

/* The two views of a file viewed without its code given up, and its file closed: it is viewed whole, or not at all. */
static void unview_holed(mg_dvm_dex *d, void *bases[2], size_t sizes[2])
{
    mg_lock_acquire(&g_code_lock);
    code_windows_drop(d);
    mg_lock_release(&g_code_lock);
    mg_section_unmap(bases[0], sizes[0]);
    mg_section_unmap(bases[1], sizes[1]);
    if (d->code_file) mg_file_close(d->code_file);
    d->code_file = NULL;
    d->hole_lo = d->hole_hi = 0;
}

/*
 * Windows onto the files whose code is left out, through which their code items are copied and their checksums taken: a
 * few of 1 MB, each kept until another is wanted (their addresses are 4 MB at most). With g_code_lock held.
 */
#define CODE_WINDOW ((u32)1 << 20)
typedef struct code_window {
    const mg_dvm_dex *d;
    u32 lo, hi;                        /* the file's bytes [lo, hi) */
    const u8 *p;                       /* its byte lo */
    void *base;
    size_t mapped;
    u32 used;
} code_window;
#if defined(__QNXNTO__)
/* On QNX a window is read, not viewed (mg_file_read_view: a view's pages fault in at 0.4 to 0.9 ms each, and a class's link
   copies its methods' code under the runtime's lock): many small ones, 64 KB a read, as a class's code lies together. */
#define CODE_READ_WINDOW ((u32)64 << 10)
static code_window g_windows[32];
#else
static code_window g_windows[4];
#endif
static u32 g_window_tick;

/* Bytes [off, off + len) of d's file, where a window has them, else in one made now: NULL where the file cannot be viewed. */
static const u8 *code_bytes(mg_dvm_dex *d, u32 off, u32 len)
{
    code_window *w = NULL;
    u32 lo, hi;
    int i;
    if (!d->code_file || len > d->size || off > d->size - len) return NULL;
    for (i = 0; i < (int)MG_COUNT(g_windows); i++) {
        code_window *c = &g_windows[i];
        if (c->p && c->d == d && off >= c->lo && off + len <= c->hi) {
            c->used = ++g_window_tick;
            return c->p + (off - c->lo);
        }
    }
    for (i = 0; i < (int)MG_COUNT(g_windows); i++) {
        code_window *c = &g_windows[i];
        if (!c->p) {
            w = c;
            break;
        }
        if (!w || c->used < w->used) w = c;
    }
    if (w->p) mg_section_unmap(w->base, w->mapped);
    w->p = NULL;
    lo = off & ~(u32)0xFFFF;
#if defined(__QNXNTO__)
    hi = off + len - lo < CODE_READ_WINDOW ? lo + CODE_READ_WINDOW : off + len;
    if (hi > d->size || hi < lo) hi = (u32)d->size;
    w->p = (const u8 *)mg_file_read_view(d->code_file, d->map_at + lo, hi - lo, &w->base, &w->mapped);
#else
    hi = off + len - lo < CODE_WINDOW ? lo + CODE_WINDOW : off + len;
    if (hi > d->size || hi < lo) hi = (u32)d->size;
    w->p = (const u8 *)mg_file_map(d->code_file, d->map_at + lo, hi - lo, &w->base, &w->mapped);
#endif
    if (!w->p) return NULL;
    w->d = d;
    w->lo = lo;
    w->hi = hi;
    w->used = ++g_window_tick;
    return w->p + (off - lo);
}

/* d's windows let go of (its view was given up). With g_code_lock held. */
static void code_windows_drop(const mg_dvm_dex *d)
{
    int i;
    for (i = 0; i < (int)MG_COUNT(g_windows); i++)
        if (g_windows[i].p && g_windows[i].d == d) {
            mg_section_unmap(g_windows[i].base, g_windows[i].mapped);
            g_windows[i].p = NULL;
        }
}

static bool uleb_in(const u8 **pp, const u8 *end, u32 *out)
{
    const u8 *p = *pp;
    u32 r = 0;
    int shift = 0;
    for (;;) {
        u8 b;
        if (p >= end || shift > 28) return false;
        b = *p++;
        r |= (u32)(b & 0x7f) << shift;
        if (!(b & 0x80)) break;
        shift += 7;
    }
    *pp = p;
    *out = r;
    return true;
}

static bool sleb_in(const u8 **pp, const u8 *end, i32 *out)
{
    const u8 *p = *pp;
    u32 r = 0;
    int shift = 0;
    u8 b;
    do {
        if (p >= end || shift > 28) return false;
        b = *p++;
        r |= (u32)(b & 0x7f) << shift;
        shift += 7;
    } while (b & 0x80);
    if (shift < 32 && (b & 0x40)) r |= ~(u32)0 << shift;
    *pp = p;
    *out = (i32)r;
    return true;
}

/*
 * The length of the code item at p, of which `avail` bytes are at hand and `room` are the file's from there: 0 where more of
 * it must be at hand to tell, ~0u where it does not fit the file.
 */
static u32 code_item_length(const u8 *p, u32 avail, u32 room)
{
    const u8 *h, *end = p + avail;
    const u32 more = avail >= room ? ~0u : 0;
    u32 insns, tries, n, list, i, v;
    if (room < 16) return ~0u;
    if (avail < 16) return 0;
    tries = mg_dvm_rd16(p + 6);
    insns = mg_dvm_rd32(p + 12);
    if ((u64)16 + (u64)insns * 2 > room) return ~0u;
    n = 16 + insns * 2;
    if (!tries) return n;
    if (insns & 1) n += 2;
    if ((u64)n + (u64)tries * 8 >= room) return ~0u;
    n += tries * 8;
    if (n >= avail) return more;
    h = p + n;
    if (!uleb_in(&h, end, &list)) return more;
    for (i = 0; i < list; i++) {
        i32 size;
        u32 k, count;
        if (!sleb_in(&h, end, &size)) return more;
        count = size < 0 ? 0u - (u32)size : (u32)size;
        for (k = 0; k < count; k++)
            if (!uleb_in(&h, end, &v) || !uleb_in(&h, end, &v)) return more;
        if (size <= 0 && !uleb_in(&h, end, &v)) return more;
    }
    return (u32)(h - p);
}

/* Room for a copy of `n` bytes among d's, 4-byte aligned. With g_code_lock held. */
static u8 *code_alloc(mg_dvm_dex *d, u32 n)
{
    u8 *p;
    n = (n + 3) & ~3u;
    if (!d->code_at || (size_t)(d->code_end - d->code_at) < n) {
        const size_t block = n > (48u << 10) ? n : (64u << 10);
        d->code_at = (u8 *)mg_dvm_meta_alloc_kind(block, DVM_META_DEX);
        d->code_end = d->code_at + block;
    }
    p = d->code_at;
    d->code_at += n;
    g_code_copied += n;
    return p;
}

const u8 *mg_dvm_dex_code(mg_dvm_dex *d, u32 off, char *why, size_t why_size)
{
    const u8 *p = NULL;
    u8 *copy = NULL;
    u32 room, want, len = 0;
    if (off < 0x70 || off >= d->size || (off & 3)) {
        snprintf(why, why_size, "its code item at %u lies outside the file", (unsigned)off);
        return NULL;
    }
    room = (u32)d->size - off;
    want = room < 4096 ? room : 4096;
    mg_lock_acquire(&g_code_lock);
    for (;;) {
        p = code_bytes(d, off, want);
        if (!p) {
            snprintf(why, why_size, "the file could not be viewed for its code item at %u", (unsigned)off);
            break;
        }
        len = code_item_length(p, want, room);
        if (len == ~0u) {
            snprintf(why, why_size, "its code item at %u does not fit the file", (unsigned)off);
            p = NULL;
            break;
        }
        if (len && len <= want) break;
        want = len > want ? len : want >= room / 2 ? room : want * 2;
    }
    if (p) {
        copy = code_alloc(d, 4 + len);
        copy[0] = (u8)len;
        copy[1] = (u8)(len >> 8);
        copy[2] = (u8)(len >> 16);
        copy[3] = (u8)(len >> 24);
        memcpy(copy + 4, p, len);
        /* (Its line numbers where the file has them outside what is left out; none where a file put them there.) */
        if (mg_dvm_dex_in_hole(d, mg_dvm_rd32(copy + 4 + 8))) memset(copy + 4 + 8, 0, 4);
    }
    mg_lock_release(&g_code_lock);
    return copy ? copy + 4 : NULL;
}

const u8 *mg_dvm_code_end(const mg_dvm_method *m)
{
    const mg_dvm_dex *d = m->cls ? m->cls->dex : NULL;
    const u8 *code = mg_dvm_code_item(m);
    if (d && d->hole_hi && code) return code + mg_dvm_rd32(code - 4);
    return d && d->b ? d->b + d->size : code;
}

/*
 * The file of lazy `d` viewed without its code, where it is to be (code_out_wanted) and can be: its bytes, with
 * d->hole_lo, hole_hi and code_file set and the views' bases in `bases` and `sizes`; NULL where it is viewed whole instead
 * (`f` is then still the caller's to close).
 */
static const u8 *view_without_code(mg_dvm_dex *d, mg_file *f, void *bases[2], size_t sizes[2], u32 *sites_off, u32 *sites)
{
    u32 lo = 0, hi = 0;
    size_t hole_lo, hole_hi;
    const u8 *b;
    if (d->map_size < 0x70 || d->map_size > 0xFFFFFFFFu || !code_section(f, d->map_at, (u32)d->size, &lo, &hi, sites_off, sites)
        || !code_out_wanted(hi - lo))
        return NULL;
    hole_lo = lo;
    hole_hi = hi;
    b = (const u8 *)mg_file_read_view_holed(f, d->map_at, d->size, &hole_lo, &hole_hi, bases, sizes);
    if (!b) return NULL;
    d->hole_lo = (u32)hole_lo;
    d->hole_hi = (u32)hole_hi;
    d->code_file = f;
    return b;
}

/* The checksum of a file viewed without its code: its views' bytes, and what is left out read through the windows. */
static bool hole_checksum(mg_dvm_dex *d, const u8 *b, u32 *sum)
{
    u32 s = adler32_more(1, b + 12, d->hole_lo - 12), at = d->hole_lo;
    bool ok = true;
#if defined(__QNXNTO__)
    /* (Read straight through, a megabyte at a time: on QNX a window's page faults cost 0.4 to 0.9 ms a page, where reading
       the code whole runs at 35 MB/s -- mg_file_read_view says more.) */
    {
        u8 *buf = (u8 *)malloc(CODE_WINDOW);
        int err = 0;
        if (buf) {
            while (at < d->hole_hi && ok) {
                const u32 n = d->hole_hi - at < CODE_WINDOW ? d->hole_hi - at : CODE_WINDOW;
                ok = mg_file_pread(d->code_file, buf, n, d->map_at + at, &err) == (i64)n;
                if (ok) s = adler32_more(s, buf, n);
                at += n;
            }
            free(buf);
            *sum = adler32_more(s, b + d->hole_hi, d->size - d->hole_hi);
            return ok;
        }
    }
#endif
    mg_lock_acquire(&g_code_lock);
    while (at < d->hole_hi && ok) {
        const u32 n = d->hole_hi - at < CODE_WINDOW / 2 ? d->hole_hi - at : CODE_WINDOW / 2;
        const u8 *p = code_bytes(d, at, n);
        if (!p) ok = false;
        else s = adler32_more(s, p, n);
        at += n;
    }
    mg_lock_release(&g_code_lock);
    *sum = adler32_more(s, b + d->hole_hi, d->size - d->hole_hi);
    return ok;
}

static bool dex_ready_here(mg_dvm_dex *d);

#if defined(__QNXNTO__)
/*
 * The other DEX files of an APK read ahead, off the runtime's lock, once one of them is viewed (QNX). A file is viewed under
 * the runtime's lock as its first class is linked, and reading it whole -- 5 to 12 MB at 35-50 MB/s -- held every other
 * thread of the app (the Play Store and the Google Play services it hosts: 23 files, the lock's holder waiting on the disk in
 * a third of the samples on the Leap). So when one file of an APK is viewed, its siblings not yet viewed are read now by a
 * thread of their own, checksum and all; the link that wants one takes what was read, or waits for the read under way.
 * Their bytes are what a view would hold (the memory they take is the views'); only files whole are read ahead.
 */
#define PRE_MAX 64
typedef struct pre_read {
    mg_dvm_dex *d;
    char *path;
    u64 at;
    size_t size;
    volatile i32 state;                /* 1 waiting or being read, 2 read, 3 failed, 4 taken */
    void *base;
    size_t mapped;
    const u8 *b;
    u32 sum;
} pre_read;
static pre_read g_pre[PRE_MAX];
static int g_npre;
static mg_lock g_pre_lock = MG_LOCK_NAMED("the DEX read-ahead's lock");
static volatile i32 g_pre_running;

static void MG_HOSTCB pre_main(void *arg)
{
    (void)arg;
    for (;;) {
        pre_read *r = NULL;
        mg_file *f;
        int i, err = 0;
        mg_lock_acquire(&g_pre_lock);
        for (i = 0; i < g_npre; i++)
            if (g_pre[i].state == 1 && !g_pre[i].b) {
                r = &g_pre[i];
                break;
            }
        if (!r) g_pre_running = 0;
        mg_lock_release(&g_pre_lock);
        if (!r) return;
        f = mg_file_open(r->path, MG_O_READ, &err);
        r->b = f ? (const u8 *)mg_file_read_view(f, r->at, r->size, &r->base, &r->mapped) : NULL;
        if (f) mg_file_close(f);
        if (r->b && !((mg_addr)r->b & 3) && r->size > 12) r->sum = adler32(r->b + 12, r->size - 12);
        mg_lock_acquire(&g_pre_lock);
        r->state = r->b ? 2 : 3;
        mg_lock_release(&g_pre_lock);
    }
}

/* d viewed now: the other files of its APK, registered and not viewed, read ahead. With the runtime's lock held. */
static void pre_siblings(const mg_dvm_dex *d)
{
    mg_dvm_dex *o;
    u32 i;
    bool start = false;
    if (!d->map_path || mg_flag("no-dex-read-ahead")) return;
    for (i = 0; (o = mg_dvm_dex_at(i)) != NULL; i++) {
        int k;
        if (o == d || !o->lazy || o->lazy_failed || !o->map_path || strcmp(o->map_path, d->map_path) || code_out_wanted(0) || !o->map_size)
            continue;
        mg_lock_acquire(&g_pre_lock);
        for (k = 0; k < g_npre && g_pre[k].d != o; k++) {}
        if (k == g_npre && g_npre < PRE_MAX) {
            pre_read *r = &g_pre[g_npre++];
            memset(r, 0, sizeof(*r));
            r->d = o;
            r->path = mg_strdup(o->map_path);
            r->at = o->map_at;
            r->size = o->map_size;
            r->state = 1;
            start = true;
        }
        mg_lock_release(&g_pre_lock);
    }
    if (!start) return;
    mg_lock_acquire(&g_pre_lock);
    if (!g_pre_running) {
        g_pre_running = 1;
        mg_lock_release(&g_pre_lock);
        if (!mg_thread_start(pre_main, NULL, 64u * 1024u, "DEX read-ahead")) g_pre_running = 0;
    } else {
        mg_lock_release(&g_pre_lock);
    }
}

/* What was read ahead for d, waited for while it is being read: true with its bytes and their sum, false where none was. */
static bool pre_take(mg_dvm_dex *d, const u8 **b, void **base, size_t *mapped, u32 *sum)
{
    int k;
    for (;;) {
        i32 st = 0;
        mg_lock_acquire(&g_pre_lock);
        for (k = 0; k < g_npre && g_pre[k].d != d; k++) {}
        if (k < g_npre) {
            st = g_pre[k].state;
            if (st == 2 && g_pre[k].size == d->map_size) {
                *b = g_pre[k].b;
                *base = g_pre[k].base;
                *mapped = g_pre[k].mapped;
                *sum = g_pre[k].sum;
                g_pre[k].state = 4;
            }
        }
        mg_lock_release(&g_pre_lock);
        if (st == 2) return true;
        if (st != 1) return false;
        mg_sleep_ns(2000000);
    }
}
#endif

/* (A DEX file viewed and checked when its first class is linked: DEX files' time, for the processor's profile.) */
bool mg_dvm_dex_ready(mg_dvm_dex *d)
{
    u8 was;
    bool ok;
    if (!d->lazy) return true;
    was = mg_dvm_doing_self(DVM_DOING_DEX);
    ok = dex_ready_here(d);
    mg_dvm_done_self(was);
    return ok;
}

static bool dex_ready_here(mg_dvm_dex *d)
{
    mg_file *f;
    void *base = NULL, *bases[2] = { NULL, NULL };
    size_t mapped = 0, sizes[2] = { 0, 0 };
    const u8 *b = NULL;
    const char *what = "";
    mg_dvm_dex *other;
    u32 sites_off = 0, sites = 0, sum = 0;
    int err = 0;
    bool healed = false;
    if (!d->lazy) return true;
    if (d->lazy_failed) return false;
    /*
     * The same file viewed for another scope (a service's or a process's over the app's own APK): its view serves, as the
     * bytes read for the app's own served such a scope before the files were viewed when needed.
     */
    other = same_file(d->map_path, d->map_at, d->map_size, d, true);
    if (other && other->checksum == d->checksum && other->size == d->size) {
        dex_caches(d);
        d->b = other->b;
        /* (Its view without its code too, where it is so: this file's methods' code is copied from the same file.) */
        d->hole_lo = other->hole_lo;
        d->hole_hi = other->hole_hi;
        d->code_file = other->code_file;
        d->lazy = false;
        mg_dvm_classes_viewed(d);
        return true;
    }
#if defined(__QNXNTO__)
    if (!code_out_wanted(0) && pre_take(d, &b, &base, &mapped, &sum)) {
        f = NULL;
        goto read_ahead;
    }
#endif
view_again:
    f = mg_file_open(d->map_path, MG_O_READ, &err);
    if (f) {
        /* Without its code where it is to be (above, "The code left out"), else whole. */
        b = view_without_code(d, f, bases, sizes, &sites_off, &sites);
        if (b && !((mg_addr)b & 3) && mg_dvm_rd32(b + 32) == d->size) {
            /* What its tables point at must lie outside the code left out, else it is viewed whole. (A file changed on the disk is said below.) */
            d->b = b;
            if (!tables_clear(d, sites_off, sites, &what) || !hole_clear(d, sites_off, sites, &what)) {
                mg_info("dvm: %s: viewed whole: %s lies in its code, which its view would leave out", d->name, what);
                d->b = NULL;
                unview_holed(d, bases, sizes);
                b = NULL;
                f = mg_file_open(d->map_path, MG_O_READ, &err);
            }
            d->b = NULL;
        }
        if (b) {
            mapped = sizes[0] + sizes[1];
        } else if (f) {
            b = (const u8 *)mg_file_read_view(f, d->map_at, d->map_size, &base, &mapped);
            mg_file_close(f);
        }
    }
    /*
     * The same file as when its classes were registered, and whole. Which check failed is said, with the file and where in
     * it: Google Play services' shared copy had a DEX file whose bytes did not sum to its checksum on a Lumia 650 after the
     * phone restarted by itself, and no class of it could be had (package 625).
     */
    if (b && !((mg_addr)b & 3) && mg_dvm_rd32(b + 32) == d->size) {
        if (!d->hole_hi) sum = adler32(b + 12, d->size - 12);
        else if (!hole_checksum(d, b, &sum)) sum = ~mg_dvm_rd32(b + 8);
    }
#if defined(__QNXNTO__)
read_ahead:
#endif
    /*
     * A damaged copy of the data folder's dex (an APK's deflated DEX inflated there, mg_dvm_apk.c) is inflated again from its
     * APK and viewed again, not left for this and every later start to fail on: the Play Store's classes6.dex on an Xbox
     * Series S summed to 5665bf8d for its checksum 278b4e9f at every start, and the app ended at each (0.1.0.953).
     */
    if (b && !healed && !((mg_addr)b & 3) && mg_dvm_rd32(b + 32) == d->size && mg_dvm_rd32(b + 8) == d->checksum && sum != d->checksum &&
        d->map_at == 0 && mg_dvm_apk_dex_is_copy(d->map_path)) {
        /* (Its views let go of first: Windows removes no file a view is of. Then viewed again as at first, without its code where it was.) */
        if (d->hole_hi) unview_holed(d, bases, sizes);
        else if (base) mg_section_unmap(base, mapped);
        d->hole_lo = d->hole_hi = 0;
        b = NULL;
        base = NULL;
        mapped = 0;
        healed = true;
        if (mg_dvm_apk_dex_again(d->map_path, d->map_size)) {
            bases[0] = bases[1] = NULL;
            sizes[0] = sizes[1] = 0;
            sites_off = sites = sum = 0;
            goto view_again;
        }
    }
    if (!b || ((mg_addr)b & 3) || mg_dvm_rd32(b + 32) != d->size || mg_dvm_rd32(b + 8) != d->checksum || sum != d->checksum) {
        if (!b && healed)
            mg_warn("dvm: %s: it is damaged (%s), and could not be inflated again from its APK: none of its classes can be had", d->name,
                    d->map_path);
        else if (!b)
            mg_warn("dvm: %s: it cannot be viewed again (%s at %llu, error %d), and none of its classes can be had", d->name, d->map_path,
                    (unsigned long long)d->map_at, err);
        else if (((mg_addr)b & 3) || mg_dvm_rd32(b + 32) != d->size || mg_dvm_rd32(b + 8) != d->checksum)
            mg_warn("dvm: %s: it is not the file its classes were found in (%s at %llu: its header says %u bytes, checksum %08x; "
                    "registered %u, %08x), and none of its classes can be had", d->name, d->map_path, (unsigned long long)d->map_at,
                    (unsigned)mg_dvm_rd32(b + 32), (unsigned)mg_dvm_rd32(b + 8), (unsigned)d->size, (unsigned)d->checksum);
        else
            mg_warn("dvm: %s: it is damaged (%s at %llu: its %u bytes sum to %08x, its checksum is %08x), and none of its classes can "
                    "be had", d->name, d->map_path, (unsigned long long)d->map_at, (unsigned)d->size, (unsigned)sum, (unsigned)d->checksum);
        if (d->hole_hi) unview_holed(d, bases, sizes);
        else if (base) mg_section_unmap(base, mapped);
        d->lazy_failed = true;
        return false;
    }
    dex_caches(d);
    d->b = b;
    d->lazy = false;
    mg_dvm_classes_viewed(d);
    mg_dvm_dex_viewed(mapped);
#if defined(__QNXNTO__)
    pre_siblings(d);
#endif
    if (d->hole_hi) {
        mg_lock_acquire(&g_code_lock);
        g_code_left_out += d->hole_hi - d->hole_lo;
        g_code_files++;
        mg_lock_release(&g_code_lock);
        mg_note_once("dvm: DEX files are viewed without their code (in a 32-bit process where it is 1 MB or more; under the flag dex-code-out "
                     "wherever it can be): the addresses of their code are free, and each method's code is copied as its class is linked (the flag "
                     "dex-whole-views views them whole)");
        mg_info("dvm: %s is viewed now, for the first of its classes, without its code: %u KB of its %u KB left out", d->name,
                (unsigned)((d->hole_hi - d->hole_lo) >> 10), (unsigned)(d->size >> 10));
    } else {
        mg_dbg("dvm: %s is viewed now, for the first of its classes", d->name);
    }
    return true;
}

const char *mg_dvm_dex_string(const mg_dvm_dex *d, u32 idx, u32 *len16)
{
    const u8 *p;
    u32 off, n;
    if (len16) *len16 = 0;
    if (idx >= d->nstr) return "";
    off = mg_dvm_rd32(d->b + d->str_off + 4 * idx);
    if (off >= d->size) return "";
    p = d->b + off;
    n = mg_dvm_uleb(&p);
    if (len16) *len16 = n;
    return (const char *)p;
}

const char *mg_dvm_dex_type(const mg_dvm_dex *d, u32 idx)
{
    return idx < d->ntype ? mg_dvm_dex_string(d, mg_dvm_rd32(d->b + d->type_off + 4 * idx), NULL) : "";
}

const char *mg_dvm_dex_proto_shorty(const mg_dvm_dex *d, u32 proto)
{
    return proto < d->nproto ? mg_dvm_dex_string(d, mg_dvm_rd32(d->b + d->proto_off + 12 * proto), NULL) : "V";
}

const char *mg_dvm_dex_proto_sig(mg_dvm_dex *d, u32 proto)
{
    const u8 *p;
    const char *sig, *ret;
    u32 params, count = 0, i;
    size_t len, k = 0;
    char *text;
    if (proto >= d->nproto) return mg_dvm_intern("()V");
    sig = mg_dvm_cached_proto(d, proto);
    if (sig) return sig;
    p = d->b + d->proto_off + 12 * proto;
    ret = mg_dvm_dex_type(d, mg_dvm_rd32(p + 4));
    params = mg_dvm_rd32(p + 8);
    if (params && (u64)params + 4 <= d->size) {
        count = mg_dvm_rd32(d->b + params);
        if ((u64)params + 4 + (u64)count * 2 > d->size) count = 0;
    }
    /* A Kotlin constructor's signature runs to thousands of characters: measure, then build. */
    len = 2 + strlen(ret);
    for (i = 0; i < count; i++) len += strlen(mg_dvm_dex_type(d, mg_dvm_rd16(d->b + params + 4 + 2 * i)));
    text = (char *)mg_alloc(len + 1);
    text[k++] = '(';
    for (i = 0; i < count; i++) {
        const char *t = mg_dvm_dex_type(d, mg_dvm_rd16(d->b + params + 4 + 2 * i));
        size_t l = strlen(t);
        memcpy(text + k, t, l);
        k += l;
    }
    text[k++] = ')';
    memcpy(text + k, ret, strlen(ret) + 1);
    sig = mg_dvm_intern(text);
    free(text);
    mg_dvm_cache_put(d->pcache, proto, sig);
    return sig;
}

bool mg_dvm_descriptor_name(const char *desc, char *out, size_t n)
{
    size_t l = strlen(desc);
    if (desc[0] == 'L' && l >= 2 && desc[l - 1] == ';') {
        if (l - 2 >= n) return false;
        memcpy(out, desc + 1, l - 2);
        out[l - 2] = 0;
        return true;
    }
    if (l >= n) return false;
    memcpy(out, desc, l + 1);
    return true;
}

int mg_dvm_dex_line(const mg_dvm_method *m, u32 pc)
{
    const mg_dvm_dex *d;
    const u8 *p, *end, *code;
    u32 debug, nparams, i, addr = 0;
    i32 line, best;
    if (!m || !(code = mg_dvm_code_item(m)) || !m->cls->dex) return -1;
    d = m->cls->dex;
    debug = mg_dvm_rd32(code + 8);
    if (!debug || debug >= d->size || mg_dvm_dex_in_hole(d, debug)) return -1;
    p = d->b + debug;
    end = d->b + d->size;
    line = (i32)mg_dvm_uleb(&p);
    nparams = mg_dvm_uleb(&p);
    for (i = 0; i < nparams && p < end; i++) mg_dvm_uleb(&p);
    best = line;
    /* The line table is a little program: each special opcode moves the address and the line and marks a position. */
    while (p < end) {
        u8 op = *p++;
        if (op == 0x00) break;                                   /* end of the sequence */
        switch (op) {
        case 0x01: addr += mg_dvm_uleb(&p); break;               /* advance pc */
        case 0x02: line += mg_dvm_sleb(&p); break;               /* advance line */
        case 0x03: mg_dvm_uleb(&p); mg_dvm_uleb(&p); mg_dvm_uleb(&p); break;                      /* start local */
        case 0x04: mg_dvm_uleb(&p); mg_dvm_uleb(&p); mg_dvm_uleb(&p); mg_dvm_uleb(&p); break;     /* start local, with a signature */
        case 0x05: case 0x06: mg_dvm_uleb(&p); break;            /* end local, restart local */
        case 0x07: case 0x08: break;                             /* prologue end, epilogue begin */
        case 0x09: mg_dvm_uleb(&p); break;                       /* set file */
        default: {
            int adjusted = op - 0x0a;
            addr += (u32)(adjusted / 15);
            line += -4 + adjusted % 15;
            if (addr > pc) return best;
            best = line;
        }
        }
    }
    return best;
}

/*
 * The runtime's tables -- its classes, their methods, fields and vtables, the DEX files' caches and the code copied out of
 * them, the names -- are made as classes are linked and kept for good; in a 32-bit process they are laid end to end in
 * chunks of their own, 1 MB each, not in the host's heap. There they were 120 MB of Facebook's process after two minutes of
 * its feed (HP Elite x3, 0.1.0.878), among the app's malloc's blocks, which came and went at 110 MB every ten seconds: the
 * heap's segments of 1 MB, which it never gives back, held both, and its 305 of them packed the bottom of the addresses and
 * ate the largest free stretch from below. A chunk goes where the smallest free stretch holds it, the largest left out
 * (mg_mem_alloc_fit), as the Java heap's arenas do, and where Windows puts it only when nothing smaller does; what is laid in
 * it has no heap's header and rounding (16 bytes' alignment). Two chunks are being filled, one for what is under 16 KB and
 * one for what is bigger -- what is left of the bigger one's chunk goes to the smaller ones when it is set aside --, and what
 * is over 512 KB is the heap's as before. What is given back of a chunk (a DEX file's header read for its names alone, a
 * class that failed to link) stays the chunk's; what is given back again and again (the pools of class names, freed as
 * their files are viewed) is never laid there. On a 64-bit host, or under the flag tables-in-heap, all of it is the heap's.
 */
#define META_CHUNK ((size_t)1 << 20)
#define META_BIG ((size_t)16 << 10)
#define META_MOST ((size_t)512 << 10)
static mg_lock g_meta_lock = MG_LOCK_NAMED("the DEX tables' lock");
static u8 *g_meta_at[2], *g_meta_end[2];          /* being filled: [0] for what is under META_BIG, [1] for the rest */
static u8 **g_meta_chunks;                         /* every chunk, sorted by address (mg_dvm_meta_chunk_at) */
static u32 g_meta_nchunks, g_meta_chunks_cap, g_meta_fitted;
static volatile i32 g_meta_on = -1;

const char *megler_data_dir(void);

/* (Decided once the data folder, with its flags, is known; until then, as on a 32-bit host by default.) */
static bool meta_chunks_on(void)
{
    if (g_meta_on < 0) {
        if (sizeof(void *) != 4) mg_atomic_xchg(&g_meta_on, 0);
        else if (!megler_data_dir()[0]) return true;
        else mg_atomic_xchg(&g_meta_on, mg_flag("tables-in-heap") ? 0 : 1);
    }
    return g_meta_on > 0;
}

/* A new chunk, into the sorted list: NULL where the host had no room (with the lock held). */
static u8 *meta_chunk_new(void)
{
    u8 *c;
    bool fitted = true;
    u32 at;
    if (g_meta_nchunks == g_meta_chunks_cap) {
        u32 cap = g_meta_chunks_cap ? g_meta_chunks_cap * 2 : 64;
        u8 **grown = (u8 **)realloc(g_meta_chunks, sizeof(*grown) * cap);
        if (!grown) return NULL;
        g_meta_chunks = grown;
        g_meta_chunks_cap = cap;
    }
    c = (u8 *)mg_mem_alloc_fit(META_CHUNK, false);
    if (!c) {
        fitted = false;
        c = (u8 *)mg_mem_alloc(META_CHUNK);
    }
    /* (No room: one of the reserves of addresses given back for it, and once more there, mg_host.h.) */
    if (!c && mg_host_reserve_free_for(META_CHUNK, "a chunk of the runtime's tables that found no room")) c = (u8 *)mg_mem_alloc(META_CHUNK);
    if (!c) return NULL;
    for (at = g_meta_nchunks; at > 0 && g_meta_chunks[at - 1] > c; at--) g_meta_chunks[at] = g_meta_chunks[at - 1];
    g_meta_chunks[at] = c;
    g_meta_nchunks++;
    if (fitted) g_meta_fitted++;
    return c;
}

/* `size` bytes of a chunk, zero (a chunk's memory is the host's zero pages, never handed out twice); NULL where there was none. */
static void *meta_chunk_alloc(size_t size)
{
    const int k = size >= META_BIG ? 1 : 0;
    u8 *p = NULL, *c;
    size = (size + 15) & ~(size_t)15;
    mg_lock_acquire(&g_meta_lock);
    if (g_meta_at[k] && (size_t)(g_meta_end[k] - g_meta_at[k]) >= size) {
        p = g_meta_at[k];
        g_meta_at[k] += size;
    } else if (k && g_meta_at[0] && (size_t)(g_meta_end[0] - g_meta_at[0]) >= size) {
        p = g_meta_at[0];
        g_meta_at[0] += size;
    } else if ((c = meta_chunk_new()) != NULL) {
        /* (The bigger ones' chunk set aside: what is left of it goes to the smaller ones, where that is more than theirs.) */
        if (k && g_meta_at[1] && g_meta_end[1] - g_meta_at[1] > (g_meta_at[0] ? g_meta_end[0] - g_meta_at[0] : 0)) {
            g_meta_at[0] = g_meta_at[1];
            g_meta_end[0] = g_meta_end[1];
        }
        g_meta_at[k] = c + size;
        g_meta_end[k] = c + META_CHUNK;
        p = c;
    }
    mg_lock_release(&g_meta_lock);
    return p;
}

bool mg_dvm_meta_chunk_at(const void *p)
{
    u32 lo = 0, hi;
    bool found = false;
    mg_lock_acquire(&g_meta_lock);
    hi = g_meta_nchunks;
    while (lo < hi) {
        const u32 mid = (lo + hi) / 2;
        if ((mg_addr)g_meta_chunks[mid] <= (mg_addr)p) lo = mid + 1;
        else hi = mid;
    }
    found = lo > 0 && (mg_addr)p - (mg_addr)g_meta_chunks[lo - 1] < META_CHUNK;
    mg_lock_release(&g_meta_lock);
    return found;
}

u32 mg_dvm_meta_chunks(u32 *fitted)
{
    u32 n;
    mg_lock_acquire(&g_meta_lock);
    n = g_meta_nchunks;
    if (fitted) *fitted = g_meta_fitted;
    mg_lock_release(&g_meta_lock);
    return n;
}

void mg_dvm_meta_release(void *p)
{
    if (p && !mg_dvm_meta_chunk_at(p)) free(p);
}

/*
 * Names -- of classes, methods, fields, signatures, each interned once (mg_dvm_intern) -- are many and small and kept for good:
 * laid end to end in blocks of 256 KB, without the heap's header and rounding of each, and counted by the block. Over an app
 * like avito they were some 35 MB, a million of them. (A block is one of the runtime's tables', above, where those have chunks.)
 */
#define NAME_BLOCK ((size_t)256 << 10)
static mg_lock g_name_lock = MG_LOCK_NAMED("the DEX names' lock");
static u8 *g_name_at, *g_name_end;

static void *name_alloc(size_t size)
{
    u8 *p;
    size = (size + sizeof(void *) - 1) & ~(sizeof(void *) - 1);
    mg_lock_acquire(&g_name_lock);
    if (!g_name_at || (size_t)(g_name_end - g_name_at) < size) {
        g_name_at = meta_chunks_on() ? (u8 *)meta_chunk_alloc(NAME_BLOCK) : NULL;
        if (!g_name_at) g_name_at = (u8 *)mg_alloc(NAME_BLOCK);
        g_name_end = g_name_at + NAME_BLOCK;
        mg_atomic_add(&g_dvm.meta_units, (i32)(NAME_BLOCK >> 4));
        mg_atomic_add(&g_dvm.meta_kind_units[DVM_META_NAME], (i32)(NAME_BLOCK >> 4));
    }
    p = g_name_at;
    g_name_at += size;
    mg_lock_release(&g_name_lock);
    return p;
}

void mg_dvm_meta_free_kind(void *p, size_t size, int kind)
{
    i32 units = (i32)((size + 15) >> 4);
    mg_atomic_add(&g_dvm.meta_units, -units);
    mg_atomic_add(&g_dvm.meta_kind_units[kind & 7], -units);
    mg_dvm_meta_release(p);
}

void *mg_dvm_meta_alloc_kind(size_t size, int kind)
{
    i32 units = (i32)((size + 15) >> 4);
    void *p = NULL;
    if (kind == DVM_META_NAME && size <= 1024) return name_alloc(size);
    mg_atomic_add(&g_dvm.meta_units, units);
    mg_atomic_add(&g_dvm.meta_kind_units[kind & 7], units);
    /* (In the runtime's own chunks, above: not the pools of names, which go as their files are viewed, nor what is over 512 KB.) */
    if (kind != DVM_META_POOL && size && size <= META_MOST && meta_chunks_on()) p = meta_chunk_alloc(size);
    return p ? p : mg_alloc(size);
}

void *mg_dvm_meta_alloc(size_t size) { return mg_dvm_meta_alloc_kind(size, DVM_META_OTHER); }

bool mg_dvm_method_annotated(const mg_dvm_method *m, const char *descriptor)
{
    const mg_dvm_dex *d = m->cls->dex;
    const u8 *dir;
    u32 off, nfields, nmethods, i, k;
    if (!d) return false;
    /* class_def -> its annotations directory -> the entry for this method -> a set of annotations -> each one's type. */
    off = mg_dvm_rd32(d->b + d->cls_off + 32 * m->cls->def + 20);
    if (!off || (u64)off + 16 > d->size || mg_dvm_dex_in_hole(d, off)) return false;
    dir = d->b + off;
    nfields = mg_dvm_rd32(dir + 4);
    nmethods = mg_dvm_rd32(dir + 8);
    if ((u64)off + 16 + ((u64)nfields + nmethods) * 8 > d->size) return false;
    for (i = 0; i < nmethods; i++) {
        const u8 *entry = dir + 16 + 8 * (size_t)nfields + 8 * (size_t)i;
        u32 set, count;
        if (mg_dvm_rd32(entry) != m->idx) continue;
        set = mg_dvm_rd32(entry + 4);
        if (!set || (u64)set + 4 > d->size || mg_dvm_dex_in_hole(d, set)) return false;
        count = mg_dvm_rd32(d->b + set);
        if ((u64)set + 4 + (u64)count * 4 > d->size) return false;
        for (k = 0; k < count; k++) {
            u32 item = mg_dvm_rd32(d->b + set + 4 + 4 * k);
            const u8 *p;
            if (!item || (u64)item + 2 > d->size || mg_dvm_dex_in_hole(d, item)) continue;
            p = d->b + item + 1;                                 /* past the visibility */
            if (!strcmp(mg_dvm_dex_type(d, mg_dvm_uleb(&p)), descriptor)) return true;
        }
        return false;
    }
    return false;
}

const char *mg_dvm_dex_source(const mg_dvm_class *c)
{
    u32 idx;
    if (!c || !c->dex) return NULL;
    idx = mg_dvm_rd32(c->dex->b + c->dex->cls_off + 32 * c->def + 16);
    return idx == 0xFFFFFFFFu ? NULL : mg_dvm_dex_string(c->dex, idx, NULL);
}

u32 mg_dvm_insn_units(const u16 *insns, u32 ninsns, u32 pc)
{
    u16 w = insns[pc];
    u64 n;
    if ((w & 0xFF) == 0 && w != 0) {
        /* A switch's or an array's data, which sits among the instructions and says how long it is. */
        if (pc + 2 > ninsns) return 0;
        if (w == 0x0100) n = 4 + (u64)insns[pc + 1] * 2;
        else if (w == 0x0200) n = 2 + (u64)insns[pc + 1] * 4;
        else if (w == 0x0300) {
            if (pc + 4 > ninsns) return 0;
            n = 4 + ((u64)insns[pc + 1] * ((u32)insns[pc + 2] | (u32)insns[pc + 3] << 16) + 1) / 2;
        } else return 0;
    } else {
        n = k_dvm_ops[w & 0xFF].units;
    }
    if (n == 0 || (u64)pc + n > ninsns) return 0;
    return (u32)n;
}

const char *mg_dvm_insn_name(u16 unit)
{
    if (unit == 0x0100) return "packed-switch-data";
    if (unit == 0x0200) return "sparse-switch-data";
    if (unit == 0x0300) return "array-data";
    return k_dvm_ops[unit & 0xFF].name ? k_dvm_ops[unit & 0xFF].name : "(unused)";
}
