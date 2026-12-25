/*
 * The app's window on the device's screen: the PlayerActivity's SurfaceView, written through ANativeWindow (Android 2.3
 * and later). Its buffers have the size the app draws at, which may be less than the view's (a profile's resolution
 * scale): the system's compositor stretches them to the view.
 *
 * Two kinds of picture come: a host Bitmap's (droid_gfx.c's present, rows of RGBA as the window's buffers have them,
 * copied as they are) and the core's own memory (present_pixels, rows of BGRA, swizzled on the way). Either way only the
 * part that changed is copied, unless the system says the buffer lost what it had.
 */
#include "droid_shell.h"

#include <android/native_window_jni.h>
#include <stdlib.h>
#include <string.h>

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static ANativeWindow *g_window;
static int g_width, g_height;          /* what the app draws at */
static int g_geometry_w, g_geometry_h; /* what the window's buffers were last given */
/* The last picture of the core's memory (present_pixels), kept to show again when the surface is made again. */
static uint8_t *g_last;
static int g_last_w, g_last_h;
/* Or the canvas whose host Bitmap holds it (droid_gfx.c). */
static void *g_last_canvas;

void droid_swizzle_rows(void *to, int to_stride, const void *from, int from_stride, int width, int height)
{
    int y;
    for (y = 0; y < height; y++) {
        const uint32_t *s = (const uint32_t *)((const uint8_t *)from + (size_t)y * from_stride);
        uint32_t *d = (uint32_t *)((uint8_t *)to + (size_t)y * to_stride);
        int x;
        /* (Bytes 0 and 2 change places: B, G, R, A to R, G, B, A and back.) */
        for (x = 0; x < width; x++) {
            uint32_t p = s[x];
            d[x] = (p & 0xff00ff00u) | ((p >> 16) & 0xffu) | ((p & 0xffu) << 16);
        }
    }
}

/* With g_lock held: the window's buffers at the app's size, RGBX (the picture is opaque: where nothing was drawn, black). */
static bool geometry(void)
{
    if (!g_window || g_width <= 0 || g_height <= 0) return false;
    if (g_geometry_w != g_width || g_geometry_h != g_height) {
        if (ANativeWindow_setBuffersGeometry(g_window, g_width, g_height, WINDOW_FORMAT_RGBX_8888) != 0) return false;
        g_geometry_w = g_width;
        g_geometry_h = g_height;
    }
    return true;
}

/* With g_lock held: copies a part of a picture into the next buffer and posts it. `swizzle`: the picture is BGRA. */
static bool post(const void *pixels, int width, int height, int stride, int x, int y, int pw, int ph, bool swizzle)
{
    ANativeWindow_Buffer b;
    ARect dirty;
    int w, h;
    if (!geometry()) return false;
    if (x < 0) { pw += x; x = 0; }
    if (y < 0) { ph += y; y = 0; }
    if (x + pw > width) pw = width - x;
    if (y + ph > height) ph = height - y;
    if (pw <= 0 || ph <= 0) return true;
    dirty.left = x;
    dirty.top = y;
    dirty.right = x + pw;
    dirty.bottom = y + ph;
    if (ANativeWindow_lock(g_window, &b, &dirty) != 0) return false;
    /* (The system may have widened the part: the buffer it gives keeps less than the last one had.) */
    w = b.width < width ? b.width : width;
    h = b.height < height ? b.height : height;
    if (dirty.left < 0) dirty.left = 0;
    if (dirty.top < 0) dirty.top = 0;
    if (dirty.right > w) dirty.right = w;
    if (dirty.bottom > h) dirty.bottom = h;
    if (dirty.right > dirty.left && dirty.bottom > dirty.top) {
        const uint8_t *from = (const uint8_t *)pixels + (size_t)dirty.top * stride + (size_t)dirty.left * 4;
        uint8_t *to = (uint8_t *)b.bits + ((size_t)dirty.top * b.stride + dirty.left) * 4;
        int rows = dirty.bottom - dirty.top, cols = dirty.right - dirty.left, r;
        if (swizzle) droid_swizzle_rows(to, b.stride * 4, from, stride, cols, rows);
        else
            for (r = 0; r < rows; r++) memcpy(to + (size_t)r * b.stride * 4, from + (size_t)r * stride, (size_t)cols * 4);
    }
    ANativeWindow_unlockAndPost(g_window);
    return true;
}

