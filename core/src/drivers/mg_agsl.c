/*
 * AGSL run on the processor: android.graphics.RuntimeShader's program for the pixels a paint with it covers (mg_agsl.h
 * says what is understood and why it is here).
 *
 * The program is parsed into a tree whose every expression has a place of its own in one block of memory ("slots", a float
 * per component, as many as the program needs, no recursion being allowed); a variable's place is its own, and an
 * expression that only names a variable or a part of one (v, v.xy, m[1], a[2]) reads it there ("alias") instead of
 * copying it. It runs over L pixels at once: a slot is L floats, one a pixel ("lane"), and every node of the tree is done
 * for all of them in one go, a loop the compiler can vectorise. Where the pixels part ways (an if, the ternary, && and ||,
 * a loop's condition, break, continue, return) a mask says which lanes go on: what is computed is computed for every
 * lane, only what is stored (an assignment, a declaration, a return value, an out parameter) is stored for the lanes of
 * the mask. Ints and bools live in the same floats (bools 0 and 1, ints whole numbers).
 */
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../host/mg_host.h"
#include "mg_agsl.h"

#define L 32                            /* lanes: pixels run at once */
#define MAX_CHILD 16
#define MAX_PARAMS 16
#define MAX_DEPTH 8                     /* inputs that are programs, nested */
#define MAX_CALLS 32                    /* calls nested (none recurse in a valid program) */
#define MAX_TURNS 65536                 /* a loop's turns in one run of L pixels */

/* ------------------------------------------------------------------ types */

enum { B_VOID, B_FLOAT, B_INT, B_BOOL, B_SHADER };

typedef struct aty {
    u8 base;
    u8 rows;                            /* a vector's size, a matrix's column's; 1 for a scalar */
    u8 cols;                            /* a matrix's columns; 1 otherwise */
    u16 arr;                            /* an array's length; 0 for none */
} aty;

static aty ty(int base, int rows, int cols) { aty t; t.base = (u8)base; t.rows = (u8)rows; t.cols = (u8)cols; t.arr = 0; return t; }
static int comps(aty t) { return t.rows * t.cols; }
static int tsize(aty t) { return comps(t) * (t.arr ? t.arr : 1); }
static bool same_shape(aty a, aty b) { return a.rows == b.rows && a.cols == b.cols && a.arr == b.arr; }
static bool same_type(aty a, aty b) { return a.base == b.base && same_shape(a, b); }
static bool is_scalar(aty t) { return t.rows == 1 && t.cols == 1 && !t.arr; }
static bool is_matrix(aty t) { return t.cols > 1 && !t.arr; }
static bool is_vector(aty t) { return t.cols == 1 && t.rows > 1 && !t.arr; }

/* ------------------------------------------------------------------ arena */

typedef struct ablock {
    struct ablock *next;
    size_t used, cap;
} ablock;

static void *aalloc(ablock **ar, size_t n)
{
    ablock *b = *ar;
    void *p;
    n = (n + 7) & ~(size_t)7;
    if (!b || b->used + n > b->cap) {
        size_t cap = n > 16384 ? n : 16384;
        b = (ablock *)calloc(1, sizeof(ablock) + cap + 8);
        if (!b) return NULL;
        b->cap = cap;
        b->next = *ar;
        *ar = b;
    }
    p = (u8 *)(b + 1) + b->used;
    b->used += n;
    return p;
}

static void afree(ablock *b)
{
    while (b) {
        ablock *next = b->next;
        free(b);
        b = next;
    }
}

/* ------------------------------------------------------------------ the tree */

enum {
    E_CONST, E_VAR, E_CONV, E_SWZ, E_INDEX, E_NEG, E_NOT, E_BNOT, E_BIN, E_MATMUL, E_LOGIC, E_TERN, E_ASSIGN, E_POSTINC,
    E_CALL, E_BUILTIN, E_CTOR, E_EVAL,
    S_BLOCK, S_EXPR, S_DECL, S_IF, S_FOR, S_WHILE, S_DO, S_RET, S_BRK, S_CONT
};

enum { OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD, OP_LT, OP_GT, OP_LE, OP_GE, OP_EQ, OP_NE, OP_BAND, OP_BOR, OP_BXOR, OP_SHL, OP_SHR,
       OP_LAND, OP_LOR, OP_LXOR };

typedef struct var var;
typedef struct func func;
typedef struct node node;

/* Where an assignment stores: a variable's slots from base, the components by map (or one after another), the element
   picked per lane by dyn where the index is not a constant. */
typedef struct lref {
    int base, n;
    bool contig;
    u8 map[4];
    node *dyn;
    int stride, dyn_n;
} lref;

struct var {
    const char *name;
    aty t;
    int slot;
    bool uniform, is_const;
    u8 qual;                            /* a parameter's: 0 in, 1 out, 2 inout */
    node *cinit;                        /* a const's initial value, for constant indices and sizes */
};

struct func {
    const char *name;
    aty ret;
    int np;
    var *p[MAX_PARAMS];
    node *body;
    int ret_slot;
    func *next;
};

struct node {
    u8 k, op;
    bool alias;                         /* its value is where slot says, nothing to do */
    u8 nsw;
    signed char sw[4];                  /* a swizzle's components; -1 a 0, -2 a 1 (SkSL's) */
    aty t;
    int slot, slot2;
    int nk;
    node **kids;
    node *a, *b, *c, *d;
    var *v;
    func *f;
    lref *ref;                          /* E_ASSIGN, E_POSTINC; E_CALL: one per parameter (out, inout) */
    float *cv;                          /* E_CONST */
    int child;                          /* E_EVAL */
};

typedef struct uni {
    const char *name;
    aty t;
    int slot, off;                      /* off: its values' place in uval */
    bool color;
} uni;

typedef struct cst {
    int slot, n;
    const float *v;
} cst;

typedef struct childst {
    int kind;                           /* 0 none, 1 image, 2 program */
    u32 *px;
    int w, h;
    u32 id, version;
    int tx, ty;
    bool filter;
    bool has_inv;
    float inv[6];
    mg_agsl *sh;
} childst;

struct mg_agsl {
    ablock *ar;
    int nslots;
    func *main;
    var *coord;
    uni *u;
    int nu;
    float *uval;
    int nuval;
    const char *cname[MAX_CHILD];
    childst ch[MAX_CHILD];
    int nchild;
    cst *k;
    int nk;
    node **ginit;                       /* global variables' declarations, run before main */
    int nginit;
    u64 serial;
    float *mem;
    bool busy, aborted;
};

/* ------------------------------------------------------------------ tokens */

enum { K_EOF, K_ID, K_INT, K_FLT, K_OP };

typedef struct tok {
    int k, n, line;
    const char *s;
    double v;
} tok;

typedef struct scope_ent {
    var *v;
    int depth;
} scope_ent;

typedef struct P {
    mg_agsl *s;
    tok *t;
    int nt, i;
    jmp_buf jb;
    char *err;
    size_t cap;
    scope_ent *sv;
    int nsv, capsv, depth;
    func *funcs;
    func *cur;
    uni ubuf[64];
    int nu, nuval;
    cst kbuf[512];
    int nk;
    node *gbuf[64];
    int ng;
} P;

static void fail(P *p, const char *fmt, ...)
{
    va_list ap;
    int line = p->t && p->i < p->nt ? p->t[p->i].line : 0;
    size_t at;
    if (p->err && p->cap) {
        snprintf(p->err, p->cap, "line %d: ", line);
        at = strlen(p->err);
        va_start(ap, fmt);
        if (at < p->cap) vsnprintf(p->err + at, p->cap - at, fmt, ap);
        va_end(ap);
    }
    longjmp(p->jb, 1);
}

static void *nalloc(P *p, size_t n)
{
    void *m = aalloc(&p->s->ar, n);
    if (!m) fail(p, "no memory");
    return m;
}

