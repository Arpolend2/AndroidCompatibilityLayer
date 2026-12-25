/*
 * printf for the core on iOS (host/darwin/mg_ios_prefix.h says why it is needed).
 *
 * Compiled with the rest of the core to Android's calling convention, so the
 * va_arg below reads every argument where an Android caller -- the core
 * itself, or guest code through bionic/mg_libc_stdio.c -- put it. Each
 * conversion is then made by iOS's own snprintf, handed that one argument with
 * nothing but 32-bit words (mg_darwin_sys.c), which lays out the same either
 * way. Wide strings are made UTF-8 here: Android's are always, and iOS's
 * snprintf turns %ls into the C locale's multibyte, which refuses anything
 * beyond ASCII.
 */
#if defined(__APPLE__)

#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "darwin/mg_darwin_sys.h"
#include "darwin/mg_ios_prefix.h"

typedef struct sink {
    char *buf;
    size_t cap;                        /* bytes buf may take, its NUL included */
    size_t len;                        /* bytes the whole output has, written or not */
} sink;

static void put(sink *s, const char *p, size_t n)
{
    if (s->len < s->cap) {
        size_t room = s->cap - 1 - s->len, k = n < room ? n : room;
        memcpy(s->buf + s->len, p, k);
    }
    s->len += n;
}

static void pad(sink *s, char c, int n)
{
    char block[32];
    memset(block, c, sizeof(block));
    while (n > 0) {
        int k = n < (int)sizeof(block) ? n : (int)sizeof(block);
        put(s, block, (size_t)k);
        n -= k;
    }
}

enum { A_NONE, A_I32, A_I64, A_F64, A_PTR };

typedef union arg {
    uint32_t i;
    uint64_t l;
    double d;
    const void *p;
} arg;

typedef struct spec {
    char flags[8];
    int width, prec;                   /* -1: not given */
    int width_pos, prec_pos;           /* positional '*n$', 0 when not; -1: '*' taken in turn */
    char length[3];
    char conv;
    int pos;                           /* n$, 0 when not */
} spec;

/* Where a va_list is passed on and consumed by other functions: in a structure, by its address. */
typedef struct vlist { va_list ap; } vlist;

static int kind_of(const spec *sp)
{
    bool wide64 = !strcmp(sp->length, "ll") || !strcmp(sp->length, "q") || !strcmp(sp->length, "j") || !strcmp(sp->length, "L");
    switch (sp->conv) {
    case 'd': case 'i': case 'u': case 'o': case 'x': case 'X': return wide64 ? A_I64 : A_I32;
    case 'c': case 'C': return A_I32;
    case 's': case 'S': case 'p': case 'n': return A_PTR;
    case 'e': case 'E': case 'f': case 'F': case 'g': case 'G': case 'a': case 'A': return A_F64;
    default: return A_NONE;
    }
}

static int number(const char **p)
{
    int v = 0;
    while (**p >= '0' && **p <= '9') {
        if (v < 100000000) v = v * 10 + (**p - '0');
        (*p)++;
    }
    return v;
}

/* `p` is just past the '%'. Returns where the specification ends, or NULL when it is not one. */
static const char *parse(const char *p, spec *sp)
{
    const char *q;
    int nf = 0;
    memset(sp, 0, sizeof(*sp));
    sp->width = sp->prec = -1;
    q = p;
    if (*q >= '1' && *q <= '9') {
        int n = number(&q);
        if (*q == '$') {
            sp->pos = n;
            p = q + 1;
        }
    }
    while (*p && strchr("-+ #0'", *p)) {
        if (nf < (int)sizeof(sp->flags) - 1) sp->flags[nf++] = *p;
        p++;
    }
    if (*p == '*') {
        p++;
        q = p;
        if (*q >= '1' && *q <= '9') {
            int n = number(&q);
            if (*q == '$') {
                sp->width_pos = n;
                p = q + 1;
            } else {
                sp->width_pos = -1;
            }
        } else {
            sp->width_pos = -1;
        }
    } else if (*p >= '0' && *p <= '9') {
        sp->width = number(&p);
    }
    if (*p == '.') {
        p++;
        if (*p == '*') {
            p++;
            q = p;
            if (*q >= '1' && *q <= '9') {
                int n = number(&q);
                if (*q == '$') {
                    sp->prec_pos = n;
                    p = q + 1;
                } else {
                    sp->prec_pos = -1;
                }
            } else {
                sp->prec_pos = -1;
            }
        } else {
            sp->prec = number(&p);
        }
    }
    if ((p[0] == 'h' && p[1] == 'h') || (p[0] == 'l' && p[1] == 'l')) {
        sp->length[0] = p[0];
        sp->length[1] = p[1];
        p += 2;
    } else if (*p && strchr("hlLqjzt", *p)) {
        sp->length[0] = *p++;
    }
    if (!*p) return NULL;
    sp->conv = *p++;
    return p;
}

