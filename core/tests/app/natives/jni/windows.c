/*
 * The second library of the test app `natives` (megler.test.natives.Windows): native code on SurfaceViews, as a game engine
 * draws on the one its Java hands it -- Asphalt 9's way: ANativeWindow_fromSurface in surfaceChanged on the main thread, the
 * window handed to a render thread of the library's own (a pthread, never attached to Java), which picks an EGL
 * configuration out of eglGetConfigs, makes an OpenGL ES 3 context, gives the window its buffers' geometry, makes a window
 * surface on it and swaps it continuously; surfaceDestroyed lets go of the window without waiting for the renderer, which
 * finds out at its next swap. And ANativeWindow_lock on another SurfaceView, in RGB 565 at a size of its own; and a TextureView's
 * SurfaceTexture drawn through its Surface's window, first in software (RGBX_8888), then once with EGL.
 *
 * And StackTest's two SurfaceViews one over the other, a render thread for each ("the stack", below).
 *
 * The renderer says what it saw in the log and how far it has come in `phase`, which the Java side (WindowTest) reads:
 * 1 thirty frames on the first window; 2 its surface resized by the window and ten frames at the new size; 3 the window gone
 * (a swap refused) and the surface destroyed; 4 thirty frames on the second window. Each frame is cleared to one colour
 * and its top left quarter drawn in another (a triangle pair), so that the picture shows where the frame went and which way up.
 */
#include <jni.h>

#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <android/log.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TAG "NativesWindow"
#define SAY(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_wake = PTHREAD_COND_INITIALIZER;
static ANativeWindow *g_java_window;   /* the window surfaceChanged holds until surfaceDestroyed */
static ANativeWindow *g_next;          /* a window handed to the renderer and not taken yet: a reference of its own */
static int g_windows;                  /* windows handed over */
static int g_stop, g_started;
static volatile int g_phase;
static pthread_t g_thread;
/* The renderer's window surface while it has one, for surfaceChanged to ask its size (under g_lock). */
static EGLDisplay g_egl_display;
static EGLSurface g_egl_surface = EGL_NO_SURFACE;

/* ------------------------------------------------------------- the renderer */

static GLuint shader(GLenum type, const char *source)
{
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &source, NULL);
    glCompileShader(s);
    return s;
}

static EGLConfig choose(EGLDisplay d, EGLint *count)
{
    EGLint n = 0, i;
    EGLConfig *all, chosen = NULL;
    eglGetConfigs(d, NULL, 0, &n);
    *count = n;
    if (n <= 0) return NULL;
    all = (EGLConfig *)calloc((size_t)n, sizeof(EGLConfig));
    eglGetConfigs(d, all, n, &n);
    for (i = 0; i < n && !chosen; i++) {
        EGLint type = 0, renderable = 0, r = 0, g = 0, b = 0, a = 0;
        eglGetConfigAttrib(d, all[i], EGL_SURFACE_TYPE, &type);
        eglGetConfigAttrib(d, all[i], EGL_RENDERABLE_TYPE, &renderable);
        eglGetConfigAttrib(d, all[i], EGL_RED_SIZE, &r);
        eglGetConfigAttrib(d, all[i], EGL_GREEN_SIZE, &g);
        eglGetConfigAttrib(d, all[i], EGL_BLUE_SIZE, &b);
        eglGetConfigAttrib(d, all[i], EGL_ALPHA_SIZE, &a);
        if ((type & EGL_WINDOW_BIT) && (renderable & 0x44) && r == 8 && g == 8 && b == 8 && a == 8) chosen = all[i];
    }
    free(all);
    return chosen;
}

