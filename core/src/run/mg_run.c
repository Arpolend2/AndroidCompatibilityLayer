/*
 * Running one app.
 *
 * Starting an app is: open its APKs, read what its manifest says it is, pick
 * the driver that plays the part of its Java side (drivers/), and let that
 * load the native libraries and run them on threads of their own. From then
 * on this file only passes things along: input in, the end of the app out.
 */
#include "mg_run.h"

#include <stdio.h>

#include "../apk/mg_apk.h"
#include "../bionic/mg_bionic.h"
#include "../bionic/mg_fd.h"
#include "../drivers/mg_driver.h"
#include "../mg_core.h"
#include "../host/mg_host.h"
#include "../ld/mg_ld.h"
#include "../ndk/mg_sensors.h"
#include "../zip/mg_zip.h"
#include "mg_bluetooth.h"
#include "mg_nfc.h"

static megler_run_config g_config;
static char *g_apk_path;
/* The app's splits as one list, what megler_run_config gave in a folder and as paths (g_config.split_apks points here). */
static char **g_splits;
static int g_nsplits;
static char g_error[400];
static volatile i32 g_active, g_ended, g_frames;
static volatile i32 g_paused;
static const mg_driver *g_driver;
static bool g_started_once;
static bool g_headless;
bool mg_run_is_headless(void) { return g_headless; }

void mg_run_set_error(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_error, sizeof(g_error), fmt, ap);
    va_end(ap);
    mg_err("run: %s", g_error);
}

const char *mg_run_last_error(void) { return g_error; }
const megler_run_config *mg_run_config(void) { return &g_config; }

/* ------------------------------------------------------ the surface (mg_run.h) */

static mg_lock g_surface_lock = MG_LOCK_INIT;
static mg_surface g_surface;
/* The last orientation a game asked for (megler_display_host.orientation), said once for each change; -2: none said yet. */
static volatile i32 g_requested = -2;

void mg_run_surface(mg_surface *out)
{
    mg_lock_acquire(&g_surface_lock);
    *out = g_surface;
    mg_lock_release(&g_surface_lock);
}

void mg_run_surface_start(int width, int height, int density_dpi, int rotation)
{
    mg_lock_acquire(&g_surface_lock);
    g_surface.width = width;
    g_surface.height = height;
    g_surface.density_dpi = density_dpi;
    g_surface.rotation = rotation & 3;
    mg_lock_release(&g_surface_lock);
}

void mg_run_set_surface(int width, int height, int density_dpi, int rotation)
{
    mg_surface was;
    bool changed;
    if (width <= 0 || height <= 0) return;
    rotation &= 3;
    mg_lock_acquire(&g_surface_lock);
    was = g_surface;
    if (density_dpi <= 0) density_dpi = was.density_dpi;
    changed = width != was.width || height != was.height || density_dpi != was.density_dpi || rotation != was.rotation;
    if (changed) {
        g_surface.width = width;
        g_surface.height = height;
        g_surface.density_dpi = density_dpi;
        g_surface.rotation = rotation;
        g_surface.seq++;
    }
    mg_lock_release(&g_surface_lock);
    if (!changed) return;
    mg_info("run: the surface is %dx%d at %d dpi, turned %d degrees (it was %dx%d at %d dpi, %d)", width, height, density_dpi, rotation * 90, was.width,
            was.height, was.density_dpi, was.rotation * 90);
    if (g_active && g_driver && g_driver->resize) g_driver->resize();
}

void mg_run_orientation_requested(int requested)
{
    const megler_display_host *d = &g_config.display;
    if (mg_atomic_xchg(&g_requested, requested) == requested) return;
    mg_info("run: the app asks for the screen held %d (Android's SCREEN_ORIENTATION_*)%s", requested, d->orientation ? "" : "; the shell takes no such request");
    if (d->orientation) d->orientation(d->user, requested);
}
bool mg_run_active(void) { return g_active != 0; }
bool mg_run_over(void) { return g_ended != 0; }
bool mg_run_paused(void) { return g_paused != 0; }
u32 mg_run_frames(void) { return (u32)g_frames; }
void mg_run_count_frame(void) { mg_atomic_add(&g_frames, 1); }

/*
 * "Not running" first, then the shell is told (megler.h says so of megler_running). The other order would have the shell told
 * of an end while megler_running() still answered true: the core's own app test asks exactly that after on_exit, and
 * megler_storage_check would refuse a shell that went to it on being told. Whoever polls megler_running instead has to wait
 * for on_exit before reading what on_exit stores; that is the one moment this order leaves open.
 */
void mg_run_ended(int status, const char *reason)
{
    if (mg_atomic_xchg(&g_ended, 1)) return;
    /* What the app wrote into shared file mappings reaches the files (bionic/mg_libc_mem.c). */
    mg_mem_write_back();
    mg_atomic_xchg(&g_active, 0);
    /* The phone's sensors no longer read for it (ndk/mg_sensors.c). */
    mg_sensors_end();
    /* Its Bluetooth scan stopped and its connections closed (run/mg_bluetooth.c). */
    mg_bluetooth_end();
    mg_nfc_end();
    mg_info("run: the app has ended (status %d%s%s)", status, reason ? ", " : "", reason ? reason : "");
    if (g_config.on_exit) g_config.on_exit(g_config.user, status, reason);
}

/* ------------------------------------------------------ the battery (mg_run.h) */

/* A full, healthy lithium battery on mains power, at a full cell's voltage and at room temperature. */
static const mg_battery k_battery_default = { 100, 100, 5, 1, 2, 4200, 250, true, "Li-ion" };
static mg_battery g_battery;
static bool g_battery_set;
static volatile i32 g_battery_changes;
static mg_lock g_battery_lock = MG_LOCK_INIT;

void mg_battery_read(mg_battery *out)
{
    mg_lock_acquire(&g_battery_lock);
    *out = g_battery_set ? g_battery : k_battery_default;
    mg_lock_release(&g_battery_lock);
}

void mg_battery_set(const mg_battery *now)
{
    mg_battery was;
    const mg_battery *is;
    mg_lock_acquire(&g_battery_lock);
    was = g_battery_set ? g_battery : k_battery_default;
    g_battery_set = now != NULL;
    if (now) {
        g_battery = *now;
        /* A scale of nothing would be divided by; the text is the caller's and may not end. */
        if (g_battery.scale <= 0) g_battery.scale = 100;
        g_battery.technology[sizeof(g_battery.technology) - 1] = 0;
    }
    is = g_battery_set ? &g_battery : &k_battery_default;
    /* What an app is told of when it changes (mg_run.h). Being set to what it is already is no change, however often. */
    if (is->level != was.level || is->scale != was.scale || is->status != was.status || is->plugged != was.plugged) mg_atomic_add(&g_battery_changes, 1);
    mg_lock_release(&g_battery_lock);
}

