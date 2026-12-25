/*
 * EGL over EAGL.
 *
 * Android's EGL is a display, configurations, surfaces and contexts; iOS has
 * contexts (EAGLContext) and nothing else: no default framebuffer, no
 * surfaces, no configurations. So:
 *
 * - A surface is renderbuffers: a colour one (from the shell's CAEAGLLayer
 *   for the app's window, plain storage for a pbuffer) and depth and stencil
 *   ones as its configuration says. Renderbuffers belong to a sharegroup, and
 *   every context made here is in one sharegroup.
 * - Framebuffer objects do not travel between contexts, so a surface has a
 *   framebuffer of its own in every context it has been current with, made
 *   the first time, with the surface's renderbuffers attached.
 * - What Android calls framebuffer 0, the current surface, is that
 *   framebuffer: glBindFramebuffer(0) binds it, and asking which framebuffer
 *   is bound says 0 while it is. The few calls that name the default
 *   framebuffer's buffers by Android's names (GL_BACK, GL_COLOR_EXT) are
 *   translated while it is bound.
 * - The first time a context is made current EGL sets its viewport and
 *   scissor to the surface; iOS leaves them empty, and an app that relies on
 *   EGL's would draw nothing.
 *
 * Every context is made with the API of the device's best (OpenGL ES 3 where
 * iOS 7 and an A7 give it, else 2), whatever version the app asked for: one
 * sharegroup takes contexts of one API only, and an OpenGL ES 3 context runs
 * an app written for 2. The version the app asked for is what it is told.
 *
 * Called from the core, built to Android's calling convention: every function
 * here takes 32-bit arguments only, which both conventions pass alike, except
 * eglClientWaitSyncKHR, which says how it takes its 64-bit one.
 */
#import "MGEGL.h"

#import "MGCore.h"

#import <OpenGLES/EAGL.h>
#import <OpenGLES/EAGLDrawable.h>
#import <OpenGLES/ES2/gl.h>
#import <OpenGLES/ES2/glext.h>
#import <UIKit/UIKit.h>

#include <dlfcn.h>
#include <pthread.h>

typedef int EGLint;
typedef unsigned EGLBoolean, EGLenum;

#define EGL_SUCCESS 0x3000
#define EGL_NOT_INITIALIZED 0x3001
#define EGL_BAD_ACCESS 0x3002
#define EGL_BAD_ALLOC 0x3003
#define EGL_BAD_ATTRIBUTE 0x3004
#define EGL_BAD_CONFIG 0x3005
#define EGL_BAD_CONTEXT 0x3006
#define EGL_BAD_DISPLAY 0x3008
#define EGL_BAD_MATCH 0x3009
#define EGL_BAD_NATIVE_WINDOW 0x300B
#define EGL_BAD_PARAMETER 0x300C
#define EGL_BAD_SURFACE 0x300D
#define EGL_BUFFER_SIZE 0x3020
#define EGL_ALPHA_SIZE 0x3021
#define EGL_BLUE_SIZE 0x3022
#define EGL_GREEN_SIZE 0x3023
#define EGL_RED_SIZE 0x3024
#define EGL_DEPTH_SIZE 0x3025
#define EGL_STENCIL_SIZE 0x3026
#define EGL_CONFIG_CAVEAT 0x3027
#define EGL_CONFIG_ID 0x3028
#define EGL_LEVEL 0x3029
#define EGL_MAX_PBUFFER_HEIGHT 0x302A
#define EGL_MAX_PBUFFER_PIXELS 0x302B
#define EGL_MAX_PBUFFER_WIDTH 0x302C
#define EGL_NATIVE_RENDERABLE 0x302D
#define EGL_NATIVE_VISUAL_ID 0x302E
#define EGL_NATIVE_VISUAL_TYPE 0x302F
#define EGL_SAMPLES 0x3031
#define EGL_SAMPLE_BUFFERS 0x3032
#define EGL_SURFACE_TYPE 0x3033
#define EGL_TRANSPARENT_TYPE 0x3034
#define EGL_TRANSPARENT_BLUE_VALUE 0x3035
#define EGL_TRANSPARENT_GREEN_VALUE 0x3036
#define EGL_TRANSPARENT_RED_VALUE 0x3037
#define EGL_NONE 0x3038
#define EGL_BIND_TO_TEXTURE_RGB 0x3039
#define EGL_BIND_TO_TEXTURE_RGBA 0x303A
#define EGL_MIN_SWAP_INTERVAL 0x303B
#define EGL_MAX_SWAP_INTERVAL 0x303C
#define EGL_LUMINANCE_SIZE 0x303D
#define EGL_ALPHA_MASK_SIZE 0x303E
#define EGL_COLOR_BUFFER_TYPE 0x303F
#define EGL_RENDERABLE_TYPE 0x3040
#define EGL_MATCH_NATIVE_PIXMAP 0x3041
#define EGL_CONFORMANT 0x3042
#define EGL_RGB_BUFFER 0x308E
#define EGL_DONT_CARE (-1)
#define EGL_VENDOR 0x3053
#define EGL_VERSION 0x3054
#define EGL_EXTENSIONS 0x3055
#define EGL_CLIENT_APIS 0x308D
#define EGL_HEIGHT 0x3056
#define EGL_WIDTH 0x3057
#define EGL_LARGEST_PBUFFER 0x3058
#define EGL_DRAW 0x3059
#define EGL_READ 0x305A
#define EGL_RENDER_BUFFER 0x3086
#define EGL_BACK_BUFFER 0x3084
#define EGL_SWAP_BEHAVIOR 0x3093
#define EGL_BUFFER_DESTROYED 0x3095
#define EGL_HORIZONTAL_RESOLUTION 0x3090
#define EGL_VERTICAL_RESOLUTION 0x3091
#define EGL_PIXEL_ASPECT_RATIO 0x3092
#define EGL_MULTISAMPLE_RESOLVE 0x3099
#define EGL_MULTISAMPLE_RESOLVE_DEFAULT 0x309A
#define EGL_TEXTURE_FORMAT 0x3080
#define EGL_TEXTURE_TARGET 0x3081
#define EGL_NO_TEXTURE 0x305C
#define EGL_CONTEXT_CLIENT_VERSION 0x3098
#define EGL_CONTEXT_CLIENT_TYPE 0x3097
#define EGL_OPENGL_ES_API 0x30A0
#define EGL_OPENGL_ES_BIT 1
#define EGL_OPENGL_ES2_BIT 4
#define EGL_OPENGL_ES3_BIT 0x40
#define EGL_PBUFFER_BIT 1
#define EGL_WINDOW_BIT 4
#define EGL_RECORDABLE_ANDROID 0x3142
#define EGL_FRAMEBUFFER_TARGET_ANDROID 0x3147
#define EGL_DEVICE_EXT 0x322C
#define EGL_D3D11_DEVICE_ANGLE 0x33A1
#define EGL_D3D_TEXTURE_ANGLE 0x33A3
#define EGL_SYNC_FENCE_KHR 0x30F9
#define EGL_SYNC_TYPE_KHR 0x30F7
#define EGL_SYNC_STATUS_KHR 0x30F1
#define EGL_SIGNALED_KHR 0x30F2
#define EGL_UNSIGNALED_KHR 0x30F3
#define EGL_SYNC_CONDITION_KHR 0x30F8
#define EGL_SYNC_PRIOR_COMMANDS_COMPLETE_KHR 0x30F0
#define EGL_TIMEOUT_EXPIRED_KHR 0x30F5
#define EGL_CONDITION_SATISFIED_KHR 0x30F6
#define EGL_SYNC_FLUSH_COMMANDS_BIT_KHR 0x0001

