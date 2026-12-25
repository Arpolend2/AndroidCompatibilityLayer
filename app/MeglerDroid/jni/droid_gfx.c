/*
 * megler_gfx_host on an Android device: the app's views drawn by the device's own Skia, through android.graphics
 * (HostGfx.java). megler.h's drawing contract is Android's Canvas described for a shell that is not Android; on Android
 * nearly every call is the Canvas call it was made from, so this is mostly passing it back.
 *
 * Each canvas the core makes is a host Bitmap with a Canvas on it. The core's memory and that Bitmap are kept one
 * picture by flush (the Bitmap's pixels into the memory) and touched (the memory into the Bitmap), as the contract asks of
 * a shell that draws elsewhere than in the memory; the window's picture goes to the screen straight from its Bitmap
 * (present), nothing read back. Pixels: Megler's are BGRA in memory, Android's ARGB_8888 RGBA, both premultiplied: the
 * copies swap the two bytes.
 *
 * The images drawn (draw_bitmap) are made host Bitmaps once and kept by their id and version, up to a budget, the least
 * recently drawn let go first. Typefaces and shaders are Java objects, their handles global references.
 */
#include "droid_shell.h"

#include <android/bitmap.h>
#include <android/log.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------ tracing */

/*
 * The flag trace-gfx-host (a file of that name in the app's data folder's flags, the profile's "flags"): every call the
 * core makes here said in logcat (tag MeglerGfx), with what it is given -- canvases, matrices, clips, paints, shaders,
 * images, a path's numbers (its first 96) -- up to 200000 lines, to compare a picture that comes out wrong with what the app
 * asked for.
 */
bool mg_flag(const char *name); /* (the core's) */
static int g_trace = -1;
static volatile int g_trace_left = 200000;

static bool tracing(void)
{
    if (g_trace < 0) g_trace = mg_flag("trace-gfx-host") ? 1 : 0;
    return g_trace > 0 && g_trace_left > 0;
}

static void trace(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    __android_log_vprint(ANDROID_LOG_INFO, "MeglerGfx", fmt, ap);
    va_end(ap);
    __sync_fetch_and_sub(&g_trace_left, 1);
}

#define T(...) \
    do { \
        if (tracing()) trace(__VA_ARGS__); \
    } while (0)
/* A paint, said: colour, style and stroke, flags, blend, colour filter, shadow. */
#define TP_FMT "paint{#%08x st%d w%.1f f%d bl%d cf%d:#%08x sh%.1f:#%08x ts%.1f}"
#define TP(p) (unsigned)(p)->color, (p)->style, (p)->stroke_width, (p)->flags, (p)->blend, (p)->filter_mode, (unsigned)(p)->filter_color, \
    (p)->shadow_radius, (unsigned)(p)->shadow_color, (p)->text_size

static void trace_stops(const char *what, const uint32_t *colors, const float *positions, int count)
{
    char line[512];
    int n = 0, i;
    for (i = 0; i < count && n < (int)sizeof(line) - 32; i++)
        n += snprintf(line + n, sizeof(line) - (size_t)n, " #%08x@%.3f", (unsigned)colors[i], positions ? positions[i] : -1.0f);
    trace("%s stops%s", what, line);
}

typedef struct dcanvas {
    jobject surface; /* HostGfx.Surface */
    jobject bitmap;  /* its Bitmap */
    uint8_t *memory;
    int width, height, stride;
} dcanvas;

static jclass g_gfx, g_surface_class;
static jfieldID f_bitmap;
static jmethodID m_canvas_new, m_save, m_save_layer, m_save_layer_blur, m_restore, m_set_matrix, m_clip_rect, m_clip_path, m_draw_color, m_draw_shape,
    m_draw_path, m_draw_bitmap, m_draw_text, m_text_measure, m_text_metrics, m_text_bounds, m_text_break, m_text_widths,
    m_typeface_create, m_typeface_derive, m_typeface_from_data, m_shader_linear, m_shader_radial, m_shader_sweep, m_shader_bitmap,
    m_shader_matrix, m_image_size, m_image_decode, m_image_encode, m_new_bitmap;

/* A paint's fields as HostGfx.paint takes them, in its order. */
#define PAINT_SIG "IIFIIIFFIFFFIIIFFFI"
#define PAINT_ARGS(p)                                                                                                                \
    (jint)(p)->color, (jint)(p)->style, (jfloat)(p)->stroke_width, (jint)(p)->flags, (jint)(p)->cap, (jint)(p)->join,                \
        (jfloat)(p)->miter_limit, (jfloat)(p)->text_size, (jint)(p)->text_align, (jfloat)(p)->text_scale_x, (jfloat)(p)->text_skew_x,  \
        (jfloat)(p)->letter_spacing, (jint)(p)->blend, (jint)(p)->filter_mode, (jint)(p)->filter_color, (jfloat)(p)->shadow_radius, \
        (jfloat)(p)->shadow_dx, (jfloat)(p)->shadow_dy, (jint)(p)->shadow_color
#define SURFACE "Lorg/megler/droid/HostGfx$Surface;"
#define BITMAP "Landroid/graphics/Bitmap;"
#define SHADER "Landroid/graphics/Shader;"
#define TYPEFACE "Landroid/graphics/Typeface;"

/* ------------------------------------------------------- per thread */

/* A thread's buffers for what crosses as arrays: text, paths, measures. */
typedef struct gthread {
    jcharArray chars;
    int chars_len;
    jfloatArray floats;
    int floats_len;
} gthread;

static pthread_key_t g_thread_key;

static void gthread_end(void *p)
{
    gthread *t = (gthread *)p;
    /* (Only while the thread is still the VM's: attaching it again as it ends would leave it attached when it is gone.) */
    JNIEnv *env = NULL;
    if (g_droid_vm && (*g_droid_vm)->GetEnv(g_droid_vm, (void **)&env, JNI_VERSION_1_6) == JNI_OK && env) {
        if (t->chars) (*env)->DeleteGlobalRef(env, t->chars);
        if (t->floats) (*env)->DeleteGlobalRef(env, t->floats);
    }
    free(t);
}

static gthread *gthread_get(void)
{
    gthread *t = (gthread *)pthread_getspecific(g_thread_key);
    if (!t) {
        t = (gthread *)calloc(1, sizeof(*t));
        pthread_setspecific(g_thread_key, t);
    }
    return t;
}

static jcharArray text_array(JNIEnv *env, const uint16_t *text, int count)
{
    gthread *t = gthread_get();
    if (!t) return NULL;
    if (t->chars_len < count || !t->chars) {
        int n = count < 256 ? 256 : count * 2;
        jcharArray a = (*env)->NewCharArray(env, n);
        if (!a) return NULL;
        if (t->chars) (*env)->DeleteGlobalRef(env, t->chars);
        t->chars = (jcharArray)(*env)->NewGlobalRef(env, a);
        (*env)->DeleteLocalRef(env, a);
        t->chars_len = n;
    }
    if (count) (*env)->SetCharArrayRegion(env, t->chars, 0, count, (const jchar *)text);
    return t->chars;
}

