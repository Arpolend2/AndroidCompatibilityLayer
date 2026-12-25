/*
 * OpenGL ES 1 on ANGLE itself: Megler's own ANGLE for this PC (tools/build-angle.py --arch x64, with angle/*.patch), through
 * the core's EGL and OpenGL ES (ndk/mg_egl.c) as an app's Java reaches them -- GL10, MeglerGL10 and GLES10's natives call
 * what mg_egl_host gives -- on a display of Direct3D feature level 9_3, as a Lumia 650's Adreno 304 and most Lumias have
 * (the flag egl-level-9_3), or of this PC's own level:
 *
 *     mg_tests --angle-windows <ANGLE's folder> <scratch folder> [9_3]
 *
 * A version-1 context on a 64x64 pbuffer draws what Google Maps' legacy renderer draws with GL10 (Transit's map): a tile, a
 * texture of four colours on client arrays of positions, texture coordinates and colours, its matrices loaded and multiplied
 * (glLoadMatrixf, glMultMatrixf) and modulated by the vertex colours; roads from buffer objects with glDrawElements; labels
 * as alpha textures blended over the map, or cut by the alpha test; matrices pushed, moved, turned and scaled; a texture
 * replacing the colour and blended half; a lit square; the combiner; glDrawTexOES; and the eight lights at once, which feature
 * level 9_3's short vertex programs may refuse -- refused, its draws fail (GL_INVALID_OPERATION) each time and the next
 * state draws, where ANGLE as gecko-w10m builds it ended the app at the second. Each picture is read back (glReadPixels) and
 * its pixels checked, and written as <scratch>/gles1-<level>-<scene>.bmp. At 9_3 the version-1 context must be of version
 * 1 (no fallback to 2: mg_egl.c, es1_on_es2) and ANGLE's renderer must say level_9_3. And a pbuffer's texture shared by its
 * handle, as the WebView's draw functor hands its pictures to the shell, at either level (gl1_shared); and the pbuffer's
 * next frames after the shell's copy, its keyed mutex let go of and taken back (gl1_taken_back). And an EGL image of a
 * block-compressed texture, as Chrome makes of a tab's thumbnail, its texture deleted while it lives and the image destroyed
 * after, in a context of OpenGL ES 3 (2 at 9_3) of its own (gl1_compressed_image).
 *
 * And, given a Mesa mode, the app's setting Graphics set to Mesa's freedreno where it cannot be had (megler_run_config.gles,
 * mg_egl.c's mesa_load), before anything of OpenGL ES is loaded: "mesa-missing", its DLLs not in the package (the scratch
 * folder, megler_config.package_dir); "mesa", stand-ins of them there and this PC's graphics processor, which is no Adreno;
 * "mesa-any-gpu", the same with the flag mesa-any-gpu, the stand-ins then not loaded, and the flags mesa-diag and
 * mesa-gmem, which set Mesa's diagnosis and its GMEM rendering in the process's environment before that
 * (MESA_CRASH_HANDLERS=1, MESA_LOG_DIR the data folder, FD_D3DKMT_GMEM=1): there
 * alone, the other modes stopping before; and there the standard error its DLLs take as they load, a pipe whose lines
 * reach the log as "mesa: <line>", put back after. Each time the process falls back to ANGLE, the log says why in one line,
 * megler_gles says "angle", and the scenes are drawn on ANGLE as ever.
 *
 * Only in the build tools/build-tests.sh win makes (MG_ANGLE_WINDOWS); elsewhere it says so and does nothing.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../include/megler.h"
#include "../src/host/mg_host.h"
#include "../src/bionic/mg_bionic.h"
#include "../src/mg_core.h"
#include "../src/ndk/mg_ahb.h"
#include "../src/ndk/mg_egl.h"
#include "../src/ndk/mg_gpuname.h"
#include "../src/ndk/mg_ndk.h"
#include "../src/run/mg_run.h"
#include "mg_tests.h"

#ifdef MG_ANGLE_WINDOWS
#include <windows.h>

#include "zlib.h"

/* scenes: begin */
enum {
    GL_NO_ERROR_ = 0, GL_INVALID_OPERATION_ = 0x0502, GL_COLOR_BUFFER_BIT_ = 0x4000, GL_DEPTH_BUFFER_BIT_ = 0x0100,
    GL_PROJECTION_ = 0x1701, GL_MODELVIEW_ = 0x1700, GL_VERTEX_ARRAY_ = 0x8074, GL_NORMAL_ARRAY_ = 0x8075, GL_COLOR_ARRAY_ = 0x8076,
    GL_TEXTURE_COORD_ARRAY_ = 0x8078, GL_FLOAT_ = 0x1406, GL_UNSIGNED_BYTE_ = 0x1401, GL_UNSIGNED_SHORT_ = 0x1403, GL_SHORT_ = 0x1402,
    GL_TRIANGLES_ = 4, GL_TRIANGLE_STRIP_ = 5, GL_TRIANGLE_FAN_ = 6, GL_TEXTURE_2D_ = 0x0DE1, GL_TEXTURE_MIN_FILTER_ = 0x2801,
    GL_TEXTURE_MAG_FILTER_ = 0x2800, GL_NEAREST_ = 0x2600, GL_TEXTURE_WRAP_S_ = 0x2802, GL_TEXTURE_WRAP_T_ = 0x2803,
    GL_CLAMP_TO_EDGE_ = 0x812F, GL_RGBA_ = 0x1908, GL_ALPHA_ = 0x1906, GL_LUMINANCE_ = 0x1909, GL_TEXTURE_ENV_ = 0x2300,
    GL_TEXTURE_ENV_MODE_ = 0x2200, GL_TEXTURE_ENV_COLOR_ = 0x2201, GL_MODULATE_ = 0x2100, GL_REPLACE_ = 0x1E01, GL_BLEND_ = 0x0BE2,
    GL_SRC_ALPHA_ = 0x0302, GL_ONE_MINUS_SRC_ALPHA_ = 0x0303, GL_ALPHA_TEST_ = 0x0BC0, GL_GREATER_ = 0x0204, GL_ARRAY_BUFFER_ = 0x8892,
    GL_ELEMENT_ARRAY_BUFFER_ = 0x8893, GL_STATIC_DRAW_ = 0x88E4, GL_LIGHTING_ = 0x0B50, GL_LIGHT0_ = 0x4000, GL_AMBIENT_ = 0x1200,
    GL_DIFFUSE_ = 0x1201, GL_SPECULAR_ = 0x1202, GL_POSITION_ = 0x1203, GL_LIGHT_MODEL_AMBIENT_ = 0x0B53, GL_FRONT_AND_BACK_ = 0x0408,
    GL_VERSION_ = 0x1F02, GL_RENDERER_ = 0x1F01, GL_TEXTURE_CROP_RECT_OES_ = 0x8B9D, GL_DEPTH_TEST_ = 0x0B71,
    GL_UNPACK_ALIGNMENT_ = 0x0CF5, GL_PACK_ALIGNMENT_ = 0x0D05, GL_COMBINE_ = 0x8570, GL_COMBINE_RGB_ = 0x8571,
    GL_COMBINE_ALPHA_ = 0x8572, GL_SRC0_RGB_ = 0x8580, GL_SRC1_RGB_ = 0x8581, GL_SRC0_ALPHA_ = 0x8588, GL_OPERAND0_RGB_ = 0x8590,
    GL_OPERAND1_RGB_ = 0x8591, GL_OPERAND0_ALPHA_ = 0x8598, GL_SRC_COLOR_ = 0x0300, GL_CONSTANT_ = 0x8576, GL_PRIMARY_COLOR_ = 0x8577,
    GL_TEXTURE_ = 0x1702, GL_ADD_ = 0x0104, GL_FOG_ = 0x0B60, GL_FOG_MODE_ = 0x0B65, GL_FOG_START_ = 0x0B63, GL_FOG_END_ = 0x0B64,
    GL_FOG_COLOR_ = 0x0B66, GL_LINEAR_ = 0x2601, GL_TEXTURE0_ = 0x84C0, GL_TEXTURE1_ = 0x84C1, GL_CLIP_PLANE0_ = 0x3000,
    GL_FLAT_ = 0x1D00, GL_SMOOTH_ = 0x1D01, GL_POINTS_ = 0, GL_LINES_ = 1, GL_LINE_LOOP_ = 2, GL_LINE_STRIP_ = 3,
    GL_SPOT_DIRECTION_ = 0x1204, GL_SPOT_EXPONENT_ = 0x1205, GL_SPOT_CUTOFF_ = 0x1206, GL_CONSTANT_ATTENUATION_ = 0x1207,
    GL_LINEAR_ATTENUATION_ = 0x1208, GL_SHININESS_ = 0x1601, GL_COLOR_MATERIAL_ = 0x0B57, GL_NORMALIZE_ = 0x0BA1,
    GL_RESCALE_NORMAL_ = 0x803A, GL_EXP_ = 0x0800, GL_EXP2_ = 0x0801, GL_FOG_DENSITY_ = 0x0B62, GL_RGB_ = 0x1907,
    GL_LUMINANCE_ALPHA_ = 0x190A, GL_DECAL_ = 0x2101, GL_RGB_SCALE_ = 0x8573, GL_ADD_SIGNED_ = 0x8574, GL_INTERPOLATE_ = 0x8575,
    GL_SUBTRACT_ = 0x84E7, GL_DOT3_RGB_ = 0x86AE, GL_DOT3_RGBA_ = 0x86AF, GL_SRC2_RGB_ = 0x8582, GL_SRC1_ALPHA_ = 0x8589,
    GL_SRC2_ALPHA_ = 0x858A, GL_OPERAND2_RGB_ = 0x8592, GL_OPERAND1_ALPHA_ = 0x8599, GL_OPERAND2_ALPHA_ = 0x859A,
    GL_ONE_MINUS_SRC_COLOR_ = 0x0301, GL_PREVIOUS_ = 0x8578, GL_TEXTURE_CUBE_MAP_ = 0x8513, GL_TEXTURE_CUBE_MAP_POSITIVE_X_ = 0x8515,
    GL_POINT_SPRITE_OES_ = 0x8861, GL_COORD_REPLACE_OES_ = 0x8862, GL_GENERATE_MIPMAP_ = 0x8191, GL_LINEAR_MIPMAP_NEAREST_ = 0x2701,
    GL_FIXED_ = 0x140C
};

#define GL1_SIZE 64

/* The functions of OpenGL ES 1 the scenes call, as an app's GL10 calls them. */
typedef struct gl1 {
    void (*ClearColor)(float, float, float, float);
    void (*Clear)(u32);
    void (*Viewport)(i32, i32, i32, i32);
    void (*MatrixMode)(u32);
    void (*LoadIdentity)(void);
    void (*LoadMatrixf)(const float *);
    void (*MultMatrixf)(const float *);
    void (*PushMatrix)(void);
    void (*PopMatrix)(void);
    void (*Translatef)(float, float, float);
    void (*Rotatef)(float, float, float, float);
    void (*Scalef)(float, float, float);
    void (*EnableClientState)(u32);
    void (*DisableClientState)(u32);
    void (*VertexPointer)(i32, u32, i32, const void *);
    void (*ColorPointer)(i32, u32, i32, const void *);
    void (*TexCoordPointer)(i32, u32, i32, const void *);
    void (*NormalPointer)(u32, i32, const void *);
    void (*Color4f)(float, float, float, float);
    void (*Normal3f)(float, float, float);
    void (*Enable)(u32);
    void (*Disable)(u32);
    void (*GenTextures)(i32, u32 *);
    void (*DeleteTextures)(i32, const u32 *);
    void (*BindTexture)(u32, u32);
    void (*TexImage2D)(u32, i32, i32, i32, i32, i32, u32, u32, const void *);
    void (*TexParameteri)(u32, u32, i32);
    void (*TexParameteriv)(u32, u32, const i32 *);
    void (*TexEnvi)(u32, u32, i32);
    void (*TexEnvfv)(u32, u32, const float *);
    void (*BlendFunc)(u32, u32);
    void (*AlphaFunc)(u32, float);
    void (*Lightfv)(u32, u32, const float *);
    void (*LightModelfv)(u32, const float *);
    void (*Materialfv)(u32, u32, const float *);
    void (*Fogf)(u32, float);
    void (*Fogfv)(u32, const float *);
    void (*GenBuffers)(i32, u32 *);
    void (*DeleteBuffers)(i32, const u32 *);
    void (*BindBuffer)(u32, u32);
    void (*BufferData)(u32, intptr_t, const void *, u32);
    void (*DrawArrays)(u32, i32, i32);
    void (*DrawElements)(u32, i32, u32, const void *);
    void (*DrawTexiOES)(i32, i32, i32, i32, i32);
    void (*PixelStorei)(u32, i32);
    void (*ReadPixels)(i32, i32, i32, i32, u32, u32, void *);
    u32 (*GetError)(void);
    const u8 *(*GetString)(u32);
    void (*ActiveTexture)(u32);
    void (*ClientActiveTexture)(u32);
    void (*ClipPlanef)(u32, const float *);
    void (*ShadeModel)(u32);
    void (*PointSize)(float);
    void (*Lightf)(u32, u32, float);
    void (*Materialf)(u32, u32, float);
    void (*TexEnvf)(u32, u32, float);
    void (*TexEnvx)(u32, u32, i32);
    void (*Color4x)(i32, i32, i32, i32);
    void (*TexParameterf)(u32, u32, float);
    void (*GetIntegerv)(u32, i32 *);
} gl1;

static bool gl1_resolve(gl1 *f, void *(*get)(const char *name))
{
    static const char *const names[] = {
        "glClearColor", "glClear", "glViewport", "glMatrixMode", "glLoadIdentity", "glLoadMatrixf", "glMultMatrixf", "glPushMatrix",
        "glPopMatrix", "glTranslatef", "glRotatef", "glScalef", "glEnableClientState", "glDisableClientState", "glVertexPointer",
        "glColorPointer", "glTexCoordPointer", "glNormalPointer", "glColor4f", "glNormal3f", "glEnable", "glDisable", "glGenTextures",
        "glDeleteTextures", "glBindTexture", "glTexImage2D", "glTexParameteri", "glTexParameteriv", "glTexEnvi", "glTexEnvfv",
        "glBlendFunc", "glAlphaFunc", "glLightfv", "glLightModelfv", "glMaterialfv", "glFogf", "glFogfv", "glGenBuffers",
        "glDeleteBuffers", "glBindBuffer", "glBufferData", "glDrawArrays", "glDrawElements", "glDrawTexiOES", "glPixelStorei",
        "glReadPixels", "glGetError", "glGetString", "glActiveTexture", "glClientActiveTexture", "glClipPlanef", "glShadeModel",
        "glPointSize", "glLightf", "glMaterialf", "glTexEnvf", "glTexEnvx", "glColor4x", "glTexParameterf", "glGetIntegerv",
    };
    void **slots = (void **)f;
    size_t i;
    bool all = true;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        slots[i] = get(names[i]);
        if (!slots[i]) all = false;
    }
    return all;
}

typedef struct gl1_run {
    const gl1 *f;
    const char *level;                 /* "9_3", or this PC's own */
    const char *pictures;              /* where each scene's picture is written, or NULL */
    bool compare;                      /* each picture compared with the PC's own level's of that scene, where it is there */
    void (*say)(const char *line, void *user);
    void *user;
    /* A name drawn by the shell's drawing as Megler's Paint.getTextPath and Canvas.drawPath draw a label of Google Maps' into a
       bitmap: w x h, premultiplied R, G, B, A; NULL where there is none (mg_angle_windows_label). */
    bool (*label)(void *user, const char *ascii, u32 ink, u32 halo, int w, int h, u8 *rgba);
    void *label_user;
    int checks, failed, compared;
    char scene[40];
} gl1_run;

static void gl1_say(gl1_run *r, const char *fmt, ...)
{
    char line[600];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    r->say(line, r->user);
}

static void gl1_check(gl1_run *r, bool ok, const char *what)
{
    r->checks++;
    if (ok) return;
    r->failed++;
    gl1_say(r, "  FAIL OpenGL ES 1 at %s, %s: %s", r->level, r->scene, what);
}

/* A pixel of the pbuffer, rows from the bottom as OpenGL has them, as 0xRRGGBBAA. */
static u32 gl1_pixel(gl1_run *r, int x, int y)
{
    u8 p[4] = { 0, 0, 0, 0 };
    r->f->ReadPixels(x, y, 1, 1, GL_RGBA_, GL_UNSIGNED_BYTE_, p);
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}

static bool gl1_near(u32 got, u32 want, int tolerance)
{
    int i;
    for (i = 0; i < 32; i += 8) {
        int a = (int)(got >> i & 255), b = (int)(want >> i & 255);
        if (a - b > tolerance || b - a > tolerance) return false;
    }
    return true;
}

static void gl1_expect(gl1_run *r, int x, int y, u32 want)
{
    char what[160];
    u32 got = gl1_pixel(r, x, y);
    snprintf(what, sizeof(what), "pixel %d,%d is %08x, expected %08x", x, y, (unsigned)got, (unsigned)want);
    gl1_check(r, gl1_near(got, want, 3), what);
}

/*
 * The scene's picture as a BMP (B, G, R, A rows from the bottom, as OpenGL reads them), and at 9_3 compared with the one the
 * PC's own level drew of the same scene (written before, by the run without the flag): every pixel the same, each channel
 * within 2 -- ANGLE's own uber shader there, the ESSL 1.00 shaders here.
 */
static void gl1_picture(gl1_run *r)
{
    u8 rgba[GL1_SIZE * GL1_SIZE * 4], file[54 + sizeof(rgba)], own[54 + sizeof(rgba)];
    char path[700], what[200];
    FILE *out, *in;
    int i, differ = 0, worst = 0, at = -1;
    u32 v;
    if (!r->pictures) return;
    r->f->PixelStorei(GL_PACK_ALIGNMENT_, 1);
    r->f->ReadPixels(0, 0, GL1_SIZE, GL1_SIZE, GL_RGBA_, GL_UNSIGNED_BYTE_, rgba);
    memset(file, 0, 54);
    file[0] = 'B';
    file[1] = 'M';
    v = (u32)sizeof(file);
    memcpy(file + 2, &v, 4);
    v = 54;
    memcpy(file + 10, &v, 4);
    v = 40;
    memcpy(file + 14, &v, 4);
    v = GL1_SIZE;
    memcpy(file + 18, &v, 4);
    memcpy(file + 22, &v, 4);
    file[26] = 1;
    file[28] = 32;
    for (i = 0; i < GL1_SIZE * GL1_SIZE; i++) {
        file[54 + i * 4] = rgba[i * 4 + 2];
        file[54 + i * 4 + 1] = rgba[i * 4 + 1];
        file[54 + i * 4 + 2] = rgba[i * 4];
        file[54 + i * 4 + 3] = rgba[i * 4 + 3];
    }
    snprintf(path, sizeof(path), "%s/gles1-%s-%s.bmp", r->pictures, r->level, r->scene);
    out = fopen(path, "wb");
    if (out) {
        fwrite(file, 1, sizeof(file), out);
        fclose(out);
    }
    if (!r->compare) return;
    snprintf(path, sizeof(path), "%s/gles1-own-%s.bmp", r->pictures, r->scene);
    in = fopen(path, "rb");
    if (!in) return;
    i = (int)fread(own, 1, sizeof(own), in);
    fclose(in);
    r->compared++;
    if (i != (int)sizeof(own)) {
        gl1_check(r, false, "the PC's own level's picture of this scene is not one of ours");
        return;
    }
    for (i = 54; i < (int)sizeof(own); i++) {
        int d = (int)file[i] - (int)own[i];
        if (d < 0) d = -d;
        if (d > 2 && (i - 54) / 4 != at) {
            differ++;
            at = (i - 54) / 4;
        }
        if (d > worst) worst = d;
    }
    snprintf(what, sizeof(what), "%d of its %d pixels differ from the PC's own level's (by %d at most)", differ, GL1_SIZE * GL1_SIZE, worst);
    gl1_check(r, differ == 0, what);
}

/* A scene begun: the background cleared, the projection a pixel to a unit with y up (glLoadMatrixf), the modelview none. */
static void gl1_begin(gl1_run *r, const char *scene)
{
    static const float ortho[16] = { 2.0f / GL1_SIZE, 0, 0, 0, 0, 2.0f / GL1_SIZE, 0, 0, 0, 0, -1, 0, -1, -1, 0, 1 };
    const gl1 *f = r->f;
    snprintf(r->scene, sizeof(r->scene), "%s", scene);
    while (f->GetError()) {}
    f->Viewport(0, 0, GL1_SIZE, GL1_SIZE);
    f->ClearColor(0.25f, 0.5f, 0.75f, 1.0f);
    f->Clear(GL_COLOR_BUFFER_BIT_ | GL_DEPTH_BUFFER_BIT_);
    f->MatrixMode(GL_PROJECTION_);
    f->LoadMatrixf(ortho);
    f->MatrixMode(GL_MODELVIEW_);
    f->LoadIdentity();
}

/* A scene ended: no error, its picture written, the state it set back as it was. */
static void gl1_end(gl1_run *r)
{
    const gl1 *f = r->f;
    u32 e = f->GetError();
    char what[80];
    snprintf(what, sizeof(what), "glGetError is 0x%x", (unsigned)e);
    gl1_check(r, e == GL_NO_ERROR_, what);
    gl1_picture(r);
    f->DisableClientState(GL_VERTEX_ARRAY_);
    f->DisableClientState(GL_COLOR_ARRAY_);
    f->DisableClientState(GL_TEXTURE_COORD_ARRAY_);
    f->DisableClientState(GL_NORMAL_ARRAY_);
    f->Disable(GL_TEXTURE_2D_);
    f->Disable(GL_BLEND_);
    f->Disable(GL_ALPHA_TEST_);
    f->Disable(GL_LIGHTING_);
    f->Disable(GL_FOG_);
    f->Disable(GL_DEPTH_TEST_);
    f->Disable(GL_CLIP_PLANE0_);
    f->Disable(GL_COLOR_MATERIAL_);
    f->Disable(GL_NORMALIZE_);
    f->Disable(GL_RESCALE_NORMAL_);
    f->Disable(GL_POINT_SPRITE_OES_);
    f->ShadeModel(GL_SMOOTH_);
    f->TexEnvi(GL_TEXTURE_ENV_, GL_TEXTURE_ENV_MODE_, GL_MODULATE_);
    f->BindBuffer(GL_ARRAY_BUFFER_, 0);
    f->BindBuffer(GL_ELEMENT_ARRAY_BUFFER_, 0);
    f->Color4f(1, 1, 1, 1);
}

static const u32 RED = 0xFF0000FFu, GREEN = 0x00FF00FFu, BLUE = 0x0000FFFFu, YELLOW = 0xFFFF00FFu, BACKGROUND = 0x4080BFFFu;

/* A texture of NEAREST texels, clamped. */
static u32 gl1_texture(const gl1 *f, int width, int height, u32 format, const u8 *texels)
{
    u32 t = 0;
    f->GenTextures(1, &t);
    f->BindTexture(GL_TEXTURE_2D_, t);
    f->PixelStorei(GL_UNPACK_ALIGNMENT_, 1);
    f->TexImage2D(GL_TEXTURE_2D_, 0, (i32)format, width, height, 0, format, GL_UNSIGNED_BYTE_, texels);
    f->TexParameteri(GL_TEXTURE_2D_, GL_TEXTURE_MIN_FILTER_, GL_NEAREST_);
    f->TexParameteri(GL_TEXTURE_2D_, GL_TEXTURE_MAG_FILTER_, GL_NEAREST_);
    f->TexParameteri(GL_TEXTURE_2D_, GL_TEXTURE_WRAP_S_, GL_CLAMP_TO_EDGE_);
    f->TexParameteri(GL_TEXTURE_2D_, GL_TEXTURE_WRAP_T_, GL_CLAMP_TO_EDGE_);
    return t;
}

/* The map's four-coloured tile: red, green (bottom row), blue, yellow (top row). */
static const u8 k_tile[16] = { 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 0, 255 };

static void gl1_scenes(gl1_run *r)
{
    const gl1 *f = r->f;
    /* A quad of x0,y0 to x1,y1 as a strip, with texture coordinates 0..1 over it. */
    float quad[8], uv[8] = { 0, 0, 1, 0, 0, 1, 1, 1 };
#define QUAD(x0, y0, x1, y1) (quad[0] = (x0), quad[1] = (y0), quad[2] = (x1), quad[3] = (y0), quad[4] = (x0), quad[5] = (y1), quad[6] = (x1), quad[7] = (y1))
    u32 tile = gl1_texture(f, 2, 2, GL_RGBA_, k_tile), alpha, half, buffers[2] = { 0, 0 };

    /* The map's tile: client arrays of positions, texture coordinates and colours (white and grey), the modelview multiplied
       by a move (glMultMatrixf), the texture modulated by the vertex colour. */
    {
        static const float move[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 4, 4, 0, 1 };
        static const u8 white[16] = { 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 };
        gl1_begin(r, "tile");
        f->MultMatrixf(move);
        QUAD(4, 4, 36, 36);
        f->Enable(GL_TEXTURE_2D_);
        f->BindTexture(GL_TEXTURE_2D_, tile);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_TEXTURE_ENV_MODE_, GL_MODULATE_);
        f->EnableClientState(GL_VERTEX_ARRAY_);
        f->EnableClientState(GL_TEXTURE_COORD_ARRAY_);
        f->EnableClientState(GL_COLOR_ARRAY_);
        f->VertexPointer(2, GL_FLOAT_, 0, quad);
        f->TexCoordPointer(2, GL_FLOAT_, 0, uv);
        f->ColorPointer(4, GL_UNSIGNED_BYTE_, 0, white);
        f->DrawArrays(GL_TRIANGLE_STRIP_, 0, 4);
        gl1_expect(r, 16, 16, RED);
        gl1_expect(r, 32, 16, GREEN);
        gl1_expect(r, 16, 32, BLUE);
        gl1_expect(r, 32, 32, YELLOW);
        gl1_expect(r, 50, 50, BACKGROUND);
        gl1_end(r);
    }
    {
        static const u8 grey[16] = { 128, 128, 128, 255, 128, 128, 128, 255, 128, 128, 128, 255, 128, 128, 128, 255 };
        gl1_begin(r, "tile-modulated");
        QUAD(8, 8, 40, 40);
        f->Enable(GL_TEXTURE_2D_);
        f->BindTexture(GL_TEXTURE_2D_, tile);
        f->EnableClientState(GL_VERTEX_ARRAY_);
        f->EnableClientState(GL_TEXTURE_COORD_ARRAY_);
        f->EnableClientState(GL_COLOR_ARRAY_);
        f->VertexPointer(2, GL_FLOAT_, 0, quad);
        f->TexCoordPointer(2, GL_FLOAT_, 0, uv);
        f->ColorPointer(4, GL_UNSIGNED_BYTE_, 0, grey);
        f->DrawArrays(GL_TRIANGLE_STRIP_, 0, 4);
        gl1_expect(r, 16, 16, 0x800000FFu);
        gl1_expect(r, 32, 32, 0x808000FFu);
        gl1_end(r);
    }

    /* Roads: positions and colours interleaved in a buffer object, triangles indexed from another (glDrawElements). */
    {
        static const struct { float x, y; u8 rgba[4]; } road[] = {
            { 4, 40, { 255, 0, 255, 255 } }, { 60, 40, { 255, 0, 255, 255 } }, { 4, 48, { 255, 0, 255, 255 } }, { 60, 48, { 255, 0, 255, 255 } },
            { 28, 4, { 255, 128, 0, 255 } }, { 36, 4, { 255, 128, 0, 255 } }, { 28, 60, { 255, 128, 0, 255 } }, { 36, 60, { 255, 128, 0, 255 } },
        };
        static const u16 indices[] = { 0, 1, 2, 2, 1, 3, 4, 5, 6, 6, 5, 7 };
        gl1_begin(r, "roads");
        f->GenBuffers(2, buffers);
        f->BindBuffer(GL_ARRAY_BUFFER_, buffers[0]);
        f->BufferData(GL_ARRAY_BUFFER_, (intptr_t)sizeof(road), road, GL_STATIC_DRAW_);
        f->BindBuffer(GL_ELEMENT_ARRAY_BUFFER_, buffers[1]);
        f->BufferData(GL_ELEMENT_ARRAY_BUFFER_, (intptr_t)sizeof(indices), indices, GL_STATIC_DRAW_);
        f->EnableClientState(GL_VERTEX_ARRAY_);
        f->EnableClientState(GL_COLOR_ARRAY_);
        f->VertexPointer(2, GL_FLOAT_, (i32)sizeof(road[0]), (const void *)0);
        f->ColorPointer(4, GL_UNSIGNED_BYTE_, (i32)sizeof(road[0]), (const void *)8);
        f->DrawElements(GL_TRIANGLES_, 12, GL_UNSIGNED_SHORT_, (const void *)0);
        gl1_expect(r, 10, 44, 0xFF00FFFFu);
        gl1_expect(r, 32, 20, 0xFF8000FFu);
        gl1_expect(r, 10, 20, BACKGROUND);
        gl1_end(r);
    }

    /* The modelview pushed, moved, turned a quarter and scaled, popped: a 4x2 quad becomes x 46..48, y 40..48. */
    {
        static const float square[8] = { 0, 0, 4, 0, 0, 2, 4, 2 };
        gl1_begin(r, "matrices");
        f->PushMatrix();
        f->Translatef(48, 40, 0);
        f->Rotatef(90, 0, 0, 1);
        f->Scalef(2, 1, 1);
        f->EnableClientState(GL_VERTEX_ARRAY_);
        f->VertexPointer(2, GL_FLOAT_, 0, square);
        f->Color4f(0, 1, 1, 1);
        f->DrawArrays(GL_TRIANGLE_STRIP_, 0, 4);
        f->PopMatrix();
        f->Color4f(1, 0, 0, 1);
        f->DrawArrays(GL_TRIANGLE_STRIP_, 0, 4);
        gl1_expect(r, 47, 44, 0x00FFFFFFu);
        gl1_expect(r, 49, 44, BACKGROUND);
        gl1_expect(r, 45, 44, BACKGROUND);
        gl1_expect(r, 2, 1, RED);
        gl1_end(r);
    }

    /* Labels: a glyph's coverage as an alpha texture, modulated by the label's colour and blended over the map; and the same
       cut by the alpha test instead. */
    {
        static const u8 coverage[2] = { 255, 0 };
        alpha = gl1_texture(f, 2, 1, GL_ALPHA_, coverage);
        gl1_begin(r, "label-blend");
        QUAD(8, 8, 40, 24);
        f->Enable(GL_TEXTURE_2D_);
        f->BindTexture(GL_TEXTURE_2D_, alpha);
        f->Enable(GL_BLEND_);
        f->BlendFunc(GL_SRC_ALPHA_, GL_ONE_MINUS_SRC_ALPHA_);
        f->EnableClientState(GL_VERTEX_ARRAY_);
        f->EnableClientState(GL_TEXTURE_COORD_ARRAY_);
        f->VertexPointer(2, GL_FLOAT_, 0, quad);
        f->TexCoordPointer(2, GL_FLOAT_, 0, uv);
        f->Color4f(1, 0, 0, 1);
        f->DrawArrays(GL_TRIANGLE_STRIP_, 0, 4);
        gl1_expect(r, 16, 16, RED);
        gl1_expect(r, 32, 16, BACKGROUND);
        gl1_end(r);

        gl1_begin(r, "label-alpha-test");
        f->Enable(GL_TEXTURE_2D_);
        f->BindTexture(GL_TEXTURE_2D_, alpha);
        f->Enable(GL_ALPHA_TEST_);
        f->AlphaFunc(GL_GREATER_, 0.5f);
        f->EnableClientState(GL_VERTEX_ARRAY_);
        f->EnableClientState(GL_TEXTURE_COORD_ARRAY_);
        f->VertexPointer(2, GL_FLOAT_, 0, quad);
        f->TexCoordPointer(2, GL_FLOAT_, 0, uv);
        f->Color4f(0, 1, 0, 1);
        f->DrawArrays(GL_TRIANGLE_STRIP_, 0, 4);
        gl1_expect(r, 16, 16, GREEN);
        gl1_expect(r, 32, 16, BACKGROUND);
        gl1_end(r);
    }

    /* A texture of white at half alpha replacing the colour (GL_REPLACE), blended over the background. */
    {
        static const u8 white_half[4] = { 255, 255, 255, 128 };
        half = gl1_texture(f, 1, 1, GL_RGBA_, white_half);
        gl1_begin(r, "replace-blend");
        QUAD(8, 8, 56, 56);
        f->Enable(GL_TEXTURE_2D_);
        f->BindTexture(GL_TEXTURE_2D_, half);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_TEXTURE_ENV_MODE_, GL_REPLACE_);
        f->Enable(GL_BLEND_);
        f->BlendFunc(GL_SRC_ALPHA_, GL_ONE_MINUS_SRC_ALPHA_);
        f->EnableClientState(GL_VERTEX_ARRAY_);
        f->EnableClientState(GL_TEXTURE_COORD_ARRAY_);
        f->VertexPointer(2, GL_FLOAT_, 0, quad);
        f->TexCoordPointer(2, GL_FLOAT_, 0, uv);
        f->Color4f(0, 0, 0, 1);
        f->DrawArrays(GL_TRIANGLE_STRIP_, 0, 4);
        /* 255 a + background (1 - a), a = 128/255; alpha 255 (a a + 1 - a). */
        gl1_expect(r, 32, 32, 0xA0C0DFBFu);
        gl1_end(r);
    }

    /* Lit: one light from the viewer, the material's diffuse 0.5, no ambient light: half grey. */
    {
        static const float dir[4] = { 0, 0, 1, 0 }, white[4] = { 1, 1, 1, 1 }, none[4] = { 0, 0, 0, 1 }, half_grey[4] = { 0.5f, 0.5f, 0.5f, 1 };
        gl1_begin(r, "lit");
        QUAD(8, 8, 56, 56);
        f->Enable(GL_LIGHTING_);
        f->Enable(GL_LIGHT0_);
        f->Lightfv(GL_LIGHT0_, GL_POSITION_, dir);
        f->Lightfv(GL_LIGHT0_, GL_DIFFUSE_, white);
        f->Lightfv(GL_LIGHT0_, GL_AMBIENT_, none);
        f->Lightfv(GL_LIGHT0_, GL_SPECULAR_, none);
        f->LightModelfv(GL_LIGHT_MODEL_AMBIENT_, none);
        f->Materialfv(GL_FRONT_AND_BACK_, GL_DIFFUSE_, half_grey);
        f->Materialfv(GL_FRONT_AND_BACK_, GL_AMBIENT_, none);
        f->Normal3f(0, 0, 1);
        f->EnableClientState(GL_VERTEX_ARRAY_);
        f->VertexPointer(2, GL_FLOAT_, 0, quad);
        f->DrawArrays(GL_TRIANGLE_STRIP_, 0, 4);
        gl1_expect(r, 32, 32, 0x808080FFu);
        f->Disable(GL_LIGHT0_);
        gl1_end(r);
    }

    /* The combiner: the texture modulated by the environment's colour (GL_COMBINE, GL_MODULATE of GL_TEXTURE and GL_CONSTANT),
       its alpha the vertex colour's. */
    {
        static const float env[4] = { 0.5f, 1, 0.25f, 1 };
        gl1_begin(r, "combine");
        QUAD(8, 8, 40, 40);
        f->Enable(GL_TEXTURE_2D_);
        f->BindTexture(GL_TEXTURE_2D_, tile);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_TEXTURE_ENV_MODE_, GL_COMBINE_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_COMBINE_RGB_, GL_MODULATE_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_SRC0_RGB_, GL_TEXTURE_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_OPERAND0_RGB_, GL_SRC_COLOR_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_SRC1_RGB_, GL_CONSTANT_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_OPERAND1_RGB_, GL_SRC_COLOR_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_COMBINE_ALPHA_, GL_REPLACE_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_SRC0_ALPHA_, GL_PRIMARY_COLOR_);
        f->TexEnvfv(GL_TEXTURE_ENV_, GL_TEXTURE_ENV_COLOR_, env);
        f->EnableClientState(GL_VERTEX_ARRAY_);
        f->EnableClientState(GL_TEXTURE_COORD_ARRAY_);
        f->VertexPointer(2, GL_FLOAT_, 0, quad);
        f->TexCoordPointer(2, GL_FLOAT_, 0, uv);
        f->Color4f(1, 1, 1, 1);
        f->DrawArrays(GL_TRIANGLE_STRIP_, 0, 4);
        gl1_expect(r, 16, 16, 0x800000FFu);
        gl1_expect(r, 32, 16, 0x00FF00FFu);
        gl1_expect(r, 32, 32, 0x80FF00FFu);
        gl1_end(r);
    }

    /* Fog, linear, from 0 to 2 in the eye's depth: the quad at depth 1 (z -1) takes half of the fog's colour. */
    {
        static const float fog_color[4] = { 1, 1, 1, 1 };
        static const float at_depth[12] = { 8, 8, -1, 56, 8, -1, 8, 56, -1, 56, 56, -1 };
        static const float far_ortho[16] = { 2.0f / GL1_SIZE, 0, 0, 0, 0, 2.0f / GL1_SIZE, 0, 0, 0, 0, -0.5f, 0, -1, -1, 0, 1 };
        gl1_begin(r, "fog");
        f->MatrixMode(GL_PROJECTION_);
        f->LoadMatrixf(far_ortho);
        f->MatrixMode(GL_MODELVIEW_);
        f->Enable(GL_FOG_);
        f->Fogf(GL_FOG_MODE_, (float)GL_LINEAR_);
        f->Fogf(GL_FOG_START_, 0);
        f->Fogf(GL_FOG_END_, 2);
        f->Fogfv(GL_FOG_COLOR_, fog_color);
        f->EnableClientState(GL_VERTEX_ARRAY_);
        f->VertexPointer(3, GL_FLOAT_, 0, at_depth);
        f->Color4f(0, 0, 0, 1);
        f->DrawArrays(GL_TRIANGLE_STRIP_, 0, 4);
        gl1_expect(r, 32, 32, 0x808080FFu);
        gl1_end(r);
    }

    /* glDrawTexOES: the tile drawn as a 16x16 rectangle at 40,40, its crop the whole texture. */
    {
        static const i32 crop[4] = { 0, 0, 2, 2 };
        gl1_begin(r, "draw-texture");
        f->Enable(GL_TEXTURE_2D_);
        f->BindTexture(GL_TEXTURE_2D_, tile);
        f->TexParameteriv(GL_TEXTURE_2D_, GL_TEXTURE_CROP_RECT_OES_, crop);
        f->Color4f(1, 1, 1, 1);
        f->DrawTexiOES(40, 40, 0, 16, 16);
        gl1_expect(r, 44, 44, RED);
        gl1_expect(r, 52, 44, GREEN);
        gl1_expect(r, 44, 52, BLUE);
        gl1_expect(r, 52, 52, YELLOW);
        gl1_expect(r, 36, 36, BACKGROUND);
        gl1_end(r);
    }

    /* The eight lights at once. A program feature level 9_3 refuses must have its draws refused, each time, and the next state
       draw: where ANGLE ended the app at the second. Drawn, it is white. */
    {
        static const float dir[4] = { 0, 0, 1, 0 }, white[4] = { 1, 1, 1, 1 }, none[4] = { 0, 0, 0, 1 };
        u32 first, second;
        int i;
        gl1_begin(r, "eight-lights");
        QUAD(8, 8, 56, 56);
        f->Enable(GL_LIGHTING_);
        for (i = 0; i < 8; i++) {
            f->Enable(GL_LIGHT0_ + (u32)i);
            f->Lightfv(GL_LIGHT0_ + (u32)i, GL_POSITION_, dir);
            f->Lightfv(GL_LIGHT0_ + (u32)i, GL_DIFFUSE_, white);
            f->Lightfv(GL_LIGHT0_ + (u32)i, GL_AMBIENT_, none);
        }
        f->Materialfv(GL_FRONT_AND_BACK_, GL_DIFFUSE_, white);
        f->Normal3f(0, 0, 1);
        f->EnableClientState(GL_VERTEX_ARRAY_);
        f->VertexPointer(2, GL_FLOAT_, 0, quad);
        f->DrawArrays(GL_TRIANGLE_STRIP_, 0, 4);
        first = f->GetError();
        f->DrawArrays(GL_TRIANGLE_STRIP_, 0, 4);
        second = f->GetError();
        if (first == GL_NO_ERROR_) {
            gl1_say(r, "  eight lights: drawn");
            gl1_check(r, second == GL_NO_ERROR_, "the second draw of eight lights failed where the first did not");
            gl1_expect(r, 32, 32, 0xFFFFFFFFu);
        } else {
            gl1_say(r, "  eight lights: refused (0x%x, then 0x%x), as this level's vertex programs are short", (unsigned)first, (unsigned)second);
            gl1_check(r, first == GL_INVALID_OPERATION_ && second == GL_INVALID_OPERATION_, "a refused state's draws are not refused with GL_INVALID_OPERATION");
        }
        for (i = 0; i < 8; i++) f->Disable(GL_LIGHT0_ + (u32)i);
        f->Disable(GL_LIGHTING_);
        f->Color4f(0, 0, 1, 1);
        f->DrawArrays(GL_TRIANGLE_STRIP_, 0, 4);
        gl1_expect(r, 32, 32, BLUE);
        gl1_end(r);
    }