/* Android's names for the default framebuffer's buffers (GL_EXT_discard_framebuffer, OpenGL ES 3). */
#define GL_COLOR_ 0x1800
#define GL_DEPTH_ 0x1801
#define GL_STENCIL_ 0x1802
#define GL_BACK_ 0x0405
#define GL_DRAW_FRAMEBUFFER_ 0x8CA9
#define GL_READ_FRAMEBUFFER_ 0x8CA8
#define GL_DRAW_FRAMEBUFFER_BINDING_ 0x8CA6
#define GL_READ_FRAMEBUFFER_BINDING_ 0x8CAA
#define GL_DEPTH_STENCIL_ATTACHMENT_ 0x821A

/* ---------------------------------------------------------------- objects */

typedef struct mgconfig {
    EGLint id, r, g, b, a, depth, stencil, visual;
} mgconfig;

/* RGBA first: what Android lists first, and what apps that take the first configuration they are offered get. */
static const mgconfig g_configs[] = {
    { 1, 8, 8, 8, 8, 24, 8, 1 },
    { 2, 8, 8, 8, 8, 24, 0, 1 },
    { 3, 8, 8, 8, 8, 16, 0, 1 },
    { 4, 8, 8, 8, 8, 0, 0, 1 },
    { 5, 8, 8, 8, 0, 24, 8, 2 },
    { 6, 8, 8, 8, 0, 24, 0, 2 },
    { 7, 8, 8, 8, 0, 16, 0, 2 },
    { 8, 8, 8, 8, 0, 0, 0, 2 },
    { 9, 5, 6, 5, 0, 24, 8, 4 },
    { 10, 5, 6, 5, 0, 16, 0, 4 },
    { 11, 5, 6, 5, 0, 0, 0, 4 },
    { 12, 8, 8, 8, 8, 0, 8, 1 },
};
#define NCONFIGS (int)(sizeof(g_configs) / sizeof(g_configs[0]))

typedef struct mgcontext mgcontext;

#define MAX_FBOS 8
typedef struct mgsurface {
    const mgconfig *config;
    int width, height;
    GLuint color, depth, stencil;      /* renderbuffers of the sharegroup; depth == stencil when packed */
    void *layer;                       /* the CAEAGLLayer, retained; NULL for a pbuffer */
    struct {
        mgcontext *ctx;
        GLuint fbo;
    } fbos[MAX_FBOS];
    int current;                       /* contexts it is current with */
    bool doomed;                       /* destroyed by the app while current: goes when it is no longer */
} mgsurface;

struct mgcontext {
    void *eagl;                        /* EAGLContext, retained */
    EGLint version;                    /* as the app asked */
    const mgconfig *config;
    mgsurface *draw, *read;
    bool viewport_set;                 /* EGL has set the viewport and scissor once */
    GLuint app_draw, app_read;         /* what the app has bound; 0 for the default framebuffer */
    int current;                       /* threads it is current on: 0 or 1 */
    bool doomed;
};

typedef struct thread_state {
    mgcontext *ctx;
    EGLint error;
} thread_state;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_key_t g_key;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static int g_display_token;
static bool g_initialized;
static EAGLRenderingAPI g_api;
static EAGLContext *g_root;            /* the sharegroup's, current only under g_lock on the thread that needs it */

static void make_key(void) { pthread_key_create(&g_key, free); }

static thread_state *me(void)
{
    thread_state *t;
    pthread_once(&g_once, make_key);
    t = (thread_state *)pthread_getspecific(g_key);
    if (!t) {
        t = (thread_state *)calloc(1, sizeof(*t));
        pthread_setspecific(g_key, t);
    }
    return t;
}

static void set_error(EGLint e) { me()->error = e; }

static bool good_display(void *d) { return d == &g_display_token; }

static const mgconfig *config_of(void *c)
{
    const mgconfig *k = (const mgconfig *)c;
    return k >= g_configs && k < g_configs + NCONFIGS ? k : NULL;
}

/* Runs `fn` with the sharegroup's own context current on this thread, then puts back whatever was. Under g_lock. */
static void with_root(void (^fn)(void))
{
    EAGLContext *was = [EAGLContext currentContext];
    [EAGLContext setCurrentContext:g_root];
    fn();
    glFlush();
    [EAGLContext setCurrentContext:was];
}

/* ---------------------------------------------------------------- display */

static void *e_GetPlatformDisplayEXT(EGLenum platform, void *native, const EGLint *attribs) { return &g_display_token; }
static void *e_GetPlatformDisplay(EGLenum platform, void *native, const intptr_t *attribs) { return &g_display_token; }
static void *e_GetDisplay(void *native) { return &g_display_token; }

static EGLBoolean e_Initialize(void *d, EGLint *major, EGLint *minor)
{
    if (!good_display(d)) {
        set_error(EGL_BAD_DISPLAY);
        return 0;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_initialized) {
        g_root = [[EAGLContext alloc] initWithAPI:kEAGLRenderingAPIOpenGLES3];
        g_api = kEAGLRenderingAPIOpenGLES3;
        if (!g_root) {
            g_root = [[EAGLContext alloc] initWithAPI:kEAGLRenderingAPIOpenGLES2];
            g_api = kEAGLRenderingAPIOpenGLES2;
        }
        g_initialized = g_root != nil;
        MGLog(@"egl-eagl: EGL over EAGL, OpenGL ES %d%s", g_api == kEAGLRenderingAPIOpenGLES3 ? 3 : 2, g_root ? "" : " -- no context could be made");
    }
    pthread_mutex_unlock(&g_lock);
    if (!g_initialized) {
        set_error(EGL_NOT_INITIALIZED);
        return 0;
    }
    if (major) *major = 1;
    if (minor) *minor = 4;
    set_error(EGL_SUCCESS);
    return 1;
}

static EGLBoolean e_Terminate(void *d) { return good_display(d); }

static EGLint e_GetError(void)
{
    thread_state *t = me();
    EGLint e = t->error ? t->error : EGL_SUCCESS;
    t->error = EGL_SUCCESS;
    return e;
}

static const char *e_QueryString(void *d, EGLint name)
{
    switch (name) {
    case EGL_VENDOR: return "Megler (EAGL)";
    case EGL_VERSION: return "1.4 Megler";
    case EGL_CLIENT_APIS: return "OpenGL_ES";
    case EGL_EXTENSIONS: return "EGL_KHR_fence_sync EGL_EXT_device_query EGL_EXT_platform_base EGL_KHR_surfaceless_context";
    }
    set_error(EGL_BAD_PARAMETER);
    return NULL;
}

