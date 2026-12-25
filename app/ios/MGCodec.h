/*
 * The decoders behind a Java app's MediaCodec (megler_codec_host, megler.h): AAC and MP3 by AudioToolbox's
 * AudioConverter, H.264 by VideoToolbox, opened at run time (public from iOS 8, a private framework of the same name on
 * iOS 6 and 7). What Media Foundation's decoder transforms are to Megler on Windows 10 Mobile
 * (app/Megler/player/CodecHost.cpp there).
 *
 * Called by the core (built to Android's calling convention) on the app's threads with 32-bit arguments and pointers,
 * and push's 64-bit time, which both conventions put in the same stack slot. It calls nothing of the core's.
 */
#import <Foundation/Foundation.h>

#include "megler.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The host the core is given (megler_run_config.codec). */
megler_codec_host MGCodecHost(void);

#ifdef __cplusplus
}
#endif