static jfloatArray float_array(JNIEnv *env, const float *v, int count)
{
    gthread *t = gthread_get();
    if (!t) return NULL;
    if (t->floats_len < count || !t->floats) {
        int n = count < 256 ? 256 : count * 2;
        jfloatArray a = (*env)->NewFloatArray(env, n);
        if (!a) return NULL;
        if (t->floats) (*env)->DeleteGlobalRef(env, t->floats);
        t->floats = (jfloatArray)(*env)->NewGlobalRef(env, a);
        (*env)->DeleteLocalRef(env, a);
        t->floats_len = n;
    }
    if (v && count) (*env)->SetFloatArrayRegion(env, t->floats, 0, count, v);
    return t->floats;
}

/* ---------------------------------------------------- pixels across */

/* The core's memory (BGRA) into a host Bitmap (RGBA), or back. */
static bool bitmap_copy(JNIEnv *env, jobject bitmap, uint8_t *memory, int width, int height, int stride, bool into_bitmap)
{
    AndroidBitmapInfo info;
    void *pixels = NULL;
    int w, h;
    if (!bitmap || AndroidBitmap_getInfo(env, bitmap, &info) != ANDROID_BITMAP_RESULT_SUCCESS) return false;
    if (AndroidBitmap_lockPixels(env, bitmap, &pixels) != ANDROID_BITMAP_RESULT_SUCCESS || !pixels) return false;
    w = (int)info.width < width ? (int)info.width : width;
    h = (int)info.height < height ? (int)info.height : height;
    if (into_bitmap) droid_swizzle_rows(pixels, (int)info.stride, memory, stride, w, h);
    else droid_swizzle_rows(memory, stride, pixels, (int)info.stride, w, h);
    AndroidBitmap_unlockPixels(env, bitmap);
    return true;
}

/* -------------------------------------------------- images, kept */

typedef struct image_entry {
    uint32_t id, version;
    int width, height;
    jobject bitmap;
    size_t bytes;
    struct image_entry *next, *prev; /* most recently drawn first */
} image_entry;

static pthread_mutex_t g_images_lock = PTHREAD_MUTEX_INITIALIZER;
static image_entry *g_images_head;
static size_t g_images_bytes;
/* What the kept images may take of the Java heap (bitmaps' pixels are in it on Android 3.0 to 7.1). */
static size_t g_images_budget = 48u << 20;

static void image_unlink(image_entry *e)
{
    if (e->prev) e->prev->next = e->next;
    else g_images_head = e->next;
    if (e->next) e->next->prev = e->prev;
    e->next = e->prev = NULL;
}

static void image_front(image_entry *e)
{
    e->next = g_images_head;
    e->prev = NULL;
    if (g_images_head) g_images_head->prev = e;
    g_images_head = e;
}

static void image_drop(JNIEnv *env, image_entry *e)
{
    image_unlink(e);
    g_images_bytes -= e->bytes;
    if (e->bitmap) (*env)->DeleteGlobalRef(env, e->bitmap);
    free(e);
}

/* A host Bitmap of the image's pixels (a local reference), made now or kept from before. */
static jobject image_bitmap(JNIEnv *env, const megler_gfx_image *image, bool keep)
{
    image_entry *e;
    jobject bitmap, local;
    if (keep) {
        pthread_mutex_lock(&g_images_lock);
        for (e = g_images_head; e; e = e->next)
            if (e->id == image->id) break;
        if (e && e->version == image->version && e->width == image->width && e->height == image->height) {
            image_unlink(e);
            image_front(e);
            local = (*env)->NewLocalRef(env, e->bitmap);
            pthread_mutex_unlock(&g_images_lock);
            return local;
        }
        if (e) image_drop(env, e);
        pthread_mutex_unlock(&g_images_lock);
    }
    bitmap = (*env)->CallStaticObjectMethod(env, g_gfx, m_new_bitmap, image->width, image->height);
    if (droid_check(env, "newBitmap") || !bitmap) return NULL;
    if (!bitmap_copy(env, bitmap, (uint8_t *)image->pixels, image->width, image->height, image->stride, true)) {
        (*env)->DeleteLocalRef(env, bitmap);
        return NULL;
    }
    if (keep && image->id) {
        e = (image_entry *)calloc(1, sizeof(*e));
        if (e) {
            e->id = image->id;
            e->version = image->version;
            e->width = image->width;
            e->height = image->height;
            e->bytes = (size_t)image->width * image->height * 4;
            e->bitmap = (*env)->NewGlobalRef(env, bitmap);
            pthread_mutex_lock(&g_images_lock);
            image_front(e);
            g_images_bytes += e->bytes;
            while (g_images_bytes > g_images_budget && g_images_head && g_images_head->next) {
                image_entry *last = g_images_head;
                while (last->next) last = last->next;
                image_drop(env, last);
            }
            pthread_mutex_unlock(&g_images_lock);
        }
    }
    return bitmap;
}

static void MEGLER_CB bitmap_gone(void *user, uint32_t id)
{
    JNIEnv *env = droid_env();
    image_entry *e;
    (void)user;
    if (!env) return;
    pthread_mutex_lock(&g_images_lock);
    for (e = g_images_head; e; e = e->next)
        if (e->id == id) {
            image_drop(env, e);
            break;
        }
    pthread_mutex_unlock(&g_images_lock);
}

/* ------------------------------------------------------- canvases */

static pthread_mutex_t g_present_lock = PTHREAD_MUTEX_INITIALIZER;
static dcanvas *g_shown;

static void *MEGLER_CB canvas_new(void *user, void *pixels, int width, int height, int stride)
{
    JNIEnv *env = droid_env();
    dcanvas *c;
    jobject surface, bitmap;
    (void)user;
    if (!env || width <= 0 || height <= 0) return NULL;
    surface = (*env)->CallStaticObjectMethod(env, g_gfx, m_canvas_new, width, height);
    if (droid_check(env, "canvasNew") || !surface) return NULL;
    bitmap = (*env)->GetObjectField(env, surface, f_bitmap);
    c = (dcanvas *)calloc(1, sizeof(*c));
    if (!c || !bitmap) {
        free(c);
        (*env)->DeleteLocalRef(env, surface);
        return NULL;
    }
    c->surface = (*env)->NewGlobalRef(env, surface);
    c->bitmap = (*env)->NewGlobalRef(env, bitmap);
    c->memory = (uint8_t *)pixels;
    c->width = width;
    c->height = height;
    c->stride = stride;
    (*env)->DeleteLocalRef(env, surface);
    (*env)->DeleteLocalRef(env, bitmap);
    /* What the memory holds is the canvas's picture to start with. */
    bitmap_copy(env, c->bitmap, c->memory, width, height, stride, true);
    T("canvas_new %p %dx%d stride %d", (void *)c, width, height, stride);
    return c;
}

static void canvas_end(dcanvas *c)
{
    JNIEnv *env = droid_env();
    pthread_mutex_lock(&g_present_lock);
    if (g_shown == c) {
        g_shown = NULL;
        droid_window_remember(NULL);
    }
    pthread_mutex_unlock(&g_present_lock);
    if (env) {
        (*env)->DeleteGlobalRef(env, c->surface);
        (*env)->DeleteGlobalRef(env, c->bitmap);
    }
    free(c);
}

