#include <stdio.h>
#include <string.h>

#include "../../include/megler.h"
#include "../../src/dvm/mg_dvm.h"
#include "../../src/drivers/mg_java_gfx.h"
#include "../../src/host/mg_host.h"
#include "../../src/mg_core.h"
#include "../mg_gfx_standin.h"

static int checks;
static int failures;

#define CHECK(expression) do { \
    checks++; \
    if (!(expression)) { \
        failures++; \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expression); \
    } \
} while (0)

#define CHECK_HEX(expression, expected) do { \
    u32 got_ = (u32)(expression); \
    u32 expected_ = (u32)(expected); \
    checks++; \
    if (got_ != expected_) { \
        failures++; \
        fprintf(stderr, "FAIL %s:%d: %s = %08x, expected %08x\n", __FILE__, __LINE__, #expression, got_, expected_); \
    } \
} while (0)

static mg_jvalue J(i64 value)
{
    mg_jvalue result;
    memset(&result, 0, sizeof(result));
    result.j = value;
    return result;
}

static mg_jvalue I(i32 value)
{
    mg_jvalue result;
    memset(&result, 0, sizeof(result));
    result.i = value;
    return result;
}

static mg_jvalue F(float value)
{
    mg_jvalue result;
    memset(&result, 0, sizeof(result));
    result.f = value;
    return result;
}

static mg_jvalue L(mg_jobj *value)
{
    mg_jvalue result;
    memset(&result, 0, sizeof(result));
    result.l = value;
    return result;
}

static mg_jvalue call(const char *name, int count, ...)
{
    const mg_jhle *entry;
    mg_jvalue args[16];
    mg_jcall call_state;
    va_list ap;
    int i;

    memset(&call_state, 0, sizeof(call_state));
    memset(args, 0, sizeof(args));
    va_start(ap, count);
    for (i = 0; i < count && i < 16; i++) args[i] = va_arg(ap, mg_jvalue);
    va_end(ap);
    for (entry = mg_java_gfx_natives(); entry->cls; entry++)
        if (strcmp(entry->name, name) == 0) break;
    if (!entry->cls) {
        failures++;
        fprintf(stderr, "No megler.Gfx native named %s\n", name);
        return call_state.ret;
    }
    call_state.name = entry->name;
    call_state.sig = entry->sig;
    call_state.args = args;
    entry->fn(&call_state);
    return call_state.ret;
}

enum {
    P_COLOR, P_STYLE, P_STROKE, P_FLAGS, P_CAP, P_JOIN, P_TEXTSIZE, P_ALIGN,
    P_MITER, P_SHADOW_RADIUS, P_SHADOW_DX, P_SHADOW_DY, P_SHADOW_COLOR,
    P_SCALE_X, P_SKEW_X, P_LETTER_SPACING, P_XFER, P_FILTER_COLOR,
    P_FILTER_MODE, P_ALPHA, P_BLUR, P_BLURSTYLE, P_COUNT
};

enum { RN_IDENTITY = 1, RN_CLIP_BOUNDS = 2, RN_LAYER = 16, RN_LAYER_PAINT = 32 };

static mg_jobj *paint(u32 color)
{
    mg_jobj *array = mg_dvm_new_array("[I", P_COUNT);
    i32 *values = (i32 *)array->u.arr.data;
    values[P_COLOR] = (i32)color;
    values[P_TEXTSIZE] = (i32)mg_fb(12);
    values[P_MITER] = (i32)mg_fb(4);
    values[P_SCALE_X] = (i32)mg_fb(1);
    values[P_XFER] = 3;
    values[P_FILTER_MODE] = -1;
    values[P_ALPHA] = 255;
    return array;
}

static u32 pixel(i64 bitmap, int x, int y)
{
    mg_java_gfx_bitmap info;
    if (!mg_java_gfx_bitmap_info(bitmap, &info) || x < 0 || y < 0 || x >= info.width || y >= info.height) return 0xDEADBEEFu;
    return mg_rd32((const u8 *)info.pixels + (size_t)y * (size_t)info.stride + 4u * (size_t)x);
}

