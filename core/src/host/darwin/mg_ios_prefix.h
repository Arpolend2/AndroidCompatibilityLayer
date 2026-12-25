/*
 * Included first into every file of the core on iOS (tools/ios-env.sh, -include).
 *
 * The core is compiled to Android's calling convention (AAPCS), iOS's own
 * libraries to Apple's. The two agree on everything but 64-bit values: AAPCS
 * puts them in an even pair of registers or at an 8-aligned place on the
 * stack, Apple's convention in the next free ones. A variadic function cannot
 * be told which it was called with, so a 64-bit or floating-point argument the
 * core gives to iOS's printf would be read from the wrong place. The printf
 * family is therefore the core's own here (host/darwin/mg_ios_format.c, built
 * to AAPCS like its callers), and these names reach it. A guest's printf goes
 * the same way, which is what it needs too: its va_list is laid out by AAPCS.
 */
#ifndef MG_IOS_PREFIX_H
#define MG_IOS_PREFIX_H

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

int mg_ios_vsnprintf(char *buf, size_t n, const char *fmt, va_list ap);
int mg_ios_snprintf(char *buf, size_t n, const char *fmt, ...);
int mg_ios_vsprintf(char *buf, const char *fmt, va_list ap);
int mg_ios_sprintf(char *buf, const char *fmt, ...);
int mg_ios_vfprintf(FILE *f, const char *fmt, va_list ap);
int mg_ios_fprintf(FILE *f, const char *fmt, ...);
int mg_ios_vprintf(const char *fmt, va_list ap);
int mg_ios_printf(const char *fmt, ...);
int mg_ios_vasprintf(char **out, const char *fmt, va_list ap);
int mg_ios_asprintf(char **out, const char *fmt, ...);
int mg_ios_vdprintf(int fd, const char *fmt, va_list ap);
int mg_ios_dprintf(int fd, const char *fmt, ...);
/*
 * iOS 6's fmod is wrong where the quotient is huge: fmod(x, x) for an x near DBL_MAX was not 0 on an iPad 2 (iOS 6.1.3),
 * and Java's remainder of doubles (the interpreter's and the JIT's drem, dvm/) must be. The core's own, exact one
 * (host/mg_ios_libm.c), for the core and, through bionic's table, for guest code.
 */
double mg_ios_fmod(double x, double y);

#ifdef __cplusplus
}
#endif

#undef vsnprintf
#define vsnprintf mg_ios_vsnprintf
#undef snprintf
#define snprintf mg_ios_snprintf
#undef vsprintf
#define vsprintf mg_ios_vsprintf
#undef sprintf
#define sprintf mg_ios_sprintf
#undef vfprintf
#define vfprintf mg_ios_vfprintf
#undef fprintf
#define fprintf mg_ios_fprintf
#undef vprintf
#define vprintf mg_ios_vprintf
#undef printf
#define printf mg_ios_printf
#undef vasprintf
#define vasprintf mg_ios_vasprintf
#undef asprintf
#define asprintf mg_ios_asprintf
#undef vdprintf
#define vdprintf mg_ios_vdprintf
#undef dprintf
#define dprintf mg_ios_dprintf
#undef fmod
#define fmod mg_ios_fmod

#endif