#undef QUAD
    f->DeleteBuffers(2, buffers);
    f->DeleteTextures(1, &tile);
    f->DeleteTextures(1, &alpha);
    f->DeleteTextures(1, &half);
}

/* A quad of x0,y0 to x1,y1 drawn as a strip, with texture coordinates 0..1 over it on unit 0 (and reversed on unit 1). */
static void gl1_quad(const gl1 *f, float x0, float y0, float x1, float y1)
{
    float quad[8], uv[8] = { 0, 0, 1, 0, 0, 1, 1, 1 };
    quad[0] = x0, quad[1] = y0, quad[2] = x1, quad[3] = y0, quad[4] = x0, quad[5] = y1, quad[6] = x1, quad[7] = y1;
    f->EnableClientState(GL_VERTEX_ARRAY_);
    f->EnableClientState(GL_TEXTURE_COORD_ARRAY_);
    f->VertexPointer(2, GL_FLOAT_, 0, quad);
    f->TexCoordPointer(2, GL_FLOAT_, 0, uv);
    f->DrawArrays(GL_TRIANGLE_STRIP_, 0, 4);
}

/*
 * What a picture alone can tell between the two levels, each state a program of its own: every texture environment for every
 * base format, the combiner's every function, two texture units, a cube map, fog of each kind, a clip plane, lights of each
 * kind with the material from the vertex colours, normals scaled and normalised, points and point sprites, flat shading,
 * fixed-point and short arrays with a fan of byte indices, lines, mipmaps made by GL_GENERATE_MIPMAP, the texture matrix. At
 * 9_3 each picture is compared with the PC's own level's (gl1_picture); a few have pixels checked here as well.
 */
static void gl1_variants(gl1_run *r)
{
    static const u8 rgb[12] = { 200, 100, 50, 50, 200, 100, 100, 50, 200, 250, 250, 250 };
    static const u8 rgba[16] = { 200, 100, 50, 255, 50, 200, 100, 128, 100, 50, 200, 64, 250, 250, 250, 0 };
    static const u8 lum[4] = { 200, 100, 50, 250 }, lum_alpha[8] = { 200, 255, 100, 128, 50, 64, 250, 0 }, alpha[4] = { 255, 128, 64, 0 };
    static const u32 formats[5] = { GL_RGB_, GL_RGBA_, GL_LUMINANCE_, GL_LUMINANCE_ALPHA_, GL_ALPHA_ };
    static const struct { u32 mode; const char *name; } envs[5] = {
        { GL_MODULATE_, "env-modulate" }, { GL_REPLACE_, "env-replace" }, { GL_DECAL_, "env-decal" }, { GL_BLEND_, "env-blend" }, { GL_ADD_, "env-add" },
    };
    static const float env_color[4] = { 0.2f, 0.4f, 0.6f, 0.8f };
    const gl1 *f = r->f;
    const u8 *texels[5] = { rgb, rgba, lum, lum_alpha, alpha };
    u32 tex[5], cube = 0, mip = 0;
    int i, m;
    for (i = 0; i < 5; i++) tex[i] = gl1_texture(f, 2, 2, formats[i], texels[i]);

    /* The texture environments, each over the five base formats, blended. */
    for (m = 0; m < 5; m++) {
        gl1_begin(r, envs[m].name);
        f->Enable(GL_TEXTURE_2D_);
        f->Enable(GL_BLEND_);
        f->BlendFunc(GL_SRC_ALPHA_, GL_ONE_MINUS_SRC_ALPHA_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_TEXTURE_ENV_MODE_, (i32)envs[m].mode);
        f->TexEnvfv(GL_TEXTURE_ENV_, GL_TEXTURE_ENV_COLOR_, env_color);
        f->Color4f(0.5f, 0.75f, 1.0f, 0.5f);
        for (i = 0; i < 5; i++) {
            f->BindTexture(GL_TEXTURE_2D_, tex[i]);
            gl1_quad(f, 2.0f + 12 * i, 8, 12.0f + 12 * i, 56);
        }
        gl1_end(r);
    }

    /* The combiner: each function of its colour, and of its alpha, of sources and operands of each kind, scaled by 1 and 2. */
    {
        static const u32 rgb_fn[8] = { GL_REPLACE_, GL_MODULATE_, GL_ADD_, GL_ADD_SIGNED_, GL_INTERPOLATE_, GL_SUBTRACT_, GL_DOT3_RGB_, GL_DOT3_RGBA_ };
        static const u32 alpha_fn[8] = { GL_REPLACE_, GL_MODULATE_, GL_ADD_, GL_ADD_SIGNED_, GL_INTERPOLATE_, GL_SUBTRACT_, GL_REPLACE_, GL_MODULATE_ };
        static const float env[4] = { 0.25f, 0.5f, 0.75f, 0.6f };
        gl1_begin(r, "combine-each");
        f->Enable(GL_TEXTURE_2D_);
        f->BindTexture(GL_TEXTURE_2D_, tex[1]);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_TEXTURE_ENV_MODE_, GL_COMBINE_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_SRC0_RGB_, GL_TEXTURE_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_OPERAND0_RGB_, GL_SRC_COLOR_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_SRC1_RGB_, GL_CONSTANT_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_OPERAND1_RGB_, GL_ONE_MINUS_SRC_COLOR_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_SRC2_RGB_, GL_PRIMARY_COLOR_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_OPERAND2_RGB_, GL_SRC_ALPHA_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_SRC0_ALPHA_, GL_TEXTURE_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_OPERAND0_ALPHA_, GL_SRC_ALPHA_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_SRC1_ALPHA_, GL_PREVIOUS_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_OPERAND1_ALPHA_, GL_ONE_MINUS_SRC_ALPHA_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_SRC2_ALPHA_, GL_CONSTANT_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_OPERAND2_ALPHA_, GL_SRC_ALPHA_);
        f->TexEnvfv(GL_TEXTURE_ENV_, GL_TEXTURE_ENV_COLOR_, env);
        f->Color4f(0.9f, 0.6f, 0.3f, 0.7f);
        for (i = 0; i < 8; i++) {
            float x = 2.0f + 15 * (i % 4), y = i < 4 ? 4.0f : 34.0f;
            f->TexEnvi(GL_TEXTURE_ENV_, GL_COMBINE_RGB_, (i32)rgb_fn[i]);
            f->TexEnvi(GL_TEXTURE_ENV_, GL_COMBINE_ALPHA_, (i32)alpha_fn[i]);
            f->TexEnvf(GL_TEXTURE_ENV_, GL_RGB_SCALE_, i % 2 ? 2.0f : 1.0f);
            gl1_quad(f, x, y, x + 13, y + 26);
        }
        f->TexEnvf(GL_TEXTURE_ENV_, GL_RGB_SCALE_, 1.0f);
        gl1_end(r);
    }

    /* Two texture units: the colours modulated on unit 0, luminance added on unit 1, its coordinates reversed. */
    {
        static const float reversed[8] = { 1, 1, 0, 1, 1, 0, 0, 0 };
        gl1_begin(r, "two-units");
        f->ActiveTexture(GL_TEXTURE1_);
        f->Enable(GL_TEXTURE_2D_);
        f->BindTexture(GL_TEXTURE_2D_, tex[2]);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_TEXTURE_ENV_MODE_, GL_ADD_);
        f->ClientActiveTexture(GL_TEXTURE1_);
        f->EnableClientState(GL_TEXTURE_COORD_ARRAY_);
        f->TexCoordPointer(2, GL_FLOAT_, 0, reversed);
        f->ClientActiveTexture(GL_TEXTURE0_);
        f->ActiveTexture(GL_TEXTURE0_);
        f->Enable(GL_TEXTURE_2D_);
        f->BindTexture(GL_TEXTURE_2D_, tex[0]);
        f->Color4f(0.5f, 0.5f, 0.5f, 1);
        gl1_quad(f, 8, 8, 56, 56);
        f->ActiveTexture(GL_TEXTURE1_);
        f->Disable(GL_TEXTURE_2D_);
        f->TexEnvi(GL_TEXTURE_ENV_, GL_TEXTURE_ENV_MODE_, GL_MODULATE_);
        f->ClientActiveTexture(GL_TEXTURE1_);
        f->DisableClientState(GL_TEXTURE_COORD_ARRAY_);
        f->ClientActiveTexture(GL_TEXTURE0_);
        f->ActiveTexture(GL_TEXTURE0_);
        gl1_end(r);
    }

    /* A cube map, its six faces of six colours, looked up along each axis. */
    {
        static const u8 faces[6][4] = { { 255, 0, 0, 255 }, { 0, 255, 0, 255 }, { 0, 0, 255, 255 }, { 255, 255, 0, 255 }, { 255, 255, 255, 255 }, { 0, 0, 0, 255 } };
        static const float dirs[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
        gl1_begin(r, "cube-map");
        f->GenTextures(1, &cube);
        f->BindTexture(GL_TEXTURE_CUBE_MAP_, cube);
        for (i = 0; i < 6; i++) f->TexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X_ + (u32)i, 0, GL_RGBA_, 1, 1, 0, GL_RGBA_, GL_UNSIGNED_BYTE_, faces[i]);
        f->TexParameteri(GL_TEXTURE_CUBE_MAP_, GL_TEXTURE_MIN_FILTER_, GL_NEAREST_);
        f->TexParameteri(GL_TEXTURE_CUBE_MAP_, GL_TEXTURE_MAG_FILTER_, GL_NEAREST_);
        f->Enable(GL_TEXTURE_CUBE_MAP_);
        for (i = 0; i < 6; i++) {
            float quad[8], dir[12];
            int k;
            quad[0] = 2.0f + 10 * i, quad[1] = 8, quad[2] = 10.0f + 10 * i, quad[3] = 8;
            quad[4] = 2.0f + 10 * i, quad[5] = 56, quad[6] = 10.0f + 10 * i, quad[7] = 56;
            for (k = 0; k < 4; k++) memcpy(dir + 3 * k, dirs[i], sizeof(dirs[i]));
            f->EnableClientState(GL_VERTEX_ARRAY_);
            f->EnableClientState(GL_TEXTURE_COORD_ARRAY_);
            f->VertexPointer(2, GL_FLOAT_, 0, quad);
            f->TexCoordPointer(3, GL_FLOAT_, 0, dir);
            f->DrawArrays(GL_TRIANGLE_STRIP_, 0, 4);
        }
        f->Disable(GL_TEXTURE_CUBE_MAP_);
        gl1_end(r);
    }

    /* Fog, exponential and squared, over squares at depths 1 to 4 in front of the eye. */
    for (m = 0; m < 2; m++) {
        static const float fog_color[4] = { 1, 1, 1, 1 };
        static const float far_ortho[16] = { 2.0f / GL1_SIZE, 0, 0, 0, 0, 2.0f / GL1_SIZE, 0, 0, 0, 0, -0.2f, 0, -1, -1, 0, 1 };
        gl1_begin(r, m ? "fog-exp2" : "fog-exp");
        f->MatrixMode(GL_PROJECTION_);
        f->LoadMatrixf(far_ortho);
        f->MatrixMode(GL_MODELVIEW_);
        f->Enable(GL_FOG_);
        f->Fogf(GL_FOG_MODE_, (float)(m ? GL_EXP2_ : GL_EXP_));
        f->Fogf(GL_FOG_DENSITY_, 0.5f);
        f->Fogfv(GL_FOG_COLOR_, fog_color);
        f->Color4f(0, 0, 0, 1);
        f->DisableClientState(GL_TEXTURE_COORD_ARRAY_);
        for (i = 0; i < 4; i++) {
            float z = -1.0f - (float)i, square[12];
            square[0] = 4.0f + 15 * i, square[1] = 8, square[2] = z, square[3] = 16.0f + 15 * i, square[4] = 8, square[5] = z;
            square[6] = 4.0f + 15 * i, square[7] = 56, square[8] = z, square[9] = 16.0f + 15 * i, square[10] = 56, square[11] = z;
            f->EnableClientState(GL_VERTEX_ARRAY_);
            f->VertexPointer(3, GL_FLOAT_, 0, square);
            f->DrawArrays(GL_TRIANGLE_STRIP_, 0, 4);
        }
        /* exp(-0.5) of black and the rest of white; exp(-0.25) for the squared. */
        gl1_expect(r, 10, 32, m ? 0x383838FFu : 0x646464FFu);
        gl1_end(r);
    }

    /* A clip plane: x >= 32 kept. */
    {
        static const float plane[4] = { 1, 0, 0, -32 };
        gl1_begin(r, "clip-plane");
        f->ClipPlanef(GL_CLIP_PLANE0_, plane);
        f->Enable(GL_CLIP_PLANE0_);
        f->Color4f(0, 1, 0, 1);
        f->DisableClientState(GL_TEXTURE_COORD_ARRAY_);
        gl1_quad(f, 8, 8, 56, 56);
        gl1_expect(r, 16, 32, BACKGROUND);
        gl1_expect(r, 48, 32, GREEN);
        gl1_end(r);
    }

    /* Lights: a point light fading with distance and a spot light with a specular highlight, the material's colours the
       vertices' (GL_COLOR_MATERIAL), the normals from an array through a modelview scaled in z: normalised in the bottom
       half, rescaled in the top. */
    {
        static const float point_at[4] = { 32, 32, 20, 1 }, spot_at[4] = { 16, 48, 30, 1 }, down[3] = { 0, 0, -1 };
        static const float warm[4] = { 1, 0.5f, 0.5f, 1 }, cool[4] = { 0.5f, 0.5f, 1, 1 }, white[4] = { 1, 1, 1, 1 }, none[4] = { 0, 0, 0, 1 };
        static const float normals[12] = { 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1 };
        static const u8 colors[16] = { 255, 255, 255, 255, 255, 128, 0, 255, 0, 128, 255, 255, 128, 255, 128, 255 };
        gl1_begin(r, "lights");
        f->Enable(GL_LIGHTING_);
        f->Enable(GL_LIGHT0_);
        f->Enable(GL_LIGHT0_ + 1);
        f->Lightfv(GL_LIGHT0_, GL_POSITION_, point_at);
        f->Lightfv(GL_LIGHT0_, GL_DIFFUSE_, warm);
        f->Lightfv(GL_LIGHT0_, GL_SPECULAR_, none);
        f->Lightf(GL_LIGHT0_, GL_CONSTANT_ATTENUATION_, 1);
        f->Lightf(GL_LIGHT0_, GL_LINEAR_ATTENUATION_, 0.02f);
        f->Lightfv(GL_LIGHT0_ + 1, GL_POSITION_, spot_at);
        f->Lightfv(GL_LIGHT0_ + 1, GL_SPOT_DIRECTION_, down);
        f->Lightf(GL_LIGHT0_ + 1, GL_SPOT_CUTOFF_, 45);
        f->Lightf(GL_LIGHT0_ + 1, GL_SPOT_EXPONENT_, 4);
        f->Lightfv(GL_LIGHT0_ + 1, GL_DIFFUSE_, cool);
        f->Lightfv(GL_LIGHT0_ + 1, GL_SPECULAR_, white);
        f->Materialfv(GL_FRONT_AND_BACK_, GL_SPECULAR_, white);
        f->Materialf(GL_FRONT_AND_BACK_, GL_SHININESS_, 20);
        f->Enable(GL_COLOR_MATERIAL_);
        f->EnableClientState(GL_NORMAL_ARRAY_);
        f->NormalPointer(GL_FLOAT_, 0, normals);
        f->EnableClientState(GL_COLOR_ARRAY_);
        f->ColorPointer(4, GL_UNSIGNED_BYTE_, 0, colors);
        f->DisableClientState(GL_TEXTURE_COORD_ARRAY_);
        f->PushMatrix();
        f->Scalef(1, 1, 2);
        f->Enable(GL_NORMALIZE_);
        gl1_quad(f, 4, 4, 60, 30);
        f->Disable(GL_NORMALIZE_);
        f->Enable(GL_RESCALE_NORMAL_);
        gl1_quad(f, 4, 34, 60, 60);
        f->PopMatrix();
        f->Disable(GL_LIGHT0_ + 1);
        f->Disable(GL_LIGHT0_);
        f->Materialfv(GL_FRONT_AND_BACK_, GL_SPECULAR_, none);
        f->Materialf(GL_FRONT_AND_BACK_, GL_SHININESS_, 0);
        f->Lightf(GL_LIGHT0_, GL_LINEAR_ATTENUATION_, 0);
        gl1_end(r);
    }

    /* Points one pixel wide, and as point sprites of the tile's texture. */
    {
        static const float points[8] = { 10.5f, 10.5f, 20.5f, 10.5f, 30.5f, 10.5f, 40.5f, 10.5f };
        static const float sprites[8] = { 10.5f, 40.5f, 20.5f, 40.5f, 30.5f, 40.5f, 40.5f, 40.5f };
        gl1_begin(r, "points");
        f->PointSize(1);
        f->Color4f(1, 1, 0, 1);
        f->EnableClientState(GL_VERTEX_ARRAY_);
        f->VertexPointer(2, GL_FLOAT_, 0, points);
        f->DrawArrays(GL_POINTS_, 0, 4);
        gl1_expect(r, 20, 10, YELLOW);
        f->Enable(GL_TEXTURE_2D_);
        f->BindTexture(GL_TEXTURE_2D_, tex[1]);
        f->Enable(GL_POINT_SPRITE_OES_);
        f->TexEnvi(GL_POINT_SPRITE_OES_, GL_COORD_REPLACE_OES_, 1);
        f->Color4f(1, 1, 1, 1);
        f->VertexPointer(2, GL_FLOAT_, 0, sprites);
        f->DrawArrays(GL_POINTS_, 0, 4);
        f->TexEnvi(GL_POINT_SPRITE_OES_, GL_COORD_REPLACE_OES_, 0);
        gl1_end(r);
    }

    /* The flat shade model: the vertex colours alike, so smooth and flat give one picture. */
    {
        static const u8 colors[16] = { 0, 128, 255, 255, 0, 128, 255, 255, 0, 128, 255, 255, 0, 128, 255, 255 };
        gl1_begin(r, "flat");
        f->ShadeModel(GL_FLAT_);
        f->EnableClientState(GL_COLOR_ARRAY_);
        f->ColorPointer(4, GL_UNSIGNED_BYTE_, 0, colors);
        f->DisableClientState(GL_TEXTURE_COORD_ARRAY_);
        gl1_quad(f, 8, 8, 56, 56);
        gl1_expect(r, 32, 32, 0x0080FFFFu);
        gl1_end(r);
    }

    /* Fixed-point texture coordinates, short positions, a fan of byte indices. */
    {
        static const i16 corners[8] = { 8, 8, 40, 8, 40, 40, 8, 40 };
        static const i32 fixed_uv[8] = { 0, 0, 65536, 0, 65536, 65536, 0, 65536 };
        static const u8 fan[4] = { 0, 1, 2, 3 };
        gl1_begin(r, "fixed-short-fan");
        f->Enable(GL_TEXTURE_2D_);
        f->BindTexture(GL_TEXTURE_2D_, tex[1]);
        f->EnableClientState(GL_VERTEX_ARRAY_);
        f->EnableClientState(GL_TEXTURE_COORD_ARRAY_);
        f->VertexPointer(2, GL_SHORT_, 0, corners);
        f->TexCoordPointer(2, GL_FIXED_, 0, fixed_uv);
        f->DrawElements(GL_TRIANGLE_FAN_, 4, GL_UNSIGNED_BYTE_, fan);
        gl1_expect(r, 16, 16, 0xC86432FFu);
        gl1_expect(r, 32, 16, 0x32C86480u);
        gl1_end(r);
    }

    /* Lines: separate, a strip and a loop, coloured by their vertices. */
    {
        static const float lines[8] = { 4.5f, 4.5f, 59.5f, 4.5f, 4.5f, 8.5f, 59.5f, 30.5f };
        static const float strip[8] = { 4.5f, 40.5f, 20.5f, 56.5f, 36.5f, 40.5f, 52.5f, 56.5f };
        static const float loop[8] = { 30.5f, 16.5f, 50.5f, 16.5f, 50.5f, 30.5f, 30.5f, 30.5f };
        static const u8 colors[16] = { 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255 };
        gl1_begin(r, "lines");
        f->EnableClientState(GL_VERTEX_ARRAY_);
        f->EnableClientState(GL_COLOR_ARRAY_);
        f->ColorPointer(4, GL_UNSIGNED_BYTE_, 0, colors);
        f->VertexPointer(2, GL_FLOAT_, 0, lines);
        f->DrawArrays(GL_LINES_, 0, 4);
        f->VertexPointer(2, GL_FLOAT_, 0, strip);
        f->DrawArrays(GL_LINE_STRIP_, 0, 4);
        f->VertexPointer(2, GL_FLOAT_, 0, loop);
        f->DrawArrays(GL_LINE_LOOP_, 0, 4);
        gl1_end(r);
    }

    /* Mipmaps made by GL_GENERATE_MIPMAP, a 4x4 texture drawn at 8x8, 2x2 and 1x1. */
    {
        u8 big[64];
        for (i = 0; i < 16; i++) {
            big[i * 4] = (u8)(i * 16), big[i * 4 + 1] = (u8)(255 - i * 16), big[i * 4 + 2] = (u8)(i % 4 * 64), big[i * 4 + 3] = 255;
        }
        gl1_begin(r, "mipmaps");
        f->GenTextures(1, &mip);
        f->BindTexture(GL_TEXTURE_2D_, mip);
        f->TexParameteri(GL_TEXTURE_2D_, GL_GENERATE_MIPMAP_, 1);
        f->TexParameteri(GL_TEXTURE_2D_, GL_TEXTURE_MIN_FILTER_, GL_LINEAR_MIPMAP_NEAREST_);
        f->TexParameteri(GL_TEXTURE_2D_, GL_TEXTURE_MAG_FILTER_, GL_NEAREST_);
        f->TexImage2D(GL_TEXTURE_2D_, 0, GL_RGBA_, 4, 4, 0, GL_RGBA_, GL_UNSIGNED_BYTE_, big);
        f->Enable(GL_TEXTURE_2D_);
        gl1_quad(f, 8, 8, 16, 16);
        gl1_quad(f, 24, 8, 26, 10);
        gl1_quad(f, 32, 8, 33, 9);
        gl1_end(r);
    }

    /* The texture matrix: coordinates moved half the texture right, clamped. */
    {
        gl1_begin(r, "texture-matrix");
        f->MatrixMode(GL_TEXTURE_);
        f->LoadIdentity();
        f->Translatef(0.5f, 0, 0);
        f->MatrixMode(GL_MODELVIEW_);
        f->Enable(GL_TEXTURE_2D_);
        f->BindTexture(GL_TEXTURE_2D_, tex[1]);
        gl1_quad(f, 8, 8, 40, 40);
        f->MatrixMode(GL_TEXTURE_);
        f->LoadIdentity();
        f->MatrixMode(GL_MODELVIEW_);
        gl1_expect(r, 16, 16, 0x32C86480u);
        gl1_end(r);
    }

    f->DeleteTextures(5, tex);
    f->DeleteTextures(1, &cube);
    f->DeleteTextures(1, &mip);
}

/*
 * A name as Google Maps' legacy renderer draws one into a bitmap (lib6.gmm6.vector.bu): w x h, clear, a halo of white over
 * rows and columns 2 to the size less 3, and bars of the text's colour over rows 5 to h - 6 (columns 6 to 9 of every 8);
 * premultiplied R, G, B, A, as Megler's Bitmap gives them.
 */
static void gl1_label_pixels(u8 *rgba, int w, int h, u8 text)
{
    int x, y;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            u8 *p = rgba + ((size_t)y * (size_t)w + (size_t)x) * 4;
            bool halo = x >= 2 && x < w - 2 && y >= 2 && y < h - 2;
            bool letter = halo && y >= 5 && y < h - 5 && x >= 6 && x < w - 6 && (x - 6) % 8 < 4;
            p[0] = p[1] = p[2] = letter ? text : halo ? 255 : 0;
            p[3] = halo ? 255 : 0;
        }
}

/*
 * The texture of a name, as the legacy renderer makes it (lib6.gmm6.vector.gl.ai.g): its own, GL_LINEAR both ways, clamped,
 * GL_GENERATE_MIPMAP off, and the bitmap uploaded by GLUtils.texImage2D -- an ARGB_4444 one (a name of black or white) as
 * GL_RGBA of GL_UNSIGNED_SHORT_4_4_4_4, an ARGB_8888 one as GL_RGBA of bytes (core/framework/.../GLUtils.java).
 */
static u32 gl1_label_texture(const gl1 *f, int w, int h, const u8 *rgba, bool shorts)
{
    enum { GL_UNSIGNED_SHORT_4_4_4_4_ = 0x8033 };
    u16 packed[64 * 16];
    u32 t = 0;
    int i;
    f->GenTextures(1, &t);
    f->BindTexture(GL_TEXTURE_2D_, t);
    f->TexParameterf(GL_TEXTURE_2D_, GL_TEXTURE_WRAP_S_, (float)GL_CLAMP_TO_EDGE_);
    f->TexParameterf(GL_TEXTURE_2D_, GL_TEXTURE_WRAP_T_, (float)GL_CLAMP_TO_EDGE_);
    f->TexParameterf(GL_TEXTURE_2D_, GL_TEXTURE_MIN_FILTER_, (float)GL_LINEAR_);
    f->TexParameterf(GL_TEXTURE_2D_, GL_TEXTURE_MAG_FILTER_, (float)GL_LINEAR_);
    f->TexParameterf(GL_TEXTURE_2D_, GL_GENERATE_MIPMAP_, 0.0f);
    f->PixelStorei(GL_UNPACK_ALIGNMENT_, 1);
    if (shorts) {
        for (i = 0; i < w * h && i < 64 * 16; i++)
            packed[i] = (u16)((rgba[i * 4] >> 4) << 12 | (rgba[i * 4 + 1] >> 4) << 8 | (rgba[i * 4 + 2] >> 4) << 4 | rgba[i * 4 + 3] >> 4);
        f->TexImage2D(GL_TEXTURE_2D_, 0, GL_RGBA_, w, h, 0, GL_RGBA_, GL_UNSIGNED_SHORT_4_4_4_4_, packed);
    } else {
        f->TexImage2D(GL_TEXTURE_2D_, 0, GL_RGBA_, w, h, 0, GL_RGBA_, GL_UNSIGNED_BYTE_, rgba);
    }
    return t;
}

/* What blending premultiplied `src` (0xRRGGBBAA) faded by `fade` over `dst` (GL_ONE, GL_ONE_MINUS_SRC_ALPHA) gives. */
static u32 gl1_over(u32 src, u32 dst, float fade)
{
    float sa = (float)(src & 255) / 255.0f * fade;
    u32 out = 0;
    int i;
    for (i = 24; i >= 0; i -= 8) {
        float s = (float)(src >> i & 255) * fade, d = (float)(dst >> i & 255);
        float v = s + d * (1.0f - sa);
        out |= (u32)(v > 255.0f ? 255 : (int)(v + 0.5f)) << i;
    }
    return out;
}

/*
 * Google Maps' legacy renderer's map text, as it draws it (Transit's map; lib6.gmm6.vector.bu, gl.ai, gl.drawable.s, d.e):
 * names in textures of their own (gl1_label_texture), a dark grey one of bytes, a black one of 4444 shorts, and the grey one
 * faded to half (glColor4x), each a fan from one buffer object of three floats of position and two of texture coordinates
 * (glVertexPointer and glTexCoordPointer 20 bytes apart), GL_MODULATE by the colour (glTexEnvx), blended premultiplied
 * (GL_ONE, GL_ONE_MINUS_SRC_ALPHA), texel for pixel. And its roads' textures (gl.aj): GL_ALPHA mipmaps of ALPHA_8 bitmaps,
 * each level uploaded by itself, GL_LINEAR_MIPMAP_LINEAR, repeated along, replacing the alpha of the vertex colours.
 */
