#include "../../src/drivers/mg_java_media.c"
#include <assert.h>
#include <stdio.h>

typedef struct {
    size_t count;
    size_t size[4];
    u8 first[4];
} captured;

static int warnings;

void mg_log(int level, const char *fmt, ...) { (void)level; (void)fmt; warnings++; }

static void capture(mg_mcodec *c, const u8 *nal, size_t n, void *arg)
{
    captured *out = arg;
    (void)c;
    assert(out->count < 4 && n);
    out->size[out->count] = n;
    out->first[out->count++] = nal[0];
}

int main(void)
{
    mg_mcodec c = {0};
    captured out = {0};
    const u8 avcc[] = {1, 0x64, 0, 0x1f, 0xfd, 0xe1, 0, 1, 0x67, 1, 0, 1, 0x68};
    const u8 two[] = {0, 2, 0x65, 0x88, 0, 1, 0x41};
    const u8 invalid[] = {0, 1, 0x65, 0, 3, 0x41};
    const u8 annex[] = {0, 0, 0, 1, 0x65, 0, 0, 0, 1, 0x67};
    const u8 one[] = {2, 0x65, 0x88, 1, 0x41};
    u8 hvcc[23] = {1};

    c.kind = MEGLER_CODEC_H264;
    assert(each_record_nal(&c, avcc, sizeof(avcc), capture, &out));
    assert(c.nal_length_size == 2 && out.count == 2 && out.first[0] == 0x67 && out.first[1] == 0x68);
    memset(&out, 0, sizeof(out));
    each_nal(&c, two, sizeof(two), capture, &out);
    assert(out.count == 2 && out.size[0] == 2 && out.first[0] == 0x65 && out.first[1] == 0x41);
    memset(&out, 0, sizeof(out));
    each_nal(&c, invalid, sizeof(invalid), capture, &out);
    assert(out.count == 0 && warnings);

    c.nal_length_size = 4;
    each_nal(&c, annex, sizeof(annex), capture, &out);
    assert(out.count == 2 && out.size[0] == 1 && out.first[0] == 0x65 && out.first[1] == 0x67);
    c.kind = MEGLER_CODEC_H265;
    memset(&out, 0, sizeof(out));
    assert(each_record_nal(&c, hvcc, sizeof(hvcc), capture, &out));
    assert(c.nal_length_size == 1);
    each_nal(&c, one, sizeof(one), capture, &out);
    assert(out.count == 2 && out.size[0] == 2 && out.first[1] == 0x41);
    puts("Media NAL format checks passed");
    return 0;
}