u32 mg_battery_changes(void) { return (u32)g_battery_changes; }

/* ----------------------------------------------------- the SIM (mg_run.h) */

static mg_cellular g_cellular;
static mg_lock g_cellular_lock = MG_LOCK_INIT;

void mg_cellular_read(mg_cellular *out)
{
    mg_lock_acquire(&g_cellular_lock);
    *out = g_cellular;
    mg_lock_release(&g_cellular_lock);
}

void mg_cellular_set(const mg_cellular *now)
{
    mg_lock_acquire(&g_cellular_lock);
    if (now) g_cellular = *now;
    else memset(&g_cellular, 0, sizeof(g_cellular));
    g_cellular.operator_name[sizeof(g_cellular.operator_name) - 1] = 0;
    g_cellular.mcc_mnc[sizeof(g_cellular.mcc_mnc) - 1] = 0;
    mg_lock_release(&g_cellular_lock);
}

static void on_guest_exit(int status) { mg_run_ended(status, NULL); }
static void on_crash(const char *report) { mg_run_ended(-1, report); }

/* ------------------------------------------------- the app's files
 *
 * The shell's storage host (megler.h) is the owner of the host layer's foreign
 * roots: link n is root n. The flags, kinds and errors of the two are the
 * same numbers, so a call passes through as it is. One thing is decided
 * here: a link the shell did not mark writable is not written to, whoever
 * asks -- the libc, or a part of the layer that goes to the host layer
 * itself.
 */
/* (Each of the two against the number itself: one enumeration compared with another draws a warning from MSVC, cast or not.) */
#define BOTH(a, b, n) ((a) == (n) && (b) == (n))
_Static_assert(BOTH(MEGLER_STORAGE_READ, MG_O_READ, 1) && BOTH(MEGLER_STORAGE_WRITE, MG_O_WRITE, 2) && BOTH(MEGLER_STORAGE_CREATE, MG_O_CREATE, 4) &&
               BOTH(MEGLER_STORAGE_TRUNCATE, MG_O_TRUNC, 8) && BOTH(MEGLER_STORAGE_APPEND, MG_O_APPEND, 16) && BOTH(MEGLER_STORAGE_EXCLUSIVE, MG_O_EXCL, 32),
               "megler.h's storage flags are the host layer's");
_Static_assert(BOTH(MEGLER_STORAGE_FILE, MG_FOREIGN_FILE, 0) && BOTH(MEGLER_STORAGE_FOLDER, MG_FOREIGN_DIR, 1) && BOTH(MEGLER_STORAGE_ANY, MG_FOREIGN_ANY, 2),
               "megler.h's storage kinds are the host layer's");
_Static_assert(BOTH(MEGLER_STORAGE_OK, MG_E_OK, 0) && BOTH(MEGLER_STORAGE_NOT_FOUND, MG_E_NOENT, 1) && BOTH(MEGLER_STORAGE_DENIED, MG_E_ACCESS, 2) &&
               BOTH(MEGLER_STORAGE_EXISTS, MG_E_EXIST, 3) && BOTH(MEGLER_STORAGE_NOT_A_FOLDER, MG_E_NOTDIR, 4) && BOTH(MEGLER_STORAGE_IS_A_FOLDER, MG_E_ISDIR, 5) &&
               BOTH(MEGLER_STORAGE_FULL, MG_E_NOSPC, 6) && BOTH(MEGLER_STORAGE_FAILED, MG_E_IO, 7) && BOTH(MEGLER_STORAGE_INVALID, MG_E_INVAL, 8) &&
               BOTH(MEGLER_STORAGE_NOT_EMPTY, MG_E_NOTEMPTY, 9) && BOTH(MEGLER_STORAGE_BUSY, MG_E_BUSY, 10) && BOTH(MEGLER_STORAGE_OTHER_DEVICE, MG_E_XDEV, 11),
               "megler.h's storage errors are the host layer's");
#undef BOTH

static megler_storage_host g_storage;
static megler_storage_link g_links[MEGLER_STORAGE_MAX_LINKS];
static char *g_link_names[MEGLER_STORAGE_MAX_LINKS];

/* A link the shell gave and this layer took (one with a name that could not be is not there, whatever its number). */
static bool link_there(int link) { return link >= 0 && link < g_storage.link_count && g_links[link].name; }
static bool link_writable(int link) { return link_there(link) && g_links[link].writable; }

/* What a change to a link is refused with before the shell is asked, or 0. */
static int link_refuses(int link, bool has_function)
{
    if (!link_there(link)) return MG_E_NOENT;
    return link_writable(link) && has_function ? 0 : MG_E_ACCESS;
}

static MG_HOSTCB void *storage_open(void *user, int link, const char *path, int flags, int kind, int *err)
{
    bool changes = kind == MG_FOREIGN_FILE && (flags & (MG_O_WRITE | MG_O_CREATE | MG_O_TRUNC | MG_O_APPEND));
    (void)user;
    *err = changes ? link_refuses(link, true) : link_there(link) ? 0 : MG_E_NOENT;
    return *err ? NULL : g_storage.open(g_storage.user, link, path, flags, kind, err);
}

static MG_HOSTCB bool storage_mkdir(void *user, int link, const char *path, int *err)
{
    (void)user;
    *err = link_refuses(link, g_storage.make_folder != NULL);
    return !*err && g_storage.make_folder(g_storage.user, link, path, err);
}

static MG_HOSTCB bool storage_remove(void *user, int link, const char *path, bool dir, int *err)
{
    (void)user;
    *err = link_refuses(link, g_storage.remove != NULL);
    return !*err && g_storage.remove(g_storage.user, link, path, dir, err);
}

static MG_HOSTCB bool storage_rename(void *user, int from_link, const char *from, int to_link, const char *to, int *err)
{
    (void)user;
    *err = link_refuses(from_link, g_storage.rename != NULL);
    if (!*err) *err = link_refuses(to_link, true);
    return !*err && g_storage.rename(g_storage.user, from_link, from, to_link, to, err);
}

/*
 * A thumbnail asked of the shell, which answers on a thread of its own when it has one (megler_storage_host.thumbnail):
 * the caller waits for it here, for so long. Two hold the request -- the caller and the shell's answer to come -- and
 * the last of them to let go frees it, so an answer that comes after the caller stopped waiting finds it still there.
 */