/* The core asks for ANGLE's Direct3D device to decide that the shell shows its frames: a token stands for one. */
static EGLBoolean e_QueryDisplayAttribEXT(void *d, EGLint attribute, intptr_t *value)
{
    if (attribute != EGL_DEVICE_EXT) {
        set_error(EGL_BAD_ATTRIBUTE);
        return 0;
    }
    *value = (intptr_t)&g_root;
    return 1;
}

static EGLBoolean e_QueryDeviceAttribEXT(void *device, EGLint attribute, intptr_t *value)
{
    if (attribute != EGL_D3D11_DEVICE_ANGLE) {
        set_error(EGL_BAD_ATTRIBUTE);
        return 0;
    }
    *value = (intptr_t)&g_root;
    return 1;
}

/* --------------------------------------------------------- configurations */

static EGLint renderable(void) { return EGL_OPENGL_ES_BIT | EGL_OPENGL_ES2_BIT | (g_api == kEAGLRenderingAPIOpenGLES3 ? EGL_OPENGL_ES3_BIT : 0); }

static bool attrib_of(const mgconfig *c, EGLint name, EGLint *value)
{
    switch (name) {
    case EGL_CONFIG_ID: *value = c->id; return true;
    case EGL_BUFFER_SIZE: *value = c->r + c->g + c->b + c->a; return true;
    case EGL_RED_SIZE: *value = c->r; return true;
    case EGL_GREEN_SIZE: *value = c->g; return true;
    case EGL_BLUE_SIZE: *value = c->b; return true;
    case EGL_ALPHA_SIZE: *value = c->a; return true;
    case EGL_DEPTH_SIZE: *value = c->depth; return true;
    case EGL_STENCIL_SIZE: *value = c->stencil; return true;
    case EGL_NATIVE_VISUAL_ID: *value = c->visual; return true;
    case EGL_SURFACE_TYPE: *value = EGL_WINDOW_BIT | EGL_PBUFFER_BIT; return true;
    case EGL_RENDERABLE_TYPE: case EGL_CONFORMANT: *value = renderable(); return true;
    case EGL_COLOR_BUFFER_TYPE: *value = EGL_RGB_BUFFER; return true;
    case EGL_CONFIG_CAVEAT: case EGL_TRANSPARENT_TYPE: *value = EGL_NONE; return true;
    case EGL_MAX_PBUFFER_WIDTH: case EGL_MAX_PBUFFER_HEIGHT: *value = 4096; return true;
    case EGL_MAX_PBUFFER_PIXELS: *value = 4096 * 4096; return true;
    case EGL_MIN_SWAP_INTERVAL: *value = 0; return true;
    case EGL_MAX_SWAP_INTERVAL: *value = 1; return true;
    case EGL_NATIVE_RENDERABLE: case EGL_RECORDABLE_ANDROID: case EGL_FRAMEBUFFER_TARGET_ANDROID: *value = 1; return true;
    case EGL_SAMPLES: case EGL_SAMPLE_BUFFERS: case EGL_LEVEL: case EGL_LUMINANCE_SIZE: case EGL_ALPHA_MASK_SIZE:
    case EGL_BIND_TO_TEXTURE_RGB: case EGL_BIND_TO_TEXTURE_RGBA: case EGL_NATIVE_VISUAL_TYPE: case EGL_TRANSPARENT_RED_VALUE:
    case EGL_TRANSPARENT_GREEN_VALUE: case EGL_TRANSPARENT_BLUE_VALUE: *value = 0; return true;
    }
    return false;
}

static EGLBoolean e_GetConfigAttrib(void *d, void *config, EGLint name, EGLint *value)
{
    const mgconfig *c = config_of(config);
    if (!c) {
        set_error(EGL_BAD_CONFIG);
        return 0;
    }
    if (!attrib_of(c, name, value)) {
        set_error(EGL_BAD_ATTRIBUTE);
        return 0;
    }
    return 1;
}

static EGLBoolean e_GetConfigs(void *d, void **configs, EGLint size, EGLint *count)
{
    int i, n = 0;
    if (!good_display(d)) {
        set_error(EGL_BAD_DISPLAY);
        return 0;
    }
    for (i = 0; i < NCONFIGS; i++) {
        if (configs && n < size) configs[n] = (void *)&g_configs[i];
        if (configs && n >= size) break;
        n++;
    }
    *count = n;
    return 1;
}

/* EGL's order: larger colour (of the components asked for) first, then smaller buffers, depth and stencil. */
static const EGLint *g_sort_attribs;

static int color_bits(const mgconfig *c, const EGLint *attribs)
{
    int bits = 0;
    bool r = false, g = false, b = false, a = false;
    for (; attribs && attribs[0] != EGL_NONE; attribs += 2) {
        if (attribs[1] == 0 || attribs[1] == EGL_DONT_CARE) continue;
        if (attribs[0] == EGL_RED_SIZE) r = true;
        if (attribs[0] == EGL_GREEN_SIZE) g = true;
        if (attribs[0] == EGL_BLUE_SIZE) b = true;
        if (attribs[0] == EGL_ALPHA_SIZE) a = true;
    }
    if (r) bits += c->r;
    if (g) bits += c->g;
    if (b) bits += c->b;
    if (a) bits += c->a;
    return bits;
}

static int by_egl_order(const void *x, const void *y)
{
    const mgconfig *a = *(const mgconfig *const *)x, *b = *(const mgconfig *const *)y;
    int ca = color_bits(a, g_sort_attribs), cb = color_bits(b, g_sort_attribs);
    if (ca != cb) return cb - ca;
    if (a->r + a->g + a->b + a->a != b->r + b->g + b->b + b->a) return (a->r + a->g + a->b + a->a) - (b->r + b->g + b->b + b->a);
    if (a->depth != b->depth) return a->depth - b->depth;
    if (a->stencil != b->stencil) return a->stencil - b->stencil;
    return a->id - b->id;
}

static EGLBoolean e_ChooseConfig(void *d, const EGLint *attribs, void **configs, EGLint size, EGLint *count)
{
    const mgconfig *found[NCONFIGS];
    int i, n = 0;
    if (!good_display(d)) {
        set_error(EGL_BAD_DISPLAY);
        return 0;
    }
    for (i = 0; i < NCONFIGS; i++) {
        const mgconfig *c = &g_configs[i];
        const EGLint *a;
        bool ok = true;
        for (a = attribs; a && a[0] != EGL_NONE && ok; a += 2) {
            EGLint have = 0, want = a[1];
            if (want == EGL_DONT_CARE) continue;
            switch (a[0]) {
            case EGL_RED_SIZE: case EGL_GREEN_SIZE: case EGL_BLUE_SIZE: case EGL_ALPHA_SIZE: case EGL_DEPTH_SIZE:
            case EGL_STENCIL_SIZE: case EGL_BUFFER_SIZE: case EGL_SAMPLES: case EGL_SAMPLE_BUFFERS:
            case EGL_LUMINANCE_SIZE: case EGL_ALPHA_MASK_SIZE:
                attrib_of(c, a[0], &have);
                ok = have >= want;
                break;
            case EGL_SURFACE_TYPE: case EGL_RENDERABLE_TYPE: case EGL_CONFORMANT:
                attrib_of(c, a[0], &have);
                ok = (have & want) == want;
                break;
            case EGL_CONFIG_ID: case EGL_NATIVE_VISUAL_ID:
                attrib_of(c, a[0], &have);
                ok = have == want;
                break;
            case EGL_CONFIG_CAVEAT: case EGL_TRANSPARENT_TYPE: case EGL_COLOR_BUFFER_TYPE:
                attrib_of(c, a[0], &have);
                ok = have == want;
                break;
            case EGL_BIND_TO_TEXTURE_RGB: case EGL_BIND_TO_TEXTURE_RGBA:
                ok = want == 0;
                break;
            default:
                /* (Android's RECORDABLE and FRAMEBUFFER_TARGET, and anything else: every configuration has it.) */
                break;
            }
        }
        if (ok) found[n++] = c;
    }
    g_sort_attribs = attribs;
    pthread_mutex_lock(&g_lock);
    qsort(found, (size_t)n, sizeof(found[0]), by_egl_order);
    pthread_mutex_unlock(&g_lock);
    if (configs) {
        for (i = 0; i < n && i < size; i++) configs[i] = (void *)found[i];
        *count = n < size ? n : size;
    } else {
        *count = n;
    }
    return 1;
}

