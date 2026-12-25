/*
 * The drawing of an app whose user interface is Java (megler_gfx_host, megler.h): Android's Canvas made of
 * CoreGraphics, its text of CoreText with Android's own fonts, its image files of ImageIO. What Direct2D, DirectWrite
 * and WIC are to Megler on Windows 10 Mobile (app/Megler/player/GfxHost.cpp there).
 *
 * Called by the core (built to Android's calling convention) with 32-bit arguments only, floats as their bits in
 * integer registers, which iOS's convention passes the same way.
 */
#import <Foundation/Foundation.h>

#include "megler.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The host; `fonts` is the folder with Android's font files (the Android root's fonts/), nil for the system's own. */
megler_gfx_host MGGfxHost(NSString *fonts);

#ifdef __cplusplus
}
#endif
