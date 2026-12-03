#include "../../src/drivers/mg_java_media.c"

#include <stdarg.h>
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

static u64 clock_values[8];
static int clock_index, logs;
static char last_log[256];

u64 mg_time_monotonic_ns(void) { return clock_values[clock_index++]; }
void mg_log(int level, const char *fmt, ...)
{
    va_list ap;
    (void)level;
    va_start(ap, fmt);
    vsnprintf(last_log, sizeof(last_log), fmt, ap);
    va_end(ap);
    logs++;
}

int main(void)
{
    u8 y[] = {81, 81, 81, 81}, uv[] = {90, 240}, out[16], rgba[] = {10, 20, 30, 40};
    const u8 black[] = {0, 0, 0, 255, 0, 0, 0, 255, 0, 0, 0, 255};
    megler_codec_picture p = {0};
    CHECK(!mg_java_media_video_draw_active());
    mg_java_media_video_draw_begin();
    mg_java_media_video_draw_begin();
    CHECK(mg_java_media_video_draw_active());
    mg_java_media_video_draw_end();
    CHECK(mg_java_media_video_draw_active());
    mg_java_media_video_draw_end();
    CHECK(!mg_java_media_video_draw_active());
    p.format = MEGLER_CODEC_NV12;
    p.width = p.height = p.stride = p.chroma_stride = 2;
    p.data = y;
    p.chroma = uv;
    p.matrix = MEGLER_CODEC_BT601;
    clock_values[0] = 1000000000ull; clock_values[1] = 1001000000ull;
    clock_values[2] = 2000000000ull; clock_values[3] = 2002000000ull;
    clock_values[4] = 4001000000ull; clock_values[5] = 4004000000ull;
    CHECK(mg_mcodec_render(&p, out, 2, 2, 8));
    CHECK(out[2] >= 253 && out[1] <= 2 && out[0] <= 2 && out[3] == 255);
    CHECK(out[7] == 255 && out[11] == 255 && out[15] == 255);
    CHECK(logs == 1 && !strcmp(last_log, "ACL codec: nv12 performance: interval_ms=0 frames=1 width=2 height=2 convert_us=1000 convert_max_us=1000"));
    CHECK(mg_mcodec_render(&p, out, 2, 2, 8) && logs == 1);
    CHECK(mg_mcodec_render(&p, out, 2, 2, 8));
    CHECK(logs == 2 && !strcmp(last_log, "ACL codec: nv12 performance: interval_ms=3003 frames=2 width=2 height=2 convert_us=5000 convert_max_us=3000"));
    p.format = MEGLER_CODEC_RGBA;
    p.width = p.height = 1;
    p.stride = 4;
    p.data = rgba;
    CHECK(mg_mcodec_render(&p, out, 1, 1, 4) && logs == 2 && clock_index == 6);
    CHECK(out[0] == 30 && out[1] == 20 && out[2] == 10 && out[3] == 255);
    p.format = MEGLER_CODEC_BGRA;
    memset(out, 0, sizeof(out));
    out[3] = out[7] = out[11] = out[15] = 255;
    CHECK(mg_mcodec_render(&p, out, 2, 2, 8));
    CHECK(out[0] == 10 && out[1] == 20 && out[2] == 30 && out[3] == 255);
    CHECK(!memcmp(out + 4, black, sizeof(black)));
    memset(&t_nv12_performance, 0, sizeof(t_nv12_performance));
    logs = 0;
    nv12_performance(0, 10000000ull, 2, 2);
    CHECK(logs == 1 && t_nv12_performance.slow == 0);
    nv12_performance(3010000000ull, 3020000001ull, 2, 2);
    CHECK(logs == 3 && !strcmp(last_log, "ACL codec: nv12 slow: interval_ms=3010 frames=1 slow=1"));
    CHECK(t_nv12_performance.slow == 0);
    puts("NV12 performance timing: OK");
    return 0;
}