static void MEGLER_CB canvas_free(void *user, void *canvas)
{
    (void)user;
    T("canvas_free %p", canvas);
    if (canvas) canvas_end((dcanvas *)canvas);
}

static void MEGLER_CB flush(void *user, void *canvas)
{
    dcanvas *c = (dcanvas *)canvas;
    JNIEnv *env = droid_env();
    (void)user;
    T("flush %p", canvas);
    if (c && env) bitmap_copy(env, c->bitmap, c->memory, c->width, c->height, c->stride, false);
}

static void MEGLER_CB touched(void *user, void *canvas)
{
    dcanvas *c = (dcanvas *)canvas;
    JNIEnv *env = droid_env();
    (void)user;
    T("touched %p", canvas);
    if (c && env) bitmap_copy(env, c->bitmap, c->memory, c->width, c->height, c->stride, true);
}

#define C(canvas) (((dcanvas *)(canvas))->surface)

static void MEGLER_CB save(void *user, void *canvas)
{
    JNIEnv *env = droid_env();
    (void)user;
    T("save %p", canvas);
    (*env)->CallStaticVoidMethod(env, g_gfx, m_save, C(canvas));
    droid_check(env, "save");
}

static void MEGLER_CB save_layer(void *user, void *canvas, const float *bounds, int alpha, int blend)
{
    JNIEnv *env = droid_env();
    (void)user;
    if (bounds) T("save_layer %p [%.1f %.1f %.1f %.1f] alpha %d blend %d", canvas, bounds[0], bounds[1], bounds[2], bounds[3], alpha, blend);
    else T("save_layer %p unbounded alpha %d blend %d", canvas, alpha, blend);
    (*env)->CallStaticVoidMethod(env, g_gfx, m_save_layer, C(canvas), (jboolean)(bounds != NULL), (jfloat)(bounds ? bounds[0] : 0),
                                 (jfloat)(bounds ? bounds[1] : 0), (jfloat)(bounds ? bounds[2] : 0), (jfloat)(bounds ? bounds[3] : 0), (jint)alpha,
                                 (jint)blend);
    droid_check(env, "saveLayer");
}

static void MEGLER_CB save_layer_blur(void *user, void *canvas, const float *bounds, int alpha, float radius_x, float radius_y, bool clamp)
{
    JNIEnv *env = droid_env();
    (void)user;
    T("save_layer_blur %p %s alpha %d radii %.1f,%.1f%s", canvas, bounds ? "bounded" : "unbounded", alpha, radius_x, radius_y, clamp ? " clamp" : "");
    (*env)->CallStaticVoidMethod(env, g_gfx, m_save_layer_blur, C(canvas), (jboolean)(bounds != NULL), (jfloat)(bounds ? bounds[0] : 0),
                                 (jfloat)(bounds ? bounds[1] : 0), (jfloat)(bounds ? bounds[2] : 0), (jfloat)(bounds ? bounds[3] : 0), (jint)alpha,
                                 (jfloat)radius_x, (jfloat)radius_y, (jboolean)clamp);
    droid_check(env, "saveLayerBlur");
}

static void MEGLER_CB restore(void *user, void *canvas)
{
    JNIEnv *env = droid_env();
    (void)user;
    T("restore %p", canvas);
    (*env)->CallStaticVoidMethod(env, g_gfx, m_restore, C(canvas));
    droid_check(env, "restore");
}

static void MEGLER_CB set_matrix(void *user, void *canvas, const float *m)
{
    JNIEnv *env = droid_env();
    (void)user;
    T("set_matrix %p [%.3f %.3f %.3f %.3f %.1f %.1f]", canvas, m[0], m[1], m[2], m[3], m[4], m[5]);
    (*env)->CallStaticVoidMethod(env, g_gfx, m_set_matrix, C(canvas), (jfloat)m[0], (jfloat)m[1], (jfloat)m[2], (jfloat)m[3], (jfloat)m[4],
                                 (jfloat)m[5]);
    droid_check(env, "setMatrix");
}

static void MEGLER_CB clip_rect(void *user, void *canvas, float l, float t, float r, float b, int op)
{
    JNIEnv *env = droid_env();
    (void)user;
    T("clip_rect %p [%.1f %.1f %.1f %.1f] op %d", canvas, l, t, r, b, op);
    (*env)->CallStaticVoidMethod(env, g_gfx, m_clip_rect, C(canvas), (jfloat)l, (jfloat)t, (jfloat)r, (jfloat)b, (jint)op);
    droid_check(env, "clipRect");
}

static void MEGLER_CB clip_path(void *user, void *canvas, const float *path, int count, int fill, int op)
{
    JNIEnv *env = droid_env();
    jfloatArray a = float_array(env, path, count);
    (void)user;
    T("clip_path %p %d numbers fill %d op %d", canvas, count, fill, op);
    if (!a) return;
    (*env)->CallStaticVoidMethod(env, g_gfx, m_clip_path, C(canvas), a, (jint)count, (jint)fill, (jint)op);
    droid_check(env, "clipPath");
}

static void MEGLER_CB draw_color(void *user, void *canvas, uint32_t color, int blend)
{
    JNIEnv *env = droid_env();
    (void)user;
    T("draw_color %p #%08x blend %d", canvas, (unsigned)color, blend);
    (*env)->CallStaticVoidMethod(env, g_gfx, m_draw_color, C(canvas), (jint)color, (jint)blend);
    droid_check(env, "drawColor");
}

static void shape(void *canvas, int kind, float l, float t, float r, float b, float rx, float ry, const megler_gfx_paint *p, void *shader)
{
    JNIEnv *env = droid_env();
    T("draw_%s %p [%.1f %.1f %.1f %.1f] r %.1f,%.1f " TP_FMT " shader %p", kind == 0 ? "rect" : kind == 1 ? "round_rect" : "oval", canvas, l, t, r,
      b, rx, ry, TP(p), shader);
    (*env)->CallStaticVoidMethod(env, g_gfx, m_draw_shape, C(canvas), (jint)kind, (jfloat)l, (jfloat)t, (jfloat)r, (jfloat)b, (jfloat)rx,
                                 (jfloat)ry, PAINT_ARGS(p), (jobject)shader);
    droid_check(env, "drawShape");
}

static void MEGLER_CB draw_rect(void *user, void *canvas, float l, float t, float r, float b, const megler_gfx_paint *p, void *shader)
{
    (void)user;
    shape(canvas, 0, l, t, r, b, 0, 0, p, shader);
}

static void MEGLER_CB draw_round_rect(void *user, void *canvas, float l, float t, float r, float b, float rx, float ry, const megler_gfx_paint *p,
                                      void *shader)
{
    (void)user;
    shape(canvas, 1, l, t, r, b, rx, ry, p, shader);
}

static void MEGLER_CB draw_oval(void *user, void *canvas, float l, float t, float r, float b, const megler_gfx_paint *p, void *shader)
{
    (void)user;
    shape(canvas, 2, l, t, r, b, 0, 0, p, shader);
}