/* --------------------------------------------------------------- surfaces */

/* The depth and stencil renderbuffers of a configuration, in the sharegroup. Under g_lock, with the root context current. */
static void make_depth(mgsurface *s)
{
    const mgconfig *c = s->config;
    if (c->depth && c->stencil) {
        glGenRenderbuffers(1, &s->depth);
        glBindRenderbuffer(GL_RENDERBUFFER, s->depth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8_OES, s->width, s->height);
        s->stencil = s->depth;
    } else if (c->depth) {
        glGenRenderbuffers(1, &s->depth);
        glBindRenderbuffer(GL_RENDERBUFFER, s->depth);
        glRenderbufferStorage(GL_RENDERBUFFER, c->depth > 16 ? GL_DEPTH_COMPONENT24_OES : GL_DEPTH_COMPONENT16, s->width, s->height);
    } else if (c->stencil) {
        glGenRenderbuffers(1, &s->stencil);
        glBindRenderbuffer(GL_RENDERBUFFER, s->stencil);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_STENCIL_INDEX8, s->width, s->height);
    }
}

static void *e_CreatePbufferSurface(void *d, void *config, const EGLint *attribs)
{
    const mgconfig *c = config_of(config);
    mgsurface *s;
    if (!good_display(d) || !g_initialized) {
        set_error(EGL_BAD_DISPLAY);
        return NULL;
    }
    if (!c) {
        set_error(EGL_BAD_CONFIG);
        return NULL;
    }
    s = (mgsurface *)calloc(1, sizeof(*s));
    s->config = c;
    s->width = s->height = 1;
    for (; attribs && attribs[0] != EGL_NONE; attribs += 2) {
        if (attribs[0] == EGL_WIDTH) s->width = attribs[1] > 0 ? attribs[1] : 1;
        if (attribs[0] == EGL_HEIGHT) s->height = attribs[1] > 0 ? attribs[1] : 1;
    }
    pthread_mutex_lock(&g_lock);
    with_root(^{
        GLint was;
        glGetIntegerv(GL_RENDERBUFFER_BINDING, &was);
        glGenRenderbuffers(1, &s->color);
        glBindRenderbuffer(GL_RENDERBUFFER, s->color);
        glRenderbufferStorage(GL_RENDERBUFFER, c->r == 5 ? GL_RGB565 : c->a ? GL_RGBA8_OES : GL_RGB8_OES, s->width, s->height);
        make_depth(s);
        glBindRenderbuffer(GL_RENDERBUFFER, (GLuint)was);
    });
    pthread_mutex_unlock(&g_lock);
    set_error(EGL_SUCCESS);
    return s;
}

/* The app's window: the shell's CAEAGLLayer, handed over as ANGLE would take a Direct3D texture. */
static void *e_CreatePbufferFromClientBuffer(void *d, EGLenum type, void *buffer, void *config, const EGLint *attribs)
{
    const mgconfig *c = config_of(config);
    __block mgsurface *s;
    __block bool ok = false;
    if (!good_display(d) || !g_initialized) {
        set_error(EGL_BAD_DISPLAY);
        return NULL;
    }
    if (!c) {
        set_error(EGL_BAD_CONFIG);
        return NULL;
    }
    if (type != EGL_D3D_TEXTURE_ANGLE || !buffer) {
        set_error(EGL_BAD_PARAMETER);
        return NULL;
    }
    s = (mgsurface *)calloc(1, sizeof(*s));
    s->config = c;
    s->layer = (void *)CFBridgingRetain((__bridge CAEAGLLayer *)buffer);
    pthread_mutex_lock(&g_lock);
    with_root(^{
        GLint was, w = 0, h = 0;
        glGetIntegerv(GL_RENDERBUFFER_BINDING, &was);
        glGenRenderbuffers(1, &s->color);
        glBindRenderbuffer(GL_RENDERBUFFER, s->color);
        ok = [g_root renderbufferStorage:GL_RENDERBUFFER fromDrawable:(__bridge CAEAGLLayer *)s->layer];
        glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_WIDTH, &w);
        glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_HEIGHT, &h);
        s->width = w;
        s->height = h;
        if (ok && w > 0 && h > 0) make_depth(s);
        glBindRenderbuffer(GL_RENDERBUFFER, (GLuint)was);
    });
    pthread_mutex_unlock(&g_lock);
    if (!ok || s->width <= 0 || s->height <= 0) {
        MGLog(@"egl-eagl: the layer gave no storage for the window's colour (%dx%d)", s->width, s->height);
        CFBridgingRelease(s->layer);
        free(s);
        set_error(EGL_BAD_ALLOC);
        return NULL;
    }
    MGLog(@"egl-eagl: window surface %dx%d on the layer, configuration %d", s->width, s->height, c->id);
    set_error(EGL_SUCCESS);
    return s;
}

static void *e_CreateWindowSurface(void *d, void *config, void *window, const EGLint *attribs)
{
    /* The core makes window surfaces itself, of the shell's layer: nothing comes here with a window of its own. */
    set_error(EGL_BAD_NATIVE_WINDOW);
    return NULL;
}

/* Frees what a surface holds in the sharegroup. Under g_lock. Its framebuffers in contexts other than the current one stay. */
static void surface_free(mgsurface *s)
{
    with_root(^{
        if (s->color) glDeleteRenderbuffers(1, &s->color);
        if (s->depth) glDeleteRenderbuffers(1, &s->depth);
        if (s->stencil && s->stencil != s->depth) glDeleteRenderbuffers(1, &s->stencil);
    });
    if (s->layer) CFBridgingRelease(s->layer);
    free(s);
}

static EGLBoolean e_DestroySurface(void *d, void *surface)
{
    mgsurface *s = (mgsurface *)surface;
    if (!s) {
        set_error(EGL_BAD_SURFACE);
        return 0;
    }
    pthread_mutex_lock(&g_lock);
    if (s->current) s->doomed = true;
    else surface_free(s);
    pthread_mutex_unlock(&g_lock);
    return 1;
}

