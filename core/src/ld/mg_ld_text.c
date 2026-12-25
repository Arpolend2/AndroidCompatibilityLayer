/*
 * Libraries' code shared between their copies.
 *
 * An app's processes are scopes of its one Windows process here (megler.Processes), each with copies of its own of the
 * libraries it loads: Microsoft Edge's renderer runs in processes of its own, and each copy of its libchrome.so was some
 * 230 MB of private memory -- its 222 MB image committed read-write, read from the APK, patched and protected. Two
 * renderers and the browser came to 2.01 GB on a Lumia 950 XL, and Windows ended the app for being over its limit.
 *
 * What a copy of a library holds that is the same in every copy is its code and its read-only data: the PT_LOADs that are
 * not writable, as the patcher leaves them. So the span of the image those hold, from its first page up to the view's
 * granule (MG_VIEW_GRANULE: Windows' 64 KB) below its first writable page -- [tlo, thi) -- is a section's (mg_section), a
 * "text", and every copy maps views of it at its own address (mg_section_map_private): copy-on-write, so that a page an app
 * writes into (an inline hook) becomes its own, as Linux's MAP_PRIVATE has it. Only what relocation and the process write
 * is private: the writable segments, the pages past the span, the islands.
 *
 * The first copy is patched as before -- in a reservation of the span of its own, its segments read in, mg_patch_segment
 * over its code -- but at once, before relocation (which writes nothing into the span: a library with text relocations
 * keeps its private copy). Then the patch is recorded against the file: the bytes it changed (the edits); 32-bit ARM's
 * words that hold an address of the library's own (mg_patch_abs: a rewritten PLT entry's thunk, a far piece's way back),
 * which differ from copy to copy; the islands' code the patch made, its traps and its counts. The text is made of that
 * copy's span, and the span is swapped for the text's views. A copy loaded later in another scope with the same bytes --
 * its APK's path, the entry's CRC-32 and size, the same layout and the patcher's same flags -- maps the views and is not
 * patched: its islands are the first copy's, the words of addresses of its own moved by the distance between the two
 * (each such granule of the span is private to every copy, and filled so), its traps the first copy's moved likewise.
 *
 * Patched code is the same in every copy because the patcher writes nothing that depends on where a copy is, but for
 * those words: a thread-pointer read made a branch to the island is relative, and the island is at the same distance in
 * every copy (the layout is the file's); a system call's piece and a read of CTR_EL0 likewise; the core's own addresses
 * (mg_arm64_syscall_entry, mg_stub_svc_entry) are the same for every copy of one process. The islands' stubs for imports
 * nothing provides are relocation's, made after the patch: each copy makes its own.
 *
 * Windows 10 Mobile 1703 (15254) has no placeholders and no MapViewOfFile3: a view goes only where nothing is reserved,
 * and part of a reservation cannot be given back. So a copy's addresses are reserved in parts from the start: found as
 * one range (mg_mem_reserve_lasting), given back, and taken again at once as the island below, the span, and the rest --
 * again elsewhere should another thread take some of the range meanwhile. A copy that is placed (android_dlopen_ext into
 * the app's own reservation, Chromium's linker on 32-bit Android) keeps its private copy: the app's reservation is not
 * the loader's to cut.
 *
 * The flag ld-private-copies keeps every copy private, as before, to compare.
 */
#include "mg_ld_internal.h"

#include <stdio.h>

#include "../mg_core.h"
#include "../bionic/mg_bionic.h"
#include "../host/mg_host.h"

#define G ((mg_addr)MG_VIEW_GRANULE)

typedef struct text_edit {
    mg_addr va;                 /* by address from base */
    u32 len, at;                /* its bytes in pool */
} text_edit;

typedef struct text_seg {
    mg_addr vaddr, filesz, memsz;
    u64 offset;
} text_seg;

struct mg_ld_text {
    mg_ld_text *next;
    /* what it is: the library's file name, the file it is or is in, the entry's CRC-32 and size; the patcher's flags */
    char *name, *path;
    u32 crc, env;
    u64 file_size;
    /* the layout a copy has, which the edits and the islands are of */
    mg_addr vmin, vmax, tlo, thi;
    size_t map_size, below, isl;
    mg_addr base0;              /* the first copy's base: the addresses of its own that the edits and the islands hold are its */
    text_seg *segs;             /* its PT_LOADs that are not writable */
    int nsegs;
    text_edit *edits;           /* the patch's bytes over the file's, by address, ascending */
    u32 nedits;
    u8 *pool;
    mg_addr *abs;               /* 32-bit ARM: words of the image (by address from base) holding an address of the copy's own */
    u32 nabs;
    u8 *island[2];              /* the islands' code the patch made */
    size_t island_len[2];
    u32 *island_abs[2];         /* offsets of words there holding an address of the copy's own */
    u32 nisland_abs[2];
    mg_addr *svc;               /* traps the patch recorded, by address from base (bit 0: Thumb) */
    i8 *svc_reg;                /* and each one's register: a thread-pointer read's trap's (arm/mg_patch.c), -1 a system call's */
    u32 nsvc;
    u8 *packed;                 /* x86: the first copy's pages of code it unpacks as it runs (mg_lib's packed), as many bytes as npacked */
    size_t npacked;
    mg_ld_stats stats;          /* what the patch did */
    /* per page of the span: its access (0: no segment's, MG_PROT_R, MG_PROT_RX); per granule: one with words of a copy's own */
    size_t pages, granules;
    u8 *prot, *own;
    mg_section *sec;
    int users, first_scope;
    bool keyed;                 /* known by its file and CRC-32: another copy may find it */
    /*
     * Filled as touched: the file its pages are read from again (its own handle, from where the library's bytes begin in
     * it), which of them the section holds, the lock a fill and a copy's page given its access are made under (never one
     * of the loader's), the writable view fills go through (a granule kept mapped), what could not be read.
     */
    bool demand;
    bool no_section_write;      /* the host writes no section without a view (mg_section_write): fills go through the window */
    u8 *page_buf;               /* a page made here before it is written into the section (fill_page) */
    mg_file *file;
    u64 file_at;
    u8 *filled;
    size_t nfilled;
    mg_lock lock;
    u8 *win;
    void *win_base;
    u64 win_off;
    size_t win_size;
    volatile i32 failures;
};

static mg_lock g_texts_lock = MG_LOCK_INIT;
static mg_ld_text *g_texts;
static volatile i32 g_private_wanted = -1;

static bool private_wanted(void)
{
    if (g_private_wanted < 0) g_private_wanted = mg_flag("ld-private-copies") ? 1 : 0;
    return g_private_wanted > 0;
}

static bool bit(const u8 *bits, size_t i) { return (bits[i >> 3] >> (i & 7)) & 1; }
static void bit_set(u8 *bits, size_t i) { bits[i >> 3] |= (u8)(1u << (i & 7)); }

/*
 * Whether a text may be filled as touched, beside its library's being one that can be read again: not under the flag
 * ld-no-demand; not on x86_64 Windows, where a fault's records are laid right below rsp, over the 128 bytes of System V's
 * red zone that a leaf function of the app's keeps its locals in (its fault on a page of code or data not filled yet would
 * have overwritten them); not for a library of Go's, whose goroutines run on stacks of a few kilobytes that a fault's
 * records do not fit below (Windows lays them there; host/mg_host_win32.c, mg_core.c). Those are filled whole when made.
 */
static volatile i32 g_no_demand = -1;
static const char *demand_refused(const mg_lib *lib)
{
    if (g_no_demand < 0) g_no_demand = mg_flag("ld-no-demand") ? 1 : 0;
    if (g_no_demand > 0) return "the flag ld-no-demand";
    if (lib->name &&
        (!strcmp(lib->name, "libnativehelper.so") ||
         !strcmp(lib->name, "libjavacore.so") ||
         !strcmp(lib->name, "libopenjdk.so") ||
         !strcmp(lib->name, "libjavacrypto.so") ||
         !strcmp(lib->name, "libcrypto.so") ||
         !strcmp(lib->name, "libssl.so") ||
         !strcmp(lib->name, "libexpat.so") ||
         !strcmp(lib->name, "libicuuc.so") ||
         !strcmp(lib->name, "libicui18n.so")))
        return "Android libcore native must not run through demand-filled text";
    if (MG_ARCH_X86_64 && MG_HOST_WINDOWS) return "x86_64 Windows lays a fault's records over the red zone";
    if (mg_ld_lib_is_go(lib)) return "a library of Go's, whose goroutines' stacks a fault's records do not fit below";
    return NULL;
}