/* A wide character's UTF-8, as bionic writes it; the bytes written (up to 4). */
static int utf8_of(uint32_t c, char *out)
{
    if (c < 0x80) { out[0] = (char)c; return 1; }
    if (c < 0x800) { out[0] = (char)(0xC0 | (c >> 6)); out[1] = (char)(0x80 | (c & 0x3F)); return 2; }
    if (c < 0x10000) {
        out[0] = (char)(0xE0 | (c >> 12)); out[1] = (char)(0x80 | ((c >> 6) & 0x3F)); out[2] = (char)(0x80 | (c & 0x3F));
        return 3;
    }
    if (c < 0x110000) {
        out[0] = (char)(0xF0 | (c >> 18)); out[1] = (char)(0x80 | ((c >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((c >> 6) & 0x3F)); out[3] = (char)(0x80 | (c & 0x3F));
        return 4;
    }
    return -1;
}

/* Text already made, with the width and the '-' flag applied as printf does. */
static void justified(sink *s, const spec *sp, int width, const char *text, size_t n)
{
    bool left = strchr(sp->flags, '-') != NULL;
    int fill = width > (int)n ? width - (int)n : 0;
    if (!left) pad(s, ' ', fill);
    put(s, text, n);
    if (left) pad(s, ' ', fill);
}

static int wide(sink *s, const spec *sp, int width, int prec, const arg *a)
{
    char tmp[8];
    if (sp->conv == 'c' || sp->conv == 'C') {
        int k = utf8_of(a->i, tmp);
        if (k < 0) return -1;
        justified(s, sp, width, tmp, (size_t)k);
        return 0;
    }
    {
        const uint32_t *w = (const uint32_t *)a->p;
        size_t n = 0, cap = 64;
        char *out;
        if (!w) {
            justified(s, sp, width, "(null)", prec >= 0 && prec < 6 ? (size_t)prec : 6);
            return 0;
        }
        out = (char *)malloc(cap);
        if (!out) return -1;
        for (; *w; w++) {
            int k = utf8_of(*w, tmp);
            if (k < 0) { free(out); return -1; }
            /* The precision is a number of bytes, and a character is not split by it. */
            if (prec >= 0 && n + (size_t)k > (size_t)prec) break;
            if (n + (size_t)k > cap) {
                char *more = (char *)realloc(out, cap * 2);
                if (!more) { free(out); return -1; }
                out = more;
                cap *= 2;
            }
            memcpy(out + n, tmp, (size_t)k);
            n += (size_t)k;
        }
        justified(s, sp, width, out, n);
        free(out);
        return 0;
    }
}

/* One conversion, its argument fetched. -1 when it cannot be made (as printf returns then). */
static int convert(sink *s, const spec *sp, int width, int prec, const arg *a)
{
    char fmt[48], small[256];
    char *out = small;
    int kind = kind_of(sp), r;
    size_t k = 0;
    bool is_wide = sp->conv == 'S' || sp->conv == 'C' || (sp->length[0] == 'l' && !sp->length[1] && (sp->conv == 's' || sp->conv == 'c'));

    if (sp->conv == 'n') {
        int n = (int)s->len;
        if (!a->p) return 0;
        if (!strcmp(sp->length, "hh")) *(signed char *)a->p = (signed char)n;
        else if (!strcmp(sp->length, "h")) *(short *)a->p = (short)n;
        else if (!strcmp(sp->length, "ll") || !strcmp(sp->length, "q") || !strcmp(sp->length, "j")) *(long long *)a->p = n;
        else *(int *)a->p = n;
        return 0;
    }
    if (is_wide) return wide(s, sp, width, prec, a);
    if (sp->conv == 's' && !sp->flags[0] && width < 0 && prec < 0) {
        const char *str = a->p ? (const char *)a->p : "(null)";
        put(s, str, strlen(str));
        return 0;
    }

    /* The conversion alone, the stars made numbers, the length as iOS reads it. */
    fmt[k++] = '%';
    memcpy(fmt + k, sp->flags, strlen(sp->flags));
    k += strlen(sp->flags);
    if (width >= 0) k += (size_t)mg_sys_fmt_i32(fmt + k, (uint32_t)(sizeof(fmt) - k), "%d", (uint32_t)width);
    if (prec >= 0) {
        fmt[k++] = '.';
        k += (size_t)mg_sys_fmt_i32(fmt + k, (uint32_t)(sizeof(fmt) - k), "%d", (uint32_t)prec);
    }
    if (kind == A_I64) {
        fmt[k++] = 'l';
        fmt[k++] = 'l';
    } else if (kind == A_I32 && (sp->conv != 'c')) {
        /* hh and h narrow the value as the caller meant; l, z, t and none are all 32 bits here. */
        if (!strcmp(sp->length, "hh") || !strcmp(sp->length, "h")) {
            memcpy(fmt + k, sp->length, strlen(sp->length));
            k += strlen(sp->length);
        }
    }
    fmt[k++] = sp->conv;
    fmt[k] = 0;

    for (;;) {
        switch (kind) {
        case A_I32: r = mg_sys_fmt_i32(out, sizeof(small), fmt, a->i); break;
        case A_I64: r = mg_sys_fmt_i64(out, sizeof(small), fmt, (uint32_t)a->l, (uint32_t)(a->l >> 32)); break;
        case A_F64: {
            uint64_t bits;
            memcpy(&bits, &a->d, 8);
            r = mg_sys_fmt_f64(out, sizeof(small), fmt, (uint32_t)bits, (uint32_t)(bits >> 32));
            break;
        }
        case A_PTR: r = mg_sys_fmt_ptr(out, sizeof(small), fmt, a->p); break;
        default: return -1;
        }
        if (r < 0) return -1;
        if (r < (int)sizeof(small)) break;
        /* Longer than the buffer on the stack: made again into one that holds it. */
        out = (char *)malloc((size_t)r + 1);
        if (!out) return -1;
        switch (kind) {
        case A_I32: r = mg_sys_fmt_i32(out, (uint32_t)r + 1, fmt, a->i); break;
        case A_I64: r = mg_sys_fmt_i64(out, (uint32_t)r + 1, fmt, (uint32_t)a->l, (uint32_t)(a->l >> 32)); break;
        case A_F64: {
            uint64_t bits;
            memcpy(&bits, &a->d, 8);
            r = mg_sys_fmt_f64(out, (uint32_t)r + 1, fmt, (uint32_t)bits, (uint32_t)(bits >> 32));
            break;
        }
        default: r = mg_sys_fmt_ptr(out, (uint32_t)r + 1, fmt, a->p); break;
        }
        break;
    }
    if (r > 0) put(s, out, (size_t)r);
    if (out != small) free(out);
    return 0;
}

static arg fetch(vlist *v, int kind)
{
    arg a;
    a.l = 0;
    switch (kind) {
    case A_I32: a.i = va_arg(v->ap, uint32_t); break;
    case A_I64: a.l = va_arg(v->ap, uint64_t); break;
    case A_F64: a.d = va_arg(v->ap, double); break;
    case A_PTR: a.p = va_arg(v->ap, const void *); break;
    default: break;
    }
    return a;
}

#define MAX_POS 64

/* Positional arguments (%2$s): every argument's kind is learnt from the whole format first, then all are fetched in order. */
static bool fetch_positional(const char *fmt, vlist *v, arg *args, int *count)
{
    int kinds[MAX_POS + 1], top = 0, i;
    const char *p = fmt;
    memset(kinds, 0, sizeof(kinds));
    while ((p = strchr(p, '%')) != NULL) {
        spec sp;
        const char *end;
        if (p[1] == '%') { p += 2; continue; }
        end = parse(p + 1, &sp);
        if (!end) break;
        if (sp.pos > 0 && sp.pos <= MAX_POS) {
            kinds[sp.pos] = kind_of(&sp);
            if (sp.pos > top) top = sp.pos;
        }
        if (sp.width_pos > 0 && sp.width_pos <= MAX_POS) { kinds[sp.width_pos] = A_I32; if (sp.width_pos > top) top = sp.width_pos; }
        if (sp.prec_pos > 0 && sp.prec_pos <= MAX_POS) { kinds[sp.prec_pos] = A_I32; if (sp.prec_pos > top) top = sp.prec_pos; }
        p = end;
    }
    for (i = 1; i <= top; i++) {
        /* An argument no conversion names cannot be skipped by size; printf leaves that undefined, and it is taken as a word. */
        args[i] = fetch(v, kinds[i] ? kinds[i] : A_I32);
    }
    *count = top;
    return true;
}

static int format(sink *s, const char *fmt, vlist *v)
{
    arg args[MAX_POS + 1];
    int nargs = 0;
    bool positional = false;
    const char *p = fmt;
    {
        const char *q = fmt;
        while ((q = strchr(q, '%')) != NULL) {
            spec sp;
            const char *end;
            if (q[1] == '%') { q += 2; continue; }
            end = parse(q + 1, &sp);
            if (!end) break;
            if (sp.pos) positional = true;
            q = end;
        }
    }
    if (positional) fetch_positional(fmt, v, args, &nargs);

    while (*p) {
        const char *pct = strchr(p, '%'), *end;
        spec sp;
        int width, prec;
        arg a;
        if (!pct) {
            put(s, p, strlen(p));
            break;
        }
        put(s, p, (size_t)(pct - p));
        if (pct[1] == '%') {
            put(s, "%", 1);
            p = pct + 2;
            continue;
        }
        end = parse(pct + 1, &sp);
        if (!end) {
            put(s, pct, strlen(pct));
            break;
        }
        width = sp.width;
        prec = sp.prec;
        if (sp.width_pos) width = (int)(positional ? (sp.width_pos > 0 && sp.width_pos <= nargs ? args[sp.width_pos].i : 0) : va_arg(v->ap, uint32_t));
        if (sp.prec_pos) prec = (int)(positional ? (sp.prec_pos > 0 && sp.prec_pos <= nargs ? args[sp.prec_pos].i : 0) : va_arg(v->ap, uint32_t));
        if (width < 0 && (sp.width_pos)) {
            /* A negative width from an argument is the '-' flag and its size. */
            size_t f = strlen(sp.flags);
            if (f < sizeof(sp.flags) - 1) { sp.flags[f] = '-'; sp.flags[f + 1] = 0; }
            width = -width;
        }
        if (sp.conv == 'm') {
            const char *e = strerror(errno);
            put(s, e, strlen(e));
            p = end;
            continue;
        }
        if (kind_of(&sp) == A_NONE) {
            /* Not a conversion bionic knows: written as it stands. */
            put(s, pct, (size_t)(end - pct));
            p = end;
            continue;
        }
        if (positional) a = sp.pos > 0 && sp.pos <= nargs ? args[sp.pos] : (arg){ .l = 0 };
        else a = fetch(v, kind_of(&sp));
        if (convert(s, &sp, width, prec, &a) < 0) return -1;
        p = end;
    }
    return (int)s->len;
}

int mg_ios_vsnprintf(char *buf, size_t n, const char *fmt, va_list ap)
{
    sink s = { buf, n, 0 };
    vlist v;
    int r;
    va_copy(v.ap, ap);
    r = format(&s, fmt, &v);
    va_end(v.ap);
    if (n) buf[s.len < n ? s.len : n - 1] = 0;
    return r;
}

int mg_ios_snprintf(char *buf, size_t n, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = mg_ios_vsnprintf(buf, n, fmt, ap);
    va_end(ap);
    return r;
}

int mg_ios_vsprintf(char *buf, const char *fmt, va_list ap) { return mg_ios_vsnprintf(buf, 0x7FFFFFFF, fmt, ap); }

int mg_ios_sprintf(char *buf, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = mg_ios_vsnprintf(buf, 0x7FFFFFFF, fmt, ap);
    va_end(ap);
    return r;
}

int mg_ios_vasprintf(char **out, const char *fmt, va_list ap)
{
    va_list again;
    int n;
    va_copy(again, ap);
    n = mg_ios_vsnprintf(NULL, 0, fmt, ap);
    if (n < 0 || !(*out = (char *)malloc((size_t)n + 1))) {
        va_end(again);
        *out = NULL;
        return -1;
    }
    mg_ios_vsnprintf(*out, (size_t)n + 1, fmt, again);
    va_end(again);
    return n;
}

int mg_ios_asprintf(char **out, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = mg_ios_vasprintf(out, fmt, ap);
    va_end(ap);
    return r;
}

int mg_ios_vfprintf(FILE *f, const char *fmt, va_list ap)
{
    char small[512], *text = small;
    va_list again;
    int n;
    va_copy(again, ap);
    n = mg_ios_vsnprintf(small, sizeof(small), fmt, ap);
    if (n >= (int)sizeof(small)) {
        text = (char *)malloc((size_t)n + 1);
        if (text) mg_ios_vsnprintf(text, (size_t)n + 1, fmt, again);
    }
    va_end(again);
    if (n < 0 || !text) return -1;
    if (fwrite(text, 1, (size_t)n, f) != (size_t)n) n = -1;
    if (text != small) free(text);
    return n;
}

int mg_ios_fprintf(FILE *f, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = mg_ios_vfprintf(f, fmt, ap);
    va_end(ap);
    return r;
}

int mg_ios_vprintf(const char *fmt, va_list ap) { return mg_ios_vfprintf(stdout, fmt, ap); }

int mg_ios_printf(const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = mg_ios_vfprintf(stdout, fmt, ap);
    va_end(ap);
    return r;
}

int mg_ios_vdprintf(int fd, const char *fmt, va_list ap)
{
    char *text = NULL;
    int n = mg_ios_vasprintf(&text, fmt, ap);
    if (n > 0 && write(fd, text, (size_t)n) != n) n = -1;
    free(text);
    return n;
}

int mg_ios_dprintf(int fd, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = mg_ios_vdprintf(fd, fmt, ap);
    va_end(ap);
    return r;
}

#endif