static EGLBoolean e_QuerySurface(void *d, void *surface, EGLint name, EGLint *value)
{
    mgsurface *s = (mgsurface *)surface;
    if (!s) {
        set_error(EGL_BAD_SURFACE);
        return 0;
    }
    switch (name) {
    case EGL_WIDTH: *value = s->width; return 1;
    case EGL_HEIGHT: *value = s->height; return 1;
    case EGL_CONFIG_ID: *value = s->config->id; return 1;
    case EGL_RENDER_BUFFER: *value = EGL_BACK_BUFFER; return 1;
    case EGL_SWAP_BEHAVIOR: *value = EGL_BUFFER_DESTROYED; return 1;
    case EGL_MULTISAMPLE_RESOLVE: *value = EGL_MULTISAMPLE_RESOLVE_DEFAULT; return 1;
    case EGL_HORIZONTAL_RESOLUTION: case EGL_VERTICAL_RESOLUTION: case EGL_PIXEL_ASPECT_RATIO: *value = EGL_DONT_CARE; return 1;
    case EGL_TEXTURE_FORMAT: case EGL_TEXTURE_TARGET: *value = EGL_NO_TEXTURE; return 1;
    case EGL_LARGEST_PBUFFER: *value = 0; return 1;
    }
    set_error(EGL_BAD_ATTRIBUTE);
    return 0;
}

static EGLBoolean e_SurfaceAttrib(void *d, void *surface, EGLint name, EGLint value) { return 1; }
static EGLBoolean e_QuerySurfacePointerANGLE(void *d, void *surface, EGLint name, void **value)
{
    set_error(EGL_BAD_PARAMETER);
    return 0;
}

/* --------------------------------------------------------------- contexts */

static void *e_CreateContext(void *d, void *config, void *share, const EGLint *attribs)
{
    mgcontext *c;
    EAGLContext *eagl;
    EGLint version = 1;
    if (!good_display(d) || !g_initialized) {
        set_error(EGL_BAD_DISPLAY);
        return NULL;
    }
    for (; attribs && attribs[0] != EGL_NONE; attribs += 2)
        if (attribs[0] == EGL_CONTEXT_CLIENT_VERSION) version = attribs[1];
    if (version == 3 && g_api != kEAGLRenderingAPIOpenGLES3) {
        set_error(EGL_BAD_CONFIG);
        return NULL;
    }
    eagl = [[EAGLContext alloc] initWithAPI:g_api sharegroup:g_root.sharegroup];
    if (!eagl) {
        set_error(EGL_BAD_ALLOC);
        return NULL;
    }
    c = (mgcontext *)calloc(1, sizeof(*c));
    c->eagl = (void *)CFBridgingRetain(eagl);
    c->version = version;
    c->config = config_of(config);
    set_error(EGL_SUCCESS);
    return c;
}

/* The framebuffer a surface has in a context, made with the surface's renderbuffers the first time. The context is current. Under g_lock. */
static GLuint fbo_in(mgsurface *s, mgcontext *c)
{
    int i, free_slot = -1;
    GLuint fbo = 0;
    GLint was;
    for (i = 0; i < MAX_FBOS; i++) {
        if (s->fbos[i].ctx == c) return s->fbos[i].fbo;
        if (!s->fbos[i].ctx && free_slot < 0) free_slot = i;
    }
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &was);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, s->color);
    if (s->depth) glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, s->depth);
    if (s->stencil) glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, s->stencil);
    {
        GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        MGLog(@"egl-eagl: framebuffer %u of a %dx%d surface in context %p: %s (0x%x), colour %u depth %u stencil %u", fbo, s->width, s->height,
              (void *)c, st == GL_FRAMEBUFFER_COMPLETE ? "complete" : "NOT COMPLETE", st, s->color, s->depth, s->stencil);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)was);
    if (free_slot >= 0) {
        s->fbos[free_slot].ctx = c;
        s->fbos[free_slot].fbo = fbo;
    }
    return fbo;
}

/* The current context's framebuffer for what Android calls 0 (its draw or its read surface); 0 when it has none. */
static GLuint default_fbo(bool read)
{
    mgcontext *c = me()->ctx;
    mgsurface *s;
    GLuint fbo = 0;
    if (!c) return 0;
    s = read ? c->read : c->draw;
    if (!s) return 0;
    pthread_mutex_lock(&g_lock);
    fbo = fbo_in(s, c);
    pthread_mutex_unlock(&g_lock);
    return fbo;
}

static void context_free(mgcontext *c)
{
    CFBridgingRelease(c->eagl);
    free(c);
}

static void release_current(mgcontext *c)
{
    mgsurface *draw = c->draw, *read = c->read;
    c->current = 0;
    if (draw) {
        draw->current--;
        if (draw->doomed && !draw->current) surface_free(draw);
    }
    if (read && read != draw) {
        read->current--;
        if (read->doomed && !read->current) surface_free(read);
    }
    c->draw = c->read = NULL;
    if (c->doomed) context_free(c);
}

static EGLBoolean e_MakeCurrent(void *d, void *draw, void *read, void *context)
{
    thread_state *t = me();
    mgcontext *c = (mgcontext *)context, *old = t->ctx;
    mgsurface *ds = (mgsurface *)draw, *rs = (mgsurface *)read;
    if (c && c->current && c != old) {
        set_error(EGL_BAD_ACCESS);
        return 0;
    }
    pthread_mutex_lock(&g_lock);
    if (old) {
        /* What the old context draws is finished before another thread may take it. */
        glFlush();
        release_current(old);
    }
    t->ctx = NULL;
    if (!c) {
        [EAGLContext setCurrentContext:nil];
        pthread_mutex_unlock(&g_lock);
        set_error(EGL_SUCCESS);
        return 1;
    }
    if (![EAGLContext setCurrentContext:(__bridge EAGLContext *)c->eagl]) {
        pthread_mutex_unlock(&g_lock);
        set_error(EGL_BAD_CONTEXT);
        return 0;
    }
    c->current = 1;
    c->draw = ds;
    c->read = rs ? rs : ds;
    if (ds) ds->current++;
    if (c->read && c->read != ds) c->read->current++;
    t->ctx = c;
    if (ds) {
        GLuint fbo = fbo_in(ds, c);
        /* Framebuffer 0, as the app sees it, is now this surface: bound unless the app has a framebuffer of its own bound. */
        if (!c->app_draw) glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        if (!c->viewport_set) {
            c->viewport_set = true;
            glViewport(0, 0, ds->width, ds->height);
            glScissor(0, 0, ds->width, ds->height);
        }
    }
    pthread_mutex_unlock(&g_lock);
    set_error(EGL_SUCCESS);
    return 1;
}

static EGLBoolean e_DestroyContext(void *d, void *context)
{
    mgcontext *c = (mgcontext *)context;
    if (!c) {
        set_error(EGL_BAD_CONTEXT);
        return 0;
    }
    pthread_mutex_lock(&g_lock);
    if (c->current) c->doomed = true;
    else context_free(c);
    pthread_mutex_unlock(&g_lock);
    return 1;
}