static void gl1_map_text(gl1_run *r)
{
    enum { W = 64, H = 16 };
    const gl1 *f = r->f;
    static u8 grey[W * H * 4], black[W * H * 4];
    u32 label[2], road = 0, buffer = 0, bg;
    float vertices[3][4][5];
    int i, k;
    gl1_label_pixels(grey, W, H, 64);
    gl1_label_pixels(black, W, H, 0);
    for (i = 0; i < 3; i++) {
        static const float corners[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
        float y0 = 4.0f + 20.0f * (float)i;
        for (k = 0; k < 4; k++) {
            vertices[i][k][0] = corners[k][0] * W;
            vertices[i][k][1] = y0 + corners[k][1] * H;
            vertices[i][k][2] = 0;
            vertices[i][k][3] = corners[k][0];
            vertices[i][k][4] = corners[k][1];
        }
    }
    gl1_begin(r, "map-labels");
    bg = gl1_pixel(r, 32, 2);
    label[0] = gl1_label_texture(f, W, H, grey, false);
    label[1] = gl1_label_texture(f, W, H, black, true);
    f->GenBuffers(1, &buffer);
    f->BindBuffer(GL_ARRAY_BUFFER_, buffer);
    f->BufferData(GL_ARRAY_BUFFER_, (intptr_t)sizeof(vertices), vertices, GL_STATIC_DRAW_);
    f->Enable(GL_TEXTURE_2D_);
    f->EnableClientState(GL_VERTEX_ARRAY_);
    f->EnableClientState(GL_TEXTURE_COORD_ARRAY_);
    f->VertexPointer(3, GL_FLOAT_, 20, (const void *)0);
    f->TexCoordPointer(2, GL_FLOAT_, 20, (const void *)12);
    f->Enable(GL_BLEND_);
    f->BlendFunc(1, GL_ONE_MINUS_SRC_ALPHA_);
    f->TexEnvx(GL_TEXTURE_ENV_, GL_TEXTURE_ENV_MODE_, GL_MODULATE_);
    for (i = 0; i < 3; i++) {
        i32 fade = i == 2 ? 32768 : 65536;
        f->Color4x(fade, fade, fade, fade);
        f->BindTexture(GL_TEXTURE_2D_, label[i == 1]);
        f->DrawArrays(GL_TRIANGLE_FAN_, i * 4, 4);
    }
    /* Each name: a letter, the halo between two letters, the clear edge, from the middle row. */
    gl1_expect(r, 7, 4 + 8, 0x404040FFu);
    gl1_expect(r, 11, 4 + 8, 0xFFFFFFFFu);
    gl1_expect(r, 1, 4 + 8, bg);
    gl1_expect(r, 32, 4 + 1, bg);
    gl1_expect(r, 7, 24 + 8, 0x000000FFu);
    gl1_expect(r, 11, 24 + 8, 0xFFFFFFFFu);
    gl1_expect(r, 1, 24 + 8, bg);
    gl1_expect(r, 7, 44 + 8, gl1_over(0x404040FFu, bg, 0.5f));
    gl1_expect(r, 11, 44 + 8, gl1_over(0xFFFFFFFFu, bg, 0.5f));
    gl1_expect(r, 1, 44 + 8, bg);
    f->BindBuffer(GL_ARRAY_BUFFER_, 0);
    gl1_end(r);

    /*
     * The same with names the shell's drawing drew as Megler draws Google Maps' labels (Paint.getTextPath's outlines stroked in
     * the halo's white, then filled): letters, not the boxes package 684 gave them -- inside the box of a name's ink, a good part
     * is the halo's white alone -- and on the screen texel for pixel, the grey ones of bytes, the black one of 4444 shorts.
     */
    if (r->label) {
        static const char *const words[3] = { "Lisboa", "Atlantic", "Madrid" };
        static const u32 inks[3] = { 0xFF5B5B5Bu, 0xFF000000u, 0xFF5B5B5Bu };
        static u8 names[3][W * H * 4];
        bool drawn = true;
        for (i = 0; i < 3 && drawn; i++) drawn = r->label(r->label_user, words[i], inks[i], 0xFFFFFFFFu, W, H, names[i]);
        snprintf(r->scene, sizeof(r->scene), "map-names");
        gl1_check(r, drawn, "the shell's drawing did not draw the names");
        for (i = 0; i < 3 && drawn; i++) {
            int x, y, l = W, t = H, rr = -1, b = -1, ink = 0, white = 0;
            char what[200];
            for (y = 0; y < H; y++)
                for (x = 0; x < W; x++) {
                    const u8 *p = names[i] + (y * W + x) * 4;
                    if (p[3] < 200 || p[0] > 140) continue;
                    ink++;
                    l = x < l ? x : l;
                    rr = x > rr ? x : rr;
                    t = y < t ? y : t;
                    b = y > b ? y : b;
                }
            for (y = t; y <= b; y++)
                for (x = l; x <= rr; x++) white += names[i][(y * W + x) * 4] > 230 && names[i][(y * W + x) * 4 + 3] > 230;
            snprintf(what, sizeof(what), "the name \"%s\" is not letters: %d texels of ink in %d..%d by %d..%d, %d of the halo's white alone among them",
                     words[i], ink, l, rr, t, b, white);
            gl1_check(r, ink >= 20 && rr > l + 12 && white * 4 >= (rr - l + 1) * (b - t + 1), what);
        }
        if (drawn) {
            u8 shown[W * H * 4];
            u32 named[3];
            int bad = 0, worst = -1;
            char what[200];
            gl1_begin(r, "map-names");
            bg = gl1_pixel(r, 32, 2);
            for (i = 0; i < 3; i++) named[i] = gl1_label_texture(f, W, H, names[i], i == 1);
            f->BindBuffer(GL_ARRAY_BUFFER_, buffer);
            f->Enable(GL_TEXTURE_2D_);
            f->EnableClientState(GL_VERTEX_ARRAY_);
            f->EnableClientState(GL_TEXTURE_COORD_ARRAY_);
            f->VertexPointer(3, GL_FLOAT_, 20, (const void *)0);
            f->TexCoordPointer(2, GL_FLOAT_, 20, (const void *)12);
            f->Enable(GL_BLEND_);
            f->BlendFunc(1, GL_ONE_MINUS_SRC_ALPHA_);
            f->TexEnvx(GL_TEXTURE_ENV_, GL_TEXTURE_ENV_MODE_, GL_MODULATE_);
            for (i = 0; i < 3; i++) {
                i32 fade = i == 2 ? 32768 : 65536;
                f->Color4x(fade, fade, fade, fade);
                f->BindTexture(GL_TEXTURE_2D_, named[i]);
                f->DrawArrays(GL_TRIANGLE_FAN_, i * 4, 4);
            }
            f->BindBuffer(GL_ARRAY_BUFFER_, 0);
            /* Every pixel of the names is its texel over the ground (the 4444 one's to four bits), the third faded to half. */
            f->PixelStorei(GL_PACK_ALIGNMENT_, 1);
            for (i = 0; i < 3; i++) {
                int x, y, c;
                f->ReadPixels(0, 4 + 20 * i, W, H, GL_RGBA_, GL_UNSIGNED_BYTE_, shown);
                for (y = 0; y < H; y++)
                    for (x = 0; x < W; x++) {
                        const u8 *p = names[i] + (y * W + x) * 4, *q = shown + (y * W + x) * 4;
                        u32 texel = 0, got = (u32)q[0] << 24 | (u32)q[1] << 16 | (u32)q[2] << 8 | q[3];
                        for (c = 0; c < 4; c++) texel = texel << 8 | (u32)(i == 1 ? (p[c] >> 4) * 17 : p[c]);
                        if (!gl1_near(got, gl1_over(texel, bg, i == 2 ? 0.5f : 1.0f), 3)) {
                            bad++;
                            if (worst < 0) worst = (i * H + y) * W + x;
                        }
                    }
            }
            snprintf(what, sizeof(what), "%d pixels of the names are not their texels over the ground (the first: name %d, %d,%d)", bad,
                     worst < 0 ? 0 : worst / (W * H), worst < 0 ? 0 : worst % W, worst < 0 ? 0 : worst / W % H);
            gl1_check(r, bad == 0, what);
            gl1_end(r);
            f->DeleteTextures(3, named);
        }
    }

    /* The roads: a GL_ALPHA texture of 16x16 whose four levels are uploaded one by one, a band across it that narrows level by
       level (as the drawable roads of maps_dav_road_*), drawn at 16, 8 and 4 pixels across. */
    {
        static u8 levels[16 * 16];
        static const u8 colors[16] = { 255, 128, 0, 255, 255, 128, 0, 255, 255, 128, 0, 255, 255, 128, 0, 255 };
        int level, size;
        gl1_begin(r, "map-roads");
        f->GenTextures(1, &road);
        f->BindTexture(GL_TEXTURE_2D_, road);
        f->TexParameterf(GL_TEXTURE_2D_, GL_TEXTURE_WRAP_S_, 10497.0f);
        f->TexParameterf(GL_TEXTURE_2D_, GL_TEXTURE_WRAP_T_, (float)GL_CLAMP_TO_EDGE_);
        f->TexParameterf(GL_TEXTURE_2D_, GL_TEXTURE_MIN_FILTER_, 9987.0f);
        f->TexParameterf(GL_TEXTURE_2D_, GL_TEXTURE_MAG_FILTER_, (float)GL_LINEAR_);
        f->PixelStorei(GL_UNPACK_ALIGNMENT_, 1);
        for (level = 0, size = 16; size > 0; level++, size >>= 1) {
            int x, y;
            for (y = 0; y < size; y++)
                for (x = 0; x < size; x++) levels[y * size + x] = (u8)(y >= size / 4 && y < size - size / 4 ? 255 : 0);
            f->TexParameterf(GL_TEXTURE_2D_, GL_GENERATE_MIPMAP_, 0.0f);
            f->TexImage2D(GL_TEXTURE_2D_, level, GL_ALPHA_, size, size, 0, GL_ALPHA_, GL_UNSIGNED_BYTE_, levels);
        }
        f->Enable(GL_TEXTURE_2D_);
        f->Enable(GL_BLEND_);
        f->BlendFunc(GL_SRC_ALPHA_, GL_ONE_MINUS_SRC_ALPHA_);
        f->TexEnvx(GL_TEXTURE_ENV_, GL_TEXTURE_ENV_MODE_, GL_REPLACE_);
        f->EnableClientState(GL_COLOR_ARRAY_);
        f->ColorPointer(4, GL_UNSIGNED_BYTE_, 0, colors);
        gl1_quad(f, 8, 8, 24, 24);
        gl1_quad(f, 32, 8, 40, 16);
        gl1_quad(f, 48, 8, 52, 12);
        gl1_expect(r, 16, 16, 0xFF8000FFu);
        gl1_expect(r, 16, 9, bg);
        gl1_end(r);
    }
    f->DeleteBuffers(1, &buffer);
    f->DeleteTextures(2, label);
    f->DeleteTextures(1, &road);
}
/* scenes: end */

/* --------------------------------------------------------- through the core */

static void *host_gl(const char *name) { return mg_egl_host(name); }

/*
 * A pbuffer's texture shared, what the WebView's draw functor and a TextureView hand the shell their pictures by
 * (EGL_ANGLE_surface_d3d_texture_2d_share_handle, mg_java_gl_share_frame): at this PC's own level and at 9_3, where ANGLE
 * as gecko-w10m builds it shares none and Megler's shares a B8G8R8A8 one (angle/0005-share-handles-feature-level-9.patch,
 * Direct3D sharing no other format there). EGL names the extension; the first configuration of 8888 (EGL puts B8G8R8A8
 * first) gives its pbuffer a shared handle and a keyed mutex; at 9_3 a pbuffer of 565 is still made, with no handle; and
 * what is drawn into the shared one arrives: opened by its handle on the same display as a pbuffer of its own
 * (EGL_ANGLE_d3d_share_handle_client_buffer), under the keyed mutex the drawing side let go of, and read back. With a
 * context of version 2 of that configuration (the scenes' version-1 one has their pbuffer's depth, and EGL makes a context
 * current only on a surface of its depth), and the scenes' context current on their pbuffer again after.
 */
static void gl1_shared(gl1_run *r, void *d, void *ctx, void *own_pb, bool level_9_3)
{
    enum { EGL_NONE_ = 0x3038, EGL_SURFACE_TYPE_ = 0x3033, EGL_PBUFFER_BIT_ = 1, EGL_RED_SIZE_ = 0x3024, EGL_GREEN_SIZE_ = 0x3023,
           EGL_BLUE_SIZE_ = 0x3022, EGL_ALPHA_SIZE_ = 0x3021, EGL_WIDTH_ = 0x3057, EGL_HEIGHT_ = 0x3056, EGL_EXTENSIONS_ = 0x3055,
           EGL_D3D_TEXTURE_2D_SHARE_HANDLE_ANGLE_ = 0x3200, EGL_DXGI_KEYED_MUTEX_ANGLE_ = 0x33A2, S = 32 };
    typedef unsigned (*fn_choose)(void *, const int *, void **, int, int *);
    typedef void *(*fn_pbuffer)(void *, void *, const int *);
    typedef void *(*fn_client)(void *, unsigned, void *, void *, const int *);
    typedef unsigned (*fn_destroy)(void *, void *);
    typedef unsigned (*fn_make_current)(void *, void *, void *, void *);
    typedef unsigned (*fn_pointer)(void *, void *, int, void **);
    typedef const char *(*fn_query_string)(void *, int);
    typedef void (*fn_finish)(void);
    typedef void *(*fn_create)(void *, void *, void *, const int *);
    static const int rgba8[] = { EGL_SURFACE_TYPE_, EGL_PBUFFER_BIT_, EGL_RED_SIZE_, 8, EGL_GREEN_SIZE_, 8, EGL_BLUE_SIZE_, 8, EGL_ALPHA_SIZE_, 8, EGL_NONE_ };
    static const int rgb565[] = { EGL_SURFACE_TYPE_, EGL_PBUFFER_BIT_, EGL_RED_SIZE_, 5, EGL_GREEN_SIZE_, 6, EGL_BLUE_SIZE_, 5, EGL_ALPHA_SIZE_, 0, EGL_NONE_ };
    static const int size[] = { EGL_WIDTH_, S, EGL_HEIGHT_, S, EGL_NONE_ };
    static const int es2[] = { 0x3098 /* EGL_CONTEXT_CLIENT_VERSION */, 2, EGL_NONE_ };
    fn_choose choose = (fn_choose)mg_egl_host("eglChooseConfig");
    fn_pbuffer pbuffer = (fn_pbuffer)mg_egl_host("eglCreatePbufferSurface");
    fn_client client = (fn_client)mg_egl_host("eglCreatePbufferFromClientBuffer");
    fn_destroy destroy = (fn_destroy)mg_egl_host("eglDestroySurface");
    fn_make_current make_current = (fn_make_current)mg_egl_host("eglMakeCurrent");
    fn_pointer pointer = (fn_pointer)mg_egl_host("eglQuerySurfacePointerANGLE");
    fn_query_string query = (fn_query_string)mg_egl_host("eglQueryString");
    fn_finish finish = (fn_finish)mg_egl_host("glFinish");
    fn_create create = (fn_create)mg_egl_host("eglCreateContext");
    fn_destroy destroy_context = (fn_destroy)mg_egl_host("eglDestroyContext");
    const gl1 *f = r->f;
    const char *ext;
    void *config = NULL, *config565 = NULL, *pb = NULL, *pb565 = NULL, *opened = NULL, *handle = NULL, *mutex = NULL, *handle565 = NULL;
    void *opened_mutex = NULL, *ctx2 = NULL;
    u8 px[4] = { 0, 0, 0, 0 };
    int n = 0;
    snprintf(r->scene, sizeof(r->scene), "a shared pbuffer");
    if (!(choose && pbuffer && client && destroy && make_current && pointer && query && finish && create && destroy_context)) {
        gl1_check(r, false, "a function of EGL's is missing");
        return;
    }
    ext = query(d, EGL_EXTENSIONS_);
    gl1_check(r, ext && strstr(ext, "EGL_ANGLE_surface_d3d_texture_2d_share_handle") && strstr(ext, "EGL_ANGLE_d3d_share_handle_client_buffer"),
              "EGL does not name EGL_ANGLE_surface_d3d_texture_2d_share_handle and EGL_ANGLE_d3d_share_handle_client_buffer "
              "(an ANGLE without angle/0005-share-handles-feature-level-9.patch shares nothing at 9_3)");
    gl1_check(r, choose(d, rgba8, &config, 1, &n) && n == 1 && config, "no configuration of 8888 for a pbuffer");
    if (config) pb = pbuffer(d, config, size);
    gl1_check(r, pb != NULL, "no pbuffer of 8888");
    if (pb && (!pointer(d, pb, EGL_D3D_TEXTURE_2D_SHARE_HANDLE_ANGLE_, &handle) || !pointer(d, pb, EGL_DXGI_KEYED_MUTEX_ANGLE_, &mutex))) handle = mutex = NULL;
    gl1_check(r, handle && mutex, "the pbuffer of 8888 has no shared handle, or no keyed mutex");
    n = 0;
    if (level_9_3 && choose(d, rgb565, &config565, 1, &n) && n == 1 && config565) {
        pb565 = pbuffer(d, config565, size);
        if (pb565 && !pointer(d, pb565, EGL_D3D_TEXTURE_2D_SHARE_HANDLE_ANGLE_, &handle565)) handle565 = NULL;
        gl1_check(r, pb565 && !handle565, "a pbuffer of 565 is not made at 9_3, or has a shared handle (Direct3D shares B8G8R8A8 alone there)");
    } else if (level_9_3) {
        gl1_say(r, "  (no configuration of 565 for a pbuffer here: a pbuffer of a format Direct3D does not share at 9_3 is not tried)");
    }
    gl1_say(r, "  a pbuffer of 8888 at %s: a shared handle %s, a keyed mutex %s%s", r->level, handle ? "yes" : "no", mutex ? "yes" : "no",
            !level_9_3 ? "" : !config565 ? "" : pb565 && !handle565 ? "; one of 565 made, unshared" : "; one of 565 NOT made unshared");
    if (handle && mutex) {
        bool current;
        ctx2 = create(d, config, NULL, es2);
        current = ctx2 && make_current(d, pb, pb, ctx2) != 0;
        gl1_check(r, current, "no context of version 2 made current on the pbuffer of 8888");
        if (!current) handle = NULL;
    }
    if (handle && mutex) {
        /* Drawn, finished, and the mutex let go of, as the core hands a functor's picture to the shell. */
        f->ClearColor(0.25f, 0.5f, 0.75f, 1.0f);
        f->Clear(GL_COLOR_BUFFER_BIT_);
        finish();
        mg_egl_keyed_mutex(mutex, false);
        opened = client(d, EGL_D3D_TEXTURE_2D_SHARE_HANDLE_ANGLE_, handle, config, size);
        if (opened && !pointer(d, opened, EGL_DXGI_KEYED_MUTEX_ANGLE_, &opened_mutex)) opened_mutex = NULL;
        gl1_check(r, opened && opened_mutex, "the texture is not opened by its handle, with its keyed mutex");
        if (opened && opened_mutex) {
            const bool held = mg_egl_keyed_mutex(opened_mutex, true), current = held && make_current(d, opened, opened, ctx2) != 0;
            gl1_check(r, current, "the texture opened by its handle could not be drawn from (its keyed mutex not had, or made current)");
            if (held && !current) mg_egl_keyed_mutex(opened_mutex, false);
            if (!current) opened_mutex = NULL;
        }
        if (opened && opened_mutex) {
            f->PixelStorei(GL_PACK_ALIGNMENT_, 1);
            f->ReadPixels(S / 2, S / 2, 1, 1, GL_RGBA_, GL_UNSIGNED_BYTE_, px);
            mg_egl_keyed_mutex(opened_mutex, false);
            gl1_say(r, "  a pbuffer's shared texture at %s, opened by its handle: %02x%02x%02x%02x (drawn 4080bfff)", r->level, px[0], px[1], px[2], px[3]);
            gl1_check(r, abs(px[0] - 0x40) <= 1 && abs(px[1] - 0x80) <= 1 && abs(px[2] - 0xbf) <= 1 && px[3] == 0xff,
                      "what was drawn into the shared texture is not what is read through its handle");
        }
        mg_egl_keyed_mutex(mutex, true);
    }
    make_current(d, own_pb, own_pb, ctx);
    if (ctx2) destroy_context(d, ctx2);
    if (opened) destroy(d, opened);
    if (pb) destroy(d, pb);
    if (pb565) destroy(d, pb565);
}

/*
 * A pbuffer of a multisampled configuration, as Flutter's Impeller makes its 1x1 offscreen one -- of the configuration of
 * four samples and a stencil it found for its window -- and its context of that configuration current on it: made at either
 * level. At 9_3 ANGLE offers such configurations for pbuffers and refuses their surfaces (EGL_BAD_ALLOC after a C++ exception
 * in d3d11), and Impeller ended on a null pointer (Privat24, LocalSend, Squawker, QuaX on Lumias); the core makes it of the
 * configuration of one sample alike in all else (mg_egl.c, pbuffer_single_sampled), and says so once. A clear there and its
 * pixel read back; the scenes' context current on their pbuffer again after.
 */
static void gl1_multisampled_pbuffer(gl1_run *r, void *d, void *ctx, void *own_pb, bool level_9_3)
{
    enum { EGL_NONE_ = 0x3038, EGL_SURFACE_TYPE_ = 0x3033, EGL_PBUFFER_BIT_ = 1, EGL_WINDOW_BIT_ = 4, EGL_RED_SIZE_ = 0x3024,
           EGL_GREEN_SIZE_ = 0x3023, EGL_BLUE_SIZE_ = 0x3022, EGL_ALPHA_SIZE_ = 0x3021, EGL_STENCIL_SIZE_ = 0x3026,
           EGL_SAMPLE_BUFFERS_ = 0x3032, EGL_SAMPLES_ = 0x3031, EGL_RENDERABLE_TYPE_ = 0x3040, EGL_OPENGL_ES2_BIT_ = 4,
           EGL_WIDTH_ = 0x3057, EGL_HEIGHT_ = 0x3056 };
    typedef unsigned (*fn_choose)(void *, const int *, void **, int, int *);
    typedef unsigned (*fn_attrib)(void *, void *, int, int *);
    typedef void *(*fn_pbuffer)(void *, void *, const int *);
    typedef unsigned (*fn_destroy)(void *, void *);
    typedef unsigned (*fn_make_current)(void *, void *, void *, void *);
    typedef void *(*fn_create)(void *, void *, void *, const int *);
    typedef int (*fn_error)(void);
    typedef void (*fn_clear_color)(float, float, float, float);
    typedef void (*fn_clear)(u32);
    /* Impeller's: ChooseConfig of {ES2, RGBA8888, no depth, stencil 8, four samples, a window}, then the same for a pbuffer. */
    static const int msaa[] = { EGL_RENDERABLE_TYPE_, EGL_OPENGL_ES2_BIT_, EGL_SURFACE_TYPE_, EGL_WINDOW_BIT_ | EGL_PBUFFER_BIT_, EGL_RED_SIZE_, 8,
                                EGL_GREEN_SIZE_, 8, EGL_BLUE_SIZE_, 8, EGL_ALPHA_SIZE_, 8, EGL_STENCIL_SIZE_, 8, EGL_SAMPLE_BUFFERS_, 1, EGL_SAMPLES_, 4,
                                EGL_NONE_ };
    static const int one[] = { EGL_WIDTH_, 1, EGL_HEIGHT_, 1, EGL_NONE_ };
    static const int es2[] = { 0x3098 /* EGL_CONTEXT_CLIENT_VERSION */, 2, EGL_NONE_ };
    fn_choose choose = (fn_choose)mg_egl_host("eglChooseConfig");
    fn_attrib attrib = (fn_attrib)mg_egl_host("eglGetConfigAttrib");
    fn_pbuffer pbuffer = (fn_pbuffer)mg_egl_host("eglCreatePbufferSurface");
    fn_destroy destroy = (fn_destroy)mg_egl_host("eglDestroySurface");
    fn_destroy destroy_context = (fn_destroy)mg_egl_host("eglDestroyContext");
    fn_make_current make_current = (fn_make_current)mg_egl_host("eglMakeCurrent");
    fn_create create = (fn_create)mg_egl_host("eglCreateContext");
    fn_error error = (fn_error)mg_egl_host("eglGetError");
    fn_clear_color clear_color = (fn_clear_color)mg_egl_host("glClearColor");
    fn_clear clear = (fn_clear)mg_egl_host("glClear");
    const gl1 *f = r->f;
    void *config = NULL, *pb = NULL, *ctx2 = NULL;
    int n = 0, samples = 0, e = 0;
    u8 px[4] = { 0, 0, 0, 0 };
    snprintf(r->scene, sizeof(r->scene), "a multisampled pbuffer");
    if (!(choose && attrib && pbuffer && destroy && destroy_context && make_current && create && error && clear_color && clear)) {
        gl1_check(r, false, "a function of EGL's or OpenGL ES's is missing");
        return;
    }
    if (!choose(d, msaa, &config, 1, &n) || n < 1 || !config) {
        gl1_say(r, "  no configuration of four samples is offered at %s: nothing to make", r->level);
        return;
    }
    attrib(d, config, EGL_SAMPLES_, &samples);
    pb = pbuffer(d, config, one);
    e = error();
    gl1_say(r, "  a 1x1 pbuffer of a configuration of %d samples at %s: %s (EGL error 0x%x after)", samples, r->level, pb ? "made" : "refused", (unsigned)e);
    gl1_check(r, pb != NULL, level_9_3 ? "a multisampled pbuffer is refused at 9_3 (Impeller's offscreen surface)" : "a multisampled pbuffer is refused");
    gl1_check(r, !pb || e == 0x3000, "the pbuffer is made, but eglGetError says the refusal before it");
    if (pb) {
        ctx2 = create(d, config, NULL, es2);
        gl1_check(r, ctx2 && make_current(d, pb, pb, ctx2), "a context of the multisampled configuration is not current on its pbuffer");
        if (ctx2) {
            clear_color(0.0f, 1.0f, 0.0f, 1.0f);
            clear(GL_COLOR_BUFFER_BIT_);
            f->ReadPixels(0, 0, 1, 1, GL_RGBA_, GL_UNSIGNED_BYTE_, px);
            gl1_check(r, f->GetError() == GL_NO_ERROR_ && px[0] == 0 && px[1] == 0xff && px[2] == 0 && px[3] == 0xff, "the pbuffer's clear is not read back");
        }
    }
    make_current(d, own_pb, own_pb, ctx);
    if (ctx2) destroy_context(d, ctx2);
    if (pb) destroy(d, pb);
}

/*
 * Frames drawn after the shell has copied one out of the pbuffer: the scenes' pbuffer's keyed mutex let go of and taken back
 * between two frames, as the core does around the shell's copy (drivers/mg_java_gl.c, shell_frame), and the next frame drawn
 * as an app draws it -- the whole of it cleared (glClear: ClearRenderTargetView, which names its target), then a quad drawn
 * (which goes to what is bound as the device's render target) -- with nothing changed in between but the quad's colour.
 * Taken back with the mutex alone, the second frame's quad is said (Direct3D unbinds the texture as the mutex is let go of,
 * ANGLE does not know it, and the quad went nowhere: issues #26 and #41); taken back as the core takes it
 * (mg_egl_keyed_mutex_back), the third frame's quad is there.
 */
static void gl1_taken_back(gl1_run *r, void *d, void *pb)
{
    const gl1 *f = r->f;
    void *mutex = mg_egl_surface_mutex(d, pb);
    u32 got, beside;
    u64 t0, t1;
    if (!mutex) {
        gl1_say(r, "  (the scenes' pbuffer has no keyed mutex at %s: frames after the shell's copy were not tried)", r->level);
        return;
    }
    gl1_begin(r, "after-copy-1");
    f->Color4f(1, 0, 0, 1);
    gl1_quad(f, 16, 16, 48, 48);
    gl1_expect(r, GL1_SIZE / 2, GL1_SIZE / 2, RED);
    gl1_end(r);
    mg_egl_keyed_mutex(mutex, false);
    gl1_check(r, mg_egl_keyed_mutex(mutex, true), "the pbuffer's keyed mutex was not taken back");
    gl1_begin(r, "after-copy-2");
    f->Color4f(0, 1, 0, 1);
    gl1_quad(f, 16, 16, 48, 48);
    got = gl1_pixel(r, GL1_SIZE / 2, GL1_SIZE / 2);
    beside = gl1_pixel(r, 2, 2);
    gl1_say(r, "  a frame after the shell's copy at %s, the mutex alone taken back: %08x in the quad (drawn 00ff00ff), %08x beside it (cleared 4080bfff)%s",
            r->level, (unsigned)got, (unsigned)beside, gl1_near(got, GREEN, 3) ? "" : ": the quad went nowhere");
    gl1_end(r);
    mg_egl_keyed_mutex(mutex, false);
    t0 = mg_time_monotonic_ns();
    gl1_check(r, mg_egl_keyed_mutex_back(mutex), "the pbuffer's keyed mutex was not taken back as the core takes it");
    t1 = mg_time_monotonic_ns();
    gl1_begin(r, "after-copy-3");
    f->Color4f(1, 1, 0, 1);
    gl1_quad(f, 16, 16, 48, 48);
    got = gl1_pixel(r, GL1_SIZE / 2, GL1_SIZE / 2);
    gl1_say(r, "  a frame after the shell's copy at %s, taken back as the core takes it (%.3f ms): %08x in the quad (drawn ffff00ff)", r->level,
            (double)(t1 - t0) / 1e6, (unsigned)got);
    gl1_expect(r, GL1_SIZE / 2, GL1_SIZE / 2, YELLOW);
    gl1_expect(r, 2, 2, BACKGROUND);
    gl1_end(r);
}

/*
 * An EGL image of a texture Direct3D cannot draw into, as Chrome 158 makes of a tab's thumbnail -- an ETC1 picture, which a
 * context of OpenGL ES 3 has as ETC2's RGB8 and the core gives ANGLE as BC1 (mg_gltex.c) -- in a context of no surface: the
 * texture uploaded and an EGL image made of it with the context current (EGL_GL_TEXTURE_2D_KHR, as Chromium's EGLImageBacking
 * does), its level block-compressed (where the ETC one is not, an S3TC one, the same to Direct3D). A target of the image is
 * refused (GL_INVALID_VALUE): ANGLE cannot draw from it. Then Chrome's order: the texture deleted while the image lives -- with
 * no error, where ANGLE's copy of it for the image failed and said so, and left the image's source in freed memory -- its name
 * not given again; and the image destroyed, where Chrome ended (package 775): the texture deleted then, its name given again.
 * The image destroyed with no context of its textures current: the texture deleted at the next make-current of one. The
 * other order, the image destroyed first: the texture deleted at once. And an image of an RGBA8 texture is kept as well (no
 * copy of ANGLE's, which fails where Direct3D has no room: gl1_images_kept), its texture deleted with no error.
 */
static void gl1_compressed_image(gl1_run *r, void *d, void *scenes_ctx, void *scenes_pb, bool level_9_3)
{
    enum { EGL_NONE_ = 0x3038, EGL_CONTEXT_CLIENT_VERSION_ = 0x3098, EGL_GL_TEXTURE_2D_KHR_ = 0x30B1, EGL_IMAGE_PRESERVED_KHR_ = 0x30D2,
           GL_EXTENSIONS_ = 0x1F03, GL_COMPRESSED_RGB8_ETC2_ = 0x9274, GL_COMPRESSED_RGB_S3TC_DXT1_ = 0x83F0, GL_TEXTURE_COMPRESSED_ = 0x86A1,
           GL_INVALID_VALUE_ = 0x0501, S = 8 };
    typedef void *(*fn_create)(void *, void *, void *, const int *);
    typedef unsigned (*fn_make_current)(void *, void *, void *, void *);
    typedef unsigned (*fn_destroy)(void *, void *);
    typedef void *(*fn_create_image)(void *, void *, unsigned, void *, const int *);
    typedef void (*fn_compressed)(u32, i32, u32, i32, i32, i32, i32, const void *);
    typedef void (*fn_target)(u32, void *);
    typedef void (*fn_level_param)(u32, i32, u32, i32 *);
    fn_create create = (fn_create)mg_egl_host("eglCreateContext");
    fn_make_current make_current = (fn_make_current)mg_egl_host("eglMakeCurrent");
    fn_destroy destroy_context = (fn_destroy)mg_egl_host("eglDestroyContext");
    fn_create_image create_image = (fn_create_image)mg_egl_host("eglCreateImageKHR");
    fn_destroy destroy_image = (fn_destroy)mg_egl_host("eglDestroyImageKHR");
    fn_compressed compressed = (fn_compressed)mg_egl_host("glCompressedTexImage2D");
    fn_target target = (fn_target)mg_egl_host("glEGLImageTargetTexture2DOES");
    fn_level_param level_param = (fn_level_param)mg_egl_host("glGetTexLevelParameterivANGLE");
    static const int preserved[] = { EGL_IMAGE_PRESERVED_KHR_, 1, EGL_NONE_ };
    const int version[] = { EGL_CONTEXT_CLIENT_VERSION_, level_9_3 ? 2 : 3, EGL_NONE_ };
    const gl1 *f = r->f;
    u8 blocks[(S / 4) * (S / 4) * 8], rgba[S * S * 4];
    const char *ext, *as = "ETC2's RGB8";
    u32 format = GL_COMPRESSED_RGB8_ETC2_, tex = 0, tex2 = 0, probe = 0, e;
    void *ctx, *image;
    int i, is_compressed = 0, kept, later = 0;
    bool current;
    char what[200];
    snprintf(r->scene, sizeof(r->scene), "an image of a BC1 texture");
    if (!(create && make_current && destroy_context && create_image && destroy_image && compressed && target && level_param)) {
        gl1_check(r, false, "a function of EGL's or OpenGL ES's is missing");
        return;
    }
    for (i = 0; i < (int)sizeof(blocks); i++) blocks[i] = (u8)(i * 37 + 11);
    for (i = 0; i < (int)sizeof(rgba); i++) rgba[i] = (u8)(i * 13);
    ctx = create(d, NULL, NULL, version);
    current = ctx && make_current(d, NULL, NULL, ctx);
    gl1_check(r, current, "no context of OpenGL ES with no surface made current");
    if (!current) goto back;
    ext = (const char *)f->GetString(GL_EXTENSIONS_);
    gl1_check(r, ext && strstr(ext, "GL_ANGLE_get_tex_level_parameter"), "ANGLE does not name GL_ANGLE_get_tex_level_parameter");
    while (f->GetError()) {}
    /* The thumbnail's texture: ETC2's RGB8, block-compressed in ANGLE where the core gives it BC1 (GL_ANGLE_lossy_etc_decode). */
    for (i = 0; i < 2 && !is_compressed; i++) {
        if (i) {
            f->DeleteTextures(1, &tex);
            while (f->GetError()) {}
            format = GL_COMPRESSED_RGB_S3TC_DXT1_;
            as = "S3TC's DXT1 (the ETC one went to ANGLE as ETC, which ANGLE decodes to RGBA8)";
        }
        f->GenTextures(1, &tex);
        f->BindTexture(GL_TEXTURE_2D_, tex);
        compressed(GL_TEXTURE_2D_, 0, format, S, S, 0, (i32)sizeof(blocks), blocks);
        level_param(GL_TEXTURE_2D_, 0, GL_TEXTURE_COMPRESSED_, &is_compressed);
    }
    e = f->GetError();
    gl1_say(r, "  an %dx%d texture of %s: %s in ANGLE, glGetError 0x%x", S, S, as, is_compressed ? "block-compressed" : "NOT block-compressed", (unsigned)e);
    gl1_check(r, is_compressed && e == GL_NO_ERROR_, "the texture is not block-compressed in ANGLE, or its upload failed");
    image = create_image(d, ctx, EGL_GL_TEXTURE_2D_KHR_, (void *)(uintptr_t)tex, preserved);
    kept = mg_egl_sources_count(&later);
    gl1_check(r, image != NULL, "no EGL image of the texture");
    gl1_check(r, kept == 1 && later == 0, "the core did not keep the image of a block-compressed texture");
    if (!image) goto done;
    /* A target of it: refused, as ANGLE cannot draw from it. */
    f->GenTextures(1, &tex2);
    f->BindTexture(GL_TEXTURE_2D_, tex2);
    target(GL_TEXTURE_2D_, image);
    e = f->GetError();
    snprintf(what, sizeof(what), "a target of the image: glGetError 0x%x, expected 0x501 (GL_INVALID_VALUE: refused)", (unsigned)e);
    gl1_check(r, e == GL_INVALID_VALUE_, what);
    f->DeleteTextures(1, &tex2);
    /* Chrome's order: the texture deleted, the image destroyed after. */
    f->BindTexture(GL_TEXTURE_2D_, tex);
    f->DeleteTextures(1, &tex);
    e = f->GetError();
    f->GenTextures(1, &probe);
    gl1_say(r, "  the texture %u deleted while its image lives: glGetError 0x%x, the next name given %u", tex, (unsigned)e, probe);
    snprintf(what, sizeof(what), "deleting the texture while its image lives gave 0x%x (ANGLE could not copy it for the image)", (unsigned)e);
    gl1_check(r, e == GL_NO_ERROR_, what);
    gl1_check(r, probe != tex, "the deleted texture's name was given again while the image lives: ANGLE deleted the texture");
    f->DeleteTextures(1, &probe);
    gl1_check(r, destroy_image(d, image) != 0, "the image was not destroyed");
    kept = mg_egl_sources_count(&later);
    f->GenTextures(1, &probe);
    gl1_say(r, "  the image destroyed: %d images kept, %d textures waiting; the next name given %u", kept, later, probe);
    gl1_check(r, kept == 0 && later == 0 && probe == tex, "the texture was not deleted once its image was destroyed");
    f->DeleteTextures(1, &probe);
    /* The image destroyed with no context of its textures current: its texture deleted at the next make-current of one. */
    f->GenTextures(1, &tex);
    f->BindTexture(GL_TEXTURE_2D_, tex);
    compressed(GL_TEXTURE_2D_, 0, format, S, S, 0, (i32)sizeof(blocks), blocks);
    image = create_image(d, ctx, EGL_GL_TEXTURE_2D_KHR_, (void *)(uintptr_t)tex, preserved);
    f->DeleteTextures(1, &tex);
    make_current(d, NULL, NULL, NULL);
    gl1_check(r, image && destroy_image(d, image) != 0, "no second image, or it was not destroyed with no context current");
    kept = mg_egl_sources_count(&later);
    gl1_check(r, kept == 0 && later == 1, "the texture of an image destroyed with no context current does not wait for one");
    make_current(d, NULL, NULL, ctx);
    kept = mg_egl_sources_count(&later);
    f->GenTextures(1, &probe);
    gl1_say(r, "  an image destroyed with no context current, its context current again: %d textures waiting; the next name given %u (was %u)", later, probe, tex);
    gl1_check(r, later == 0 && probe == tex, "the waiting texture was not deleted at the next make-current of its context");
    f->DeleteTextures(1, &probe);
    /* The other order: the image destroyed first, the texture deleted at once. */
    f->GenTextures(1, &tex);
    f->BindTexture(GL_TEXTURE_2D_, tex);
    compressed(GL_TEXTURE_2D_, 0, format, S, S, 0, (i32)sizeof(blocks), blocks);
    image = create_image(d, ctx, EGL_GL_TEXTURE_2D_KHR_, (void *)(uintptr_t)tex, preserved);
    gl1_check(r, image && destroy_image(d, image) != 0, "no third image, or it was not destroyed");
    f->DeleteTextures(1, &tex);
    e = f->GetError();
    f->GenTextures(1, &probe);
    gl1_check(r, e == GL_NO_ERROR_ && probe == tex && mg_egl_sources_count(&later) == 0, "a texture whose image was destroyed first was not deleted at once");
    f->DeleteTextures(1, &probe);
    /* An image of an RGBA8 texture: kept as well, its texture deleted while it lives with no error. */
    f->GenTextures(1, &tex);
    f->BindTexture(GL_TEXTURE_2D_, tex);
    f->TexImage2D(GL_TEXTURE_2D_, 0, GL_RGBA_, S, S, 0, GL_RGBA_, GL_UNSIGNED_BYTE_, rgba);
    image = create_image(d, ctx, EGL_GL_TEXTURE_2D_KHR_, (void *)(uintptr_t)tex, preserved);
    kept = mg_egl_sources_count(&later);
    f->DeleteTextures(1, &tex);
    e = f->GetError();
    gl1_say(r, "  an image of an RGBA8 texture: %d kept by the core; its texture deleted while it lives: glGetError 0x%x", kept, (unsigned)e);
    gl1_check(r, image && kept == 1 && e == GL_NO_ERROR_, "an image of an RGBA8 texture was not kept by the core, or deleting its texture gave an error");
    if (image) destroy_image(d, image);
    gl1_check(r, mg_egl_sources_count(&later) == 0 && later == 0, "the RGBA8 texture was not deleted once its image was destroyed");
done:
    while (f->GetError()) {}
    make_current(d, NULL, NULL, NULL);
    destroy_context(d, ctx);
back:
    make_current(d, scenes_pb, scenes_pb, scenes_ctx);
}

/*
 * EGL images that outlive what they are made of, as Chrome 158's did on the HP Elite x3 (0.1.0.792), where ANGLE's copies of
 * their sources for them found no room in Direct3D and it ended in eglDestroyImageKHR, on Megler's own ANGLE (mg_egl.c,
 * "images of textures ANGLE cannot copy" and "hardware buffers"). An image of an RGBA8 texture of 8x8 of green, made in a
 * context of its own (Chrome's GPU thread's), and a texture of the image in a context of another share group (its display
 * compositor's), read through a framebuffer there. The source texture deleted while the image lives: kept, its name not given
 * again, the image's texture still green. The source's context destroyed, the last of its share group, as Chrome destroys a
 * context it has lost: kept, the image's texture still green -- ANGLE would have deleted the source with it, through the same
 * copy. The image's texture deleted and the image destroyed: the context destroyed then. And an image of a hardware buffer
 * of red, a texture of it, and the buffer released by the app: the buffer held by the image, the texture still red; the
 * image destroyed: the buffer ended (ANGLE copies its texture for the image's texture then, which this PC has room for).
 */
static void gl1_images_kept(gl1_run *r, void *d, void *scenes_ctx, void *scenes_pb, bool level_9_3)
{
    enum { EGL_NONE_ = 0x3038, EGL_CONTEXT_CLIENT_VERSION_ = 0x3098, EGL_GL_TEXTURE_2D_KHR_ = 0x30B1, EGL_IMAGE_PRESERVED_KHR_ = 0x30D2,
           EGL_NATIVE_BUFFER_ANDROID_ = 0x3140, GL_FRAMEBUFFER_ = 0x8D40, GL_COLOR_ATTACHMENT0_ = 0x8CE0, GL_FRAMEBUFFER_COMPLETE_ = 0x8CD5,
           S = 8 };
    typedef struct { u32 width, height, layers, format; u64 usage; u32 stride, rfu0; u64 rfu1; } desc_t;
    typedef int (*alloc_fn)(const desc_t *, void **);
    typedef void (*ref_fn)(void *);
    typedef int (*lock_fn)(void *, u64, int, const void *, void **);
    typedef int (*unlock_fn)(void *, int *);
    typedef void *(*fn_client)(const void *);
    typedef void *(*fn_create)(void *, void *, void *, const int *);
    typedef unsigned (*fn_make_current)(void *, void *, void *, void *);
    typedef unsigned (*fn_destroy)(void *, void *);
    typedef void *(*fn_create_image)(void *, void *, unsigned, void *, const int *);
    typedef void (*fn_target)(u32, void *);
    typedef void (*fn_gen)(i32, u32 *);
    typedef void (*fn_bind)(u32, u32);
    typedef void (*fn_fbo_texture)(u32, u32, u32, u32, i32);
    typedef u32 (*fn_status)(u32);
    alloc_fn allocate = (alloc_fn)mg_bionic_find("AHardwareBuffer_allocate");
    ref_fn release = (ref_fn)mg_bionic_find("AHardwareBuffer_release");
    lock_fn lock = (lock_fn)mg_bionic_find("AHardwareBuffer_lock");
    unlock_fn unlock = (unlock_fn)mg_bionic_find("AHardwareBuffer_unlock");
    fn_client client = (fn_client)mg_egl_host("eglGetNativeClientBufferANDROID");
    fn_create create = (fn_create)mg_egl_host("eglCreateContext");
    fn_make_current make_current = (fn_make_current)mg_egl_host("eglMakeCurrent");
    fn_destroy destroy_context = (fn_destroy)mg_egl_host("eglDestroyContext");
    fn_create_image create_image = (fn_create_image)mg_egl_host("eglCreateImageKHR");
    fn_destroy destroy_image = (fn_destroy)mg_egl_host("eglDestroyImageKHR");
    fn_target target = (fn_target)mg_egl_host("glEGLImageTargetTexture2DOES");
    fn_gen gen_fbo = (fn_gen)mg_egl_host("glGenFramebuffers"), del_fbo = (fn_gen)mg_egl_host("glDeleteFramebuffers");
    fn_bind bind_fbo = (fn_bind)mg_egl_host("glBindFramebuffer");
    fn_fbo_texture fbo_texture = (fn_fbo_texture)mg_egl_host("glFramebufferTexture2D");
    fn_status status = (fn_status)mg_egl_host("glCheckFramebufferStatus");
    static const int preserved[] = { EGL_IMAGE_PRESERVED_KHR_, 1, EGL_NONE_ };
    const int version[] = { EGL_CONTEXT_CLIENT_VERSION_, level_9_3 ? 2 : 3, EGL_NONE_ };
    const gl1 *f = r->f;
    desc_t want = { S, S, 1, 1, 0x333, 0, 0, 0 };
    u8 green[S * S * 4], px[4];
    u32 tex = 0, seen = 0, fbo = 0, probe = 0, e;
    void *gpu = NULL, *compositor = NULL, *image = NULL, *b = NULL;
    u8 *cpu = NULL;
    int i, held = -1, kept, later = 0;
    bool fine;
    char what[200];
    snprintf(r->scene, sizeof(r->scene), "images outliving their sources");
    if (!(allocate && release && lock && unlock && client && create && make_current && destroy_context && create_image && destroy_image && target &&
          gen_fbo && del_fbo && bind_fbo && fbo_texture && status)) {
        gl1_check(r, false, "a function of EGL's, OpenGL ES's or the hardware buffers' is missing");
        return;
    }
    for (i = 0; i < S * S; i++) {
        green[i * 4] = 0;
        green[i * 4 + 1] = 255;
        green[i * 4 + 2] = 0;
        green[i * 4 + 3] = 255;
    }
    gpu = create(d, NULL, NULL, version);
    compositor = create(d, NULL, NULL, version);
    fine = gpu && compositor && make_current(d, NULL, NULL, gpu);
    gl1_check(r, fine, "no two contexts with no surface, or the first not made current");
    if (!fine) goto back;
    while (f->GetError()) {}
    f->GenTextures(1, &tex);
    f->BindTexture(GL_TEXTURE_2D_, tex);
    f->TexImage2D(GL_TEXTURE_2D_, 0, GL_RGBA_, S, S, 0, GL_RGBA_, GL_UNSIGNED_BYTE_, green);
    image = create_image(d, gpu, EGL_GL_TEXTURE_2D_KHR_, (void *)(uintptr_t)tex, preserved);
    gl1_check(r, image != NULL, "no EGL image of the RGBA8 texture");
    if (!image) goto done;
    /* The compositor's texture of the image, read through a framebuffer of its own. */
    make_current(d, NULL, NULL, compositor);
    f->GenTextures(1, &seen);
    f->BindTexture(GL_TEXTURE_2D_, seen);
    target(GL_TEXTURE_2D_, image);
    gen_fbo(1, &fbo);
    bind_fbo(GL_FRAMEBUFFER_, fbo);
    fbo_texture(GL_FRAMEBUFFER_, GL_COLOR_ATTACHMENT0_, GL_TEXTURE_2D_, seen, 0);
    e = f->GetError();
    snprintf(what, sizeof(what), "a texture of the image in another share group: glGetError 0x%x, framebuffer 0x%x", (unsigned)e, (unsigned)status(GL_FRAMEBUFFER_));
    gl1_check(r, e == GL_NO_ERROR_ && status(GL_FRAMEBUFFER_) == GL_FRAMEBUFFER_COMPLETE_, what);
    /* The source deleted while the image lives. */
    make_current(d, NULL, NULL, gpu);
    f->DeleteTextures(1, &tex);
    e = f->GetError();
    f->GenTextures(1, &probe);
    kept = mg_egl_sources_count(&later);
    gl1_say(r, "  an RGBA8 texture deleted while an image of it lives: glGetError 0x%x, %d images kept, the next name given %u (the texture's %u)",
            (unsigned)e, kept, probe, tex);
    gl1_check(r, e == GL_NO_ERROR_ && kept == 1 && probe != tex, "the texture was not kept for its image");
    f->DeleteTextures(1, &probe);
    make_current(d, NULL, NULL, compositor);
    memset(px, 0, sizeof(px));
    f->ReadPixels(1, 1, 1, 1, GL_RGBA_, GL_UNSIGNED_BYTE_, px);
    gl1_check(r, px[0] == 0 && px[1] == 255 && px[2] == 0 && px[3] == 255, "the image's texture is not green after its source was deleted");
    /* Its context destroyed, the last of its share group, while the image lives: kept. */
    gl1_check(r, destroy_context(d, gpu) != 0, "the source's context was not destroyed");
    held = mg_egl_contexts_held();
    memset(px, 0, sizeof(px));
    f->ReadPixels(1, 1, 1, 1, GL_RGBA_, GL_UNSIGNED_BYTE_, px);
    e = f->GetError();
    gl1_say(r, "  the source's context destroyed while the image lives: %d contexts kept; the image's texture %02x%02x%02x%02x, glGetError 0x%x", held,
            px[0], px[1], px[2], px[3], (unsigned)e);
    gl1_check(r, held == 1 && e == GL_NO_ERROR_ && px[1] == 255 && px[0] == 0, "the source's context was not kept for the image, or the image lost its picture");
    bind_fbo(GL_FRAMEBUFFER_, 0);
    del_fbo(1, &fbo);
    f->DeleteTextures(1, &seen);
    gl1_check(r, destroy_image(d, image) != 0, "the image was not destroyed");
    image = NULL;
    held = mg_egl_contexts_held();
    gl1_check(r, held == 0 && mg_egl_sources_count(&later) == 0 && later == 0, "the kept context was not destroyed with the image");
    gpu = NULL;
    /* An image of a hardware buffer, a texture of it, and the buffer released by the app: held by the image. */
    fine = allocate(&want, &b) == 0 && b && lock(b, 0x30, -1, NULL, (void **)&cpu) == 0 && cpu;
    gl1_check(r, fine, "no hardware buffer of 8x8, or it could not be locked");
    if (!fine) goto done;
    for (i = 0; i < S * S; i++) {
        cpu[i * 4] = 255;
        cpu[i * 4 + 1] = 0;
        cpu[i * 4 + 2] = 0;
        cpu[i * 4 + 3] = 255;
    }
    unlock(b, NULL);
    image = create_image(d, NULL, EGL_NATIVE_BUFFER_ANDROID_, client(b), preserved);
    gl1_check(r, image != NULL, "no EGL image of the hardware buffer");
    if (!image) {
        release(b);
        goto done;
    }
    f->GenTextures(1, &seen);
    f->BindTexture(GL_TEXTURE_2D_, seen);
    target(GL_TEXTURE_2D_, image);
    gen_fbo(1, &fbo);
    bind_fbo(GL_FRAMEBUFFER_, fbo);
    fbo_texture(GL_FRAMEBUFFER_, GL_COLOR_ATTACHMENT0_, GL_TEXTURE_2D_, seen, 0);
    release(b);
    fine = mg_ahb_of(b) != NULL;
    memset(px, 0, sizeof(px));
    f->ReadPixels(1, 1, 1, 1, GL_RGBA_, GL_UNSIGNED_BYTE_, px);
    gl1_say(r, "  a hardware buffer released while an image of it lives: %s; a texture of the image %02x%02x%02x%02x", fine ? "held by the image" : "NOT held",
            px[0], px[1], px[2], px[3]);
    gl1_check(r, fine && px[0] == 255 && px[1] == 0, "the buffer was not held by its image, or the image's texture is not red");
    gl1_check(r, destroy_image(d, image) != 0 && mg_ahb_of(b) == NULL, "the image was not destroyed, or the buffer did not end with it");
    image = NULL;
    memset(px, 0, sizeof(px));
    f->ReadPixels(1, 1, 1, 1, GL_RGBA_, GL_UNSIGNED_BYTE_, px);
    e = f->GetError();
    gl1_check(r, e == GL_NO_ERROR_ && px[0] == 255 && px[1] == 0, "the image's texture is not red once the buffer ended");
    bind_fbo(GL_FRAMEBUFFER_, 0);
    del_fbo(1, &fbo);
    f->DeleteTextures(1, &seen);
done:
    while (f->GetError()) {}
    if (image) destroy_image(d, image);
    make_current(d, NULL, NULL, NULL);
    if (gpu) destroy_context(d, gpu);
    if (compositor) destroy_context(d, compositor);
back:
    make_current(d, scenes_pb, scenes_pb, scenes_ctx);
}

/* --------------------------------------------------- a GL_OUT_OF_MEMORY */

/* What gl1_out_of_memory draws with: OpenGL ES 2's, ANGLE's own (mg_egl_host), and the two the app is given (mg_egl_resolve). */
typedef struct oom_gl {
    u32 (*CreateShader)(u32);
    void (*ShaderSource)(u32, i32, const char *const *, const i32 *);
    void (*CompileShader)(u32);
    u32 (*CreateProgram)(void);
    void (*AttachShader)(u32, u32);
    void (*BindAttribLocation)(u32, u32, const char *);
    void (*LinkProgram)(u32);
    void (*GetProgramiv)(u32, u32, i32 *);
    void (*UseProgram)(u32);
    void (*DeleteShader)(u32);
    void (*DeleteProgram)(u32);
    i32 (*GetUniformLocation)(u32, const char *);
    void (*Uniform4f)(i32, float, float, float, float);
    void (*VertexAttribPointer)(u32, i32, u32, u8, i32, const void *);
    void (*EnableVertexAttribArray)(u32);
    void (*DisableVertexAttribArray)(u32);
    void (*GenFramebuffers)(i32, u32 *);
    void (*DeleteFramebuffers)(i32, const u32 *);
    void (*BindFramebuffer)(u32, u32);
    void (*FramebufferTexture2D)(u32, u32, u32, u32, i32);
    u32 (*CheckFramebufferStatus)(u32);
    u32 (*AppGetError)(void);
    u32 (*AppResetStatus)(void);
} oom_gl;

/* What a context of gl1_out_of_memory has made: its program and square (a context made sharing it uses them), its target. */
typedef struct oom_ctx {
    u32 program, square, texture, fbo;
    i32 colour;
} oom_ctx;

/* The program and the square of two triangles over the whole target; false where the program does not link. */
static bool oom_program(const gl1 *f, const oom_gl *g, oom_ctx *c)
{
    static const char *const vs = "attribute vec2 p; void main() { gl_Position = vec4(p, 0.0, 1.0); }";
    static const char *const fs = "precision mediump float; uniform vec4 c; void main() { gl_FragColor = c; }";
    static const float square[12] = { -1, -1, 1, -1, 1, 1, -1, -1, 1, 1, -1, 1 };
    u32 v = g->CreateShader(0x8B31), fr = g->CreateShader(0x8B30);   /* GL_VERTEX_SHADER, GL_FRAGMENT_SHADER */
    i32 linked = 0;
    g->ShaderSource(v, 1, &vs, NULL);
    g->ShaderSource(fr, 1, &fs, NULL);
    g->CompileShader(v);
    g->CompileShader(fr);
    c->program = g->CreateProgram();
    g->AttachShader(c->program, v);
    g->AttachShader(c->program, fr);
    g->BindAttribLocation(c->program, 0, "p");
    g->LinkProgram(c->program);
    g->GetProgramiv(c->program, 0x8B82, &linked);                     /* GL_LINK_STATUS */
    g->DeleteShader(v);
    g->DeleteShader(fr);
    c->colour = g->GetUniformLocation(c->program, "c");
    f->GenBuffers(1, &c->square);
    f->BindBuffer(GL_ARRAY_BUFFER_, c->square);
    f->BufferData(GL_ARRAY_BUFFER_, (intptr_t)sizeof(square), square, GL_STATIC_DRAW_);
    f->BindBuffer(GL_ARRAY_BUFFER_, 0);
    return linked != 0;
}

/* The context's own target, 8x8 of RGBA8 (a framebuffer is no share group's): true where it is complete. */
static bool oom_target(const gl1 *f, const oom_gl *g, oom_ctx *c)
{
    f->GenTextures(1, &c->texture);
    f->BindTexture(GL_TEXTURE_2D_, c->texture);
    f->TexImage2D(GL_TEXTURE_2D_, 0, GL_RGBA_, 8, 8, 0, GL_RGBA_, GL_UNSIGNED_BYTE_, NULL);
    g->GenFramebuffers(1, &c->fbo);
    g->BindFramebuffer(0x8D40, c->fbo);                                /* GL_FRAMEBUFFER */
    g->FramebufferTexture2D(0x8D40, 0x8CE0, GL_TEXTURE_2D_, c->texture, 0);
    return g->CheckFramebufferStatus(0x8D40) == 0x8CD5;               /* GL_FRAMEBUFFER_COMPLETE */
}

/* The square drawn in a colour over black into the context's target, and its middle read back as 0xRRGGBBAA (0 where nothing came). */
static u32 oom_draw(const gl1 *f, const oom_gl *g, const oom_ctx *c, float red, float green, float blue)
{
    u8 px[4] = { 0, 0, 0, 0 };
    g->BindFramebuffer(0x8D40, c->fbo);
    f->Viewport(0, 0, 8, 8);
    f->ClearColor(0, 0, 0, 1);
    f->Clear(GL_COLOR_BUFFER_BIT_);
    g->UseProgram(c->program);
    g->Uniform4f(c->colour, red, green, blue, 1);
    f->BindBuffer(GL_ARRAY_BUFFER_, c->square);
    g->VertexAttribPointer(0, 2, GL_FLOAT_, 0, 0, NULL);
    g->EnableVertexAttribArray(0);
    f->DrawArrays(GL_TRIANGLES_, 0, 6);
    g->DisableVertexAttribArray(0);
    f->BindBuffer(GL_ARRAY_BUFFER_, 0);
    f->PixelStorei(GL_PACK_ALIGNMENT_, 1);
    f->ReadPixels(4, 4, 1, 1, GL_RGBA_, GL_UNSIGNED_BYTE_, px);
    return (u32)px[0] << 24 | (u32)px[1] << 16 | (u32)px[2] << 8 | px[3];
}

/*
 * A draw that finds no room: a GL_LINE_LOOP of 2^30 vertices (none of them from an array), whose looping index buffer of 32
 * bits ANGLE's Direct3D 11 renderer cannot have (Renderer11::drawLineLoop): GL_OUT_OF_MEMORY, the error a texture Direct3D
 * has no room for gives (E_OUTOFMEMORY), on any machine.
 */
static void oom_no_room(const gl1 *f, const oom_gl *g, const oom_ctx *c)
{
    g->BindFramebuffer(0x8D40, c->fbo);
    g->UseProgram(c->program);
    f->DrawArrays(GL_LINE_LOOP_, 0, 1 << 30);
}

/* The core's log while gl1_out_of_memory listens: its line of GL_OUT_OF_MEMORY told to the app, kept. */
static mg_log_sink g_oom_was;
static void *g_oom_was_user;
static char g_oom_line[700];
static void oom_listen(int level, const char *line, void *user)
{
    (void)user;
    if (strstr(line, "gl: the app is told GL_OUT_OF_MEMORY") && !g_oom_line[0]) snprintf(g_oom_line, sizeof(g_oom_line), "%s", line);
    if (g_oom_was) g_oom_was(level, line, g_oom_was_user);
}

/*
 * A context made to be lost on a reset, as Chrome's ANGLE makes each of ours that it runs its own contexts on
 * (DisplayEGL::initializeContext), finds no room for a draw (oom_no_room). On 0.1.0.793 (HP Elite x3) Direct3D had no room
 * for a texture of Chrome 158's as the keyboard came up; ANGLE lost that context of ours for good (loseContextOnOutOfMemory),
 * and every SharedContextState Chrome made after, run on the same one of ours, said GL_UNKNOWN_CONTEXT_RESET at once, 31000
 * times in 22 minutes. Contexts of OpenGL ES 3 (2 at 9_3), with no surface; each draws a square into a target of its own,
 * read back.
 *
 * As ANGLE has it (the WebView's display of its own, mg_egl_webview_own_display, made as ANGLE would make it): the context,
 * green before, is told GL_OUT_OF_MEMORY, says 0x8255 from then on and draws nothing; a new context made after it says no
 * reset and draws -- ours are not born lost; the one that was lost stays lost. On the app's display, made without that
 * feature (mg_egl.c, k_app_features_off), as Android's drivers have it: told GL_OUT_OF_MEMORY once, through the app's
 * glGetError, which the log says with the memory and the context; no reset, then or after; the context draws red; and a new
 * context sharing it, as a renderer of Chrome's ANGLE shares its display's, says no reset and draws blue with the first's
 * program and square.
 */
static void gl1_out_of_memory(gl1_run *r, void *d, void *scenes_ctx, void *scenes_pb, bool level_9_3)
{
    enum { EGL_NONE_ = 0x3038, EGL_CONTEXT_CLIENT_VERSION_ = 0x3098, EGL_CONTEXT_OPENGL_RESET_NOTIFICATION_STRATEGY_ = 0x31BD,
           EGL_LOSE_CONTEXT_ON_RESET_ = 0x31BF, GL_OUT_OF_MEMORY_ = 0x0505, GL_UNKNOWN_CONTEXT_RESET_ = 0x8255 };
    static const char *const names[] = {
        "glCreateShader", "glShaderSource", "glCompileShader", "glCreateProgram", "glAttachShader", "glBindAttribLocation", "glLinkProgram",
        "glGetProgramiv", "glUseProgram", "glDeleteShader", "glDeleteProgram", "glGetUniformLocation", "glUniform4f", "glVertexAttribPointer",
        "glEnableVertexAttribArray", "glDisableVertexAttribArray", "glGenFramebuffers", "glDeleteFramebuffers", "glBindFramebuffer",
        "glFramebufferTexture2D", "glCheckFramebufferStatus",
    };
    typedef void *(*fn_create)(void *, void *, void *, const int *);
    typedef unsigned (*fn_make_current)(void *, void *, void *, void *);
    typedef unsigned (*fn_destroy)(void *, void *);
    fn_create create = (fn_create)mg_egl_host("eglCreateContext");
    fn_make_current make_current = (fn_make_current)mg_egl_host("eglMakeCurrent");
    fn_destroy destroy_context = (fn_destroy)mg_egl_host("eglDestroyContext");
    const int robust[] = { EGL_CONTEXT_CLIENT_VERSION_, level_9_3 ? 2 : 3, EGL_CONTEXT_OPENGL_RESET_NOTIFICATION_STRATEGY_,
                           EGL_LOSE_CONTEXT_ON_RESET_, EGL_NONE_ };
    const gl1 *f = r->f;
    oom_gl g;
    oom_ctx a, b, w1, w2;
    void **slots = (void **)&g, *webview, *ctx_a = NULL, *ctx_b = NULL, *ctx_w1 = NULL, *ctx_w2 = NULL;
    u32 e, again, reset, later, px;
    size_t i;
    char what[300];
    bool all = create && make_current && destroy_context, ok;
    memset(&g, 0, sizeof(g));
    memset(&a, 0, sizeof(a));
    memset(&b, 0, sizeof(b));
    memset(&w1, 0, sizeof(w1));
    memset(&w2, 0, sizeof(w2));
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (!(slots[i] = mg_egl_host(names[i]))) all = false;
    g.AppGetError = (u32 (*)(void))mg_egl_resolve("glGetError");
    g.AppResetStatus = (u32 (*)(void))mg_egl_resolve("glGetGraphicsResetStatusEXT");
    snprintf(r->scene, sizeof(r->scene), "out of memory");
    if (!all || !g.AppGetError || !g.AppResetStatus) {
        gl1_check(r, false, "a function of EGL's or OpenGL ES's is missing");
        return;
    }

    /* As ANGLE has it: the WebView's display of its own, made with ANGLE's own features. */
    mg_egl_webview_own_display(true);
    webview = mg_egl_display_for_library("libwebviewchromium.so");
    gl1_check(r, webview && webview != d, "no display of its own for the WebView (made as ANGLE would make it)");
    if (webview && webview != d) {
        ctx_w1 = create(webview, NULL, NULL, robust);
        gl1_check(r, ctx_w1 && make_current(webview, NULL, NULL, ctx_w1), "no context made to be lost on a reset on the WebView's display");
        if (ctx_w1) {
            ok = oom_program(f, &g, &w1) && oom_target(f, &g, &w1);
            px = oom_draw(f, &g, &w1, 0, 1, 0);
            gl1_check(r, ok && gl1_near(px, GREEN, 3), "the WebView display's first context did not draw green before");
            while (f->GetError()) {}
            oom_no_room(f, &g, &w1);
            e = g.AppGetError();
            reset = g.AppResetStatus();
            px = oom_draw(f, &g, &w1, 1, 0, 0);
            later = g.AppResetStatus();
            gl1_say(r, "  ANGLE as it is (the WebView's display): no room for a draw: glGetError 0x%x, then glGetGraphicsResetStatus 0x%x and 0x%x; "
                    "the context draws red as %08x", (unsigned)e, (unsigned)reset, (unsigned)later, (unsigned)px);
            snprintf(what, sizeof(what), "as ANGLE has it, a context made to be lost on a reset was not lost for good on a GL_OUT_OF_MEMORY "
                     "(glGetError 0x%x, reset status 0x%x, then 0x%x, red drawn as %08x)", (unsigned)e, (unsigned)reset, (unsigned)later, (unsigned)px);
            gl1_check(r, e == GL_OUT_OF_MEMORY_ && reset == GL_UNKNOWN_CONTEXT_RESET_ && later == GL_UNKNOWN_CONTEXT_RESET_ && !gl1_near(px, RED, 3), what);
            /* A new context, made after: no reset, and it draws. */
            ctx_w2 = create(webview, NULL, NULL, robust);
            gl1_check(r, ctx_w2 && make_current(webview, NULL, NULL, ctx_w2), "no second context on the WebView's display after the loss");
            if (ctx_w2) {
                reset = g.AppResetStatus();
                ok = oom_program(f, &g, &w2) && oom_target(f, &g, &w2);
                px = oom_draw(f, &g, &w2, 0, 0, 1);
                e = f->GetError();
                gl1_say(r, "  a new context there, made after: glGetGraphicsResetStatus 0x%x; it draws blue as %08x (glGetError 0x%x)", (unsigned)reset,
                        (unsigned)px, (unsigned)e);
                snprintf(what, sizeof(what), "a new context made after the loss is not as new (reset status 0x%x, blue drawn as %08x, glGetError 0x%x)",
                         (unsigned)reset, (unsigned)px, (unsigned)e);
                gl1_check(r, ok && reset == 0 && gl1_near(px, BLUE, 3) && e == GL_NO_ERROR_, what);
                g.DeleteFramebuffers(1, &w2.fbo);
                f->DeleteTextures(1, &w2.texture);
                f->DeleteBuffers(1, &w2.square);
                g.DeleteProgram(w2.program);
            }
            while (f->GetError()) {}
        }
        make_current(webview, NULL, NULL, NULL);
        if (ctx_w2) destroy_context(webview, ctx_w2);
        if (ctx_w1) destroy_context(webview, ctx_w1);
    }
    mg_egl_webview_own_display(false);

    /* On the app's display, as Megler makes it: as Android's drivers have it. */
    ctx_a = create(d, NULL, NULL, robust);
    gl1_check(r, ctx_a && make_current(d, NULL, NULL, ctx_a), "no context made to be lost on a reset on the app's display");
    if (!ctx_a) goto back;
    gl1_check(r, oom_program(f, &g, &a) && oom_target(f, &g, &a), "no program or no target in the app display's context");
    px = oom_draw(f, &g, &a, 0, 1, 0);
    gl1_check(r, gl1_near(px, GREEN, 3), "the app display's context did not draw green before");
    while (f->GetError()) {}
    mg_log_get_sink(&g_oom_was, &g_oom_was_user);
    g_oom_line[0] = 0;
    mg_log_set_sink(oom_listen, NULL);
    oom_no_room(f, &g, &a);
    e = g.AppGetError();
    again = g.AppGetError();
    mg_log_set_sink(g_oom_was, g_oom_was_user);
    reset = g.AppResetStatus();
    px = oom_draw(f, &g, &a, 1, 0, 0);
    later = g.AppResetStatus();
    gl1_say(r, "  the app's display: no room for a draw: glGetError 0x%x, then 0x%x; glGetGraphicsResetStatus 0x%x, and 0x%x after; "
            "the context draws red as %08x", (unsigned)e, (unsigned)again, (unsigned)reset, (unsigned)later, (unsigned)px);
    gl1_say(r, "  the log: %s", g_oom_line[0] ? g_oom_line : "(nothing said)");
    snprintf(what, sizeof(what), "the app's glGetError said 0x%x, then 0x%x: not GL_OUT_OF_MEMORY once", (unsigned)e, (unsigned)again);
    gl1_check(r, e == GL_OUT_OF_MEMORY_ && again == GL_NO_ERROR_, what);
    snprintf(what, sizeof(what), "the context was lost on a GL_OUT_OF_MEMORY (reset status 0x%x, then 0x%x; red drawn as %08x), where Android's "
             "drivers lose none", (unsigned)reset, (unsigned)later, (unsigned)px);
    gl1_check(r, reset == 0 && later == 0 && gl1_near(px, RED, 3), what);
    gl1_check(r, strstr(g_oom_line, "memory:") != NULL && strstr(g_oom_line, "; the context is the app's ") != NULL,
              "the log did not say GL_OUT_OF_MEMORY with the memory and which context");
    /* A new context sharing it, as Chrome's ANGLE's renderer of a group shares its display's: no reset, and it draws. */
    ctx_b = create(d, NULL, ctx_a, robust);
    gl1_check(r, ctx_b && make_current(d, NULL, NULL, ctx_b), "no context sharing the first");
    if (ctx_b) {
        b.program = a.program;
        b.square = a.square;
        b.colour = a.colour;
        reset = g.AppResetStatus();
        ok = oom_target(f, &g, &b);
        px = oom_draw(f, &g, &b, 0, 0, 1);
        e = f->GetError();
        gl1_say(r, "  a new context sharing it: glGetGraphicsResetStatus 0x%x; it draws blue with the first's program as %08x (glGetError 0x%x)",
                (unsigned)reset, (unsigned)px, (unsigned)e);
        gl1_check(r, ok && reset == 0 && gl1_near(px, BLUE, 3) && e == GL_NO_ERROR_, "the new context sharing the first is not as new, or did not draw blue");
        g.DeleteFramebuffers(1, &b.fbo);
        f->DeleteTextures(1, &b.texture);
        make_current(d, NULL, NULL, ctx_a);
    }
    g.DeleteFramebuffers(1, &a.fbo);
    f->DeleteTextures(1, &a.texture);
    f->DeleteBuffers(1, &a.square);
    g.DeleteProgram(a.program);
    while (f->GetError()) {}
back:
    make_current(d, NULL, NULL, NULL);
    if (ctx_b) destroy_context(d, ctx_b);
    if (ctx_a) destroy_context(d, ctx_a);
    make_current(d, scenes_pb, scenes_pb, scenes_ctx);
}

/* ------------------------------------------- a shadow map's depth array */

/* What gl3_shadow_array calls: OpenGL ES 3's, as an app's native code is given them (mg_egl_resolve: the core's layer over ANGLE). */
typedef struct sa_gl {
    void (*GenTextures)(i32, u32 *);
    void (*DeleteTextures)(i32, const u32 *);
    void (*BindTexture)(u32, u32);
    void (*TexImage3D)(u32, i32, i32, i32, i32, i32, i32, u32, u32, const void *);
    void (*TexStorage3D)(u32, i32, u32, i32, i32, i32);
    void (*TexImage2D)(u32, i32, i32, i32, i32, i32, u32, u32, const void *);
    void (*TexParameteri)(u32, u32, i32);
    void (*GenFramebuffers)(i32, u32 *);
    void (*DeleteFramebuffers)(i32, const u32 *);
    void (*BindFramebuffer)(u32, u32);
    void (*FramebufferTextureLayer)(u32, u32, u32, i32, i32);
    void (*FramebufferTexture2D)(u32, u32, u32, u32, i32);
    u32 (*CheckFramebufferStatus)(u32);
    void (*DrawBuffers)(i32, const u32 *);
    void (*ClearDepthf)(float);
    void (*ClearColor)(float, float, float, float);
    void (*Clear)(u32);
    void (*Enable)(u32);
    void (*Disable)(u32);
    void (*DepthFunc)(u32);
    void (*DepthMask)(u8);
    void (*Viewport)(i32, i32, i32, i32);
    u32 (*CreateShader)(u32);
    void (*ShaderSource)(u32, i32, const char *const *, const i32 *);
    void (*CompileShader)(u32);
    u32 (*CreateProgram)(void);
    void (*AttachShader)(u32, u32);
    void (*BindAttribLocation)(u32, u32, const char *);
    void (*LinkProgram)(u32);
    void (*GetProgramiv)(u32, u32, i32 *);
    void (*GetProgramInfoLog)(u32, i32, i32 *, char *);
    void (*UseProgram)(u32);
    void (*DeleteProgram)(u32);
    void (*DeleteShader)(u32);
    i32 (*GetUniformLocation)(u32, const char *);
    void (*Uniform1f)(i32, float);
    void (*Uniform1i)(i32, i32);
    void (*ActiveTexture)(u32);
    void (*GenBuffers)(i32, u32 *);
    void (*DeleteBuffers)(i32, const u32 *);
    void (*BindBuffer)(u32, u32);
    void (*BufferData)(u32, intptr_t, const void *, u32);
    void (*VertexAttribPointer)(u32, i32, u32, u8, i32, const void *);
    void (*EnableVertexAttribArray)(u32);
    void (*DrawArrays)(u32, i32, i32);
    void (*ReadPixels)(i32, i32, i32, i32, u32, u32, void *);
    void (*PixelStorei)(u32, i32);
    u32 (*GetError)(void);
} sa_gl;

static const char *const k_sa_names[] = {
    "glGenTextures", "glDeleteTextures", "glBindTexture", "glTexImage3D", "glTexStorage3D", "glTexImage2D", "glTexParameteri", "glGenFramebuffers",
    "glDeleteFramebuffers", "glBindFramebuffer", "glFramebufferTextureLayer", "glFramebufferTexture2D", "glCheckFramebufferStatus", "glDrawBuffers",
    "glClearDepthf", "glClearColor", "glClear", "glEnable", "glDisable", "glDepthFunc", "glDepthMask", "glViewport", "glCreateShader", "glShaderSource",
    "glCompileShader", "glCreateProgram", "glAttachShader", "glBindAttribLocation", "glLinkProgram", "glGetProgramiv", "glGetProgramInfoLog",
    "glUseProgram", "glDeleteProgram", "glDeleteShader", "glGetUniformLocation", "glUniform1f", "glUniform1i", "glActiveTexture", "glGenBuffers",
    "glDeleteBuffers", "glBindBuffer", "glBufferData", "glVertexAttribPointer", "glEnableVertexAttribArray", "glDrawArrays", "glReadPixels",
    "glPixelStorei", "glGetError",
};

/* A line of mg_egl_draw_checks', said in the run. */
static void sa_said(void *user, const char *line) { gl1_say((gl1_run *)user, "  %s", line); }

/* A program of OpenGL ES 3.00 from its two shaders, the attribute "p" at 0; 0 where it does not link (its log said). */
static u32 sa_program(gl1_run *r, const sa_gl *g, const char *vs, const char *fs)
{
    u32 v = g->CreateShader(0x8B31), f = g->CreateShader(0x8B30), p;
    i32 linked = 0;
    char log[400] = "";
    g->ShaderSource(v, 1, &vs, NULL);
    g->ShaderSource(f, 1, &fs, NULL);
    g->CompileShader(v);
    g->CompileShader(f);
    p = g->CreateProgram();
    g->AttachShader(p, v);
    g->AttachShader(p, f);
    g->BindAttribLocation(p, 0, "p");
    g->LinkProgram(p);
    g->GetProgramiv(p, 0x8B82, &linked);
    g->DeleteShader(v);
    g->DeleteShader(f);
    if (linked) return p;
    g->GetProgramInfoLog(p, (i32)sizeof(log), NULL, log);
    gl1_say(r, "  a program did not link: %s", log);
    g->DeleteProgram(p);
    return 0;
}

/* A quad over x from x0 to x1, the whole height, drawn with the program in use (the attribute at 0). */
static void sa_quad(const sa_gl *g, u32 buffer, float x0, float x1)
{
    const float quad[12] = { x0, -1, x1, -1, x1, 1, x0, -1, x1, 1, x0, 1 };
    g->BindBuffer(0x8892, buffer);
    g->BufferData(0x8892, (intptr_t)sizeof(quad), quad, 0x88E8);
    g->VertexAttribPointer(0, 2, 0x1406, 0, 0, NULL);
    g->EnableVertexAttribArray(0);
    g->DrawArrays(0x0004, 0, 6);
}

/*
 * A shadow map as World of Tanks Blitz's cascades have it (Materials/Shaders/shadow-mapping.slh: uniform sampler2DArrayShadow
 * dynamicShadowMap; tex2DarrayCmp), through the core's OpenGL ES layer over this PC's ANGLE: a depth 2D array of three
 * layers, 16x16, made with glTexImage3D and no pixels or with glTexStorage3D, in each depth format an app has
 * (DEPTH_COMPONENT16, 24, 32F, DEPTH24_STENCIL8); each layer attached alone to a framebuffer (glFramebufferTextureLayer)
 * and cleared to its own depth (0.2, 0.5, 0.8), the middle one's left half drawn nearer (0.3); then read through
 * texture(sampler2DArrayShadow, vec4(uv, layer, ref)) with GL_COMPARE_REF_TO_TEXTURE and GL_LEQUAL into a target of RGBA8:
 * 1 where ref <= the depth, 0 where not, layer by layer, left and right. The hangar's ground on the HP Elite x3 (0.1.0.836,
 * ANGLE) was black where the cascades reach.
 */
static void gl3_shadow_array(gl1_run *r, void *d, void *scenes_ctx, void *scenes_pb, bool level_9_3)
{
    typedef void *(*fn_create)(void *, void *, void *, const int *);
    typedef unsigned (*fn_make_current)(void *, void *, void *, void *);
    typedef unsigned (*fn_destroy)(void *, void *);
    static const struct { u32 internal, format, type, attachment; const char *name; } k_formats[] = {
        { 0x81A5, 0x1902, 0x1403, 0x8D00, "DEPTH_COMPONENT16" },
        { 0x81A6, 0x1902, 0x1405, 0x8D00, "DEPTH_COMPONENT24" },
        { 0x8CAC, 0x1902, 0x1406, 0x8D00, "DEPTH_COMPONENT32F" },
        { 0x88F0, 0x84F9, 0x84FA, 0x821A, "DEPTH24_STENCIL8" },
    };
    /* Each layer read at a reference, left and right: what the comparison gives (ref <= depth). */
    static const struct { int layer; float ref; int left, right; } k_reads[] = {
        { 0, 0.1f, 1, 1 }, { 0, 0.4f, 0, 0 }, { 1, 0.4f, 0, 1 }, { 1, 0.2f, 1, 1 }, { 2, 0.7f, 1, 1 }, { 2, 0.9f, 0, 0 },
    };
    static const char *const depth_vs = "#version 300 es\nin vec2 p; uniform float z; void main() { gl_Position = vec4(p, z, 1.0); }";
    static const char *const depth_fs = "#version 300 es\nprecision mediump float; out vec4 o; void main() { o = vec4(1.0); }";
    static const char *const read_vs = "#version 300 es\nin vec2 p; out vec2 uv; void main() { uv = p * 0.5 + 0.5; gl_Position = vec4(p, 0.0, 1.0); }";
    static const char *const read_fs = "#version 300 es\nprecision highp float; precision highp sampler2DArrayShadow;\n"
                                       "uniform sampler2DArrayShadow s; uniform float layer; uniform float ref; in vec2 uv; out vec4 o;\n"
                                       "void main() { float v = texture(s, vec4(uv, layer, ref)); o = vec4(v, v, v, 1.0); }";
    static const float k_clear[3] = { 0.2f, 0.5f, 0.8f };
    static const int es3[] = { 0x3098, 3, 0x3038 };
    fn_create create = (fn_create)mg_egl_host("eglCreateContext");
    fn_make_current make_current = (fn_make_current)mg_egl_host("eglMakeCurrent");
    fn_destroy destroy_context = (fn_destroy)mg_egl_host("eglDestroyContext");
    sa_gl g;
    void **slots = (void **)&g, *ctx = NULL;
    u32 depth_program = 0, read_program = 0, buffer = 0, target = 0, target_fbo = 0, e;
    size_t i;
    int k, way, layer, n;
    bool all = create && make_current && destroy_context;
    char what[300];
    snprintf(r->scene, sizeof(r->scene), "a shadow map's depth array");
    if (level_9_3) {
        gl1_say(r, "  (a depth 2D array read as sampler2DArrayShadow is OpenGL ES 3's: not at 9_3)");
        return;
    }
    memset(&g, 0, sizeof(g));
    for (i = 0; i < sizeof(k_sa_names) / sizeof(k_sa_names[0]); i++)
        if (!(slots[i] = mg_egl_resolve(k_sa_names[i]))) all = false;
    if (!all) {
        gl1_check(r, false, "a function of EGL's or OpenGL ES 3's is missing");
        return;
    }
    ctx = create(d, NULL, NULL, es3);
    gl1_check(r, ctx && make_current(d, NULL, NULL, ctx), "no context of OpenGL ES 3 made current on the app's display");
    if (!ctx) goto back;
    /* The probe's own checks first (mg_egl_draw_checks, on ANGLE as it is): what it says on a phone must be right here. */
    n = mg_egl_draw_checks(sa_said, r);
    snprintf(what, sizeof(what), "the probe's draw checks found %d wrong on this PC's ANGLE (16-bit textures, a shadow map's depth array)", n);
    gl1_check(r, n == 0, what);
    depth_program = sa_program(r, &g, depth_vs, depth_fs);
    read_program = sa_program(r, &g, read_vs, read_fs);
    gl1_check(r, depth_program && read_program, "the programs (one writing depth, one reading a sampler2DArrayShadow) did not link");
    if (!depth_program || !read_program) goto done;
    g.GenBuffers(1, &buffer);
    /* The target the comparisons are drawn into. */
    g.GenTextures(1, &target);
    g.BindTexture(0x0DE1, target);
    g.TexImage2D(0x0DE1, 0, 0x8058, 16, 16, 0, 0x1908, 0x1401, NULL);
    g.GenFramebuffers(1, &target_fbo);
    while (g.GetError()) {}
    for (k = 0; k < (int)(sizeof(k_formats) / sizeof(k_formats[0])); k++)
        for (way = 0; way < 2; way++) {
            u32 tex = 0, fbos[3] = { 0, 0, 0 }, status[3] = { 0, 0, 0 }, made;
            int wrong = 0;
            char got[64] = "";
            g.GenTextures(1, &tex);
            g.BindTexture(0x8C1A, tex);
            if (way) g.TexStorage3D(0x8C1A, 1, k_formats[k].internal, 16, 16, 3);
            else g.TexImage3D(0x8C1A, 0, (i32)k_formats[k].internal, 16, 16, 3, 0, k_formats[k].format, k_formats[k].type, NULL);
            g.TexParameteri(0x8C1A, 0x2801, 0x2601);                    /* MIN_FILTER LINEAR: PCF, as the game's sampler */
            g.TexParameteri(0x8C1A, 0x2800, 0x2601);
            g.TexParameteri(0x8C1A, 0x2802, 0x812F);
            g.TexParameteri(0x8C1A, 0x2803, 0x812F);
            g.TexParameteri(0x8C1A, 0x884C, 0x884E);                    /* COMPARE_MODE: COMPARE_REF_TO_TEXTURE */
            g.TexParameteri(0x8C1A, 0x884D, 0x0203);                    /* COMPARE_FUNC: LEQUAL */
            made = g.GetError();
            /* Each layer its own depth; the middle one's left half nearer. */
            g.GenFramebuffers(3, fbos);
            for (layer = 0; layer < 3; layer++) {
                static const u32 none = 0;
                g.BindFramebuffer(0x8D40, fbos[layer]);
                g.FramebufferTextureLayer(0x8D40, k_formats[k].attachment, tex, 0, layer);
                g.DrawBuffers(1, &none);
                status[layer] = g.CheckFramebufferStatus(0x8D40);
                g.Viewport(0, 0, 16, 16);
                g.DepthMask(1);
                g.ClearDepthf(k_clear[layer]);
                g.Clear(0x0100 | (k_formats[k].attachment == 0x821A ? 0x0400 : 0));
                if (layer == 1) {
                    g.Enable(0x0B71);
                    g.DepthFunc(0x0201);                                /* LESS */
                    g.UseProgram(depth_program);
                    g.Uniform1f(g.GetUniformLocation(depth_program, "z"), -0.4f);   /* window depth 0.3 */
                    sa_quad(&g, buffer, -1.0f, 0.0f);
                    g.Disable(0x0B71);
                }
            }
            /* Read through the comparison, layer by layer, left and right. */
            g.BindFramebuffer(0x8D40, target_fbo);
            g.FramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, target, 0);
            g.UseProgram(read_program);
            g.ActiveTexture(0x84C0);
            g.BindTexture(0x8C1A, tex);
            g.Uniform1i(g.GetUniformLocation(read_program, "s"), 0);
            for (n = 0; n < (int)(sizeof(k_reads) / sizeof(k_reads[0])); n++) {
                u8 left[4] = { 7, 7, 7, 7 }, right[4] = { 7, 7, 7, 7 };
                g.Viewport(0, 0, 16, 16);
                g.ClearColor(0.5f, 0.5f, 0.5f, 1.0f);
                g.Clear(0x4000);
                g.Uniform1f(g.GetUniformLocation(read_program, "layer"), (float)k_reads[n].layer);
                g.Uniform1f(g.GetUniformLocation(read_program, "ref"), k_reads[n].ref);
                sa_quad(&g, buffer, -1.0f, 1.0f);
                g.PixelStorei(0x0D05, 1);
                g.ReadPixels(3, 8, 1, 1, 0x1908, 0x1401, left);
                g.ReadPixels(12, 8, 1, 1, 0x1908, 0x1401, right);
                if (left[0] != (k_reads[n].left ? 255 : 0) || right[0] != (k_reads[n].right ? 255 : 0)) wrong++;
                snprintf(got + strlen(got), sizeof(got) - strlen(got), "%s%02x/%02x", n ? " " : "", left[0], right[0]);
            }
            e = g.GetError();
            gl1_say(r, "  %s by %s: made 0x%x, layers %s %x %x %x; read (layer 0, 0, 1, 1, 2, 2; left/right) %s; glGetError 0x%x", k_formats[k].name,
                    way ? "glTexStorage3D" : "glTexImage3D", (unsigned)made, status[0] == 0x8CD5 && status[1] == 0x8CD5 && status[2] == 0x8CD5 ? "complete" : "NOT complete",
                    (unsigned)status[0], (unsigned)status[1], (unsigned)status[2], got, (unsigned)e);
            snprintf(what, sizeof(what), "a %s depth array made by %s: layers not complete, or its comparisons read wrong (%s), or GL error 0x%x",
                     k_formats[k].name, way ? "glTexStorage3D" : "glTexImage3D", got, (unsigned)e);
            gl1_check(r, made == 0 && status[0] == 0x8CD5 && status[1] == 0x8CD5 && status[2] == 0x8CD5 && !wrong && e == 0, what);
            g.BindFramebuffer(0x8D40, 0);
            g.DeleteFramebuffers(3, fbos);
            g.DeleteTextures(1, &tex);
            while (g.GetError()) {}
        }
done:
    if (target_fbo) g.DeleteFramebuffers(1, &target_fbo);
    if (target) g.DeleteTextures(1, &target);
    if (buffer) g.DeleteBuffers(1, &buffer);
    if (depth_program) g.DeleteProgram(depth_program);
    if (read_program) g.DeleteProgram(read_program);
    while (g.GetError()) {}
back:
    make_current(d, NULL, NULL, NULL);
    if (ctx) destroy_context(d, ctx);
    make_current(d, scenes_pb, scenes_pb, scenes_ctx);
}