static void *render_main(void *arg)
{
    static const EGLint es3[] = { EGL_CONTEXT_CLIENT_VERSION, 3, 0x30FB /* EGL_CONTEXT_MINOR_VERSION_KHR */, 0, EGL_NONE };
    static const GLfloat quarter[] = { -1, 0, 0, 0, 0, 1, -1, 0, 0, 1, -1, 1 };
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major = 0, minor = 0, configs = 0, version = 0;
    EGLConfig config;
    EGLContext ctx;
    GLuint program = 0;
    GLint position = -1, colour = -1;
    (void)arg;
    eglInitialize(d, &major, &minor);
    config = choose(d, &configs);
    ctx = config ? eglCreateContext(d, config, EGL_NO_CONTEXT, es3) : EGL_NO_CONTEXT;
    if (ctx != EGL_NO_CONTEXT) eglQueryContext(d, ctx, EGL_CONTEXT_CLIENT_VERSION, &version);
    SAY("render: display egl=%d.%d configs=%d chosen=%d context=%d version=%d", major, minor, configs, config != NULL, ctx != EGL_NO_CONTEXT, version);
    for (;;) {
        ANativeWindow *win;
        EGLSurface surf;
        ANativeWindow_Buffer buffer;
        EGLint w = 0, h = 0, lw = 0, lh = 0;
        int number, format, frames = 0, resized_at = -1, made, current, refused, width;
        const GLfloat *fill, *half;
        static const GLfloat magenta[] = { 1, 0, 1, 1 }, yellow[] = { 1, 1, 0, 1 }, cyan[] = { 0, 1, 1, 1 }, blue[] = { 0, 0, 1, 1 };
        pthread_mutex_lock(&g_lock);
        while (!g_next && !g_stop) pthread_cond_wait(&g_wake, &g_lock);
        win = g_next;
        g_next = NULL;
        number = g_windows;
        pthread_mutex_unlock(&g_lock);
        if (!win) break;
        if (ctx == EGL_NO_CONTEXT) {
            ANativeWindow_release(win);
            continue;
        }
        /* As Asphalt 9: the window's own format back to it with the geometry; the first window at its own size, the second at 64 x 32. */
        format = ANativeWindow_getFormat(win);
        if (number == 1) ANativeWindow_setBuffersGeometry(win, 0, 0, format);
        else ANativeWindow_setBuffersGeometry(win, 64, 32, format);
        surf = eglCreateWindowSurface(d, config, win, NULL);
        made = surf != EGL_NO_SURFACE && eglMakeCurrent(d, surf, surf, ctx);
        current = made && eglGetCurrentSurface(EGL_DRAW) == surf && eglGetCurrentSurface(EGL_READ) == surf;
        eglQuerySurface(d, surf, EGL_WIDTH, &w);
        eglQuerySurface(d, surf, EGL_HEIGHT, &h);
        /* A window an EGL surface is on cannot be locked as well. */
        refused = ANativeWindow_lock(win, &buffer, NULL);
        SAY("render: window %d surface %dx%d made=%d current=%d format=%d lock=%d", number, w, h, made, current, format, refused);
        if (made) {
            pthread_mutex_lock(&g_lock);
            g_egl_display = d;
            g_egl_surface = surf;
            pthread_mutex_unlock(&g_lock);
        }
        if (!made) {
            if (surf != EGL_NO_SURFACE) eglDestroySurface(d, surf);
            ANativeWindow_release(win);
            continue;
        }
        if (!program) {
            program = glCreateProgram();
            glAttachShader(program, shader(GL_VERTEX_SHADER, "attribute vec4 aPosition;\nvoid main() { gl_Position = aPosition; }\n"));
            glAttachShader(program, shader(GL_FRAGMENT_SHADER, "precision mediump float;\nuniform vec4 uColor;\nvoid main() { gl_FragColor = uColor; }\n"));
            glLinkProgram(program);
            position = glGetAttribLocation(program, "aPosition");
            colour = glGetUniformLocation(program, "uColor");
        }
        fill = number == 1 ? magenta : cyan;
        half = number == 1 ? yellow : blue;
        lw = w;
        lh = h;
        for (;;) {
            int stop;
            eglQuerySurface(d, surf, EGL_WIDTH, &w);
            eglQuerySurface(d, surf, EGL_HEIGHT, &h);
            if (w != lw || h != lh) {
                SAY("render: window %d surface now %dx%d after %d frames", number, w, h, frames);
                resized_at = frames;
                lw = w;
                lh = h;
            }
            glViewport(0, 0, w, h);
            glClearColor(fill[0], fill[1], fill[2], fill[3]);
            glClear(GL_COLOR_BUFFER_BIT);
            glUseProgram(program);
            glUniform4fv(colour, 1, half);
            glVertexAttribPointer((GLuint)position, 2, GL_FLOAT, GL_FALSE, 0, quarter);
            glEnableVertexAttribArray((GLuint)position);
            glDrawArrays(GL_TRIANGLES, 0, 6);
            if (!eglSwapBuffers(d, surf)) {
                EGLint error = eglGetError();
                width = ANativeWindow_getWidth(win);
                SAY("render: window %d swap refused error=0x%x after %d frames width=%d", number, error, frames, width);
                break;
            }
            frames++;
            if (number == 1 && frames == 30 && g_phase < 1) g_phase = 1;
            if (number == 1 && resized_at >= 0 && frames == resized_at + 10) g_phase = 2;
            if (number == 2 && frames == 30) g_phase = 4;
            pthread_mutex_lock(&g_lock);
            stop = g_stop;
            pthread_mutex_unlock(&g_lock);
            if (stop) break;
        }
        pthread_mutex_lock(&g_lock);
        g_egl_surface = EGL_NO_SURFACE;
        pthread_mutex_unlock(&g_lock);
        eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroySurface(d, surf);
        ANativeWindow_release(win);
        if (number == 1) g_phase = 3;
    }
    if (ctx != EGL_NO_CONTEXT) eglDestroyContext(d, ctx);
    SAY("render: ended");
    return NULL;
}