typedef struct thumb_request {
    mg_lock lock;
    mg_cond cond;
    volatile i32 holders;
    bool answered;
    int status;
    void *data;
    size_t size;
} thumb_request;

static void thumb_let_go(thumb_request *r)
{
    if (mg_atomic_add(&r->holders, -1) != 0) return;
    free(r->data);
    free(r);
}

static MEGLER_CB void thumb_answer(void *core, int status, const void *data, size_t size)
{
    thumb_request *r = (thumb_request *)core;
    void *copy = NULL;
    if (status == MEGLER_STORAGE_OK && data && size) {
        copy = malloc(size);
        if (copy) memcpy(copy, data, size);
        else status = MEGLER_STORAGE_FULL;
    } else if (status == MEGLER_STORAGE_OK) {
        status = MEGLER_STORAGE_FAILED;
    }
    mg_lock_acquire(&r->lock);
    if (!r->answered) {
        r->answered = true;
        r->status = status;
        r->data = copy;
        r->size = copy ? size : 0;
        copy = NULL;
        mg_cond_broadcast(&r->cond);
    }
    mg_lock_release(&r->lock);
    free(copy);
    thumb_let_go(r);
}

bool mg_run_storage_thumbnail(const char *host_path, int size, int mode, unsigned timeout_ms, void **data, size_t *len, int *status)
{
    const char *p = host_path ? host_path + sizeof(MG_FOREIGN_PREFIX) - 1 : NULL;
    thumb_request *r;
    int link = 0, digits = 0;
    u64 until;
    bool got;
    *data = NULL;
    *len = 0;
    *status = MEGLER_STORAGE_INVALID;
    if (!host_path || !mg_path_is_foreign(host_path)) return false;
    /* "megler-link:/<link>/<path in it>" (host/mg_host.h) */
    for (; *p >= '0' && *p <= '9' && digits < 6; p++, digits++) link = link * 10 + (*p - '0');
    if (!digits || *p != '/' || !p[1] || !g_storage.thumbnail || !link_there(link)) return false;
    r = (thumb_request *)mg_alloc(sizeof(*r));
    mg_lock_init(&r->lock);
    mg_cond_init(&r->cond);
    r->holders = 2;
    if (!g_storage.thumbnail(g_storage.user, link, p + 1, size, mode, thumb_answer, r)) {
        /* (Nobody is to answer: the shell's hold goes with the caller's.) */
        *status = MEGLER_STORAGE_FAILED;
        mg_atomic_add(&r->holders, -1);
        thumb_let_go(r);
        return false;
    }
    until = mg_time_monotonic_ns() + (u64)timeout_ms * 1000000ull;
    mg_lock_acquire(&r->lock);
    while (!r->answered) {
        u64 now = mg_time_monotonic_ns();
        if (now >= until) break;
        mg_cond_wait_ns(&r->cond, &r->lock, until - now);
    }
    got = r->answered;
    if (got) {
        *status = r->status;
        *data = r->data;
        *len = r->size;
        r->data = NULL;
    } else {
        *status = MEGLER_STORAGE_BUSY;
    }
    mg_lock_release(&r->lock);
    thumb_let_go(r);
    return got && *status == MEGLER_STORAGE_OK && *data;
}

/* Whether a link's name can be a folder of /sdcard: one part of a path, and not the folder the apps' own parts are in. */
static bool link_name_ok(const char *name)
{
    static const char android[] = "android";
    size_t n = name ? strlen(name) : 0, i;
    bool is_android = n == sizeof(android) - 1;
    if (!n || n > 200 || !strcmp(name, ".") || !strcmp(name, "..")) return false;
    for (i = 0; i < n; i++) {
        char c = name[i];
        if (c == '/' || c == '\\' || c == ':' || (unsigned char)c < 32) return false;
        if (is_android && (c | 32) != android[i]) is_android = false;
    }
    return !is_android;
}

void mg_run_storage(const char *data_dir, const megler_storage_host *storage)
{
    static const mg_foreign foreign = { NULL, storage_open, storage_mkdir, storage_remove, storage_rename };
    mg_fs_link links[MEGLER_STORAGE_MAX_LINKS];
    char *shared = mg_sprintf("%s/sdcard", data_dir);
    int i, k, n = 0;
    mg_foreign_set(NULL);
    for (i = 0; i < MEGLER_STORAGE_MAX_LINKS; i++) {
        free(g_link_names[i]);
        g_link_names[i] = NULL;
    }
    memset(&g_storage, 0, sizeof(g_storage));
    memset(g_links, 0, sizeof(g_links));
    if (storage && storage->links && storage->link_count > 0 && storage->open) {
        g_storage = *storage;
        if (g_storage.link_count > MEGLER_STORAGE_MAX_LINKS) {
            mg_warn("storage: %d links were given and %d is as many as there can be: the rest are left out", g_storage.link_count, MEGLER_STORAGE_MAX_LINKS);
            g_storage.link_count = MEGLER_STORAGE_MAX_LINKS;
        }
        g_storage.links = g_links;
        for (i = 0; i < g_storage.link_count; i++) {
            const char *name = storage->links[i].name, *taken = NULL;
            /* (A link that is left out keeps its number: the numbers are the shell's.) */
            if (!link_name_ok(name)) {
                mg_warn("storage: link %d is left out: \"%s\" cannot be the name of a folder in the shared storage", i, name ? name : "");
                continue;
            }
            /* The shared storage does not tell A from a: nor may two links' names differ in that alone. */
            for (k = 0; k < n && !taken; k++) {
                const char *other = links[k].name;
                size_t a = strlen(name), b = 0;
                if (a != strlen(other)) continue;
                while (b < a && (name[b] == other[b] || ((name[b] ^ other[b]) == 32 && (name[b] | 32) >= 'a' && (name[b] | 32) <= 'z'))) b++;
                if (b == a) taken = other;
            }
            if (taken) {
                mg_warn("storage: link %d (\"%s\") is left out: link \"%s\" has that name already", i, name, taken);
                continue;
            }
            g_link_names[i] = mg_strdup(name);
            g_links[i].name = g_link_names[i];
            g_links[i].writable = storage->links[i].writable;
            links[n].name = g_link_names[i];
            links[n].root = i;
            links[n].read_only = !g_links[i].writable;
            n++;
        }
        if (n) mg_foreign_set(&foreign);
    }
    mg_fs_shared_storage(shared, links, n);
    for (i = 0; i < n; i++) mg_info("storage: /sdcard/%s is a folder of the phone's own (link %d%s)", links[i].name, links[i].root, links[i].read_only ? ", to read only" : "");
    free(shared);
}