static void MEGLER_CB draw_path(void *user, void *canvas, const float *path, int count, int fill, const megler_gfx_paint *p, void *shader)
{
    JNIEnv *env = droid_env();
    jfloatArray a = float_array(env, path, count);
    (void)user;
    T("draw_path %p %d numbers fill %d " TP_FMT " shader %p", canvas, count, fill, TP(p), shader);
    if (tracing()) {
        char numbers[96 * 9 + 8];
        int at = 0, i;
        for (i = 0; i < count && i < 96 && at < (int)sizeof(numbers) - 12; i++)
            at += snprintf(numbers + at, sizeof(numbers) - (size_t)at, i ? " %.1f" : "%.1f", path[i]);
        T("  path %s%s", numbers, count > 96 ? " ..." : "");
    }
    if (!a) return;
    (*env)->CallStaticVoidMethod(env, g_gfx, m_draw_path, C(canvas), a, (jint)count, (jint)fill, PAINT_ARGS(p), (jobject)shader);
    droid_check(env, "drawPath");
}

static void MEGLER_CB draw_bitmap(void *user, void *canvas, const megler_gfx_image *image, const float *src, const float *dst,
                                  const megler_gfx_paint *p)
{
    JNIEnv *env = droid_env();
    jobject bitmap;
    (void)user;
    if (!env || !image || !image->pixels) return;
    T("draw_bitmap %p image %u v%u %dx%d [%.1f %.1f %.1f %.1f] -> [%.1f %.1f %.1f %.1f] " TP_FMT, canvas, (unsigned)image->id, (unsigned)image->version,
      image->width, image->height, src[0], src[1], src[2], src[3], dst[0], dst[1], dst[2], dst[3], TP(p));
    bitmap = image_bitmap(env, image, true);
    if (!bitmap) return;
    (*env)->CallStaticVoidMethod(env, g_gfx, m_draw_bitmap, C(canvas), bitmap, (jfloat)src[0], (jfloat)src[1], (jfloat)src[2], (jfloat)src[3],
                                 (jfloat)dst[0], (jfloat)dst[1], (jfloat)dst[2], (jfloat)dst[3], PAINT_ARGS(p));
    droid_check(env, "drawBitmap");
    (*env)->DeleteLocalRef(env, bitmap);
}

static bool MEGLER_CB draw_canvas(void *user, void *canvas, void *source, const float *src, const float *dst, const megler_gfx_paint *p)
{
    JNIEnv *env = droid_env();
    (void)user;
    if (!env || !source) return false;
    T("draw_canvas %p from %p [%.1f %.1f %.1f %.1f] -> [%.1f %.1f %.1f %.1f] " TP_FMT, canvas, source, src[0], src[1], src[2], src[3], dst[0], dst[1],
      dst[2], dst[3], TP(p));
    (*env)->CallStaticVoidMethod(env, g_gfx, m_draw_bitmap, C(canvas), ((dcanvas *)source)->bitmap, (jfloat)src[0], (jfloat)src[1],
                                 (jfloat)src[2], (jfloat)src[3], (jfloat)dst[0], (jfloat)dst[1], (jfloat)dst[2], (jfloat)dst[3], PAINT_ARGS(p));
    return !droid_check(env, "drawCanvas");
}

static void MEGLER_CB draw_text(void *user, void *canvas, const uint16_t *text, int count, float x, float y, const megler_gfx_paint *p,
                                void *typeface, void *shader)
{
    JNIEnv *env = droid_env();
    jcharArray a;
    (void)user;
    if (count <= 0) return;
    if (tracing()) {
        char t8[48];
        int i;
        for (i = 0; i < count && i < (int)sizeof(t8) - 1; i++) t8[i] = text[i] < 128 && text[i] >= 32 ? (char)text[i] : '?';
        t8[i] = 0;
        trace("draw_text %p \"%s\" (%d) at %.1f,%.1f " TP_FMT " typeface %p shader %p", canvas, t8, count, x, y, TP(p), typeface, shader);
    }
    a = text_array(env, text, count);
    if (!a) return;
    (*env)->CallStaticVoidMethod(env, g_gfx, m_draw_text, C(canvas), a, (jint)count, (jfloat)x, (jfloat)y, PAINT_ARGS(p), (jobject)typeface,
                                 (jobject)shader);
    droid_check(env, "drawText");
}

/* -------------------------------------------------------------- text */

static float MEGLER_CB text_measure(void *user, const uint16_t *text, int count, const megler_gfx_paint *p, void *typeface)
{
    JNIEnv *env = droid_env();
    jcharArray a;
    jfloat w;
    (void)user;
    if (count <= 0) return 0;
    a = text_array(env, text, count);
    if (!a) return 0;
    w = (*env)->CallStaticFloatMethod(env, g_gfx, m_text_measure, a, (jint)count, PAINT_ARGS(p), (jobject)typeface);
    return droid_check(env, "textMeasure") ? 0 : w;
}

static float MEGLER_CB text_metrics(void *user, const megler_gfx_paint *p, void *typeface, float *out)
{
    JNIEnv *env = droid_env();
    jfloatArray a = float_array(env, NULL, 5);
    jfloat spacing;
    (void)user;
    if (!a) return 0;
    spacing = (*env)->CallStaticFloatMethod(env, g_gfx, m_text_metrics, a, PAINT_ARGS(p), (jobject)typeface);
    if (droid_check(env, "textMetrics")) return 0;
    (*env)->GetFloatArrayRegion(env, a, 0, 5, out);
    return spacing;
}

static void MEGLER_CB text_bounds(void *user, const uint16_t *text, int count, const megler_gfx_paint *p, void *typeface, float *out)
{
    JNIEnv *env = droid_env();
    jcharArray a;
    jfloatArray f;
    (void)user;
    memset(out, 0, 4 * sizeof(float));
    if (count <= 0) return;
    a = text_array(env, text, count);
    f = float_array(env, NULL, 4);
    if (!a || !f) return;
    (*env)->CallStaticVoidMethod(env, g_gfx, m_text_bounds, a, (jint)count, f, PAINT_ARGS(p), (jobject)typeface);
    if (!droid_check(env, "textBounds")) (*env)->GetFloatArrayRegion(env, f, 0, 4, out);
}

static int MEGLER_CB text_break(void *user, const uint16_t *text, int count, float max_width, const megler_gfx_paint *p, void *typeface, bool words)
{
    JNIEnv *env = droid_env();
    jcharArray a;
    jint n;
    (void)user;
    if (count <= 0) return 0;
    a = text_array(env, text, count);
    if (!a) return 0;
    n = (*env)->CallStaticIntMethod(env, g_gfx, m_text_break, a, (jint)count, (jfloat)max_width, (jboolean)words, PAINT_ARGS(p), (jobject)typeface);
    return droid_check(env, "textBreak") ? 0 : n;
}