void droid_window_set(JNIEnv *env, jobject surface)
{
    ANativeWindow *w = ANativeWindow_fromSurface(env, surface);
    void *canvas;
    pthread_mutex_lock(&g_lock);
    if (g_window) ANativeWindow_release(g_window);
    g_window = w;
    g_geometry_w = g_geometry_h = 0;
    if (g_last && g_last_w == g_width && g_last_h == g_height) post(g_last, g_last_w, g_last_h, g_last_w * 4, 0, 0, g_last_w, g_last_h, true);
    canvas = g_last_canvas;
    pthread_mutex_unlock(&g_lock);
    /* (A canvas's picture is drawn again through droid_gfx.c, which locks its Bitmap: outside this lock.) */
    if (canvas) droid_gfx_show_again(canvas);
}

void droid_window_clear(void)
{
    pthread_mutex_lock(&g_lock);
    if (g_window) ANativeWindow_release(g_window);
    g_window = NULL;
    pthread_mutex_unlock(&g_lock);
}

void droid_window_size(int width, int height)
{
    pthread_mutex_lock(&g_lock);
    g_width = width;
    g_height = height;
    pthread_mutex_unlock(&g_lock);
}

void droid_window_remember(void *canvas)
{
    pthread_mutex_lock(&g_lock);
    g_last_canvas = canvas;
    if (canvas) {
        free(g_last);
        g_last = NULL;
    }
    pthread_mutex_unlock(&g_lock);
}

bool droid_window_show_rgba(const void *pixels, int width, int height, int stride, int x, int y, int part_width, int part_height)
{
    bool ok;
    pthread_mutex_lock(&g_lock);
    ok = width == g_width && height == g_height && post(pixels, width, height, stride, x, y, part_width, part_height, false);
    pthread_mutex_unlock(&g_lock);
    return ok;
}

/* ------------------------------------------------- megler_window_host */

static void MEGLER_CB present_part(void *user, const void *pixels, int width, int height, int stride, int x, int y, int pw, int ph)
{
    (void)user;
    if (!pixels) return;
    pthread_mutex_lock(&g_lock);
    g_last_canvas = NULL;
    /* The copy to show again: the memory is the app's and is drawn into as soon as this returns. */
    if (!g_last || g_last_w != width || g_last_h != height) {
        free(g_last);
        g_last = (uint8_t *)malloc((size_t)width * height * 4);
        g_last_w = width;
        g_last_h = height;
        x = 0;
        y = 0;
        pw = width;
        ph = height;
    }
    if (g_last) {
        int r;
        for (r = y; r < y + ph && r < height; r++)
            memcpy(g_last + ((size_t)r * width + x) * 4, (const uint8_t *)pixels + (size_t)r * stride + (size_t)x * 4, (size_t)pw * 4);
    }
    if (width == g_width && height == g_height) post(pixels, width, height, stride, x, y, pw, ph, true);
    pthread_mutex_unlock(&g_lock);
}

static void MEGLER_CB present_pixels(void *user, const void *pixels, int width, int height, int stride)
{
    present_part(user, pixels, width, height, stride, 0, 0, width, height);
}

megler_window_host droid_window_host(void)
{
    megler_window_host h;
    memset(&h, 0, sizeof(h));
    /* (No Direct3D here: attach_device, acquire_target, present and release_target stay NULL. An app that draws with OpenGL
       ES has its frames composed by the core and handed to present_pixels: docs/ANDROID.md, "OpenGL ES".) */
    h.present_pixels = present_pixels;
    h.present_pixels_part = present_part;
    return h;
}