static bool is_id0(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
static bool is_digit(int c) { return c >= '0' && c <= '9'; }

static const char *const OPS3[] = { "<<=", ">>=" };
static const char *const OPS2[] = { "++", "--", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "==", "!=", "<=", ">=", "&&",
                                    "||", "^^", "<<", ">>" };

static void lex(P *p, const char *src)
{
    const char *s = src;
    int line = 1, cap = 256;
    size_t i;
    p->t = (tok *)malloc(sizeof(tok) * (size_t)cap);
    if (!p->t) fail(p, "no memory");
    p->nt = 0;
    for (;;) {
        tok t;
        memset(&t, 0, sizeof(t));
        while (*s) {
            if (*s == '\n') { line++; s++; }
            else if (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\f' || *s == '\v') s++;
            else if (s[0] == '/' && s[1] == '/') { while (*s && *s != '\n') s++; }
            else if (s[0] == '/' && s[1] == '*') {
                s += 2;
                while (*s && !(s[0] == '*' && s[1] == '/')) { if (*s == '\n') line++; s++; }
                if (*s) s += 2;
            } else if (*s == '#') { while (*s && *s != '\n') s++; }
            else break;
        }
        t.line = line;
        t.s = s;
        if (!*s) {
            t.k = K_EOF;
        } else if (is_id0((unsigned char)*s)) {
            while (is_id0((unsigned char)*s) || is_digit((unsigned char)*s)) s++;
            t.k = K_ID;
        } else if (is_digit((unsigned char)*s) || (*s == '.' && is_digit((unsigned char)s[1]))) {
            double v = 0;
            bool flt = false;
            if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
                s += 2;
                for (;; s++) {
                    int d = is_digit((unsigned char)*s) ? *s - '0' : (*s >= 'a' && *s <= 'f') ? *s - 'a' + 10 : (*s >= 'A' && *s <= 'F') ? *s - 'A' + 10 : -1;
                    if (d < 0) break;
                    v = v * 16 + d;
                }
            } else {
                while (is_digit((unsigned char)*s)) v = v * 10 + (*s++ - '0');
                if (*s == '.') {
                    double f = 0.1;
                    flt = true;
                    s++;
                    while (is_digit((unsigned char)*s)) { v += (*s++ - '0') * f; f *= 0.1; }
                }
                if ((*s == 'e' || *s == 'E') && (is_digit((unsigned char)s[1]) || ((s[1] == '-' || s[1] == '+') && is_digit((unsigned char)s[2])))) {
                    int e = 0, sign = 1;
                    flt = true;
                    s++;
                    if (*s == '-') { sign = -1; s++; } else if (*s == '+') s++;
                    while (is_digit((unsigned char)*s)) e = e * 10 + (*s++ - '0');
                    v *= pow(10.0, sign * e);
                }
            }
            if (*s == 'f' || *s == 'F' || *s == 'h' || *s == 'H') { flt = true; s++; }
            else if (*s == 'u' || *s == 'U') s++;
            t.k = flt ? K_FLT : K_INT;
            t.v = v;
        } else {
            t.k = K_OP;
            for (i = 0; i < sizeof(OPS3) / sizeof(OPS3[0]) && t.n == 0; i++)
                if (!strncmp(s, OPS3[i], 3)) t.n = 3;
            for (i = 0; i < sizeof(OPS2) / sizeof(OPS2[0]) && t.n == 0; i++)
                if (!strncmp(s, OPS2[i], 2)) t.n = 2;
            if (!t.n) {
                if (!strchr("+-*/%<>=!~&|^?:;,.(){}[]", *s)) {
                    p->i = p->nt;
                    fail(p, "a character AGSL has not: '%c'", *s);
                }
                t.n = 1;
            }
            s += t.n;
        }
        if (t.k != K_OP && t.k != K_EOF) t.n = (int)(s - t.s);
        if (p->nt == cap) {
            tok *more;
            cap *= 2;
            more = (tok *)realloc(p->t, sizeof(tok) * (size_t)cap);
            if (!more) fail(p, "no memory");
            p->t = more;
        }
        p->t[p->nt++] = t;
        if (t.k == K_EOF) break;
    }
}

static tok *pk(P *p) { return &p->t[p->i]; }
static tok *pkn(P *p, int k) { return &p->t[p->i + k < p->nt ? p->i + k : p->nt - 1]; }
static bool tis(const tok *t, const char *s) { size_t n = strlen(s); return (t->k == K_OP || t->k == K_ID) && (size_t)t->n == n && !memcmp(t->s, s, n); }
static bool at(P *p, const char *s) { return tis(pk(p), s); }
static bool accept(P *p, const char *s)
{
    if (!at(p, s)) return false;
    p->i++;
    return true;
}
static void expect(P *p, const char *s)
{
    if (!accept(p, s)) fail(p, "'%s' expected, not '%.*s'", s, pk(p)->n ? pk(p)->n : 3, pk(p)->n ? pk(p)->s : "end");
}
static const char *ident(P *p)
{
    tok *t = pk(p);
    char *s;
    if (t->k != K_ID) fail(p, "a name expected, not '%.*s'", t->n ? t->n : 3, t->n ? t->s : "end");
    s = (char *)nalloc(p, (size_t)t->n + 1);
    memcpy(s, t->s, (size_t)t->n);
    p->i++;
    return s;
}

/* A type's name: float, half4, int2, bool3, float3x3, vec4, ivec2, mat4, mat2x3, void. */
static bool type_name(const tok *t, aty *out)
{
    char b[16];
    const char *rest;
    int base;
    bool glsl = false, mat = false;
    if (t->k != K_ID || t->n >= (int)sizeof(b)) return false;
    memcpy(b, t->s, (size_t)t->n);
    b[t->n] = 0;
    if (!strcmp(b, "void")) { *out = ty(B_VOID, 1, 1); return true; }
    if (!strncmp(b, "float", 5)) { base = B_FLOAT; rest = b + 5; }
    else if (!strncmp(b, "half", 4)) { base = B_FLOAT; rest = b + 4; }
    else if (!strncmp(b, "ushort", 6)) { base = B_INT; rest = b + 6; }
    else if (!strncmp(b, "short", 5)) { base = B_INT; rest = b + 5; }
    else if (!strncmp(b, "uint", 4)) { base = B_INT; rest = b + 4; }
    else if (!strncmp(b, "int", 3)) { base = B_INT; rest = b + 3; }
    else if (!strncmp(b, "bool", 4)) { base = B_BOOL; rest = b + 4; }
    else if (!strncmp(b, "vec", 3)) { base = B_FLOAT; rest = b + 3; glsl = true; }
    else if (!strncmp(b, "ivec", 4)) { base = B_INT; rest = b + 4; glsl = true; }
    else if (!strncmp(b, "bvec", 4)) { base = B_BOOL; rest = b + 4; glsl = true; }
    else if (!strncmp(b, "mat", 3)) { base = B_FLOAT; rest = b + 3; glsl = true; mat = true; }
    else return false;
    if (!rest[0]) {
        if (glsl) return false;
        *out = ty(base, 1, 1);
        return true;
    }
    if (rest[0] < '2' || rest[0] > '4') return false;
    if (!rest[1]) {
        *out = mat ? ty(base, rest[0] - '0', rest[0] - '0') : ty(base, rest[0] - '0', 1);
        return true;
    }
    if (rest[1] == 'x' && rest[2] >= '2' && rest[2] <= '4' && !rest[3] && base == B_FLOAT && (mat || !glsl)) {
        *out = ty(base, rest[2] - '0', rest[0] - '0');   /* floatCxR: C columns of R rows */
        return true;
    }
    return false;
}

static bool skip_word(const tok *t)
{
    static const char *const words[] = { "highp", "mediump", "lowp", "inline", "noinline", "flat", "noperspective", "$pure", "es3" };
    size_t i;
    for (i = 0; i < sizeof(words) / sizeof(words[0]); i++)
        if (tis(t, words[i])) return true;
    return false;
}

/* ------------------------------------------------------------------ scopes and slots */

static int slots(P *p, int n)
{
    int at = p->s->nslots;
    p->s->nslots += n;
    if (p->s->nslots > 1 << 20) fail(p, "a program too big");
    return at;
}

static void scope_push(P *p) { p->depth++; }
static void scope_pop(P *p)
{
    while (p->nsv && p->sv[p->nsv - 1].depth == p->depth) p->nsv--;
    p->depth--;
}

static var *lookup(P *p, const char *name, int n)
{
    int i;
    for (i = p->nsv - 1; i >= 0; i--)
        if ((int)strlen(p->sv[i].v->name) == n && !memcmp(p->sv[i].v->name, name, (size_t)n)) return p->sv[i].v;
    return NULL;
}

static var *declare(P *p, const char *name, aty t, bool give_slots)
{
    var *v;
    int i;
    for (i = p->nsv - 1; i >= 0 && p->sv[i].depth == p->depth; i--)
        if (!strcmp(p->sv[i].v->name, name)) fail(p, "'%s' declared twice", name);
    v = (var *)nalloc(p, sizeof(var));
    v->name = name;
    v->t = t;
    v->slot = give_slots ? slots(p, tsize(t)) : -1;
    if (p->nsv == p->capsv) {
        scope_ent *more;
        p->capsv = p->capsv ? p->capsv * 2 : 64;
        more = (scope_ent *)realloc(p->sv, sizeof(scope_ent) * (size_t)p->capsv);
        if (!more) fail(p, "no memory");
        p->sv = more;
    }
    p->sv[p->nsv].v = v;
    p->sv[p->nsv].depth = p->depth;
    p->nsv++;
    return v;
}

/* ------------------------------------------------------------------ making nodes */

static node *mk(P *p, int k, aty t)
{
    node *e = (node *)nalloc(p, sizeof(node));
    e->k = (u8)k;
    e->t = t;
    e->slot = -1;
    return e;
}

static node *temp(P *p, int k, aty t)
{
    node *e = mk(p, k, t);
    if (t.base != B_VOID && t.base != B_SHADER) e->slot = slots(p, tsize(t));
    return e;
}

static node *mkconst(P *p, aty t, const float *v)
{
    node *e = mk(p, E_CONST, t);
    int n = tsize(t);
    float *cv = (float *)nalloc(p, sizeof(float) * (size_t)n);
    memcpy(cv, v, sizeof(float) * (size_t)n);
    e->cv = cv;
    e->slot = slots(p, n);
    e->alias = true;
    if (p->nk == (int)(sizeof(p->kbuf) / sizeof(p->kbuf[0]))) fail(p, "too many constants");
    p->kbuf[p->nk].slot = e->slot;
    p->kbuf[p->nk].n = n;
    p->kbuf[p->nk].v = cv;
    p->nk++;
    return e;
}

static node *mkscalar(P *p, int base, float v) { return mkconst(p, ty(base, 1, 1), &v); }

/* The value converted to another base type of the same shape (int to float, float to int, to and from bool). */
static node *conv(P *p, node *e, int base)
{
    node *c;
    aty t;
    if (e->t.base == base) return e;
    if (e->t.base == B_VOID || e->t.base == B_SHADER || base == B_VOID || base == B_SHADER) fail(p, "a value of no type where one is wanted");
    if (e->k == E_CONST) {
        int i, n = tsize(e->t);
        float buf[64];
        if (n <= 64) {
            for (i = 0; i < n; i++) {
                float v = e->cv[i];
                buf[i] = base == B_BOOL ? (v != 0) : base == B_INT ? (float)(int)v : v;
            }
            t = e->t;
            t.base = (u8)base;
            return mkconst(p, t, buf);
        }
    }
    t = e->t;
    t.base = (u8)base;
    c = temp(p, E_CONV, t);
    c->a = e;
    return c;
}

/* The value as type t: same shape, base converted. */
static node *coerce(P *p, node *e, aty t, const char *what)
{
    if (!same_shape(e->t, t)) fail(p, "%s: a value of another shape", what);
    if (e->t.base != t.base) {
        if (t.base == B_BOOL || e->t.base == B_BOOL) fail(p, "%s: a bool where a number is wanted, or the other way", what);
        e = conv(p, e, t.base);
    }
    return e;
}

/* An int known when compiling: a literal, a const of one, simple arithmetic on them. */
static bool const_int(node *e, int *out)
{
    int a, b;
    if (!e) return false;
    switch (e->k) {
    case E_CONST:
        if (!is_scalar(e->t)) return false;
        *out = (int)e->cv[0];
        return true;
    case E_VAR:
        return e->v->is_const && e->v->cinit && const_int(e->v->cinit, out);
    case E_CONV:
        return const_int(e->a, out);
    case E_NEG:
        if (!const_int(e->a, &a)) return false;
        *out = -a;
        return true;
    case E_BIN:
        if (!const_int(e->a, &a) || !const_int(e->b, &b)) return false;
        switch (e->op) {
        case OP_ADD: *out = a + b; return true;
        case OP_SUB: *out = a - b; return true;
        case OP_MUL: *out = a * b; return true;
        case OP_DIV: if (!b) return false; *out = a / b; return true;
        default: return false;
        }
    default:
        return false;
    }
}

static void mkref(P *p, node *e, lref *r)
{
    switch (e->k) {
    case E_VAR:
        if (e->v->uniform) fail(p, "the uniform '%s' is written", e->v->name);
        if (e->v->is_const) fail(p, "the const '%s' is written", e->v->name);
        if (e->v->t.base == B_SHADER) fail(p, "a shader is written");
        memset(r, 0, sizeof(*r));
        r->base = e->v->slot;
        r->n = tsize(e->t);
        r->contig = true;
        return;
    case E_SWZ: {
        lref in;
        int i, j;
        mkref(p, e->a, &in);
        if (!in.contig && in.n < 1) fail(p, "a swizzle not written");
        for (i = 0; i < e->nsw; i++) {
            if (e->sw[i] < 0) fail(p, "a swizzle with 0 or 1 is written");
            for (j = 0; j < i; j++)
                if (e->sw[j] == e->sw[i]) fail(p, "a swizzle that repeats a component is written");
        }
        *r = in;
        r->contig = false;
        r->n = e->nsw;
        for (i = 0; i < e->nsw; i++) r->map[i] = (u8)(in.contig ? e->sw[i] : in.map[(int)e->sw[i]]);
        return;
    }
    case E_INDEX: {
        lref in;
        int k, esz = tsize(e->t);
        int count = e->a->t.arr ? e->a->t.arr : is_matrix(e->a->t) ? e->a->t.cols : e->a->t.rows;
        mkref(p, e->a, &in);
        if (!in.contig) fail(p, "an index into a swizzle is written");
        *r = in;
        r->n = esz;
        if (const_int(e->b, &k)) {
            if (k < 0 || k >= count) fail(p, "an index out of range");
            if (in.dyn) fail(p, "a constant index under one that is not, written");
            r->base += k * esz;
        } else {
            if (in.dyn) fail(p, "two indices that are not constants, written");
            r->dyn = e->b;
            r->stride = esz;
            r->dyn_n = count;
        }
        return;
    }
    default:
        fail(p, "something that is not a variable is written");
    }
}

static aty elem_type(aty t)
{
    if (t.arr) { t.arr = 0; return t; }
    if (is_matrix(t)) return ty(t.base, t.rows, 1);
    return ty(t.base, 1, 1);
}

static node *mkindex(P *p, node *a, node *idx)
{
    node *e;
    int k, count;
    aty et;
    if (a->t.base == B_SHADER || (is_scalar(a->t) && !a->t.arr)) fail(p, "an index into something that has no elements");
    if (!is_scalar(idx->t) || idx->t.base == B_BOOL) fail(p, "an index that is not a number");
    idx = conv(p, idx, B_INT);
    et = elem_type(a->t);
    count = a->t.arr ? a->t.arr : is_matrix(a->t) ? a->t.cols : a->t.rows;
    if (const_int(idx, &k)) {
        if (k < 0 || k >= count) fail(p, "the index %d out of range (%d)", k, count);
        if (a->alias) {
            e = mk(p, E_INDEX, et);
            e->a = a;
            e->b = idx;
            e->alias = true;
            e->slot = a->slot + k * tsize(et);
            return e;
        }
    }
    e = temp(p, E_INDEX, et);
    e->a = a;
    e->b = idx;
    return e;
}

static int swz_comp(char c)
{
    switch (c) {
    case 'x': case 'r': case 's': return 0;
    case 'y': case 'g': case 't': return 1;
    case 'z': case 'b': case 'p': return 2;
    case 'w': case 'a': case 'q': return 3;
    case '0': return -1;
    case '1': return -2;
    default: return -3;
    }
}

static node *mkswz(P *p, node *a, const char *s, int n)
{
    node *e;
    int i, size = a->t.rows;
    bool contig = true;
    if (a->t.arr || is_matrix(a->t) || a->t.base == B_SHADER || a->t.base == B_VOID) fail(p, "a swizzle of something that is not a vector");
    if (n < 1 || n > 4) fail(p, "a swizzle of %d components", n);
    e = mk(p, E_SWZ, ty(a->t.base, n, 1));
    e->a = a;
    e->nsw = (u8)n;
    for (i = 0; i < n; i++) {
        int c = swz_comp(s[i]);
        if (c == -3 || c >= size) fail(p, "the swizzle '.%.*s'", n, s);
        e->sw[i] = (signed char)c;
        if (c < 0 || c != e->sw[0] + i) contig = false;
    }
    if (contig && a->alias) {
        e->alias = true;
        e->slot = a->slot + e->sw[0];
    } else {
        e->slot = slots(p, n);
    }
    return e;
}

static void unify(P *p, node **a, node **b)
{
    int ba = (*a)->t.base, bb = (*b)->t.base;
    if (ba == bb) return;
    if (ba == B_BOOL || bb == B_BOOL) fail(p, "a bool with a number");
    if (ba == B_FLOAT) *b = conv(p, *b, B_FLOAT);
    else *a = conv(p, *a, B_FLOAT);
}

static void need_value(P *p, node *e)
{
    if (e->t.base == B_VOID || e->t.base == B_SHADER) fail(p, "a value expected");
}

static node *mkbin(P *p, int op, node *a, node *b)
{
    node *e;
    aty t;
    need_value(p, a);
    need_value(p, b);
    if (a->t.arr || b->t.arr) {
        if (op != OP_EQ && op != OP_NE) fail(p, "arithmetic on an array");
    }
    if (op == OP_LAND || op == OP_LOR || op == OP_LXOR) {
        if (a->t.base != B_BOOL || b->t.base != B_BOOL || !is_scalar(a->t) || !is_scalar(b->t)) fail(p, "&&, || or ^^ of something not a bool");
        e = temp(p, E_LOGIC, ty(B_BOOL, 1, 1));
        e->op = (u8)op;
        e->a = a;
        e->b = b;
        return e;
    }
    if (op == OP_EQ || op == OP_NE) {
        unify(p, &a, &b);
        if (!same_shape(a->t, b->t)) fail(p, "== or != of values of other shapes");
        e = temp(p, E_BIN, ty(B_BOOL, 1, 1));
        e->op = (u8)op;
        e->a = a;
        e->b = b;
        return e;
    }
    if (op == OP_LT || op == OP_GT || op == OP_LE || op == OP_GE) {
        if (!is_scalar(a->t) || !is_scalar(b->t) || a->t.base == B_BOOL || b->t.base == B_BOOL) fail(p, "a comparison of what is not a number");
        unify(p, &a, &b);
        e = temp(p, E_BIN, ty(B_BOOL, 1, 1));
        e->op = (u8)op;
        e->a = a;
        e->b = b;
        return e;
    }
    if (a->t.base == B_BOOL || b->t.base == B_BOOL) fail(p, "arithmetic on a bool");
    if (op == OP_BAND || op == OP_BOR || op == OP_BXOR || op == OP_SHL || op == OP_SHR) {
        if (a->t.base != B_INT || b->t.base != B_INT || is_matrix(a->t) || is_matrix(b->t)) fail(p, "a bit operation on what is not an int");
    } else {
        unify(p, &a, &b);
    }
    if (op == OP_MUL && (is_matrix(a->t) || is_matrix(b->t)) && !is_scalar(a->t) && !is_scalar(b->t)) {
        /* linear algebra: matrix * vector, vector * matrix, matrix * matrix */
        if (is_matrix(a->t) && is_vector(b->t)) {
            if (a->t.cols != b->t.rows) fail(p, "a matrix times a vector of another size");
            t = ty(B_FLOAT, a->t.rows, 1);
        } else if (is_vector(a->t) && is_matrix(b->t)) {
            if (a->t.rows != b->t.rows) fail(p, "a vector times a matrix of another size");
            t = ty(B_FLOAT, b->t.cols, 1);
        } else if (is_matrix(a->t) && is_matrix(b->t)) {
            if (a->t.cols != b->t.rows) fail(p, "matrices of sizes that do not multiply");
            t = ty(B_FLOAT, a->t.rows, b->t.cols);
        } else {
            fail(p, "a product of a matrix and something else");
            t = a->t;
        }
        e = temp(p, E_MATMUL, t);
        e->a = a;
        e->b = b;
        return e;
    }
    if (is_scalar(a->t)) t = b->t;
    else if (is_scalar(b->t)) t = a->t;
    else {
        if (!same_shape(a->t, b->t)) fail(p, "arithmetic on values of other shapes");
        t = a->t;
    }
    t.base = a->t.base == B_FLOAT || b->t.base == B_FLOAT ? B_FLOAT : B_INT;
    if (op == OP_SHL || op == OP_SHR || op == OP_BAND || op == OP_BOR || op == OP_BXOR) t.base = B_INT;
    e = temp(p, E_BIN, t);
    e->op = (u8)op;
    e->a = a;
    e->b = b;
    return e;
}

static node *mkassign(P *p, node *lhs, node *rhs)
{
    node *e;
    lref *r = (lref *)nalloc(p, sizeof(lref));
    mkref(p, lhs, r);
    need_value(p, rhs);
    rhs = coerce(p, rhs, lhs->t, "an assignment");
    e = mk(p, E_ASSIGN, lhs->t);
    e->a = lhs;
    e->b = rhs;
    e->ref = r;
    if (rhs->alias && !r->contig) {
        e->slot2 = 1;                   /* through a copy of its own: the right side may be what the left writes */
        e->slot = slots(p, tsize(lhs->t));
    } else {
        e->slot = rhs->slot;
    }
    return e;
}

/* ------------------------------------------------------------------ built-in functions */

enum {
    BI_RADIANS, BI_DEGREES, BI_SIN, BI_COS, BI_TAN, BI_ASIN, BI_ACOS, BI_ATAN, BI_SINH, BI_COSH, BI_TANH, BI_ASINH, BI_ACOSH,
    BI_ATANH, BI_EXP, BI_LOG, BI_EXP2, BI_LOG2, BI_SQRT, BI_INVSQRT, BI_ABS, BI_SIGN, BI_FLOOR, BI_CEIL, BI_FRACT, BI_TRUNC,
    BI_ROUND, BI_ROUNDEVEN, BI_SATURATE,
    BI_UNARY_END,
    BI_POW, BI_ATAN2, BI_MOD, BI_MIN, BI_MAX, BI_STEP, BI_CLAMP, BI_MIX, BI_SMOOTHSTEP,
    BI_CW_END,
    BI_SELECT, BI_LENGTH, BI_DISTANCE, BI_DOT, BI_CROSS, BI_NORMALIZE, BI_FACEFORWARD, BI_REFLECT, BI_REFRACT, BI_MATCOMPMULT,
    BI_TRANSPOSE, BI_INVERSE, BI_DETERMINANT, BI_LT, BI_LE, BI_GT, BI_GE, BI_EQ, BI_NE, BI_ANY, BI_ALL, BI_NOT, BI_UNPREMUL,
    BI_TOLINEAR, BI_FROMLINEAR
};

static const struct bi { const char *name; int id, nmin, nmax; } BUILTINS[] = {
    { "radians", BI_RADIANS, 1, 1 }, { "degrees", BI_DEGREES, 1, 1 }, { "sin", BI_SIN, 1, 1 }, { "cos", BI_COS, 1, 1 },
    { "tan", BI_TAN, 1, 1 }, { "asin", BI_ASIN, 1, 1 }, { "acos", BI_ACOS, 1, 1 }, { "atan", BI_ATAN, 1, 2 },
    { "sinh", BI_SINH, 1, 1 }, { "cosh", BI_COSH, 1, 1 }, { "tanh", BI_TANH, 1, 1 }, { "asinh", BI_ASINH, 1, 1 },
    { "acosh", BI_ACOSH, 1, 1 }, { "atanh", BI_ATANH, 1, 1 }, { "exp", BI_EXP, 1, 1 }, { "log", BI_LOG, 1, 1 },
    { "exp2", BI_EXP2, 1, 1 }, { "log2", BI_LOG2, 1, 1 }, { "sqrt", BI_SQRT, 1, 1 }, { "inversesqrt", BI_INVSQRT, 1, 1 },
    { "abs", BI_ABS, 1, 1 }, { "sign", BI_SIGN, 1, 1 }, { "floor", BI_FLOOR, 1, 1 }, { "ceil", BI_CEIL, 1, 1 },
    { "fract", BI_FRACT, 1, 1 }, { "trunc", BI_TRUNC, 1, 1 }, { "round", BI_ROUND, 1, 1 }, { "roundEven", BI_ROUNDEVEN, 1, 1 },
    { "saturate", BI_SATURATE, 1, 1 }, { "pow", BI_POW, 2, 2 }, { "mod", BI_MOD, 2, 2 }, { "min", BI_MIN, 2, 2 },
    { "max", BI_MAX, 2, 2 }, { "step", BI_STEP, 2, 2 }, { "clamp", BI_CLAMP, 3, 3 }, { "mix", BI_MIX, 3, 3 },
    { "smoothstep", BI_SMOOTHSTEP, 3, 3 }, { "length", BI_LENGTH, 1, 1 }, { "distance", BI_DISTANCE, 2, 2 },
    { "dot", BI_DOT, 2, 2 }, { "cross", BI_CROSS, 2, 2 }, { "normalize", BI_NORMALIZE, 1, 1 },
    { "faceforward", BI_FACEFORWARD, 3, 3 }, { "reflect", BI_REFLECT, 2, 2 }, { "refract", BI_REFRACT, 3, 3 },
    { "matrixCompMult", BI_MATCOMPMULT, 2, 2 }, { "transpose", BI_TRANSPOSE, 1, 1 }, { "inverse", BI_INVERSE, 1, 1 },
    { "determinant", BI_DETERMINANT, 1, 1 }, { "lessThan", BI_LT, 2, 2 }, { "lessThanEqual", BI_LE, 2, 2 },
    { "greaterThan", BI_GT, 2, 2 }, { "greaterThanEqual", BI_GE, 2, 2 }, { "equal", BI_EQ, 2, 2 },
    { "notEqual", BI_NE, 2, 2 }, { "any", BI_ANY, 1, 1 }, { "all", BI_ALL, 1, 1 }, { "not", BI_NOT, 1, 1 },
    { "unpremul", BI_UNPREMUL, 1, 1 }, { "toLinearSrgb", BI_TOLINEAR, 1, 1 }, { "fromLinearSrgb", BI_FROMLINEAR, 1, 1 },
};

static const struct bi *builtin_named(const tok *t)
{
    size_t i;
    for (i = 0; i < sizeof(BUILTINS) / sizeof(BUILTINS[0]); i++)
        if (tis(t, BUILTINS[i].name)) return &BUILTINS[i];
    return NULL;
}

static node *mkbuiltin(P *p, const struct bi *bi, node **args, int n)
{
    node *e;
    aty t;
    int i, id = bi->id, widest = 0;
    if (n < bi->nmin || n > bi->nmax) fail(p, "%s with %d arguments", bi->name, n);
    for (i = 0; i < n; i++) {
        need_value(p, args[i]);
        if (args[i]->t.arr) fail(p, "%s of an array", bi->name);
    }
    if (id == BI_ATAN && n == 2) id = BI_ATAN2;
    if (id == BI_MIX && args[2]->t.base == B_BOOL) id = BI_SELECT;
    for (i = 1; i < n; i++)
        if (comps(args[i]->t) > comps(args[widest]->t)) widest = i;
    if (id < BI_CW_END || id == BI_SELECT) {
        bool all_int = true;
        int N = comps(args[widest]->t);
        for (i = 0; i < n; i++) {
            if (id == BI_SELECT && i == 2) continue;
            if (args[i]->t.base == B_BOOL) fail(p, "%s of a bool", bi->name);
            if (args[i]->t.base != B_INT) all_int = false;
            if (comps(args[i]->t) != 1 && comps(args[i]->t) != N) fail(p, "%s of values of other sizes", bi->name);
        }
        if (id == BI_SELECT && comps(args[2]->t) != 1 && comps(args[2]->t) != N) fail(p, "mix with a selector of another size");
        if (id == BI_SELECT) {
            unify(p, &args[0], &args[1]);
            t = comps(args[0]->t) >= comps(args[1]->t) ? args[0]->t : args[1]->t;
            if (comps(args[2]->t) > comps(t)) t = ty(t.base, args[2]->t.rows, 1);
        } else {
            int base = all_int && (id == BI_ABS || id == BI_SIGN || id == BI_MIN || id == BI_MAX || id == BI_CLAMP) ? B_INT : B_FLOAT;
            for (i = 0; i < n; i++) args[i] = conv(p, args[i], base);
            t = args[widest]->t;
            t.base = (u8)base;
        }
    } else {
        for (i = 0; i < n; i++) {
            if (id >= BI_LT && id <= BI_NE) continue;
            if (id == BI_ANY || id == BI_ALL || id == BI_NOT) {
                if (args[i]->t.base != B_BOOL) fail(p, "%s of what is not a bool", bi->name);
                continue;
            }
            args[i] = conv(p, args[i], B_FLOAT);
        }
        switch (id) {
        case BI_LENGTH: case BI_DISTANCE: case BI_DOT:
            if (is_matrix(args[0]->t) || (n == 2 && comps(args[1]->t) != comps(args[0]->t))) fail(p, "%s of values of other sizes", bi->name);
            t = ty(B_FLOAT, 1, 1);
            break;
        case BI_CROSS:
            if (comps(args[0]->t) != 3 || comps(args[1]->t) != 3) fail(p, "cross of what is not a float3");
            t = ty(B_FLOAT, 3, 1);
            break;
        case BI_NORMALIZE: case BI_FACEFORWARD: case BI_REFLECT: case BI_REFRACT:
            if (is_matrix(args[0]->t)) fail(p, "%s of a matrix", bi->name);
            if (n >= 2 && comps(args[1]->t) != comps(args[0]->t)) fail(p, "%s of values of other sizes", bi->name);
            if (id == BI_FACEFORWARD && comps(args[2]->t) != comps(args[0]->t)) fail(p, "faceforward of values of other sizes");
            if (id == BI_REFRACT && !is_scalar(args[2]->t)) fail(p, "refract's eta not a scalar");
            t = args[0]->t;
            break;
        case BI_MATCOMPMULT:
            if (!is_matrix(args[0]->t) || !same_shape(args[0]->t, args[1]->t)) fail(p, "matrixCompMult of what are not matrices of a size");
            t = args[0]->t;
            break;
        case BI_TRANSPOSE:
            if (!is_matrix(args[0]->t)) fail(p, "transpose of what is not a matrix");
            t = ty(B_FLOAT, args[0]->t.cols, args[0]->t.rows);
            break;
        case BI_INVERSE: case BI_DETERMINANT:
            if (!is_matrix(args[0]->t) || args[0]->t.rows != args[0]->t.cols) fail(p, "%s of what is not a square matrix", bi->name);
            t = id == BI_INVERSE ? args[0]->t : ty(B_FLOAT, 1, 1);
            break;
        case BI_LT: case BI_LE: case BI_GT: case BI_GE: case BI_EQ: case BI_NE:
            if (!is_vector(args[0]->t) || !same_shape(args[0]->t, args[1]->t)) fail(p, "%s of what are not vectors of a size", bi->name);
            if (id < BI_EQ && (args[0]->t.base == B_BOOL || args[1]->t.base == B_BOOL)) fail(p, "%s of bools", bi->name);
            unify(p, &args[0], &args[1]);
            t = ty(B_BOOL, args[0]->t.rows, 1);
            break;
        case BI_ANY: case BI_ALL:
            t = ty(B_BOOL, 1, 1);
            break;
        case BI_NOT:
            t = args[0]->t;
            break;
        case BI_UNPREMUL:
            if (comps(args[0]->t) != 4) fail(p, "unpremul of what is not a half4");
            t = args[0]->t;
            break;
        default:   /* toLinearSrgb, fromLinearSrgb */
            if (comps(args[0]->t) != 3 && comps(args[0]->t) != 4) fail(p, "%s of what is not a half3", bi->name);
            t = args[0]->t;
            break;
        }
    }
    e = temp(p, E_BUILTIN, t);
    e->op = (u8)id;
    e->nk = n;
    e->kids = (node **)nalloc(p, sizeof(node *) * (size_t)n);
    memcpy(e->kids, args, sizeof(node *) * (size_t)n);
    return e;
}

/* ------------------------------------------------------------------ expressions */

static node *assign_expr(P *p);

static int parse_args(P *p, node **args, int cap)
{
    int n = 0;
    expect(p, "(");
    if (accept(p, ")")) return 0;
    if (at(p, "void") && tis(pkn(p, 1), ")")) {
        p->i += 2;
        return 0;
    }
    do {
        if (n == cap) fail(p, "too many arguments");
        args[n++] = assign_expr(p);
    } while (accept(p, ","));
    expect(p, ")");
    return n;
}

static node *mkctor(P *p, aty t, node **args, int n)
{
    node *e;
    int i, total = 0;
    if (t.base == B_VOID) fail(p, "a void made");
    if (!n) fail(p, "a constructor with no arguments");
    for (i = 0; i < n; i++) {
        need_value(p, args[i]);
        total += tsize(args[i]->t);
    }
    if (t.arr) {
        aty et = t;
        et.arr = 0;
        if (n != t.arr) fail(p, "an array of %d made of %d values", t.arr, n);
        for (i = 0; i < n; i++) args[i] = coerce(p, args[i], et, "an array's element");
    } else if (n == 1 && is_scalar(args[0]->t)) {
        /* broadcast, or a matrix's diagonal */
    } else if (n == 1 && is_matrix(args[0]->t) && is_matrix(t)) {
        /* a matrix of another size: what overlaps, the identity elsewhere */
    } else if (total < tsize(t)) {
        fail(p, "a constructor with too few components (%d of %d)", total, tsize(t));
    }
    e = temp(p, E_CTOR, t);
    e->nk = n;
    e->kids = (node **)nalloc(p, sizeof(node *) * (size_t)n);
    memcpy(e->kids, args, sizeof(node *) * (size_t)n);
    return e;
}

static bool arg_matches(node *a, var *param, bool exact)
{
    if (param->qual) return same_type(a->t, param->t);
    if (exact) return same_type(a->t, param->t);
    return same_shape(a->t, param->t) && a->t.base != B_BOOL && param->t.base != B_BOOL && a->t.base != B_SHADER;
}

static node *mkcall(P *p, const char *name, int nlen, node **args, int n)
{
    func *f, *found = NULL;
    node *e;
    int pass, i;
    for (pass = 0; pass < 2 && !found; pass++) {
        for (f = p->funcs; f && !found; f = f->next) {
            if ((int)strlen(f->name) != nlen || memcmp(f->name, name, (size_t)nlen) || f->np != n) continue;
            for (i = 0; i < n; i++)
                if (!arg_matches(args[i], f->p[i], pass == 0)) break;
            if (i == n) found = f;
        }
    }
    if (!found) fail(p, "no function '%.*s' for these arguments", nlen, name);
    if (found == p->cur) fail(p, "'%s' calls itself", found->name);
    for (i = 0; i < n; i++) {
        if (!found->p[i]->qual) args[i] = coerce(p, args[i], found->p[i]->t, "an argument");
    }
    e = temp(p, E_CALL, found->ret);
    e->f = found;
    e->nk = n;
    e->kids = (node **)nalloc(p, sizeof(node *) * (size_t)(n ? n : 1));
    memcpy(e->kids, args, sizeof(node *) * (size_t)n);
    e->ref = (lref *)nalloc(p, sizeof(lref) * (size_t)(n ? n : 1));
    for (i = 0; i < n; i++)
        if (found->p[i]->qual) mkref(p, args[i], &e->ref[i]);
    return e;
}

static int child_index(P *p, var *v)
{
    int i;
    for (i = 0; i < p->s->nchild; i++)
        if (!strcmp(p->s->cname[i], v->name)) return i;
    fail(p, "the shader '%s' is not a uniform", v->name);
    return -1;
}

static node *postfix(P *p, node *e)
{
    for (;;) {
        if (accept(p, "[")) {
            node *idx = assign_expr(p);
            expect(p, "]");
            e = mkindex(p, e, idx);
        } else if (accept(p, ".")) {
            tok *t = pk(p);
            if (t->k != K_ID && t->k != K_INT && t->k != K_FLT) fail(p, "a name after '.'");
            if (e->t.base == B_SHADER && tis(t, "eval")) {
                node *args[2], *c;
                int n;
                p->i++;
                n = parse_args(p, args, 2);
                if (n != 1 || comps(args[0]->t) != 2 || args[0]->t.arr || args[0]->t.base == B_BOOL) fail(p, "eval of what is not a float2");
                c = temp(p, E_EVAL, ty(B_FLOAT, 4, 1));
                c->a = conv(p, args[0], B_FLOAT);
                c->child = e->v ? child_index(p, e->v) : -1;
                if (c->child < 0) fail(p, "eval of what is not a uniform shader");
                e = c;
            } else if (tis(t, "length") && e->t.arr && tis(pkn(p, 1), "(")) {
                p->i++;
                expect(p, "(");
                expect(p, ")");
                e = mkscalar(p, B_INT, (float)e->t.arr);
            } else {
                /* a swizzle: xyzw, rgba or stpq, with SkSL's 0 and 1 after the first (rgb1) */
                if (t->k != K_ID || t->n > 4) fail(p, "a swizzle expected after '.'");
                p->i++;
                e = mkswz(p, e, t->s, t->n);
            }
        } else if (at(p, "++") || at(p, "--")) {
            node *pi;
            bool up = at(p, "++");
            p->i++;
            need_value(p, e);
            if (e->t.base == B_BOOL || e->t.arr) fail(p, "++ or -- of what is not a number");
            pi = mk(p, E_POSTINC, e->t);
            pi->a = e;
            pi->op = up ? OP_ADD : OP_SUB;
            pi->ref = (lref *)nalloc(p, sizeof(lref));
            mkref(p, e, pi->ref);
            pi->slot = slots(p, tsize(e->t));
            pi->slot2 = slots(p, tsize(e->t));
            e = pi;
        } else {
            return e;
        }
    }
}

static node *primary(P *p)
{
    tok *t = pk(p);
    aty tt;
    node *args[64];
    int n;
    if (t->k == K_INT || t->k == K_FLT) {
        p->i++;
        return mkscalar(p, t->k == K_INT ? B_INT : B_FLOAT, (float)t->v);
    }
    if (tis(t, "true") || tis(t, "false")) {
        p->i++;
        return mkscalar(p, B_BOOL, tis(t, "true") ? 1.0f : 0.0f);
    }
    if (accept(p, "(")) {
        node *e = assign_expr(p);
        while (accept(p, ",")) e = assign_expr(p);   /* the comma: the last one's value */
        expect(p, ")");
        return e;
    }
    if (t->k != K_ID) fail(p, "an expression expected, not '%.*s'", t->n ? t->n : 3, t->n ? t->s : "end");
    if (type_name(t, &tt)) {
        p->i++;
        if (accept(p, "[")) {
            int len = 0;
            if (!at(p, "]")) {
                node *sz = assign_expr(p);
                if (!const_int(sz, &len) || len <= 0) fail(p, "an array's size not a constant");
            }
            expect(p, "]");
            n = parse_args(p, args, 64);
            tt.arr = (u16)(len ? len : n);
        } else {
            n = parse_args(p, args, 64);
        }
        return mkctor(p, tt, args, n);
    }
    if (tis(pkn(p, 1), "(")) {
        func *f;
        const struct bi *bi;
        bool user = false;
        p->i++;
        for (f = p->funcs; f; f = f->next)
            if ((int)strlen(f->name) == t->n && !memcmp(f->name, t->s, (size_t)t->n)) user = true;
        n = parse_args(p, args, 64);
        if (user) return mkcall(p, t->s, t->n, args, n);
        bi = builtin_named(t);
        if (!bi) fail(p, "no function '%.*s'", t->n, t->s);
        return mkbuiltin(p, bi, args, n);
    }
    {
        var *v = lookup(p, t->s, t->n);
        node *e;
        if (!v) fail(p, "no '%.*s'", t->n, t->s);
        p->i++;
        e = mk(p, E_VAR, v->t);
        e->v = v;
        e->slot = v->slot;
        e->alias = true;
        return e;
    }
}

static node *unary(P *p)
{
    if (accept(p, "-")) {
        node *a = unary(p), *e;
        need_value(p, a);
        if (a->t.base == B_BOOL || a->t.arr) fail(p, "- of what is not a number");
        if (a->k == E_CONST) {
            float buf[16];
            int i, n = tsize(a->t);
            for (i = 0; i < n && i < 16; i++) buf[i] = -a->cv[i];
            if (n <= 16) return mkconst(p, a->t, buf);
        }
        e = temp(p, E_NEG, a->t);
        e->a = a;
        return e;
    }
    if (accept(p, "+")) return unary(p);
    if (accept(p, "!")) {
        node *a = unary(p), *e;
        if (a->t.base != B_BOOL || !is_scalar(a->t)) fail(p, "! of what is not a bool");
        e = temp(p, E_NOT, a->t);
        e->a = a;
        return e;
    }
    if (accept(p, "~")) {
        node *a = unary(p), *e;
        if (a->t.base != B_INT) fail(p, "~ of what is not an int");
        e = temp(p, E_BNOT, a->t);
        e->a = a;
        return e;
    }
    if (at(p, "++") || at(p, "--")) {
        bool up = at(p, "++");
        node *a;
        p->i++;
        a = unary(p);
        need_value(p, a);
        return mkassign(p, a, mkbin(p, up ? OP_ADD : OP_SUB, a, mkscalar(p, a->t.base, 1)));
    }
    return postfix(p, primary(p));
}

static int binop(const tok *t, int *prec)
{
    static const struct { const char *s; int op, prec; } ops[] = {
        { "||", OP_LOR, 1 }, { "^^", OP_LXOR, 2 }, { "&&", OP_LAND, 3 }, { "|", OP_BOR, 4 }, { "^", OP_BXOR, 5 },
        { "&", OP_BAND, 6 }, { "==", OP_EQ, 7 }, { "!=", OP_NE, 7 }, { "<", OP_LT, 8 }, { ">", OP_GT, 8 }, { "<=", OP_LE, 8 },
        { ">=", OP_GE, 8 }, { "<<", OP_SHL, 9 }, { ">>", OP_SHR, 9 }, { "+", OP_ADD, 10 }, { "-", OP_SUB, 10 },
        { "*", OP_MUL, 11 }, { "/", OP_DIV, 11 }, { "%", OP_MOD, 11 },
    };
    size_t i;
    if (t->k != K_OP) return -1;
    for (i = 0; i < sizeof(ops) / sizeof(ops[0]); i++)
        if (tis(t, ops[i].s)) {
            *prec = ops[i].prec;
            return ops[i].op;
        }
    return -1;
}

static node *binary(P *p, int minprec)
{
    node *a = unary(p);
    for (;;) {
        int prec = 0, op = binop(pk(p), &prec);
        if (op < 0 || prec < minprec) return a;
        p->i++;
        a = mkbin(p, op, a, binary(p, prec + 1));
    }
}

static node *cond_expr(P *p)
{
    node *c = binary(p, 1), *a, *b, *e;
    if (!accept(p, "?")) return c;
    if (c->t.base != B_BOOL || !is_scalar(c->t)) fail(p, "?: of what is not a bool");
    a = assign_expr(p);
    expect(p, ":");
    b = assign_expr(p);
    need_value(p, a);
    need_value(p, b);
    unify(p, &a, &b);
    if (!same_shape(a->t, b->t)) fail(p, "?: of values of other shapes");
    e = temp(p, E_TERN, a->t);
    e->a = c;
    e->b = a;
    e->c = b;
    return e;
}

static node *assign_expr(P *p)
{
    static const struct { const char *s; int op; } ops[] = {
        { "+=", OP_ADD }, { "-=", OP_SUB }, { "*=", OP_MUL }, { "/=", OP_DIV }, { "%=", OP_MOD }, { "&=", OP_BAND },
        { "|=", OP_BOR }, { "^=", OP_BXOR }, { "<<=", OP_SHL }, { ">>=", OP_SHR },
    };
    node *lhs = cond_expr(p);
    size_t i;
    if (accept(p, "=")) return mkassign(p, lhs, assign_expr(p));
    for (i = 0; i < sizeof(ops) / sizeof(ops[0]); i++)
        if (accept(p, ops[i].s)) return mkassign(p, lhs, mkbin(p, ops[i].op, lhs, assign_expr(p)));
    return lhs;
}

/* ------------------------------------------------------------------ statements */

static node *stmt(P *p);

static node *mkstmt(P *p, int k) { return mk(p, k, ty(B_VOID, 1, 1)); }

static node *list_node(P *p, int k, node **items, int n)
{
    node *s = mkstmt(p, k);
    s->nk = n;
    s->kids = (node **)nalloc(p, sizeof(node *) * (size_t)(n ? n : 1));
    if (n) memcpy(s->kids, items, sizeof(node *) * (size_t)n);
    return s;
}

static bool starts_decl(P *p)
{
    aty t;
    int k = 0;
    while (skip_word(pkn(p, k))) k++;
    if (tis(pkn(p, k), "const")) return true;
    if (!type_name(pkn(p, k), &t)) return false;
    return pkn(p, k + 1)->k == K_ID || tis(pkn(p, k + 1), "[");
}

static int array_size(P *p)
{
    int n;
    node *sz = assign_expr(p);
    if (!const_int(sz, &n) || n <= 0 || n > 4096) fail(p, "an array's size not a constant");
    expect(p, "]");
    return n;
}

/* [const] type name [N] [= init] {, name [N] [= init]} -- the declared variables' initialisations, as one S_DECL. */
static node *decl(P *p, bool global)
{
    bool is_const = false;
    aty base, t;
    node *items[32];
    int n = 0;
    for (;;) {
        if (accept(p, "const")) is_const = true;
        else if (skip_word(pk(p))) p->i++;
        else break;
    }
    if (!type_name(pk(p), &base) || base.base == B_VOID) fail(p, "a type expected");
    p->i++;
    if (accept(p, "[")) base.arr = (u16)array_size(p);
    do {
        const char *name = ident(p);
        node *init = NULL, *s;
        var *v;
        t = base;
        if (accept(p, "[")) {
            if (t.arr) fail(p, "an array of arrays");
            t.arr = (u16)array_size(p);
        }
        if (accept(p, "=")) {
            init = assign_expr(p);
            need_value(p, init);
            init = coerce(p, init, t, "an initial value");
        } else if (is_const) {
            fail(p, "the const '%s' without a value", name);
        }
        v = declare(p, name, t, true);
        v->is_const = is_const;
        if (is_const) v->cinit = init;
        s = mkstmt(p, S_DECL);
        s->v = v;
        s->a = init;
        if (n == 32) fail(p, "too many variables in one declaration");
        items[n++] = s;
    } while (accept(p, ","));
    expect(p, ";");
    (void)global;
    return n == 1 ? items[0] : list_node(p, S_BLOCK, items, n);
}

static node *cond_of(P *p)
{
    node *c;
    expect(p, "(");
    c = assign_expr(p);
    expect(p, ")");
    if (c->t.base != B_BOOL || !is_scalar(c->t)) fail(p, "a condition that is not a bool");
    return c;
}

static node *block(P *p)
{
    node **items = NULL, *s;
    int n = 0, cap = 0;
    expect(p, "{");
    scope_push(p);
    while (!accept(p, "}")) {
        if (pk(p)->k == K_EOF) fail(p, "'}' expected at the end");
        if (n == cap) {
            /* (from the arena: nothing to free when a failure jumps out of here) */
            node **more;
            cap = cap ? cap * 2 : 16;
            more = (node **)nalloc(p, sizeof(node *) * (size_t)cap);
            if (n) memcpy(more, items, sizeof(node *) * (size_t)n);
            items = more;
        }
        items[n++] = stmt(p);
    }
    scope_pop(p);
    s = list_node(p, S_BLOCK, items, n);
    return s;
}

static node *stmt(P *p)
{
    node *s;
    if (at(p, "{")) return block(p);
    if (accept(p, ";")) return list_node(p, S_BLOCK, NULL, 0);
    if (accept(p, "if")) {
        s = mkstmt(p, S_IF);
        s->a = cond_of(p);
        scope_push(p);
        s->b = stmt(p);
        scope_pop(p);
        if (accept(p, "else")) {
            scope_push(p);
            s->c = stmt(p);
            scope_pop(p);
        }
        return s;
    }
    if (accept(p, "for")) {
        s = mkstmt(p, S_FOR);
        scope_push(p);
        expect(p, "(");
        if (!accept(p, ";")) {
            if (starts_decl(p)) s->d = decl(p, false);
            else {
                s->d = mkstmt(p, S_EXPR);
                s->d->a = assign_expr(p);
                expect(p, ";");
            }
        }
        if (!at(p, ";")) {
            s->a = assign_expr(p);
            if (s->a->t.base != B_BOOL || !is_scalar(s->a->t)) fail(p, "a loop's condition that is not a bool");
        }
        expect(p, ";");
        if (!at(p, ")")) s->c = assign_expr(p);
        expect(p, ")");
        s->b = stmt(p);
        scope_pop(p);
        return s;
    }
    if (accept(p, "while")) {
        s = mkstmt(p, S_WHILE);
        s->a = cond_of(p);
        scope_push(p);
        s->b = stmt(p);
        scope_pop(p);
        return s;
    }
    if (accept(p, "do")) {
        s = mkstmt(p, S_DO);
        scope_push(p);
        s->b = stmt(p);
        scope_pop(p);
        expect(p, "while");
        s->a = cond_of(p);
        expect(p, ";");
        return s;
    }
    if (accept(p, "return")) {
        s = mkstmt(p, S_RET);
        s->f = p->cur;
        if (!at(p, ";")) {
            s->a = assign_expr(p);
            if (p->cur->ret.base == B_VOID) fail(p, "a value returned from a void function");
            need_value(p, s->a);
            s->a = coerce(p, s->a, p->cur->ret, "a return value");
        } else if (p->cur->ret.base != B_VOID) {
            fail(p, "a return without a value");
        }
        expect(p, ";");
        return s;
    }
    if (accept(p, "break")) { expect(p, ";"); return mkstmt(p, S_BRK); }
    if (accept(p, "continue")) { expect(p, ";"); return mkstmt(p, S_CONT); }
    if (at(p, "discard")) fail(p, "discard, which AGSL has not");
    if (starts_decl(p)) return decl(p, false);
    s = mkstmt(p, S_EXPR);
    s->a = assign_expr(p);
    expect(p, ";");
    return s;
}

/* ------------------------------------------------------------------ the program */

static void uniform_decl(P *p)
{
    bool color = false;
    aty t;
    const char *name;
    var *v;
    for (;;) {
        if (accept(p, "layout")) {
            expect(p, "(");
            while (!accept(p, ")")) {
                if (tis(pk(p), "color")) color = true;
                if (pk(p)->k == K_EOF) fail(p, "')' expected");
                p->i++;
            }
        } else if (accept(p, "uniform") || accept(p, "in") || skip_word(pk(p))) {
            if (skip_word(pk(p))) p->i++;
        } else {
            break;
        }
    }
    if (tis(pk(p), "shader")) {
        p->i++;
        name = ident(p);
        expect(p, ";");
        if (p->s->nchild == MAX_CHILD) fail(p, "too many input shaders");
        v = declare(p, name, ty(B_SHADER, 1, 1), false);
        v->uniform = true;
        p->s->cname[p->s->nchild++] = name;
        return;
    }
    if (tis(pk(p), "colorFilter") || tis(pk(p), "blender")) fail(p, "a %.*s input, which is not run here", pk(p)->n, pk(p)->s);
    if (!type_name(pk(p), &t) || t.base == B_VOID) fail(p, "a uniform's type expected");
    p->i++;
    name = ident(p);
    if (accept(p, "[")) t.arr = (u16)array_size(p);
    expect(p, ";");
    v = declare(p, name, t, true);
    v->uniform = true;
    if (color && (t.base != B_FLOAT || (comps(t) != 3 && comps(t) != 4) || t.arr)) fail(p, "layout(color) on what is not a half3 or half4");
    if (p->nu == (int)(sizeof(p->ubuf) / sizeof(p->ubuf[0]))) fail(p, "too many uniforms");
    p->ubuf[p->nu].name = name;
    p->ubuf[p->nu].t = t;
    p->ubuf[p->nu].slot = v->slot;
    p->ubuf[p->nu].off = p->nuval;
    p->ubuf[p->nu].color = color;
    p->nuval += tsize(t);
    p->nu++;
}

static void function(P *p, aty ret, const char *name)
{
    func *f, *proto = NULL;
    var *params[MAX_PARAMS];
    int np = 0, i;
    expect(p, "(");
    if (!(at(p, "void") && tis(pkn(p, 1), ")")) && !at(p, ")")) {
        do {
            u8 qual = 0;
            aty t;
            const char *pname = NULL;
            for (;;) {
                if (accept(p, "in")) { if (qual == 1) qual = 2; }
                else if (accept(p, "out")) qual = qual ? 2 : 1;
                else if (accept(p, "inout")) qual = 2;
                else if (accept(p, "const") || skip_word(pk(p))) { if (skip_word(pk(p))) p->i++; }
                else break;
            }
            if (!type_name(pk(p), &t) || t.base == B_VOID) fail(p, "a parameter's type expected");
            p->i++;
            if (accept(p, "[")) t.arr = (u16)array_size(p);
            if (pk(p)->k == K_ID) pname = ident(p);
            if (accept(p, "[")) t.arr = (u16)array_size(p);
            if (np == MAX_PARAMS) fail(p, "too many parameters");
            params[np] = (var *)nalloc(p, sizeof(var));
            params[np]->name = pname ? pname : "";
            params[np]->t = t;
            params[np]->qual = qual;
            np++;
        } while (accept(p, ","));
    } else if (at(p, "void")) {
        p->i++;
    }
    expect(p, ")");
    for (f = p->funcs; f; f = f->next) {
        if (strcmp(f->name, name) || f->np != np) continue;
        for (i = 0; i < np; i++)
            if (!same_type(f->p[i]->t, params[i]->t)) break;
        if (i == np) {
            proto = f;
            break;
        }
    }
    if (proto) {
        if (!same_type(proto->ret, ret)) fail(p, "'%s' declared with another return type", name);
        f = proto;
    } else {
        f = (func *)nalloc(p, sizeof(func));
        f->name = name;
        f->ret = ret;
        f->np = np;
        f->ret_slot = ret.base == B_VOID ? -1 : slots(p, tsize(ret));
        for (i = 0; i < np; i++) {
            f->p[i] = params[i];
            f->p[i]->slot = slots(p, tsize(params[i]->t));
        }
        f->next = p->funcs;
        p->funcs = f;
    }
    if (accept(p, ";")) return;
    if (f->body) fail(p, "'%s' defined twice", name);
    scope_push(p);
    for (i = 0; i < np; i++) {
        var *v;
        f->p[i]->name = params[i]->name;
        if (!f->p[i]->name[0]) continue;
        v = declare(p, f->p[i]->name, f->p[i]->t, false);
        v->slot = f->p[i]->slot;
        v->qual = f->p[i]->qual;
    }
    p->cur = f;
    f->body = block(p);
    p->cur = NULL;
    scope_pop(p);
}

static void program(P *p)
{
    while (pk(p)->k != K_EOF) {
        aty t;
        if (accept(p, ";")) continue;
        if (accept(p, "precision")) {
            while (!accept(p, ";")) {
                if (pk(p)->k == K_EOF) fail(p, "';' expected");
                p->i++;
            }
            continue;
        }
        if (at(p, "struct")) fail(p, "a struct, which is not run here");
        if (at(p, "uniform") || at(p, "layout") || (at(p, "in") && !tis(pkn(p, 1), "("))) {
            uniform_decl(p);
            continue;
        }
        {
            int k = 0;
            while (skip_word(pkn(p, k)) || tis(pkn(p, k), "const")) k++;
            if (type_name(pkn(p, k), &t) && pkn(p, k + 1)->k == K_ID && tis(pkn(p, k + 2), "(") && !tis(pkn(p, 0), "const")) {
                const char *name;
                p->i += k + 1;
                name = ident(p);
                function(p, t, name);
                continue;
            }
        }
        if (starts_decl(p)) {
            node *d = decl(p, true);
            if (p->ng == (int)(sizeof(p->gbuf) / sizeof(p->gbuf[0]))) fail(p, "too many global variables");
            p->gbuf[p->ng++] = d;
            continue;
        }
        fail(p, "a declaration expected, not '%.*s'", pk(p)->n, pk(p)->s);
    }
}

static bool check_defined(P *p, node *e)
{
    int i;
    if (!e) return true;
    if (e->k == E_CALL && !e->f->body) fail(p, "'%s' declared and not defined", e->f->name);
    for (i = 0; i < e->nk; i++) check_defined(p, e->kids[i]);
    check_defined(p, e->a);
    check_defined(p, e->b);
    check_defined(p, e->c);
    check_defined(p, e->d);
    return true;
}

static bool compile(P *p, const char *src)
{
    mg_agsl *s = p->s;
    func *f;
    if (setjmp(p->jb)) return false;
    lex(p, src);
    program(p);
    for (f = p->funcs; f; f = f->next) {
        if (strcmp(f->name, "main")) continue;
        if (f->np == 1 && comps(f->ret) == 4 && f->ret.base == B_FLOAT && same_type(f->p[0]->t, ty(B_FLOAT, 2, 1)) && f->body) {
            s->main = f;
            s->coord = f->p[0];
        }
    }
    if (!s->main) {
        p->i = p->nt - 1;
        fail(p, "no half4 main(float2) (a shader's main)");
    }
    for (f = p->funcs; f; f = f->next) check_defined(p, f->body);
    s->u = (uni *)nalloc(p, sizeof(uni) * (size_t)(p->nu ? p->nu : 1));
    memcpy(s->u, p->ubuf, sizeof(uni) * (size_t)p->nu);
    s->nu = p->nu;
    s->nuval = p->nuval;
    s->uval = (float *)nalloc(p, sizeof(float) * (size_t)(p->nuval ? p->nuval : 1));
    s->k = (cst *)nalloc(p, sizeof(cst) * (size_t)(p->nk ? p->nk : 1));
    memcpy(s->k, p->kbuf, sizeof(cst) * (size_t)p->nk);
    s->nk = p->nk;
    s->ginit = (node **)nalloc(p, sizeof(node *) * (size_t)(p->ng ? p->ng : 1));
    memcpy(s->ginit, p->gbuf, sizeof(node *) * (size_t)p->ng);
    s->nginit = p->ng;
    s->serial = 1;
    return true;
}

mg_agsl *mg_agsl_new(const char *src, char *err, size_t cap)
{
    P *p;
    mg_agsl *s;
    bool ok;
    if (err && cap) err[0] = 0;
    if (!src) return NULL;
    p = (P *)calloc(1, sizeof(P));
    s = (mg_agsl *)calloc(1, sizeof(mg_agsl));
    if (!p || !s) {
        free(p);
        free(s);
        if (err && cap) snprintf(err, cap, "no memory");
        return NULL;
    }
    p->s = s;
    p->err = err;
    p->cap = cap;
    ok = compile(p, src);
    free(p->t);
    free(p->sv);
    free(p);
    if (!ok) {
        afree(s->ar);
        free(s);
        return NULL;
    }
    return s;
}

void mg_agsl_free(mg_agsl *s)
{
    int i;
    if (!s) return;
    for (i = 0; i < s->nchild; i++) free(s->ch[i].px);
    free(s->mem);
    afree(s->ar);
    free(s);
}

/* ------------------------------------------------------------------ uniforms and inputs */

static uni *uniform_named(const mg_agsl *s, const char *name)
{
    int i;
    for (i = 0; s && name && i < s->nu; i++)
        if (!strcmp(s->u[i].name, name)) return &s->u[i];
    return NULL;
}

static int child_named(const mg_agsl *s, const char *name)
{
    int i;
    for (i = 0; s && name && i < s->nchild; i++)
        if (!strcmp(s->cname[i], name)) return i;
    return -1;
}

int mg_agsl_kind(const mg_agsl *s, const char *name)
{
    uni *u = uniform_named(s, name);
    if (u) return u->color ? MG_AGSL_COLOR : u->t.base == B_FLOAT ? MG_AGSL_FLOAT : MG_AGSL_INT;
    return child_named(s, name) >= 0 ? MG_AGSL_SHADER : MG_AGSL_NONE;
}

static void set_values(mg_agsl *s, uni *u, const float *v, int n)
{
    float *at = s->uval + u->off;
    int size = tsize(u->t);
    if (n > size) n = size;
    if (n <= 0 || !memcmp(at, v, sizeof(float) * (size_t)n)) return;
    memcpy(at, v, sizeof(float) * (size_t)n);
    s->serial++;
}

bool mg_agsl_set_floats(mg_agsl *s, const char *name, const float *v, int n)
{
    uni *u = uniform_named(s, name);
    if (!u || u->t.base != B_FLOAT || !v) return false;
    set_values(s, u, v, n);
    return true;
}

bool mg_agsl_set_ints(mg_agsl *s, const char *name, const i32 *v, int n)
{
    uni *u = uniform_named(s, name);
    float *buf;
    int i;
    if (!u || u->t.base == B_FLOAT || !v) return false;
    if (n > tsize(u->t)) n = tsize(u->t);
    if (n <= 0) return true;
    buf = (float *)malloc(sizeof(float) * (size_t)n);
    if (!buf) return false;
    for (i = 0; i < n; i++) buf[i] = u->t.base == B_BOOL ? (float)(v[i] != 0) : (float)v[i];
    set_values(s, u, buf, n);
    free(buf);
    return true;
}

bool mg_agsl_set_color(mg_agsl *s, const char *name, u32 argb)
{
    uni *u = uniform_named(s, name);
    float c[4];
    if (!u || !u->color) return false;
    c[0] = (float)((argb >> 16) & 255) / 255.0f;
    c[1] = (float)((argb >> 8) & 255) / 255.0f;
    c[2] = (float)(argb & 255) / 255.0f;
    c[3] = (float)(argb >> 24) / 255.0f;
    set_values(s, u, c, comps(u->t));
    return true;
}

static void set_inv(childst *c, const float *inv)
{
    c->has_inv = inv != NULL;
    if (inv) memcpy(c->inv, inv, sizeof(c->inv));
    else memset(c->inv, 0, sizeof(c->inv));
}

static bool inv_same(const childst *c, const float *inv)
{
    if (!inv) return !c->has_inv;
    return c->has_inv && !memcmp(c->inv, inv, sizeof(c->inv));
}

bool mg_agsl_child_image(mg_agsl *s, const char *name, const u32 *px, int w, int h, int stride, u32 id, u32 version,
                         int tile_x, int tile_y, bool filter, const float *inv)
{
    int i = child_named(s, name), y;
    childst *c;
    if (i < 0) return false;
    c = &s->ch[i];
    if (!px || w <= 0 || h <= 0 || stride < w * 4) return mg_agsl_child_none(s, name);
    if (c->kind == 1 && (id || version) && c->id == id && c->version == version && c->w == w && c->h == h) {
        if (c->tx == tile_x && c->ty == tile_y && c->filter == filter && inv_same(c, inv)) return true;
    } else {
        u32 *copy = (u32 *)malloc((size_t)w * (size_t)h * 4);
        if (!copy) return mg_agsl_child_none(s, name);
        for (y = 0; y < h; y++) memcpy(copy + (size_t)y * (size_t)w, (const u8 *)px + (size_t)y * (size_t)stride, (size_t)w * 4);
        free(c->px);
        c->px = copy;
        c->w = w;
        c->h = h;
        c->id = id;
        c->version = version;
    }
    c->kind = 1;
    c->sh = NULL;
    c->tx = tile_x;
    c->ty = tile_y;
    c->filter = filter;
    set_inv(c, inv);
    s->serial++;
    return true;
}

bool mg_agsl_child_shader(mg_agsl *s, const char *name, mg_agsl *child, const float *inv)
{
    int i = child_named(s, name);
    childst *c;
    if (i < 0) return false;
    if (!child || child == s) return mg_agsl_child_none(s, name);
    c = &s->ch[i];
    if (c->kind == 2 && c->sh == child && inv_same(c, inv)) return true;
    free(c->px);
    c->px = NULL;
    c->kind = 2;
    c->sh = child;
    set_inv(c, inv);
    s->serial++;
    return true;
}

bool mg_agsl_child_none(mg_agsl *s, const char *name)
{
    int i = child_named(s, name);
    childst *c;
    if (i < 0) return false;
    c = &s->ch[i];
    if (c->kind == 0) return true;
    free(c->px);
    memset(c, 0, sizeof(*c));
    s->serial++;
    return true;
}

static u64 serial_of(const mg_agsl *s, int depth)
{
    u64 v = s->serial;
    int i;
    if (depth > MAX_DEPTH) return v;
    for (i = 0; i < s->nchild; i++)
        if (s->ch[i].kind == 2 && s->ch[i].sh) v += serial_of(s->ch[i].sh, depth + 1);
    return v;
}

u64 mg_agsl_serial(const mg_agsl *s) { return s ? serial_of(s, 0) : 0; }

/* ------------------------------------------------------------------ running */

typedef struct R {
    mg_agsl *s;
    float *mem;
    u32 retm, brk, cont;
    int calls, depth;
    long turns;
    bool abort;
} R;

#define SL(r, slot) ((r)->mem + (size_t)(slot) * L)

static void run_main(mg_agsl *s, float *mem, const float *X, const float *Y, u32 m, float *out, int depth, bool *abort);

static u32 truth(const float *v, u32 m)
{
    u32 t = 0;
    int l;
    for (l = 0; l < L; l++)
        if (v[l] != 0) t |= 1u << l;
    return t & m;
}

/* A float to an int without the undefined: NaN 0, out of range clamped. */
static int toi(float v)
{
    if (!(v == v)) return 0;
    if (v >= 2147483520.0f) return 2147483520;
    if (v <= -2147483520.0f) return -2147483520;
    return (int)v;
}

static int lane_index(float v, int n)
{
    int i;
    if (!(v >= 0)) return 0;
    i = (int)(v < 1e9f ? v : 1e9f);
    return i >= n ? n - 1 : i;
}

static void masked_copy(float *dst, const float *src, u32 m)
{
    int l;
    if (m == 0xFFFFFFFFu) {
        memcpy(dst, src, sizeof(float) * L);
        return;
    }
    for (l = 0; l < L; l++)
        if (m & (1u << l)) dst[l] = src[l];
}

static void ev(R *r, node *e, u32 m);
static u32 ex(R *r, node *s, u32 m);

/* The value at src (n components a slot apart) stored where the reference says, for the lanes of m. */
static void store(R *r, const lref *ref, const float *src, u32 m)
{
    int c, l;
    if (!ref->dyn) {
        for (c = 0; c < ref->n; c++) masked_copy(SL(r, ref->base + (ref->contig ? c : ref->map[c])), src + (size_t)c * L, m);
        return;
    }
    {
        const float *idx = SL(r, ref->dyn->slot);
        for (l = 0; l < L; l++) {
            int at;
            if (!(m & (1u << l))) continue;
            at = ref->base + lane_index(idx[l], ref->dyn_n) * ref->stride;
            for (c = 0; c < ref->n; c++) r->mem[(size_t)(at + (ref->contig ? c : ref->map[c])) * L + (size_t)l] = src[(size_t)c * L + (size_t)l];
        }
    }
}

static float cvt(float v, int to)
{
    if (to == B_BOOL) return v != 0 ? 1.0f : 0.0f;
    if (to == B_INT) return (float)toi(v);
    return v;
}

static void ev_bin(R *r, node *e)
{
    int n = tsize(e->t), na = tsize(e->a->t), nb = tsize(e->b->t), i, l;
    const float *A = SL(r, e->a->slot), *B = SL(r, e->b->slot);
    float *O = SL(r, e->slot);
    bool ints = e->a->t.base == B_INT && e->b->t.base == B_INT;
    if (e->op == OP_EQ || e->op == OP_NE) {
        for (l = 0; l < L; l++) O[l] = 1;
        for (i = 0; i < na; i++) {
            const float *a = A + (size_t)i * L, *b = B + (size_t)i * L;
            for (l = 0; l < L; l++)
                if (a[l] != b[l]) O[l] = 0;
        }
        if (e->op == OP_NE)
            for (l = 0; l < L; l++) O[l] = 1 - O[l];
        return;
    }
    for (i = 0; i < n; i++) {
        const float *a = A + (size_t)(na == 1 ? 0 : i) * L, *b = B + (size_t)(nb == 1 ? 0 : i) * L;
        float *o = O + (size_t)i * L;
        switch (e->op) {
        case OP_ADD: for (l = 0; l < L; l++) o[l] = a[l] + b[l]; break;
        case OP_SUB: for (l = 0; l < L; l++) o[l] = a[l] - b[l]; break;
        case OP_MUL: for (l = 0; l < L; l++) o[l] = a[l] * b[l]; break;
        case OP_DIV:
            if (ints) for (l = 0; l < L; l++) { int d = toi(b[l]); o[l] = d ? (float)(toi(a[l]) / d) : 0; }
            else for (l = 0; l < L; l++) o[l] = a[l] / b[l];
            break;
        case OP_MOD:
            if (ints) for (l = 0; l < L; l++) { int d = toi(b[l]); o[l] = d ? (float)(toi(a[l]) % d) : 0; }
            else for (l = 0; l < L; l++) o[l] = a[l] - b[l] * floorf(a[l] / b[l]);
            break;
        case OP_LT: for (l = 0; l < L; l++) o[l] = a[l] < b[l] ? 1.0f : 0.0f; break;
        case OP_GT: for (l = 0; l < L; l++) o[l] = a[l] > b[l] ? 1.0f : 0.0f; break;
        case OP_LE: for (l = 0; l < L; l++) o[l] = a[l] <= b[l] ? 1.0f : 0.0f; break;
        case OP_GE: for (l = 0; l < L; l++) o[l] = a[l] >= b[l] ? 1.0f : 0.0f; break;
        case OP_BAND: for (l = 0; l < L; l++) o[l] = (float)(toi(a[l]) & toi(b[l])); break;
        case OP_BOR: for (l = 0; l < L; l++) o[l] = (float)(toi(a[l]) | toi(b[l])); break;
        case OP_BXOR: for (l = 0; l < L; l++) o[l] = (float)(toi(a[l]) ^ toi(b[l])); break;
        case OP_SHL: for (l = 0; l < L; l++) o[l] = (float)(int)((unsigned)toi(a[l]) << (toi(b[l]) & 31)); break;
        case OP_SHR: for (l = 0; l < L; l++) o[l] = (float)(toi(a[l]) >> (toi(b[l]) & 31)); break;
        default: break;
        }
        if (ints && (e->op == OP_ADD || e->op == OP_SUB || e->op == OP_MUL))
            for (l = 0; l < L; l++) o[l] = (float)toi(o[l]);
    }
}

static void ev_matmul(R *r, node *e)
{
    aty ta = e->a->t, tb = e->b->t;
    const float *A = SL(r, e->a->slot), *B = SL(r, e->b->slot);
    float *O = SL(r, e->slot);
    int i, j, k, l;
    if (is_matrix(ta) && is_vector(tb)) {
        /* (M v)[row] = sum over columns of M[col][row] v[col] */
        for (i = 0; i < ta.rows; i++) {
            float *o = O + (size_t)i * L;
            for (l = 0; l < L; l++) o[l] = 0;
            for (k = 0; k < ta.cols; k++) {
                const float *a = A + (size_t)(k * ta.rows + i) * L, *b = B + (size_t)k * L;
                for (l = 0; l < L; l++) o[l] += a[l] * b[l];
            }
        }
    } else if (is_vector(ta) && is_matrix(tb)) {
        /* (v M)[col] = dot(v, M[col]) */
        for (j = 0; j < tb.cols; j++) {
            float *o = O + (size_t)j * L;
            for (l = 0; l < L; l++) o[l] = 0;
            for (k = 0; k < tb.rows; k++) {
                const float *a = A + (size_t)k * L, *b = B + (size_t)(j * tb.rows + k) * L;
                for (l = 0; l < L; l++) o[l] += a[l] * b[l];
            }
        }
    } else {
        /* (A B)[col j][row i] = sum over k of A[k][i] B[j][k] */
        for (j = 0; j < tb.cols; j++)
            for (i = 0; i < ta.rows; i++) {
                float *o = O + (size_t)(j * ta.rows + i) * L;
                for (l = 0; l < L; l++) o[l] = 0;
                for (k = 0; k < ta.cols; k++) {
                    const float *a = A + (size_t)(k * ta.rows + i) * L, *b = B + (size_t)(j * tb.rows + k) * L;
                    for (l = 0; l < L; l++) o[l] += a[l] * b[l];
                }
            }
    }
}

static void ev_ctor(R *r, node *e)
{
    aty t = e->t;
    int n = tsize(t), i, l, k = 0;
    float *O = SL(r, e->slot);
    if (!t.arr && e->nk == 1 && is_scalar(e->kids[0]->t)) {
        const float *a = SL(r, e->kids[0]->slot);
        for (i = 0; i < n; i++) {
            float *o = O + (size_t)i * L;
            bool diag = !is_matrix(t) || (i / t.rows == i % t.rows);
            for (l = 0; l < L; l++) o[l] = diag ? cvt(a[l], t.base) : 0;
        }
        return;
    }
    if (!t.arr && e->nk == 1 && is_matrix(t) && is_matrix(e->kids[0]->t)) {
        aty at = e->kids[0]->t;
        const float *A = SL(r, e->kids[0]->slot);
        int c, w;
        for (c = 0; c < t.cols; c++)
            for (w = 0; w < t.rows; w++) {
                float *o = O + (size_t)(c * t.rows + w) * L;
                if (c < at.cols && w < at.rows) memcpy(o, A + (size_t)(c * at.rows + w) * L, sizeof(float) * L);
                else for (l = 0; l < L; l++) o[l] = c == w ? 1.0f : 0.0f;
            }
        return;
    }
    for (i = 0; i < e->nk && k < n; i++) {
        node *a = e->kids[i];
        const float *A = SL(r, a->slot);
        int j, na = tsize(a->t);
        for (j = 0; j < na && k < n; j++, k++) {
            const float *s = A + (size_t)j * L;
            float *o = O + (size_t)k * L;
            if (a->t.base == t.base) memcpy(o, s, sizeof(float) * L);
            else for (l = 0; l < L; l++) o[l] = cvt(s[l], t.base);
        }
    }
}

static float srgb_to_linear(float v)
{
    float a = fabsf(v), s = v < 0 ? -1.0f : 1.0f;
    return s * (a <= 0.04045f ? a / 12.92f : powf((a + 0.055f) / 1.055f, 2.4f));
}

static float linear_to_srgb(float v)
{
    float a = fabsf(v), s = v < 0 ? -1.0f : 1.0f;
    return s * (a <= 0.0031308f ? a * 12.92f : 1.055f * powf(a, 1.0f / 2.4f) - 0.055f);
}

static float det3(const float *m, int stride_col, int l, int c0, int c1, int c2, int r0, int r1, int r2, const float *M)
{
    (void)m;
#define AT(c, w) M[(size_t)((c) * stride_col + (w)) * L + (size_t)l]
    return AT(c0, r0) * (AT(c1, r1) * AT(c2, r2) - AT(c2, r1) * AT(c1, r2)) - AT(c1, r0) * (AT(c0, r1) * AT(c2, r2) - AT(c2, r1) * AT(c0, r2)) +
           AT(c2, r0) * (AT(c0, r1) * AT(c1, r2) - AT(c1, r1) * AT(c0, r2));
#undef AT
}

static void matrix_inverse(const float *M, float *O, int n, float *det_out)
{
    int l;
    for (l = 0; l < L; l++) {
#define AT(c, w) M[(size_t)((c) * n + (w)) * L + (size_t)l]
#define OUT(c, w) O[(size_t)((c) * n + (w)) * L + (size_t)l]
        if (n == 2) {
            float d = AT(0, 0) * AT(1, 1) - AT(1, 0) * AT(0, 1);
            if (det_out) { det_out[l] = d; continue; }
            OUT(0, 0) = AT(1, 1) / d; OUT(0, 1) = -AT(0, 1) / d;
            OUT(1, 0) = -AT(1, 0) / d; OUT(1, 1) = AT(0, 0) / d;
        } else if (n == 3) {
            float d = det3(NULL, 3, l, 0, 1, 2, 0, 1, 2, M);
            int c, w;
            if (det_out) { det_out[l] = d; continue; }
            for (c = 0; c < 3; c++)
                for (w = 0; w < 3; w++) {
                    /* the inverse's [c][w] is the cofactor of [w][c] over the determinant */
                    int c1 = (w + 1) % 3, c2 = (w + 2) % 3, w1 = (c + 1) % 3, w2 = (c + 2) % 3;
                    OUT(c, w) = (AT(c1, w1) * AT(c2, w2) - AT(c2, w1) * AT(c1, w2)) / d;
                }
        } else {
            float cof[16], d = 0;
            int c, w, i, j;
            for (c = 0; c < 4; c++)
                for (w = 0; w < 4; w++) {
                    int cs[3], ws[3], nc = 0, nw = 0;
                    float sub;
                    for (i = 0; i < 4; i++) if (i != c) cs[nc++] = i;
                    for (j = 0; j < 4; j++) if (j != w) ws[nw++] = j;
                    sub = det3(NULL, 4, l, cs[0], cs[1], cs[2], ws[0], ws[1], ws[2], M);
                    cof[c * 4 + w] = ((c + w) & 1) ? -sub : sub;
                }
            for (c = 0; c < 4; c++) d += AT(c, 0) * cof[c * 4 + 0];
            if (det_out) { det_out[l] = d; continue; }
            for (c = 0; c < 4; c++)
                for (w = 0; w < 4; w++) OUT(c, w) = cof[w * 4 + c] / d;
        }
#undef AT
#undef OUT
    }
}

static void ev_builtin(R *r, node *e)
{
    int id = e->op, n = e->nk, N = tsize(e->t), i, l;
    float *O = SL(r, e->slot);
    const float *A = SL(r, e->kids[0]->slot), *B = n > 1 ? SL(r, e->kids[1]->slot) : NULL, *C = n > 2 ? SL(r, e->kids[2]->slot) : NULL;
    int na = tsize(e->kids[0]->t), nb = n > 1 ? tsize(e->kids[1]->t) : 0, nc = n > 2 ? tsize(e->kids[2]->t) : 0;
    if (id < BI_CW_END || id == BI_SELECT) {
        for (i = 0; i < N; i++) {
            const float *a = A + (size_t)(na == 1 ? 0 : i) * L;
            const float *b = B ? B + (size_t)(nb == 1 ? 0 : i) * L : NULL;
            const float *c = C ? C + (size_t)(nc == 1 ? 0 : i) * L : NULL;
            float *o = O + (size_t)i * L;
            switch (id) {
            case BI_RADIANS: for (l = 0; l < L; l++) o[l] = a[l] * 0.017453292519943295f; break;
            case BI_DEGREES: for (l = 0; l < L; l++) o[l] = a[l] * 57.29577951308232f; break;
            case BI_SIN: for (l = 0; l < L; l++) o[l] = sinf(a[l]); break;
            case BI_COS: for (l = 0; l < L; l++) o[l] = cosf(a[l]); break;
            case BI_TAN: for (l = 0; l < L; l++) o[l] = tanf(a[l]); break;
            case BI_ASIN: for (l = 0; l < L; l++) o[l] = asinf(a[l]); break;
            case BI_ACOS: for (l = 0; l < L; l++) o[l] = acosf(a[l]); break;
            case BI_ATAN: for (l = 0; l < L; l++) o[l] = atanf(a[l]); break;
            case BI_SINH: for (l = 0; l < L; l++) o[l] = sinhf(a[l]); break;
            case BI_COSH: for (l = 0; l < L; l++) o[l] = coshf(a[l]); break;
            case BI_TANH: for (l = 0; l < L; l++) o[l] = tanhf(a[l]); break;
            case BI_ASINH: for (l = 0; l < L; l++) o[l] = logf(a[l] + sqrtf(a[l] * a[l] + 1)); break;
            case BI_ACOSH: for (l = 0; l < L; l++) o[l] = logf(a[l] + sqrtf(a[l] * a[l] - 1)); break;
            case BI_ATANH: for (l = 0; l < L; l++) o[l] = 0.5f * logf((1 + a[l]) / (1 - a[l])); break;
            case BI_EXP: for (l = 0; l < L; l++) o[l] = expf(a[l]); break;
            case BI_LOG: for (l = 0; l < L; l++) o[l] = logf(a[l]); break;
            case BI_EXP2: for (l = 0; l < L; l++) o[l] = exp2f(a[l]); break;
            case BI_LOG2: for (l = 0; l < L; l++) o[l] = log2f(a[l]); break;
            case BI_SQRT: for (l = 0; l < L; l++) o[l] = sqrtf(a[l]); break;
            case BI_INVSQRT: for (l = 0; l < L; l++) o[l] = 1.0f / sqrtf(a[l]); break;
            case BI_ABS: for (l = 0; l < L; l++) o[l] = fabsf(a[l]); break;
            case BI_SIGN: for (l = 0; l < L; l++) o[l] = a[l] > 0 ? 1.0f : a[l] < 0 ? -1.0f : 0.0f; break;
            case BI_FLOOR: for (l = 0; l < L; l++) o[l] = floorf(a[l]); break;
            case BI_CEIL: for (l = 0; l < L; l++) o[l] = ceilf(a[l]); break;
            case BI_FRACT: for (l = 0; l < L; l++) o[l] = a[l] - floorf(a[l]); break;
            case BI_TRUNC: for (l = 0; l < L; l++) o[l] = truncf(a[l]); break;
            case BI_ROUND: for (l = 0; l < L; l++) o[l] = roundf(a[l]); break;
            case BI_ROUNDEVEN: for (l = 0; l < L; l++) o[l] = (float)nearbyint(a[l]); break;
            case BI_SATURATE: for (l = 0; l < L; l++) o[l] = a[l] < 0 ? 0.0f : a[l] > 1 ? 1.0f : a[l]; break;
            case BI_POW: for (l = 0; l < L; l++) o[l] = powf(a[l], b[l]); break;
            case BI_ATAN2: for (l = 0; l < L; l++) o[l] = atan2f(a[l], b[l]); break;
            case BI_MOD: for (l = 0; l < L; l++) o[l] = a[l] - b[l] * floorf(a[l] / b[l]); break;
            case BI_MIN: for (l = 0; l < L; l++) o[l] = b[l] < a[l] ? b[l] : a[l]; break;
            case BI_MAX: for (l = 0; l < L; l++) o[l] = a[l] < b[l] ? b[l] : a[l]; break;
            case BI_STEP: for (l = 0; l < L; l++) o[l] = b[l] < a[l] ? 0.0f : 1.0f; break;
            case BI_CLAMP: for (l = 0; l < L; l++) { float v = a[l] < b[l] ? b[l] : a[l]; o[l] = c[l] < v ? c[l] : v; } break;
            case BI_MIX: for (l = 0; l < L; l++) o[l] = a[l] + (b[l] - a[l]) * c[l]; break;
            case BI_SMOOTHSTEP:
                for (l = 0; l < L; l++) {
                    float t = (c[l] - a[l]) / (b[l] - a[l]);
                    t = t < 0 ? 0 : t > 1 ? 1 : t;
                    o[l] = t * t * (3 - 2 * t);
                }
                break;
            case BI_SELECT: for (l = 0; l < L; l++) o[l] = c[l] != 0 ? b[l] : a[l]; break;
            default: break;
            }
        }
        return;
    }
    switch (id) {
    case BI_LENGTH: case BI_DISTANCE: case BI_DOT:
        for (l = 0; l < L; l++) {
            float s = 0;
            for (i = 0; i < na; i++) {
                float a = A[(size_t)i * L + (size_t)l], v;
                if (id == BI_DOT) v = a * B[(size_t)i * L + (size_t)l];
                else {
                    float d = id == BI_DISTANCE ? a - B[(size_t)i * L + (size_t)l] : a;
                    v = d * d;
                }
                s += v;
            }
            O[l] = id == BI_DOT ? s : sqrtf(s);
        }
        break;
    case BI_CROSS:
        for (l = 0; l < L; l++) {
            float a0 = A[l], a1 = A[L + l], a2 = A[2 * L + l], b0 = B[l], b1 = B[L + l], b2 = B[2 * L + l];
            O[l] = a1 * b2 - a2 * b1;
            O[L + l] = a2 * b0 - a0 * b2;
            O[2 * L + l] = a0 * b1 - a1 * b0;
        }
        break;
    case BI_NORMALIZE:
        for (l = 0; l < L; l++) {
            float s = 0;
            for (i = 0; i < na; i++) s += A[(size_t)i * L + (size_t)l] * A[(size_t)i * L + (size_t)l];
            s = 1.0f / sqrtf(s);
            for (i = 0; i < na; i++) O[(size_t)i * L + (size_t)l] = A[(size_t)i * L + (size_t)l] * s;
        }
        break;
    case BI_FACEFORWARD:   /* N, I, Nref: N if dot(Nref, I) < 0, else -N */
        for (l = 0; l < L; l++) {
            float d = 0;
            for (i = 0; i < na; i++) d += C[(size_t)i * L + (size_t)l] * B[(size_t)i * L + (size_t)l];
            for (i = 0; i < na; i++) O[(size_t)i * L + (size_t)l] = d < 0 ? A[(size_t)i * L + (size_t)l] : -A[(size_t)i * L + (size_t)l];
        }
        break;
    case BI_REFLECT:   /* I - 2 dot(N, I) N */
        for (l = 0; l < L; l++) {
            float d = 0;
            for (i = 0; i < na; i++) d += A[(size_t)i * L + (size_t)l] * B[(size_t)i * L + (size_t)l];
            for (i = 0; i < na; i++) O[(size_t)i * L + (size_t)l] = A[(size_t)i * L + (size_t)l] - 2 * d * B[(size_t)i * L + (size_t)l];
        }
        break;
    case BI_REFRACT:
        for (l = 0; l < L; l++) {
            float d = 0, eta = C[l], k;
            for (i = 0; i < na; i++) d += A[(size_t)i * L + (size_t)l] * B[(size_t)i * L + (size_t)l];
            k = 1 - eta * eta * (1 - d * d);
            for (i = 0; i < na; i++)
                O[(size_t)i * L + (size_t)l] = k < 0 ? 0 : eta * A[(size_t)i * L + (size_t)l] - (eta * d + sqrtf(k)) * B[(size_t)i * L + (size_t)l];
        }
        break;
    case BI_MATCOMPMULT:
        for (i = 0; i < N; i++)
            for (l = 0; l < L; l++) O[(size_t)i * L + (size_t)l] = A[(size_t)i * L + (size_t)l] * B[(size_t)i * L + (size_t)l];
        break;
    case BI_TRANSPOSE: {
        aty t = e->kids[0]->t;
        int c, w;
        for (c = 0; c < t.cols; c++)
            for (w = 0; w < t.rows; w++) memcpy(O + (size_t)(w * t.cols + c) * L, A + (size_t)(c * t.rows + w) * L, sizeof(float) * L);
        break;
    }
    case BI_INVERSE:
        matrix_inverse(A, O, e->t.rows, NULL);
        break;
    case BI_DETERMINANT:
        matrix_inverse(A, NULL, e->kids[0]->t.rows, O);
        break;
    case BI_LT: case BI_LE: case BI_GT: case BI_GE: case BI_EQ: case BI_NE:
        for (i = 0; i < N; i++) {
            const float *a = A + (size_t)i * L, *b = B + (size_t)i * L;
            float *o = O + (size_t)i * L;
            for (l = 0; l < L; l++) {
                bool v = id == BI_LT ? a[l] < b[l] : id == BI_LE ? a[l] <= b[l] : id == BI_GT ? a[l] > b[l] : id == BI_GE ? a[l] >= b[l]
                       : id == BI_EQ ? a[l] == b[l] : a[l] != b[l];
                o[l] = v ? 1.0f : 0.0f;
            }
        }
        break;
    case BI_ANY: case BI_ALL:
        for (l = 0; l < L; l++) {
            bool v = id == BI_ALL;
            for (i = 0; i < na; i++) {
                bool c = A[(size_t)i * L + (size_t)l] != 0;
                v = id == BI_ALL ? v && c : v || c;
            }
            O[l] = v ? 1.0f : 0.0f;
        }
        break;
    case BI_NOT:
        for (i = 0; i < N; i++)
            for (l = 0; l < L; l++) O[(size_t)i * L + (size_t)l] = A[(size_t)i * L + (size_t)l] != 0 ? 0.0f : 1.0f;
        break;
    case BI_UNPREMUL:
        for (l = 0; l < L; l++) {
            float a = A[3 * L + l], k = a > 0 ? 1.0f / a : 0.0f;
            for (i = 0; i < 3; i++) O[(size_t)i * L + (size_t)l] = A[(size_t)i * L + (size_t)l] * k;
            O[3 * L + l] = a;
        }
        break;
    default:   /* toLinearSrgb, fromLinearSrgb: the colour part; an alpha passes */
        for (i = 0; i < N; i++)
            for (l = 0; l < L; l++) {
                float v = A[(size_t)i * L + (size_t)l];
                O[(size_t)i * L + (size_t)l] = i == 3 ? v : id == BI_TOLINEAR ? srgb_to_linear(v) : linear_to_srgb(v);
            }
        break;
    }
}

/* A tile mode applied to a pixel coordinate: the pixel to read, or -1 for none (DECAL). */
static int tile(int i, int n, int mode)
{
    if (i >= 0 && i < n) return i;
    switch (mode) {
    case 1: i %= n; return i < 0 ? i + n : i;
    case 2: {
        int period = 2 * n;
        i %= period;
        if (i < 0) i += period;
        return i < n ? i : period - 1 - i;
    }
    case 3: return -1;
    default: return i < 0 ? 0 : n - 1;
    }
}

static float tile_coord(float v, int n, int mode)
{
    /* far coordinates brought near first, so that the int they become is exact */
    if (v > 1e7f || v < -1e7f) {
        if (mode == 1) v = fmodf(v, (float)n);
        else if (mode == 2) v = fmodf(v, (float)(2 * n));
        else v = v < 0 ? -1.0f : (float)n;
    }
    return v;
}

static void texel(const childst *c, int x, int y, float *rgba)
{
    u32 v;
    x = tile(x, c->w, c->tx);
    y = tile(y, c->h, c->ty);
    if (x < 0 || y < 0) {
        rgba[0] = rgba[1] = rgba[2] = rgba[3] = 0;
        return;
    }
    v = c->px[(size_t)y * (size_t)c->w + (size_t)x];
    rgba[0] = (float)((v >> 16) & 255) * (1.0f / 255);
    rgba[1] = (float)((v >> 8) & 255) * (1.0f / 255);
    rgba[2] = (float)(v & 255) * (1.0f / 255);
    rgba[3] = (float)(v >> 24) * (1.0f / 255);
}

static void ev_eval(R *r, node *e, u32 m)
{
    const childst *c = &r->s->ch[e->child];
    const float *XY = SL(r, e->a->slot);
    float *O = SL(r, e->slot);
    float X[L], Y[L];
    int l, i;
    for (l = 0; l < L; l++) {
        float x = XY[l], y = XY[L + l];
        if (c->has_inv) {
            X[l] = c->inv[0] * x + c->inv[1] * y + c->inv[2];
            Y[l] = c->inv[3] * x + c->inv[4] * y + c->inv[5];
        } else {
            X[l] = x;
            Y[l] = y;
        }
    }
    if (c->kind == 1) {
        for (l = 0; l < L; l++) {
            float rgba[4];
            if (!(m & (1u << l))) continue;
            if (!c->filter) {
                float x = tile_coord(X[l], c->w, c->tx), y = tile_coord(Y[l], c->h, c->ty);
                texel(c, (int)floorf(x), (int)floorf(y), rgba);
            } else {
                float x = tile_coord(X[l], c->w, c->tx) - 0.5f, y = tile_coord(Y[l], c->h, c->ty) - 0.5f;
                float fx = floorf(x), fy = floorf(y), wx = x - fx, wy = y - fy, q[4][4];
                int ix = (int)fx, iy = (int)fy;
                texel(c, ix, iy, q[0]);
                texel(c, ix + 1, iy, q[1]);
                texel(c, ix, iy + 1, q[2]);
                texel(c, ix + 1, iy + 1, q[3]);
                for (i = 0; i < 4; i++) rgba[i] = (q[0][i] * (1 - wx) + q[1][i] * wx) * (1 - wy) + (q[2][i] * (1 - wx) + q[3][i] * wx) * wy;
            }
            for (i = 0; i < 4; i++) O[(size_t)i * L + (size_t)l] = rgba[i];
        }
    } else if (c->kind == 2 && c->sh && r->depth < MAX_DEPTH) {
        float out[4 * L];
        bool abort = false;
        run_main(c->sh, c->sh->mem, X, Y, m, out, r->depth + 1, &abort);
        if (abort) r->abort = true;
        memcpy(O, out, sizeof(out));
    } else {
        memset(O, 0, sizeof(float) * 4 * L);
        if (c->kind == 2) r->abort = true;
    }
}

static void ev_call(R *r, node *e, u32 m)
{
    func *f = e->f;
    int i, n = e->nk;
    u32 retm = r->retm, brk = r->brk, cont = r->cont;
    if (r->calls >= MAX_CALLS) {
        r->abort = true;
        return;
    }
    for (i = 0; i < n; i++)
        if (f->p[i]->qual != 1) ev(r, e->kids[i], m);
    for (i = 0; i < n; i++) {
        size_t bytes = sizeof(float) * L * (size_t)tsize(f->p[i]->t);
        if (f->p[i]->qual != 1) memmove(SL(r, f->p[i]->slot), SL(r, e->kids[i]->slot), bytes);
        else memset(SL(r, f->p[i]->slot), 0, bytes);
    }
    if (f->ret_slot >= 0) memset(SL(r, f->ret_slot), 0, sizeof(float) * L * (size_t)tsize(f->ret));
    r->retm = 0;
    r->calls++;
    ex(r, f->body, m);
    r->calls--;
    r->retm = retm;
    r->brk = brk;
    r->cont = cont;
    for (i = 0; i < n; i++) {
        if (!f->p[i]->qual) continue;
        if (e->ref[i].dyn) ev(r, e->ref[i].dyn, m);
        store(r, &e->ref[i], SL(r, f->p[i]->slot), m);
    }
    if (f->ret_slot >= 0) memcpy(SL(r, e->slot), SL(r, f->ret_slot), sizeof(float) * L * (size_t)tsize(f->ret));
}

static void ev(R *r, node *e, u32 m)
{
    int i, l, n;
    if (e->alias || r->abort) return;
    switch (e->k) {
    case E_CONV: {
        const float *A;
        float *O;
        ev(r, e->a, m);
        A = SL(r, e->a->slot);
        O = SL(r, e->slot);
        n = tsize(e->t);
        for (i = 0; i < n * L; i++) O[i] = cvt(A[i], e->t.base);
        break;
    }
    case E_SWZ: {
        const float *A;
        float *O;
        ev(r, e->a, m);
        A = SL(r, e->a->slot);
        O = SL(r, e->slot);
        for (i = 0; i < e->nsw; i++) {
            float *o = O + (size_t)i * L;
            if (e->sw[i] >= 0) memcpy(o, A + (size_t)e->sw[i] * L, sizeof(float) * L);
            else for (l = 0; l < L; l++) o[l] = e->sw[i] == -1 ? 0.0f : 1.0f;
        }
        break;
    }
    case E_INDEX: {
        const float *A, *I;
        float *O;
        int esz = tsize(e->t);
        int count = e->a->t.arr ? e->a->t.arr : is_matrix(e->a->t) ? e->a->t.cols : e->a->t.rows;
        ev(r, e->a, m);
        ev(r, e->b, m);
        A = SL(r, e->a->slot);
        I = SL(r, e->b->slot);
        O = SL(r, e->slot);
        for (l = 0; l < L; l++) {
            int k = lane_index(I[l], count);
            for (i = 0; i < esz; i++) O[(size_t)i * L + (size_t)l] = A[(size_t)(k * esz + i) * L + (size_t)l];
        }
        break;
    }
    case E_NEG: case E_NOT: case E_BNOT: {
        const float *A;
        float *O;
        ev(r, e->a, m);
        A = SL(r, e->a->slot);
        O = SL(r, e->slot);
        n = tsize(e->t) * L;
        if (e->k == E_NEG) for (i = 0; i < n; i++) O[i] = -A[i];
        else if (e->k == E_NOT) for (i = 0; i < n; i++) O[i] = A[i] != 0 ? 0.0f : 1.0f;
        else for (i = 0; i < n; i++) O[i] = (float)~toi(A[i]);
        break;
    }
    case E_BIN:
        ev(r, e->a, m);
        ev(r, e->b, m);
        ev_bin(r, e);
        break;
    case E_MATMUL:
        ev(r, e->a, m);
        ev(r, e->b, m);
        ev_matmul(r, e);
        break;
    case E_LOGIC: {
        u32 ta, mb;
        const float *A, *B;
        float *O = SL(r, e->slot);
        ev(r, e->a, m);
        A = SL(r, e->a->slot);
        ta = truth(A, 0xFFFFFFFFu);
        mb = e->op == OP_LAND ? (m & ta) : e->op == OP_LOR ? (m & ~ta) : m;
        if (mb) ev(r, e->b, mb);
        B = SL(r, e->b->slot);
        for (l = 0; l < L; l++) {
            bool a = (ta >> l) & 1, b = (mb >> l) & 1 ? B[l] != 0 : false;
            O[l] = (e->op == OP_LAND ? a && b : e->op == OP_LOR ? a || b : a != b) ? 1.0f : 0.0f;
        }
        break;
    }
    case E_TERN: {
        u32 t, mt, mf;
        const float *A, *B;
        float *O = SL(r, e->slot);
        ev(r, e->a, m);
        t = truth(SL(r, e->a->slot), 0xFFFFFFFFu);
        mt = m & t;
        mf = m & ~t;
        if (mt) ev(r, e->b, mt);
        if (mf) ev(r, e->c, mf);
        A = SL(r, e->b->slot);
        B = SL(r, e->c->slot);
        n = tsize(e->t);
        for (i = 0; i < n; i++)
            for (l = 0; l < L; l++) O[(size_t)i * L + (size_t)l] = (t >> l) & 1 ? A[(size_t)i * L + (size_t)l] : B[(size_t)i * L + (size_t)l];
        break;
    }
    case E_ASSIGN:
        ev(r, e->b, m);
        if (e->slot2) memcpy(SL(r, e->slot), SL(r, e->b->slot), sizeof(float) * L * (size_t)tsize(e->t));
        if (e->ref->dyn) ev(r, e->ref->dyn, m);
        store(r, e->ref, SL(r, e->slot), m);
        break;
    case E_POSTINC: {
        const float *A;
        float *old, *nw;
        ev(r, e->a, m);
        A = SL(r, e->a->slot);
        old = SL(r, e->slot);
        nw = SL(r, e->slot2);
        n = tsize(e->t) * L;
        memcpy(old, A, sizeof(float) * (size_t)n);
        for (i = 0; i < n; i++) nw[i] = e->op == OP_ADD ? old[i] + 1 : old[i] - 1;
        if (e->ref->dyn) ev(r, e->ref->dyn, m);
        store(r, e->ref, nw, m);
        break;
    }
    case E_CALL:
        ev_call(r, e, m);
        break;
    case E_BUILTIN:
        for (i = 0; i < e->nk; i++) ev(r, e->kids[i], m);
        ev_builtin(r, e);
        break;
    case E_CTOR:
        for (i = 0; i < e->nk; i++) ev(r, e->kids[i], m);
        ev_ctor(r, e);
        break;
    case E_EVAL:
        ev(r, e->a, m);
        ev_eval(r, e, m);
        break;
    default:
        break;
    }
}

static u32 ex(R *r, node *s, u32 m)
{
    int i;
    if (!m || r->abort) return m;
    switch (s->k) {
    case S_BLOCK:
        for (i = 0; i < s->nk && m; i++) m = ex(r, s->kids[i], m);
        return m;
    case S_EXPR:
        ev(r, s->a, m);
        return m;
    case S_DECL: {
        int n = tsize(s->v->t);
        if (s->a) {
            ev(r, s->a, m);
            for (i = 0; i < n; i++) masked_copy(SL(r, s->v->slot + i), SL(r, s->a->slot + i), m);
        } else {
            float zero[L];
            memset(zero, 0, sizeof(zero));
            for (i = 0; i < n; i++) masked_copy(SL(r, s->v->slot + i), zero, m);
        }
        return m;
    }
    case S_IF: {
        u32 t, out = 0;
        ev(r, s->a, m);
        t = truth(SL(r, s->a->slot), m);
        if (t) out |= ex(r, s->b, t);
        if (m & ~t) out |= s->c ? ex(r, s->c, m & ~t) : (m & ~t);
        return out;
    }
    case S_FOR: case S_WHILE: case S_DO: {
        u32 live = m, brk = r->brk, cont = r->cont;
        bool first = true;
        if (s->d) live = ex(r, s->d, live);
        for (;;) {
            u32 after;
            if (s->a && !(s->k == S_DO && first)) {
                ev(r, s->a, live);
                live &= truth(SL(r, s->a->slot), live);
            }
            first = false;
            if (!live || r->abort) break;
            if (++r->turns > MAX_TURNS) {
                r->abort = true;
                break;
            }
            r->brk = 0;
            r->cont = 0;
            after = ex(r, s->b, live);
            live = (after | r->cont) & ~r->brk & ~r->retm;
            if (s->c && live) ev(r, s->c, live);
        }
        r->brk = brk;
        r->cont = cont;
        return m & ~r->retm;
    }
    case S_RET:
        if (s->a) {
            int n = tsize(s->f->ret);
            ev(r, s->a, m);
            for (i = 0; i < n; i++) masked_copy(SL(r, s->f->ret_slot + i), SL(r, s->a->slot + i), m);
        }
        r->retm |= m;
        return 0;
    case S_BRK:
        r->brk |= m;
        return 0;
    case S_CONT:
        r->cont |= m;
        return 0;
    default:
        return m;
    }
}

/* Memory, constants and uniforms in place for a run, for the program and every program it reads. */
static bool prepare(mg_agsl *s, int depth)
{
    int i, j, l;
    if (depth > MAX_DEPTH || s->busy) return false;
    if (!s->mem) {
        s->mem = (float *)calloc((size_t)(s->nslots ? s->nslots : 1) * L, sizeof(float));
        if (!s->mem) return false;
    }
    for (i = 0; i < s->nk; i++)
        for (j = 0; j < s->k[i].n; j++)
            for (l = 0; l < L; l++) s->mem[(size_t)(s->k[i].slot + j) * L + (size_t)l] = s->k[i].v[j];
    for (i = 0; i < s->nu; i++) {
        int n = tsize(s->u[i].t);
        for (j = 0; j < n; j++)
            for (l = 0; l < L; l++) s->mem[(size_t)(s->u[i].slot + j) * L + (size_t)l] = s->uval[s->u[i].off + j];
    }
    s->busy = true;
    for (i = 0; i < s->nchild; i++)
        if (s->ch[i].kind == 2 && s->ch[i].sh && !prepare(s->ch[i].sh, depth + 1)) {
            s->busy = false;
            return false;
        }
    s->busy = false;
    return true;
}

/* The program for L pixels, in the memory given: the instance's own, or a worker's copy of it (render_rows). */
static void run_main(mg_agsl *s, float *mem, const float *X, const float *Y, u32 m, float *out, int depth, bool *abort)
{
    R r;
    int i;
    memset(&r, 0, sizeof(r));
    r.s = s;
    r.mem = mem;
    r.depth = depth;
    memcpy(SL(&r, s->coord->slot), X, sizeof(float) * L);
    memcpy(SL(&r, s->coord->slot + 1), Y, sizeof(float) * L);
    for (i = 0; i < s->nginit; i++) ex(&r, s->ginit[i], 0xFFFFFFFFu);
    memset(SL(&r, s->main->ret_slot), 0, sizeof(float) * L * 4);
    ex(&r, s->main->body, m);
    memcpy(out, SL(&r, s->main->ret_slot), sizeof(float) * L * 4);
    if (r.abort) *abort = true;
}

static u32 channel(float v, float hi)
{
    if (!(v > 0)) return 0;
    if (v > hi) v = hi;
    return (u32)(v * 255.0f + 0.5f);
}

/* One worker's share of a render: rows first, first + step, ... in its own memory. */
typedef struct rows_job {
    mg_agsl *s;
    float *mem;
    u32 *px;
    int w, h, stride, first, step;
    const float *m;
    bool abort;
} rows_job;

static void MG_HOSTCB render_rows(void *arg)
{
    rows_job *j = (rows_job *)arg;
    float X[L], Y[L], out[4 * L];
    int x, y, l;
    for (y = j->first; y < j->h && !j->abort; y += j->step) {
        u32 *row = (u32 *)((u8 *)j->px + (size_t)y * (size_t)j->stride);
        float py = (float)y + 0.5f;
        for (x = 0; x < j->w && !j->abort; x += L) {
            int n = j->w - x < L ? j->w - x : L;
            u32 mask = n == L ? 0xFFFFFFFFu : (1u << n) - 1;
            for (l = 0; l < L; l++) {
                float pxc = (float)(x + l) + 0.5f;
                X[l] = j->m[0] * pxc + j->m[1] * py + j->m[2];
                Y[l] = j->m[3] * pxc + j->m[4] * py + j->m[5];
            }
            run_main(j->s, j->mem, X, Y, mask, out, 0, &j->abort);
            for (l = 0; l < n; l++) {
                u32 A = channel(out[3 * L + l], 1.0f);
                float hi = (float)A / 255.0f;   /* premultiplied: a colour no more than its alpha, as Skia's store clamps */
                row[x + l] = A << 24 | channel(out[l], hi) << 16 | channel(out[L + l], hi) << 8 | channel(out[2 * L + l], hi);
            }
        }
    }
}

/*
 * A big picture (64K pixels or more) is shared among up to four threads, row by row, each in a copy of the memory with
 * the constants and uniforms in it -- unless an input is another program, whose memory is its own and not copied.
 */
#define RENDER_WORKERS 4

bool mg_agsl_render(mg_agsl *s, u32 *px, int w, int h, int stride, const float *m)
{
    rows_job jobs[RENDER_WORKERS];
    mg_thread *threads[RENDER_WORKERS];
    int n = 1, i, y;
    bool abort = false;
    if (!s || !px || w <= 0 || h <= 0 || stride < w * 4 || !m) return false;
    if (!prepare(s, 0)) abort = true;
    if (!abort && (i64)w * h >= 65536 && h >= 2 * RENDER_WORKERS) {
        n = mg_cpu_count();
        if (n > RENDER_WORKERS) n = RENDER_WORKERS;
        for (i = 0; i < s->nchild; i++)
            if (s->ch[i].kind == 2) n = 1;
        if (n < 1) n = 1;
    }
    memset(jobs, 0, sizeof(jobs));
    memset(threads, 0, sizeof(threads));
    for (i = 0; i < n && !abort; i++) {
        jobs[i].s = s;
        jobs[i].px = px;
        jobs[i].w = w;
        jobs[i].h = h;
        jobs[i].stride = stride;
        jobs[i].first = i;
        jobs[i].step = n;
        jobs[i].m = m;
        jobs[i].mem = s->mem;
        if (i == 0) continue;
        jobs[i].mem = (float *)malloc(sizeof(float) * L * (size_t)(s->nslots ? s->nslots : 1));
        if (jobs[i].mem) {
            memcpy(jobs[i].mem, s->mem, sizeof(float) * L * (size_t)(s->nslots ? s->nslots : 1));
            threads[i] = mg_thread_start(render_rows, &jobs[i], 256 << 10, "AGSL render");
        }
        if (!threads[i]) {
            /* no thread: these rows are done on this one, after its own */
            free(jobs[i].mem);
            jobs[i].mem = NULL;
        }
    }
    if (!abort) {
        render_rows(&jobs[0]);
        abort = jobs[0].abort;
    }
    for (i = 1; i < n; i++) {
        if (threads[i]) {
            mg_thread_join(threads[i]);
        } else if (jobs[i].s && !abort) {
            jobs[i].mem = s->mem;
            render_rows(&jobs[i]);
        }
        if (jobs[i].abort) abort = true;
        if (jobs[i].mem != s->mem) free(jobs[i].mem);
    }
    if (abort) {
        for (y = 0; y < h; y++) memset((u8 *)px + (size_t)y * (size_t)stride, 0, (size_t)w * 4);
        s->aborted = true;
        return false;
    }
    return true;
}