/* What is in a folder besides one name: counted, the first few named. */
typedef struct left_behind {
    int count;
    char names[160];
} left_behind;

static MG_HOSTCB void left_one(const char *name, bool is_dir, void *user)
{
    left_behind *l = (left_behind *)user;
    size_t at = strlen(l->names);
    (void)is_dir;
    if (!strcmp(name, "Android")) return;
    if (l->count++ < 6 && at + strlen(name) + 3 < sizeof(l->names)) snprintf(l->names + at, sizeof(l->names) - at, "%s%s", at ? ", " : "", name);
}

/*
 * The other apps that have run here, each with a folder in <data dir>/apps: their own parts of the shared storage are where
 * this app finds them, as on Android 9, where an app with the storage permission reaches every app's Android/data and
 * Android/obb (Android 11 stopped that). A file manager puts a file where a game looks for one: Asphalt 9 reads its
 * qaTestingConfigs.txt in its own two folders. The names of folders that cannot be a package's are passed over. They are
 * looked for when the app first asks for a path that may be in one of them, or lists Android/data or Android/obb
 * (mg_fs_other_apps): a phone on which 155 apps had run spent a tenth of a second on them at every app's start, and their
 * mounts left none for the app's APK (0.1.0.696).
 */
typedef struct other_apps {
    const char *data_dir;
    int count;
} other_apps;

static MG_HOSTCB void other_app(const char *name, bool is_dir, void *user)
{
    other_apps *o = (other_apps *)user;
    const char *c;
    char *own;
    if (!is_dir || name[0] == '.' || !name[0]) return;
    for (c = name; *c; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '.' || *c == '_')) return;
    own = mg_run_own_storage(o->data_dir, name);
    mg_fs_other_app(name, own);
    free(own);
    o->count++;
}

char *mg_run_own_storage(const char *data_dir, const char *package) { return mg_sprintf("%s/apps/%s/sdcard", data_dir, package); }

/* mg_fs_other_apps' `find`: `user` is the storage's folder, a copy of the name kept for it. */
static void other_apps_find(void *user)
{
    other_apps others;
    char *apps;
    others.data_dir = (const char *)user;
    others.count = 0;
    apps = mg_sprintf("%s/apps", others.data_dir);
    mg_path_list(apps, other_app, &others, NULL);
    free(apps);
    if (others.count > 1)
        mg_info("storage: the own parts of %d other app(s) are in /sdcard/Android/data and obb, as on Android 9 (looked for now: a path asked for one)",
                others.count - 1);
}

/*
 * The services every app shares -- microG, which Android runs once for all apps -- keep their data in one folder beside the
 * shared storage, <storage_dir>/services/data, which is /data/megler-services to every app: microG's state as an app hosts it
 * (megler.MicroG) and the accounts (megler.Accounts) are there. The service's own package, run as an app (microG's
 * settings), has that folder for its private files, so that what it is set to there is what every app's microG finds: device
 * registration turned on, the check-in's Android ID, the accounts it signed in.
 */
#define SERVICES_GUEST "/data/megler-services"
static bool service_package(const char *package)
{
    return !strcmp(package, "com.google.android.gms") || !strcmp(package, "com.google.android.gsf") ||
           (g_config.gms_package && !strcmp(package, g_config.gms_package));
}

/*
 * microG's services keep theirs apart, <storage_dir>/services/data-microg: an app set to microG instead of Google's own
 * (the shell's Google Services setting) runs microG, whose databases and preferences have the same names as Google's and
 * other contents. Set by mg_run from the services' APK (or microG's own, run as an app).
 */
static bool g_services_microg;

static const char *services_folder(void) { return g_services_microg ? "data-microg" : "data"; }

/* The host folder of an app's private files (/data/data/<package>), malloc'd: its own, or the services' shared one's part. */
static char *internal_dir(const char *data_dir, const char *storage_dir, const char *package)
{
    return service_package(package) ? mg_sprintf("%s/services/%s/%s", storage_dir, services_folder(), package) : mg_sprintf("%s/apps/%s/data", data_dir, package);
}

/* A folder and everything in it. */
struct tree {
    const char *path;
    int files, failed;
};

static void remove_tree(const char *path, struct tree *t);

static MG_HOSTCB void remove_entry(const char *name, bool is_dir, void *user)
{
    struct tree *t = (struct tree *)user;
    char *path = mg_sprintf("%s/%s", t->path, name);
    if (is_dir) remove_tree(path, t);
    else if (mg_path_remove(path, NULL)) t->files++;
    else t->failed++;
    free(path);
}

static void remove_tree(const char *path, struct tree *t)
{
    const char *outer = t->path;
    t->path = path;
    mg_path_list(path, remove_entry, t, NULL);
    t->path = outer;
    if (!mg_path_rmdir(path, NULL)) t->failed++;
}

/*
 * Clearing an app's data, asked for by megler_ask_clear_data (a file named after the package in the shared storage's folder
 * clear-data): done now, before the app's folders are set up and anything of it is open, as Android's "Clear storage" is
 * done with the app stopped. Its private folder goes, and its own Android/data folder in the shared storage; its Android/obb
 * stays, as on Android. Then the ask goes.
 */
/* Whether megler_ask_clear_data (folder clear-data) or megler_ask_clear_cache (clear-cache) asked it of the app's next start. */
static bool asked_at_start(const char *storage_dir, const char *folder, const char *package)
{
    char *ask;
    mg_stat st;
    bool there;
    if (!package || !package[0] || strchr(package, '/')) return false;
    ask = mg_sprintf("%s/%s/%s", storage_dir, folder, package);
    there = mg_path_stat(ask, &st, NULL);
    free(ask);
    return there;
}

bool mg_run_clear_data_asked(const char *storage_dir, const char *package) { return asked_at_start(storage_dir, "clear-data", package); }
bool mg_run_clear_cache_asked(const char *storage_dir, const char *package) { return asked_at_start(storage_dir, "clear-cache", package); }

/*
 * Google's own Play services keep each Google account's sign-in (its long-lived token) in their private files, while the
 * account itself is in the services' shared accounts (megler.Accounts: <storage_dir>/services/data/accounts), which are not
 * the package's data. With the files cleared the account stayed, and every request for a token of it was answered "sign in
 * again" -- on Android a notification that leads to the sign-in, here nothing: the Play Store said "Authentication is
 * required" for good, with nowhere to sign in (a Lumia 950, 0.1.0.699). So the Google accounts go with the data: a file
 * beside the accounts' says so, and megler.Accounts takes them out when it first reads the accounts. microG keeps the
 * sign-in in the account itself (its password): its accounts stay good, and stay.
 */