/* ------------------------------------------------ ANGLE's translated shaders kept (cacheCompiledShader) */

typedef struct sc_gl {
    u32 (*CreateShader)(u32);
    void (*ShaderSource)(u32, i32, const char *const *, const i32 *);
    void (*CompileShader)(u32);
    void (*GetShaderiv)(u32, u32, i32 *);
    void (*GetShaderInfoLog)(u32, i32, i32 *, char *);
    u32 (*CreateProgram)(void);
    void (*AttachShader)(u32, u32);
    void (*BindAttribLocation)(u32, u32, const char *);
    void (*LinkProgram)(u32);
    void (*GetProgramiv)(u32, u32, i32 *);
    void (*GetProgramInfoLog)(u32, i32, i32 *, char *);
    void (*UseProgram)(u32);
    void (*DeleteProgram)(u32);
    void (*DeleteShader)(u32);
    i32 (*GetUniformLocation)(u32, const char *);
    void (*Uniform1f)(i32, float);
    void (*Uniform1i)(i32, i32);
    void (*Uniform4fv)(i32, i32, const float *);
    void (*UniformMatrix2fv)(i32, i32, u8, const float *);
    void (*GenTextures)(i32, u32 *);
    void (*DeleteTextures)(i32, const u32 *);
    void (*BindTexture)(u32, u32);
    void (*TexImage2D)(u32, i32, i32, i32, i32, i32, u32, u32, const void *);
    void (*TexParameteri)(u32, u32, i32);
    void (*ActiveTexture)(u32);
    void (*GenFramebuffers)(i32, u32 *);
    void (*DeleteFramebuffers)(i32, const u32 *);
    void (*BindFramebuffer)(u32, u32);
    void (*FramebufferTexture2D)(u32, u32, u32, u32, i32);
    void (*GenBuffers)(i32, u32 *);
    void (*DeleteBuffers)(i32, const u32 *);
    void (*BindBuffer)(u32, u32);
    void (*BufferData)(u32, intptr_t, const void *, u32);
    void (*VertexAttribPointer)(u32, i32, u32, u8, i32, const void *);
    void (*EnableVertexAttribArray)(u32);
    void (*DisableVertexAttribArray)(u32);
    void (*DrawArrays)(u32, i32, i32);
    void (*Viewport)(i32, i32, i32, i32);
    void (*ClearColor)(float, float, float, float);
    void (*Clear)(u32);
    void (*ReadPixels)(i32, i32, i32, i32, u32, u32, void *);
    void (*PixelStorei)(u32, i32);
    u32 (*GetError)(void);
    /* OpenGL ES 3's: uniform blocks (not at 9_3) */
    u32 (*GetUniformBlockIndex)(u32, const char *);
    void (*UniformBlockBinding)(u32, u32, u32);
    void (*BindBufferBase)(u32, u32, u32);
} sc_gl;

