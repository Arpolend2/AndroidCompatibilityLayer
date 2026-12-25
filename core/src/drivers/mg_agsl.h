/*
 * AGSL, Android's shading language (android.graphics.RuntimeShader), run on the processor (mg_agsl.c).
 *
 * Megler's canvas is Direct2D's, which has no SkSL compiler to hand a RuntimeShader's program to. This runs the program
 * itself, pixel by pixel, into a bitmap the framework then fills with as a bitmap shader: what the paint covers gets the
 * colours the program works out, as on Android. The program is parsed once into a tree and run over 32 pixels at a time,
 * each node of the tree once for all of them (a lane each, with a mask where they part ways in an if, a loop or a
 * return), which is what makes it fast enough for a card's or a button's background; a big picture is shared among up to
 * four threads, row by row (mg_agsl_render).
 *
 * What is understood: the AGSL of Android 13 on -- uniforms of float, half, int and bool types, their vectors and matrices
 * and arrays of them, layout(color) uniforms, uniform shader inputs and their eval(), functions (in, out and inout
 * parameters, no recursion, as SkSL allows none), local variables and constants, if/else, for and while loops, break,
 * continue and return, the ternary and every operator of GLSL ES, swizzles (with SkSL's 0 and 1), constructors, and the
 * built-in functions of GLSL ES 1.0 with SkSL's saturate, unpremul, toLinearSrgb and fromLinearSrgb. Not: structs, a
 * ColorFilter or Blender input, a main of another form than half4 main(float2). A program with them is refused
 * (mg_agsl_new: NULL and why), and the framework falls back as before.
 *
 * Colours: what main returns and what eval() gives are premultiplied, as in AGSL; a layout(color) uniform is given
 * unpremultiplied (setColorUniform); the working colour space is sRGB.
 */
#ifndef MG_AGSL_H
#define MG_AGSL_H

#include "../mg_base.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mg_agsl mg_agsl;

/* A program compiled, with its uniforms all zero and its inputs transparent; NULL with the reason in err when it cannot be. */
mg_agsl *mg_agsl_new(const char *src, char *err, size_t cap);
void mg_agsl_free(mg_agsl *s);

/* What a name is in the program. */
enum { MG_AGSL_NONE = 0, MG_AGSL_FLOAT = 1, MG_AGSL_INT = 2, MG_AGSL_COLOR = 3, MG_AGSL_SHADER = 4 };
int mg_agsl_kind(const mg_agsl *s, const char *name);

/*
 * A uniform's values (setFloatUniform, setIntUniform: matrices column by column, arrays element by element); fewer than it
 * has leave the rest as they are, more are left out. False: no uniform of the name and kind (a bool uniform takes ints).
 */
bool mg_agsl_set_floats(mg_agsl *s, const char *name, const float *v, int n);
bool mg_agsl_set_ints(mg_agsl *s, const char *name, const i32 *v, int n);
/* A layout(color) uniform: 0xAARRGGBB, not premultiplied. */
bool mg_agsl_set_color(mg_agsl *s, const char *name, u32 argb);

/*
 * An input shader (setInputShader). An image: premultiplied 0xAARRGGBB, `stride` bytes a row, copied unless (id, version)
 * are the ones it has already (0 for both: always copied); tiles as Shader.TileMode's ordinals (0 CLAMP, 1 REPEAT,
 * 2 MIRROR, 3 DECAL) for x and y; filter: bilinear, else the nearest pixel. A program: another instance, which must
 * outlive this one's use of it. `inv`: the input's local matrix inverted, as an affine (x' = m0 x + m1 y + m2,
 * y' = m3 x + m4 y + m5), or NULL for none. None: transparent wherever it is read.
 */
bool mg_agsl_child_image(mg_agsl *s, const char *name, const u32 *px, int w, int h, int stride, u32 id, u32 version,
                         int tile_x, int tile_y, bool filter, const float *inv);
bool mg_agsl_child_shader(mg_agsl *s, const char *name, mg_agsl *child, const float *inv);
bool mg_agsl_child_none(mg_agsl *s, const char *name);

/* A number that changes whenever a uniform or an input of it, or of the programs it reads, does: for a cache of renders. */
u64 mg_agsl_serial(const mg_agsl *s);

/*
 * The program run for every pixel of a w x h picture, written there premultiplied as 0xAARRGGBB (B, G, R, A in memory),
 * `stride` bytes a row. The pixel (x, y)'s centre, (x + 0.5, y + 0.5), goes through the affine m to the coordinates main
 * is given. False, and the picture transparent, when the program ran away (a loop of too many turns, inputs nested too
 * deep).
 */
bool mg_agsl_render(mg_agsl *s, u32 *px, int w, int h, int stride, const float *m);

#ifdef __cplusplus
}
#endif

#endif