static void MEGLER_CB text_widths(void *user, const uint16_t *text, int count, const megler_gfx_paint *p, void *typeface, float *out)
{
    JNIEnv *env = droid_env();
    jcharArray a;
    jfloatArray f;
    (void)user;
    if (count <= 0) return;
    memset(out, 0, (size_t)count * sizeof(float));
    a = text_array(env, text, count);
    if (!a) return;
    /* (The text's own buffer stays this thread's; the widths' is the float one, as long as the text.) */
    f = float_array(env, NULL, count);
    if (!f) return;
    (*env)->CallStaticVoidMethod(env, g_gfx, m_text_widths, a, (jint)count, f, PAINT_ARGS(p), (jobject)typeface);
    if (!droid_check(env, "textWidths")) (*env)->GetFloatArrayRegion(env, f, 0, count, out);
}

/* --------------------------------------------------------- typefaces */

static void *global(JNIEnv *env, jobject local)
{
    jobject g;
    if (!local) return NULL;
    g = (*env)->NewGlobalRef(env, local);
    (*env)->DeleteLocalRef(env, local);
    return (void *)g;
}

static void *MEGLER_CB typeface_create(void *user, const char *family, int generic, int weight, bool italic)
{
    JNIEnv *env = droid_env();
    jstring name;
    jobject tf;
    (void)user;
    name = (*env)->NewStringUTF(env, family ? family : "sans-serif");
    tf = (*env)->CallStaticObjectMethod(env, g_gfx, m_typeface_create, name, (jint)generic, (jint)weight, (jboolean)italic);
    (*env)->DeleteLocalRef(env, name);
    return droid_check(env, "typefaceCreate") ? NULL : global(env, tf);
}

static void *MEGLER_CB typeface_derive(void *user, void *typeface, int weight, bool italic)
{
    JNIEnv *env = droid_env();
    jobject tf;
    (void)user;
    tf = (*env)->CallStaticObjectMethod(env, g_gfx, m_typeface_derive, (jobject)typeface, (jint)weight, (jboolean)italic);
    return droid_check(env, "typefaceDerive") ? NULL : global(env, tf);
}

static jbyteArray bytes(JNIEnv *env, const void *data, size_t size)
{
    jbyteArray a;
    if (size > 0x7fffffff) return NULL;
    a = (*env)->NewByteArray(env, (jsize)size);
    if (a && size) (*env)->SetByteArrayRegion(env, a, 0, (jsize)size, (const jbyte *)data);
    if (droid_check(env, "a byte array")) return NULL;
    return a;
}

static void *MEGLER_CB typeface_from_data(void *user, const void *data, size_t size)
{
    JNIEnv *env = droid_env();
    jbyteArray a = bytes(env, data, size);
    jobject tf;
    (void)user;
    if (!a) return NULL;
    tf = (*env)->CallStaticObjectMethod(env, g_gfx, m_typeface_from_data, a);
    (*env)->DeleteLocalRef(env, a);
    return droid_check(env, "typefaceFromData") ? NULL : global(env, tf);
}

/* ----------------------------------------------------------- shaders */

static jintArray int_array(JNIEnv *env, const uint32_t *v, int count)
{
    jintArray a = (*env)->NewIntArray(env, count);
    if (a) (*env)->SetIntArrayRegion(env, a, 0, count, (const jint *)v);
    return a;
}

static jfloatArray new_floats(JNIEnv *env, const float *v, int count)
{
    jfloatArray a = (*env)->NewFloatArray(env, count);
    if (a) (*env)->SetFloatArrayRegion(env, a, 0, count, v);
    return a;
}

static void *MEGLER_CB shader_linear(void *user, float x0, float y0, float x1, float y1, const uint32_t *colors, const float *positions, int count,
                                     int tile)
{
    JNIEnv *env = droid_env();
    jintArray c = int_array(env, colors, count);
    jfloatArray p = new_floats(env, positions, count);
    jobject s;
    (void)user;
    void *made;
    s = (*env)->CallStaticObjectMethod(env, g_gfx, m_shader_linear, (jfloat)x0, (jfloat)y0, (jfloat)x1, (jfloat)y1, c, p, (jint)tile);
    (*env)->DeleteLocalRef(env, c);
    (*env)->DeleteLocalRef(env, p);
    made = droid_check(env, "shaderLinear") ? NULL : global(env, s);
    if (tracing()) {
        char what[96];
        snprintf(what, sizeof(what), "shader_linear %p (%.1f,%.1f)-(%.1f,%.1f) tile %d", made, x0, y0, x1, y1, tile);
        trace_stops(what, colors, positions, count);
    }
    return made;
}

static void *MEGLER_CB shader_radial(void *user, float cx, float cy, float radius, const uint32_t *colors, const float *positions, int count, int tile)
{
    JNIEnv *env = droid_env();
    jintArray c = int_array(env, colors, count);
    jfloatArray p = new_floats(env, positions, count);
    jobject s;
    (void)user;
    void *made;
    s = (*env)->CallStaticObjectMethod(env, g_gfx, m_shader_radial, (jfloat)cx, (jfloat)cy, (jfloat)radius, c, p, (jint)tile);
    (*env)->DeleteLocalRef(env, c);
    (*env)->DeleteLocalRef(env, p);
    made = droid_check(env, "shaderRadial") ? NULL : global(env, s);
    if (tracing()) {
        char what[96];
        snprintf(what, sizeof(what), "shader_radial %p (%.1f,%.1f) r %.1f tile %d", made, cx, cy, radius, tile);
        trace_stops(what, colors, positions, count);
    }
    return made;
}

static void *MEGLER_CB shader_sweep(void *user, float cx, float cy, const uint32_t *colors, const float *positions, int count)
{
    JNIEnv *env = droid_env();
    jintArray c = int_array(env, colors, count);
    jfloatArray p = new_floats(env, positions, count);
    jobject s;
    (void)user;
    s = (*env)->CallStaticObjectMethod(env, g_gfx, m_shader_sweep, (jfloat)cx, (jfloat)cy, c, p);
    (*env)->DeleteLocalRef(env, c);
    (*env)->DeleteLocalRef(env, p);
    return droid_check(env, "shaderSweep") ? NULL : global(env, s);
}

static void *MEGLER_CB shader_bitmap(void *user, const megler_gfx_image *image, int tile)
{
    JNIEnv *env = droid_env();
    jobject bitmap, s;
    (void)user;
    /* (Copied now: the shader does not follow the bitmap afterwards.) */
    bitmap = image_bitmap(env, image, false);
    if (!bitmap) return NULL;
    s = (*env)->CallStaticObjectMethod(env, g_gfx, m_shader_bitmap, bitmap, (jint)tile);
    (*env)->DeleteLocalRef(env, bitmap);
    s = droid_check(env, "shaderBitmap") ? NULL : global(env, s);
    T("shader_bitmap %p image %u %dx%d tile %d", (void *)s, (unsigned)image->id, image->width, image->height, tile);
    return s;
}

static void MEGLER_CB shader_matrix(void *user, void *shader, const float *m)
{
    JNIEnv *env = droid_env();
    (void)user;
    if (!shader) return;
    if (m) T("shader_matrix %p [%.3f %.3f %.3f %.3f %.1f %.1f]", shader, m[0], m[1], m[2], m[3], m[4], m[5]);
    else T("shader_matrix %p none", shader);
    (*env)->CallStaticVoidMethod(env, g_gfx, m_shader_matrix, (jobject)shader, (jboolean)(m != NULL), (jfloat)(m ? m[0] : 1), (jfloat)(m ? m[1] : 0),
                                 (jfloat)(m ? m[2] : 0), (jfloat)(m ? m[3] : 0), (jfloat)(m ? m[4] : 1), (jfloat)(m ? m[5] : 0));
    droid_check(env, "shaderMatrix");
}