static const char *const k_sc_names[] = {
    "glCreateShader", "glShaderSource", "glCompileShader", "glGetShaderiv", "glGetShaderInfoLog", "glCreateProgram", "glAttachShader",
    "glBindAttribLocation", "glLinkProgram", "glGetProgramiv", "glGetProgramInfoLog", "glUseProgram", "glDeleteProgram", "glDeleteShader",
    "glGetUniformLocation", "glUniform1f", "glUniform1i", "glUniform4fv", "glUniformMatrix2fv", "glGenTextures", "glDeleteTextures",
    "glBindTexture", "glTexImage2D", "glTexParameteri", "glActiveTexture", "glGenFramebuffers", "glDeleteFramebuffers", "glBindFramebuffer",
    "glFramebufferTexture2D", "glGenBuffers", "glDeleteBuffers", "glBindBuffer", "glBufferData", "glVertexAttribPointer",
    "glEnableVertexAttribArray", "glDisableVertexAttribArray", "glDrawArrays", "glViewport", "glClearColor", "glClear", "glReadPixels",
    "glPixelStorei", "glGetError", "glGetUniformBlockIndex", "glUniformBlockBinding", "glBindBufferBase",
};

/*
 * The shaders: of OpenGL ES 2 (at either level), a vertex shader that scales and moves a quad by a mat2 and a vec4, and a
 * fragment shader that reads two textures on swapped units and mixes them by an array of three vec4s and a float -- each
 * uniform in a Direct3D register of its own, which the translation tells (CompiledShaderStateD3D's uniformRegisterMap) and a
 * shader loaded from the cache must know again; and of OpenGL ES 3 (not at 9_3), two uniform blocks, whose registers it
 * tells too (uniformBlockRegisterMap). Their texts are this test's own, found in no other test's cache.
 */
static const char *const k_sc_vs2 = "attribute vec2 p; uniform mat2 turn; uniform vec4 shift; varying vec2 uv;\n"
                                    "void main() { uv = p * 0.5 + 0.5; gl_Position = vec4(turn * p + shift.xy, 0.0, 1.0); } // shader-cache";
static const char *const k_sc_fs2 = "precision mediump float; uniform sampler2D tex; uniform sampler2D tex2; uniform vec4 tint[3]; uniform float pick;\n"
                                    "varying vec2 uv;\n"
                                    "void main() { gl_FragColor = texture2D(tex, uv) * tint[1] + texture2D(tex2, uv) * tint[2] * pick + tint[0]; }";
static const char *const k_sc_vs3 = "#version 300 es\nin vec2 p; layout(std140) uniform Place { vec4 shift; vec4 scale; };\n"
                                    "void main() { gl_Position = vec4(p * scale.xy + shift.xy, 0.0, 1.0); } // shader-cache";
static const char *const k_sc_fs3 = "#version 300 es\nprecision mediump float; layout(std140) uniform Paint { vec4 color; vec4 extra; }; out vec4 o;\n"
                                    "void main() { o = color + extra; }";

/* What a round of contexts saw of the cache: entries found at its shaders' compiles and its programs' links, and not. */
typedef struct sc_seen {
    int compile_found, compile_missed, link_found, link_missed, kept;
    bool drawn;                        /* both pictures right */
} sc_seen;

/* Two shaders compiled (and their compile resolved: what ANGLE translated is kept then) and linked with "p" at `location`. */
static u32 sc_program(gl1_run *r, const sc_gl *g, const char *vs_text, const char *fs_text, u32 location, sc_seen *seen)
{
    u32 vs = g->CreateShader(0x8B31), fs = g->CreateShader(0x8B30), p;
    i32 ok_v = 0, ok_f = 0, linked = 0;
    int f0, m0, f1, m1, f2, m2;
    char log[400] = "";
    g->ShaderSource(vs, 1, &vs_text, NULL);
    g->ShaderSource(fs, 1, &fs_text, NULL);
    mg_egl_blob_counts(&f0, &m0, NULL);
    g->CompileShader(vs);
    g->CompileShader(fs);
    mg_egl_blob_counts(&f1, &m1, NULL);
    g->GetShaderiv(vs, 0x8B81, &ok_v);
    g->GetShaderiv(fs, 0x8B81, &ok_f);
    if (!ok_v || !ok_f) {
        g->GetShaderInfoLog(ok_v ? fs : vs, (i32)sizeof(log), NULL, log);
        gl1_say(r, "  a shader did not compile: %s", log);
    }
    p = g->CreateProgram();
    g->AttachShader(p, vs);
    g->AttachShader(p, fs);
    g->BindAttribLocation(p, location, "p");
    g->LinkProgram(p);
    g->GetProgramiv(p, 0x8B82, &linked);
    mg_egl_blob_counts(&f2, &m2, NULL);
    g->DeleteShader(vs);
    g->DeleteShader(fs);
    seen->compile_found += f1 - f0;
    seen->compile_missed += m1 - m0;
    seen->link_found += f2 - f1;
    seen->link_missed += m2 - m1;
    if (linked) return p;
    g->GetProgramInfoLog(p, (i32)sizeof(log), NULL, log);
    gl1_say(r, "  a program did not link: %s", log);
    g->DeleteProgram(p);
    return 0;
}

static bool sc_near(const u8 *got, const u8 *want)
{
    int i;
    for (i = 0; i < 4; i++)
        if (got[i] + 3 < want[i] || got[i] > want[i] + 3) return false;
    return true;
}

/*
 * A context of its own (OpenGL ES 3, 2 at 9_3) on the app's display, surfaceless, drawing into a 16x16 texture: the
 * programs made with "p" at `location` -- another location is another program for ANGLE's cache, of the same shaders --
 * the quad of OpenGL ES 2's in the upper right quarter, OpenGL ES 3's in the lower left, each pixel's colour checked.
 */
static void sc_round(gl1_run *r, const sc_gl *g, void *d, bool level_9_3, u32 location, const char *name, sc_seen *seen)
{
    typedef void *(*fn_create)(void *, void *, void *, const int *);
    typedef unsigned (*fn_make_current)(void *, void *, void *, void *);
    typedef unsigned (*fn_destroy)(void *, void *);
    static const int es3[] = { 0x3098, 3, 0x3038 }, es2[] = { 0x3098, 2, 0x3038 };
    static const float quad[12] = { -1, -1, 1, -1, 1, 1, -1, -1, 1, 1, -1, 1 };
    static const u8 texel_a[4] = { 200, 100, 40, 255 }, texel_b[4] = { 0, 0, 200, 255 };
    static const float turn[4] = { 0.5f, 0, 0, 0.5f }, shift[4] = { 0.5f, 0.5f, 0, 0 };
    static const float tint[12] = { 0, 0.2f, 0, 0.5f, 1, 0.5f, 0, 0, 0, 1, 0.5f, 0.5f };
    static const float place[8] = { -0.5f, -0.5f, 0, 0, 0.5f, 0.5f, 0, 0 }, paint[8] = { 0.2f, 0.4f, 0, 1, 0.2f, 0, 0.6f, 0 };
    /* tex (unit 1) * tint[1] + tex2 (unit 0) * tint[2] * 1 + tint[0]; color + extra; the clear colour. */
    static const u8 want2[4] = { 200, 101, 100, 255 }, want3[4] = { 102, 102, 153, 255 }, clear[4] = { 0, 0, 64, 255 };
    fn_create create = (fn_create)mg_egl_host("eglCreateContext");
    fn_make_current make_current = (fn_make_current)mg_egl_host("eglMakeCurrent");
    fn_destroy destroy_context = (fn_destroy)mg_egl_host("eglDestroyContext");
    void *ctx;
    u32 p2 = 0, p3 = 0, tex[3] = { 0, 0, 0 }, fbo = 0, buffers[3] = { 0, 0, 0 }, e;
    u8 upper_right[4] = { 0, 0, 0, 0 }, lower_left[4] = { 0, 0, 0, 0 }, upper_left[4] = { 0, 0, 0, 0 };
    int k0, k1;
    bool right;
    char what[300];
    mg_egl_blob_counts(NULL, NULL, &k0);
    ctx = create(d, NULL, NULL, level_9_3 ? es2 : es3);
    snprintf(what, sizeof(what), "%s: no context of OpenGL ES %d made current on the app's display", name, level_9_3 ? 2 : 3);
    gl1_check(r, ctx && make_current(d, NULL, NULL, ctx), what);
    if (!ctx) return;
    while (g->GetError()) {}
    g->GenTextures(3, tex);
    g->BindTexture(0x0DE1, tex[0]);
    g->TexImage2D(0x0DE1, 0, 0x1908, 16, 16, 0, 0x1908, 0x1401, NULL);
    g->GenFramebuffers(1, &fbo);
    g->BindFramebuffer(0x8D40, fbo);
    g->FramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, tex[0], 0);
    for (e = 0; e < 2; e++) {
        g->ActiveTexture(0x84C0 + (e ? 0 : 1));                        /* tex on unit 1, tex2 on unit 0 */
        g->BindTexture(0x0DE1, tex[1 + e]);
        g->TexImage2D(0x0DE1, 0, 0x1908, 1, 1, 0, 0x1908, 0x1401, e ? texel_b : texel_a);
        g->TexParameteri(0x0DE1, 0x2801, 0x2600);
        g->TexParameteri(0x0DE1, 0x2800, 0x2600);
    }
    g->Viewport(0, 0, 16, 16);
    g->ClearColor(0, 0, 64 / 255.0f, 1);
    g->Clear(0x4000);
    g->GenBuffers(3, buffers);
    g->BindBuffer(0x8892, buffers[0]);
    g->BufferData(0x8892, (intptr_t)sizeof(quad), quad, 0x88E4);
    g->VertexAttribPointer(location, 2, 0x1406, 0, 0, NULL);
    g->EnableVertexAttribArray(location);
    p2 = sc_program(r, g, k_sc_vs2, k_sc_fs2, location, seen);
    if (p2) {
        g->UseProgram(p2);
        g->UniformMatrix2fv(g->GetUniformLocation(p2, "turn"), 1, 0, turn);
        g->Uniform4fv(g->GetUniformLocation(p2, "shift"), 1, shift);
        g->Uniform4fv(g->GetUniformLocation(p2, "tint"), 3, tint);
        g->Uniform1f(g->GetUniformLocation(p2, "pick"), 1.0f);
        g->Uniform1i(g->GetUniformLocation(p2, "tex"), 1);
        g->Uniform1i(g->GetUniformLocation(p2, "tex2"), 0);
        g->DrawArrays(0x0004, 0, 6);
    }
    if (!level_9_3) {
        p3 = sc_program(r, g, k_sc_vs3, k_sc_fs3, location, seen);
        if (p3) {
            g->UseProgram(p3);
            g->UniformBlockBinding(p3, g->GetUniformBlockIndex(p3, "Place"), 0);
            g->UniformBlockBinding(p3, g->GetUniformBlockIndex(p3, "Paint"), 1);
            g->BindBuffer(0x8A11, buffers[1]);
            g->BufferData(0x8A11, (intptr_t)sizeof(place), place, 0x88E4);
            g->BindBuffer(0x8A11, buffers[2]);
            g->BufferData(0x8A11, (intptr_t)sizeof(paint), paint, 0x88E4);
            g->BindBufferBase(0x8A11, 0, buffers[1]);
            g->BindBufferBase(0x8A11, 1, buffers[2]);
            g->DrawArrays(0x0004, 0, 6);
        }
    }
    g->PixelStorei(0x0D05, 1);
    g->ReadPixels(12, 12, 1, 1, 0x1908, 0x1401, upper_right);
    g->ReadPixels(3, 3, 1, 1, 0x1908, 0x1401, lower_left);
    g->ReadPixels(3, 12, 1, 1, 0x1908, 0x1401, upper_left);
    e = g->GetError();
    mg_egl_blob_counts(NULL, NULL, &k1);
    seen->kept += k1 - k0;
    right = p2 && (level_9_3 || p3) && e == 0 && sc_near(upper_right, want2) && sc_near(upper_left, clear)
            && (level_9_3 ? sc_near(lower_left, clear) : sc_near(lower_left, want3));
    seen->drawn = right;
    gl1_say(r, "  %s (\"p\" at %u): cache entries found at the compiles %d, not %d; at the links %d, not %d; kept %d; pixels "
            "%02x%02x%02x%02x (OpenGL ES 2's) %02x%02x%02x%02x (%s) %02x%02x%02x%02x (cleared); glGetError 0x%x", name, (unsigned)location,
            seen->compile_found, seen->compile_missed, seen->link_found, seen->link_missed, seen->kept, upper_right[0], upper_right[1],
            upper_right[2], upper_right[3], lower_left[0], lower_left[1], lower_left[2], lower_left[3], level_9_3 ? "cleared" : "OpenGL ES 3's",
            upper_left[0], upper_left[1], upper_left[2], upper_left[3], (unsigned)e);
    snprintf(what, sizeof(what), "%s: the programs did not draw the right pictures with their shaders %s", name,
             seen->compile_found ? "loaded from ANGLE's cache" : "translated");
    gl1_check(r, right, what);
    g->DisableVertexAttribArray(location);
    if (p2) g->DeleteProgram(p2);
    if (p3) g->DeleteProgram(p3);
    g->DeleteBuffers(3, buffers);
    g->BindFramebuffer(0x8D40, 0);
    g->DeleteFramebuffers(1, &fbo);
    g->DeleteTextures(3, tex);
    while (g->GetError()) {}
    make_current(d, NULL, NULL, NULL);
    destroy_context(d, ctx);
}

/* A value of ANGLE's (gzip) inflated into a buffer of the caller's to free; NULL where it is none. */
static u8 *sc_inflate(const u8 *value, u32 size, u32 *out_size)
{
    z_stream z;
    u8 *out = NULL;
    u32 room = 1u << 16;
    int got;
    for (;;) {
        u8 *bigger = (u8 *)realloc(out, room);
        if (!bigger) break;
        out = bigger;
        memset(&z, 0, sizeof(z));
        if (inflateInit2(&z, 16 + MAX_WBITS) != Z_OK) break;
        z.next_in = (Bytef *)value;
        z.avail_in = size;
        z.next_out = out;
        z.avail_out = room;
        got = inflate(&z, Z_FINISH);
        *out_size = (u32)z.total_out;
        inflateEnd(&z);
        if (got == Z_STREAM_END) return out;
        if (got != Z_BUF_ERROR || room >= (8u << 20)) break;
        room *= 2;
    }
    free(out);
    return NULL;
}

/* And deflated again as ANGLE does (gzip), into a buffer of the caller's to free. */
static u8 *sc_deflate(const u8 *data, u32 size, u32 *out_size)
{
    z_stream z;
    uLong room = compressBound(size) + 64;
    u8 *out = (u8 *)malloc(room);
    memset(&z, 0, sizeof(z));
    if (!out || deflateInit2(&z, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
        free(out);
        return NULL;
    }
    z.next_in = (Bytef *)data;
    z.avail_in = size;
    z.next_out = out;
    z.avail_out = (uInt)room;
    if (deflate(&z, Z_FINISH) != Z_STREAM_END) {
        deflateEnd(&z);
        free(out);
        return NULL;
    }
    *out_size = (u32)z.total_out;
    deflateEnd(&z);
    return out;
}

typedef struct sc_damage {
    const char *dir;
    int shaders, programs, kinds[4];
} sc_damage;

/*
 * Each entry of the cache folder damaged, as a stale or broken one would be: Megler's own file ("MGBC", the key's and the
 * value's sizes, the key, ANGLE's gzip value; ndk/mg_egl.c) kept whole, ANGLE's value changed. A shader's (its front end's
 * identifier "MGD1", angle/0009) in one of four ways, in turn: its Direct3D part cut short (the end of an older or a broken
 * write), that part of another version, the identifier of an ANGLE without angle/0009 (0x12345678, whose shaders lack the
 * Direct3D part: mg_egl.c's blob_unloadable leaves those out), or its gzip broken (a byte of the compressed data flipped:
 * the CRC finds it). A program's gzip broken so too.
 */
static MG_HOSTCB void sc_damage_one(const char *name, bool is_dir, void *user)
{
    sc_damage *dm = (sc_damage *)user;
    char path[700];
    size_t size = 0;
    u8 *file, *plain = NULL, *packed = NULL, *out;
    u32 ks, vs, plain_size = 0, packed_size = 0, i;
    size_t len = strlen(name);
    if (is_dir || len < 5 || strcmp(name + len - 5, ".blob")) return;
    snprintf(path, sizeof(path), "%s/%s", dm->dir, name);
    file = (u8 *)mg_file_read_all(path, &size);
    if (!file || size < 12 || memcmp(file, "MGBC", 4)) {
        free(file);
        return;
    }
    memcpy(&ks, file + 4, 4);
    memcpy(&vs, file + 8, 4);
    if (12ull + ks + vs != size || vs < 32 || !(plain = sc_inflate(file + 12 + ks, vs, &plain_size)) || plain_size < 16) {
        free(plain);
        free(file);
        return;
    }
    if (memcmp(plain, "MGD1", 4)) {
        /* A program: a byte in the middle of its compressed data. */
        file[12 + ks + vs / 2] ^= 0x5A;
        mg_file_write_all(path, file, size);
        dm->programs++;
    } else {
        int kind = dm->shaders % 4;
        u32 cut = plain_size;
        if (kind == 0) {
            cut = plain_size - 8;                                     /* the Direct3D part short of its end */
        } else if (kind == 1) {
            for (i = 4; i + 8 <= plain_size; i++)                     /* the Direct3D part's version, after its "MG3D" */
                if (!memcmp(plain + i, "MG3D", 4)) {
                    plain[i + 4] ^= 0x7F;
                    break;
                }
        } else if (kind == 2) {
            plain[0] = 0x78, plain[1] = 0x56, plain[2] = 0x34, plain[3] = 0x12;
        }
        if (kind == 3) {
            file[12 + ks + vs / 2] ^= 0x5A;
            mg_file_write_all(path, file, size);
        } else if ((packed = sc_deflate(plain, cut, &packed_size)) && (out = (u8 *)malloc(12 + ks + packed_size))) {
            memcpy(out, file, 12 + ks);
            memcpy(out + 8, &packed_size, 4);
            memcpy(out + 12 + ks, packed, packed_size);
            mg_file_write_all(path, out, 12 + ks + packed_size);
            free(out);
        }
        dm->kinds[kind]++;
        dm->shaders++;
    }
    free(packed);
    free(plain);
    free(file);
}

/*
 * ANGLE's translated shaders kept with its programs and loaded again (its cacheCompiledShader, which mg_egl.c asks for on
 * the app's display; angle/0009-d3d-shader-cache.patch, without which loading one ended the process at its first link: a
 * read at 0x14, CompiledShaderStateD3D::generateWorkarounds on null). A process each, into one scratch folder:
 *
 *   "shader-cache" (the folder new): context A translates the shaders and links the programs, none of them in the cache;
 *   context B, made after A is destroyed, compiles the same shaders -- each found there -- and links them with "p" at
 *   another location, a program not there: drawn right, from the shaders' Direct3D state as the cache gave it.
 *   "shader-cache-again" (a start after): A and B find every shader and program there, and draw right.
 *   "shader-cache-damaged": every entry damaged first (sc_damage_one); A must draw right, none of them taken (each shader
 *   and program made again and kept anew); then B and C find the shaders A kept, and C its program, and draw right.
 */
static void gl3_shader_cache(gl1_run *r, void *d, bool level_9_3, const char *mode)
{
    sc_gl g;
    sc_seen a, b, c;
    void **slots = (void **)&g;
    size_t i;
    bool all = true;
    int shaders = level_9_3 ? 2 : 4, programs = level_9_3 ? 1 : 2;
    char what[300];
    snprintf(r->scene, sizeof(r->scene), "translated shaders kept");
    memset(&g, 0, sizeof(g));
    memset(&a, 0, sizeof(a));
    memset(&b, 0, sizeof(b));
    memset(&c, 0, sizeof(c));
    /* (Every function OpenGL ES 2 has; OpenGL ES 3's three last, used above 9_3 alone.) */
    all = sizeof(k_sc_names) / sizeof(k_sc_names[0]) == sizeof(g) / sizeof(void *);
    for (i = 0; all && i < sizeof(k_sc_names) / sizeof(k_sc_names[0]); i++)
        if (!(slots[i] = mg_egl_resolve(k_sc_names[i])) && (level_9_3 ? i + 3 < sizeof(k_sc_names) / sizeof(k_sc_names[0]) : true)) all = false;
    if (!all) {
        gl1_check(r, false, "a function of EGL's or OpenGL ES's is missing");
        return;
    }
    gl1_say(r, "ANGLE's translated shaders kept (%s), at %s", mode, r->level);
    if (!strcmp(mode, "shader-cache-damaged")) {
        sc_damage dm;
        char dir[700];
        memset(&dm, 0, sizeof(dm));
        snprintf(dir, sizeof(dir), "%s/angle-cache", megler_data_dir());
        dm.dir = dir;
        mg_path_list(dir, sc_damage_one, &dm, NULL);
        gl1_say(r, "  damaged: %d shaders (%d cut short, %d of another version, %d without the Direct3D part, %d gzip broken), %d programs",
                dm.shaders, dm.kinds[0], dm.kinds[1], dm.kinds[2], dm.kinds[3], dm.programs);
        snprintf(what, sizeof(what), "the cache folder had not the entries of the runs before (%d shaders, %d programs; run "
                 "shader-cache and shader-cache-again first, into the same folder)", dm.shaders, dm.programs);
        gl1_check(r, dm.shaders >= shaders && dm.programs >= 2 * programs, what);
        sc_round(r, &g, d, level_9_3, 0, "A, every entry damaged", &a);
        snprintf(what, sizeof(what), "A: its shaders and programs, damaged in the cache, were not all made again and kept anew "
                 "(%d kept; %d wanted)", a.kept, shaders + programs);
        gl1_check(r, a.kept >= shaders + programs, what);
        sc_round(r, &g, d, level_9_3, 1, "B, after A kept them again", &b);
        gl1_check(r, b.compile_found == shaders && b.compile_missed == 0, "B: the shaders A kept again were not found in the cache");
        sc_round(r, &g, d, level_9_3, 1, "C, after B", &c);
        gl1_check(r, c.compile_found == shaders && c.compile_missed == 0 && c.link_found == programs && c.link_missed == 0,
                  "C: the shaders A kept again, or the programs B kept, were not found in the cache");
        return;
    }
    sc_round(r, &g, d, level_9_3, 0, "A", &a);
    sc_round(r, &g, d, level_9_3, 1, "B, after A", &b);
    if (!strcmp(mode, "shader-cache-again")) {
        gl1_check(r, a.compile_found == shaders && a.compile_missed == 0 && a.link_found == programs && a.link_missed == 0,
                  "A: at a start after, its shaders and programs were not all found in the cache");
        gl1_check(r, b.compile_found == shaders && b.compile_missed == 0 && b.link_found == programs && b.link_missed == 0,
                  "B: at a start after, its shaders and programs were not all found in the cache");
    } else {
        gl1_check(r, a.compile_found == 0 && a.compile_missed == shaders && a.link_missed == programs,
                  "A: the cache was not empty at the start (rm -rf the folder first), or its shaders were not looked for there "
                  "(cacheCompiledShader not asked for?)");
        gl1_check(r, a.kept >= shaders + programs, "A: its shaders and programs were not all kept");
        gl1_check(r, b.compile_found == shaders && b.compile_missed == 0, "B: the shaders A translated were not found in the cache");
        gl1_check(r, b.link_found == 0 && b.link_missed == programs, "B: its programs (\"p\" elsewhere) were found in the cache");
    }
}

/* ------------------------------------------------ the flag trace-draws */

/* The core's log while gl3_trace_draws draws: its "gl: draw: " lines, kept (at most sixteen). */
static char g_td_lines[16][900];
static int g_td_count;

static void td_listen(int level, const char *line, void *user)
{
    (void)user;
    if (strstr(line, "gl: draw: ") && g_td_count < 16) mg_strlcpy(g_td_lines[g_td_count++], line, sizeof(g_td_lines[0]));
    if (g_oom_was) g_oom_was(level, line, g_oom_was_user);
}

static const char *td_line(const char *what)
{
    int i;
    for (i = 0; i < g_td_count; i++)
        if (strstr(g_td_lines[i], what)) return g_td_lines[i];
    return NULL;
}

/* A file dump-draws wrote: whether it is these bytes, taken away after. */
static bool td_file_is(const char *data, u32 program, const char *name, const void *want, size_t want_size)
{
    char path[700];
    size_t size = 0;
    u8 *got;
    bool same;
    snprintf(path, sizeof(path), "%s/draws/p%u-1/%s", data, (unsigned)program, name);
    got = mg_file_read_all(path, &size);
    same = got && size == want_size && !memcmp(got, want, size);
    free(got);
    mg_path_remove(path, NULL);
    return same;
}

/*
 * The flag trace-draws (mg_egl.c) through the core's OpenGL ES layer over this PC's ANGLE: a program with a vec4 array and a
 * sampler drawn once, and the lines its first draw gives: the array's values element by element, the texture on the
 * sampler's unit with its levels (three, from 4x4), filters and wraps; the call's arguments, the attribute's array, the
 * framebuffer and its colour attachment, and the depth and blending state, and that its samples passed. An instanced draw
 * off the target next: that no sample passed, and with the flag dump-draws its vertex buffer and its vertex shader's
 * texture written as they were given, what is bound left as it was. With a query of the app's own begun, none is asked
 * and the app's counts its draw. glDrawArrays given while the flag is away is ANGLE's.
 */
static void gl3_trace_draws(gl1_run *r, void *d, void *scenes_ctx, void *scenes_pb, bool level_9_3)
{
    typedef void *(*fn_create)(void *, void *, void *, const int *);
    typedef unsigned (*fn_make_current)(void *, void *, void *, void *);
    typedef unsigned (*fn_destroy)(void *, void *);
    typedef void (*fn_uniform4fv)(i32, i32, const float *);
    static const int es3[] = { 0x3098, 3, 0x3038 };
    static const char *const vs = "#version 300 es\nin vec2 p; void main() { gl_Position = vec4(p, 0.0, 1.0); }";
    static const char *const fs = "#version 300 es\nprecision mediump float; uniform vec4 u[2]; uniform sampler2D t; out vec4 o;\n"
                                  "void main() { o = u[0] + u[1] * texture(t, vec2(0.5)); }";
    static const float values[8] = { 0.25f, 0.5f, 0.75f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f };
    static const char *const vs2 = "#version 300 es\nin vec2 p; uniform sampler2D VertexTexture0;\n"
                                   "void main() { gl_Position = vec4(p + textureLod(VertexTexture0, vec2(0.5), 0.0).xy * 0.001, 0.0, 1.0); }";
    static const char *const fs2 = "#version 300 es\nprecision mediump float; out vec4 o; void main() { o = vec4(1.0); }";
    static const float off[12] = { 5, -1, 6, -1, 6, 1, 5, -1, 6, 1, 5, 1 };
    typedef void (*fn_instanced)(u32, i32, i32, i32);
    typedef void (*fn_names)(i32, u32 *);
    typedef void (*fn_begin)(u32, u32);
    typedef void (*fn_end)(u32);
    typedef void (*fn_result)(u32, u32, u32 *);
    typedef void (*fn_get)(u32, i32 *);
    fn_instanced instanced;
    fn_names gen_queries, del_queries;
    fn_begin begin_query;
    fn_end end_query;
    fn_result query_result;
    fn_get get_integerv;
    u8 texels[16 * 4];
    u32 program2 = 0, program3 = 0, query = 0, counted = 0;
    char dump_flag[600];
    i32 unit_now = 0, read_now = 0, pack_now = 0, copy_now = 0;
    fn_create create = (fn_create)mg_egl_host("eglCreateContext");
    fn_make_current make_current = (fn_make_current)mg_egl_host("eglMakeCurrent");
    fn_destroy destroy_context = (fn_destroy)mg_egl_host("eglDestroyContext");
    fn_uniform4fv uniform4fv;
    const char *data = megler_data_dir(), *line;
    char flags[600], flag[600], want[200];
    sa_gl g;
    void **slots = (void **)&g, *ctx = NULL, *wrapped;
    u32 program = 0, buffer = 0, tex = 0, target = 0, fbo = 0;
    size_t i;
    int l;
    bool all;
    FILE *f;
    snprintf(r->scene, sizeof(r->scene), "the flag trace-draws");
    if (level_9_3) {
        gl1_say(r, "  (the flag trace-draws is tried in a context of OpenGL ES 3.0: not at 9_3)");
        return;
    }
    if (!data || !*data) {
        gl1_say(r, "  (no data folder for the flag: not tried)");
        return;
    }
    snprintf(flags, sizeof(flags), "%s/flags", data);
    snprintf(flag, sizeof(flag), "%s/flags/trace-draws", data);
    mg_path_mkdirs(flags);
    f = fopen(flag, "w");
    if (f) fclose(f);
    snprintf(dump_flag, sizeof(dump_flag), "%s/flags/dump-draws", data);
    f = fopen(dump_flag, "w");
    if (f) fclose(f);
    for (i = 0; i < sizeof(texels); i++) texels[i] = (u8)(i * 3 + 1);
    mg_egl_dump_shaders_again();
    all = create && make_current && destroy_context;
    memset(&g, 0, sizeof(g));
    for (i = 0; i < sizeof(k_sa_names) / sizeof(k_sa_names[0]); i++)
        if (!(slots[i] = mg_egl_resolve(k_sa_names[i]))) all = false;
    uniform4fv = (fn_uniform4fv)mg_egl_resolve("glUniform4fv");
    instanced = (fn_instanced)mg_egl_resolve("glDrawArraysInstanced");
    gen_queries = (fn_names)mg_egl_resolve("glGenQueries");
    del_queries = (fn_names)mg_egl_resolve("glDeleteQueries");
    begin_query = (fn_begin)mg_egl_resolve("glBeginQuery");
    end_query = (fn_end)mg_egl_resolve("glEndQuery");
    query_result = (fn_result)mg_egl_resolve("glGetQueryObjectuiv");
    get_integerv = (fn_get)mg_egl_resolve("glGetIntegerv");
    wrapped = (void *)g.DrawArrays;
    if (!all || !uniform4fv || !instanced || !gen_queries || !del_queries || !begin_query || !end_query || !query_result || !get_integerv) {
        gl1_check(r, false, "a function of EGL's or OpenGL ES 3's is missing");
        goto away;
    }
    ctx = create(d, NULL, NULL, es3);
    gl1_check(r, ctx && make_current(d, NULL, NULL, ctx), "no context of OpenGL ES 3 made current on the app's display");
    if (!ctx) goto back;
    program = sa_program(r, &g, vs, fs);
    gl1_check(r, program != 0, "the program did not link");
    if (!program) goto done;
    g.GenTextures(1, &target);
    g.BindTexture(0x0DE1, target);
    g.TexImage2D(0x0DE1, 0, 0x8058, 8, 8, 0, 0x1908, 0x1401, NULL);
    g.GenFramebuffers(1, &fbo);
    g.BindFramebuffer(0x8D40, fbo);
    g.FramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, target, 0);
    g.ActiveTexture(0x84C1);
    g.GenTextures(1, &tex);
    g.BindTexture(0x0DE1, tex);
    for (l = 0; l < 3; l++) g.TexImage2D(0x0DE1, l, 0x1908, 4 >> l, 4 >> l, 0, 0x1908, 0x1401, texels);
    g.TexParameteri(0x0DE1, 0x2801, 0x2703);
    g.TexParameteri(0x0DE1, 0x2800, 0x2601);
    g.ActiveTexture(0x84C0);
    g.UseProgram(program);
    g.Uniform1i(g.GetUniformLocation(program, "t"), 1);
    uniform4fv(g.GetUniformLocation(program, "u"), 2, values);
    g.Viewport(0, 0, 8, 8);
    g.GenBuffers(1, &buffer);
    g_td_count = 0;
    mg_log_get_sink(&g_oom_was, &g_oom_was_user);
    mg_log_set_sink(td_listen, NULL);
    sa_quad(&g, buffer, -1.0f, 1.0f);
    mg_log_set_sink(g_oom_was, g_oom_was_user);
    for (l = 0; l < g_td_count; l++) gl1_say(r, "  %s", g_td_lines[l]);
    snprintf(want, sizeof(want), "gl: draw: program %u, its draw 1 (glDrawArrays): 2 uniforms", (unsigned)program);
    gl1_check(r, td_line(want) != NULL, "no line for the program's first draw, with its two uniforms");
    snprintf(want, sizeof(want), "gl: draw: program %u u[] (vec4): (0.25 0.5 0.75 1) (2 3 4 5)", (unsigned)program);
    gl1_check(r, td_line(want) != NULL, "no line with the vec4 array's values, element by element");
    snprintf(want, sizeof(want), "gl: draw: program %u t (sampler2D) = unit 1: texture #%u, ", (unsigned)program, (unsigned)tex);
    line = td_line(want);
    gl1_check(r, line != NULL, "no line with the texture on the sampler's unit");
    gl1_check(r, line && strstr(line, "min 0x2703 mag 0x2601") != NULL, "the texture's line does not have its filters");
    gl1_check(r, line && strstr(line, "3 levels from 4x4") != NULL, "the texture's line does not say its three levels from 4x4");
    snprintf(want, sizeof(want), "gl: draw: program %u call glDrawArrays: mode 0x4, first 0, 6 vertices", (unsigned)program);
    gl1_check(r, td_line(want) != NULL, "no line with the draw call's arguments");
    snprintf(want, sizeof(want), "gl: draw: program %u attribute p (type 0x8b50) at 0: an array of 2 of type 0x1406, stride 0, divisor 0, buffer #%u", (unsigned)program,
             (unsigned)buffer);
    gl1_check(r, td_line(want) != NULL, "no line with the attribute's array");
    snprintf(want, sizeof(want), "gl: draw: program %u framebuffer #%u; colour 0: texture #%u", (unsigned)program, (unsigned)fbo, (unsigned)target);
    line = td_line(want);
    gl1_check(r, line && strstr(line, "viewport 0,0 8x8") != NULL, "no line with the framebuffer, its colour attachment and the viewport");
    gl1_check(r, line && strstr(line, "; 0 bits of depth, 0 of stencil, depth cleared to 1;") != NULL, "the framebuffer's line does not say it has no depth or stencil");
    snprintf(want, sizeof(want), "gl: draw: program %u depth off", (unsigned)program);
    line = td_line(want);
    gl1_check(r, line && strstr(line, "; blend off ") != NULL && strstr(line, "colour mask 1111") != NULL, "no line with the depth, blending and colour mask");
    snprintf(want, sizeof(want), "gl: draw: program %u, its draw 1: samples passed", (unsigned)program);
    gl1_check(r, td_line(want) != NULL, "no line that the draw's samples passed");
    gl1_check(r, g.GetError() == 0, "the layer's queries left an error in the app's context");
    /* Instanced, off the target, its vertex shader reading the texture on unit 1; its buffers and that texture written. */
    program2 = sa_program(r, &g, vs2, fs2);
    program3 = sa_program(r, &g, vs, fs2);
    gl1_check(r, program2 && program3, "the second or the third program did not link");
    if (!program2 || !program3) goto done;
    g.UseProgram(program2);
    g.Uniform1i(g.GetUniformLocation(program2, "VertexTexture0"), 1);
    g.BindBuffer(0x8892, buffer);
    g.BufferData(0x8892, (intptr_t)sizeof(off), off, 0x88E8);
    g.PixelStorei(0x0D05, 2);
    while (g.GetError()) {}
    g_td_count = 0;
    mg_log_set_sink(td_listen, NULL);
    instanced(0x0004, 0, 6, 3);
    mg_log_set_sink(g_oom_was, g_oom_was_user);
    for (l = 0; l < g_td_count; l++) gl1_say(r, "  %s", g_td_lines[l]);
    snprintf(want, sizeof(want), "gl: draw: program %u, its draw 1: NO sample passed", (unsigned)program2);
    gl1_check(r, td_line(want) != NULL, "no line that no sample of a draw off the target passed");
    snprintf(want, sizeof(want), "buffer-%u.bin", (unsigned)buffer);
    gl1_check(r, td_file_is(data, program2, want, off, sizeof(off)), "dump-draws did not write the vertex buffer as it was given");
    gl1_check(r, td_file_is(data, program2, "texture-1-0-4x4.rgba", texels, 64) && td_file_is(data, program2, "texture-1-1-2x2.rgba", texels, 16) &&
                     td_file_is(data, program2, "texture-1-2-1x1.rgba", texels, 4),
              "dump-draws did not write the three levels of the vertex shader's texture as they were given");
    get_integerv(0x84E0, &unit_now);
    get_integerv(0x8CAA, &read_now);
    get_integerv(0x0D05, &pack_now);
    get_integerv(0x8F36, &copy_now);
    gl1_check(r, unit_now == 0x84C0 && read_now == (i32)fbo && pack_now == 2 && copy_now == 0, "dump-draws left something else bound, or another pack alignment");
    gl1_check(r, g.GetError() == 0, "dump-draws left an error in the app's context");
    /* A query of the app's own begun: left to the app, which hears of its draw. */
    g.UseProgram(program3);
    gen_queries(1, &query);
    begin_query(0x8C2F, query);
    g_td_count = 0;
    mg_log_set_sink(td_listen, NULL);
    sa_quad(&g, buffer, -1.0f, 1.0f);
    mg_log_set_sink(g_oom_was, g_oom_was_user);
    end_query(0x8C2F);
    query_result(query, 0x8866, &counted);
    gl1_check(r, td_line("sample") == NULL || strstr(td_line("sample"), "sampler") != NULL, "a query was asked while the app had its own begun");
    gl1_check(r, counted != 0 && g.GetError() == 0, "the app's own query did not count its draw, or an error was left");
    del_queries(1, &query);
done:
    if (program2) g.DeleteProgram(program2);
    if (program3) g.DeleteProgram(program3);
    if (buffer) g.DeleteBuffers(1, &buffer);
    if (tex) g.DeleteTextures(1, &tex);
    if (fbo) g.DeleteFramebuffers(1, &fbo);
    if (target) g.DeleteTextures(1, &target);
    if (program) g.DeleteProgram(program);
back:
    make_current(d, NULL, NULL, NULL);
    if (ctx) destroy_context(d, ctx);
    make_current(d, scenes_pb, scenes_pb, scenes_ctx);
away:
    mg_path_remove(flag, NULL);
    mg_path_remove(dump_flag, NULL);
    mg_egl_dump_shaders_again();
    gl1_check(r, mg_egl_resolve("glDrawArrays") != wrapped, "glDrawArrays given with the flag away is still the traced one");
}