static int covered_pixels(i64 bitmap)
{
    mg_java_gfx_bitmap info;
    int x, y, count = 0;
    if (!mg_java_gfx_bitmap_info(bitmap, &info)) return -1;
    for (y = 0; y < info.height; y++)
        for (x = 0; x < info.width; x++)
            if (pixel(bitmap, x, y) >> 24) count++;
    return count;
}

static int no_pending_exception(void)
{
    char text[256];
    if (!mg_dvm_pending()) return 1;
    mg_dvm_describe_pending(text, sizeof(text));
    mg_dvm_clear_pending();
    fprintf(stderr, "Unexpected DVM exception: %s\n", text);
    return 0;
}

int main(void)
{
    const u32 seed = 0xFF123456u, original_filter = 0x804080C0u;
    u32 filter, premultiplied;
    float node_values[20] = { 0 };
    i32 node_flags[5] = { RN_IDENTITY | RN_CLIP_BOUNDS | RN_LAYER | RN_LAYER_PAINT, 0, 255, 0, 0 };
    i64 node, recording, bitmap, canvas;
    mg_jobj *layer_paint, *float_array, *int_array;

    if (!mg_core_init() || !mg_dvm_start(NULL, 0)) {
        fputs("Could not initialize the core or Dalvik runtime.\n", stderr);
        return 1;
    }
    mg_java_gfx_set_host(mg_gfx_standin());
    call("auroraSeed", 1, I((i32)seed));
    filter = original_filter;
    premultiplied = (filter & 0xFF000000u)
            | ((((filter >> 16) & 0xFFu) * ((filter >> 24) & 0xFFu) + 127u) / 255u << 16)
            | ((((filter >> 8) & 0xFFu) * ((filter >> 24) & 0xFFu) + 127u) / 255u << 8)
            | (((filter & 0xFFu) * ((filter >> 24) & 0xFFu) + 127u) / 255u);

    node = call("rnNew", 0).j;
    recording = call("cvRecord", 2, I(4), I(4)).j;
    call("cvDrawRect", 7, J(recording), F(0), F(0), F(4), F(4), L(paint(0xFFFFFFFFu)), J(0));
    call("rnEnd", 2, J(node), J(recording));
    call("cvFree", 1, J(recording));

    node_values[2] = node_values[3] = 4;
    node_values[4] = node_values[8] = 1;
    node_values[10] = 1;
    layer_paint = paint(0xFF000000u);
    ((i32 *)layer_paint->u.arr.data)[P_FILTER_COLOR] = (i32)filter;
    ((i32 *)layer_paint->u.arr.data)[P_FILTER_MODE] = 5;
    float_array = mg_dvm_new_array("[F", 20);
    int_array = mg_dvm_new_array("[I", 5);
    memcpy(float_array->u.arr.data, node_values, sizeof(node_values));
    memcpy(int_array->u.arr.data, node_flags, sizeof(node_flags));
    call("rnSet", 5, J(node), L(float_array), L(int_array), L(NULL), L(layer_paint));

    bitmap = call("bmNew", 2, I(4), I(4)).j;
    canvas = call("cvNew", 1, J(bitmap)).j;
    call("cvDrawNode", 2, J(canvas), J(node));
    CHECK(filter == original_filter);
    CHECK_HEX(pixel(bitmap, 1, 1), premultiplied);
    CHECK_HEX(call("bmGetPixel", 3, J(bitmap), I(1), I(1)).i, 0x804080BFu);
    CHECK(covered_pixels(bitmap) == 16);
    CHECK(no_pending_exception());

    call("cvDrawColor", 3, J(canvas), I((i32)0xFF000000u), I(3));
    CHECK_HEX(pixel(bitmap, 1, 1), 0xFF000000u);
    call("cvDrawRect", 7, J(canvas), F(0), F(0), F(4), F(4), L(paint(0xFF000000u)), J(0));
    CHECK_HEX(call("bmGetPixel", 3, J(bitmap), I(1), I(1)).i, 0xFF000000u);

    call("cvFree", 1, J(canvas));
    call("bmFree", 1, J(bitmap));
    call("rnFree", 1, J(node));
    call("auroraSeed", 1, I(0));
    mg_java_gfx_set_host(NULL);
    fprintf(stderr, "Compose graphics-layer pixel test: %d checks, %d failures.\n", checks, failures);
    return failures != 0 || checks == 0;
}