/* ------------------------------------------------------------------ where the texts are */

/*
 * The spans of the copies of texts filled as touched, for the fault handler: read with no lock (a thread may fault anywhere,
 * holding anything), written under g_ranges_lock -- an entry's library and low end before its high end, and taken out high
 * end first, so that a reader never sees half of one.
 */
enum { RANGES = 1024 };
static struct {
    volatile mg_addr lo, hi;
    mg_lib *volatile lib;
} g_ranges[RANGES];
static volatile i32 g_nranges;
static mg_lock g_ranges_lock = MG_LOCK_INIT;

static bool range_add(mg_lib *lib)
{
    i32 n, i;
    bool ok = false;
    /* (Only at its own address: a span listed before the copy's base is known would be listed from 0.) */
    if (!lib->base) return false;
    mg_lock_acquire(&g_ranges_lock);
    n = g_nranges;
    for (i = 0; i < n && g_ranges[i].hi; i++) { }
    if (i < RANGES) {
        g_ranges[i].lib = lib;
        g_ranges[i].lo = (mg_addr)(lib->base + lib->tlo);
        mg_atomic_add(&g_nranges, 0);      /* (a full barrier) */
        g_ranges[i].hi = (mg_addr)(lib->base + lib->thi);
        if (i == n) mg_atomic_add(&g_nranges, 1);
        ok = true;
    }
    mg_lock_release(&g_ranges_lock);
    return ok;
}

static void range_remove(mg_lib *lib)
{
    i32 n, i;
    mg_lock_acquire(&g_ranges_lock);
    n = g_nranges;
    for (i = 0; i < n; i++)
        if (g_ranges[i].lib == lib && g_ranges[i].hi) {
            g_ranges[i].hi = 0;
            mg_atomic_add(&g_nranges, 0);  /* (a full barrier) */
            g_ranges[i].lo = 0;
            g_ranges[i].lib = NULL;
        }
    mg_lock_release(&g_ranges_lock);
}

/* The next copy from entry *from on whose span meets [a, b); NULL past the last. */
static mg_lib *range_next(mg_addr a, mg_addr b, i32 *from)
{
    i32 n = g_nranges, i;
    for (i = *from; i < n; i++) {
        mg_addr lo = g_ranges[i].lo, hi = g_ranges[i].hi;
        if (hi && a < hi && b > lo) {
            mg_lib *lib = g_ranges[i].lib;
            *from = i + 1;
            if (lib && g_ranges[i].hi == hi) return lib;
        }
    }
    *from = n;
    return NULL;
}

static bool pages_new(mg_lib *lib, mg_ld_text *t);
static void pages_drop(mg_lib *lib);

/* ------------------------------------------------------------------ the span */

bool mg_ld_text_span(mg_lib *lib)
{
    mg_addr first_rw = lib->vmax, end_ro = lib->vmin, thi;
    bool first_ro = false, exec_rw = false;
    int i;
    lib->tlo = lib->thi = 0;
    for (i = 0; i < lib->phnum; i++) {
        const ElfW(Phdr) *p = &lib->phdr[i];
        mg_addr lo, hi;
        if (p->p_type != PT_LOAD) continue;
        lo = MG_ALIGN_DOWN(p->p_vaddr, MG_PAGE);
        hi = MG_ALIGN_UP(p->p_vaddr + p->p_memsz, MG_PAGE);
        if (lo == lib->vmin && !(p->p_flags & PF_W)) first_ro = true;
        if ((p->p_flags & PF_W) && (p->p_flags & PF_X)) exec_rw = true;
        if ((p->p_flags & PF_W) && lo < first_rw) first_rw = lo;
        if (!(p->p_flags & PF_W) && hi > end_ro) end_ro = hi;
    }
    if (!first_ro || exec_rw) return false;
    /* (Up to the granule below the first writable page, and no further than the read-only segments reach.) */
    if (end_ro < first_rw) first_rw = end_ro;
    thi = lib->vmin + MG_ALIGN_DOWN(first_rw - lib->vmin, G);
    if (thi <= lib->vmin) return false;
    lib->tlo = lib->vmin;
    lib->thi = thi;
    return true;
}

/* ------------------------------------------------------------------ texts */

/*
 * Whether two paths name one file as the APKs' are spelled here: the app's own (mg_ld_add_apk) and a scope's service APK
 * (mg_fs_host_path) may differ in their slashes, and on Windows in their letters' case.
 */
