/*
 * EGL over EAGL: what the core asks ANGLE for on Windows 10 Mobile, made of
 * iOS's own OpenGL ES (MGEGL.m says how).
 *
 * The core takes EGL's and OpenGL ES's functions by name from MGEGLResolve
 * (megler_set_gl_provider). The app's window is a CAEAGLLayer of the
 * shell's: the shell hands it over as the "texture" of its window host
 * (acquire_target), the core makes a surface of it through
 * eglCreatePbufferFromClientBuffer, and the shell's present shows the
 * finished frame with MGEGLPresent.
 */
#import <QuartzCore/QuartzCore.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The function the core asks for by name: EGL's, OpenGL ES's, or the shell's stand-in for one. NULL when there is none. */
void *MGEGLResolve(const char *name);

/* Shows the last frame drawn into the surface made of `layer`, from the thread whose context drew it. */
void MGEGLPresent(CAEAGLLayer *layer);

/* The frame drawn into the surface made of `layer`, before it is shown, as a PNG file at `path`: for unattended runs (flag shots). */
BOOL MGEGLCapture(CAEAGLLayer *layer, NSString *path);

/* Everything the sharegroup's own context gave the GPU, finished: before Megler is suspended (QA1766). */
void MGEGLFinish(void);

/* What the device's OpenGL ES is, for the log: "OpenGL ES 2.0 on PowerVR SGX 543". */
NSString *MGEGLDescribe(void);

#ifdef __cplusplus
}
#endif
