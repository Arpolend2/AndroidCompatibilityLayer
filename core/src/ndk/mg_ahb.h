/*
 * Hardware buffers (AHardwareBuffer, libandroid; ndk/mg_ahb.c) and what the layer's EGL needs to know of them.
 *
 * On Android an AHardwareBuffer is a GraphicBuffer, memory gralloc gives the graphics processor, the display and the CPU to
 * share. Here it is memory of the layer's own for the CPU and, from the first time an EGL image of it is asked for
 * (EGL_ANDROID_image_native_buffer, ndk/mg_egl.c), a texture of ANGLE's for the graphics processor, made in a context of the
 * layer's own; locking it for reading reads that texture back, unlocking it after writing uploads it again.
 *
 * Code that is given one may look inside it as Android lays a GraphicBuffer out: ANGLE, inside Chromium's WebView, takes
 * the ANativeWindowBuffer two pointers into it (EGLClientBuffer, android_util.cpp in AOSP's external/angle) and reads its
 * width, height, layer count, format and usage there. So a buffer begins as a GraphicBuffer does -- two pointers (ANGLE's
 * kAHardwareBufferToANativeWindowBufferOffset), then the ANativeWindowBuffer -- and what is the layer's own comes after.
 */
#ifndef MG_AHB_H
#define MG_AHB_H

#include "../mg_base.h"
#include "../host/mg_host.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Android's ANativeWindowBuffer (nativebase.h): 96 bytes in 32-bit Android, 168 in 64-bit. */
typedef struct mg_ahb_anwb {
    i32 magic, version;                /* android_native_base_t: '_bfr', sizeof(ANativeWindowBuffer) */
    void *reserved[4];
    mg_addr inc_ref, dec_ref;          /* its reference counting: functions of the layer's (32-bit ARM hosts), else 0 */
    i32 width, height, stride, format, usage_deprecated;
    uintptr_t layer_count;
    void *reserved1;
    const void *handle;                /* const native_handle_t *: none */
    u32 usage_lo, usage_hi;            /* uint64_t usage, at an offset that is a multiple of 8 in both */
    void *reserved_proc[8 - 8 / sizeof(void *)];
} mg_ahb_anwb;

#define MG_AHB_ANWB_OFFSET (2 * sizeof(void *))    /* where the ANativeWindowBuffer is in an AHardwareBuffer, as ANGLE has it */

typedef struct mg_ahb {
    void *vtable, *refbase;            /* where a GraphicBuffer has its vtable and RefBase's member: nothing here */
    mg_ahb_anwb anwb;
    /* The layer's own. */
    u32 magic;
    volatile i32 refs;
    u32 width, height, format, bpp;    /* AHARDWAREBUFFER_FORMAT_*; bytes a pixel */
    u64 usage;
    mg_lock lock;                      /* what follows */
    u8 *pixels;                        /* the CPU's copy, width * height * bpp, rows top first: made at the first lock */
    u64 locked_usage;                  /* what the lock that is held asked for */
    int locks;
    u32 texture;                       /* ANGLE's texture in the layer's own context; 0 until an EGL image is asked for */
    u8 display;                        /* the display that context is on: 0 the app's, 1 the WebView's (ndk/mg_egl.c) */
    bool cpu_newer;                    /* `pixels` were written since the texture last had them */
    u64 id;                            /* AHardwareBuffer_getId */
} mg_ahb;

/* The buffer an EGLClientBuffer (an ANativeWindowBuffer *) or an AHardwareBuffer * is, or NULL when it is not one of these. */
mg_ahb *mg_ahb_of_client_buffer(const void *client_buffer);
mg_ahb *mg_ahb_of(const void *ahardwarebuffer);
/*
 * A reference to a buffer taken and let go of by the layer itself, as the app's AHardwareBuffer_acquire and _release take and
 * let go of one: an EGL image of the buffer holds one for as long as it lives (ndk/mg_egl.c, "hardware buffers"), as
 * Android's EGL holds the GraphicBuffer an image is made of. The last one let go of ends the buffer.
 */
void mg_ahb_hold(mg_ahb *b);
void mg_ahb_let_go(mg_ahb *b);
/* What OpenGL ES calls its pixels, for glTexImage2D and glReadPixels; false for a format no texture is made of (BLOB). */
bool mg_ahb_gl_format(const mg_ahb *b, u32 *format, u32 *type);

#ifdef __cplusplus
}
#endif

#endif