/* ------------------------------------------------ the probe's cube checks */

/* The lines mg_egl_cube_checks says (at most forty), each said in the run too. */
static char g_cc_lines[40][400];
static int g_cc_count;

static void cc_said(void *user, const char *line)
{
    gl1_say((gl1_run *)user, "  %s", line);
    if (g_cc_count < 40) mg_strlcpy(g_cc_lines[g_cc_count++], line, sizeof(g_cc_lines[0]));
}

static const char *cc_line(const char *what)
{
    int i;
    for (i = 0; i < g_cc_count; i++)
        if (strstr(g_cc_lines[i], what)) return g_cc_lines[i];
    return NULL;
}

/*
 * The probe's cube checks (mg_egl.c, mg_egl_cube_checks: the flag probe-cube on a phone, where Subway Surfers' reflective
 * trains hung the HP Elite x3's Adreno) on this PC's ANGLE, which no draw of theirs hangs, with a program of the game's
 * names given in the data folder's probe-cube\ (a shader of this test's, not the game's): every check drawn, the four with
 * the given program among them; the one loaded from its binary drawing as the one linked, and the one with the cube's read
 * taken out otherwise.
 */
static void gl3_cube_given(gl1_run *r, void *d, void *scenes_ctx, void *scenes_pb, bool level_9_3)
{
    typedef void *(*fn_create)(void *, void *, void *, const int *);
    typedef unsigned (*fn_make_current)(void *, void *, void *, void *);
    typedef unsigned (*fn_destroy)(void *, void *);
    static const int es3[] = { 0x3098, 3, 0x3038 };
    static const char vs[] =
        "#version 300 es\n"
        "uniform vec3 _WorldSpaceCameraPos;\nuniform vec4 hlslcc_mtx4x4unity_MatrixVP[4];\nuniform vec3 _RefDir;\n"
        "in highp vec4 in_POSITION0;\nin highp vec4 in_TEXCOORD0;\nout highp vec3 vs_TEXCOORD0;\nout mediump vec3 vs_TEXCOORD1;\n"
        "void main()\n{\n"
        "    gl_Position = hlslcc_mtx4x4unity_MatrixVP[0] * in_POSITION0.x + hlslcc_mtx4x4unity_MatrixVP[1] * in_POSITION0.y +\n"
        "                  hlslcc_mtx4x4unity_MatrixVP[2] * in_POSITION0.z + hlslcc_mtx4x4unity_MatrixVP[3];\n"
        "    vs_TEXCOORD0 = vec3(in_TEXCOORD0.xy, 1.0);\n"
        "    vec3 o = in_POSITION0.xyz - _WorldSpaceCameraPos;\n"
        "    vs_TEXCOORD1 = o - 2.0 * dot(o, _RefDir) * _RefDir;\n"
        "}\n";
    static const char fs[] =
        "#version 300 es\nprecision highp float;\n"
        "uniform mediump vec4 _RefColor;\nuniform mediump sampler2D _MainTex;\nuniform mediump samplerCube _RefCube;\n"
        "in highp vec3 vs_TEXCOORD0;\nin mediump vec3 vs_TEXCOORD1;\nlayout(location = 0) out mediump vec4 SV_Target0;\n"
        "void main()\n{\n"
        "    mediump vec4 r = texture(_RefCube, vs_TEXCOORD1.xyz) * _RefColor;\n"
        "    mediump vec4 t = texture(_MainTex, vs_TEXCOORD0.xy);\n"
        "    SV_Target0 = vec4(r.xyz * 0.75 + t.xyz * 0.25, 1.0);\n"
        "}\n";
    fn_create create = (fn_create)mg_egl_host("eglCreateContext");
    fn_make_current make_current = (fn_make_current)mg_egl_host("eglMakeCurrent");
    fn_destroy destroy_context = (fn_destroy)mg_egl_host("eglDestroyContext");
    const char *data = megler_data_dir(), *given, *binary, *nocube;
    char dir[600], vs_path[700], fs_path[700];
    void *ctx = NULL;
    int drawn;
    snprintf(r->scene, sizeof(r->scene), "the probe's cube checks");
    if (level_9_3) {
        gl1_say(r, "  (the cube checks are drawn in a context of OpenGL ES 3.0: not at 9_3)");
        return;
    }
    if (!data || !*data || !create || !make_current || !destroy_context) {
        gl1_say(r, "  (no data folder for the given shaders, or no EGL: not tried)");
        return;
    }
    snprintf(dir, sizeof(dir), "%s/probe-cube", data);
    snprintf(vs_path, sizeof(vs_path), "%s/vs.glsl", dir);
    snprintf(fs_path, sizeof(fs_path), "%s/fs.glsl", dir);
    mg_path_mkdirs(dir);
    if (!mg_file_write_all(vs_path, vs, strlen(vs)) || !mg_file_write_all(fs_path, fs, strlen(fs))) {
        gl1_check(r, false, "the given shaders could not be written into the data folder's probe-cube");
        return;
    }
    ctx = create(d, NULL, NULL, es3);
    gl1_check(r, ctx && make_current(d, NULL, NULL, ctx), "no context of OpenGL ES 3 made current on the app's display");
    if (ctx) {
        g_cc_count = 0;
        drawn = mg_egl_cube_checks(cc_said, r);
        gl1_check(r, drawn == 16, "not every cube check was drawn (12 of Megler's shaders, 4 of the given program)");
        given = cc_line("gles-cube-given: drawn");
        binary = cc_line("gles-cube-given-binary: drawn");
        nocube = cc_line("gles-cube-given-nocube: drawn");
        gl1_check(r, given && binary && nocube && cc_line("gles-cube-given-lod0: drawn"), "a check of the given program was not drawn");
        gl1_check(r, given && binary && !strcmp(strstr(given, " at "), strstr(binary, " at ")), "the given program loaded from its binary drew otherwise");
        gl1_check(r, given && nocube && strcmp(strstr(given, " at "), strstr(nocube, " at ")) != 0 && strstr(given, " at (360,300) 000000ff") == NULL,
                  "the given program drew nothing at (360,300), or the same with its cube's read taken out");
        make_current(d, NULL, NULL, NULL);
        destroy_context(d, ctx);
        make_current(d, scenes_pb, scenes_pb, scenes_ctx);
    }
    mg_path_remove(vs_path, NULL);
    mg_path_remove(fs_path, NULL);
}

/* ------------------------------------------------ program binaries */

/* The core's log while gl3_program_binary gives binaries: its "gl: program " and "program binar" lines (at most sixteen). */
static char g_pb_lines[16][600];
static int g_pb_count;

static void pb_listen(int level, const char *line, void *user)
{
    (void)user;
    if ((strstr(line, "gl: program ") || strstr(line, "program binar")) && g_pb_count < 16) mg_strlcpy(g_pb_lines[g_pb_count++], line, sizeof(g_pb_lines[0]));
    if (g_oom_was) g_oom_was(level, line, g_oom_was_user);
}

static const char *pb_line(const char *what)
{
    int i;
    for (i = 0; i < g_pb_count; i++)
        if (strstr(g_pb_lines[i], what)) return g_pb_lines[i];
    return NULL;
}

/*
 * A program's binary given back through the core's OpenGL ES layer over this PC's ANGLE (mg_egl.c, program_binary), as Unity
 * gives the programs of its shader cache: with the flag dump-shaders the binary is written into the data folder's shaders\
 * and a line says ANGLE loaded it, and the program draws as the one it was taken from; with the flag no-program-binary too it
 * is refused as a driver refuses another's -- GL_LINK_STATUS false, no GL error, a line for it -- so that the app links it
 * from its sources. The binary the app is given is marked as this ANGLE's (binary_key: its first 16 bytes crossed, the rest
 * ANGLE's own), and ANGLE's own binary, unmarked -- one kept before, or by another ANGLE -- is refused when given back.
 */
static void gl3_program_binary(gl1_run *r, void *d, void *scenes_ctx, void *scenes_pb, bool level_9_3)
{
    typedef void *(*fn_create)(void *, void *, void *, const int *);
    typedef unsigned (*fn_make_current)(void *, void *, void *, void *);
    typedef unsigned (*fn_destroy)(void *, void *);
    typedef void (*fn_get_binary)(u32, i32, i32 *, u32 *, void *);
    typedef void (*fn_binary)(u32, u32, const void *, i32);
    static const int es3[] = { 0x3098, 3, 0x3038 };
    static const char *const vs = "#version 300 es\nin vec2 p; void main() { gl_Position = vec4(p, 0.0, 1.0); }";
    static const char *const fs = "#version 300 es\nprecision mediump float; uniform vec4 u; out vec4 o; void main() { o = u.zyxw; }";
    fn_create create = (fn_create)mg_egl_host("eglCreateContext");
    fn_make_current make_current = (fn_make_current)mg_egl_host("eglMakeCurrent");
    fn_destroy destroy_context = (fn_destroy)mg_egl_host("eglDestroyContext");
    fn_get_binary get_binary;
    fn_binary binary;
    const char *data = megler_data_dir(), *line;
    char dump_flag[600], refuse_flag[600], flags[600], want[200];
    sa_gl g;
    void **slots = (void **)&g, *ctx = NULL;
    u32 program = 0, loaded = 0, refused = 0, buffer = 0, target = 0, fbo = 0, format = 0;
    u8 *bytes = NULL, px[2][4];
    i32 length = 0, got = 0, linked = 0, k;
    size_t i;
    bool all;
    FILE *f;
    snprintf(r->scene, sizeof(r->scene), "program binaries given back");
    if (level_9_3) {
        gl1_say(r, "  (program binaries are tried in a context of OpenGL ES 3.0: not at 9_3)");
        return;
    }
    if (!data || !*data) {
        gl1_say(r, "  (no data folder for the flags: not tried)");
        return;
    }
    snprintf(flags, sizeof(flags), "%s/flags", data);
    snprintf(dump_flag, sizeof(dump_flag), "%s/flags/dump-shaders", data);
    snprintf(refuse_flag, sizeof(refuse_flag), "%s/flags/no-program-binary", data);
    mg_path_mkdirs(flags);
    f = fopen(dump_flag, "w");
    if (f) fclose(f);
    mg_egl_dump_shaders_again();
    all = create && make_current && destroy_context;
    memset(&g, 0, sizeof(g));
    for (i = 0; i < sizeof(k_sa_names) / sizeof(k_sa_names[0]); i++)
        if (!(slots[i] = mg_egl_resolve(k_sa_names[i]))) all = false;
    get_binary = (fn_get_binary)mg_egl_resolve("glGetProgramBinary");
    binary = (fn_binary)mg_egl_resolve("glProgramBinary");
    if (!all || !get_binary || !binary) {
        gl1_check(r, false, "a function of EGL's or OpenGL ES 3's is missing");
        goto away;
    }
    ctx = create(d, NULL, NULL, es3);
    gl1_check(r, ctx && make_current(d, NULL, NULL, ctx), "no context of OpenGL ES 3 made current on the app's display");
    if (!ctx) goto back;
    program = sa_program(r, &g, vs, fs);
    gl1_check(r, program != 0, "the program did not link");
    if (!program) goto done;
    g.GetProgramiv(program, 0x8741, &length);               /* GL_PROGRAM_BINARY_LENGTH */
    bytes = length > 16 ? (u8 *)malloc((size_t)length) : NULL;
    if (bytes) get_binary(program, length, &got, &format, bytes);
    gl1_check(r, bytes && got == length && format == 0x93A6, "the program's binary was not given (GL_PROGRAM_BINARY_ANGLE, the length asked)");
    if (!bytes || got != length) goto done;
    g_pb_count = 0;
    mg_log_get_sink(&g_oom_was, &g_oom_was_user);
    mg_log_set_sink(pb_listen, NULL);
    loaded = g.CreateProgram();
    binary(loaded, format, bytes, got);
    mg_log_set_sink(g_oom_was, g_oom_was_user);
    for (k = 0; k < g_pb_count; k++) gl1_say(r, "  %s", g_pb_lines[k]);
    g.GetProgramiv(loaded, 0x8B82, &linked);
    gl1_check(r, linked && g.GetError() == 0, "the binary given back did not load");
    snprintf(want, sizeof(want), "gl: program %u is given a binary ", (unsigned)loaded);
    line = pb_line(want);
    gl1_check(r, line && strstr(line, "; loaded") != NULL, "no line that the binary was given and loaded (the flag dump-shaders)");
    if (line && strstr(line, "shaders/")) {
        char path[700];
        size_t size = 0;
        u8 *kept;
        snprintf(path, sizeof(path), "%s/%.20s", data, strstr(line, "shaders/"));
        kept = mg_file_read_all(path, &size);
        gl1_check(r, kept && size == (size_t)got, "the binary was not written into the data folder's shaders, whole");
        free(kept);
        mg_path_remove(path, NULL);
    }
    /* Marked: ANGLE's own binary differs in its first 16 bytes alone; given back unmarked, it is refused. */
    {
        fn_get_binary own = (fn_get_binary)mg_egl_host("glGetProgramBinary");
        u8 *plain = (u8 *)malloc((size_t)got);
        i32 plain_got = 0, ok = 1;
        u32 plain_format = 0, other;
        if (own && plain) own(program, got, &plain_got, &plain_format, plain);
        gl1_check(r, own && plain && plain_got == got && memcmp(plain, bytes, 16) != 0 && !memcmp(plain + 16, bytes + 16, (size_t)got - 16),
                  "the binary the app was given is not ANGLE's own with its first 16 bytes marked");
        g_pb_count = 0;
        mg_log_set_sink(pb_listen, NULL);
        other = g.CreateProgram();
        if (plain && plain_got == got) binary(other, plain_format, plain, plain_got);
        mg_log_set_sink(g_oom_was, g_oom_was_user);
        for (k = 0; k < g_pb_count; k++) gl1_say(r, "  %s", g_pb_lines[k]);
        g.GetProgramiv(other, 0x8B82, &ok);
        gl1_check(r, !ok && g.GetError() == 0, "ANGLE's own binary, unmarked, was loaded when given back, or an error was left");
        gl1_check(r, pb_line("1 program binary of another ANGLE refused") != NULL, "no line that a binary of another ANGLE was refused");
        g.DeleteProgram(other);
        free(plain);
    }
    /* Both drawn: the same colour. */
    g.GenTextures(1, &target);
    g.BindTexture(0x0DE1, target);
    g.TexImage2D(0x0DE1, 0, 0x8058, 4, 4, 0, 0x1908, 0x1401, NULL);
    g.GenFramebuffers(1, &fbo);
    g.BindFramebuffer(0x8D40, fbo);
    g.FramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, target, 0);
    g.Viewport(0, 0, 4, 4);
    g.GenBuffers(1, &buffer);
    for (k = 0; k < 2; k++) {
        const u32 p = k ? loaded : program;
        static const float u[4] = { 0.2f, 0.4f, 0.6f, 1.0f };
        typedef void (*fn_uniform4fv)(i32, i32, const float *);
        fn_uniform4fv uniform4fv = (fn_uniform4fv)mg_egl_resolve("glUniform4fv");
        g.UseProgram(p);
        if (uniform4fv) uniform4fv(g.GetUniformLocation(p, "u"), 1, u);
        sa_quad(&g, buffer, -1.0f, 1.0f);
        g.ReadPixels(1, 1, 1, 1, 0x1908, 0x1401, px[k]);
    }
    gl1_say(r, "  drawn by the program %02x%02x%02x%02x, by the one loaded from its binary %02x%02x%02x%02x", px[0][0], px[0][1], px[0][2], px[0][3], px[1][0],
            px[1][1], px[1][2], px[1][3]);
    gl1_check(r, !memcmp(px[0], px[1], 4) && px[0][0] > 140 && px[0][2] < 70, "the program loaded from its binary did not draw as the one it was taken from");
    /* The flag no-program-binary: refused, as another driver's binary is. */
    f = fopen(refuse_flag, "w");
    if (f) fclose(f);
    mg_egl_dump_shaders_again();
    binary = (fn_binary)mg_egl_resolve("glProgramBinary");
    g_pb_count = 0;
    mg_log_set_sink(pb_listen, NULL);
    refused = g.CreateProgram();
    if (binary) binary(refused, format, bytes, got);
    mg_log_set_sink(g_oom_was, g_oom_was_user);
    for (k = 0; k < g_pb_count; k++) gl1_say(r, "  %s", g_pb_lines[k]);
    linked = 1;
    g.GetProgramiv(refused, 0x8B82, &linked);
    gl1_check(r, binary && !linked && g.GetError() == 0, "with the flag no-program-binary the binary was loaded, or an error was left");
    snprintf(want, sizeof(want), "gl: program %u is given a binary ", (unsigned)refused);
    line = pb_line(want);
    gl1_check(r, line && strstr(line, "refused (the flag no-program-binary)") != NULL, "no line that the binary was refused for the flag");
    gl1_check(r, pb_line("1 program binary refused (the flag no-program-binary)") != NULL, "no line counting the binaries the flag refused");
done:
    free(bytes);
    if (refused) g.DeleteProgram(refused);
    if (loaded) g.DeleteProgram(loaded);
    if (program) g.DeleteProgram(program);
    if (buffer) g.DeleteBuffers(1, &buffer);
    if (fbo) g.DeleteFramebuffers(1, &fbo);
    if (target) g.DeleteTextures(1, &target);
back:
    make_current(d, NULL, NULL, NULL);
    if (ctx) destroy_context(d, ctx);
    make_current(d, scenes_pb, scenes_pb, scenes_ctx);
away:
    mg_path_remove(dump_flag, NULL);
    mg_path_remove(refuse_flag, NULL);
    mg_egl_dump_shaders_again();
}

/*
 * The flag vtf-fetch (mg_egl.c) through the core's OpenGL ES layer over this PC's ANGLE: a vertex shader with textureLod
 * given to glShaderSource is compiled rewritten as texel fetches (its line in the log) and draws the level asked for; a
 * fragment shader is given as it is.
 */
static char g_vf_line[300];

static void vf_listen(int level, const char *line, void *user)
{
    (void)user;
    if (!g_vf_line[0] && strstr(line, "read as texel fetches")) mg_strlcpy(g_vf_line, line, sizeof(g_vf_line));
    if (g_oom_was) g_oom_was(level, line, g_oom_was_user);
}

static void gl3_vtf_fetch(gl1_run *r, void *d, void *scenes_ctx, void *scenes_pb, bool level_9_3)
{
    typedef void *(*fn_create)(void *, void *, void *, const int *);
    typedef unsigned (*fn_make_current)(void *, void *, void *, void *);
    typedef unsigned (*fn_destroy)(void *, void *);
    static const int es3[] = { 0x3098, 3, 0x3038 };
    static const char *const vs = "#version 300 es\nin vec2 p; uniform lowp sampler2D t; out highp vec4 c;\n"
                                  "void main() { c = textureLod(t, vec2(0.5), 2.0); gl_Position = vec4(p, 0.0, 1.0); }";
    static const char *const fs = "#version 300 es\nprecision mediump float; in highp vec4 c; out vec4 o; void main() { o = c; }";
    fn_create create = (fn_create)mg_egl_host("eglCreateContext");
    fn_make_current make_current = (fn_make_current)mg_egl_host("eglMakeCurrent");
    fn_destroy destroy_context = (fn_destroy)mg_egl_host("eglDestroyContext");
    const char *data = megler_data_dir();
    char flags[600], flag[600];
    sa_gl g;
    void **slots = (void **)&g, *ctx = NULL;
    u32 program = 0, tex = 0, target = 0, fbo = 0, buffer = 0, l;
    u8 level[16 * 16 * 4], px[4] = { 0, 0, 0, 0 };
    size_t i;
    bool all;
    FILE *f;
    snprintf(r->scene, sizeof(r->scene), "the flag vtf-fetch");
    if (level_9_3 || !data || !*data) return;
    snprintf(flags, sizeof(flags), "%s/flags", data);
    snprintf(flag, sizeof(flag), "%s/flags/vtf-fetch", data);
    mg_path_mkdirs(flags);
    f = fopen(flag, "w");
    if (f) fclose(f);
    mg_egl_dump_shaders_again();
    all = create && make_current && destroy_context;
    memset(&g, 0, sizeof(g));
    for (i = 0; i < sizeof(k_sa_names) / sizeof(k_sa_names[0]); i++)
        if (!(slots[i] = mg_egl_resolve(k_sa_names[i]))) all = false;
    if (!all) {
        gl1_check(r, false, "a function of EGL's or OpenGL ES 3's is missing");
        goto away;
    }
    ctx = create(d, NULL, NULL, es3);
    gl1_check(r, ctx && make_current(d, NULL, NULL, ctx), "no context of OpenGL ES 3 made current on the app's display");
    if (!ctx) goto back;
    g_vf_line[0] = 0;
    mg_log_get_sink(&g_oom_was, &g_oom_was_user);
    mg_log_set_sink(vf_listen, NULL);
    program = sa_program(r, &g, vs, fs);
    mg_log_set_sink(g_oom_was, g_oom_was_user);
    gl1_say(r, "  the log: %s", g_vf_line[0] ? g_vf_line : "(nothing said)");
    gl1_check(r, program != 0, "the program with its vertex shader rewritten did not link");
    gl1_check(r, strstr(g_vf_line, "its textureLod read as texel fetches") != NULL, "no line that the vertex shader was rewritten");
    if (!program) goto done;
    /* Levels of 16x16 to 1x1, each its own grey; LOD 2 asked: level 2's. */
    g.GenTextures(1, &tex);
    g.BindTexture(0x0DE1, tex);
    for (l = 0; l < 5; l++) {
        memset(level, (int)(40 * l + 20), sizeof(level));
        g.TexImage2D(0x0DE1, (i32)l, 0x1908, 16 >> l, 16 >> l, 0, 0x1908, 0x1401, level);
    }
    g.TexParameteri(0x0DE1, 0x2801, 0x2700);
    g.TexParameteri(0x0DE1, 0x2800, 0x2600);
    g.GenTextures(1, &target);
    g.BindTexture(0x0DE1, target);
    g.TexImage2D(0x0DE1, 0, 0x8058, 4, 4, 0, 0x1908, 0x1401, NULL);
    g.GenFramebuffers(1, &fbo);
    g.BindFramebuffer(0x8D40, fbo);
    g.FramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, target, 0);
    g.Viewport(0, 0, 4, 4);
    g.UseProgram(program);
    g.ActiveTexture(0x84C0);
    g.BindTexture(0x0DE1, tex);
    g.Uniform1i(g.GetUniformLocation(program, "t"), 0);
    g.GenBuffers(1, &buffer);
    sa_quad(&g, buffer, -1.0f, 1.0f);
    g.ReadPixels(2, 2, 1, 1, 0x1908, 0x1401, px);
    gl1_say(r, "  level 2 read through the rewritten vertex shader: %02x%02x%02x%02x", px[0], px[1], px[2], px[3]);
    gl1_check(r, px[0] == 100 && px[1] == 100 && px[2] == 100 && g.GetError() == 0, "the rewritten vertex shader did not read level 2");
done:
    if (buffer) g.DeleteBuffers(1, &buffer);
    if (fbo) g.DeleteFramebuffers(1, &fbo);
    if (target) g.DeleteTextures(1, &target);
    if (tex) g.DeleteTextures(1, &tex);
    if (program) g.DeleteProgram(program);
back:
    make_current(d, NULL, NULL, NULL);
    if (ctx) destroy_context(d, ctx);
    make_current(d, scenes_pb, scenes_pb, scenes_ctx);
away:
    mg_path_remove(flag, NULL);
    mg_egl_dump_shaders_again();
}

/* ------------------------------------------------ cube maps of level zero alone */

/*
 * A cube map whose faces have level zero alone, as Unity makes a reflection cube (glTexImage2D of level 0 for each face,
 * GL_TEXTURE_MAX_LEVEL 0): ANGLE gives it storage of that one level (angle/0008-cube-map-storage-of-its-levels.patch),
 * where a view of the first level of a whole chain hung the HP Elite x3's Adreno 530 (Subway Surfers, 0.1.0.888). Each
 * face read through texture(samplerCube) is its own colour; then levels defined after it is drawn -- level 1 of each face
 * given its own colour, and a second cube's chain made by glGenerateMipmap -- are read at their levels (textureLod), the
 * one-level storage given up for a whole chain, as a level beyond the storage always had it be.
 */
static void gl3_cube_levels(gl1_run *r, void *d, void *scenes_ctx, void *scenes_pb, bool level_9_3)
{
    typedef void *(*fn_create)(void *, void *, void *, const int *);
    typedef unsigned (*fn_make_current)(void *, void *, void *, void *);
    typedef unsigned (*fn_destroy)(void *, void *);
    typedef void (*fn_uniform3f)(i32, float, float, float);
    typedef void (*fn_generate)(u32);
    static const int es3[] = { 0x3098, 3, 0x3038 };
    static const char *const vs = "#version 300 es\nin vec2 p; void main() { gl_Position = vec4(p, 0.0, 1.0); }";
    static const char *const fs = "#version 300 es\nprecision highp float; uniform samplerCube t; uniform vec3 dir; uniform float lod;\n"
                                  "out vec4 o; void main() { o = lod < 0.0 ? texture(t, dir) : textureLod(t, dir, lod); }";
    /* +X -X +Y -Y +Z -Z, and a direction into each. */
    static const u8 k_face[6][3] = { { 200, 40, 40 }, { 40, 200, 40 }, { 40, 40, 200 }, { 200, 200, 40 }, { 40, 200, 200 }, { 200, 40, 200 } };
    static const float k_dir[6][3] = { { 1, 0.1f, 0.2f }, { -1, 0.1f, 0.2f }, { 0.1f, 1, 0.2f }, { 0.1f, -1, 0.2f }, { 0.1f, 0.2f, 1 }, { 0.1f, 0.2f, -1 } };
    fn_create create = (fn_create)mg_egl_host("eglCreateContext");
    fn_make_current make_current = (fn_make_current)mg_egl_host("eglMakeCurrent");
    fn_destroy destroy_context = (fn_destroy)mg_egl_host("eglDestroyContext");
    fn_uniform3f uniform3f = (fn_uniform3f)mg_egl_resolve("glUniform3f");
    fn_generate generate = (fn_generate)mg_egl_resolve("glGenerateMipmap");
    sa_gl g;
    void **slots = (void **)&g, *ctx = NULL;
    u32 program = 0, cube = 0, cube2 = 0, target = 0, fbo = 0, buffer = 0;
    u8 face[64 * 64 * 4];
    size_t i;
    int k, wrong[3] = { 0, 0, 0 }, n;
    bool all;
    snprintf(r->scene, sizeof(r->scene), "a cube map of level zero alone");
    if (level_9_3) return;
    all = create && make_current && destroy_context && uniform3f && generate;
    memset(&g, 0, sizeof(g));
    for (i = 0; i < sizeof(k_sa_names) / sizeof(k_sa_names[0]); i++)
        if (!(slots[i] = mg_egl_resolve(k_sa_names[i]))) all = false;
    if (!all) {
        gl1_check(r, false, "a function of EGL's or OpenGL ES 3's is missing");
        return;
    }
    ctx = create(d, NULL, NULL, es3);
    gl1_check(r, ctx && make_current(d, NULL, NULL, ctx), "no context of OpenGL ES 3 made current on the app's display");
    if (!ctx) goto back;
    program = sa_program(r, &g, vs, fs);
    gl1_check(r, program != 0, "the cube's program did not link");
    if (!program) goto done;
    g.GenTextures(1, &target);
    g.BindTexture(0x0DE1, target);
    g.TexImage2D(0x0DE1, 0, 0x8058, 4, 4, 0, 0x1908, 0x1401, NULL);
    g.GenFramebuffers(1, &fbo);
    g.BindFramebuffer(0x8D40, fbo);
    g.FramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, target, 0);
    g.Viewport(0, 0, 4, 4);
    g.GenBuffers(1, &buffer);
    g.UseProgram(program);
    g.Uniform1i(g.GetUniformLocation(program, "t"), 0);
    g.ActiveTexture(0x84C0);
    /* Level zero alone, each face its colour, as Unity makes it. */
    g.GenTextures(1, &cube);
    g.BindTexture(0x8513, cube);
    for (k = 0; k < 6; k++) {
        for (i = 0; i < 64 * 64; i++) memcpy(face + i * 4, k_face[k], 3), face[i * 4 + 3] = 255;
        g.TexImage2D(0x8515 + (u32)k, 0, 0x1908, 64, 64, 0, 0x1908, 0x1401, face);
    }
    g.TexParameteri(0x8513, 0x2801, 0x2601);
    g.TexParameteri(0x8513, 0x2800, 0x2601);
    g.TexParameteri(0x8513, 0x813D, 0);
    for (n = 0; n < 3; n++) {
        /* 0: level 0 through texture(); 1: level 1, given after the first draws; 2: level 2 of a second cube's generated chain. */
        if (n == 1) {
            for (k = 0; k < 6; k++) {
                for (i = 0; i < 32 * 32; i++) face[i * 4] = (u8)(255 - k_face[k][0]), face[i * 4 + 1] = (u8)(255 - k_face[k][1]), face[i * 4 + 2] = (u8)(255 - k_face[k][2]), face[i * 4 + 3] = 255;
                g.TexImage2D(0x8515 + (u32)k, 1, 0x1908, 32, 32, 0, 0x1908, 0x1401, face);
            }
            g.TexParameteri(0x8513, 0x813D, 1);
            g.TexParameteri(0x8513, 0x2801, 0x2700);
        } else if (n == 2) {
            g.GenTextures(1, &cube2);
            g.BindTexture(0x8513, cube2);
            for (k = 0; k < 6; k++) {
                for (i = 0; i < 64 * 64; i++) memcpy(face + i * 4, k_face[k], 3), face[i * 4 + 3] = 255;
                g.TexImage2D(0x8515 + (u32)k, 0, 0x1908, 64, 64, 0, 0x1908, 0x1401, face);
            }
            g.TexParameteri(0x8513, 0x2801, 0x2601);
            g.TexParameteri(0x8513, 0x2800, 0x2601);
            /* (Drawn once with level zero alone, then the chain made.) */
            uniform3f(g.GetUniformLocation(program, "dir"), k_dir[0][0], k_dir[0][1], k_dir[0][2]);
            g.Uniform1f(g.GetUniformLocation(program, "lod"), -1.0f);
            sa_quad(&g, buffer, -1.0f, 1.0f);
            generate(0x8513);
            g.TexParameteri(0x8513, 0x2801, 0x2703);
        }
        for (k = 0; k < 6; k++) {
            u8 px[4] = { 0, 0, 0, 0 }, want[3];
            int c;
            memcpy(want, k_face[k], 3);
            if (n == 1)
                for (c = 0; c < 3; c++) want[c] = (u8)(255 - k_face[k][c]);
            uniform3f(g.GetUniformLocation(program, "dir"), k_dir[k][0], k_dir[k][1], k_dir[k][2]);
            g.Uniform1f(g.GetUniformLocation(program, "lod"), n == 0 ? -1.0f : n == 1 ? 1.0f : 2.0f);
            sa_quad(&g, buffer, -1.0f, 1.0f);
            g.ReadPixels(2, 2, 1, 1, 0x1908, 0x1401, px);
            for (c = 0; c < 3; c++)
                if (px[c] + 3 < want[c] || px[c] > want[c] + 3) {
                    wrong[n]++;
                    gl1_say(r, "  %s, face %d: %02x%02x%02x where %02x%02x%02x", n == 0 ? "level 0" : n == 1 ? "level 1 given later" : "level 2 generated", k,
                            px[0], px[1], px[2], want[0], want[1], want[2]);
                    break;
                }
        }
    }
    gl1_say(r, "  faces wrong: level 0 %d, level 1 given after the first draws %d, level 2 of a generated chain %d; glGetError 0x%x", wrong[0], wrong[1],
            wrong[2], (unsigned)g.GetError());
    gl1_check(r, !wrong[0], "a face of the cube of level zero alone read wrong");
    gl1_check(r, !wrong[1], "a face's level 1, given after the cube was drawn, read wrong");
    gl1_check(r, !wrong[2], "a face's level 2, generated after the cube was drawn, read wrong");