static EGLBoolean e_QueryContext(void *d, void *context, EGLint name, EGLint *value)
{
    mgcontext *c = (mgcontext *)context;
    if (!c) {
        set_error(EGL_BAD_CONTEXT);
        return 0;
    }
    switch (name) {
    case EGL_CONTEXT_CLIENT_VERSION: *value = c->version; return 1;
    case EGL_CONFIG_ID: *value = c->config ? c->config->id : 0; return 1;
    case EGL_CONTEXT_CLIENT_TYPE: *value = EGL_OPENGL_ES_API; return 1;
    case EGL_RENDER_BUFFER: *value = EGL_BACK_BUFFER; return 1;
    }
    set_error(EGL_BAD_ATTRIBUTE);
    return 0;
}

static void *e_GetCurrentContext(void) { return me()->ctx; }

static void *e_GetCurrentSurface(EGLint which)
{
    mgcontext *c = me()->ctx;
    if (!c) return NULL;
    return which == EGL_READ ? c->read : c->draw;
}

static void *e_GetCurrentDisplay(void) { return me()->ctx ? &g_display_token : NULL; }

/* A pbuffer has nothing to show; the app's window is shown by the core through the shell (MGEGLPresent). */
static EGLBoolean e_SwapBuffers(void *d, void *surface)
{
    glFlush();
    return 1;
}

static EGLBoolean e_SwapInterval(void *d, EGLint interval) { return 1; }
static EGLBoolean e_BindAPI(EGLenum api) { return api == EGL_OPENGL_ES_API; }
static EGLenum e_QueryAPI(void) { return EGL_OPENGL_ES_API; }
static EGLBoolean e_WaitClient(void)
{
    if (me()->ctx) glFinish();
    return 1;
}
static EGLBoolean e_WaitNative(EGLint engine) { return 1; }
static EGLBoolean e_ReleaseThread(void) { return e_MakeCurrent(&g_display_token, NULL, NULL, NULL); }

/* ---------------------------------------------------------- fence syncs (GL_APPLE_sync) */

typedef struct mgsync {
    GLsync sync;
} mgsync;

static void *e_CreateSyncKHR(void *d, EGLenum type, const EGLint *attribs)
{
    mgsync *s;
    if (type != EGL_SYNC_FENCE_KHR || !me()->ctx) {
        set_error(EGL_BAD_MATCH);
        return NULL;
    }
    s = (mgsync *)calloc(1, sizeof(*s));
    s->sync = glFenceSyncAPPLE(GL_SYNC_GPU_COMMANDS_COMPLETE_APPLE, 0);
    glFlush();
    return s;
}

static EGLBoolean e_DestroySyncKHR(void *d, void *sync)
{
    mgsync *s = (mgsync *)sync;
    if (!s) return 0;
    if (me()->ctx) glDeleteSyncAPPLE(s->sync);
    free(s);
    return 1;
}

/*
 * Its timeout is 64 bits. The core, built to AAPCS, passes the display, the sync and the flags in r0-r2 and the timeout at
 * the 8-aligned top of the stack, leaving r3 empty; declared with that word in r3 and the timeout as two 32-bit halves,
 * this function takes them where they are by iOS's convention too.
 */
static EGLint e_ClientWaitSyncKHR(void *d, void *sync, EGLint flags, uint32_t r3_unused, uint32_t timeout_lo, uint32_t timeout_hi)
{
    mgsync *s = (mgsync *)sync;
    uint64_t timeout = ((uint64_t)timeout_hi << 32) | timeout_lo;
    GLenum r;
    if (!s || !me()->ctx) return 0;
    r = glClientWaitSyncAPPLE(s->sync, (flags & EGL_SYNC_FLUSH_COMMANDS_BIT_KHR) ? GL_SYNC_FLUSH_COMMANDS_BIT_APPLE : 0,
                              timeout == UINT64_MAX ? GL_TIMEOUT_IGNORED_APPLE : timeout);
    return r == GL_TIMEOUT_EXPIRED_APPLE ? EGL_TIMEOUT_EXPIRED_KHR : r == GL_WAIT_FAILED_APPLE ? 0 : EGL_CONDITION_SATISFIED_KHR;
}

static EGLint e_WaitSyncKHR(void *d, void *sync, EGLint flags)
{
    mgsync *s = (mgsync *)sync;
    if (!s || !me()->ctx) return 0;
    glWaitSyncAPPLE(s->sync, 0, GL_TIMEOUT_IGNORED_APPLE);
    return 1;
}

static EGLBoolean e_GetSyncAttribKHR(void *d, void *sync, EGLint name, EGLint *value)
{
    mgsync *s = (mgsync *)sync;
    if (!s) return 0;
    switch (name) {
    case EGL_SYNC_TYPE_KHR: *value = EGL_SYNC_FENCE_KHR; return 1;
    case EGL_SYNC_CONDITION_KHR: *value = EGL_SYNC_PRIOR_COMMANDS_COMPLETE_KHR; return 1;
    case EGL_SYNC_STATUS_KHR: {
        GLint v = 0;
        if (me()->ctx) glGetSyncivAPPLE(s->sync, GL_SYNC_STATUS_APPLE, 1, NULL, &v);
        *value = v == GL_SIGNALED_APPLE ? EGL_SIGNALED_KHR : EGL_UNSIGNALED_KHR;
        return 1;
    }
    }
    set_error(EGL_BAD_ATTRIBUTE);
    return 0;
}

/* ------------------------------------------------- the default framebuffer */

static void g_BindFramebuffer(GLenum target, GLuint fb)
{
    mgcontext *c = me()->ctx;
    if (c) {
        if (target == GL_FRAMEBUFFER || target == GL_DRAW_FRAMEBUFFER_) c->app_draw = fb;
        if (target == GL_FRAMEBUFFER || target == GL_READ_FRAMEBUFFER_) c->app_read = fb;
    }
    if (!fb) fb = default_fbo(target == GL_READ_FRAMEBUFFER_);
    glBindFramebuffer(target, fb);
}

/* Which framebuffer is bound, as the app sees it: its own, or 0 for the surface's. */
static bool binding_query(GLenum pname, GLint *out)
{
    mgcontext *c = me()->ctx;
    if (!c) return false;
    if (pname == GL_FRAMEBUFFER_BINDING || pname == GL_DRAW_FRAMEBUFFER_BINDING_) {
        *out = (GLint)c->app_draw;
        return true;
    }
    if (pname == GL_READ_FRAMEBUFFER_BINDING_) {
        *out = (GLint)c->app_read;
        return true;
    }
    return false;
}

static void g_GetIntegerv(GLenum pname, GLint *v)
{
    if (!binding_query(pname, v)) glGetIntegerv(pname, v);
}

static void g_GetBooleanv(GLenum pname, GLboolean *v)
{
    GLint i;
    if (binding_query(pname, &i)) *v = i != 0;
    else glGetBooleanv(pname, v);
}

static void g_GetFloatv(GLenum pname, GLfloat *v)
{
    GLint i;
    if (binding_query(pname, &i)) *v = (GLfloat)i;
    else glGetFloatv(pname, v);
}