/* -------------------------------------------------------------- from Java */

/* surfaceChanged of the EGL view: the window of its Surface, handed to the renderer when it is a new one. */
JNIEXPORT jstring JNICALL Java_megler_test_natives_Windows_surfaceChanged(JNIEnv *env, jclass cls, jobject surface, jint w, jint h)
{
    ANativeWindow *win = ANativeWindow_fromSurface(env, surface);
    int same, number, width = win ? ANativeWindow_getWidth(win) : -1, height = win ? ANativeWindow_getHeight(win) : -1, format = win ? ANativeWindow_getFormat(win) : -1;
    EGLint ew = -1, eh = -1;
    char text[160];
    (void)cls;
    pthread_mutex_lock(&g_lock);
    same = win && win == g_java_window;
    /*
     * The renderer's surface on this window, asked here on the main thread as surfaceChanged tells of a new size: the new size
     * at once, as Android's EGL asks the window (SDL sizes its viewport by it as it hears of the change).
     */
    if (same && g_egl_surface != EGL_NO_SURFACE) {
        eglQuerySurface(g_egl_display, g_egl_surface, EGL_WIDTH, &ew);
        eglQuerySurface(g_egl_display, g_egl_surface, EGL_HEIGHT, &eh);
    }
    if (same) {
        ANativeWindow_release(win);
    } else if (win) {
        if (g_java_window) ANativeWindow_release(g_java_window);
        g_java_window = win;
        /* The renderer's own reference, taken by it with the window. */
        ANativeWindow_acquire(win);
        if (g_next) ANativeWindow_release(g_next);
        g_next = win;
        g_windows++;
        pthread_cond_broadcast(&g_wake);
    }
    number = g_windows;
    if (!g_started && win) {
        g_started = 1;
        pthread_create(&g_thread, NULL, render_main, NULL);
    }
    pthread_mutex_unlock(&g_lock);
    if (ew >= 0) snprintf(text, sizeof(text), "window=%d same=%d %dx%d format=%d for %dx%d egl=%dx%d", win ? number : 0, same, width, height, format, w, h, ew, eh);
    else snprintf(text, sizeof(text), "window=%d same=%d %dx%d format=%d for %dx%d egl=none", win ? number : 0, same, width, height, format, w, h);
    return (*env)->NewStringUTF(env, text);
}

/* surfaceDestroyed: the window let go of at once, as Asphalt 9 does; the renderer is not waited for. */
JNIEXPORT void JNICALL Java_megler_test_natives_Windows_surfaceDestroyed(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    pthread_mutex_lock(&g_lock);
    if (g_java_window) ANativeWindow_release(g_java_window);
    g_java_window = NULL;
    pthread_mutex_unlock(&g_lock);
}

JNIEXPORT jint JNICALL Java_megler_test_natives_Windows_phase(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return g_phase;
}

/* The activity ends: the renderer finishes what it is doing and ends; waited for. */
JNIEXPORT void JNICALL Java_megler_test_natives_Windows_stop(JNIEnv *env, jclass cls)
{
    int started;
    (void)env; (void)cls;
    pthread_mutex_lock(&g_lock);
    g_stop = 1;
    started = g_started;
    pthread_cond_broadcast(&g_wake);
    pthread_mutex_unlock(&g_lock);
    if (started) pthread_join(g_thread, NULL);
}

/* -------------------------------------------------------------- the stack */

/*
 * StackTest's two SurfaceViews, one over the other as HERE WeGo's map and Flutter's view of its interface: a render thread
 * of the library's own for each window, drawing without a pause, the two at once (their calls of EGL and OpenGL ES take
 * turns): under, blue all over; over (a surface on top of the window, with a transparent format), clear, its right half
 * red at half alpha -- premultiplied, as Flutter draws. Each counts the frames it swapped; a swap refused (the surface
 * gone) ends it.
 */
typedef struct stacked {
    ANativeWindow *win;
    int over, started;
    volatile int frames;
    pthread_t thread;
} stacked;
static stacked g_stack[2];
static volatile int g_stack_stop;

