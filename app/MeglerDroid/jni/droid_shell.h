/*
 * Megler on Android: the native half of the Android shell (docs/ANDROID.md).
 *
 * Megler's core (core/, the same C as the Windows phone's, built for an Android device by tools/build-android.sh) runs an
 * Android app of a later Android than the device's: its own linker, bionic, Java runtime and Android 14's framework stand
 * in for the device's around the app, and the device's own Android stands where Windows stands for the Windows shell --
 * its Skia draws the app's views (droid_gfx.c), its SurfaceView shows them (droid_window.c), OpenSL ES plays the sound
 * (droid_audio.c), its keyboard, browser and screen take what the app asks of the phone (droid_jni.c, Native.java).
 *
 * One app runs in one process: PlayerActivity's slot process (:app0 .. :app3), which ends when the app does.
 */
#ifndef DROID_SHELL_H
#define DROID_SHELL_H

#include <android/log.h>
#include <android/native_window.h>
#include <jni.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>

#include "megler.h"

#define DROID_TAG "Megler"
#define droid_log(level, ...) __android_log_print(level, DROID_TAG, __VA_ARGS__)
#define droid_info(...) droid_log(ANDROID_LOG_INFO, __VA_ARGS__)
#define droid_warn(...) droid_log(ANDROID_LOG_WARN, __VA_ARGS__)
#define droid_err(...) droid_log(ANDROID_LOG_ERROR, __VA_ARGS__)

/* The host's Java VM, and this thread's JNIEnv: a thread of the core's is attached the first time it asks, and let go as
   it ends. NULL only when the VM will not have the thread. */
extern JavaVM *g_droid_vm;
JNIEnv *droid_env(void);
/* A pending Java exception said in the log and cleared: true when there was one. */
bool droid_check(JNIEnv *env, const char *what);
/* The device's API level (Build.VERSION.SDK_INT of the host). */
extern int g_droid_api;

/* ------------------------------------------------------------ the window */

/* The SurfaceView's surface, from its callbacks on the UI thread. */
void droid_window_set(JNIEnv *env, jobject surface);
void droid_window_clear(void);
/* The size the app draws at (megler_run_config's, megler_set_surface's): the window's buffers are given it, and the
   system scales them to the view (a profile's resolution scale). */
void droid_window_size(int width, int height);
megler_window_host droid_window_host(void);
/* A picture of the window that a host Bitmap holds (droid_gfx.c's present): copied to the screen without a swizzle. Rows
   of RGBA, as Android's ARGB_8888 is in memory. */
bool droid_window_show_rgba(const void *pixels, int width, int height, int stride, int x, int y, int part_width, int part_height);
/* The same canvas is to be shown again when the surface comes back (NULL: it is gone). */
void droid_window_remember(void *canvas);

/* ---------------------------------------------------------------- drawing */

bool droid_gfx_init(JNIEnv *env);
megler_gfx_host droid_gfx_host(void);
/* A canvas's picture again on the screen (the surface was made again). */
void droid_gfx_show_again(void *canvas);

/* ----------------------------------------------------------------- sound */

megler_audio_host droid_audio_host(void);
/* The device's own MediaCodec for an app's AAC and MP3 (droid_codec.c): looked up once, on the thread that loads the library. */
bool droid_codec_init(JNIEnv *env);
megler_codec_host droid_codec_host(void);
void droid_audio_pause(bool paused);

/* Pixels: Megler's are B, G, R, A in memory; Android's ARGB_8888 R, G, B, A. Both premultiplied. */
void droid_swizzle_rows(void *to, int to_stride, const void *from, int from_stride, int width, int height);

#endif