static bool same_path(const char *a, const char *b)
{
    for (;; a++, b++) {
        char x = *a == '\\' ? '/' : *a, y = *b == '\\' ? '/' : *b;
        if (MG_HOST_WINDOWS && x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (MG_HOST_WINDOWS && y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return false;
        if (!x) return true;
    }
}

static mg_ld_text *text_find_locked(const char *name, const lib_source *src, u32 env, const mg_lib *lib, size_t map_size, size_t below, size_t isl)
{
    mg_ld_text *t;
    for (t = g_texts; t; t = t->next)
        if (t->users > 0 && t->keyed && t->crc == src->crc && t->file_size == src->size && t->env == env && !strcmp(t->name, name) &&
            same_path(t->path, src->path) && t->vmin == lib->vmin && t->vmax == lib->vmax && t->tlo == lib->tlo && t->thi == lib->thi &&
            t->map_size == map_size && t->below == below && t->isl == isl)
            return t;
    return NULL;
}

mg_ld_text *mg_ld_text_find(mg_lib *lib, const lib_source *src, size_t map_size, size_t below, size_t isl)
{
    mg_ld_text *t;
    if (!src->keyed || !src->path || private_wanted() || !mg_section_code_views()) return NULL;
    mg_lock_acquire(&g_texts_lock);
    t = text_find_locked(lib->name, src, mg_patch_env(lib), lib, map_size, below, isl);
    if (t) t->users++;
    mg_lock_release(&g_texts_lock);
    return t;
}

bool mg_ld_text_wanted(mg_lib *lib, const lib_source *src)
{
    (void)lib;
    /* (Known by its file and CRC-32, so that another copy can find it, or one that can be read again, to be filled as touched;
       and where views of a section run code.) */
    return (src->keyed || src->refill) && src->path && !private_wanted() && mg_section_code_views();
}

static void text_free(mg_ld_text *t)
{
    if (!t) return;
    if (t->win) mg_section_unmap(t->win_base, t->win_size);
    if (t->file) mg_file_close(t->file);
    if (t->sec) mg_section_close(t->sec);
    free(t->filled);
    free(t->page_buf);
    free(t->name);
    free(t->path);
    free(t->segs);
    free(t->edits);
    free(t->pool);
    free(t->abs);
    free(t->island[0]);
    free(t->island[1]);
    free(t->island_abs[0]);
    free(t->island_abs[1]);
    free(t->svc);
    free(t->svc_reg);
    free(t->packed);
    free(t->prot);
    free(t->own);
    free(t);
}

/* ------------------------------------------------------------------ addresses */

static bool part_add(mg_lib *lib, u8 *at, size_t size, bool view)
{
    mg_ld_part *grown = (mg_ld_part *)realloc(lib->parts, (size_t)(lib->nparts + 1) * sizeof(*grown));
    if (!grown) return false;
    lib->parts = grown;
    lib->parts[lib->nparts].at = at;
    lib->parts[lib->nparts].size = size;
    lib->parts[lib->nparts].view = view;
    lib->nparts++;
    return true;
}

static void parts_drop(mg_lib *lib, int from)
{
    while (lib->nparts > from) {
        mg_ld_part *p = &lib->parts[--lib->nparts];
        if (p->view) mg_section_unmap(p->at, p->size);
        else mg_mem_release(p->at, p->size);
    }
}

/*
 * The span's granules at `at` as a copy of `t` has them: runs of the text's views, and runs of granules of its own (words
 * of addresses of its own) reserved and committed. False, with nothing left of them, where a view or a reservation could
 * not be had there.
 */
static bool map_span(mg_lib *lib, mg_ld_text *t, u8 *at)
{
    size_t g = 0, n = t->granules;
    int from = lib->nparts;
    while (g < n) {
        size_t e = g + 1;
        bool own = bit(t->own, g);
        u8 *p = at + g * G;
        size_t len;
        while (e < n && bit(t->own, e) == own) e++;
        len = (e - g) * G;
        if (own) {
            if (mg_mem_reserve_at(p, len) != p) goto undo;
            if (!part_add(lib, p, len, false)) {
                mg_mem_release(p, len);
                goto undo;
            }
            if (!mg_mem_commit(p, len, MG_PROT_RW)) goto undo;
        } else {
            if (mg_section_map_private(t->sec, (u64)(g * G), len, p) != p) goto undo;
            if (!part_add(lib, p, len, true)) {
                mg_section_unmap(p, len);
                goto undo;
            }
        }
        g = e;
    }
    return true;
undo:
    parts_drop(lib, from);
    return false;
}

/*
 * Every page of the span its access, a run at a time: what the first copy's segments have (read-only data R, code RX) --
 * the views' pages and the copy's own granules alike; of a text filled as touched, the pages the section has already
 * and the copy's own granules (the rest are given theirs as they are touched). Pages of no segment stay no-access.
 *
 * A run never goes from a view into a run of granules of the copy's own, nor back: they are allocations of their own
 * (map_span), and Windows' VirtualProtect takes one allocation at a time -- a range over a view and private memory is
 * refused whole (mg_mem_protect splits one at its allocations now, for an app's mprotect over both; a run here still stops
 * at one). A run of 32-bit ARM's code went on from the
 * views into its PLT's granule: none of its pages was given its access, the views stayed no-access and the copy's own
 * granule writable, and relocation's first read of the library's symbols ended the app -- Facebook Messenger and every app
 * with a library deflated in its APK (filled whole) on Windows 10 Mobile, 0.1.0.825 (libbreakpad.so). Under the tests'
 * Linux mprotect takes such a range, and nothing showed it.
 */
static bool ready(const mg_ld_text *t, size_t i) { return !t->demand || bit(t->own, (size_t)((mg_addr)i * MG_PAGE / G)) || bit(t->filled, i); }

static bool own_page(const mg_ld_text *t, size_t i) { return bit(t->own, (size_t)((mg_addr)i * MG_PAGE / G)); }

static bool protect_span(mg_lib *lib, mg_ld_text *t)
{
    size_t i = 0;
    bool ok = true;
    if (t->demand) mg_lock_acquire(&t->lock);
    while (i < t->pages) {
        size_t e = i + 1, k;
        u8 prot = t->prot[i];
        bool on = prot && ready(t, i), own = own_page(t, i);
        while (e < t->pages && t->prot[e] == prot && (prot && ready(t, e)) == on && own_page(t, e) == own) e++;
        if (on) {
            u8 *p = lib->base + t->tlo + i * MG_PAGE;
            if (!mg_mem_protect(p, (e - i) * MG_PAGE, prot)) {
                ok = false;
            } else {
                if (prot == MG_PROT_RX) mg_icache_flush(p, (e - i) * MG_PAGE);
                if (lib->text_seen)
                    for (k = i; k < e; k++) bit_set(lib->text_seen, k);
            }
        }
        i = e;
    }
    if (t->demand) mg_lock_release(&t->lock);
    return ok;
}

u8 *mg_ld_text_reserve(mg_lib *lib, mg_ld_text *t, size_t map_size, size_t below)
{
    int tries;
    for (tries = 0; tries < 4; tries++) {
        u8 *map = (u8 *)mg_mem_reserve_lasting(map_size), *span, *rest;
        u8 *base;
        if (!map) break;
        /* (Given back, and taken again at once in parts: the island below, the span, the rest with the island above.) */
        mg_mem_release(map, map_size);
        base = map + below - lib->vmin;
        span = base + lib->tlo;
        rest = base + lib->thi;
        lib->nparts = 0;
        if (below && (mg_mem_reserve_at(map, below) != map || !part_add(lib, map, below, false))) goto again;
        if (t ? !map_span(lib, t, span) : (mg_mem_reserve_at(span, (size_t)(lib->thi - lib->tlo)) != span ||
                                           !part_add(lib, span, (size_t)(lib->thi - lib->tlo), false)))
            goto again;
        if (mg_mem_reserve_at(rest, (size_t)(map + map_size - rest)) != rest || !part_add(lib, rest, (size_t)(map + map_size - rest), false))
            goto again;
        /*
         * (A copy of another's: its pages get their access once its granules of its own are filled, mg_ld_text_fill_own.)
         * Its span goes into the fault handler's list at its own address: the base is set here, before range_add reads it
         * -- map_library sets the same once this returns. It went in at the base's NULL before, [tlo, thi) from 0: a
         * renderer's copy of Edge's libchrome.so (0.1.0.819) ended at its first touch of a page the browser's copy had not
         * filled, a fault no copy's span in the list held, and the report's own read of that code faulted again.
         */
        if (t) {
            lib->base = base;
            if (t->demand && (!pages_new(lib, t) || !range_add(lib))) {
                pages_drop(lib);
                parts_drop(lib, 0);
                break;
            }
            lib->text = t;
        }
        return map;
    again:
        parts_drop(lib, 0);
    }
    free(lib->parts);
    lib->parts = NULL;
    lib->nparts = 0;
    if (t) {
        mg_lock_acquire(&g_texts_lock);
        t->users--;
        mg_lock_release(&g_texts_lock);
    }
    mg_warn("ld: %s: its addresses could not be had in parts round its code: a private copy of it", lib->name);
    return NULL;
}

void mg_ld_text_own_parts(const mg_lib *lib, mg_addr lo, mg_addr hi, mg_addr out[2][2], int *n)
{
    *n = 0;
    /* (The span starts at the image's first page: what is the copy's own of a segment is what lies past it.) */
    if (hi <= lib->thi) return;
    out[0][0] = lo > lib->thi ? lo : lib->thi;
    out[0][1] = hi;
    *n = 1;
}

/* ------------------------------------------------------------------ the edits */

/* The patch's bytes and the words of addresses of the copy's own over [va, va + n) of `dst`, which holds the file's: as the first copy has them, moved by `delta`. */
static void apply_edits(const mg_ld_text *t, mg_addr va, u8 *dst, size_t n, mg_addr delta)
{
    u32 lo = 0, hi = t->nedits, i;
    while (lo < hi) {
        u32 mid = lo + (hi - lo) / 2;
        if (t->edits[mid].va + t->edits[mid].len <= va) lo = mid + 1;
        else hi = mid;
    }
    for (i = lo; i < t->nedits && t->edits[i].va < va + n; i++) {
        const text_edit *e = &t->edits[i];
        mg_addr a = e->va > va ? e->va : va, b = e->va + e->len < va + n ? e->va + e->len : va + n;
        if (b > a) memcpy(dst + (a - va), t->pool + e->at + (a - e->va), (size_t)(b - a));
    }
    if (!delta) return;
    for (i = 0; i < t->nabs; i++) {
        mg_addr w = t->abs[i], v;
        if (w < va || w + sizeof(mg_addr) > va + n) continue;
        memcpy(&v, dst + (w - va), sizeof(v));
        v += delta;
        memcpy(dst + (w - va), &v, sizeof(v));
    }
}

/* The bytes of the text's segments over [va, va + n) of `dst` from `src`, zero where no segment has bytes from the file. */
static bool read_span(const mg_ld_text *t, const lib_source *src, mg_addr va, u8 *dst, size_t n)
{
    int i;
    memset(dst, 0, n);
    for (i = 0; i < t->nsegs; i++) {
        const text_seg *s = &t->segs[i];
        mg_addr a = s->vaddr > va ? s->vaddr : va, b = s->vaddr + s->filesz < va + n ? s->vaddr + s->filesz : va + n;
        if (b > a && !mg_ld_src_read(src, s->offset + (a - s->vaddr), dst + (a - va), (size_t)(b - a))) return false;
    }
    return true;
}

/* ------------------------------------------------------------------ filled as touched */

enum { WINDOW = 64 * 1024 };

/* The section's bytes at `off` of the span, through the writable view kept of the granule they are in (the text's lock held). */
static u8 *window(mg_ld_text *t, u64 off)
{
    u64 at = off & ~(u64)(WINDOW - 1), span = t->thi - t->tlo;
    if (!t->win || t->win_off != at) {
        size_t size = span - at < WINDOW ? (size_t)(span - at) : WINDOW;
        if (t->win) mg_section_unmap(t->win_base, t->win_size);
        t->win = (u8 *)mg_section_map(t->sec, at, size, true, &t->win_base);
        t->win_off = at;
        t->win_size = size;
        if (!t->win) return NULL;
    }
    return t->win + (off - at);
}

/*
 * Page `pi` of the span into the section (the text's lock held): the file's bytes read again, zero where no segment has
 * any (a page of the section no one has written is zero), the patch's over them. Nothing here touches the library's own
 * pages, takes a lock of the loader's or says anything: a thread faults here holding whatever it holds.
 */
static bool fill_page(mg_ld_text *t, size_t pi)
{
    mg_addr va = t->tlo + (mg_addr)pi * MG_PAGE;
    u8 *dst = t->page_buf, *win;
    int i;
    /*
     * The page made in a buffer of the text's and written into the section with no view of it where the host can (QNX:
     * mg_section_write); else through the writable window. On the BlackBerry Leap each window, mapped, written and unmapped,
     * cost 80 ms: Chromium's WebView, 5000 pages of its library filled as it ran, took a minute to show Google's sign-in
     * page, which Google Play services gives 60 s.
     */
    if (!dst) {
        if (t->no_section_write || !(dst = t->page_buf = (u8 *)malloc(MG_PAGE))) dst = NULL;
    }
    if (!dst) {
        if (!(dst = window(t, (u64)pi * MG_PAGE))) return false;
    } else {
        memset(dst, 0, MG_PAGE);
    }
    for (i = 0; i < t->nsegs; i++) {
        const text_seg *s = &t->segs[i];
        mg_addr a = s->vaddr > va ? s->vaddr : va, b = s->vaddr + s->filesz < va + MG_PAGE ? s->vaddr + s->filesz : va + MG_PAGE;
        int err = 0;
        if (b > a && mg_file_pread(t->file, dst + (a - va), (size_t)(b - a), t->file_at + s->offset + (a - s->vaddr), &err) != (i64)(b - a))
            return false;
    }
    apply_edits(t, va, dst, MG_PAGE, 0);
    if (dst == t->page_buf && !mg_section_write(t->sec, (u64)pi * MG_PAGE, dst, MG_PAGE)) {
        /* (No such write here: through the window from now on.) */
        t->no_section_write = true;
        if (!(win = window(t, (u64)pi * MG_PAGE))) return false;
        memcpy(win, dst, MG_PAGE);
    }
    bit_set(t->filled, pi);
    t->nfilled++;
    return true;
}

/*
 * Page `pi` of a copy's span given its access, filled first where the section has it not: 1 given now, 2 given already
 * (by another thread, meanwhile), 0 not the loader's (a page of no segment's; one the app has taken over), -1 when its
 * bytes could not be read.
 */
static int page_in(mg_lib *lib, size_t pi)
{
    mg_ld_text *t = lib->text;
    u8 prot = t->prot[pi], *page = lib->base + t->tlo + (mg_addr)pi * MG_PAGE;
    int r;
    if (!prot) return 0;
    mg_lock_acquire(&t->lock);
    if (bit(lib->text_app, pi)) {
        r = 0;
    } else if (bit(lib->text_seen, pi)) {
        r = 2;
    } else if (!bit(t->filled, pi) && !fill_page(t, pi)) {
        r = -1;
    } else if (!mg_mem_protect(page, MG_PAGE, prot)) {
        r = -1;
    } else {
        if (prot == MG_PROT_RX) mg_icache_flush(page, MG_PAGE);
        bit_set(lib->text_seen, pi);
        r = 1;
    }
    mg_lock_release(&t->lock);
    if (r < 0) mg_atomic_add(&t->failures, 1);
    return r;
}

/*
 * A thread that faults again on a page another thread gave its access meanwhile goes on and tries again; one that faults
 * twice running at the same page is not such a race (a write to code, a jump into data, where the host does not say a
 * page's access): the fault is not the loader's. A word per thread, hashed by its number: a slot two threads share costs
 * at most a try more.
 */
static volatile mg_addr g_retry[64][2];

static bool retry_once(mg_addr page)
{
    u32 me = mg_thread_self_id();
    volatile mg_addr *slot = g_retry[me & 63];
    if (slot[0] == (mg_addr)me && slot[1] == page) {
        slot[1] = 0;
        return false;
    }
    slot[0] = (mg_addr)me;
    slot[1] = page;
    return true;
}

/*
 * The last fault the loader's part did not take at an address of a span in its list, for the report that follows it
 * (mg_ld_text_explain): the address, page_in's answer (0 not the loader's, 2 given already, -1 not read), what the host said
 * of the page then, whether it was a second fault running there. Words a reader cannot see half written, but for the
 * whole, which a report made at once does not mind.
 */
static volatile mg_addr g_declined_at;
static volatile i32 g_declined_r, g_declined_prot, g_declined_twice;

static bool declined(mg_addr address, int r, int prot, bool twice)
{
    g_declined_r = r;
    g_declined_prot = prot;
    g_declined_twice = twice;
    g_declined_at = address;
    return false;
}

bool mg_ld_text_fault(mg_addr address, bool write, bool exec)
{
    i32 from = 0;
    mg_lib *lib = g_nranges ? range_next(address, address + 1, &from) : NULL;
    mg_ld_text *t;
    size_t pi;
    mg_addr page;
    bool committed = false;
    int r, prot = -2;
    if (!lib || !(t = lib->text)) return false;
    pi = (size_t)((address - (mg_addr)(lib->base + t->tlo)) / MG_PAGE);
    page = (mg_addr)(lib->base + t->tlo) + (mg_addr)pi * MG_PAGE;
    r = page_in(lib, pi);
    if (r == 1) return true;
    if (r != 2) return declined(address, r, -2, false);
    /* Given its access already: a race, or an access the page's own does not allow. */
    if (write || (exec && t->prot[pi] != MG_PROT_RX)) return declined(address, r, -2, false);
    if (mg_mem_page_state((const void *)page, &committed, &prot) && prot >= 0) {
        if (prot == MG_PROT_RX || prot == MG_PROT_RWX || (!exec && (prot == MG_PROT_R || prot == MG_PROT_RW))) return true;
        return declined(address, r, prot, false);
    }
    return retry_once(page) || declined(address, r, prot, true);
}

/*
 * Every page of [p, p + size) in a copy's span filled and given its access, as a fault there would have it; false where one
 * is not readable after all (a page of no segment's, one not read, one the app has made no-access).
 */
static bool pages_in(const void *p, size_t size, bool app)
{
    mg_addr a = (mg_addr)p, b = a + size;
    i32 from = 0;
    mg_lib *lib;
    bool ok = true;
    if (!size || !g_nranges) return true;
    while ((lib = range_next(a, b, &from)) != NULL) {
        mg_ld_text *t = lib->text;
        mg_addr lo, hi;
        size_t first, last, pi;
        if (!t) continue;
        lo = (mg_addr)(lib->base + t->tlo);
        hi = (mg_addr)(lib->base + t->thi);
        first = (size_t)(((a > lo ? a : lo) - lo) / MG_PAGE);
        last = (size_t)(((b < hi ? b : hi) - lo + MG_PAGE - 1) / MG_PAGE);
        for (pi = first; pi < last; pi++) {
            if (!t->prot[pi]) {
                ok = false;
                continue;
            }
            if (!app) {
                if (bit(lib->text_app, pi)) continue;
                if (!bit(lib->text_seen, pi) && page_in(lib, pi) < 0) ok = false;
                continue;
            }
            /* The app takes the page's access over: its bytes are there for it first, and its faults are its own from now on. */
            mg_lock_acquire(&t->lock);
            if (!bit(lib->text_seen, pi) && !bit(lib->text_app, pi) && (bit(t->filled, pi) || fill_page(t, pi)) &&
                mg_mem_protect(lib->base + t->tlo + (mg_addr)pi * MG_PAGE, MG_PAGE, t->prot[pi]))
                bit_set(lib->text_seen, pi);
            bit_set(lib->text_app, pi);
            mg_lock_release(&t->lock);
        }
    }
    return ok;
}

/*
 * With the flag ld-demand-audit, at a fault the app did not survive: every page of every copy's span filled as touched that
 * has its access, compared with what it is to hold -- the file's bytes, the patch's, the copy's own addresses -- and those
 * that differ said (the first 40), with how many of their bytes are zero. Chromium's WebView read zeros in its own SkSL
 * modules' text on the BlackBerry Leap ("Unable to load module sksl_shared"), and not with the flag ld-no-demand.
 */
void mg_ld_text_audit(void)
{
    i32 from = 0;
    mg_lib *lib;
    u8 *want = (u8 *)malloc(MG_PAGE);
    int said = 0, libs = 0;
    u32 looked = 0, differ = 0;
    if (!want) return;
    while ((lib = range_next(0, (mg_addr)-1, &from)) != NULL) {
        mg_ld_text *t = lib->text;
        mg_addr delta;
        size_t pi;
        u32 l_looked = 0, l_differ = 0;
        if (!t || !t->demand || !lib->text_seen) continue;
        libs++;
        delta = (mg_addr)lib->base - t->base0;
        for (pi = 0; pi < t->pages; pi++) {
            mg_addr va = t->tlo + (mg_addr)pi * MG_PAGE;
            const u8 *have = lib->base + va;
            int i, err = 0;
            size_t k, zeros = 0, first = MG_PAGE;
            if (!t->prot[pi] || !bit(lib->text_seen, pi) || (lib->text_app && bit(lib->text_app, pi))) continue;
            memset(want, 0, MG_PAGE);
            for (i = 0; i < t->nsegs; i++) {
                const text_seg *s = &t->segs[i];
                mg_addr a = s->vaddr > va ? s->vaddr : va, b = s->vaddr + s->filesz < va + MG_PAGE ? s->vaddr + s->filesz : va + MG_PAGE;
                if (b > a) mg_file_pread(t->file, want + (a - va), (size_t)(b - a), t->file_at + s->offset + (a - s->vaddr), &err);
            }
            apply_edits(t, va, want, MG_PAGE, own_page(t, pi) ? delta : 0);
            l_looked++;
            if (!memcmp(want, have, MG_PAGE)) continue;
            for (k = 0; k < MG_PAGE; k++) {
                if (have[k] != want[k] && first == MG_PAGE) first = k;
                if (!have[k] && want[k]) zeros++;
            }
            l_differ++;
            if (said++ < 40)
                mg_warn("ld audit: %s+0x%x (page %u of the span, %s, filled %d, own %d): differs from byte %u on, %u bytes zero that are not",
                        lib->name, (unsigned)va, (unsigned)pi, t->prot[pi] == MG_PROT_RX ? "code" : "read-only data",
                        (int)bit(t->filled, pi), (int)own_page(t, pi), (unsigned)first, (unsigned)zeros);
        }
        looked += l_looked;
        differ += l_differ;
        mg_warn("ld audit: %s: %u pages with their access looked at, %u differ", lib->name, (unsigned)l_looked, (unsigned)l_differ);
    }
    mg_warn("ld audit: %d libraries filled as touched, %u pages looked at, %u differ", libs, (unsigned)looked, (unsigned)differ);
    free(want);
}

/* A file's or a socket's write is about to read an app's buffer: what of it is in a span not filled yet is filled. */
static MG_HOSTCB void before_system_read(const void *p, size_t size) { pages_in(p, size, false); }

void mg_ld_text_settle(void *p, size_t size) { pages_in(p, size, true); }

bool mg_ld_text_page_in(const void *p, size_t size) { return pages_in(p, size, false); }

/* A copy's pages per page of its span, whether given their access and whether the app's (a copy of a text filled as touched). */
static bool pages_new(mg_lib *lib, mg_ld_text *t)
{
    lib->text_seen = (u8 *)calloc(t->pages / 8 + 1, 1);
    lib->text_app = (u8 *)calloc(t->pages / 8 + 1, 1);
    return lib->text_seen && lib->text_app;
}

/* And its place in the fault handler's list gone with them (before its views go). */
static void pages_drop(mg_lib *lib)
{
    range_remove(lib);
    free(lib->text_seen);
    free(lib->text_app);
    lib->text_seen = lib->text_app = NULL;
}

bool mg_ld_text_fill_own(mg_lib *lib, const lib_source *src)
{
    mg_ld_text *t = lib->text;
    mg_addr delta = (mg_addr)lib->base - t->base0, end = 0;
    size_t g;
    int i;
    /* Its granules of its own in the span: the file's bytes, the patch's, its own addresses. */
    for (g = 0; g < t->granules; g++) {
        mg_addr va = t->tlo + g * G;
        if (!bit(t->own, g)) continue;
        if (!read_span(t, src, va, lib->base + va, G)) return false;
        apply_edits(t, va, lib->base + va, G, delta);
    }
    /* And its code past the span, read as its own already: the patch's bytes and its addresses over it. */
    for (i = 0; i < lib->phnum; i++) {
        const ElfW(Phdr) *p = &lib->phdr[i];
        if (p->p_type == PT_LOAD && (p->p_flags & PF_X) && p->p_vaddr + p->p_filesz > end) end = p->p_vaddr + p->p_filesz;
    }
    if (end > t->thi) apply_edits(t, t->thi, lib->base + t->thi, (size_t)(end - t->thi), delta);
    if (!protect_span(lib, t)) {
        mg_err("ld: shared library load refused: %s: could not set code page protections", lib->name);
        return false;
    }
    return true;
}

u64 mg_ld_text_span_committed(const mg_lib *lib)
{
    const mg_ld_text *t = lib->text;
    u64 n = 0;
    size_t g;
    if (!t) return 0;
    for (g = 0; g < t->granules; g++)
        if (bit(t->own, g)) n += G;
    return n;
}

/* ------------------------------------------------------------------ the first copy */

/* 32-bit ARM's patcher says each word it writes an address of the library's own into (arm/mg_patch.c). */
void mg_patch_abs(mg_lib *lib, u8 *at)
{
    if (lib->nabs == lib->abs_cap) {
        u32 cap = lib->abs_cap ? lib->abs_cap * 2 : 64;
        u8 **grown = (u8 **)realloc(lib->abs, cap * sizeof(*grown));
        if (!grown) {
            lib->abs_cap = (u32)-1;     /* (no record: no text is made of it) */
            return;
        }
        lib->abs = grown;
        lib->abs_cap = cap;
    }
    if (lib->abs_cap != (u32)-1) lib->abs[lib->nabs++] = at;
}

static int cmp_addr(const void *a, const void *b)
{
    mg_addr x = *(const mg_addr *)a, y = *(const mg_addr *)b;
    return x < y ? -1 : x > y;
}

/* Whether the library says it has text relocations (DT_TEXTREL, or DF_TEXTREL in DT_FLAGS): its code is written as it is relocated. */
static bool textrel(const mg_lib *lib)
{
    const ElfW(Dyn) *d;
    for (d = lib->dyn; d && d->d_tag != DT_NULL; d++)
        if (d->d_tag == DT_TEXTREL || (d->d_tag == DT_FLAGS && (d->d_val & DF_TEXTREL))) return true;
    return false;
}

/* The patch's bytes over the file's, in the library's code: compared a megabyte at a time, close runs taken as one. */
static bool record_edits(mg_ld_text *t, const mg_lib *lib, const lib_source *src)
{
    enum { PIECE = 1 << 20, CLOSE = 16 };
    u8 *buf = (u8 *)malloc(PIECE);
    size_t pool_cap = 0, pool_len = 0;
    u32 cap = 0;
    int i;
    if (!buf) return false;
    for (i = 0; i < lib->phnum; i++) {
        const ElfW(Phdr) *p = &lib->phdr[i];
        mg_addr done = 0;
        if (p->p_type != PT_LOAD || !(p->p_flags & PF_X)) continue;
        while (done < p->p_filesz) {
            size_t n = p->p_filesz - done > PIECE ? PIECE : (size_t)(p->p_filesz - done), k = 0;
            const u8 *mem = lib->base + p->p_vaddr + done;
            if (!mg_ld_src_read(src, p->p_offset + done, buf, n)) goto fail;
            while (k < n) {
                size_t start, end, gap;
                if (mem[k] == buf[k]) {
                    k++;
                    continue;
                }
                start = k;
                end = k + 1;
                /* (A run goes on over equal bytes up to CLOSE of them: a patched instruction is one run, not one per byte.) */
                for (gap = 0, k = end; k < n && gap < CLOSE; k++) {
                    if (mem[k] != buf[k]) {
                        end = k + 1;
                        gap = 0;
                    } else {
                        gap++;
                    }
                }
                k = end;
                if (t->nedits == cap) {
                    cap = cap ? cap * 2 : 256;
                    t->edits = (text_edit *)mg_realloc(t->edits, cap * sizeof(*t->edits));
                }
                if (pool_len + (end - start) > pool_cap) {
                    pool_cap = (pool_cap ? pool_cap * 2 : 4096) + (end - start);
                    t->pool = (u8 *)mg_realloc(t->pool, pool_cap);
                }
                t->edits[t->nedits].va = p->p_vaddr + done + start;
                t->edits[t->nedits].len = (u32)(end - start);
                t->edits[t->nedits].at = (u32)pool_len;
                memcpy(t->pool + pool_len, mem + start, end - start);
                pool_len += end - start;
                t->nedits++;
            }
            done += n;
        }
    }
    free(buf);
    return true;
fail:
    free(buf);
    return false;
}

/*
 * Tests: a text made while this is on has its second granule private to every copy, as 32-bit ARM's rewritten PLT makes
 * one, on any processor (where the views and a copy's own granules meet: protect_span).
 */
static volatile i32 g_test_own;
void mg_ld_text_test_own(bool on) { g_test_own = on ? 1 : 0; }

/* The first copy's patch and islands as a text keeps them: its traps, counts, edits, the words of addresses of its own. */
static mg_ld_text *text_record(mg_lib *lib, const lib_source *src, size_t map_size, size_t below, size_t isl)
{
    mg_ld_text *t = (mg_ld_text *)mg_alloc(sizeof(*t));
    mg_svc_site *s;
    u32 i, n = 0;
    int k;
    t->name = mg_strdup(lib->name);
    t->path = mg_strdup(src->path);
    t->crc = src->crc;
    t->keyed = src->keyed;
    t->file_size = src->size;
    t->env = mg_patch_env(lib);
    t->vmin = lib->vmin;
    t->vmax = lib->vmax;
    t->tlo = lib->tlo;
    t->thi = lib->thi;
    t->map_size = map_size;
    t->below = below;
    t->isl = isl;
    t->base0 = (mg_addr)lib->base;
    t->stats = lib->patch_stats;
    t->first_scope = mg_ld_scope();
    if (lib->packed) {
        t->npacked = (size_t)(lib->vmax / MG_PAGE) / 8 + 1;
        t->packed = (u8 *)mg_alloc(t->npacked);
        memcpy(t->packed, lib->packed, t->npacked);
    }
    t->pages = (size_t)((t->thi - t->tlo) / MG_PAGE);
    t->granules = (size_t)((t->thi - t->tlo) / G);
    t->prot = (u8 *)mg_alloc(t->pages);
    t->own = (u8 *)mg_alloc(t->granules / 8 + 1);
    for (k = 0; k < lib->phnum; k++) {
        const ElfW(Phdr) *p = &lib->phdr[k];
        mg_addr lo, hi, a;
        if (p->p_type != PT_LOAD || (p->p_flags & PF_W)) continue;
        t->segs = (text_seg *)mg_realloc(t->segs, (size_t)(t->nsegs + 1) * sizeof(*t->segs));
        t->segs[t->nsegs].vaddr = p->p_vaddr;
        t->segs[t->nsegs].filesz = p->p_filesz;
        t->segs[t->nsegs].memsz = p->p_memsz;
        t->segs[t->nsegs].offset = p->p_offset;
        t->nsegs++;
        lo = MG_ALIGN_DOWN(p->p_vaddr, MG_PAGE);
        hi = MG_ALIGN_UP(p->p_vaddr + p->p_memsz, MG_PAGE);
        for (a = lo; a < hi; a += MG_PAGE)
            if (a >= t->tlo && a < t->thi && t->prot[(a - t->tlo) / MG_PAGE] != MG_PROT_RX)
                t->prot[(a - t->tlo) / MG_PAGE] = (p->p_flags & PF_X) ? MG_PROT_RX : MG_PROT_R;
    }
    if (!record_edits(t, lib, src)) {
        text_free(t);
        return NULL;
    }
    /* The words of addresses of its own: in the image (the granule they are in its copies' own), or in an island. */
    for (i = 0; i < lib->nabs; i++) {
        u8 *w = lib->abs[i];
        if (w >= lib->base + lib->vmin && w + sizeof(mg_addr) <= lib->base + lib->vmax) {
            mg_addr va = (mg_addr)(w - lib->base);
            t->abs = (mg_addr *)mg_realloc(t->abs, (size_t)(t->nabs + 1) * sizeof(*t->abs));
            t->abs[t->nabs++] = va;
            if (va >= t->tlo && va < t->thi) bit_set(t->own, (size_t)((va - t->tlo) / G));
            continue;
        }
        for (k = 0; k < 2; k++) {
            if (!lib->island[k] || w < lib->island[k] || w + sizeof(mg_addr) > lib->island[k] + lib->island_patched[k]) continue;
            t->island_abs[k] = (u32 *)mg_realloc(t->island_abs[k], (size_t)(t->nisland_abs[k] + 1) * sizeof(u32));
            t->island_abs[k][t->nisland_abs[k]++] = (u32)(w - lib->island[k]);
            break;
        }
        if (k == 2) {
            mg_warn("ld: %s: the patch wrote an address of its own outside its image and islands: its copies keep their own", lib->name);
            text_free(t);
            return NULL;
        }
    }
    if (g_test_own && t->granules > 1) bit_set(t->own, 1);
    if (t->nabs) qsort(t->abs, t->nabs, sizeof(*t->abs), cmp_addr);
    for (k = 0; k < 2; k++) {
        t->island_len[k] = lib->island_patched[k];
        if (!t->island_len[k]) continue;
        t->island[k] = (u8 *)mg_alloc(t->island_len[k]);
        memcpy(t->island[k], lib->island[k], t->island_len[k]);
    }
    /* Its traps, by address from base: in the image, or in an island, which is as far from it in every copy. */
    for (s = lib->svc_sites; s; s = s->next) n++;
    t->svc = (mg_addr *)mg_alloc((n + 1) * sizeof(*t->svc));
    t->svc_reg = (i8 *)mg_alloc(n + 1);
    for (s = lib->svc_sites; s; s = s->next) {
        t->svc_reg[t->nsvc] = s->tp_reg;
        t->svc[t->nsvc++] = s->pc - (mg_addr)lib->base;
    }
    return t;
}

/* The section's pages of [off, off + n) of the span written from `from`, through a writable view a megabyte at a time. */
static bool section_write(mg_ld_text *t, u64 off, const u8 *from, size_t n)
{
    enum { PIECE = 1 << 20 };
    const u64 end = t->thi - t->tlo;
    while (n) {
        u64 at = off & ~(u64)(G - 1);
        size_t view = end - at < PIECE ? (size_t)(end - at) : PIECE, take = (size_t)(at + view - off) < n ? (size_t)(at + view - off) : n;
        void *base = NULL;
        u8 *w = (u8 *)mg_section_map(t->sec, at, view, true, &base);
        if (!w) return false;
        memcpy(w + (off - at), from, take);
        mg_section_unmap(base, view);
        off += take;
        from += take;
        n -= take;
    }
    return true;
}

/*
 * The first copy's span into the section, a run of its segments' pages at a time. A page of no segment's is not committed in
 * the copy (no access, as bionic leaves what lies between two segments) and stays zero in the section. A library linked for
 * 16 KB pages has three such pages between its read-only segment and its code: the NDK's libc++_shared.so since r27 has its
 * read-only data first, its code 16 KB further on. Its span read whole ended HŽPP at every start on x86_64 Windows (0.1.0.825),
 * where every text is filled whole: React Native's libfbjni.so needs it.
 */
static bool span_write(mg_ld_text *t, const u8 *span)
{
    size_t i = 0, e;
    while (i < t->pages) {
        if (!t->prot[i]) {
            i++;
            continue;
        }
        for (e = i + 1; e < t->pages && t->prot[e]; e++) { }
        if (!section_write(t, (u64)i * MG_PAGE, span + i * MG_PAGE, (e - i) * MG_PAGE)) return false;
        i = e;
    }
    return true;
}

static void own_free(u8 **own_bytes, size_t n)
{
    size_t g;
    if (!own_bytes) return;
    for (g = 0; g < n; g++) free(own_bytes[g]);
    free(own_bytes);
}

bool mg_ld_text_make(mg_lib *lib, const lib_source *src, size_t map_size, size_t below, size_t isl)
{
    static volatile i32 hooked;
    mg_ld_text *t;
    u8 *span = lib->base + lib->tlo, **own_bytes = NULL;
    size_t size = (size_t)(lib->thi - lib->tlo), g;
    mg_svc_site *s;
    const char *eager = NULL;
    int i, err = 0;
    bool pristine = false;
    /*
     * A library whose code its relocation writes (DT_TEXTREL), or one left as the file has it (32-bit ARM, its sites at
     * hardware breakpoints of this copy's), keeps its private copy, and its patch where it always was: after relocation.
     */
    if (textrel(lib)) return true;
#if MG_ARCH_ARM32
    if (mg_patch_lib_watched(lib)) return true;
#endif
    /* Patched where it is, before it is relocated (relocation writes nothing into its code, and the patch reads nothing relocation writes). */
    for (i = 0; i < lib->phnum; i++) {
        const ElfW(Phdr) *p = &lib->phdr[i];
        if (p->p_type == PT_LOAD && (p->p_flags & PF_X)) mg_patch_segment(lib, lib->base + p->p_vaddr, p->p_filesz);
    }
    lib->patched = true;
    lib->island_patched[0] = lib->island_used[0];
    lib->island_patched[1] = lib->island_used[1];
    lib->patch_stats = lib->stats;
    /* (A library left as the file has it, its sites at hardware breakpoints of this copy's, keeps its private copy: 32-bit ARM.) */
    for (s = lib->svc_sites; s; s = s->next)
        if (s->watched || s->use) pristine = true;
    if (pristine || textrel(lib) || lib->abs_cap == (u32)-1) return true;
    /* Filled as touched where it can be read again and nothing refuses it; else filled whole, and only worth it shared. */
    eager = !src->refill ? "its library cannot be read again (deflated in its APK)" : demand_refused(lib);
    if (eager && !src->keyed) return true;
    t = text_record(lib, src, map_size, below, isl);
    if (!t) return true;
    /* (A span whose every granule holds addresses of a copy's own, a small library's PLT: nothing in it to share or fill as touched.) */
    for (g = 0; g < t->granules && bit(t->own, g); g++) { }
    if (g == t->granules) {
        text_free(t);
        return true;
    }
    t->sec = mg_section_create_code(size);
    if (!eager) {
        t->file = mg_file_open(src->path, MG_O_READ, &err);
        t->file_at = src->file ? 0 : src->at;
        t->filled = (u8 *)calloc(t->pages / 8 + 1, 1);
        mg_lock_init(&t->lock);
        if (!t->file || !t->filled || !pages_new(lib, t) || !range_add(lib)) eager = "its file could not be opened again";
        else t->demand = true;
        if (eager) {
            pages_drop(lib);
            if (!src->keyed) {
                text_free(t);
                return true;
            }
        }
    }
    if (!t->sec || (!t->demand && !span_write(t, span))) {
        mg_warn("ld: %s: no section for its code (%u KB): a private copy of it", lib->name, (unsigned)(size >> 10));
        if (t->demand) pages_drop(lib);
        text_free(t);
        return true;
    }
    /*
     * Its granules of its own kept while the span is swapped: the views go where the span's reservation was, at once. (Their
     * segments' pages: one of none is not committed, and zero where the granule is committed again. Whatever made them its
     * own: 32-bit ARM's words of its own addresses, or the tests' mg_ld_text_test_own on a processor that has none.)
     */
    for (g = 0; g < t->granules && !bit(t->own, g); g++) { }
    if (g < t->granules) {
        own_bytes = (u8 **)mg_alloc(t->granules * sizeof(*own_bytes));
        for (g = 0; g < t->granules; g++) {
            size_t k;
            if (!bit(t->own, g)) continue;
            own_bytes[g] = (u8 *)mg_alloc(G);
            for (k = 0; k < G / MG_PAGE; k++)
                if (t->prot[g * (G / MG_PAGE) + k]) memcpy(own_bytes[g] + k * MG_PAGE, span + g * G + k * MG_PAGE, MG_PAGE);
        }
    }
    for (i = 0; i < lib->nparts && lib->parts[i].at != span; i++) { }
    if (i == lib->nparts) {
        own_free(own_bytes, t->granules);
        if (t->demand) pages_drop(lib);
        text_free(t);
        return true;
    }
    lib->text = t;
    mg_mem_release(span, size);
    lib->parts[i] = lib->parts[--lib->nparts];
    if (!map_span(lib, t, span)) {
        /* Taken meanwhile: its span again as its own, the patched bytes from the file and the edits, if it can still be had. */
        lib->text = NULL;
        if (t->demand) pages_drop(lib);
        mg_warn("ld: %s: the views of its code could not be put where its copy was: a private copy of it", lib->name);
        if (mg_mem_reserve_at(span, size) != span || !part_add(lib, span, size, false) || !mg_mem_commit(span, size, MG_PROT_RW) ||
            !read_span(t, src, t->tlo, span, size)) {
            mg_err("ld: %s: its code's addresses were taken by another allocation as it was being loaded", lib->name);
            own_free(own_bytes, t->granules);
            text_free(t);
            return false;
        }
        apply_edits(t, t->tlo, span, size, 0);
        own_free(own_bytes, t->granules);
        text_free(t);
        return true;
    }
    for (g = 0; own_bytes && g < t->granules; g++)
        if (own_bytes[g]) memcpy(span + g * G, own_bytes[g], G);
    own_free(own_bytes, t->granules);
    t->users = 1;
    if (!protect_span(lib, t)) {
        mg_err("ld: shared library load refused: %s: could not set code page protections", lib->name);
        /* map_library releases the views and the unregistered text. */
        return false;
    }
    lib->text_made = true;
    mg_lock_acquire(&g_texts_lock);
    t->next = g_texts;
    g_texts = t;
    mg_lock_release(&g_texts_lock);
    if (t->demand && !hooked && !mg_atomic_xchg(&hooked, 1)) mg_mem_set_before_system_read(before_system_read);
    if (t->demand)
        mg_info("ld: %s: %u KB of its code and read-only data in a section%s, filled as it is touched%s", lib->name, (unsigned)(size >> 10),
                t->keyed ? " its copies in other scopes share" : "",
                mg_ld_text_span_committed(lib) ? " (granules with addresses of each copy's own are private)" : "");
    else
        mg_info("ld: %s: %u KB of its code and read-only data in a section its copies in other scopes share, filled whole (%s)%s", lib->name,
                (unsigned)(size >> 10), eager, mg_ld_text_span_committed(lib) ? " (granules with addresses of each copy's own are private)" : "");
    return true;
}

/* ------------------------------------------------------------------ another copy */

void mg_ld_text_clone(mg_lib *lib)
{
    mg_ld_text *t = lib->text;
    mg_addr delta = (mg_addr)lib->base - t->base0;
    u32 i;
    int k;
    /* Its islands as the first copy's patch made them, the words of addresses of its own moved; relocation's stubs after them. */
    for (k = 0; k < 2; k++) {
        size_t len = t->island_len[k], commit = MG_ALIGN_UP(len, (size_t)MG_PAGE);
        if (!len || !lib->island[k]) continue;
        if (commit > lib->island_size[k] || !mg_mem_commit(lib->island[k], commit, MG_PROT_RW)) {
            mg_err("ld: %s: its island could not be made: its patched code will not work", lib->name);
            continue;
        }
        memcpy(lib->island[k], t->island[k], len);
        for (i = 0; i < t->nisland_abs[k]; i++) {
            mg_addr v;
            memcpy(&v, lib->island[k] + t->island_abs[k][i], sizeof(v));
            v += delta;
            memcpy(lib->island[k] + t->island_abs[k][i], &v, sizeof(v));
        }
        lib->island_committed[k] = commit;
        lib->island_used[k] = len;
        lib->island_patched[k] = len;
    }
    /* Its traps where the first copy's are in it (oldest last, as the patch pushed them). */
    for (i = t->nsvc; i-- > 0;) {
        mg_svc_site *s = (mg_svc_site *)mg_alloc(sizeof(*s));
        s->pc = t->svc[i] + (mg_addr)lib->base;
        s->watched = false;
        s->tp_reg = t->svc_reg[i];
        s->use = 0;
        s->use_offset = 0;
        s->next = lib->svc_sites;
        lib->svc_sites = s;
    }
    /* (Its pages of code it unpacks as it runs, which it walks when it has: x86/mg_patch_x86.c, mg_patch_unpacked.) */
    if (t->packed) {
        lib->packed = (u8 *)mg_alloc(t->npacked);
        memcpy(lib->packed, t->packed, t->npacked);
    }
    lib->stats = t->stats;
    lib->patch_stats = t->stats;
    lib->patched = true;
    mg_info("ld: %s: %u KB of text shared with scope %d's copy (%u KB of it filled so far), %u KB its own", lib->name,
            (unsigned)((t->thi - t->tlo - mg_ld_text_span_committed(lib)) >> 10), t->first_scope,
            (unsigned)((t->demand ? (u64)t->nfilled * MG_PAGE : (u64)(t->thi - t->tlo)) >> 10), (unsigned)(mg_ld_text_span_committed(lib) >> 10));
}

/* ------------------------------------------------------------------ the end */

void mg_ld_text_release(mg_lib *lib)
{
    mg_ld_text *t = lib->text;
    if (lib->text_seen) pages_drop(lib);
    parts_drop(lib, 0);
    free(lib->parts);
    lib->parts = NULL;
    lib->nparts = 0;
    lib->text = NULL;
    if (!t) return;
    mg_lock_acquire(&g_texts_lock);
    if (--t->users <= 0) {
        mg_ld_text **at;
        for (at = &g_texts; *at && *at != t; at = &(*at)->next) { }
        if (*at) *at = t->next;
    } else {
        t = NULL;
    }
    mg_lock_release(&g_texts_lock);
    text_free(t);
}

/* ------------------------------------------------------------------ what is said of them */

bool mg_ld_text_info_of(const mg_lib *lib, mg_ld_text_info *out)
{
    const mg_ld_text *t = lib->text;
    memset(out, 0, sizeof(*out));
    if (!t) return false;
    out->bytes = t->thi - t->tlo;
    out->own = mg_ld_text_span_committed(lib);
    out->users = t->users;
    out->first_scope = t->first_scope;
    out->shared = !lib->text_made;
    out->demand = t->demand;
    out->filled = t->demand ? (u64)t->nfilled * MG_PAGE : out->bytes;
    return true;
}

void mg_ld_text_totals(u64 *bytes, u64 *filled, u64 *shared)
{
    mg_ld_text *t;
    *bytes = *filled = *shared = 0;
    mg_lock_acquire(&g_texts_lock);
    for (t = g_texts; t; t = t->next) {
        u64 span = t->thi - t->tlo;
        *bytes += span;
        *filled += t->demand ? (u64)t->nfilled * MG_PAGE : span;
        if (t->users > 1) *shared += (u64)(t->users - 1) * span;
    }
    mg_lock_release(&g_texts_lock);
}

bool mg_ld_text_describe(char *out, size_t cap)
{
    enum { MOST = 8 };
    const mg_ld_text *best[MOST];
    mg_ld_text *t;
    size_t n = 0, used = 0, i, k;
    out[0] = 0;
    mg_lock_acquire(&g_texts_lock);
    for (t = g_texts; t; t = t->next) {
        u64 span = t->thi - t->tlo;
        for (i = 0; i < n && best[i]->thi - best[i]->tlo >= span; i++) { }
        if (i >= MOST) continue;
        if (n < MOST) n++;
        for (k = n - 1; k > i; k--) best[k] = best[k - 1];
        best[i] = t;
    }
    for (i = 0; i < n && used + 80 < cap; i++) {
        const mg_ld_text *b = best[i];
        u64 span = b->thi - b->tlo, filled = b->demand ? (u64)b->nfilled * MG_PAGE : span;
        used += (size_t)snprintf(out + used, cap - used, "%s%s %u KB of %u KB filled%s, %d cop%s", i ? "; " : "", b->name,
                                 (unsigned)(filled >> 10), (unsigned)(span >> 10), b->demand ? " as touched" : "", b->users,
                                 b->users == 1 ? "y" : "ies");
        if (b->failures) used += (size_t)snprintf(out + used, cap - used, " (%d pages could not be read)", (int)b->failures);
    }
    mg_lock_release(&g_texts_lock);
    return n > 0;
}

/* ------------------------------------------------------------------ a fault not taken, said */

/* The copy whose span holds `a`, as the loader's list of libraries has it (not the fault handler's): NULL where none's does. */
static mg_lib *copy_at(mg_addr a)
{
    mg_lib *l;
    for (l = mg_ld_first_lib(); l; l = l->next)
        if (l->text && a >= (mg_addr)(l->base + l->tlo) && a < (mg_addr)(l->base + l->thi)) return l;
    return NULL;
}

/* One address's part of mg_ld_text_explain: what the list and the copy say of its page. */
static size_t explain_one(const char *what, mg_addr a, char *out, size_t cap)
{
    mg_lib *l = copy_at(a), *listed;
    i32 from = 0, i, n = g_nranges;
    size_t used = 0;
    mg_addr lo = 0, hi = 0;
    listed = range_next(a, a + 1, &from);
    for (i = 0; i < n && listed; i++)
        if (g_ranges[i].lib == listed && g_ranges[i].hi) {
            lo = g_ranges[i].lo;
            hi = g_ranges[i].hi;
        }
    if (!l && !listed) return 0;
#define SAY(...) (used += (size_t)snprintf(out + used, used < cap ? cap - used : 0, __VA_ARGS__), used = used < cap ? used : cap)
    if (l) {
        const mg_ld_text *t = l->text;
        size_t pi = (size_t)((a - (mg_addr)(l->base + t->tlo)) / MG_PAGE);
        bool committed = false;
        int prot = -2;
        bool state = mg_mem_page_state((const void *)(l->base + t->tlo + (mg_addr)pi * MG_PAGE), &committed, &prot);
        SAY("\n  ld: %s %llx is %s+0x%llx, in the code its copies share (scope %d's copy, base %p, its span %p..%p; the text %s, %d copies, "
            "%u KB of %u KB filled, %d pages not read)", what, (unsigned long long)a, l->name, (unsigned long long)(a - (mg_addr)l->base),
            l->service_scope, (void *)l->base, (void *)(l->base + t->tlo), (void *)(l->base + t->thi),
            t->demand ? "filled as touched" : "filled whole", t->users,
            (unsigned)((t->demand ? (u64)t->nfilled * MG_PAGE : (u64)(t->thi - t->tlo)) >> 10),
            (unsigned)((t->thi - t->tlo) >> 10), (int)t->failures);
        SAY("; its page %u: access %s, %s, %s in this copy, %s by the app, %s", (unsigned)pi,
            t->prot[pi] == MG_PROT_RX ? "RX" : t->prot[pi] == MG_PROT_R ? "R" : "none (no segment's)",
            !t->demand || bit(t->own, (size_t)((mg_addr)pi * MG_PAGE / G)) || (t->filled && bit(t->filled, pi)) ? "filled" : "not filled",
            l->text_seen ? (bit(l->text_seen, pi) ? "given it" : "not given it") : "given it when mapped",
            l->text_app && bit(l->text_app, pi) ? "taken over" : "not taken over",
            bit(t->own, (size_t)((mg_addr)pi * MG_PAGE / G)) ? "in a granule of the copy's own" : "in the text's views");
        if (state) SAY("; the host says it is %s, access %d", committed ? "committed" : "not committed", prot);
    }
    if (listed == l && l) SAY("; the fault handler's list has this copy there");
    else if (listed) SAY("; the fault handler's list has %s's copy of scope %d there (%p..%p), not this one", listed->name, listed->service_scope,
                         (void *)lo, (void *)hi);
    else SAY("; the fault handler's list has no copy there");
    if (g_declined_at && MG_ALIGN_DOWN(g_declined_at, (mg_addr)MG_PAGE) == MG_ALIGN_DOWN(a, (mg_addr)MG_PAGE))
        SAY("; its last fault there not taken: %s%s", g_declined_r == 0 ? "not the loader's (no segment's page, or the app's)"
                                                    : g_declined_r < 0 ? "its bytes could not be read or given their access"
                                                    : g_declined_prot >= -1 ? "given its access already, which does not allow the access"
                                                                            : "given its access already, an access its segment does not allow",
            g_declined_twice ? " (a second fault running at it)" : "");
#undef SAY
    return used;
}

size_t mg_ld_text_explain(mg_addr address, mg_addr pc, bool write, bool exec, char *out, size_t cap)
{
    size_t n;
    if (!cap) return 0;
    out[0] = 0;
    n = explain_one("the address", address, out, cap);
    if (pc && MG_ALIGN_DOWN(pc, (mg_addr)MG_PAGE) != MG_ALIGN_DOWN(address, (mg_addr)MG_PAGE)) n += explain_one("the pc", pc, out + n, cap - n);
    if (n && n + 80 < cap)
        n += (size_t)snprintf(out + n, cap - n, "; the host said a %s, the address %s the pc", write ? "write" : exec ? "fetch" : "read",
                              address == pc ? "is" : "is not");
    return n < cap ? n : cap - 1;
}