static void MEGLER_CB shader_free(void *user, void *shader)
{
    JNIEnv *env = droid_env();
    (void)user;
    if (shader && env) (*env)->DeleteGlobalRef(env, (jobject)shader);
}

/* ------------------------------------------------------------ images */

static bool MEGLER_CB image_size(void *user, const void *data, size_t size, int *width, int *height)
{
    JNIEnv *env = droid_env();
    jbyteArray a = bytes(env, data, size);
    jintArray r;
    jint wh[2];
    (void)user;
    if (!a) return false;
    r = (jintArray)(*env)->CallStaticObjectMethod(env, g_gfx, m_image_size, a);
    (*env)->DeleteLocalRef(env, a);
    if (droid_check(env, "imageSize") || !r) return false;
    (*env)->GetIntArrayRegion(env, r, 0, 2, wh);
    (*env)->DeleteLocalRef(env, r);
    *width = wh[0];
    *height = wh[1];
    return wh[0] > 0 && wh[1] > 0;
}

static bool MEGLER_CB image_decode(void *user, const void *data, size_t size, void *pixels, int width, int height, int stride)
{
    JNIEnv *env = droid_env();
    jbyteArray a = bytes(env, data, size);
    jobject bitmap;
    bool ok;
    (void)user;
    if (!a) return false;
    bitmap = (*env)->CallStaticObjectMethod(env, g_gfx, m_image_decode, a, (jint)width, (jint)height);
    (*env)->DeleteLocalRef(env, a);
    if (droid_check(env, "imageDecode") || !bitmap) return false;
    ok = bitmap_copy(env, bitmap, (uint8_t *)pixels, width, height, stride, false);
    (*env)->DeleteLocalRef(env, bitmap);
    return ok;
}

static bool MEGLER_CB image_encode(void *user, const void *pixels, int width, int height, int stride, int format, int quality, megler_gfx_write write,
                                   void *sink)
{
    JNIEnv *env = droid_env();
    megler_gfx_image image;
    jobject bitmap;
    jbyteArray out;
    jbyte *b;
    bool ok;
    (void)user;
    memset(&image, 0, sizeof(image));
    image.pixels = pixels;
    image.width = width;
    image.height = height;
    image.stride = stride;
    bitmap = image_bitmap(env, &image, false);
    if (!bitmap) return false;
    out = (jbyteArray)(*env)->CallStaticObjectMethod(env, g_gfx, m_image_encode, bitmap, (jint)format, (jint)quality);
    (*env)->DeleteLocalRef(env, bitmap);
    if (droid_check(env, "imageEncode") || !out) return false;
    b = (*env)->GetByteArrayElements(env, out, NULL);
    ok = b && write(sink, b, (size_t)(*env)->GetArrayLength(env, out));
    if (b) (*env)->ReleaseByteArrayElements(env, out, b, JNI_ABORT);
    (*env)->DeleteLocalRef(env, out);
    return ok;
}

/* ------------------------------------------ BlendModes before Android 10 */

/*
 * Android's BlendModes past PorterDuff's (megler.h's 19..28) on an Android before 10, which has none of them: HostGfx draws
 * what such a call draws into a bitmap of its own, and these put it on what is under it, by the core's formulas. Pixels
 * are Android's ARGB_8888, R G B A in memory, premultiplied.
 */
void mg_gfx_blend_pixel(int mode, const float *s, const float *d, float *o); /* (the core's) */

static void store_pixel(uint8_t *p, const float *o)
{
    float a = o[0] > 0 ? (o[0] < 1 ? o[0] : 1) : 0;
    int i;
    for (i = 0; i < 3; i++) {
        float c = o[i + 1] > 0 ? (o[i + 1] < a ? o[i + 1] : a) : 0;
        p[i] = (uint8_t)(c * 255.0f + 0.5f);
    }
    p[3] = (uint8_t)(a * 255.0f + 0.5f);
}

/* HostGfx.blendPixels: src's pixels, times alpha / 255, put on dst's at (dx, dy) by `mode`; the result into src. */
static void JNICALL n_blend_pixels(JNIEnv *env, jclass c, jobject src, jobject dst, jint dx, jint dy, jint mode, jint alpha)
{
    AndroidBitmapInfo si, di;
    uint8_t *sp = NULL, *dp = NULL;
    float k = (float)alpha / 255.0f;
    uint32_t x, y;
    (void)c;
    if (AndroidBitmap_getInfo(env, src, &si) != ANDROID_BITMAP_RESULT_SUCCESS || AndroidBitmap_getInfo(env, dst, &di) != ANDROID_BITMAP_RESULT_SUCCESS)
        return;
    if (si.format != ANDROID_BITMAP_FORMAT_RGBA_8888 || di.format != ANDROID_BITMAP_FORMAT_RGBA_8888) return;
    if (AndroidBitmap_lockPixels(env, src, (void **)&sp) != ANDROID_BITMAP_RESULT_SUCCESS || !sp) return;
    if (AndroidBitmap_lockPixels(env, dst, (void **)&dp) != ANDROID_BITMAP_RESULT_SUCCESS || !dp) {
        AndroidBitmap_unlockPixels(env, src);
        return;
    }
    for (y = 0; y < si.height; y++) {
        uint8_t *row = sp + (size_t)y * si.stride;
        int Y = dy + (int)y;
        for (x = 0; x < si.width; x++) {
            uint8_t *p = row + x * 4;
            int X = dx + (int)x;
            float S[4], D[4] = { 0, 0, 0, 0 }, O[4];
            if (X >= 0 && Y >= 0 && X < (int)di.width && Y < (int)di.height) {
                const uint8_t *q = dp + (size_t)Y * di.stride + (size_t)X * 4;
                D[0] = q[3] / 255.0f, D[1] = q[0] / 255.0f, D[2] = q[1] / 255.0f, D[3] = q[2] / 255.0f;
            }
            if (!p[3]) {
                /* (Nothing drawn here: what was under it stays, as every one of these modes leaves it.) */
                store_pixel(p, D);
                continue;
            }
            S[0] = p[3] / 255.0f * k, S[1] = p[0] / 255.0f * k, S[2] = p[1] / 255.0f * k, S[3] = p[2] / 255.0f * k;
            mg_gfx_blend_pixel(mode, S, D, O);
            store_pixel(p, O);
        }
    }
    AndroidBitmap_unlockPixels(env, dst);
    AndroidBitmap_unlockPixels(env, src);
}

/*
 * One pass of a box blur along a line of n pixels `step` apart (RGBA, premultiplied), its window 2r + 1 wide: what lies
 * outside the line transparent, or with clamp its end pixel carried on. `tmp` holds n pixels.
 */