#define GOOGLE_SIGNED_OUT "google-signed-out"
static void sign_google_accounts_out(const char *storage_dir)
{
    char *accounts = mg_sprintf("%s/services/data/accounts/accounts.json", storage_dir);
    char *mark = mg_sprintf("%s/services/data/accounts/" GOOGLE_SIGNED_OUT, storage_dir);
    mg_stat st;
    if (mg_path_stat(accounts, &st, NULL)) {
        if (mg_file_write_all(mark, "1", 1)) mg_info("run: Google Play services' data was cleared: the Google accounts are signed out with it (%s)", mark);
        else mg_warn("run: Google Play services' data was cleared, and %s could not be written: the Google accounts stay, signed in no more", mark);
    }
    free(accounts);
    free(mark);
}

/*
 * The keys Google Play services make in Android's key store (megler.KeyStoreProvider) are kept with the services' data, in
 * their folder of the services' shared one: one store for the services in every app's process, as their data is one. They
 * were kept in the store of whichever app's process had made them: the services in another app found the encrypted data
 * and not its key ("Keystore cannot load the key with ID: mobstore_encrypt", in users' logs of 681 to 699). Data begun that
 * way still has its keys in the apps' own stores, and megler.KeyStoreProvider looks there too for as long as that data
 * lives. This mark says the data here was begun with the shared store: it is written when the services' folder is not
 * there -- at the first start of anything, and when Clear Data has just removed it (mg_run_clear_data_if_asked, which
 * mg_run_files calls first) -- and, beside that folder and not in it, it stays. With it the shared store is the only one
 * the services have, and a key left in an app's store by data that was cleared since is never taken for the new data's.
 */
#define KEYSTORE_SHARED ".megler-keystore-shared"
void mg_run_services_key_store(const char *storage_dir)
{
    char *services = mg_sprintf("%s/services/%s", storage_dir, services_folder());
    char *gms = mg_sprintf("%s/com.google.android.gms", services), *mark = mg_sprintf("%s/" KEYSTORE_SHARED, services);
    mg_stat st;
    if (!mg_path_stat(gms, &st, NULL) && !mg_path_stat(mark, &st, NULL)) {
        if (mg_path_mkdirs(services) && mg_file_write_all(mark, "1", 1)) mg_info("run: Google Play services' data begins here: their keys are the shared key store's and no app's (%s)", mark);
        else mg_warn("run: %s could not be written: Google Play services' key store goes on looking in the apps' own", mark);
    }
    free(services);
    free(gms);
    free(mark);
}

bool mg_run_clear_data_if_asked(const char *data_dir, const char *storage_dir, const char *package)
{
    char *ask = mg_sprintf("%s/clear-data/%s", storage_dir, package), *internal, *own, *external;
    struct tree t;
    mg_stat st;
    if (!mg_path_stat(ask, &st, NULL)) {
        free(ask);
        return false;
    }
    internal = internal_dir(data_dir, storage_dir, package);
    own = mg_run_own_storage(storage_dir, package);
    external = mg_sprintf("%s/Android/data/%s", own, package);
    memset(&t, 0, sizeof(t));
    if (mg_path_stat(internal, &st, NULL)) remove_tree(internal, &t);
    if (mg_path_stat(external, &st, NULL)) remove_tree(external, &t);
    mg_path_remove(ask, NULL);
    if (t.failed) mg_warn("run: the app's data was cleared, as asked, but for %d file(s) or folder(s) that could not be removed (%d files removed)", t.failed, t.files);
    else mg_info("run: the app's data was cleared, as asked: %d files removed from %s and %s", t.files, internal, external);
    if (!strcmp(package, "com.google.android.gms") && !g_services_microg) sign_google_accounts_out(storage_dir);
    free(ask);
    free(internal);
    free(own);
    free(external);
    return true;
}

/*
 * Clearing an app's cache, asked for by megler_ask_clear_cache (a file named after the package in the shared storage's folder
 * clear-cache), as Android's "Clear cache" does it: what is in the app's private cache and code_cache folders goes, and in
 * its own Android/data/<package>/cache of the shared storage; the folders stay, and so does everything else of the app's.
 * Done now, before anything of the app is open. Then the ask goes.
 */
bool mg_run_clear_cache_if_asked(const char *data_dir, const char *storage_dir, const char *package)
{
    char *ask = mg_sprintf("%s/clear-cache/%s", storage_dir, package), *internal, *own, *dirs[3];
    struct tree t;
    mg_stat st;
    size_t i;
    if (!mg_path_stat(ask, &st, NULL)) {
        free(ask);
        return false;
    }
    internal = internal_dir(data_dir, storage_dir, package);
    own = mg_run_own_storage(storage_dir, package);
    dirs[0] = mg_sprintf("%s/cache", internal);
    dirs[1] = mg_sprintf("%s/code_cache", internal);
    dirs[2] = mg_sprintf("%s/Android/data/%s/cache", own, package);
    memset(&t, 0, sizeof(t));
    for (i = 0; i < MG_COUNT(dirs); i++) {
        if (mg_path_stat(dirs[i], &st, NULL) && st.is_dir) {
            /* What is in it, each entry as remove_tree removes a folder's (the folder itself is not listed again). */
            t.path = dirs[i];
            mg_path_list(dirs[i], remove_entry, &t, NULL);
        }
    }
    mg_path_remove(ask, NULL);
    if (t.failed) mg_warn("run: the app's cache was cleared, as asked, but for %d file(s) or folder(s) that could not be removed (%d files removed)", t.failed, t.files);
    else mg_info("run: the app's cache was cleared, as asked: %d files removed from %s, %s and %s", t.files, dirs[0], dirs[1], dirs[2]);
    free(ask);
    free(internal);
    free(own);
    for (i = 0; i < MG_COUNT(dirs); i++) free(dirs[i]);
    return true;
}

