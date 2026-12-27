/* Running one app: what megler.h's running functions are made of (run/mg_run.c picks the driver). */
#ifndef MG_RUN_H
#define MG_RUN_H

#include "../../include/megler.h"
#include "../mg_base.h"

#ifdef __cplusplus
extern "C" {
#endif

bool mg_run_start(const megler_run_config *config);
bool mg_run_start_headless(const megler_run_config *config);
bool mg_run_is_headless(void);
bool mg_run_active(void);
/*
 * The app has ended (mg_run_ended): true from then on, a process running one app. Unlike !mg_run_active(), false before the
 * app starts and where a driver was started without mg_run_start (the tests).
 */
bool mg_run_over(void);
/* The app is not on the screen: what megler_set_paused last said. */
bool mg_run_paused(void);
/* The system timer's finer tick held or let go as the app is seen or heard (mg_run.c). */
void mg_run_timer_check(void);
const char *mg_run_last_error(void);
void mg_run_set_error(const char *fmt, ...) MG_PRINTF(1, 2);
void mg_run_touch(int phase, int pointer_id, float x, float y);
void mg_run_key(int android_keycode, bool down);
void mg_run_key_event(int android_keycode, bool down, int repeat_count, int meta_state, int scan_code);
bool mg_run_scroll_supported(void);
bool mg_run_scroll(float x, float y, float vertical, float horizontal, int meta_state);
bool mg_run_hover_supported(void);
bool mg_run_hover(bool leaving, float x, float y, int meta_state);
bool mg_run_mouse_supported(void);
void mg_run_gamepad(unsigned buttons, float lx, float ly, float rx, float ry, float lt, float rt);
bool mg_run_gamepad_connected(void);
bool mg_run_gamepad_feature(void);
void mg_run_gamepad_request(void);
/* Android's axis IDs for the eight values passed to the drivers. */
extern const int mg_gamepad_axis_ids[8];
void mg_run_key_meta(int android_keycode, bool down, int meta_state);
void mg_run_mouse(int what, float x, float y, float amount);
/* megler_input_device, megler_device_key, megler_gamepad_axes: the shell's keyboards, mice and game controllers (megler.h). */
void mg_run_input_device(int id, int kind, bool present, const char *name, int vendor, int product);
void mg_run_device_key(int device_id, int android_keycode, bool down, int meta_state);
void mg_run_gamepad_axes(int device_id, const float *axes);
/* The devices said, a line each -- "id<TAB>kind<TAB>vendor<TAB>product<TAB>name" -- as a new string (free it). */
char *mg_run_input_devices(void);
/* A game controller's axes as last said (MEGLER_GAMEPAD_AXES of them): false where no game controller has that id. */
bool mg_run_gamepad_axes_now(int device_id, float *axes);
int mg_run_back(unsigned quiet_ms, unsigned max_ms);
void mg_run_set_paused(bool paused);
void mg_run_set_focused(bool focused);
void mg_run_stop(void);
/*
 * mg_run_stop for a reason of Megler's own (a graphics device lost for good: ndk/mg_egl.c): the reason is megler_last_error's,
 * and the drivers end the app with it (on_exit's reason) where a stop says "stopped" (mg_run_stopped_reason). Nothing where no
 * app runs.
 */
void mg_run_stop_because(const char *why);
/* What an app stopped is ended with: mg_run_stop_because's reason, else "stopped". */
const char *mg_run_stopped_reason(void);
u32 mg_run_frames(void);

/*
 * Where an app's files are, set before its code runs: its own folders,
 * <data_dir>/apps/<package>/data, <storage_dir>/apps/<package>/sdcard (which
 * holds its own part of the shared storage), and the shared storage, in
 * storage_dir (megler_config.storage_dir; the same as data_dir unless the shell
 * says otherwise). mg_run_start calls this with megler_data_dir() and
 * megler_storage_dir().
 */
void mg_run_files(const char *data_dir, const char *storage_dir, const char *package, const megler_storage_host *storage);
/*
 * What mg_run_files does first: when megler_ask_clear_data asked for it (<storage_dir>/clear-data/<package>), the app's
 * private folder and its own Android/data folder go, and the ask; true then. Google's own Play services' data cleared
 * (com.google.android.gms, not microG's), the Google accounts are marked to go too: <storage_dir>/services/data/accounts/
 * google-signed-out, which megler.Accounts acts on.
 */
bool mg_run_clear_data_if_asked(const char *data_dir, const char *storage_dir, const char *package);
/*
 * What mg_run_files does next: where Google Play services have no data yet (no <storage_dir>/services/<data or
 * data-microg>/com.google.android.gms: a first start, or Clear Data just done), the mark .megler-keystore-shared is left
 * beside that folder, for good. megler.KeyStoreProvider reads it: the services' keys are then those of the store in their
 * shared folder alone, and without it also the ones their earlier data left in the apps' own stores.
 */
void mg_run_services_key_store(const char *storage_dir);
/* Whether such an ask waits for the app's next start (megler_clear_data_asked). */
bool mg_run_clear_data_asked(const char *storage_dir, const char *package);
/*
 * And then, when megler_ask_clear_cache asked for it (<storage_dir>/clear-cache/<package>): what is in the app's private cache
 * and code_cache folders and in its own Android/data/<package>/cache goes, the folders and everything else staying; then the
 * ask. True when there was one.
 */
bool mg_run_clear_cache_if_asked(const char *data_dir, const char *storage_dir, const char *package);
bool mg_run_clear_cache_asked(const char *storage_dir, const char *package);
/*
 * The host folder that holds an app's own part of the shared storage (its Android/data/<package> and Android/obb/<package>
 * are under it, as under /storage/emulated/0): <data_dir>/apps/<package>/sdcard, malloc'd. Where mg_run_files mounts it,
 * and where megler_bundle_unpack puts a bundle's expansion files before the app has ever run.
 */
char *mg_run_own_storage(const char *data_dir, const char *package);
/*
 * The shared storage alone: <data_dir>/sdcard as /storage/emulated/0, and the
 * shell's links in it (megler.h, megler_storage_host; NULL or all zero: none).
 * The links and their names are copied. Not while an app runs.
 */
void mg_run_storage(const char *data_dir, const megler_storage_host *storage);
/*
 * The shell's own picture of a file in one of its links (megler_storage_host.thumbnail), `host_path` the file's host path
 * (mg_fs_host_path: a foreign one), `size` and `mode` as megler.h has them: asked for, and waited for up to `timeout_ms`.
 * True with the picture's bytes (an image file's, malloc'd) in *data and *size; false with *status saying why not --
 * MEGLER_STORAGE_INVALID for a path in no link or a shell that makes none, MEGLER_STORAGE_BUSY when the shell did not
 * answer in time (its answer, when it comes, is dropped), or the shell's own answer. Any thread.
 */
bool mg_run_storage_thumbnail(const char *host_path, int size, int mode, unsigned timeout_ms, void **data, size_t *len, int *status);

/*
 * The phone's battery, in the words of Android's ACTION_BATTERY_CHANGED. mg_battery_read is the one place the layer's
 * Android side asks (today the Java driver, for the sticky battery intent and BatteryManager); nothing else in the core
 * holds a level or a voltage. Until mg_battery_set says otherwise the answer is a full, healthy battery on mains power:
 * the shell knows the real one (Windows.Devices.Power) and sets it whenever it changes, from any thread (megler.h's
 * megler_set_battery, which fills in what a phone with Windows does not say). An app sees a new state when it next asks,
 * and is told of one: mg_battery_changes counts the times the charge, the status or what it is plugged into became
 * another, and a driver that watches the count sends Android's broadcasts (the Java driver does, on the app's main thread).
 */
typedef struct mg_battery {
    int level, scale;    /* the charge, level out of scale; Android's own scale is 100 */
    int status;          /* BatteryManager.BATTERY_STATUS_*: 1 unknown, 2 charging, 3 discharging, 4 not charging, 5 full */
    int plugged;         /* 0 on its battery, else BATTERY_PLUGGED_*: 1 AC, 2 USB, 4 wireless */
    int health;          /* BATTERY_HEALTH_*: 1 unknown, 2 good, 3 overheat, 4 dead, 5 over voltage, 6 failure, 7 cold */
    int voltage_mv;      /* millivolts */
    int temperature;     /* tenths of a degree Celsius */
    bool present;        /* there is a battery */
    char technology[16]; /* its kind as Android names it: "Li-ion" */
} mg_battery;
void mg_battery_read(mg_battery *out);
/* NULL: back to the answer before any call. */
void mg_battery_set(const mg_battery *now);
u32 mg_battery_changes(void);

/*
 * Where the phone's sound goes, as megler_set_audio_output says it (megler.h): Android's AudioDeviceInfo.TYPE_* of the
 * output, its name, and the id Android's AudioDeviceInfo.getId gives it -- the phone's own loudspeaker 2 (as the framework
 * has numbered it, by its type), an output plugged in or connected a new one each time, from 100 on, as Android's audio
 * policy gives a device that comes a new port. Until it is said, the loudspeaker. mg_audio_output_changes counts the times
 * it became another; the Java driver tells the app of each (megler.AudioOutput).
 */
typedef struct mg_audio_output {
    int type;
    int id;
    char name[96];
} mg_audio_output;
void mg_audio_output_read(mg_audio_output *out);
/* False when it is what it was already. */
bool mg_audio_output_set(int type, const char *name);
u32 mg_audio_output_changes(void);

/*
 * Windows' volume, Android's media volume, as megler_set_media_volume says it (megler.h): whether it is followed at all,
 * where it stands (0 to 1, Windows' slider), muted, and whether an app may set it. Until it is said, not followed.
 * mg_media_volume_changes counts the times it became another; the Java driver tells the app of each
 * (android.media.AudioManager.meglerWindowsVolume).
 */
typedef struct mg_media_volume {
    bool followed;
    float level;
    bool muted;
    bool settable;
} mg_media_volume;
void mg_media_volume_read(mg_media_volume *out);
/* False when it is what it was already. A level below 0: not followed (the rest is then nothing). */
bool mg_media_volume_set(float level, bool muted, bool settable);
u32 mg_media_volume_changes(void);

/* The phone's cellular side, as megler_set_cellular says it (megler.h). Until it is said: no SIM. */
typedef struct mg_cellular {
    bool sim_ready;
    char operator_name[64];
    char mcc_mnc[8];
    int network_type;
    bool roaming;
} mg_cellular;
void mg_cellular_read(mg_cellular *out);
void mg_cellular_set(const mg_cellular *now);

/*
 * The phone's network, as megler_set_network says it (megler.h), and mg_network_read is the one place the layer's Android
 * side asks (the Java driver, for megler.Connectivity). Until mg_network_set says otherwise it reaches the Internet over a
 * Wi-Fi network that is not metered. `net_id` is the core's own, Android's netId of the network: 100 for the first, one
 * more for each network that comes after none or over another transport; while there is none, the last one's, with its
 * transport, metered and roaming, which is what an app is told it lost. mg_network_changes counts the times the network
 * became another (its access, transport, metering, roaming or netId), and the Java driver, which watches the count, tells
 * the app (megler.Connectivity.changed). Any thread.
 */
typedef struct mg_network {
    int access;    /* MEGLER_NETWORK_NONE .. MEGLER_NETWORK_INTERNET */
    int transport; /* MEGLER_NETWORK_WIFI, _CELLULAR, _ETHERNET */
    bool metered, roaming;
    int net_id;
} mg_network;
void mg_network_read(mg_network *out);
/* NULL: back to the network before any call (with a netId of its own if it was another). `net_id` is not read. */
void mg_network_set(const mg_network *now);
u32 mg_network_changes(void);

/* The running app's configuration and window host, for the layers below (EGL presents through the host). */
const megler_run_config *mg_run_config(void);

/*
 * The app's surface now: megler_run_config's size, density and rotation as the run starts, and what megler_set_surface says
 * after that. Every driver reads them here, not in the config, which keeps the start's; any thread. `seq` goes up at each
 * change, so that a driver can tell one it has not acted on yet.
 */
typedef struct mg_surface {
    int width, height, density_dpi, rotation;
    u32 seq;
} mg_surface;
void mg_run_surface(mg_surface *out);
/* As the run starts (mg_run_start; a test that starts a driver without megler_run, before it does): the config's. */
void mg_run_surface_start(int width, int height, int density_dpi, int rotation);
/* megler_set_surface: kept, and the running driver told (mg_driver.resize). */
void mg_run_set_surface(int width, int height, int density_dpi, int rotation);
/* Ask the driver to redraw the current surface under a new sequence. */
bool mg_run_request_surface_frame(void);
/* How a game wants its screen held, from setRequestedOrientation through its JNI (megler_display_host.orientation): told when it changes. */
void mg_run_orientation_requested(int requested);
void mg_run_count_frame(void);
/* The app has ended; tells the shell once. */
void mg_run_ended(int status, const char *reason);
/*
 * The app's own process is ending with activities still to come (megler.Restarts, from the Java exit): the shell is to start
 * the app again for them (megler_restart_asked), `activity` the first, for the log. Before the exit's mg_run_ended.
 */
void mg_run_restart_asked(const char *activity);
bool mg_run_restart_wanted(void);

const char *megler_data_dir(void);
const char *megler_package_dir(void);
/* megler_config.storage_dir, or the data folder when the shell gave none. */
const char *megler_storage_dir(void);

#ifdef __cplusplus
}
#endif

#endif