static void g_DeleteFramebuffers(GLsizei n, const GLuint *fbs)
{
    mgcontext *c = me()->ctx;
    GLsizei i;
    if (c) {
        for (i = 0; i < n; i++) {
            /* Deleting what is bound binds 0, which is the surface's. */
            if (fbs[i] && fbs[i] == c->app_draw) {
                c->app_draw = 0;
                glBindFramebuffer(GL_FRAMEBUFFER, default_fbo(false));
            }
            if (fbs[i] && fbs[i] == c->app_read) c->app_read = 0;
        }
    }
    glDeleteFramebuffers(n, fbs);
}

/* Android names the default framebuffer's buffers GL_COLOR_EXT, GL_DEPTH_EXT, GL_STENCIL_EXT; a framebuffer object's are attachments. */
static GLenum attachment_of(GLenum a)
{
    switch (a) {
    case GL_COLOR_: case GL_BACK_: return GL_COLOR_ATTACHMENT0;
    case GL_DEPTH_: return GL_DEPTH_ATTACHMENT;
    case GL_STENCIL_: return GL_STENCIL_ATTACHMENT;
    }
    return a;
}

static GLenum *translated(GLsizei n, const GLenum *in, GLenum *small)
{
    GLenum *out = n <= 8 ? small : (GLenum *)malloc(sizeof(GLenum) * (size_t)n);
    GLsizei i;
    for (i = 0; i < n; i++) out[i] = attachment_of(in[i]);
    return out;
}

static void g_DiscardFramebufferEXT(GLenum target, GLsizei n, const GLenum *attachments)
{
    mgcontext *c = me()->ctx;
    GLenum small[8], *a;
    if (!c || c->app_draw) {
        glDiscardFramebufferEXT(target, n, attachments);
        return;
    }
    a = translated(n, attachments, small);
    glDiscardFramebufferEXT(target, n, a);
    if (a != small) free(a);
}

typedef void (*fn_invalidate)(GLenum, GLsizei, const GLenum *);
typedef void (*fn_invalidate_sub)(GLenum, GLsizei, const GLenum *, GLint, GLint, GLsizei, GLsizei);
typedef void (*fn_buffers)(GLsizei, const GLenum *);
typedef void (*fn_buffer)(GLenum);

static void g_InvalidateFramebuffer(GLenum target, GLsizei n, const GLenum *attachments)
{
    static fn_invalidate real;
    mgcontext *c = me()->ctx;
    GLenum small[8], *a;
    if (!real) real = (fn_invalidate)dlsym(RTLD_DEFAULT, "glInvalidateFramebuffer");
    if (!real) return;
    if (!c || (target == GL_READ_FRAMEBUFFER_ ? c->app_read : c->app_draw)) {
        real(target, n, attachments);
        return;
    }
    a = translated(n, attachments, small);
    real(target, n, a);
    if (a != small) free(a);
}

static void g_InvalidateSubFramebuffer(GLenum target, GLsizei n, const GLenum *attachments, GLint x, GLint y, GLsizei w, GLsizei h)
{
    static fn_invalidate_sub real;
    mgcontext *c = me()->ctx;
    GLenum small[8], *a;
    if (!real) real = (fn_invalidate_sub)dlsym(RTLD_DEFAULT, "glInvalidateSubFramebuffer");
    if (!real) return;
    if (!c || (target == GL_READ_FRAMEBUFFER_ ? c->app_read : c->app_draw)) {
        real(target, n, attachments, x, y, w, h);
        return;
    }
    a = translated(n, attachments, small);
    real(target, n, a, x, y, w, h);
    if (a != small) free(a);
}

static void g_DrawBuffers(GLsizei n, const GLenum *bufs)
{
    static fn_buffers real;
    mgcontext *c = me()->ctx;
    GLenum small[8], *a;
    if (!real) real = (fn_buffers)dlsym(RTLD_DEFAULT, "glDrawBuffers");
    if (!real) return;
    if (!c || c->app_draw) {
        real(n, bufs);
        return;
    }
    a = translated(n, bufs, small);
    real(n, a);
    if (a != small) free(a);
}

static void g_ReadBuffer(GLenum buf)
{
    static fn_buffer real;
    mgcontext *c = me()->ctx;
    if (!real) real = (fn_buffer)dlsym(RTLD_DEFAULT, "glReadBuffer");
    if (!real) return;
    real(c && !c->app_read ? attachment_of(buf) : buf);
}

static void g_GetFramebufferAttachmentParameteriv(GLenum target, GLenum attachment, GLenum pname, GLint *v)
{
    mgcontext *c = me()->ctx;
    if (c && !(target == GL_READ_FRAMEBUFFER_ ? c->app_read : c->app_draw)) attachment = attachment_of(attachment);
    glGetFramebufferAttachmentParameteriv(target, attachment, pname, v);
}

/* ------------------------------------------------------------- the window */

void MGEGLPresent(CAEAGLLayer *layer)
{
    mgcontext *c = me()->ctx;
    mgsurface *s;
    GLint was;
    if (!c) return;
    s = c->draw;
    if (!s || s->layer != (__bridge void *)layer) {
        if (c->read && c->read->layer == (__bridge void *)layer) s = c->read;
        else return;
    }
    {
        /*
         * Shown by the context that took the layer's storage (renderbufferStorage:fromDrawable:, the sharegroup's own, in
         * with_root): the drawable belongs to it. What the app's context drew is flushed first, so that the other context
         * sees it.
         */
        static int said;
        __block BOOL shown = NO;
        glFlush();
        pthread_mutex_lock(&g_lock);
        with_root(^{
            glBindRenderbuffer(GL_RENDERBUFFER, s->color);
            shown = [g_root presentRenderbuffer:GL_RENDERBUFFER];
        });
        pthread_mutex_unlock(&g_lock);
        /*
         * The app draws on a thread of its own, which has no run loop: Core Animation's implicit transaction that the
         * present opened there is committed only when told to. Without this the frames never reached the screen, the
         * layer's three drawables were never given back, and from the fourth frame on each draw waited a second for one
         * (seen on an iPad 2: 9 ms a frame for three frames, then 1003 ms).
         */
        [CATransaction flush];
        if (!shown && said++ < 5) MGLog(@"egl-eagl: presentRenderbuffer refused the frame");
    }
    (void)was;
}

