/*
 * Drivers: each plays the part of one kind of app's Java side.
 *
 * An Android game is native code plus a thin Java shell that loads it, hands
 * it a window and input, and answers its questions about the device. No Java
 * runs here, so for each engine there is a driver that does what that shell
 * does, from C, against the JNI world in jni/.
 */
#ifndef MG_DRIVER_H
#define MG_DRIVER_H

#include "../../include/megler.h"
#include "../apk/mg_apk.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mg_driver {
    const char *name;      /* the engine name mg_apk_read_info reports */
    bool (*start)(const megler_run_config *config, const mg_apk_info *info);
    void (*touch)(int phase, int pointer_id, float x, float y);
    void (*key)(int android_keycode, bool down);
    void (*set_paused)(bool paused);
    void (*set_focused)(bool focused);
    void (*stop)(void);
    /* megler_back: Back, and what the app did with it (MEGLER_BACK_*); NULL where only megler_key has it. */
    int (*back)(unsigned quiet_ms, unsigned max_ms);
    /*
     * megler_set_surface: the surface is another size or turned (mg_run_surface has it now). Any thread; returns at once. NULL
     * where the driver looks for it itself (the Java driver's main loop, at its next poll).
     */
    void (*resize)(void);
    void (*scroll)(float x, float y, float vertical, float horizontal, int meta_state);
    void (*hover)(bool leaving, float x, float y, int meta_state);
    void (*mouse)(int what, float x, float y, float amount);
    void (*key_event)(int android_keycode, bool down, int repeat_count, int meta_state, int scan_code);
    /* megler_device_key: a key of one of the shell's devices; NULL where key_event's (or key's) will do. */
    void (*device_key)(int device_id, int android_keycode, bool down, int meta_state);
    /* megler_gamepad_axes: a game controller's axes changed (mg_run_gamepad_axes_now has them); NULL where not passed on. */
    void (*gamepad_axes)(int device_id);
    /* megler_input_device: the shell's devices changed (mg_run_input_devices lists them); NULL where nobody is told. */
    void (*devices_changed)(void);
} mg_driver;

const mg_driver *mg_driver_find(const char *engine);
/* Whether an engine has a driver, for the APK report. */
bool mg_driver_supported(const char *engine);

extern const mg_driver mg_driver_native_activity;
extern const mg_driver mg_driver_unity;
extern const mg_driver mg_driver_java;

#ifdef __cplusplus
}
#endif

#endif