void mg_run_files(const char *data_dir, const char *storage_dir, const char *package, const megler_storage_host *storage)
{
    char *services = mg_sprintf("%s/services/%s", storage_dir, services_folder());
    char *internal;
    static char *others_dir;           /* the storage's folder as other_apps_find is told it */
    char *own = mg_run_own_storage(storage_dir, package), *was;
    left_behind left;
    mg_run_clear_data_if_asked(data_dir, storage_dir, package);
    mg_run_clear_cache_if_asked(data_dir, storage_dir, package);
    mg_run_services_key_store(storage_dir);
    internal = internal_dir(data_dir, storage_dir, package);
    mg_fs_configure(package, internal, own);
    mg_path_mkdirs(services);
    mg_fs_mount(SERVICES_GUEST, services);
    free(services);
    mg_run_storage(storage_dir, storage);
    was = others_dir;
    others_dir = mg_strdup(storage_dir);
    mg_fs_other_apps(other_apps_find, others_dir);
    free(was);
    /*
     * Until the storage was shared every app had a whole one to itself, in the folder its own part is still kept in. What an app put
     * there outside Android/data and Android/obb is still on the disk and no longer in /sdcard. Nothing is moved; it is said.
     */
    memset(&left, 0, sizeof(left));
    if (mg_path_list(own, left_one, &left, NULL) && left.count)
        mg_warn("storage: %d thing(s) this app kept in a storage of its own are not in the shared one, where it now looks: %s%s (still in %s)", left.count, left.names,
                left.count > 6 ? ", ..." : "", own);
    free(internal);
    free(own);
}

/* The splits megler_run_config names, in its folder (sorted by name) and then in its list, each once, into g_splits. */
static void gather_splits(const megler_run_config *config)
{
    char **listed = NULL;
    int n = mg_apk_list_splits(config->splits_dir, &listed), i, k;
    g_splits = (char **)mg_alloc(sizeof(char *) * (size_t)(n + (config->split_count > 0 ? config->split_count : 0) + 1));
    g_nsplits = 0;
    for (i = 0; i < n; i++) g_splits[g_nsplits++] = listed[i];
    free(listed);
    for (i = 0; i < config->split_count; i++) {
        if (!config->split_apks || !config->split_apks[i]) continue;
        for (k = 0; k < g_nsplits && strcmp(g_splits[k], config->split_apks[i]); k++) { }
        if (k == g_nsplits) g_splits[g_nsplits++] = mg_strdup(config->split_apks[i]);
    }
}

static bool start_run(const megler_run_config *config, bool headless)
{
    static mg_apk_info info;
    int i;
    g_error[0] = 0;
    if (g_started_once) {
        mg_run_set_error("an app has already run in this process; close Megler and open it again to start another");
        return false;
    }
    if (!mg_core_can_run()) {
        mg_run_set_error("Android code cannot run: executable memory was refused (is the codeGeneration capability granted?)");
        return false;
    }
    if (!config || !config->apk_path) {
        mg_run_set_error("no APK given");
        return false;
    }
    mg_apk_free_list(g_splits, g_nsplits);
    gather_splits(config);
    if (!mg_apk_read_app(config->apk_path, (const char *const *)g_splits, g_nsplits, config->splits_dir, &info)) {
        mg_run_set_error("%s", info.error[0] ? info.error : "the APK cannot be read");
        return false;
    }
    if (headless) {
        mg_zip zip;
        char error[200];
        bool has_dex;
        if (!mg_zip_open(&zip, config->apk_path, error, sizeof(error))) {
            mg_run_set_error("cannot open the APK: %s", error);
            mg_apk_info_free(&info);
            return false;
        }
        has_dex = mg_zip_find(&zip, "classes.dex") != NULL;
        mg_zip_close(&zip);
        if (!info.has_code || !has_dex || info.split[0] ||
            (info.nabis && !info.abi[0]) ||
            (!info.nabis && strstr(info.required_split_types, "__abi"))) {
            mg_run_set_error("headless mode requires a complete Java APK with a compatible ABI");
            mg_apk_info_free(&info);
            return false;
        }
    } else if (!info.runnable) {
        mg_run_set_error("%s", info.reason);
        mg_apk_info_free(&info);
        return false;
    }
    g_driver = mg_driver_find(headless ? "java" : info.engine);
    if (!g_driver) {
        mg_run_set_error("no driver yet for this kind of app (%s)", info.engine);
        mg_apk_info_free(&info);
        return false;
    }
    {
        bool nfc_allowed = false;
        for (i = 0; i < info.npermissions; i++)
            if (!strcmp(info.permissions[i], "android.permission.NFC") &&
                (!info.permission_max_sdk[i] || info.permission_max_sdk[i] >= 34))
                nfc_allowed = true;
        mg_nfc_set_allowed(nfc_allowed);
    }
    g_started_once = true;
    g_headless = headless;
    g_config = *config;
    g_apk_path = mg_strdup(config->apk_path);
    g_config.apk_path = g_apk_path;
    g_config.gms_apk_path = config->gms_apk_path ? mg_strdup(config->gms_apk_path) : NULL;
    g_config.gms_splits_dir = config->gms_apk_path && config->gms_splits_dir && config->gms_splits_dir[0] ? mg_strdup(config->gms_splits_dir) : NULL;
    g_config.gms_package = config->gms_package && config->gms_package[0] ? mg_strdup(config->gms_package) : NULL;
    g_services_microg = (config->gms_apk_path && mg_apk_is_microg(config->gms_apk_path)) ||
                        ((!strcmp(info.package, "com.google.android.gms") || (g_config.gms_package && !strcmp(info.package, g_config.gms_package))) &&
                         mg_apk_is_microg(config->apk_path));
    if (g_config.gms_package) mg_info("run: Google Play services go by %s in this app", g_config.gms_package);
    if (g_services_microg) mg_info("run: Google Play services are microG's: their data is the shared folder's services/data-microg");
    g_config.vending_apk_path = g_services_microg && config->vending_apk_path && config->vending_apk_path[0] &&
        strcmp(info.package, "com.android.vending") ? mg_strdup(config->vending_apk_path) : NULL;
    g_config.gsf_apk_path = config->gsf_apk_path ? mg_strdup(config->gsf_apk_path) : NULL;
    /* The host's fonts are the caller's until this returns (megler.h), and read by the driver on the app's thread: kept. */
    g_config.host_fonts = NULL;
    g_config.host_font_count = 0;
    if (config->host_fonts && config->host_font_count > 0) {
        int count = config->host_font_count > 64 ? 64 : config->host_font_count, kept = 0;
        megler_host_font *fonts = (megler_host_font *)mg_alloc((size_t)count * sizeof(*fonts));
        for (i = 0; i < count; i++) {
            if (!config->host_fonts[i].path || !config->host_fonts[i].langs) continue;
            fonts[kept].path = mg_strdup(config->host_fonts[i].path);
            fonts[kept].index = config->host_fonts[i].index;
            fonts[kept].langs = mg_strdup(config->host_fonts[i].langs);
            kept++;
        }
        g_config.host_fonts = fonts;
        g_config.host_font_count = kept;
    }
    /*
     * The drivers see the splits as one list, of those the reading took (a split of another app is no split of this one),
     * in the order of info.splits, which names them.
     */
    g_config.split_apks = (const char *const *)g_splits;
    g_config.split_count = 0;
    for (i = 0; i < g_nsplits; i++) {
        if (g_config.split_count == MG_APK_MAX_SPLITS) {
            mg_warn("run: split limit of %d reached; %s is left out", MG_APK_MAX_SPLITS, g_splits[i]);
            free(g_splits[i]);
            continue;
        }
        mg_apk_info *part = (mg_apk_info *)mg_alloc(sizeof(*part));
        if (mg_apk_read_info(g_splits[i], part) && !strcmp(part->package, info.package) && part->split[0])
            g_splits[g_config.split_count++] = g_splits[i];
        else free(g_splits[i]);
        free(part);
    }
    g_nsplits = g_config.split_count;

    if (!mg_ld_add_apk(config->apk_path)) {
        mg_run_set_error("the APK cannot be opened");
        mg_apk_info_free(&info);
        return false;
    }
    for (i = 0; i < g_config.split_count; i++) mg_ld_add_apk(g_config.split_apks[i]);
    if (g_config.split_count) {
        char names[600];
        size_t at = 0;
        names[0] = 0;
        for (i = 0; i < info.nsplits && at + 4 < sizeof(names); i++) at += (size_t)snprintf(names + at, sizeof(names) - at, "%s%s", i ? ", " : "", info.splits[i]);
        mg_info("run: the app is in %d APKs, its base and the split%s %s", g_config.split_count + 1, g_config.split_count == 1 ? "" : "s", names);
    }

    /* The phone's sensors, for its SensorManager and its native code's ASensorManager (ndk/mg_sensors.c). */
    mg_sensors_set_host(&g_config.sensors);
    /* The phone's Bluetooth LE radio, for its android.bluetooth (run/mg_bluetooth.c). */
    mg_bluetooth_set_host(&g_config.bluetooth);
    /* Each app gets its own Android data directories under ours, and all of them one shared storage. */
    mg_run_files(megler_data_dir(), megler_storage_dir(), info.package, &g_config.storage);

    /*
     * A NativeActivity of the app's own Java class whose library the reading could not look into (mg_apk.c, native_entry:
     * not known): the library is loaded -- not started: its constructors run when Java loads it -- and asked for the entry.
     * Without one, the activity loads the library through JNI itself, as Qt's QtActivity does, and the app is a Java one: the
     * Java driver starts it, where the NativeActivity driver would end at once ("has no ANativeActivity_onCreate", 2GIS).
     */
    if (!headless && !strcmp(info.engine, "native-activity") && info.native_entry == -1) {
        const char *entry = info.func_name[0] ? info.func_name : "ANativeActivity_onCreate";
        const mg_driver *java = mg_driver_find("java");
        char name[160];
        mg_lib *lib;
        snprintf(name, sizeof(name), "lib%s.so", info.native_library);
        lib = mg_ld_load(name);
        if (lib && !mg_ld_sym(lib, entry) && java) {
            mg_info("run: %s has no %s: its activity (%s) loads it through JNI itself, and the app is started as a Java one", name, entry, info.activity);
            g_driver = java;
            strcpy(info.engine, "java");
        }
    }

    mg_guest_exit_hook = on_guest_exit;
    mg_core_set_crash_hook(on_crash);
    /* The surface the drivers read from now on: the config's until megler_set_surface says otherwise. */
    mg_run_surface_start(config->width, config->height, config->density_dpi, config->rotation);
    mg_atomic_xchg(&g_active, 1);
    mg_info("run: %s (%s) with the %s driver, %dx%d at %d dpi, turned %d degrees", info.package, info.label[0] ? info.label : "no label", g_driver->name,
            config->width, config->height, config->density_dpi, (config->rotation & 3) * 90);
    mg_bionic_hang_watch_start();
    if (mg_flag("trace-cpu")) mg_bionic_cpu_trace_start();
    if (mg_flag("trace-native-stacks")) mg_bionic_native_stacks_start();
    if (mg_flag("trace-profile")) mg_bionic_profile_start();
    if (!g_driver->start(&g_config, &info)) {
        mg_atomic_xchg(&g_active, 0);
        mg_nfc_end();
        if (!g_error[0]) mg_run_set_error("the app did not start");
        mg_apk_info_free(&info);
        return false;
    }
    mg_apk_info_free(&info);
    return true;
}

