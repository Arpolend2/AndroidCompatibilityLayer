/*
 * A stand-in for the shell's drawing (megler_gfx_host), for tests: portable C
 * that draws straight into the bitmaps' memory and gives the same pixels on
 * every machine. It is not a renderer to look at: mg_gfx_standin.c says what
 * it leaves out and what it draws in place of the real thing (text is boxes).
 */
#ifndef MG_GFX_STANDIN_H
#define MG_GFX_STANDIN_H

#include "../include/megler.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * A shader of a shell's own that draws through the stand-in (the BB10 player's gradients, app/bb10/gfx.c): what its
 * shader functions return in place of the stand-in's, this at its start. `color` is the colour the stand-in's own rules
 * give it (a gradient's first colour, premultiplied), for a call that takes one colour; `at` is its colour, premultiplied,
 * at a point of the drawing's coordinates (where the canvas's matrix takes the pixel's centre from), which every pixel a
 * call paints gets -- the paint's alpha, its colour filter and the layers' alpha applied over it as over `color`.
 * `same_along_x`: the colour does not change along the drawing's x (a vertical gradient), so that a row of a canvas
 * without a turn is one colour. The stand-in's own shaders have `at` NULL.
 */
typedef struct mg_gfx_standin_shader {
    uint32_t color;
    uint32_t (*at)(const struct mg_gfx_standin_shader *self, double x, double y);
    bool same_along_x;
    /* Optional, NULL for none: the colours of n points along a line, (x + i dx, y + i dy) for i from 0, into out -- a row of
       pixels in one call, as at() would give each. */
    void (*span)(const struct mg_gfx_standin_shader *self, double x, double y, double dx, double dy, int n, uint32_t *out);
} mg_gfx_standin_shader;

/*
 * Fills of a whole canvas left to write until a drawing needs the pixels, or flush (the contract's point for reading the
 * memory), and not written at all where an opaque picture covers them: off unless a shell asks; one for all canvases.
 */
void mg_gfx_standin_defer_fills(bool on);

/* The host, every function of it filled in but `present`; `user` is not used. */
const megler_gfx_host *mg_gfx_standin(void);

/*
 * The memory a canvas of the stand-in's draws into, which always holds its picture: for a test that shows a canvas's
 * picture as a shell with megler_gfx_host.present would, from the canvas and not from a flushed bitmap.
 */
bool mg_gfx_standin_pixels(void *canvas, const void **pixels, int *width, int *height, int *stride);

/*
 * A bitmap of the layer's (B, G, R, A premultiplied, top row first) as a
 * 24-bit BMP file any viewer opens, the colours un-premultiplied and the
 * alpha left out. False when the file cannot be written.
 */
bool mg_gfx_write_bmp(const char *host_path, const void *pixels, int width, int height, int stride);

#ifdef __cplusplus
}
#endif

#endif