static void box_line(uint8_t *p, int n, int step, int r, bool clamp, uint8_t *tmp)
{
    uint32_t sum[4] = { 0, 0, 0, 0 }, w = (uint32_t)(2 * r + 1);
    int i, k;
    for (i = 0; i < n; i++) memcpy(tmp + i * 4, p + (size_t)i * step, 4);
    for (k = -r; k <= r; k++) {
        int j = k < 0 ? (clamp ? 0 : -1) : k >= n ? (clamp ? n - 1 : -1) : k;
        if (j >= 0)
            for (i = 0; i < 4; i++) sum[i] += tmp[j * 4 + i];
    }
    for (i = 0; i < n; i++) {
        int in = i + r + 1, out = i - r;
        int c;
        uint8_t *d = p + (size_t)i * step;
        for (c = 0; c < 4; c++) d[c] = (uint8_t)((sum[c] + w / 2) / w);
        in = in >= n ? (clamp ? n - 1 : -1) : in;
        out = out < 0 ? (clamp ? 0 : -1) : out;
        for (c = 0; c < 4; c++) {
            if (in >= 0) sum[c] += tmp[in * 4 + c];
            if (out >= 0) sum[c] -= tmp[out * 4 + c];
        }
    }
}

/* The box's half width of each of three passes that come close to a Gaussian of `sigma` (W3C's filter effects). */
static int box_radius(float sigma)
{
    float w = sqrtf(12.0f * sigma * sigma / 3.0f + 1.0f);
    int r = (int)((w - 1.0f) / 2.0f + 0.5f);
    return r < 0 ? 0 : r;
}

/* HostGfx.blurPixels: a Gaussian blur of the bitmap, three box blurs along each axis. */
static void JNICALL n_blur_pixels(JNIEnv *env, jclass c, jobject bitmap, jfloat sigma_x, jfloat sigma_y, jboolean clamp)
{
    AndroidBitmapInfo bi;
    uint8_t *bp = NULL, *tmp;
    int rx = box_radius(sigma_x), ry = box_radius(sigma_y), pass;
    uint32_t i;
    (void)c;
    if (AndroidBitmap_getInfo(env, bitmap, &bi) != ANDROID_BITMAP_RESULT_SUCCESS || bi.format != ANDROID_BITMAP_FORMAT_RGBA_8888) return;
    if ((!rx && !ry) || AndroidBitmap_lockPixels(env, bitmap, (void **)&bp) != ANDROID_BITMAP_RESULT_SUCCESS || !bp) return;
    tmp = (uint8_t *)malloc((size_t)(bi.width > bi.height ? bi.width : bi.height) * 4);
    if (tmp) {
        for (pass = 0; pass < 3; pass++) {
            if (rx)
                for (i = 0; i < bi.height; i++) box_line(bp + (size_t)i * bi.stride, (int)bi.width, 4, rx, clamp != 0, tmp);
            if (ry)
                for (i = 0; i < bi.width; i++) box_line(bp + (size_t)i * 4, (int)bi.height, (int)bi.stride, ry, clamp != 0, tmp);
        }
        free(tmp);
    }
    AndroidBitmap_unlockPixels(env, bitmap);
}

/* HostGfx.filterPixels: a colour filter of a BlendMode -- its colour (0xAARRGGBB, not premultiplied) put on each pixel drawn. */
static void JNICALL n_filter_pixels(JNIEnv *env, jclass c, jobject bitmap, jint color, jint mode)
{
    AndroidBitmapInfo bi;
    uint8_t *bp = NULL;
    float S[4];
    uint32_t x, y;
    (void)c;
    if (AndroidBitmap_getInfo(env, bitmap, &bi) != ANDROID_BITMAP_RESULT_SUCCESS || bi.format != ANDROID_BITMAP_FORMAT_RGBA_8888) return;
    if (AndroidBitmap_lockPixels(env, bitmap, (void **)&bp) != ANDROID_BITMAP_RESULT_SUCCESS || !bp) return;
    S[0] = (float)(((uint32_t)color >> 24) & 255) / 255.0f;
    S[1] = (float)(((uint32_t)color >> 16) & 255) / 255.0f * S[0];
    S[2] = (float)(((uint32_t)color >> 8) & 255) / 255.0f * S[0];
    S[3] = (float)((uint32_t)color & 255) / 255.0f * S[0];
    for (y = 0; y < bi.height; y++) {
        uint8_t *row = bp + (size_t)y * bi.stride;
        for (x = 0; x < bi.width; x++) {
            uint8_t *p = row + x * 4;
            float D[4], O[4];
            /* (Only what was drawn: the bitmap's empty pixels are outside the shape, where nothing is.) */
            if (!p[3]) continue;
            D[0] = p[3] / 255.0f, D[1] = p[0] / 255.0f, D[2] = p[1] / 255.0f, D[3] = p[2] / 255.0f;
            mg_gfx_blend_pixel(mode, S, D, O);
            store_pixel(p, O);
        }
    }
    AndroidBitmap_unlockPixels(env, bitmap);
}

/* ------------------------------------------------------ to the screen */

/* With g_present_lock held: the canvas's Bitmap, or the part of it, on the screen. */
static bool show(JNIEnv *env, dcanvas *c, int x, int y, int width, int height)
{
    AndroidBitmapInfo info;
    void *pixels = NULL;
    if (AndroidBitmap_getInfo(env, c->bitmap, &info) != ANDROID_BITMAP_RESULT_SUCCESS) return false;
    if (AndroidBitmap_lockPixels(env, c->bitmap, &pixels) != ANDROID_BITMAP_RESULT_SUCCESS || !pixels) return false;
    droid_window_show_rgba(pixels, (int)info.width, (int)info.height, (int)info.stride, x, y, width, height);
    AndroidBitmap_unlockPixels(env, c->bitmap);
    return true;
}

static bool MEGLER_CB present(void *user, void *canvas, int x, int y, int width, int height)
{
    JNIEnv *env = droid_env();
    dcanvas *c = (dcanvas *)canvas;
    bool ok;
    (void)user;
    if (!env || !c) return false;
    T("present %p %d,%d %dx%d", canvas, x, y, width, height);
    pthread_mutex_lock(&g_present_lock);
    if (g_shown != c) {
        /* (A canvas shown for the first time is shown whole.) */
        g_shown = c;
        droid_window_remember(c);
        x = 0;
        y = 0;
        width = c->width;
        height = c->height;
    }
    /* Shown, or kept to be shown when the surface is there again: either way not the core's to read back. */
    ok = show(env, c, x, y, width, height);
    pthread_mutex_unlock(&g_present_lock);
    return ok;
}

void droid_gfx_show_again(void *canvas)
{
    JNIEnv *env = droid_env();
    if (!env) return;
    pthread_mutex_lock(&g_present_lock);
    if (canvas && canvas == g_shown) show(env, g_shown, 0, 0, g_shown->width, g_shown->height);
    pthread_mutex_unlock(&g_present_lock);
}

/* --------------------------------------------------------------- setup */

