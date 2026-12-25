/*
 * DAVA's render loop on a SurfaceView's window, as World of Tanks Blitz draws (its dava.framework's android_gl.cpp, its
 * engine's render thread): the window's EGL surface and an OpenGL ES 3 context made on the thread that sets the window
 * up, made current there and let go of; then made current once on a render thread of the engine's own, which clears and
 * swaps frame after frame and makes nothing current between; and meanwhile a loader thread with a context of its own,
 * shared with the first and current with no surface (the game's log: "two threads have contexts of the app's display
 * current at once"). core/tests/mg_gl_tests.c (test_dava_window) hands it a window of a SurfaceView's and looks at what
 * the shell was given. Frame n is cleared to red n (n / 255), green 128.
 */
#include "t_abi.h"

typedef void *EGLDisplay, *EGLConfig, *EGLSurface, *EGLContext;
EGLDisplay eglGetDisplay(void *);
unsigned eglInitialize(EGLDisplay, int *, int *);
unsigned eglChooseConfig(EGLDisplay, const int *, EGLConfig *, int, int *);
EGLSurface eglCreateWindowSurface(EGLDisplay, EGLConfig, void *, const int *);
EGLContext eglCreateContext(EGLDisplay, EGLConfig, EGLContext, const int *);
unsigned eglMakeCurrent(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
unsigned eglSwapBuffers(EGLDisplay, EGLSurface);
EGLSurface eglGetCurrentSurface(int);
int eglGetError(void);
unsigned eglDestroySurface(EGLDisplay, EGLSurface);
unsigned eglDestroyContext(EGLDisplay, EGLContext);
void glClearColor(float, float, float, float);
void glClear(unsigned);
int pthread_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
int pthread_join(pthread_t, void **);
int usleep(unsigned);

enum { EGL_NONE = 0x3038, EGL_DRAW = 0x3059, EGL_READ = 0x305A, EGL_SURFACE_TYPE = 0x3033, EGL_WINDOW_BIT = 4, EGL_RENDERABLE_TYPE = 0x3040,
       EGL_RED_SIZE = 0x3024, EGL_GREEN_SIZE = 0x3023, EGL_BLUE_SIZE = 0x3022, EGL_DEPTH_SIZE = 0x3025, EGL_CONTEXT_CLIENT_VERSION = 0x3098 };

/* What the run found, as t_dava_run hands it back: see there. */
typedef struct dava {
    EGLDisplay d;
    EGLSurface surf;
    EGLContext ctx, loader_ctx;
    int frames;
    void (*after_swap)(int frame);
    volatile int loader_up, render_done;
    int *out;
} dava;

static void *loader_main(void *p)
{
    dava *v = (dava *)p;
    v->out[6] = eglMakeCurrent(v->d, 0, 0, v->loader_ctx) != 0;
    v->loader_up = 1;
    while (!v->render_done) usleep(1000);
    eglMakeCurrent(v->d, 0, 0, 0);
    return 0;
}

static void *render_main(void *p)
{
    dava *v = (dava *)p;
    int n;
    if (!eglMakeCurrent(v->d, v->surf, v->surf, v->ctx)) {
        v->out[2] = eglGetError();
        return 0;
    }
    for (n = 1; n <= v->frames; n++) {
        glClearColor((float)n / 255.0f, 128.0f / 255.0f, 0, 1);
        glClear(0x4000);
        if (!eglSwapBuffers(v->d, v->surf)) {
            v->out[1] = n;
            v->out[2] = eglGetError();
            break;
        }
        v->out[0]++;
        if (v->after_swap) v->after_swap(n);
    }
    /* Still the window's surface current, as the app's books have it. */
    v->out[3] = eglGetCurrentSurface(EGL_DRAW) == v->surf;
    v->out[4] = eglGetCurrentSurface(EGL_READ) == v->surf;
    eglMakeCurrent(v->d, 0, 0, 0);
    return 0;
}

/*
 * `frames` frames on `window` (an ANativeWindow *), `after_swap` (may be NULL) called on the render thread after each swap
 * that went through. out[0] the swaps that went through, out[1] the frame whose swap was refused (0: none), out[2] its EGL
 * error, out[3] and out[4] whether the window's surface was still the render thread's draw and read surface after its
 * frames, out[5] whether the surface and the contexts were made and made current on the calling thread, out[6] whether the
 * loader's context was made current. 0, or -1 where a thread could not be started.
 */
int t_dava_run(void *window, int frames, void (*after_swap)(int frame), int *out)
{
    static const int config_attribs[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, 0x40, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
                                          EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_NONE };
    static const int es3[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    dava v;
    EGLConfig config = 0;
    int n = 0, i;
    pthread_t loader, render;
    char *z = (char *)&v;
    for (i = 0; i < (int)sizeof(v); i++) z[i] = 0;
    for (i = 0; i < 7; i++) out[i] = 0;
    v.out = out;
    v.frames = frames;
    v.after_swap = after_swap;
    v.d = eglGetDisplay(0);
    eglInitialize(v.d, 0, 0);
    if (!eglChooseConfig(v.d, config_attribs, &config, 1, &n) || n < 1) return 0;
    v.surf = eglCreateWindowSurface(v.d, config, window, 0);
    v.ctx = eglCreateContext(v.d, config, 0, es3);
    v.loader_ctx = v.ctx ? eglCreateContext(v.d, config, v.ctx, es3) : 0;
    /* Made current where it was made, and let go of for the render thread (DAVA's android_gl_init, then the render loop's acquire). */
    out[5] = v.surf && v.ctx && v.loader_ctx && eglMakeCurrent(v.d, v.surf, v.surf, v.ctx) && eglMakeCurrent(v.d, 0, 0, 0);
    if (!out[5]) return 0;
    if (pthread_create(&loader, 0, loader_main, &v) != 0) return -1;
    while (!v.loader_up) usleep(1000);
    if (pthread_create(&render, 0, render_main, &v) != 0) {
        v.render_done = 1;
        pthread_join(loader, 0);
        return -1;
    }
    pthread_join(render, 0);
    v.render_done = 1;
    pthread_join(loader, 0);
    eglDestroySurface(v.d, v.surf);
    eglDestroyContext(v.d, v.loader_ctx);
    eglDestroyContext(v.d, v.ctx);
    return 0;
}
