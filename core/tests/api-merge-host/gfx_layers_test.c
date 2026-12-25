#include <assert.h>
#include <stdlib.h>

#include "../mg_gfx_standin.c"

void *mg_alloc(size_t n) { void *p = calloc(1, n); assert(p); return p; }
void *mg_realloc(void *old, size_t n) { void *p = realloc(old, n); assert(p); return p; }

int main(void)
{
    unsigned char pixels[16 * 16 * 4] = { 0 };
    const float bounds[] = { 1, 3, 10, 12 };
    scanvas *canvas = s_canvas_new(NULL, pixels, 16, 16, 16 * 4);
    sclip *clip = calloc(1, sizeof(*clip));
    assert(canvas && clip);
    clip->refs = 1;
    clip->pixels = malloc(4);
    assert(clip->pixels);
    canvas->st[0].path_clip = clip;
    s_save_layer(NULL, canvas, bounds, 128, MEGLER_GFX_BLEND_SRC_OVER);
    s_save(NULL, canvas);
    s_save_layer(NULL, canvas, bounds, 128, MEGLER_GFX_BLEND_SRC_OVER);
    s_canvas_free(NULL, canvas);
    return 0;
}
