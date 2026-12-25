#include <stdlib.h>
static void *test_malloc(size_t size);
#define malloc test_malloc
#include "../../src/drivers/mg_java_media.c"
#undef malloc
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>

static bool fail_allocation;
static bool fail_malloc;
static int warnings;
static const i16 pcm[] = { 1, 2, 3, 4 };

void *mg_try_alloc(size_t n) { return fail_allocation ? NULL : calloc(1, n); }
void *mg_alloc(size_t n) { return calloc(1, n); }
void *mg_realloc(void *ptr, size_t n) { return realloc(ptr, n); }
static void *test_malloc(size_t n) { return fail_malloc ? NULL : malloc(n); }
void mg_lock_init(mg_lock *lock) { (void)lock; }
void mg_lock_acquire(mg_lock *lock) { (void)lock; }
void mg_lock_release(mg_lock *lock) { (void)lock; }
void mg_xaac_drc_default(mg_xaac_drc *drc) { memset(drc, 0, sizeof(*drc)); }
bool mg_xaac_takes(u32 aot) { return aot == 2; }
u32 mg_xaac_object_type(const u8 *asc, size_t n) { (void)asc; (void)n; return 2; }
mg_xaac *mg_xaac_open(const u8 *asc, size_t n, const mg_xaac_drc *drc)
{
    (void)asc; (void)n; (void)drc; return (mg_xaac *)&warnings;
}
void mg_xaac_close(mg_xaac *x) { (void)x; }
void mg_log(int level, const char *fmt, ...) { (void)level; (void)fmt; warnings++; }
const i16 *mg_xaac_decode(mg_xaac *x, const u8 *unit, size_t n, i32 *frames)
{
    (void)x; (void)unit; (void)n;
    *frames = 2;
    return pcm;
}
i32 mg_xaac_rate(const mg_xaac *x) { (void)x; return 48000; }
i32 mg_xaac_channels(const mg_xaac *x) { (void)x; return 2; }

int main(void)
{
    mg_mcodec c = { 0 };
    size_t bytes = 0;
    i64 info[3] = {0};
    mg_mcodec *created;
    const u8 *csd[3] = { NULL, NULL, NULL };
    const size_t csd_size[3] = { 0, 0, 0 };
    assert(mg_mcodec_supported("audio/mp4a-latm"));
    assert(!mg_mcodec_supported("video/avc"));
    created = mg_mcodec_create("audio/mp4a-latm");
    assert(created);
    assert(mg_mcodec_configure(created, 0, 0, 48000, 2, csd, csd_size) && created->xaac);
    xaac_close(created);
    free(created->asc.d);
    free(created);
    assert(!mg_mcodec_create("video/avc"));
    c.pcm_tail = &c.pcm;
    xaac_push(&c, NULL, 0, 123);
    assert(!c.decode_failed && c.pcm && c.pcm->frames == 2);
    assert(!memcmp(c.pcm->samples, pcm, sizeof(pcm)));
    fail_malloc = true;
    assert(!mg_mcodec_next_pcm(&c, info, &bytes) && bytes == sizeof(pcm));
    assert(!c.pcm);
    fail_malloc = false;
    fail_allocation = true;
    xaac_push(&c, NULL, 0, 456);
    assert(c.decode_failed && warnings && !c.pcm);
    puts("xHE-AAC PCM queue failure checks passed");
    return 0;
}