bool mg_run_start(const megler_run_config *config) { return start_run(config, false); }
bool mg_run_start_headless(const megler_run_config *config) { return start_run(config, true); }

void mg_run_touch(int phase, int pointer_id, float x, float y)
{
    if (g_active && g_driver && g_driver->touch) g_driver->touch(phase, pointer_id, x, y);
}

void mg_run_key(int android_keycode, bool down)
{
    if (g_active && g_driver && g_driver->key) g_driver->key(android_keycode, down);
}

void mg_run_key_event(int android_keycode, bool down, int repeat_count, int meta_state, int scan_code)
{
    if (!g_active || !g_driver) return;
    if (g_driver->key_event)
        g_driver->key_event(android_keycode, down, repeat_count, meta_state, scan_code);
    else if (g_driver->key)
        g_driver->key(android_keycode, down);
}

bool mg_run_scroll_supported(void)
{
    return g_active && g_driver && g_driver->scroll;
}

bool mg_run_scroll(float x, float y, float vertical, float horizontal, int meta_state)
{
    if (!mg_run_scroll_supported()) return false;
    g_driver->scroll(x, y, vertical, horizontal, meta_state);
    return true;
}

bool mg_run_hover_supported(void)
{
    return g_active && g_driver && g_driver->hover;
}

bool mg_run_hover(bool leaving, float x, float y, int meta_state)
{
    if (!mg_run_hover_supported()) return false;
    g_driver->hover(leaving, x, y, meta_state);
    return true;
}

bool mg_run_mouse_supported(void)
{
    return g_active && g_driver && g_driver->mouse;
}

void mg_run_mouse(int what, float x, float y, float amount)
{
    if (mg_run_mouse_supported()) g_driver->mouse(what, x, y, amount);
}

/*
 * The shell's input devices (megler_input_device): kept here, across runs, so that an app that starts later finds those said
 * before it; a change is the driver's news (devices_changed). A game controller's axes as last said are kept with it.
 */