BOOL MGEGLCapture(CAEAGLLayer *layer, NSString *path)
{
    mgcontext *c = me()->ctx;
    mgsurface *s;
    GLint was = 0, align = 4;
    NSMutableData *px;
    CGColorSpaceRef rgb;
    CGContextRef bmp;
    CGImageRef img;
    NSData *png;
    int w, h, y;
    if (!c || !(s = c->draw) || s->layer != (__bridge void *)layer) return NO;
    w = s->width;
    h = s->height;
    px = [NSMutableData dataWithLength:(NSUInteger)(w * h * 4)];
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &was);
    glGetIntegerv(GL_PACK_ALIGNMENT, &align);
    {
        GLfloat clear[4] = { 0 };
        GLint vp[4] = { 0 };
        glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
        glGetIntegerv(GL_VIEWPORT, vp);
        MGLog(@"egl-eagl: capture: context %@ (ours %@), framebuffer %d bound (the surface's %u, the app's %u), clear colour %.2f %.2f %.2f, viewport %d,%d %dx%d, error 0x%x",
              [EAGLContext currentContext] == (__bridge EAGLContext *)c->eagl ? @"current" : @"NOT current", (__bridge EAGLContext *)c->eagl, was,
              fbo_in(s, c), c->app_draw, clear[0], clear[1], clear[2], vp[0], vp[1], vp[2], vp[3], glGetError());
    }
    pthread_mutex_lock(&g_lock);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_in(s, c));
    pthread_mutex_unlock(&g_lock);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.mutableBytes);
    glPixelStorei(GL_PACK_ALIGNMENT, align);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)was);
    /* OpenGL's rows run bottom up. */
    for (y = 0; y < h / 2; y++) {
        uint8_t *a = (uint8_t *)px.mutableBytes + (size_t)y * (size_t)w * 4, *b = (uint8_t *)px.mutableBytes + (size_t)(h - 1 - y) * (size_t)w * 4, t;
        int i;
        for (i = 0; i < w * 4; i++) {
            t = a[i];
            a[i] = b[i];
            b[i] = t;
        }
    }
    rgb = CGColorSpaceCreateDeviceRGB();
    bmp = CGBitmapContextCreate(px.mutableBytes, (size_t)w, (size_t)h, 8, (size_t)w * 4, rgb, kCGImageAlphaNoneSkipLast | kCGBitmapByteOrder32Big);
    img = bmp ? CGBitmapContextCreateImage(bmp) : NULL;
    png = img ? UIImagePNGRepresentation([UIImage imageWithCGImage:img]) : nil;
    if (img) CGImageRelease(img);
    if (bmp) CGContextRelease(bmp);
    CGColorSpaceRelease(rgb);
    return png && [png writeToFile:path atomically:YES];
}

void MGEGLFinish(void)
{
    if (!g_root) return;
    pthread_mutex_lock(&g_lock);
    with_root(^{ glFinish(); });
    pthread_mutex_unlock(&g_lock);
}

NSString *MGEGLDescribe(void)
{
    EAGLContext *probe = [[EAGLContext alloc] initWithAPI:kEAGLRenderingAPIOpenGLES3];
    EAGLContext *was = [EAGLContext currentContext];
    NSString *out;
    int version = 3;
    if (!probe) {
        probe = [[EAGLContext alloc] initWithAPI:kEAGLRenderingAPIOpenGLES2];
        version = 2;
    }
    if (!probe) return @"no OpenGL ES";
    [EAGLContext setCurrentContext:probe];
    out = [NSString stringWithFormat:@"OpenGL ES %d on %s (%s)", version, (const char *)glGetString(GL_RENDERER), (const char *)glGetString(GL_VERSION)];
    [EAGLContext setCurrentContext:was];
    return out;
}

/* ------------------------------------------------------------ the names */

static const struct {
    const char *name;
    void *fn;
} g_names[] = {
    { "eglGetPlatformDisplayEXT", (void *)e_GetPlatformDisplayEXT },
    { "eglGetPlatformDisplay", (void *)e_GetPlatformDisplay },
    { "eglGetDisplay", (void *)e_GetDisplay },
    { "eglInitialize", (void *)e_Initialize },
    { "eglTerminate", (void *)e_Terminate },
    { "eglGetError", (void *)e_GetError },
    { "eglQueryString", (void *)e_QueryString },
    { "eglQueryDisplayAttribEXT", (void *)e_QueryDisplayAttribEXT },
    { "eglQueryDeviceAttribEXT", (void *)e_QueryDeviceAttribEXT },
    { "eglGetConfigs", (void *)e_GetConfigs },
    { "eglChooseConfig", (void *)e_ChooseConfig },
    { "eglGetConfigAttrib", (void *)e_GetConfigAttrib },
    { "eglCreatePbufferSurface", (void *)e_CreatePbufferSurface },
    { "eglCreatePbufferFromClientBuffer", (void *)e_CreatePbufferFromClientBuffer },
    { "eglCreateWindowSurface", (void *)e_CreateWindowSurface },
    { "eglDestroySurface", (void *)e_DestroySurface },
    { "eglQuerySurface", (void *)e_QuerySurface },
    { "eglSurfaceAttrib", (void *)e_SurfaceAttrib },
    { "eglQuerySurfacePointerANGLE", (void *)e_QuerySurfacePointerANGLE },
    { "eglCreateContext", (void *)e_CreateContext },
    { "eglDestroyContext", (void *)e_DestroyContext },
    { "eglQueryContext", (void *)e_QueryContext },
    { "eglMakeCurrent", (void *)e_MakeCurrent },
    { "eglGetCurrentContext", (void *)e_GetCurrentContext },
    { "eglGetCurrentSurface", (void *)e_GetCurrentSurface },
    { "eglGetCurrentDisplay", (void *)e_GetCurrentDisplay },
    { "eglSwapBuffers", (void *)e_SwapBuffers },
    { "eglSwapInterval", (void *)e_SwapInterval },
    { "eglBindAPI", (void *)e_BindAPI },
    { "eglQueryAPI", (void *)e_QueryAPI },
    { "eglWaitClient", (void *)e_WaitClient },
    { "eglWaitGL", (void *)e_WaitClient },
    { "eglWaitNative", (void *)e_WaitNative },
    { "eglReleaseThread", (void *)e_ReleaseThread },
    { "eglCreateSyncKHR", (void *)e_CreateSyncKHR },
    { "eglDestroySyncKHR", (void *)e_DestroySyncKHR },
    { "eglClientWaitSyncKHR", (void *)e_ClientWaitSyncKHR },
    { "eglWaitSyncKHR", (void *)e_WaitSyncKHR },
    { "eglGetSyncAttribKHR", (void *)e_GetSyncAttribKHR },
    { "glBindFramebuffer", (void *)g_BindFramebuffer },
    { "glGetIntegerv", (void *)g_GetIntegerv },
    { "glGetBooleanv", (void *)g_GetBooleanv },
    { "glGetFloatv", (void *)g_GetFloatv },
    { "glDeleteFramebuffers", (void *)g_DeleteFramebuffers },
    { "glDiscardFramebufferEXT", (void *)g_DiscardFramebufferEXT },
    { "glInvalidateFramebuffer", (void *)g_InvalidateFramebuffer },
    { "glInvalidateSubFramebuffer", (void *)g_InvalidateSubFramebuffer },
    { "glDrawBuffers", (void *)g_DrawBuffers },
    { "glReadBuffer", (void *)g_ReadBuffer },
    { "glGetFramebufferAttachmentParameteriv", (void *)g_GetFramebufferAttachmentParameteriv },
};

void *MGEGLResolve(const char *name)
{
    size_t i;
    void *fn;
    for (i = 0; i < sizeof(g_names) / sizeof(g_names[0]); i++)
        if (!strcmp(g_names[i].name, name)) {
            /* ES 3's own are given only where the device's OpenGL ES has them. */
            if (name[0] == 'g' && (!strcmp(name, "glInvalidateFramebuffer") || !strcmp(name, "glInvalidateSubFramebuffer")
                                   || !strcmp(name, "glDrawBuffers") || !strcmp(name, "glReadBuffer"))
                && !dlsym(RTLD_DEFAULT, name))
                return NULL;
            return g_names[i].fn;
        }
    if (name[0] == 'e') return NULL;
    fn = dlsym(RTLD_DEFAULT, name);
    return fn;
}