static void *stack_main(void *arg)
{
    static const EGLint es2[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    static const GLfloat right[] = { 0, -1, 1, -1, 1, 1, 0, -1, 1, 1, 0, 1 }, half_red[] = { 0.5f, 0, 0, 0.5f };
    stacked *s = (stacked *)arg;
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint configs = 0;
    EGLConfig config;
    EGLContext ctx = EGL_NO_CONTEXT;
    EGLSurface surf = EGL_NO_SURFACE;
    GLuint program = 0;
    GLint position = -1, colour = -1;
    int made;
    eglInitialize(d, NULL, NULL);
    config = choose(d, &configs);
    if (config) ctx = eglCreateContext(d, config, EGL_NO_CONTEXT, es2);
    if (ctx != EGL_NO_CONTEXT) surf = eglCreateWindowSurface(d, config, s->win, NULL);
    made = surf != EGL_NO_SURFACE && eglMakeCurrent(d, surf, surf, ctx);
    SAY("stack: %s window surface made=%d", s->over ? "over" : "under", made);
    if (made && s->over) {
        program = glCreateProgram();
        glAttachShader(program, shader(GL_VERTEX_SHADER, "attribute vec4 aPosition;\nvoid main() { gl_Position = aPosition; }\n"));
        glAttachShader(program, shader(GL_FRAGMENT_SHADER, "precision mediump float;\nuniform vec4 uColor;\nvoid main() { gl_FragColor = uColor; }\n"));
        glLinkProgram(program);
        position = glGetAttribLocation(program, "aPosition");
        colour = glGetUniformLocation(program, "uColor");
    }
    while (made && !g_stack_stop) {
        EGLint w = 0, h = 0;
        eglQuerySurface(d, surf, EGL_WIDTH, &w);
        eglQuerySurface(d, surf, EGL_HEIGHT, &h);
        glViewport(0, 0, w, h);
        if (s->over) {
            glClearColor(0, 0, 0, 0);
            glClear(GL_COLOR_BUFFER_BIT);
            glUseProgram(program);
            glUniform4fv(colour, 1, half_red);
            glVertexAttribPointer((GLuint)position, 2, GL_FLOAT, GL_FALSE, 0, right);
            glEnableVertexAttribArray((GLuint)position);
            glDrawArrays(GL_TRIANGLES, 0, 6);
        } else {
            glClearColor(0, 0, 1, 1);
            glClear(GL_COLOR_BUFFER_BIT);
        }
        if (!eglSwapBuffers(d, surf)) break;
        s->frames++;
    }
    eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (surf != EGL_NO_SURFACE) eglDestroySurface(d, surf);
    if (ctx != EGL_NO_CONTEXT) eglDestroyContext(d, ctx);
    SAY("stack: %s ended after %d frames", s->over ? "over" : "under", s->frames);
    return NULL;
}

JNIEXPORT jint JNICALL Java_megler_test_natives_Windows_stackWindow(JNIEnv *env, jclass cls, jint over, jobject surface)
{
    stacked *s = &g_stack[over ? 1 : 0];
    (void)cls;
    if (s->started) return -1;
    s->win = ANativeWindow_fromSurface(env, surface);
    if (!s->win) return 0;
    s->over = over != 0;
    s->started = pthread_create(&s->thread, NULL, stack_main, s) == 0;
    return ANativeWindow_getFormat(s->win);
}

JNIEXPORT jint JNICALL Java_megler_test_natives_Windows_stackFrames(JNIEnv *env, jclass cls, jint over)
{
    (void)env; (void)cls;
    return g_stack[over ? 1 : 0].frames;
}

/* The activity ends: both render threads finish their frame and end; waited for, their windows let go of. */
JNIEXPORT void JNICALL Java_megler_test_natives_Windows_stackStop(JNIEnv *env, jclass cls)
{
    int i;
    (void)env; (void)cls;
    g_stack_stop = 1;
    for (i = 0; i < 2; i++) {
        if (!g_stack[i].started) continue;
        pthread_join(g_stack[i].thread, NULL);
        ANativeWindow_release(g_stack[i].win);
        g_stack[i].started = 0;
    }
}

/* Red, green above, blue, white below: the quarters of a frame drawn in software. */
static int quarter_of(int x, int y, int width, int height) { return (y < height / 2 ? 0 : 2) + (x < width / 2 ? 0 : 1); }

/*
 * A TextureView's surface (a Surface made on its SurfaceTexture) drawn in software: RGBX_8888 at half the texture's size each
 * way, as a decoder asks for its pictures' size (Facebook's, 536x670 for a 1440x1800 view), in the four quarters' colours, R,
 * G, B and a byte the window ignores. The view shows it scaled to itself.
 */
JNIEXPORT jstring JNICALL Java_megler_test_natives_Windows_textureLock(JNIEnv *env, jclass cls, jobject surface)
{
    static const uint8_t colours[4][3] = { { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 255 }, { 255, 255, 255 } };
    ANativeWindow *win = ANativeWindow_fromSurface(env, surface);
    ANativeWindow_Buffer buffer;
    char text[120];
    int geometry, rc, post = -99, x, y;
    (void)cls;
    if (!win) return (*env)->NewStringUTF(env, "no window");
    geometry = ANativeWindow_setBuffersGeometry(win, ANativeWindow_getWidth(win) / 2, ANativeWindow_getHeight(win) / 2, WINDOW_FORMAT_RGBX_8888);
    memset(&buffer, 0, sizeof(buffer));
    rc = ANativeWindow_lock(win, &buffer, NULL);
    if (rc == 0) {
        for (y = 0; y < buffer.height; y++) {
            uint8_t *row = (uint8_t *)buffer.bits + (size_t)y * (size_t)buffer.stride * 4;
            for (x = 0; x < buffer.width; x++) {
                memcpy(row + x * 4, colours[quarter_of(x, y, buffer.width, buffer.height)], 3);
                row[x * 4 + 3] = 0;
            }
        }
        post = ANativeWindow_unlockAndPost(win);
    }
    snprintf(text, sizeof(text), "%dx%d stride=%d format=%d geometry=%d rc=%d post=%d", buffer.width, buffer.height, buffer.stride, buffer.format, geometry, rc, post);
    ANativeWindow_release(win);
    return (*env)->NewStringUTF(env, text);
}

/* `frames` more frames on that surface, drawn and posted as textureLock draws and posts its one: what each lock and post gave. */
JNIEXPORT jstring JNICALL Java_megler_test_natives_Windows_texturePost(JNIEnv *env, jclass cls, jobject surface, jint frames)
{
    static const uint8_t colours[4][3] = { { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 255 }, { 255, 255, 255 } };
    ANativeWindow *win = ANativeWindow_fromSurface(env, surface);
    ANativeWindow_Buffer buffer;
    char text[200];
    size_t at = 0;
    int i, x, y;
    (void)cls;
    if (!win) return (*env)->NewStringUTF(env, "no window");
    ANativeWindow_setBuffersGeometry(win, ANativeWindow_getWidth(win) / 2, ANativeWindow_getHeight(win) / 2, WINDOW_FORMAT_RGBX_8888);
    text[0] = 0;
    for (i = 0; i < frames && at + 32 < sizeof(text); i++) {
        int rc, post = -99;
        memset(&buffer, 0, sizeof(buffer));
        rc = ANativeWindow_lock(win, &buffer, NULL);
        if (rc == 0) {
            for (y = 0; y < buffer.height; y++) {
                uint8_t *row = (uint8_t *)buffer.bits + (size_t)y * (size_t)buffer.stride * 4;
                for (x = 0; x < buffer.width; x++) {
                    memcpy(row + x * 4, colours[quarter_of(x, y, buffer.width, buffer.height)], 3);
                    row[x * 4 + 3] = 0;
                }
            }
            post = ANativeWindow_unlockAndPost(win);
        }
        at += (size_t)snprintf(text + at, sizeof(text) - at, "%src=%d post=%d", i ? " " : "", rc, post);
    }
    ANativeWindow_release(win);
    return (*env)->NewStringUTF(env, text);
}

/*
 * The same TextureView's surface destroyed by the calling thread while a thread of the library's has it current -- HERE
 * WeGo's way: its UI thread makes its map's surface anew while its render thread is still drawing a frame in the old one. The
 * destroy is taken, and the surface stays the thread's to query, draw on and swap until it lets it go; only then does it end,
 * as EGL has it.
 */
typedef struct elsewhere {
    EGLDisplay d;
    EGLSurface surf;
    EGLContext ctx;
    pthread_mutex_t lock;
    pthread_cond_t cond;
    int step;                          /* 1 current on the thread, 2 destroyed by the caller, 3 the thread done */
    int made, queried, swapped, released;
    EGLint width, error;
} elsewhere;

static void *elsewhere_main(void *p)
{
    elsewhere *e = (elsewhere *)p;
    e->made = eglMakeCurrent(e->d, e->surf, e->surf, e->ctx);
    pthread_mutex_lock(&e->lock);
    e->step = 1;
    pthread_cond_broadcast(&e->cond);
    while (e->step < 2) pthread_cond_wait(&e->cond, &e->lock);
    pthread_mutex_unlock(&e->lock);
    if (e->made) {
        e->queried = eglQuerySurface(e->d, e->surf, EGL_WIDTH, &e->width);
        glClearColor(0, 1, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        e->swapped = eglSwapBuffers(e->d, e->surf);
        e->error = eglGetError();
        e->released = eglMakeCurrent(e->d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    }
    pthread_mutex_lock(&e->lock);
    e->step = 3;
    pthread_cond_broadcast(&e->cond);
    pthread_mutex_unlock(&e->lock);
    return NULL;
}

JNIEXPORT jstring JNICALL Java_megler_test_natives_Windows_textureEglElsewhere(JNIEnv *env, jclass cls, jobject surface)
{
    static const EGLint es2[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    ANativeWindow *win = ANativeWindow_fromSurface(env, surface);
    EGLint configs = 0;
    EGLConfig config;
    EGLBoolean destroyed = EGL_FALSE;
    elsewhere e;
    pthread_t t;
    char text[160];
    (void)cls;
    if (!win) return (*env)->NewStringUTF(env, "no window");
    memset(&e, 0, sizeof(e));
    pthread_mutex_init(&e.lock, NULL);
    pthread_cond_init(&e.cond, NULL);
    e.d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    eglInitialize(e.d, NULL, NULL);
    config = choose(e.d, &configs);
    e.ctx = eglCreateContext(e.d, config, EGL_NO_CONTEXT, es2);
    e.surf = eglCreateWindowSurface(e.d, config, win, NULL);
    if (e.surf != EGL_NO_SURFACE && e.ctx != EGL_NO_CONTEXT && pthread_create(&t, NULL, elsewhere_main, &e) == 0) {
        pthread_mutex_lock(&e.lock);
        while (e.step < 1) pthread_cond_wait(&e.cond, &e.lock);
        pthread_mutex_unlock(&e.lock);
        destroyed = eglDestroySurface(e.d, e.surf);
        pthread_mutex_lock(&e.lock);
        e.step = 2;
        pthread_cond_broadcast(&e.cond);
        while (e.step < 3) pthread_cond_wait(&e.cond, &e.lock);
        pthread_mutex_unlock(&e.lock);
        pthread_join(t, NULL);
    }
    if (e.ctx != EGL_NO_CONTEXT) eglDestroyContext(e.d, e.ctx);
    ANativeWindow_release(win);
    snprintf(text, sizeof(text), "made=%d destroyed=%d queried=%d width=%d swapped=%d error=0x%x released=%d", e.made, destroyed, e.queried,
             e.width, e.swapped, e.error, e.released);
    return (*env)->NewStringUTF(env, text);
}

/*
 * The same TextureView's surface drawn once with EGL, on the calling thread (the main one): an OpenGL ES 2 context, a window
 * surface at the texture's size, the frame cleared to green with its top left quarter red, one swap, all of it ended.
 */
JNIEXPORT jstring JNICALL Java_megler_test_natives_Windows_textureEgl(JNIEnv *env, jclass cls, jobject surface)
{
    static const EGLint es2[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    static const GLfloat quarter[] = { -1, 0, 0, 0, 0, 1, -1, 0, 0, 1, -1, 1 }, red[] = { 1, 0, 0, 1 };
    ANativeWindow *win = ANativeWindow_fromSurface(env, surface);
    EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint configs = 0, w = 0, h = 0, error;
    EGLConfig config;
    EGLContext ctx;
    EGLSurface surf;
    GLuint program;
    int made, swapped = 0;
    char text[120];
    (void)cls;
    if (!win) return (*env)->NewStringUTF(env, "no window");
    eglInitialize(d, NULL, NULL);
    config = choose(d, &configs);
    ctx = eglCreateContext(d, config, EGL_NO_CONTEXT, es2);
    surf = eglCreateWindowSurface(d, config, win, NULL);
    made = surf != EGL_NO_SURFACE && ctx != EGL_NO_CONTEXT && eglMakeCurrent(d, surf, surf, ctx);
    if (made) {
        eglQuerySurface(d, surf, EGL_WIDTH, &w);
        eglQuerySurface(d, surf, EGL_HEIGHT, &h);
        program = glCreateProgram();
        glAttachShader(program, shader(GL_VERTEX_SHADER, "attribute vec4 aPosition;\nvoid main() { gl_Position = aPosition; }\n"));
        glAttachShader(program, shader(GL_FRAGMENT_SHADER, "precision mediump float;\nuniform vec4 uColor;\nvoid main() { gl_FragColor = uColor; }\n"));
        glLinkProgram(program);
        glViewport(0, 0, w, h);
        glClearColor(0, 1, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glUseProgram(program);
        glUniform4fv(glGetUniformLocation(program, "uColor"), 1, red);
        glVertexAttribPointer((GLuint)glGetAttribLocation(program, "aPosition"), 2, GL_FLOAT, GL_FALSE, 0, quarter);
        glEnableVertexAttribArray((GLuint)glGetAttribLocation(program, "aPosition"));
        glDrawArrays(GL_TRIANGLES, 0, 6);
        swapped = eglSwapBuffers(d, surf);
    }
    error = eglGetError();
    eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (surf != EGL_NO_SURFACE) eglDestroySurface(d, surf);
    if (ctx != EGL_NO_CONTEXT) eglDestroyContext(d, ctx);
    ANativeWindow_release(win);
    snprintf(text, sizeof(text), "surface %dx%d made=%d swapped=%d error=0x%x", w, h, made, swapped, error);
    return (*env)->NewStringUTF(env, text);
}

/*
 * The lock view's surface, drawn in software: RGB 565 at 32 x 16 whatever the view's size, in the quarters' colours, written
 * row by row at the buffer's stride, then posted.
 */
JNIEXPORT jstring JNICALL Java_megler_test_natives_Windows_windowSize(JNIEnv *env, jclass cls, jobject surface)
{
    ANativeWindow *win = ANativeWindow_fromSurface(env, surface);
    char text[60];
    (void)cls;
    if (!win) return (*env)->NewStringUTF(env, "no window");
    snprintf(text, sizeof(text), "%dx%d", ANativeWindow_getWidth(win), ANativeWindow_getHeight(win));
    ANativeWindow_release(win);
    return (*env)->NewStringUTF(env, text);
}

/*
 * A window's dataspace set and read back through the functions Android 9 added (ANativeWindow_setBuffersDataSpace,
 * getBuffersDataSpace), looked up as Facebook's AV1 decoder looks them up: BT.709, which Facebook's asks for.
 */
JNIEXPORT jstring JNICALL Java_megler_test_natives_Windows_dataSpace(JNIEnv *env, jclass cls, jobject surface)
{
    typedef int32_t (*set_fn)(ANativeWindow *, int32_t);
    typedef int32_t (*get_fn)(ANativeWindow *);
    void *lib = dlopen("libandroid.so", RTLD_NOW);
    set_fn set = lib ? (set_fn)dlsym(lib, "ANativeWindow_setBuffersDataSpace") : NULL;
    get_fn get = lib ? (get_fn)dlsym(lib, "ANativeWindow_getBuffersDataSpace") : NULL;
    ANativeWindow *win;
    char text[80];
    (void)cls;
    if (!set || !get) return (*env)->NewStringUTF(env, "not found");
    win = ANativeWindow_fromSurface(env, surface);
    if (!win) return (*env)->NewStringUTF(env, "no window");
    snprintf(text, sizeof(text), "set=%d got=0x%x", (int)set(win, 0x10C10000), (unsigned)get(win));
    ANativeWindow_release(win);
    return (*env)->NewStringUTF(env, text);
}

JNIEXPORT jstring JNICALL Java_megler_test_natives_Windows_lockPaint(JNIEnv *env, jclass cls, jobject surface)
{
    ANativeWindow *win = ANativeWindow_fromSurface(env, surface);
    ANativeWindow_Buffer buffer;
    char text[120];
    int geometry, rc, post = -99, x, y;
    (void)cls;
    if (!win) return (*env)->NewStringUTF(env, "no window");
    geometry = ANativeWindow_setBuffersGeometry(win, 32, 16, WINDOW_FORMAT_RGB_565);
    memset(&buffer, 0, sizeof(buffer));
    rc = ANativeWindow_lock(win, &buffer, NULL);
    if (rc == 0) {
        for (y = 0; y < buffer.height; y++) {
            uint16_t *row = (uint16_t *)buffer.bits + (size_t)y * (size_t)buffer.stride;
            static const uint16_t colours[4] = { 0xF800, 0x07E0, 0x001F, 0xFFFF };
            for (x = 0; x < buffer.width; x++) row[x] = colours[quarter_of(x, y, buffer.width, buffer.height)];
        }
        post = ANativeWindow_unlockAndPost(win);
    }
    snprintf(text, sizeof(text), "%dx%d stride=%d format=%d geometry=%d rc=%d post=%d", buffer.width, buffer.height, buffer.stride, buffer.format, geometry, rc, post);
    ANativeWindow_release(win);
    return (*env)->NewStringUTF(env, text);
}

/*
 * EGL14's handles in native code, as Rive's renderer has them (Spotify's app.rive.core.RenderContextGL and its
 * librive-android.so): the Java side makes the display and an OpenGL ES 2 context through android.opengl.EGL14 and hands
 * their getNativeHandle() here. Native code finds the context's configuration (EGL_CONFIG_ID), makes a 1x1 pbuffer of its
 * own with it and makes the context current on it; says whether its current context and display are the Java side's; and
 * leaves the context current on no surface, for the Java side to see through EGL14.eglGetCurrentContext.
 */
JNIEXPORT jstring JNICALL Java_megler_test_natives_Windows_egl14Native(JNIEnv *env, jclass cls, jlong display, jlong context)
{
    static const EGLint one[] = { EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE };
    EGLDisplay d = (EGLDisplay)(intptr_t)display;
    EGLContext ctx = (EGLContext)(intptr_t)context;
    EGLint id = 0, n = 0, attribs[] = { EGL_CONFIG_ID, 0, EGL_NONE };
    EGLConfig config = NULL;
    EGLSurface pbuffer = EGL_NO_SURFACE;
    int queried, made = 0, same = 0, released = 0;
    char text[160];
    (void)cls;
    queried = eglQueryContext(d, ctx, EGL_CONFIG_ID, &id);
    attribs[1] = id;
    if (queried && eglChooseConfig(d, attribs, &config, 1, &n) && n == 1) pbuffer = eglCreatePbufferSurface(d, config, one);
    if (pbuffer != EGL_NO_SURFACE) made = eglMakeCurrent(d, pbuffer, pbuffer, ctx);
    if (made) {
        same = eglGetCurrentContext() == ctx && eglGetCurrentDisplay() == d;
        glClearColor(0, 0, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        released = eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT) && eglGetCurrentContext() == EGL_NO_CONTEXT;
    }
    if (pbuffer != EGL_NO_SURFACE) eglDestroySurface(d, pbuffer);
    snprintf(text, sizeof(text), "queried=%d config=%d pbuffer=%d made=%d same=%d released=%d error=0x%x", queried, n, pbuffer != EGL_NO_SURFACE, made, same,
             released, eglGetError());
    return (*env)->NewStringUTF(env, text);
}

/* Native code's current context, as a handle EGL14 gives Java (EGLContext.getNativeHandle()): 0 for none. */
JNIEXPORT jlong JNICALL Java_megler_test_natives_Windows_currentContext(JNIEnv *env, jclass cls)
{
    (void)env;
    (void)cls;
    return (jlong)(intptr_t)eglGetCurrentContext();
}

/* The Java side's context made current by native code on no surface (Java then asks EGL14 which context is current). */
JNIEXPORT jboolean JNICALL Java_megler_test_natives_Windows_makeCurrent(JNIEnv *env, jclass cls, jlong display, jlong context)
{
    (void)env;
    (void)cls;
    return eglMakeCurrent((EGLDisplay)(intptr_t)display, EGL_NO_SURFACE, EGL_NO_SURFACE, (EGLContext)(intptr_t)context);
}

/*
 * A window surface EGL14 made on the TextureView's Surface, drawn and swapped by native code (Rive draws its cards so): the
 * Java side's context made current on it, the frame cleared to blue, one swap. What each step gave.
 */
JNIEXPORT jstring JNICALL Java_megler_test_natives_Windows_egl14Swap(JNIEnv *env, jclass cls, jlong display, jlong surface, jlong context)
{
    EGLDisplay d = (EGLDisplay)(intptr_t)display;
    EGLSurface s = (EGLSurface)(intptr_t)surface;
    EGLint w = 0, h = 0;
    int made, swapped = 0;
    char text[120];
    (void)cls;
    made = eglMakeCurrent(d, s, s, (EGLContext)(intptr_t)context);
    if (made) {
        eglQuerySurface(d, s, EGL_WIDTH, &w);
        eglQuerySurface(d, s, EGL_HEIGHT, &h);
        glViewport(0, 0, w, h);
        glClearColor(0, 0, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        swapped = eglSwapBuffers(d, s);
    }
    snprintf(text, sizeof(text), "surface %dx%d made=%d swapped=%d error=0x%x", w, h, made, swapped, eglGetError());
    eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    return (*env)->NewStringUTF(env, text);
}