done:
    if (buffer) g.DeleteBuffers(1, &buffer);
    if (fbo) g.DeleteFramebuffers(1, &fbo);
    if (target) g.DeleteTextures(1, &target);
    if (cube) g.DeleteTextures(1, &cube);
    if (cube2) g.DeleteTextures(1, &cube2);
    if (program) g.DeleteProgram(program);
back:
    make_current(d, NULL, NULL, NULL);
    if (ctx) destroy_context(d, ctx);
    make_current(d, scenes_pb, scenes_pb, scenes_ctx);
}

/* ------------------------------------------------ meshes of buffers of their own, one format */

/*
 * Many meshes, each from buffers of its own in the same vertex formats, as Minecraft draws its chunks (three thousand draws a
 * frame): for each, glVertexAttribPointer names the mesh's position buffer (ushort x2 normalized) and colour buffer (ubyte x4
 * normalized) again, its index buffer is bound, and two uniforms change -- the mesh's offset in the vertex shader, a tint in
 * the fragment shader. A change of the attributes' buffers alone keeps ANGLE's input layout and shaders and sets the vertex
 * buffers that changed (angle/0010-vertex-buffers-alone-keep-the-input-layout.patch), and the uniforms' constant buffers are
 * written for each draw (with Map(WRITE_DISCARD) where the environment has MEGLER_ANGLE_UNIFORMS_MAPPED, the win suite's
 * run of it so: angle/0011-uniforms-mapped-flag.patch): each column must be its own mesh's colour
 * times its own tint -- after a scissored clear between two meshes (ANGLE's own draw, its own vertex buffer and input
 * layout), after a mesh whose positions are floats (the layout changed) and after a mesh drawn with its colour attribute
 * off (the current value). OpenGL ES 2 (ESSL 1.00), so that it runs at feature level 9_3 too.
 */
static u32 mb_program(gl1_run *r, const sa_gl *g, const char *vs, const char *fs)
{
    u32 v = g->CreateShader(0x8B31), f = g->CreateShader(0x8B30), p;
    i32 linked = 0;
    char log[400] = "";
    g->ShaderSource(v, 1, &vs, NULL);
    g->ShaderSource(f, 1, &fs, NULL);
    g->CompileShader(v);
    g->CompileShader(f);
    p = g->CreateProgram();
    g->AttachShader(p, v);
    g->AttachShader(p, f);
    g->BindAttribLocation(p, 0, "p");
    g->BindAttribLocation(p, 1, "c");
    g->LinkProgram(p);
    g->GetProgramiv(p, 0x8B82, &linked);
    g->DeleteShader(v);
    g->DeleteShader(f);
    if (linked) return p;
    g->GetProgramInfoLog(p, (i32)sizeof(log), NULL, log);
    gl1_say(r, "  a program did not link: %s", log);
    g->DeleteProgram(p);
    return 0;
}

static void gl3_mesh_buffers(gl1_run *r, void *d, void *scenes_ctx, void *scenes_pb, bool level_9_3)
{
    typedef void *(*fn_create)(void *, void *, void *, const int *);
    typedef unsigned (*fn_make_current)(void *, void *, void *, void *);
    typedef unsigned (*fn_destroy)(void *, void *);
    typedef void (*fn_uniform4f)(i32, float, float, float, float);
    typedef void (*fn_draw_elements)(u32, i32, u32, const void *);
    typedef void (*fn_scissor)(i32, i32, i32, i32);
    typedef void (*fn_attrib4f)(u32, float, float, float, float);
    typedef void (*fn_disable_attrib)(u32);
    enum { MESHES = 8, W = MESHES * 8, H = 8 };
    static const int es2[] = { 0x3098, 2, 0x3038 };
    static const char *const vs = "attribute vec2 p; attribute vec4 c; uniform vec4 off; varying vec4 vc;\n"
                                  "void main() { vc = c; gl_Position = vec4(p.x * 0.25 - 1.0 + off.x, p.y * 2.0 - 1.0, 0.0, 1.0); }";
    static const char *const fs = "precision mediump float; uniform vec4 tint; varying vec4 vc; void main() { gl_FragColor = vc * tint; }";
    /* Each mesh's colour and tint; mesh 3 is preceded by a scissored clear, mesh 4's positions are floats, mesh 6's colour is
       the attribute's current value (its array off), mesh 7 is in ushort and ubyte again. */
    static const u8 k_colour[MESHES][4] = { { 255, 0, 0, 255 }, { 0, 255, 0, 255 }, { 0, 0, 255, 255 }, { 255, 255, 0, 255 },
                                            { 0, 255, 255, 255 }, { 255, 0, 255, 255 }, { 0, 0, 0, 255 }, { 255, 255, 255, 255 } };
    static const float k_tint[MESHES] = { 1.0f, 0.5f, 1.0f, 0.75f, 1.0f, 0.5f, 1.0f, 0.25f };
    static const float k_current[4] = { 0.5f, 0.25f, 1.0f, 1.0f };
    static const u16 k_quad[8] = { 0, 0, 65535, 0, 65535, 65535, 0, 65535 };
    static const float k_quad_f[8] = { 0, 0, 1, 0, 1, 1, 0, 1 };
    static const u16 k_index[6] = { 0, 1, 2, 0, 2, 3 };
    fn_create create = (fn_create)mg_egl_host("eglCreateContext");
    fn_make_current make_current = (fn_make_current)mg_egl_host("eglMakeCurrent");
    fn_destroy destroy_context = (fn_destroy)mg_egl_host("eglDestroyContext");
    fn_uniform4f uniform4f = (fn_uniform4f)mg_egl_resolve("glUniform4f");
    fn_draw_elements draw_elements = (fn_draw_elements)mg_egl_resolve("glDrawElements");
    fn_scissor scissor = (fn_scissor)mg_egl_resolve("glScissor");
    fn_attrib4f attrib4f = (fn_attrib4f)mg_egl_resolve("glVertexAttrib4f");
    fn_disable_attrib disable_attrib = (fn_disable_attrib)mg_egl_resolve("glDisableVertexAttribArray");
    sa_gl g;
    void **slots = (void **)&g, *ctx = NULL;
    u32 program = 0, target = 0, fbo = 0, pos[MESHES], col[MESHES], idx[MESHES], e;
    u8 px[W * H * 4];
    i32 off_at, tint_at;
    size_t i;
    int k, wrong = 0, c, round;
    bool all;
    snprintf(r->scene, sizeof(r->scene), "meshes of buffers of their own");
    all = create && make_current && destroy_context && uniform4f && draw_elements && scissor && attrib4f && disable_attrib;
    memset(&g, 0, sizeof(g));
    memset(pos, 0, sizeof(pos));
    memset(col, 0, sizeof(col));
    memset(idx, 0, sizeof(idx));
    for (i = 0; i < sizeof(k_sa_names) / sizeof(k_sa_names[0]); i++)
        if (!(slots[i] = mg_egl_resolve(k_sa_names[i]))) all = false;
    if (!all) {
        gl1_check(r, false, "a function of EGL's or OpenGL ES's is missing");
        return;
    }
    ctx = create(d, NULL, NULL, es2);
    gl1_check(r, ctx && make_current(d, NULL, NULL, ctx), "no context of OpenGL ES 2 made current on the app's display");
    if (!ctx) goto back;
    program = mb_program(r, &g, vs, fs);
    gl1_check(r, program != 0, "the meshes' program did not link");
    if (!program) goto done;
    off_at = g.GetUniformLocation(program, "off");
    tint_at = g.GetUniformLocation(program, "tint");
    g.GenTextures(1, &target);
    g.BindTexture(0x0DE1, target);
    g.TexImage2D(0x0DE1, 0, 0x1908, W, H, 0, 0x1908, 0x1401, NULL);
    g.GenFramebuffers(1, &fbo);
    g.BindFramebuffer(0x8D40, fbo);
    g.FramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, target, 0);
    g.Viewport(0, 0, W, H);
    g.UseProgram(program);
    g.GenBuffers(MESHES, pos);
    g.GenBuffers(MESHES, col);
    g.GenBuffers(MESHES, idx);
    for (k = 0; k < MESHES; k++) {
        u8 colours[16];
        for (c = 0; c < 4; c++) memcpy(colours + c * 4, k_colour[k], 4);
        g.BindBuffer(0x8892, pos[k]);
        if (k == 4) g.BufferData(0x8892, (intptr_t)sizeof(k_quad_f), k_quad_f, 0x88E4);
        else g.BufferData(0x8892, (intptr_t)sizeof(k_quad), k_quad, 0x88E4);
        g.BindBuffer(0x8892, col[k]);
        g.BufferData(0x8892, (intptr_t)sizeof(colours), colours, 0x88E4);
        g.BindBuffer(0x8893, idx[k]);
        g.BufferData(0x8893, (intptr_t)sizeof(k_index), k_index, 0x88E4);
    }
    /* Twice: the second round's draws find the first round's state, as a game's next frame does. */
    for (round = 0; round < 2; round++) {
        g.ClearColor(0, 0, 0, 1);
        g.Clear(0x4000);
        g.EnableVertexAttribArray(0);
        g.EnableVertexAttribArray(1);
        for (k = 0; k < MESHES; k++) {
            if (k == 3) {
                /* ANGLE's own draw of a scissored clear, over the next mesh's column. */
                g.Enable(0x0C11);
                scissor(k * 8, 0, 8, H);
                g.ClearColor(0.2f, 0.2f, 0.2f, 1);
                g.Clear(0x4000);
                g.Disable(0x0C11);
            }
            g.BindBuffer(0x8892, pos[k]);
            if (k == 4) g.VertexAttribPointer(0, 2, 0x1406, 0, 0, NULL);
            else g.VertexAttribPointer(0, 2, 0x1403, 1, 0, NULL);
            if (k == 6) {
                disable_attrib(1);
                attrib4f(1, k_current[0], k_current[1], k_current[2], k_current[3]);
            } else {
                g.EnableVertexAttribArray(1);
                g.BindBuffer(0x8892, col[k]);
                g.VertexAttribPointer(1, 4, 0x1401, 1, 0, NULL);
            }
            g.BindBuffer(0x8893, idx[k]);
            uniform4f(off_at, 0.25f * (float)k, 0, 0, 0);
            uniform4f(tint_at, k_tint[k], k_tint[k], k_tint[k], 1.0f);
            draw_elements(0x0004, 6, 0x1403, NULL);
        }
    }
    g.ReadPixels(0, 0, W, H, 0x1908, 0x1401, px);
    e = g.GetError();
    for (k = 0; k < MESHES; k++) {
        const u8 *got = px + ((H / 2) * W + k * 8 + 4) * 4;
        u8 want[3];
        for (c = 0; c < 3; c++) want[c] = (u8)((k == 6 ? k_current[c] * 255.0f : (float)k_colour[k][c]) * k_tint[k] + 0.5f);
        for (c = 0; c < 3; c++)
            if (got[c] + 3 < want[c] || got[c] > want[c] + 3) {
                wrong++;
                gl1_say(r, "  mesh %d: %02x%02x%02x where %02x%02x%02x", k, got[0], got[1], got[2], want[0], want[1], want[2]);
                break;
            }
    }
    gl1_say(r, "  %d meshes from buffers of their own, twice: %d wrong; glGetError 0x%x", MESHES, wrong, (unsigned)e);
    gl1_check(r, !wrong && !e, "a mesh drawn from buffers of its own in the same formats is not its own colour and tint");
done:
    g.DeleteBuffers(MESHES, pos);
    g.DeleteBuffers(MESHES, col);
    g.DeleteBuffers(MESHES, idx);
    if (fbo) g.DeleteFramebuffers(1, &fbo);
    if (target) g.DeleteTextures(1, &target);
    if (program) g.DeleteProgram(program);
back:
    make_current(d, NULL, NULL, NULL);
    if (ctx) destroy_context(d, ctx);
    make_current(d, scenes_pb, scenes_pb, scenes_ctx);
    (void)level_9_3;
}

/* ------------------------------------------------ programs' uniforms in a ring of constants */

/*
 * On a Qualcomm driver that binds constant buffers at offsets (or any such where MEGLER_ANGLE_UNIFORM_RING asks for it),
 * ANGLE writes the programs' default uniforms into one ring of constants, each write after the last, and begins it again
 * when it is full (angle/0013-default-uniforms-constant-buffer-ring.patch); a program whose uniforms did not change keeps
 * its place while the ring has it. Three programs, each
 * setting its pixel shader's colour once at the start: columns of A and B by turns, each column's offset (a vertex
 * shader's uniform) set before its draw, then nine thousand draws of B out of the picture (some 4.5 MB of uniforms, more
 * than the ring's 4 MB), then A again with only its offset set (its colour must be written again in the ring's new
 * contents), then C with nothing set since the start. Each column must be its program's colour. The win suite runs it
 * with the ring asked for, of 4 MB and of 1 KB (MEGLER_ANGLE_UNIFORM_RING_KB=1: a new ring every draw or two), and
 * without the ring (MEGLER_ANGLE_NO_UNIFORM_RING); the line after says which way ANGLE took.
 */
static void gl3_uniform_ring(gl1_run *r, void *d, void *scenes_ctx, void *scenes_pb, bool level_9_3)
{
    typedef void *(*fn_create)(void *, void *, void *, const int *);
    typedef unsigned (*fn_make_current)(void *, void *, void *, void *);
    typedef unsigned (*fn_destroy)(void *, void *);
    typedef void (*fn_uniform4f)(i32, float, float, float, float);
    enum { COLUMNS = 8, W = COLUMNS * 8, H = 8, FILLERS = 9000 };
    static const int es2[] = { 0x3098, 2, 0x3038 };
    static const char *const vs = "attribute vec2 p; uniform vec4 off;\n"
                                  "void main() { gl_Position = vec4((p.x + off.x) * 0.25 - 1.0, p.y * 2.0 - 1.0, 0.0, 1.0); }";
    static const char *const fs = "precision mediump float; uniform vec4 tint; void main() { gl_FragColor = tint; }";
    static const float k_quad[12] = { 0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1 };
    static const float k_tint[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
    /* Each column's program: A and B by turns, A after the fillers, C last. */
    static const int k_of[COLUMNS] = { 0, 1, 0, 1, 0, 1, 0, 2 };
    fn_create create = (fn_create)mg_egl_host("eglCreateContext");
    fn_make_current make_current = (fn_make_current)mg_egl_host("eglMakeCurrent");
    fn_destroy destroy_context = (fn_destroy)mg_egl_host("eglDestroyContext");
    fn_uniform4f uniform4f = (fn_uniform4f)mg_egl_resolve("glUniform4f");
    sa_gl g;
    void **slots = (void **)&g, *ctx = NULL;
    u32 program[3] = { 0, 0, 0 }, target = 0, fbo = 0, vbo = 0, e;
    u8 px[W * H * 4];
    i32 off_at[3], tint_at[3];
    size_t i;
    int k, c, wrong = 0;
    bool all;
    snprintf(r->scene, sizeof(r->scene), "programs' uniforms in a ring of constants");
    all = create && make_current && destroy_context && uniform4f;
    memset(&g, 0, sizeof(g));
    for (i = 0; i < sizeof(k_sa_names) / sizeof(k_sa_names[0]); i++)
        if (!(slots[i] = mg_egl_resolve(k_sa_names[i]))) all = false;
    if (!all) {
        gl1_check(r, false, "a function of EGL's or OpenGL ES's is missing");
        return;
    }
    ctx = create(d, NULL, NULL, es2);
    gl1_check(r, ctx && make_current(d, NULL, NULL, ctx), "no context of OpenGL ES 2 made current on the app's display");
    if (!ctx) goto back;
    for (k = 0; k < 3; k++) {
        program[k] = mb_program(r, &g, vs, fs);
        gl1_check(r, program[k] != 0, "a program of the ring's did not link");
        if (!program[k]) goto done;
        off_at[k] = g.GetUniformLocation(program[k], "off");
        tint_at[k] = g.GetUniformLocation(program[k], "tint");
    }
    g.GenTextures(1, &target);
    g.BindTexture(0x0DE1, target);
    g.TexImage2D(0x0DE1, 0, 0x1908, W, H, 0, 0x1908, 0x1401, NULL);
    g.GenFramebuffers(1, &fbo);
    g.BindFramebuffer(0x8D40, fbo);
    g.FramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, target, 0);
    g.Viewport(0, 0, W, H);
    g.GenBuffers(1, &vbo);
    g.BindBuffer(0x8892, vbo);
    g.BufferData(0x8892, (intptr_t)sizeof(k_quad), k_quad, 0x88E4);
    g.VertexAttribPointer(0, 2, 0x1406, 0, 0, NULL);
    g.EnableVertexAttribArray(0);
    g.ClearColor(0, 0, 0, 1);
    g.Clear(0x4000);
    /* Each program's colour, once; C's offset too (its column is the last). */
    for (k = 0; k < 3; k++) {
        g.UseProgram(program[k]);
        uniform4f(tint_at[k], k_tint[k][0], k_tint[k][1], k_tint[k][2], 1.0f);
        uniform4f(off_at[k], k == 2 ? (float)(COLUMNS - 1) : 0.0f, 0, 0, 0);
    }
    for (k = 0; k < COLUMNS - 2; k++) {
        g.UseProgram(program[k_of[k]]);
        uniform4f(off_at[k_of[k]], (float)k, 0, 0, 0);
        g.DrawArrays(0x0004, 0, 6);
    }
    g.UseProgram(program[1]);
    for (k = 0; k < FILLERS; k++) {
        uniform4f(off_at[1], 100.0f + (float)(k & 7), 0, 0, 0);
        g.DrawArrays(0x0004, 0, 6);
    }
    g.UseProgram(program[0]);
    uniform4f(off_at[0], (float)(COLUMNS - 2), 0, 0, 0);
    g.DrawArrays(0x0004, 0, 6);
    g.UseProgram(program[2]);
    g.DrawArrays(0x0004, 0, 6);
    g.ReadPixels(0, 0, W, H, 0x1908, 0x1401, px);
    e = g.GetError();
    for (k = 0; k < COLUMNS; k++) {
        const u8 *got = px + ((H / 2) * W + k * 8 + 4) * 4;
        for (c = 0; c < 3; c++)
            if (got[c] != (u8)(k_tint[k_of[k]][c] * 255.0f)) {
                wrong++;
                gl1_say(r, "  column %d (program %c): %02x%02x%02x", k, 'A' + k_of[k], got[0], got[1], got[2]);
                break;
            }
    }
    gl1_say(r, "  %d columns of three programs, %d draws between: %d wrong; glGetError 0x%x", COLUMNS, FILLERS, wrong, (unsigned)e);
    {
        char way[300];
        if (mg_host_getenv("MEGLER_ANGLE_UNIFORMS_WAY", way, sizeof(way))) gl1_say(r, "  ANGLE's uniforms: %s", way);
        else gl1_say(r, "  ANGLE did not say how it writes the uniforms (no MEGLER_ANGLE_UNIFORMS_WAY)");
    }
    gl1_check(r, !wrong && !e, "a program's draw is not of its own uniforms after others' were written");
done:
    if (vbo) g.DeleteBuffers(1, &vbo);
    if (fbo) g.DeleteFramebuffers(1, &fbo);
    if (target) g.DeleteTextures(1, &target);
    for (k = 0; k < 3; k++)
        if (program[k]) g.DeleteProgram(program[k]);
back:
    make_current(d, NULL, NULL, NULL);
    if (ctx) destroy_context(d, ctx);
    make_current(d, scenes_pb, scenes_pb, scenes_ctx);
    (void)level_9_3;
}

/* ------------------------------------------------ textures of shared contexts */

/*
 * Two contexts sharing their textures, and a third sharing nothing, each making textures and drawing them, as Unity does
 * (its loading thread's context shares the drawing one's; Subway Surfers on 0.1.0.891, ANGLE). The texture policy keeps
 * what it knows of a texture by name in its share group's tables (mg_gltex.c's spaces, 3d22915b): A makes a texture of
 * RGBA8 ETC2 EAC, 1024x1024, which goes to ANGLE halved as DXT5; B, sharing A's textures, gives part of it again
 * (glCompressedTexSubImage2D: halved too, as the texture is) and makes one of its own; C, sharing nothing, makes a plain
 * texture of the same name as A's. Each context then reads each texture it can see at its colours: A's corner given by
 * B, its rest, B's own read in A, and C's own -- no error, no texture taken for another.
 */
static void ss_block(u8 *b, u8 r, u8 g, u8 bl)
{
    /* EAC alpha: base 255, multiplier 0 (every texel 255); ETC2 RGB: individual mode, both colours the same, table 0, indices 0 (+2). */
    memset(b, 0, 16);
    b[0] = 255;
    b[8] = (u8)((r & 0xF0) | (r >> 4));
    b[9] = (u8)((g & 0xF0) | (g >> 4));
    b[10] = (u8)((bl & 0xF0) | (bl >> 4));
}

static void gl3_shared_textures(gl1_run *r, void *d, void *scenes_ctx, void *scenes_pb, bool level_9_3)
{
    typedef void *(*fn_create)(void *, void *, void *, const int *);
    typedef unsigned (*fn_make_current)(void *, void *, void *, void *);
    typedef unsigned (*fn_destroy)(void *, void *);
    typedef void (*fn_compressed)(u32, i32, u32, i32, i32, i32, i32, const void *);
    typedef void (*fn_compressed_sub)(u32, i32, i32, i32, i32, i32, u32, i32, const void *);
    typedef void (*fn_uniform2f)(i32, float, float);
    static const int es3[] = { 0x3098, 3, 0x3038 };
    static const char *const vs = "#version 300 es\nin vec2 p; void main() { gl_Position = vec4(p, 0.0, 1.0); }";
    static const char *const fs = "#version 300 es\nprecision highp float; uniform sampler2D t; uniform vec2 uv; out vec4 o; void main() { o = texture(t, uv); }";
    fn_create create = (fn_create)mg_egl_host("eglCreateContext");
    fn_make_current make_current = (fn_make_current)mg_egl_host("eglMakeCurrent");
    fn_destroy destroy_context = (fn_destroy)mg_egl_host("eglDestroyContext");
    fn_compressed compressed = (fn_compressed)mg_egl_resolve("glCompressedTexImage2D");
    fn_compressed_sub compressed_sub = (fn_compressed_sub)mg_egl_resolve("glCompressedTexSubImage2D");
    fn_uniform2f uniform2f = (fn_uniform2f)mg_egl_resolve("glUniform2f");
    sa_gl g;
    void **slots = (void **)&g, *a = NULL, *b = NULL, *c = NULL;
    u32 tex_a = 0, tex_b = 0, tex_c = 0, errors = 0, e;
    u8 *level = NULL, block[16], corner[16 * 16];
    size_t i;
    bool all, right;
    struct { const char *what; void *ctx; u32 *tex; float u, v; u8 want[3]; } reads[] = {
        { "A's texture's corner given by B, read in A", NULL, &tex_a, 0.004f, 0.004f, { 0x3A, 0xCE, 0x3A } },
        { "A's texture's rest, read in A", NULL, &tex_a, 0.6f, 0.6f, { 0xCE, 0x3A, 0x3A } },
        { "A's texture's corner, read in B", NULL, &tex_a, 0.004f, 0.004f, { 0x3A, 0xCE, 0x3A } },
        { "B's texture, read in A", NULL, &tex_b, 0.5f, 0.5f, { 0x3A, 0x3A, 0xCE } },
        { "C's texture of the same name as A's, read in C", NULL, &tex_c, 0.5f, 0.5f, { 0x80, 0x80, 0x20 } },
    };
    snprintf(r->scene, sizeof(r->scene), "textures of shared contexts");
    if (level_9_3) return;
    all = create && make_current && destroy_context && compressed && compressed_sub && uniform2f;
    memset(&g, 0, sizeof(g));
    for (i = 0; i < sizeof(k_sa_names) / sizeof(k_sa_names[0]); i++)
        if (!(slots[i] = mg_egl_resolve(k_sa_names[i]))) all = false;
    if (!all) {
        gl1_check(r, false, "a function of EGL's or OpenGL ES 3's is missing");
        return;
    }
    a = create(d, NULL, NULL, es3);
    b = a ? create(d, NULL, a, es3) : NULL;
    c = create(d, NULL, NULL, es3);
    gl1_check(r, a && b && c, "the three contexts were not made");
    level = (u8 *)malloc(1024 * 1024);
    if (!a || !b || !c || !level) goto back;
    /* A: 1024x1024 of RGBA8 ETC2 EAC, red. */
    make_current(d, NULL, NULL, a);
    ss_block(block, 0xCC, 0x33, 0x33);
    for (i = 0; i < 256 * 256; i++) memcpy(level + i * 16, block, 16);
    g.GenTextures(1, &tex_a);
    g.BindTexture(0x0DE1, tex_a);
    compressed(0x0DE1, 0, 0x9278, 1024, 1024, 0, 1024 * 1024, level);
    g.TexParameteri(0x0DE1, 0x2801, 0x2600);
    g.TexParameteri(0x0DE1, 0x2800, 0x2600);
    while ((e = g.GetError()) != 0) errors++, gl1_say(r, "  A: glGetError 0x%x", (unsigned)e);
    /* C, sharing nothing: a plain texture, most likely of the same name. */
    make_current(d, NULL, NULL, c);
    {
        u8 px[4 * 4 * 4];
        for (i = 0; i < 16; i++) px[i * 4] = 0x80, px[i * 4 + 1] = 0x80, px[i * 4 + 2] = 0x20, px[i * 4 + 3] = 255;
        g.GenTextures(1, &tex_c);
        g.BindTexture(0x0DE1, tex_c);
        g.TexImage2D(0x0DE1, 0, 0x1908, 4, 4, 0, 0x1908, 0x1401, px);
        g.TexParameteri(0x0DE1, 0x2801, 0x2600);
        g.TexParameteri(0x0DE1, 0x2800, 0x2600);
    }
    gl1_say(r, "  A's texture %u, C's %u (names are each share group's own)", tex_a, tex_c);
    while ((e = g.GetError()) != 0) errors++, gl1_say(r, "  C: glGetError 0x%x", (unsigned)e);
    /* B, sharing A's: A's corner (16x16) given again, green; a texture of its own, blue. */
    make_current(d, NULL, NULL, b);
    ss_block(block, 0x33, 0xCC, 0x33);
    for (i = 0; i < 16; i++) memcpy(corner + i * 16, block, 16);
    g.BindTexture(0x0DE1, tex_a);
    compressed_sub(0x0DE1, 0, 0, 0, 16, 16, 0x9278, 16 * 16, corner);
    ss_block(block, 0x33, 0x33, 0xCC);
    for (i = 0; i < 256 * 256; i++) memcpy(level + i * 16, block, 16);
    g.GenTextures(1, &tex_b);
    g.BindTexture(0x0DE1, tex_b);
    compressed(0x0DE1, 0, 0x9278, 1024, 1024, 0, 1024 * 1024, level);
    g.TexParameteri(0x0DE1, 0x2801, 0x2600);
    g.TexParameteri(0x0DE1, 0x2800, 0x2600);
    while ((e = g.GetError()) != 0) errors++, gl1_say(r, "  B: glGetError 0x%x", (unsigned)e);
    reads[0].ctx = a;
    reads[1].ctx = a;
    reads[2].ctx = b;
    reads[3].ctx = a;
    reads[4].ctx = c;
    right = errors == 0;
    for (i = 0; i < sizeof(reads) / sizeof(reads[0]); i++) {
        u32 program, target = 0, fbo = 0, buffer = 0;
        u8 px[4] = { 0, 0, 0, 0 };
        int k;
        bool ok = true;
        make_current(d, NULL, NULL, reads[i].ctx);
        program = sa_program(r, &g, vs, fs);
        if (!program) {
            right = false;
            continue;
        }
        g.GenTextures(1, &target);
        g.BindTexture(0x0DE1, target);
        g.TexImage2D(0x0DE1, 0, 0x8058, 4, 4, 0, 0x1908, 0x1401, NULL);
        g.GenFramebuffers(1, &fbo);
        g.BindFramebuffer(0x8D40, fbo);
        g.FramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, target, 0);
        g.Viewport(0, 0, 4, 4);
        g.UseProgram(program);
        g.ActiveTexture(0x84C0);
        g.BindTexture(0x0DE1, *reads[i].tex);
        g.Uniform1i(g.GetUniformLocation(program, "t"), 0);
        uniform2f(g.GetUniformLocation(program, "uv"), reads[i].u, reads[i].v);
        g.GenBuffers(1, &buffer);
        sa_quad(&g, buffer, -1.0f, 1.0f);
        g.ReadPixels(2, 2, 1, 1, 0x1908, 0x1401, px);
        for (k = 0; k < 3; k++)
            if (px[k] + 10 < reads[i].want[k] || px[k] > reads[i].want[k] + 10) ok = false;
        e = g.GetError();
        gl1_say(r, "  %s: %02x%02x%02x where %02x%02x%02x; glGetError 0x%x", reads[i].what, px[0], px[1], px[2], reads[i].want[0], reads[i].want[1],
                reads[i].want[2], (unsigned)e);
        if (!ok || e) right = false;
        g.DeleteBuffers(1, &buffer);
        g.DeleteFramebuffers(1, &fbo);
        g.DeleteTextures(1, &target);
        g.DeleteProgram(program);
    }
    gl1_check(r, right, "a texture of shared contexts read wrong, or a call of theirs refused");
back:
    free(level);
    make_current(d, NULL, NULL, NULL);
    if (b) destroy_context(d, b);
    if (a) destroy_context(d, a);
    if (c) destroy_context(d, c);
    make_current(d, scenes_pb, scenes_pb, scenes_ctx);
}

/* ------------------------------------------------ OpenGL ES 3.2's names */

/* The core's log while gl3_es32_names asks for 3.2's names: its first line of a name given as its extension's, kept. */
static void es32_listen(int level, const char *line, void *user)
{
    (void)user;
    if (!g_oom_line[0] && strstr(line, "egl: OpenGL ES 3.2's ")) mg_strlcpy(g_oom_line, line, sizeof(g_oom_line));
    if (g_oom_was) g_oom_was(level, line, g_oom_was_user);
}

/*
 * OpenGL ES 3.2's functions under their own names in a context of OpenGL ES 3.0, through the functions an app's native code
 * is given (mg_egl_resolve), as World of Tanks Blitz's loader asks for them: glDrawElementsBaseVertex,
 * glDrawRangeElementsBaseVertex and glDrawElementsInstancedBaseVertex each draw a quad found by its base vertex (the
 * indices 0-5 of the second four vertices) into a target of RGBA8 -- green where it lands, the clear's red where the
 * draw was refused -- with no GL error; glGetGraphicsResetStatus says no reset and leaves no error. ANGLE refuses 3.2's
 * own entry points in a context below 3.2 (mg_egl_as_angle_has_it gives the extensions'): the game's landscape went
 * undrawn on the HP Elite x3.
 */
static void gl3_es32_names(gl1_run *r, void *d, void *scenes_ctx, void *scenes_pb, bool level_9_3)
{
    typedef void *(*fn_create)(void *, void *, void *, const int *);
    typedef unsigned (*fn_make_current)(void *, void *, void *, void *);
    typedef unsigned (*fn_destroy)(void *, void *);
    typedef void (*fn_base)(u32, i32, u32, const void *, i32);
    typedef void (*fn_range_base)(u32, u32, u32, i32, u32, const void *, i32);
    typedef void (*fn_instanced_base)(u32, i32, u32, const void *, i32, i32);
    typedef u32 (*fn_status)(void);
    static const int es3[] = { 0x3098, 3, 0x3038 };
    static const char *const vs = "#version 300 es\nin vec2 p; void main() { gl_Position = vec4(p, 0.0, 1.0); }";
    static const char *const fs = "#version 300 es\nprecision mediump float; out vec4 o; void main() { o = vec4(0.0, 1.0, 0.0, 1.0); }";
    /* Four vertices away from the target, then the quad over it. */
    static const float verts[16] = { 5, 5, 6, 5, 6, 6, 5, 6, -1, -1, 1, -1, 1, 1, -1, 1 };
    static const u16 indices[6] = { 0, 1, 2, 0, 2, 3 };
    static const char *const names[3] = { "glDrawElementsBaseVertex", "glDrawRangeElementsBaseVertex", "glDrawElementsInstancedBaseVertex" };
    fn_create create = (fn_create)mg_egl_host("eglCreateContext");
    fn_make_current make_current = (fn_make_current)mg_egl_host("eglMakeCurrent");
    fn_destroy destroy_context = (fn_destroy)mg_egl_host("eglDestroyContext");
    fn_base base;
    fn_range_base range_base;
    fn_instanced_base instanced_base;
    fn_status status;
    sa_gl g;
    void **slots = (void **)&g, *ctx = NULL;
    u32 program = 0, vb = 0, ib = 0, target = 0, fbo = 0, e, reset;
    size_t i;
    int k;
    char what[300];
    bool all;
    snprintf(r->scene, sizeof(r->scene), "OpenGL ES 3.2's names");
    if (level_9_3) {
        gl1_say(r, "  (OpenGL ES 3.2's names in a context of 3.0: not at 9_3)");
        return;
    }
    /* Asked for as an app asks, the log listened to: a line for each name given as its extension's. */
    mg_log_get_sink(&g_oom_was, &g_oom_was_user);
    g_oom_line[0] = 0;
    mg_log_set_sink(es32_listen, NULL);
    base = (fn_base)mg_egl_resolve("glDrawElementsBaseVertex");
    range_base = (fn_range_base)mg_egl_resolve("glDrawRangeElementsBaseVertex");
    instanced_base = (fn_instanced_base)mg_egl_resolve("glDrawElementsInstancedBaseVertex");
    status = (fn_status)mg_egl_resolve("glGetGraphicsResetStatus");
    mg_log_set_sink(g_oom_was, g_oom_was_user);
    gl1_say(r, "  the log: %s", g_oom_line[0] ? g_oom_line : "(nothing said)");
    gl1_check(r, strstr(g_oom_line, "egl: OpenGL ES 3.2's glDrawElementsBaseVertex is given as glDrawElementsBaseVertexEXT") != NULL,
              "the log did not say that glDrawElementsBaseVertex was given as glDrawElementsBaseVertexEXT");
    all = create && make_current && destroy_context && base && range_base && instanced_base && status;
    memset(&g, 0, sizeof(g));
    for (i = 0; i < sizeof(k_sa_names) / sizeof(k_sa_names[0]); i++)
        if (!(slots[i] = mg_egl_resolve(k_sa_names[i]))) all = false;
    if (!all) {
        gl1_check(r, false, "a function of EGL's or OpenGL ES 3's is missing (the three base-vertex draws, glGetGraphicsResetStatus among them)");
        return;
    }
    ctx = create(d, NULL, NULL, es3);
    gl1_check(r, ctx && make_current(d, NULL, NULL, ctx), "no context of OpenGL ES 3 made current on the app's display");
    if (!ctx) goto back;
    program = sa_program(r, &g, vs, fs);
    gl1_check(r, program != 0, "the program did not link");
    if (!program) goto done;
    g.GenTextures(1, &target);
    g.BindTexture(0x0DE1, target);
    g.TexImage2D(0x0DE1, 0, 0x8058, 8, 8, 0, 0x1908, 0x1401, NULL);
    g.GenFramebuffers(1, &fbo);
    g.BindFramebuffer(0x8D40, fbo);
    g.FramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, target, 0);
    g.GenBuffers(1, &vb);
    g.BindBuffer(0x8892, vb);
    g.BufferData(0x8892, (intptr_t)sizeof(verts), verts, 0x88E4);
    g.VertexAttribPointer(0, 2, 0x1406, 0, 0, NULL);
    g.EnableVertexAttribArray(0);
    g.GenBuffers(1, &ib);
    g.BindBuffer(0x8893, ib);
    g.BufferData(0x8893, (intptr_t)sizeof(indices), indices, 0x88E4);
    g.UseProgram(program);
    while (g.GetError()) {}
    for (k = 0; k < 3; k++) {
        u8 px[4] = { 7, 7, 7, 7 };
        g.Viewport(0, 0, 8, 8);
        g.ClearColor(1, 0, 0, 1);
        g.Clear(0x4000);
        if (k == 0) base(0x0004, 6, 0x1403, NULL, 4);
        else if (k == 1) range_base(0x0004, 0, 3, 6, 0x1403, NULL, 4);
        else instanced_base(0x0004, 6, 0x1403, NULL, 1, 4);
        e = g.GetError();
        g.ReadPixels(4, 4, 1, 1, 0x1908, 0x1401, px);
        gl1_say(r, "  %s in a context of OpenGL ES 3.0: glGetError 0x%x, the target %02x%02x%02x%02x", names[k], (unsigned)e, px[0], px[1], px[2], px[3]);
        snprintf(what, sizeof(what), "%s was refused or drew nothing in a context of OpenGL ES 3.0 (glGetError 0x%x, read %02x%02x%02x)", names[k], (unsigned)e,
                 px[0], px[1], px[2]);
        gl1_check(r, e == 0 && px[0] < 8 && px[1] > 247, what);
    }
    reset = status();
    e = g.GetError();
    snprintf(what, sizeof(what), "glGetGraphicsResetStatus said 0x%x and left glGetError 0x%x in a context of OpenGL ES 3.0", (unsigned)reset, (unsigned)e);
    gl1_check(r, reset == 0 && e == 0, what);
    /* Why: ANGLE's own entry point under 3.2's name, called as it is, refuses the draw (GL_INVALID_OPERATION) and draws nothing. */
    {
        HMODULE gles = GetModuleHandleA("libGLESv2.dll");
        fn_base own = gles ? (fn_base)(void *)GetProcAddress(gles, "glDrawElementsBaseVertex") : NULL;
        u8 px[4] = { 7, 7, 7, 7 };
        gl1_check(r, own != NULL, "ANGLE's libGLESv2.dll has no glDrawElementsBaseVertex of its own");
        if (own) {
            g.Viewport(0, 0, 8, 8);
            g.ClearColor(1, 0, 0, 1);
            g.Clear(0x4000);
            own(0x0004, 6, 0x1403, NULL, 4);
            e = g.GetError();
            g.ReadPixels(4, 4, 1, 1, 0x1908, 0x1401, px);
            gl1_say(r, "  ANGLE's own glDrawElementsBaseVertex in a context of OpenGL ES 3.0: glGetError 0x%x, the target %02x%02x%02x%02x (refused, as the "
                    "game's draws were)", (unsigned)e, px[0], px[1], px[2], px[3]);
            gl1_check(r, e == 0x0502 && px[0] > 247 && px[1] < 8, "ANGLE's own glDrawElementsBaseVertex was not refused in a context of 3.0: "
                                                                  "the core's names for 3.2's functions may no longer be needed");
        }
    }