#define MAX_INPUT_DEVICES 16
typedef struct run_device {
    int id, kind, vendor, product;
    char name[128];
    float axes[MEGLER_GAMEPAD_AXES];
} run_device;
static mg_lock g_device_lock = MG_LOCK_INIT;
static run_device g_devices[MAX_INPUT_DEVICES];
static int g_ndevices;

static const char *device_kind(int kind)
{
    return kind == MEGLER_DEVICE_KEYBOARD ? "keyboard" : kind == MEGLER_DEVICE_MOUSE ? "mouse" : kind == MEGLER_DEVICE_GAMEPAD ? "game controller" : "device";
}

void mg_run_input_device(int id, int kind, bool present, const char *name, int vendor, int product)
{
    int i, at = -1;
    bool changed = false;
    char clean[128];
    if (id < 2 || kind < MEGLER_DEVICE_KEYBOARD || kind > MEGLER_DEVICE_GAMEPAD) return;
    /* (A name is one field of a line: no tabs or line ends in it.) */
    mg_strlcpy(clean, name && name[0] ? name : device_kind(kind), sizeof(clean));
    for (i = 0; clean[i]; i++)
        if (clean[i] == '\t' || clean[i] == '\n' || clean[i] == '\r') clean[i] = ' ';
    mg_lock_acquire(&g_device_lock);
    for (i = 0; i < g_ndevices; i++)
        if (g_devices[i].id == id) at = i;
    if (!present) {
        if (at >= 0) {
            memmove(g_devices + at, g_devices + at + 1, sizeof(g_devices[0]) * (size_t)(g_ndevices - at - 1));
            g_ndevices--;
            changed = true;
        }
    } else if (at < 0) {
        if (g_ndevices < MAX_INPUT_DEVICES) {
            run_device *d = &g_devices[g_ndevices++];
            memset(d, 0, sizeof(*d));
            d->id = id;
            d->kind = kind;
            d->vendor = vendor;
            d->product = product;
            mg_strlcpy(d->name, clean, sizeof(d->name));
            changed = true;
        }
    } else {
        run_device *d = &g_devices[at];
        if (d->kind != kind || d->vendor != vendor || d->product != product || strcmp(d->name, clean)) {
            d->kind = kind;
            d->vendor = vendor;
            d->product = product;
            mg_strlcpy(d->name, clean, sizeof(d->name));
            changed = true;
        }
    }
    mg_lock_release(&g_device_lock);
    if (!changed) return;
    mg_info("input: %s %d (%s, %04x:%04x) %s", device_kind(kind), id, clean, (unsigned)vendor & 0xffff, (unsigned)product & 0xffff,
            present ? "is there" : "went");
    if (kind == MEGLER_DEVICE_GAMEPAD && present) mg_note_once("ACL input: listed a game controller as an Android input device");
    if (g_active && g_driver && g_driver->devices_changed) g_driver->devices_changed();
}

char *mg_run_input_devices(void)
{
    char *out, *p;
    int i;
    size_t size = 1;
    mg_lock_acquire(&g_device_lock);
    for (i = 0; i < g_ndevices; i++) size += 64 + strlen(g_devices[i].name);
    out = p = (char *)mg_alloc(size);
    *p = 0;
    for (i = 0; i < g_ndevices; i++)
        p += snprintf(p, size - (size_t)(p - out), "%d\t%d\t%d\t%d\t%s\n", g_devices[i].id, g_devices[i].kind, g_devices[i].vendor,
                      g_devices[i].product, g_devices[i].name);
    mg_lock_release(&g_device_lock);
    return out;
}

void mg_run_device_key(int device_id, int android_keycode, bool down, int meta_state)
{
    if (!g_active || !g_driver) return;
    if (g_driver->device_key) g_driver->device_key(device_id, android_keycode, down, meta_state);
    else mg_run_key_event(android_keycode, down, 0, meta_state, 0);
}

void mg_run_gamepad_axes(int device_id, const float *axes)
{
    int i;
    bool known = false;
    if (!axes) return;
    mg_lock_acquire(&g_device_lock);
    for (i = 0; i < g_ndevices; i++)
        if (g_devices[i].id == device_id && g_devices[i].kind == MEGLER_DEVICE_GAMEPAD) {
            memcpy(g_devices[i].axes, axes, sizeof(g_devices[i].axes));
            known = true;
        }
    mg_lock_release(&g_device_lock);
    if (known && g_active && g_driver && g_driver->gamepad_axes) g_driver->gamepad_axes(device_id);
}

bool mg_run_gamepad_axes_now(int device_id, float *axes)
{
    int i;
    bool known = false;
    mg_lock_acquire(&g_device_lock);
    for (i = 0; i < g_ndevices; i++)
        if (g_devices[i].id == device_id && g_devices[i].kind == MEGLER_DEVICE_GAMEPAD) {
            memcpy(axes, g_devices[i].axes, sizeof(g_devices[i].axes));
            known = true;
        }
    mg_lock_release(&g_device_lock);
    return known;
}

int mg_run_back(unsigned quiet_ms, unsigned max_ms)
{
    if (g_active && g_driver && g_driver->back) return g_driver->back(quiet_ms, max_ms);
    mg_run_key(4, true);
    mg_run_key(4, false);
    return MEGLER_BACK_TAKEN;
}

void mg_run_set_paused(bool paused)
{
    /* Android hands an app in the background no sensor events: the phone's are stopped meanwhile. */
    mg_sensors_set_paused(paused);
    mg_atomic_xchg(&g_paused, paused ? 1 : 0);
    if (g_active && g_driver && g_driver->set_paused) g_driver->set_paused(paused);
}

void mg_run_set_focused(bool focused)
{
    if (g_active && g_driver && g_driver->set_focused) g_driver->set_focused(focused);
}

void mg_run_stop(void)
{
    if (!g_active) return;
    if (g_driver && g_driver->stop) g_driver->stop();
    else mg_run_ended(0, mg_run_stopped_reason());
}

/* mg_run_stop_because's reason: written once (g_stop_reason_set 1 while it is, 2 after). */
static char g_stop_reason[400];
static volatile i32 g_stop_reason_set;

void mg_run_stop_because(const char *why)
{
    if (!g_active) return;
    if (mg_atomic_cas(&g_stop_reason_set, 0, 1) == 0) {
        mg_strlcpy(g_stop_reason, why && why[0] ? why : "stopped", sizeof(g_stop_reason));
        mg_atomic_xchg(&g_stop_reason_set, 2);
        mg_run_set_error("%s", g_stop_reason);
    }
    mg_run_stop();
}

const char *mg_run_stopped_reason(void) { return g_stop_reason_set == 2 ? g_stop_reason : "stopped"; }
