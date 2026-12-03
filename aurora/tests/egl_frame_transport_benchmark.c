#define _POSIX_C_SOURCE 200809L
#include "../egl_frame_transport.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { WIDTH = 320, HEIGHT = 480, FRAMES = 120, WARMUP = 10 };

static double now_ms(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) {
        perror("clock_gettime");
        exit(1);
    }
    return t.tv_sec * 1000.0 + t.tv_nsec / 1000000.0;
}

static int compare_double(const void *a, const void *b)
{
    const double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static EGLConfig find_config(EGLDisplay display, int alpha)
{
    const EGLint attrs[] = {
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE
    };
    EGLConfig configs[256];
    EGLint count = 0, i;
    if (!eglChooseConfig(display, attrs, configs, 256, &count))
        return NULL;
    for (i = 0; i < count; ++i) {
        EGLint a = 0, samples = 0;
        if (eglGetConfigAttrib(display, configs[i], EGL_ALPHA_SIZE, &a) &&
            eglGetConfigAttrib(display, configs[i], EGL_SAMPLE_BUFFERS, &samples) &&
            a == alpha && samples == 0)
            return configs[i];
    }
    return NULL;
}

static int read_pixel(GLuint texture, unsigned char *pixel)
{
    GLuint fbo = 0;
    int ready;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    ready = fbo && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (ready)
        glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    ready = ready && glGetError() == GL_NO_ERROR;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    return ready;
}

static int run_case(EGLDisplay display, int alpha, int cached, AuroraEglCaptureContext *capture)
{
    const EGLint surface_attrs[] = { EGL_WIDTH, WIDTH, EGL_HEIGHT, HEIGHT, EGL_NONE };
    const EGLint context_attrs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    EGLConfig config = find_config(display, alpha);
    EGLSurface surface;
    EGLContext producer, consumer;
    AuroraEglFrame retained = {0};
    EGLContext cached_copy = EGL_NO_CONTEXT;
    double samples[FRAMES], sum = 0;
    int i, ok = 0;
    if (!config) {
        fprintf(stderr, "No non-multisampled RGB8%s EGL config\n", alpha ? "A8" : "");
        return 0;
    }
    surface = eglCreatePbufferSurface(display, config, surface_attrs);
    producer = eglCreateContext(display, config, EGL_NO_CONTEXT, context_attrs);
    consumer = eglCreateContext(display, config, EGL_NO_CONTEXT, context_attrs);
    if (surface == EGL_NO_SURFACE || producer == EGL_NO_CONTEXT || consumer == EGL_NO_CONTEXT ||
        !eglMakeCurrent(display, surface, surface, producer)) {
        fprintf(stderr, "EGL setup failed: 0x%04x\n", eglGetError());
        goto done;
    }
    printf("RGB8%s cached_context=%d: %s / %s\n", alpha ? "A8" : "", cached,
           glGetString(GL_RENDERER), glGetString(GL_VERSION));
    for (i = -WARMUP; i < FRAMES; ++i) {
        AuroraEglFrame frame;
        char failure[256] = {0};
        GLuint texture;
        unsigned char pixel[4] = {0};
        unsigned char *readback = NULL;
        AuroraEglFrameResult result;
        double start = now_ms(), elapsed;
        if (i >= 0)
            glClearColor(i % 2 ? 1 : 0, 0, i % 2 ? 0 : 1, 1);
        else
            glClearColor(0.25f, 0.5f, 0.75f, 0.25f);
        glClear(GL_COLOR_BUFFER_BIT);
        if (i == -WARMUP) {
            readback = malloc(WIDTH * HEIGHT * 4);
            if (!readback) {
                fprintf(stderr, "Readback allocation failed\n");
                goto done;
            }
            result = aurora_egl_frame_capture_with_readback(display, surface, WIDTH, HEIGHT, 1, &frame,
                                                             readback, WIDTH * HEIGHT * 4,
                                                             failure, sizeof(failure));
        } else {
            result = cached
                ? aurora_egl_frame_capture_cached(capture, display, surface, WIDTH, HEIGHT, 0,
                                                   &frame, failure, sizeof(failure))
                : aurora_egl_frame_capture(display, surface, WIDTH, HEIGHT, 0, &frame,
                                            failure, sizeof(failure));
        }
        if (result != AURORA_EGL_FRAME_READY) {
            fprintf(stderr, "Capture failed: %s\n", failure);
            free(readback);
            goto done;
        }
        if (cached && i != -WARMUP) {
            if (cached_copy != EGL_NO_CONTEXT && capture->context != cached_copy) {
                fprintf(stderr, "Copy context was recreated for an unchanged EGL config\n");
                aurora_egl_frame_release(&frame);
                goto done;
            }
            cached_copy = capture->context;
        }
        if (readback) {
            const int valid = abs((int)readback[0] - 64) <= 1 &&
                abs((int)readback[1] - 128) <= 1 && abs((int)readback[2] - 191) <= 1 &&
                abs((int)readback[3] - (alpha ? 64 : 255)) <= 1;
            free(readback);
            if (!valid) {
                fprintf(stderr, "Source readback pixel is incorrect\n");
                aurora_egl_frame_release(&frame);
                goto done;
            }
        }
        if (cached && i == -WARMUP + 2) {
            AuroraEglFrame rejected = {0};
            if (aurora_egl_frame_capture_cached(capture, display, surface, WIDTH - 1, HEIGHT, 0,
                    &rejected, failure, sizeof(failure)) != AURORA_EGL_FRAME_REJECTED ||
                rejected.image || rejected.fence || capture->context != cached_copy ||
                eglGetCurrentContext() != producer || !failure[0]) {
                fprintf(stderr, "Rejected capture corrupted the cache or producer state\n");
                aurora_egl_frame_release(&rejected);
                aurora_egl_frame_release(&frame);
                goto done;
            }
        }
        if (eglGetCurrentContext() != producer || eglGetCurrentSurface(EGL_DRAW) != surface ||
            eglGetCurrentSurface(EGL_READ) != surface ||
            !eglMakeCurrent(display, surface, surface, consumer)) {
            fprintf(stderr, "Capture did not restore the producer or consumer switch failed\n");
            aurora_egl_frame_release(&frame);
            goto done;
        }
        texture = aurora_egl_frame_import(&frame);
        if (!texture) {
            fprintf(stderr, "EGL frame import failed\n");
            aurora_egl_frame_release(&frame);
            goto done;
        }
        if (i == -WARMUP || i == -WARMUP + 1) {
            if (!read_pixel(texture, pixel)) {
                fprintf(stderr, "Imported framebuffer readback failed\n");
                glDeleteTextures(1, &texture);
                aurora_egl_frame_release(&frame);
                goto done;
            }
            if (abs((int)pixel[0] - 64) > 1 || abs((int)pixel[1] - 128) > 1 ||
                abs((int)pixel[2] - 191) > 1 ||
                abs((int)pixel[3] - (i == -WARMUP || !alpha ? 255 : 64)) > 1 ||
                glGetError() != GL_NO_ERROR) {
                fprintf(stderr, "Incorrect imported pixel: %u %u %u %u\n",
                        pixel[0], pixel[1], pixel[2], pixel[3]);
                glDeleteTextures(1, &texture);
                aurora_egl_frame_release(&frame);
                goto done;
            }
        }
        glFinish();
        glDeleteTextures(1, &texture);
        if (i == -WARMUP + 1) {
            retained = frame;
            memset(&frame, 0, sizeof(frame));
        }
        aurora_egl_frame_release(&frame);
        if (!eglMakeCurrent(display, surface, surface, producer)) {
            fprintf(stderr, "Producer restore failed: 0x%04x\n", eglGetError());
            goto done;
        }
        elapsed = now_ms() - start;
        if (i >= 0) {
            samples[i] = elapsed;
            sum += elapsed;
        }
    }
    qsort(samples, FRAMES, sizeof(samples[0]), compare_double);
    printf("%d frames %dx%d (capture+import+finish): mean=%.3f ms p95=%.3f ms max=%.3f ms\n",
           FRAMES, WIDTH, HEIGHT, sum / FRAMES, samples[(FRAMES * 95 + 99) / 100 - 1],
           samples[FRAMES - 1]);
    if (cached && alpha) {
        aurora_egl_capture_context_release(capture);
        if (capture->context != EGL_NO_CONTEXT || capture->display != EGL_NO_DISPLAY) {
            fprintf(stderr, "Copy context release did not reset the cache\n");
            goto done;
        }
    }
    if (!eglMakeCurrent(display, surface, surface, consumer)) {
        fprintf(stderr, "Retained frame consumer switch failed\n");
        goto done;
    }
    {
        const GLuint texture = aurora_egl_frame_import(&retained);
        unsigned char pixel[4] = {0};
        const int preserved = texture && read_pixel(texture, pixel) &&
            abs((int)pixel[0] - 64) <= 1 && abs((int)pixel[1] - 128) <= 1 &&
            abs((int)pixel[2] - 191) <= 1 && abs((int)pixel[3] - (alpha ? 64 : 255)) <= 1;
        if (texture) glDeleteTextures(1, &texture);
        if (!preserved) {
            fprintf(stderr, "Later captures overwrote an exported EGL image\n");
            goto done;
        }
    }
    ok = 1;
done:
    aurora_egl_frame_release(&retained);
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (consumer != EGL_NO_CONTEXT) eglDestroyContext(display, consumer);
    if (producer != EGL_NO_CONTEXT) eglDestroyContext(display, producer);
    if (surface != EGL_NO_SURFACE) eglDestroySurface(display, surface);
    return ok;
}

int main(void)
{
    EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major, minor;
    AuroraEglCaptureContext capture = {0};
    int ok = 1, cached;
    if (display == EGL_NO_DISPLAY || !eglInitialize(display, &major, &minor) ||
        !eglBindAPI(EGL_OPENGL_ES_API)) {
        fprintf(stderr, "EGL initialization failed: 0x%04x\n", eglGetError());
        return 1;
    }
    for (cached = 0; cached <= 1; ++cached) {
        ok = run_case(display, 0, cached, &capture) && ok;
        ok = run_case(display, 8, cached, &capture) && ok;
    }
    aurora_egl_capture_context_release(&capture);
    eglTerminate(display);
    return ok ? 0 : 1;
}