done:
    g.BindFramebuffer(0x8D40, 0);
    g.BindBuffer(0x8892, 0);
    g.BindBuffer(0x8893, 0);
    if (fbo) g.DeleteFramebuffers(1, &fbo);
    if (target) g.DeleteTextures(1, &target);
    if (vb) g.DeleteBuffers(1, &vb);
    if (ib) g.DeleteBuffers(1, &ib);
    if (program) g.DeleteProgram(program);
    while (g.GetError()) {}
back:
    make_current(d, NULL, NULL, NULL);
    if (ctx) destroy_context(d, ctx);
    make_current(d, scenes_pb, scenes_pb, scenes_ctx);
}

/*
 * Surface control's layers composed on the graphics processor (ndk/mg_ndk.c, mg_egl.c's mg_egl_ahb_compose), as Chrome's
 * page is shown: hardware buffers drawn into -- by the CPU (AHardwareBuffer_lock), and one as Chromium draws a buffer for
 * SurfaceFlinger, cleared through an EGL image of it in a context of the app's (glEGLImageTargetTexture2DOES, a framebuffer)
 * -- given to layers under a window of 8x4 whose frames are composed on the graphics processor: one buffer 1:1, red over
 * green, its top row at the window's top; the GPU-drawn one, 2x1 of blue, scaled into a place of 4x2 above it; a third, 4x2
 * of yellow, at (6, 3), clipped by the window. The window's pbuffer is read back as it is handed on, rows bottom first, and
 * must be that picture; it has a shared texture with a keyed mutex for the shell; the window's software buffer is never
 * locked and the GPU-drawn buffer never read back for the CPU (its memory for the CPU never made) -- where the copy in memory
 * read every buffer back at each frame (Megler 778). The same layers copied in memory give the same picture. A second frame
 * goes into the same pbuffer; mg_egl_ahb_compose_end lets go of it.
 */
typedef struct sc_gpu {
    mg_egl_compose_target target;
    u32 picture[8 * 4];                /* the pbuffer as handed on, rows top first, as 0xRRGGBBAA */
    u32 software[8 * 4];               /* the software buffer, when the frame is copied in memory */
    int handed, fresh, locks, posts;
    bool shared, refuse;
} sc_gpu;
static sc_gpu g_scg;

static void scg_size(const mg_nwindow *w, int *width, int *height)
{
    (void)w;
    *width = 8;
    *height = 4;
}
static bool scg_valid(const mg_nwindow *w)
{
    (void)w;
    return true;
}
typedef struct scg_buffer {
    i32 width, height, stride, format;
    void *bits;
    u32 reserved[6];
} scg_buffer;
static int scg_lock(mg_nwindow *w, void *buffer, i32 *dirty)
{
    scg_buffer *b = (scg_buffer *)buffer;
    (void)w;
    (void)dirty;
    memset(b, 0, sizeof(*b));
    b->width = 8, b->height = 4, b->stride = 8, b->format = 1;
    b->bits = g_scg.software;
    g_scg.locks++;
    return 0;
}
static int scg_unlock(mg_nwindow *w)
{
    (void)w;
    g_scg.posts++;
    return 0;
}
/* The frame handed on: read back from the pbuffer, current here, rows bottom first; and whether the shell could open it. */
static bool scg_hand(void *display, void *pbuffer, bool fresh, void *user)
{
    enum { EGL_D3D_TEXTURE_2D_SHARE_HANDLE_ANGLE_ = 0x3200, EGL_DXGI_KEYED_MUTEX_ANGLE_ = 0x33A2 };
    typedef void (*fn_read)(i32, i32, i32, i32, u32, u32, void *);
    typedef void (*fn_store)(u32, i32);
    typedef unsigned (*fn_pointer)(void *, void *, int, void **);
    fn_read read = (fn_read)mg_egl_host("glReadPixels");
    fn_store store = (fn_store)mg_egl_host("glPixelStorei");
    fn_pointer pointer = (fn_pointer)mg_egl_host("eglQuerySurfacePointerANGLE");
    sc_gpu *g = (sc_gpu *)user;
    u8 rgba[8 * 4 * 4];
    void *handle = NULL, *mutex = NULL;
    int x, y;
    g->handed++;
    if (fresh) g->fresh++;
    memset(rgba, 0, sizeof(rgba));
    if (read && store) {
        store(GL_PACK_ALIGNMENT_, 1);
        read(0, 0, 8, 4, GL_RGBA_, GL_UNSIGNED_BYTE_, rgba);
    }
    for (y = 0; y < 4; y++)
        for (x = 0; x < 8; x++) {
            const u8 *p = rgba + ((3 - y) * 8 + x) * 4;
            g->picture[y * 8 + x] = (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
        }
    g->shared = pointer && pointer(display, pbuffer, EGL_D3D_TEXTURE_2D_SHARE_HANDLE_ANGLE_, &handle) && handle &&
                pointer(display, pbuffer, EGL_DXGI_KEYED_MUTEX_ANGLE_, &mutex) && mutex;
    return true;
}
static bool scg_compose(mg_nwindow *w, const mg_nwindow_layer *layers, int n, int width, int height)
{
    (void)w;
    if (g_scg.refuse) return false;
    return mg_egl_ahb_compose(&g_scg.target, width, height, layers, n, scg_hand, &g_scg);
}
static const mg_nwindow_ops k_scg_window = { scg_size, scg_valid, scg_lock, scg_unlock, NULL, NULL, NULL, NULL, NULL, scg_compose };

static void gl1_surface_control(gl1_run *r, void *d, void *scenes_ctx, void *scenes_pb)
{
    enum { EGL_NONE_ = 0x3038, EGL_CONTEXT_CLIENT_VERSION_ = 0x3098, EGL_NATIVE_BUFFER_ANDROID_ = 0x3140, GL_FRAMEBUFFER_ = 0x8D40,
           GL_COLOR_ATTACHMENT0_ = 0x8CE0, GL_FRAMEBUFFER_COMPLETE_ = 0x8CD5 };
    typedef struct { u32 width, height, layers, format; u64 usage; u32 stride, rfu0; u64 rfu1; } desc_t;
    typedef struct { i32 left, top, right, bottom; } rect_t;
    typedef int (*alloc_fn)(const desc_t *, void **);
    typedef void (*ref_fn)(void *);
    typedef int (*lock_fn)(void *, u64, int, const void *, void **);
    typedef int (*unlock_fn)(void *, int *);
    typedef void *(*from_window_fn)(void *, const char *);
    typedef void *(*create_fn)(void *, const char *);
    typedef void *(*tcreate_fn)(void);
    typedef void (*t1_fn)(void *);
    typedef void (*buffer_fn)(void *, void *, void *, int);
    typedef void (*geometry_fn)(void *, void *, const rect_t *, const rect_t *, i32);
    typedef void (*pos_fn)(void *, void *, i32, i32);
    typedef void (*int_fn)(void *, void *, i32);
    typedef void *(*fn_client)(const void *);
    typedef void *(*fn_create_image)(void *, void *, unsigned, void *, const int *);
    typedef unsigned (*fn_destroy)(void *, void *);
    typedef void *(*fn_create)(void *, void *, void *, const int *);
    typedef unsigned (*fn_make_current)(void *, void *, void *, void *);
    typedef void (*fn_target)(u32, void *);
    typedef void (*fn_gen)(i32, u32 *);
    typedef void (*fn_bind)(u32, u32);
    typedef void (*fn_fbo_texture)(u32, u32, u32, u32, i32);
    typedef u32 (*fn_status)(u32);
    typedef void (*fn_finish)(void);
    alloc_fn allocate = (alloc_fn)mg_bionic_find("AHardwareBuffer_allocate");
    ref_fn release = (ref_fn)mg_bionic_find("AHardwareBuffer_release");
    lock_fn lock = (lock_fn)mg_bionic_find("AHardwareBuffer_lock");
    unlock_fn unlock = (unlock_fn)mg_bionic_find("AHardwareBuffer_unlock");
    from_window_fn from_window = (from_window_fn)mg_bionic_find("ASurfaceControl_createFromWindow");
    create_fn sc_create = (create_fn)mg_bionic_find("ASurfaceControl_create");
    t1_fn sc_release = (t1_fn)mg_bionic_find("ASurfaceControl_release");
    tcreate_fn tcreate = (tcreate_fn)mg_bionic_find("ASurfaceTransaction_create");
    t1_fn apply = (t1_fn)mg_bionic_find("ASurfaceTransaction_apply"), tdelete = (t1_fn)mg_bionic_find("ASurfaceTransaction_delete");
    buffer_fn set_buffer = (buffer_fn)mg_bionic_find("ASurfaceTransaction_setBuffer");
    geometry_fn set_geometry = (geometry_fn)mg_bionic_find("ASurfaceTransaction_setGeometry");
    pos_fn set_position = (pos_fn)mg_bionic_find("ASurfaceTransaction_setPosition");
    int_fn set_z = (int_fn)mg_bionic_find("ASurfaceTransaction_setZOrder");
    fn_client client = (fn_client)mg_egl_host("eglGetNativeClientBufferANDROID");
    fn_create_image create_image = (fn_create_image)mg_egl_host("eglCreateImageKHR");
    fn_destroy destroy_image = (fn_destroy)mg_egl_host("eglDestroyImageKHR");
    fn_create create = (fn_create)mg_egl_host("eglCreateContext");
    fn_make_current make_current = (fn_make_current)mg_egl_host("eglMakeCurrent");
    fn_destroy destroy_context = (fn_destroy)mg_egl_host("eglDestroyContext");
    fn_target target = (fn_target)mg_egl_host("glEGLImageTargetTexture2DOES");
    fn_gen gen_fbo = (fn_gen)mg_egl_host("glGenFramebuffers"), del_fbo = (fn_gen)mg_egl_host("glDeleteFramebuffers");
    fn_bind bind_fbo = (fn_bind)mg_egl_host("glBindFramebuffer");
    fn_fbo_texture fbo_texture = (fn_fbo_texture)mg_egl_host("glFramebufferTexture2D");
    fn_status status = (fn_status)mg_egl_host("glCheckFramebufferStatus");
    fn_finish finish = (fn_finish)mg_egl_host("glFinish");
    static const int es2[] = { EGL_CONTEXT_CLIENT_VERSION_, 2, EGL_NONE_ };
#define R_ 0xFF0000FFu
#define G_ 0x00FF00FFu
#define B_ 0x0000FFFFu
#define Y_ 0xFFFF00FFu
    static const u32 want[8 * 4] = { R_, R_, R_, R_, R_, R_, R_, R_, R_, R_, B_, B_, B_, B_, R_, R_,
                                     G_, G_, B_, B_, B_, B_, G_, G_, G_, G_, G_, G_, G_, G_, Y_, Y_ };
#undef R_
#undef G_
#undef B_
#undef Y_
    const desc_t page_desc = { 8, 4, 1, 1, 0x333, 0, 0, 0 };    /* CPU read and write often, sampled and drawn into by the GPU */
    const desc_t drawn_desc = { 2, 1, 1, 1, 0xb00, 0, 0, 0 };   /* Chrome's: sampled, drawn into, the composer's overlay */
    const desc_t corner_desc = { 4, 2, 1, 1, 0x333, 0, 0, 0 };
    const rect_t whole = { 0, 0, 8, 4 }, drawn_src = { 0, 0, 2, 1 }, drawn_dst = { 2, 1, 6, 3 };
    const gl1 *f = r->f;
    void *page = NULL, *drawn = NULL, *corner = NULL, *images[3] = { NULL, NULL, NULL }, *ctx = NULL, *root, *under, *mid, *over, *t;
    u32 *px, tex = 0, fbo = 0;
    mg_nwindow *w;
    const mg_ahb *drawn_b;
    int i, wrong = 0, wrong_cpu = 0;
    char what[200];
    snprintf(r->scene, sizeof(r->scene), "surface control on the GPU");
    memset(&g_scg, 0, sizeof(g_scg));
    if (!(allocate && release && lock && unlock && from_window && sc_create && sc_release && tcreate && apply && tdelete && set_buffer &&
          set_geometry && set_position && set_z && client && create_image && destroy_image && create && make_current && destroy_context && target &&
          gen_fbo && del_fbo && bind_fbo && fbo_texture && status && finish)) {
        gl1_check(r, false, "a function of libandroid's, EGL's or OpenGL ES's is missing");
        return;
    }
    gl1_check(r, allocate(&page_desc, &page) == 0 && allocate(&drawn_desc, &drawn) == 0 && allocate(&corner_desc, &corner) == 0,
              "no hardware buffers");
    if (!page || !drawn || !corner) goto done;
    /* Each buffer an EGL image, as Chromium makes of every buffer it draws into or reads: its texture made (mg_egl_ahb_image). */
    images[0] = create_image(d, NULL, EGL_NATIVE_BUFFER_ANDROID_, client(page), NULL);
    images[1] = create_image(d, NULL, EGL_NATIVE_BUFFER_ANDROID_, client(drawn), NULL);
    images[2] = create_image(d, NULL, EGL_NATIVE_BUFFER_ANDROID_, client(corner), NULL);
    gl1_check(r, images[0] && images[1] && images[2], "no EGL image of a hardware buffer");
    if (!images[0] || !images[1] || !images[2]) goto done;
    /* The CPU's: red over green; yellow. Their textures have them at the unlock. */
    if (lock(page, 0x30, -1, NULL, (void **)&px) == 0) {
        for (i = 0; i < 32; i++) px[i] = i < 16 ? 0xFF0000FFu : 0xFF00FF00u;   /* R, G, B, A bytes in memory */
        unlock(page, NULL);
    }
    if (lock(corner, 0x30, -1, NULL, (void **)&px) == 0) {
        for (i = 0; i < 8; i++) px[i] = 0xFF00FFFFu;
        unlock(corner, NULL);
    }
    /* Chrome's way: blue drawn through an EGL image of the buffer, in a context of the app's. */
    ctx = create(d, NULL, NULL, es2);
    gl1_check(r, ctx && make_current(d, NULL, NULL, ctx), "no context of OpenGL ES 2 with no surface made current");
    if (!ctx) goto done;
    f->GenTextures(1, &tex);
    f->BindTexture(GL_TEXTURE_2D_, tex);
    target(GL_TEXTURE_2D_, images[1]);
    gen_fbo(1, &fbo);
    bind_fbo(GL_FRAMEBUFFER_, fbo);
    fbo_texture(GL_FRAMEBUFFER_, GL_COLOR_ATTACHMENT0_, GL_TEXTURE_2D_, tex, 0);
    gl1_check(r, status(GL_FRAMEBUFFER_) == GL_FRAMEBUFFER_COMPLETE_, "the buffer's EGL image is not a complete framebuffer");
    f->ClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    f->Clear(GL_COLOR_BUFFER_BIT_);
    finish();
    bind_fbo(GL_FRAMEBUFFER_, 0);
    /* The layers under a window that composes on the graphics processor. */
    w = mg_nwindow_create(8, 4);
    w->ops = &k_scg_window;
    root = from_window(w, "root");
    under = sc_create(root, "page");
    mid = sc_create(root, "drawn");
    over = sc_create(root, "corner");
    t = tcreate();
    set_buffer(t, under, page, -1);
    set_geometry(t, under, &whole, &whole, 0);
    set_buffer(t, mid, drawn, -1);
    set_geometry(t, mid, &drawn_src, &drawn_dst, 0);
    set_z(t, mid, 1);
    set_buffer(t, over, corner, -1);
    set_position(t, over, 6, 3);
    set_z(t, over, 2);
    apply(t);
    for (i = 0; i < 32; i++) wrong += g_scg.picture[i] != want[i];
    drawn_b = mg_ahb_of(drawn);
    gl1_say(r, "  surface control at %s: %d frame handed on (%d fresh), %d software locks; the window's rows: %08x %08x / %08x %08x / %08x %08x / %08x %08x",
            r->level, g_scg.handed, g_scg.fresh, g_scg.locks, g_scg.picture[0], g_scg.picture[2], g_scg.picture[8], g_scg.picture[10],
            g_scg.picture[16], g_scg.picture[18], g_scg.picture[24], g_scg.picture[31]);
    gl1_check(r, g_scg.handed == 1 && g_scg.fresh == 1 && g_scg.locks == 0 && g_scg.posts == 0,
              "the layers were not composed on the graphics processor, or the software buffer was locked");
    snprintf(what, sizeof(what), "%d of the window's 32 pixels are not what the layers make (red over green, blue scaled, yellow clipped)", wrong);
    gl1_check(r, wrong == 0, what);
    gl1_check(r, g_scg.shared, "the window's pbuffer has no shared texture with a keyed mutex for the shell");
    gl1_check(r, drawn_b && !drawn_b->pixels, "the GPU-drawn buffer was read back for the CPU");
    /* Again: the same pbuffer, not fresh. */
    set_z(t, over, 3);
    apply(t);
    gl1_check(r, g_scg.handed == 2 && g_scg.fresh == 1 && g_scg.locks == 0, "a second frame did not go into the same pbuffer");
    /* The same layers copied in memory: the same picture. */
    g_scg.refuse = true;
    set_z(t, over, 2);
    apply(t);
    for (i = 0; i < 32; i++) {
        const u8 *p = (const u8 *)&g_scg.software[i];
        wrong_cpu += ((u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]) != want[i];
    }
    snprintf(what, sizeof(what), "copied in memory, %d of the window's 32 pixels differ from the composition on the graphics processor", wrong_cpu);
    gl1_check(r, g_scg.locks == 1 && g_scg.posts == 1 && wrong_cpu == 0, what);
    tdelete(t);
    sc_release(over);
    sc_release(mid);
    sc_release(under);
    sc_release(root);
    mg_nwindow_release(w);
    mg_egl_ahb_compose_end(&g_scg.target);
    gl1_check(r, !g_scg.target.pbuffer, "the window's pbuffer was not let go of");
done:
    if (fbo) del_fbo(1, &fbo);
    if (tex) f->DeleteTextures(1, &tex);
    while (ctx && f->GetError()) {}
    for (i = 0; i < 3; i++)
        if (images[i]) destroy_image(d, images[i]);
    if (ctx) {
        make_current(d, NULL, NULL, NULL);
        destroy_context(d, ctx);
    }
    if (page) release(page);
    if (drawn) release(drawn);
    if (corner) release(corner);
    make_current(d, scenes_pb, scenes_pb, scenes_ctx);
}

/* The core's line of a fallback from Mesa (mg_egl.c, angle), caught as it is said. */
static char g_mesa_line[600];
static mg_log_sink g_mesa_was;
static void *g_mesa_was_user;

/* The lines of the DLLs' stderr pipe the log has had (mg_host_stderr_to_log_begin), from its reader's thread. */
static volatile LONG g_mesa_piped;

static void mesa_listen(int level, const char *line, void *user)
{
    (void)user;
    if (strstr(line, "egl: Mesa's freedreno was asked for, ANGLE instead: ")) mg_strlcpy(g_mesa_line, line, sizeof(g_mesa_line));
    if (strstr(line, "mesa: a line on the DLLs' stderr") || strstr(line, "mesa: and a second")) InterlockedIncrement(&g_mesa_piped);
    if (g_mesa_was) g_mesa_was(level, line, g_mesa_was_user);
}

/*
 * Before the first use of EGL: the package (the scratch folder) made as `mesa` says -- stand-ins of Mesa's three DLLs (no DLLs
 * at all, so that none loads) or none, the flag mesa-any-gpu or not -- Mesa asked for, and the log listened to.
 */
static void gl1_mesa_ask(gl1_run *r, const char *mesa, const char *scratch)
{
    static const char *const files[] = { "libgallium_wgl.dll", "libGLESv2_mesa.dll", "libEGL_mesa.dll" };
    char path[700];
    size_t i;
    for (i = 0; i < MG_COUNT(files); i++) {
        snprintf(path, sizeof(path), "%s/%s", scratch, files[i]);
        if (strcmp(mesa, "mesa-missing")) mg_file_write_all(path, "not a DLL", 9);
        else mg_path_remove(path, NULL);
    }
    snprintf(path, sizeof(path), "%s/flags", scratch);
    mg_path_mkdirs(path);
    snprintf(path, sizeof(path), "%s/flags/mesa-any-gpu", scratch);
    if (!strcmp(mesa, "mesa-any-gpu")) mg_file_write_all(path, "", 0);
    else mg_path_remove(path, NULL);
    snprintf(path, sizeof(path), "%s/flags/mesa-diag", scratch);
    if (!strcmp(mesa, "mesa-any-gpu")) mg_file_write_all(path, "", 0);
    else mg_path_remove(path, NULL);
    snprintf(path, sizeof(path), "%s/flags/mesa-gmem", scratch);
    if (!strcmp(mesa, "mesa-any-gpu")) mg_file_write_all(path, "", 0);
    else mg_path_remove(path, NULL);
    gl1_say(r, "Mesa's freedreno asked for (%s), where it cannot be had: ANGLE instead, and why in one line",
            !strcmp(mesa, "mesa-missing") ? "its DLLs not in the package"
            : !strcmp(mesa, "mesa") ? "stand-ins of its DLLs in the package, on this PC's graphics processor"
                                    : "stand-ins of its DLLs in the package, the flags mesa-any-gpu, mesa-diag and mesa-gmem");
    g_mesa_line[0] = 0;
    mg_log_get_sink(&g_mesa_was, &g_mesa_was_user);
    mg_log_set_sink(mesa_listen, NULL);
    mg_egl_choose("mesa");
}

/* After the first use of EGL: the fallback said once, with the reason `mesa` makes, and megler_gles says ANGLE. */
static void gl1_mesa_said(gl1_run *r, const char *mesa, const char *scratch)
{
    char gpu[128], path[700];
    u32 vendor = 0;
    const bool adreno = mg_host_gpu_adapter(gpu, sizeof(gpu), &vendor) && mg_egl_gpu_is_adreno(gpu, vendor);
    const char *why = !strcmp(mesa, "mesa-missing") ? "its DLLs are not in this package (libgallium_wgl.dll, libGLESv2_mesa.dll, libEGL_mesa.dll)"
                      : !strcmp(mesa, "mesa") && !adreno ? "not an Adreno"
                                                         : "libGLESv2_mesa.dll did not load";
    const char *gles = megler_gles();
    char handlers[16] = "", logs[700] = "", gmem[16] = "";
    const bool diag = !strcmp(mesa, "mesa-any-gpu");
    if (diag) {
        /* Where Mesa's DLLs were loaded (the stand-ins, which do not load): the standard error they would have taken, the
           log's lines from it, and the standard error put back after. */
        static const char text[] = "a line on the DLLs' stderr\r\nand a second\n";
        HANDLE was = GetStdHandle(STD_ERROR_HANDLE), during;
        DWORD put = 0;
        int waited;
        bool began = mg_host_stderr_to_log_begin("mesa: ");
        during = GetStdHandle(STD_ERROR_HANDLE);
        if (began) WriteFile(during, text, (DWORD)sizeof(text) - 1, &put, NULL);
        mg_host_stderr_to_log_end();
        for (waited = 0; waited < 200 && g_mesa_piped < 2; waited++) Sleep(10);
        gl1_say(r, "  the DLLs' stderr: %s, %ld of 2 lines written to it in the log within %d ms, the standard error %s after",
                began && during != was ? "a pipe" : "not set", (long)g_mesa_piped, waited * 10,
                GetStdHandle(STD_ERROR_HANDLE) == was ? "put back" : "NOT put back");
        gl1_check(r, began && during != was && put == sizeof(text) - 1, "the DLLs about to load were given no stderr of the host's");
        gl1_check(r, g_mesa_piped == 2, "the lines written to the DLLs' stderr did not reach the log as \"mesa: <line>\"");
        gl1_check(r, GetStdHandle(STD_ERROR_HANDLE) == was, "the standard error was not put back after the DLLs loaded");
    }
    mg_log_set_sink(g_mesa_was, g_mesa_was_user);
    snprintf(path, sizeof(path), "%s/flags/mesa-any-gpu", scratch);
    mg_path_remove(path, NULL);
    snprintf(path, sizeof(path), "%s/flags/mesa-diag", scratch);
    mg_path_remove(path, NULL);
    snprintf(path, sizeof(path), "%s/flags/mesa-gmem", scratch);
    mg_path_remove(path, NULL);
    /* (The process's own environment, which Mesa's C runtime reads as it starts, not this program's C runtime's copy.) */
    GetEnvironmentVariableA("MESA_CRASH_HANDLERS", handlers, sizeof(handlers));
    GetEnvironmentVariableA("MESA_LOG_DIR", logs, sizeof(logs));
    GetEnvironmentVariableA("FD_D3DKMT_GMEM", gmem, sizeof(gmem));
    gl1_say(r, "  %s", g_mesa_line[0] ? g_mesa_line : "(the core said nothing of Mesa)");
    gl1_say(r, "  megler_gles: %s", gles ? gles : "(none)");
    gl1_say(r, "  the process's environment: MESA_CRASH_HANDLERS=%s MESA_LOG_DIR=%s FD_D3DKMT_GMEM=%s", handlers, logs, gmem);
    gl1_check(r, diag ? !strcmp(gmem, "1") : !gmem[0],
              diag ? "the flag mesa-gmem did not ask for GMEM (FD_D3DKMT_GMEM=1)" : "GMEM was asked for without the flag mesa-gmem");
    gl1_check(r, strstr(g_mesa_line, why) != NULL, "the fallback from Mesa was not said, or not for its reason");
    gl1_check(r, diag ? !strcmp(handlers, "1") && !strcmp(logs, megler_data_dir()) : !handlers[0] && !logs[0],
              diag ? "the flag mesa-diag did not ask for Mesa's crash handlers and its log files in the data folder"
                   : "Mesa's diagnosis was asked for without the flag mesa-diag");
    gl1_check(r, gles && !strcmp(gles, "angle"), "megler_gles does not say angle after the fallback");
    gl1_check(r, !mg_egl_is_mesa(), "the core takes its OpenGL ES for Mesa's");
}

int mg_angle_windows_run(const char *dir, const char *scratch, bool level_9_3, const char *mesa, mg_test_sink sink, void *user, int *checks,
                         bool (*label)(void *user, const char *ascii, u32 ink, u32 halo, int w, int h, u8 *rgba), void *label_user)
{
    enum { EGL_NONE_ = 0x3038, EGL_SURFACE_TYPE_ = 0x3033, EGL_PBUFFER_BIT_ = 1, EGL_RED_SIZE_ = 0x3024, EGL_GREEN_SIZE_ = 0x3023,
           EGL_BLUE_SIZE_ = 0x3022, EGL_ALPHA_SIZE_ = 0x3021, EGL_DEPTH_SIZE_ = 0x3025, EGL_WIDTH_ = 0x3057, EGL_HEIGHT_ = 0x3056,
           EGL_CONTEXT_CLIENT_VERSION_ = 0x3098 };
    typedef void *(*fn_get_display)(void *);
    typedef unsigned (*fn_initialize)(void *, int *, int *);
    typedef unsigned (*fn_choose)(void *, const int *, void **, int, int *);
    typedef void *(*fn_pbuffer)(void *, void *, const int *);
    typedef void *(*fn_create)(void *, void *, void *, const int *);
    typedef unsigned (*fn_make_current)(void *, void *, void *, void *);
    typedef unsigned (*fn_destroy)(void *, void *);
    typedef unsigned (*fn_query_context)(void *, void *, int, int *);
    static const int want[] = { EGL_SURFACE_TYPE_, EGL_PBUFFER_BIT_, EGL_RED_SIZE_, 8, EGL_GREEN_SIZE_, 8, EGL_BLUE_SIZE_, 8,
                                EGL_ALPHA_SIZE_, 8, EGL_DEPTH_SIZE_, 16, EGL_NONE_ };
    static const int size[] = { EGL_WIDTH_, GL1_SIZE, EGL_HEIGHT_, GL1_SIZE, EGL_NONE_ };
    static const int es1[] = { EGL_CONTEXT_CLIENT_VERSION_, 1, EGL_NONE_ };
    gl1_run r;
    gl1 f;
    mg_stat st;
    char path[700], flag[700];
    /* (The mode shader-cache[-again|-damaged]: ANGLE's translated shaders kept, alone, gl3_shader_cache; not Mesa's.) */
    const char *cache_mode = mesa && !strncmp(mesa, "shader-cache", 12) ? mesa : NULL;
    wchar_t wdir[600], full[600];
    void *d, *config = NULL, *pb = NULL, *ctx = NULL;
    int major = 0, minor = 0, n = 0, version = 0;
    const char *renderer, *gl_version;
    fn_get_display get_display;
    fn_initialize initialize;
    fn_choose choose;
    fn_pbuffer pbuffer;
    fn_create create;
    fn_make_current make_current;
    fn_destroy destroy_context, destroy_surface;
    fn_query_context query_context;
    if (cache_mode) mesa = NULL;
    memset(&r, 0, sizeof(r));
    r.f = &f;
    r.level = level_9_3 ? "9_3" : "own";
    r.pictures = scratch;
    r.compare = level_9_3;
    r.say = sink;
    r.user = user;
    r.label = label;
    r.label_user = label_user;
    snprintf(r.scene, sizeof(r.scene), "setting up");
    /* ANGLE from that folder: the core loads libGLESv2.dll and libEGL.dll by name (mg_egl.c, angle), as the package's. */
    snprintf(path, sizeof(path), "%s/libGLESv2.dll", dir);
    if (!mg_path_stat(path, &st, NULL)) {
        gl1_say(&r, "  FAIL no ANGLE in %s (python tools/build-angle.py --arch x64 makes one)", dir);
        *checks += 1;
        return 1;
    }
    MultiByteToWideChar(CP_UTF8, 0, dir, -1, wdir, (int)(sizeof(wdir) / sizeof(wdir[0])));
    if (!GetFullPathNameW(wdir, (DWORD)(sizeof(full) / sizeof(full[0])), full, NULL)) wcscpy(full, wdir);
    SetDllDirectoryW(full);
    if (mesa) gl1_mesa_ask(&r, mesa, scratch);
    get_display = (fn_get_display)mg_egl_host("eglGetDisplay");
    if (mesa) gl1_mesa_said(&r, mesa, scratch);
    initialize = (fn_initialize)mg_egl_host("eglInitialize");
    choose = (fn_choose)mg_egl_host("eglChooseConfig");
    pbuffer = (fn_pbuffer)mg_egl_host("eglCreatePbufferSurface");
    create = (fn_create)mg_egl_host("eglCreateContext");
    make_current = (fn_make_current)mg_egl_host("eglMakeCurrent");
    destroy_context = (fn_destroy)mg_egl_host("eglDestroyContext");
    destroy_surface = (fn_destroy)mg_egl_host("eglDestroySurface");
    query_context = (fn_query_context)mg_egl_host("eglQueryContext");
    /* The flag egl-level-9_3 makes the display at feature level 9_3 whatever this PC's graphics processor has. */
    snprintf(flag, sizeof(flag), "%s/flags", scratch);
    mg_path_mkdirs(flag);
    snprintf(flag, sizeof(flag), "%s/flags/egl-level-9_3", scratch);
    if (level_9_3) mg_file_write_all(flag, "", 0);
    else mg_path_remove(flag, NULL);
    gl1_say(&r, "OpenGL ES 1 on ANGLE (%s), Direct3D 11 at %s", dir, level_9_3 ? "feature level 9_3 (the flag egl-level-9_3)" : "this PC's own feature level");
    if (!get_display || !initialize || !choose || !pbuffer || !create || !make_current || !destroy_context || !destroy_surface || !query_context
        || !gl1_resolve(&f, host_gl)) {
        gl1_check(&r, false, "a function of EGL's or OpenGL ES 1's is missing");
        *checks += r.checks;
        return r.failed;
    }
    d = get_display(NULL);
    gl1_check(&r, d && initialize(d, &major, &minor), "no display");
    gl1_check(&r, d && choose(d, want, &config, 1, &n) && n == 1 && config, "no configuration of 8888 with depth for a pbuffer");
    if (r.failed) goto done;
    pb = pbuffer(d, config, size);
    ctx = create(d, config, NULL, es1);
    gl1_check(&r, pb && ctx, "no pbuffer or no context of version 1");
    if (r.failed) goto done;
    query_context(d, ctx, EGL_CONTEXT_CLIENT_VERSION_, &version);
    gl1_say(&r, "  the context asked for as version 1 is of version %d", version);
    gl1_check(&r, version == 1, "the context asked for as version 1 is not: made of version 2, as where ANGLE does not draw version 1 "
                                "(an ANGLE built before angle/0004? python tools/build-angle.py --arch x64)");
    gl1_check(&r, make_current(d, pb, pb, ctx) != 0, "the context could not be made current");
    if (r.failed) goto done;
    renderer = (const char *)f.GetString(GL_RENDERER_);
    gl_version = (const char *)f.GetString(GL_VERSION_);
    gl1_say(&r, "  EGL %d.%d, context version %d: %s; %s", major, minor, version, gl_version ? gl_version : "(no version)",
            renderer ? renderer : "(no renderer)");
    /* (ANGLE says "OpenGL ES 1.1 (ANGLE ...)", Android's own "OpenGL ES-CM 1.1".) */
    gl1_check(&r, gl_version && (!strncmp(gl_version, "OpenGL ES 1.", 12) || !strncmp(gl_version, "OpenGL ES-CM 1.", 15)), "GL_VERSION is not OpenGL ES 1.x");
    if (level_9_3) gl1_check(&r, renderer && strstr(renderer, "level_9_3") != NULL, "ANGLE's renderer is not of feature level 9_3");
    else gl1_check(&r, renderer && strstr(renderer, "level_9") == NULL, "ANGLE's renderer is of feature level 9_x without the flag");
    {
        /*
         * What an app's code is told of this PC's graphics processor (ndk/mg_gpuname.c), through the function it is given
         * (the test's own call, of no guest library's, is told as an app's is): Android's name of it, where one is known, by
         * its vendor; ANGLE's version as it is.
         */
        typedef const u8 *(*fn_string)(u32);
        fn_string told = (fn_string)mg_egl_resolve("glGetString");
        const char *host_vendor = (const char *)f.GetString(0x1F00);
        const char *told_renderer = told ? (const char *)told(GL_RENDERER_) : NULL, *told_vendor = told ? (const char *)told(0x1F00) : NULL;
        const char *told_version = told ? (const char *)told(GL_VERSION_) : NULL;
        char want_renderer[128], want_vendor[64];
        bool named = renderer && mg_gpu_android_name(renderer, host_vendor, want_renderer, sizeof(want_renderer), want_vendor, sizeof(want_vendor));
        gl1_say(&r, "  an app is told of \"%s\" by \"%s\"%s", told_renderer ? told_renderer : "(nothing)", told_vendor ? told_vendor : "(nothing)",
                named ? "" : " (no name of Android's is known for this one: ANGLE's own)");
        gl1_check(&r, told_renderer && told_vendor && (named ? !strcmp(told_renderer, want_renderer) && !strcmp(told_vendor, want_vendor) && strncmp(told_renderer, "ANGLE", 5)
                                                                  : !strcmp(told_renderer, renderer)),
                  "an app is not told Android's name of the graphics processor");
        gl1_check(&r, told_version && gl_version && !strcmp(told_version, gl_version), "an app is told another GL_VERSION than ANGLE's");
    }
    if (cache_mode) {
        gl3_shader_cache(&r, d, level_9_3, cache_mode);
        goto done;
    }
    gl1_scenes(&r);
    gl1_variants(&r);
    gl1_map_text(&r);
    gl1_shared(&r, d, ctx, pb, level_9_3);
    gl1_multisampled_pbuffer(&r, d, ctx, pb, level_9_3);
    gl1_taken_back(&r, d, pb);
    gl1_compressed_image(&r, d, ctx, pb, level_9_3);
    gl1_images_kept(&r, d, ctx, pb, level_9_3);
    gl1_out_of_memory(&r, d, ctx, pb, level_9_3);
    gl3_shadow_array(&r, d, ctx, pb, level_9_3);
    gl3_es32_names(&r, d, ctx, pb, level_9_3);
    gl3_trace_draws(&r, d, ctx, pb, level_9_3);
    gl3_vtf_fetch(&r, d, ctx, pb, level_9_3);
    gl3_program_binary(&r, d, ctx, pb, level_9_3);
    gl3_cube_given(&r, d, ctx, pb, level_9_3);
    gl3_cube_levels(&r, d, ctx, pb, level_9_3);
    gl3_mesh_buffers(&r, d, ctx, pb, level_9_3);
    gl3_uniform_ring(&r, d, ctx, pb, level_9_3);
    gl3_shared_textures(&r, d, ctx, pb, level_9_3);
    gl1_surface_control(&r, d, ctx, pb);
    if (level_9_3)
        gl1_say(&r, "  %d of its pictures compared with the PC's own level's%s", r.compared,
                r.compared ? "" : " (there were none: run it without 9_3 first, into the same folder)");
done:
    if (ctx) make_current(d, NULL, NULL, NULL);
    if (ctx) destroy_context(d, ctx);
    if (pb) destroy_surface(d, pb);
    mg_path_remove(flag, NULL);
    gl1_say(&r, "  OpenGL ES 1 at %s: %d checks, %d failed (pictures: %s/gles1-%s-*.bmp)", r.level, r.checks, r.failed, scratch, r.level);
    *checks += r.checks;
    return r.failed;
}

#else

int mg_angle_windows_run(const char *dir, const char *scratch, bool level_9_3, const char *mesa, mg_test_sink sink, void *user, int *checks,
                         bool (*label)(void *user, const char *ascii, u32 ink, u32 halo, int w, int h, u8 *rgba), void *label_user)
{
    (void)dir;
    (void)scratch;
    (void)level_9_3;
    (void)mesa;
    (void)checks;
    (void)label;
    (void)label_user;
    if (sink) sink("(ANGLE itself is not in this build of the tests: --angle-windows does nothing here; tools/build-tests.sh win runs it)", user);
    return 0;
}

#endif