static jmethodID method(JNIEnv *env, const char *name, const char *sig)
{
    jmethodID m = (*env)->GetStaticMethodID(env, g_gfx, name, sig);
    if (!m) {
        (*env)->ExceptionClear(env);
        droid_err("HostGfx.%s%s is missing", name, sig);
    }
    return m;
}

bool droid_gfx_init(JNIEnv *env)
{
    jclass c = (*env)->FindClass(env, "org/megler/droid/HostGfx");
    jclass s = (*env)->FindClass(env, "org/megler/droid/HostGfx$Surface");
    if (!c || !s) {
        (*env)->ExceptionClear(env);
        droid_err("no HostGfx class");
        return false;
    }
    g_gfx = (jclass)(*env)->NewGlobalRef(env, c);
    g_surface_class = (jclass)(*env)->NewGlobalRef(env, s);
    f_bitmap = (*env)->GetFieldID(env, s, "bitmap", BITMAP);
    pthread_key_create(&g_thread_key, gthread_end);
    m_canvas_new = method(env, "canvasNew", "(II)" SURFACE);
    m_save = method(env, "save", "(" SURFACE ")V");
    m_save_layer = method(env, "saveLayer", "(" SURFACE "ZFFFFII)V");
    m_save_layer_blur = method(env, "saveLayerBlur", "(" SURFACE "ZFFFFIFFZ)V");
    m_restore = method(env, "restore", "(" SURFACE ")V");
    m_set_matrix = method(env, "setMatrix", "(" SURFACE "FFFFFF)V");
    m_clip_rect = method(env, "clipRect", "(" SURFACE "FFFFI)V");
    m_clip_path = method(env, "clipPath", "(" SURFACE "[FIII)V");
    m_draw_color = method(env, "drawColor", "(" SURFACE "II)V");
    m_draw_shape = method(env, "drawShape", "(" SURFACE "IFFFFFF" PAINT_SIG SHADER ")V");
    m_draw_path = method(env, "drawPath", "(" SURFACE "[FII" PAINT_SIG SHADER ")V");
    m_draw_bitmap = method(env, "drawBitmap", "(" SURFACE BITMAP "FFFFFFFF" PAINT_SIG ")V");
    m_draw_text = method(env, "drawText", "(" SURFACE "[CIFF" PAINT_SIG TYPEFACE SHADER ")V");
    m_text_measure = method(env, "textMeasure", "([CI" PAINT_SIG TYPEFACE ")F");
    m_text_metrics = method(env, "textMetrics", "([F" PAINT_SIG TYPEFACE ")F");
    m_text_bounds = method(env, "textBounds", "([CI[F" PAINT_SIG TYPEFACE ")V");
    m_text_break = method(env, "textBreak", "([CIFZ" PAINT_SIG TYPEFACE ")I");
    m_text_widths = method(env, "textWidths", "([CI[F" PAINT_SIG TYPEFACE ")V");
    m_typeface_create = method(env, "typefaceCreate", "(Ljava/lang/String;IIZ)" TYPEFACE);
    m_typeface_derive = method(env, "typefaceDerive", "(" TYPEFACE "IZ)" TYPEFACE);
    m_typeface_from_data = method(env, "typefaceFromData", "([B)" TYPEFACE);
    m_shader_linear = method(env, "shaderLinear", "(FFFF[I[FI)" SHADER);
    m_shader_radial = method(env, "shaderRadial", "(FFF[I[FI)" SHADER);
    m_shader_sweep = method(env, "shaderSweep", "(FF[I[F)" SHADER);
    m_shader_bitmap = method(env, "shaderBitmap", "(" BITMAP "I)" SHADER);
    m_shader_matrix = method(env, "shaderMatrix", "(" SHADER "ZFFFFFF)V");
    m_image_size = method(env, "imageSize", "([B)[I");
    m_image_decode = method(env, "imageDecode", "([BII)" BITMAP);
    m_image_encode = method(env, "imageEncode", "(" BITMAP "II)[B");
    m_new_bitmap = method(env, "newBitmap", "(II)" BITMAP);
    {
        static const JNINativeMethod natives[] = {
            { "blendPixels", "(" BITMAP BITMAP "IIII)V", (void *)n_blend_pixels },
            { "filterPixels", "(" BITMAP "II)V", (void *)n_filter_pixels },
            { "blurPixels", "(" BITMAP "FFZ)V", (void *)n_blur_pixels },
        };
        if ((*env)->RegisterNatives(env, c, natives, 3) != 0) {
            (*env)->ExceptionClear(env);
            droid_err("HostGfx: its natives could not be registered");
            return false;
        }
    }
    return f_bitmap && m_canvas_new && m_save && m_save_layer && m_save_layer_blur && m_restore && m_set_matrix && m_clip_rect && m_clip_path && m_draw_color &&
           m_draw_shape && m_draw_path && m_draw_bitmap && m_draw_text && m_text_measure && m_text_metrics && m_text_bounds && m_text_break &&
           m_text_widths && m_typeface_create && m_typeface_derive && m_typeface_from_data && m_shader_linear && m_shader_radial &&
           m_shader_sweep && m_shader_bitmap && m_shader_matrix && m_image_size && m_image_decode && m_image_encode && m_new_bitmap;
}

megler_gfx_host droid_gfx_host(void)
{
    megler_gfx_host h;
    memset(&h, 0, sizeof(h));
    h.canvas_new = canvas_new;
    h.canvas_free = canvas_free;
    h.flush = flush;
    h.touched = touched;
    h.save = save;
    h.save_layer = save_layer;
    h.save_layer_blur = save_layer_blur;
    h.restore = restore;
    h.set_matrix = set_matrix;
    h.clip_rect = clip_rect;
    h.clip_path = clip_path;
    h.draw_color = draw_color;
    h.draw_rect = draw_rect;
    h.draw_round_rect = draw_round_rect;
    h.draw_oval = draw_oval;
    h.draw_path = draw_path;
    h.draw_bitmap = draw_bitmap;
    h.draw_text = draw_text;
    h.text_measure = text_measure;
    h.text_metrics = text_metrics;
    h.text_bounds = text_bounds;
    h.text_break = text_break;
    h.text_widths = text_widths;
    h.typeface_create = typeface_create;
    h.typeface_derive = typeface_derive;
    h.typeface_from_data = typeface_from_data;
    h.shader_linear = shader_linear;
    h.shader_radial = shader_radial;
    h.shader_sweep = shader_sweep;
    h.shader_bitmap = shader_bitmap;
    h.shader_matrix = shader_matrix;
    h.shader_free = shader_free;
    h.image_size = image_size;
    h.image_decode = image_decode;
    h.image_encode = image_encode;
    h.bitmap_gone = bitmap_gone;
    h.present = present;
    h.draw_canvas = draw_canvas;
    /* (Not here, each optional: a blurred layer is drawn sharp; OpenGL ES frames and TextureViews are composed by the core
       and read back; Paint.getTextPath falls back on the run's box. canvas_discard is canvas_free: nothing is batched.) */
    h.canvas_discard = canvas_free;
    /* (Android's BlendModes all: the device's own from Android 10, HostGfx's own blending before it.) */
    h.blend_max = MEGLER_GFX_BLEND_LUMINOSITY;
    return h;
}
