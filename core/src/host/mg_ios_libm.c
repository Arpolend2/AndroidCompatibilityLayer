/*
 * What iOS's libm gets wrong where the core and Android code need C's answer (host/darwin/mg_ios_prefix.h maps the names).
 *
 * fmod: iOS 6's is wrong where the quotient is huge -- fmod(x, x) for an x near DBL_MAX was not 0 on an iPad 2 with iOS
 * 6.1.3 -- and Java's remainder of doubles is fmod's exact answer. This one works on the numbers' bits, so it is exact
 * for every finite operand, as C asks (the remainder of a division is always representable). From musl libc's
 * src/math/fmod.c (MIT license, Copyright (c) 2005-2020 Rich Felker, et al.).
 */
#if defined(__APPLE__)
#include <stdint.h>

double mg_ios_fmod(double x, double y)
{
    union {
        double f;
        uint64_t i;
    } ux = { x }, uy = { y };
    int ex = (int)(ux.i >> 52 & 0x7ff), ey = (int)(uy.i >> 52 & 0x7ff);
    int sx = (int)(ux.i >> 63);
    uint64_t i, uxi = ux.i;

    /* y zero or NaN, x infinite or NaN: NaN, as the division gives it. */
    if (uy.i << 1 == 0 || (ey == 0x7ff && uy.i << 12) || ex == 0x7ff) return (x * y) / (x * y);
    if (uxi << 1 <= uy.i << 1) {
        if (uxi << 1 == uy.i << 1) return 0 * x;
        return x;
    }

    /* Both made whole numbers with the leading bit at 52 (a subnormal's shifted up). */
    if (!ex) {
        for (i = uxi << 12; i >> 63 == 0; ex--, i <<= 1) {}
        uxi <<= -ex + 1;
    } else {
        uxi &= (uint64_t)-1 >> 12;
        uxi |= (uint64_t)1 << 52;
    }
    if (!ey) {
        for (i = uy.i << 12; i >> 63 == 0; ey--, i <<= 1) {}
        uy.i <<= -ey + 1;
    } else {
        uy.i &= (uint64_t)-1 >> 12;
        uy.i |= (uint64_t)1 << 52;
    }

    /* x mod y, a bit at a time. */
    for (; ex > ey; ex--) {
        i = uxi - uy.i;
        if (i >> 63 == 0) {
            if (i == 0) return 0 * x;
            uxi = i;
        }
        uxi <<= 1;
    }
    i = uxi - uy.i;
    if (i >> 63 == 0) {
        if (i == 0) return 0 * x;
        uxi = i;
    }
    for (; uxi >> 52 == 0; uxi <<= 1, ex--) {}

    /* Scaled back, the sign x's. */
    if (ex > 0) {
        uxi -= (uint64_t)1 << 52;
        uxi |= (uint64_t)ex << 52;
    } else {
        uxi >>= -ex + 1;
    }
    uxi |= (uint64_t)sx << 63;
    ux.i = uxi;
    return ux.f;
}
#endif
