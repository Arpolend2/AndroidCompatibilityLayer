/*
 * The driver for an app that is Java: an Activity, views, no engine.
 *
 * Unlike the other drivers this one plays no Java part in C. It starts the
 * Dalvik runtime (dvm/) on Android's libcore, puts the Java framework and the
 * app's own DEX files after it, and calls megler.AppRunner.run on a thread that
 * stands for Android's main thread. The framework is core/framework's
 * (tools/build-framework.sh): android.* in Java, which does in the app's own
 * process what Android does in system_server -- the Application, the
 * activity stack, the main Looper, views measured, laid out and drawn into a
 * bitmap. What it cannot do in Java it asks of megler.* classes' native
 * methods. This file is megler.Native: the log, the APK's files, the screen's
 * size, input, the end of the app. megler.Gfx, the drawing, is mg_java_gfx.c;
 * OpenGL ES and EGL, and a GLSurfaceView's thread, mg_java_gl.c.
 *
 * Everything the runtime needs to start is in one folder laid out like
 * Android's /system, the "Android root" (tools/dvm-android-root.sh):
 * megler_run_config.android_root, or the folder `android` in the package.
 *
 * Input is not delivered: it is asked for. The framework's main loop calls
 * pollInput between messages (every 8 ms at most), so megler_touch and the
 * rest only queue here, and everything that happens to the app happens on its
 * main thread. Stopping is the same: a flag the next poll sees, which
 * finishes every activity; the framework then calls exit, and the main loop
 * is told to end.
 */
#include <stdio.h>

#include "../bionic/mg_bionic.h"
#include "../bionic/mg_fd.h"
#include "../dvm/mg_dvm_internal.h"
#include "../dvm/mg_dvm_frame_trace.h"
#include "../host/mg_host.h"
#include "../mg_core.h"
#include "../ld/mg_ld.h"
#include "../ndk/mg_audio.h"
#include "../ndk/mg_egl.h"
#include "../ndk/mg_mic.h"
#include "../ndk/mg_ndk.h"
#include "../run/mg_run.h"
#include "../zip/mg_zip.h"
#include "mg_driver.h"
#include "../apk/mg_arsc.h"
#include "mg_java.h"
#include "mg_java_shortcuts.h"
#include "mg_store_restart.h"
#include "mg_java_gfx.h"
#include "mg_java_gl.h"

#define MAX_EVENTS 256
/*
 * APKs after the app's splits are those the framework adds (addApk): Google Play services' and its framework's for an app that hosts them, the
 * resource archives each keeps for the language (locale-filtered-resources), and the WebView's. Play Store with Google Play
 * services hosted took the four of 16 there were before the WebView's, and its sign-in page had no WebView. And Google Play
 * services' splits (mount_gms_splits) and the modules it loads (Cronet, the ads, the maps, Vision's): Play Store took 17 of
 * the 20 there were on a Lumia 650 (0.1.0.684) before Google Play services' splits were added too.
 */
#define FIRST_SPLIT_APK 2
#define MAX_SPLITS MG_APK_MAX_SPLITS
#define FIRST_LIBRARY_APK (FIRST_SPLIT_APK + MAX_SPLITS)
#define MAX_APKS (FIRST_LIBRARY_APK + 36)
/* Google Play services' splits an app that hosts them reads (mount_gms_splits): a bundle from Play Store has a few. */
#define MAX_GMS_SPLITS 12

/* The phases of an event as megler.AppRunner.deliver reads them. */
enum { EV_DOWN = 0, EV_MOVE = 1, EV_UP = 2, EV_CANCEL = 3, EV_KEY = 4, EV_BACK = 5, EV_HOST_PAUSE = 6, EV_TEXT = 7, EV_INSETS = 8, EV_PHONE = 10, EV_SURFACE = 11,
       EV_PICKED = 12, EV_UI = 13, EV_UI_TEXT = 14, EV_WHEEL = 15,
       EV_HOVER_MOVE = 16, EV_HOVER_EXIT = 17, EV_MOUSE_BUTTONS = 18, EV_DEVICES = 19, EV_JOY = 20 };

#define MAX_TEXT 512
#define MAX_PHONE 64
#define MAX_PICKED 16

static struct {
    const megler_run_config *config;
    char *root;                        /* the Android root, a host path */
    char activity[200], application[200], package[128];
    char guest_apk[400];               /* the APK's path as the app sees it */
    bool apache_http;                  /* the app gets Android's legacy Apache HTTP client (org.apache.http.legacy): see apache_http_wanted */
    bool test_base;                    /* the app gets android.test.base (JUnit 3's junit.framework, android.test): see test_base_wanted */
    bool platform_app;                 /* an app of the platform's own (sharedUserId android.uid.system): see add_platform_framework */
    /*
     * The app's splits (megler_run_config.split_apks, as many as there is room for): their names from their manifests
     * ("config.armeabi_v7a"), their paths as the app sees them (Native.splitPaths), and whether they have code.
     */
    int nsplits;
    char split_names[MAX_SPLITS][96];
    char *guest_splits[MAX_SPLITS];
    bool split_code[MAX_SPLITS];
    bool isolated_splits, split_feature[MAX_SPLITS];
    int split_parent[MAX_SPLITS];
    /*
     * Google Play services' splits, for an app that hosts them (megler_run_config.gms_splits_dir): their paths as the app
     * sees them, beside GmsCore.apk (Native.gmsSplitPaths), which megler.MicroG adds to their resources.
     */
    int ngms_splits;
    char *gms_guest_splits[MAX_GMS_SPLITS];
    mg_thread *main;
    /*
     * APKs 0 and 1 are the app's base and platform resources. App splits follow,
     * then shared libraries added at runtime with Native.addApk.
     */
    mg_zip apk[MAX_APKS];
    bool apk_open[MAX_APKS];
    char *apk_path[MAX_APKS];
    mg_lock lock;
    i32 events[MAX_EVENTS * 4];
    u64 event_ms[MAX_EVENTS];
    i32 event_axes[MAX_EVENTS][2];
    int nevents;
    bool mouse_buttons_event_pending;
    i32 pending_mouse_buttons_event[4];
    u64 pending_mouse_buttons_ms;
    volatile i32 stop, exited, ended;
    int end_status;
    char end_reason[1600];
    mg_jobj *clipboard;
    mg_java_stats stats;
    /*
     * What the shell's keyboard has sent and the app has not taken yet, oldest first: "t<text>" typed text, "d" Backspace,
     * "e" Enter, "h" the keyboard was put away -- the letters megler.InputMethods reads. One EV_TEXT event is queued for
     * each, and each such event takes one, so that text and the keys that go as key events stay in the order they were sent.
     */
    char *text[MAX_TEXT];
    int ntext;
    char *ui_text[64];
    /*
     * The phone's text messages and calls the app has not taken yet, oldest first (megler_sms_received, megler_call_logged):
     * "s<ms>\n<from>\n<text>" and "c<ms>\n<type>\n<seconds>\n<number>", as megler.Phone reads them. One EV_PHONE event each.
     */
    char *phone[MAX_PHONE];
    int nphone;
    /*
     * The answers of the phone's picker and camera the app has not taken yet (megler_pick_done): "<id>\n<status>\n" and the
     * name of each file followed by '\n', as Native.pickAnswer hands them to megler.Pickers. One EV_PICKED event each.
     */
    char *picked[MAX_PICKED];
    int npicked;
    volatile i32 keyboard_height;      /* pixels of the surface's bottom the keyboard covers */
    volatile i32 enter_newline;        /* the field the keyboard was last shown for takes Enter as a new line */
    /* The battery as the app was last told of it by a broadcast (at the start: as it was then), and the core's count of its changes at that time. */
    mg_battery battery;
    u32 battery_changes;
    /* The surface's change (mg_surface.seq) the app was last told of, by an EV_SURFACE event; and the orientation it last asked the shell for (-2: none yet). */
    u32 surface_seq;
    volatile i32 orientation;
    volatile i32 background_work;
} J;

static i32 bits_of(float f)
{
    i32 v;
    memcpy(&v, &f, 4);
    return v;
}

static const char *text_of(mg_jobj *s)
{
    const char *t = mg_dvm_string_utf8(s);
    return t ? t : "";
}

/* ----------------------------------------------------------- megler.Native */

#define N(name) static void name(mg_jcall *c)

/* The phone's look (megler_set_theme): its accent colour, 0 for none, and whether it is dark. */
static volatile i32 g_theme_accent, g_theme_night, g_theme_background;
static volatile i32 g_native_ui_disabled;
static mg_lock g_material_colors_lock = MG_LOCK_INIT;
static uint32_t g_material_colors[2 * MEGLER_MATERIAL_COLOR_COUNT];
static bool g_material_colors_ready;
static mg_lock g_activity_frame_lock = MG_LOCK_INIT;
static void *g_activity_frame_user;
static megler_activity_frame_observer g_activity_frame_observer;
static volatile i32 g_activity_frame_generation;
static MG_THREAD_LOCAL i32 t_activity_frame_generation;
static MG_THREAD_LOCAL bool t_activity_frame_pending;
static mg_lock g_ui_host_lock = MG_LOCK_INIT;
static void *g_ui_host_user;
static megler_ui_request g_ui_host_request;
static void webview_profile_reply(int id, int flags);

bool megler_set_ui_host(void *user, megler_ui_request request)
{
    bool ok;
    mg_lock_acquire(&g_ui_host_lock);
    ok = !g_ui_host_request || g_ui_host_user == user;
    if (ok) {
        g_ui_host_user = request ? user : NULL;
        g_ui_host_request = request;
    }
    mg_lock_release(&g_ui_host_lock);
    if (ok && !request) {
        webview_profile_reply(0, -1);
        megler_webview_profile_result(0, NULL);
    }
    return ok;
}

/*
 * android.webkit.WebView on the shell's web engine (megler.AuroraWebViewProvider). What the page waits for -- a
 * @JavascriptInterface method, shouldOverrideUrlLoading -- comes here from the shell's thread (megler_webview_call) and is
 * taken by the app's bridge thread (Native.webViewWaitCall), which answers it (Native.webViewReplyCall). A call the
 * caller stopped waiting for is dropped when its answer comes.
 */
enum { WV_FREE = 0, WV_QUEUED = 1, WV_TAKEN = 2, WV_ANSWERED = 3, WV_ABANDONED = 4 };
#define WV_CALLS 16
static volatile i32 g_webview_available;
static char g_webview_engine_version[48];
static struct {
    mg_lock lock;
    mg_cond more;                      /* a call is queued */
    mg_cond done;                      /* a call is answered */
    i32 next;
    struct { i32 id; int state; char *request; char *reply; } call[WV_CALLS];
} WV = { MG_LOCK_INIT, MG_COND_INIT, MG_COND_INIT, 0, { { 0, 0, NULL, NULL } } };

void megler_set_webview_available(bool available) { mg_atomic_xchg(&g_webview_available, available ? 1 : 0); }

void megler_set_webview_engine_version(int major, int minor, int build, int patch)
{
    g_webview_engine_version[0] = 0;
    if (major > 0 && minor >= 0 && build >= 0 && patch >= 0)
        snprintf(g_webview_engine_version, sizeof(g_webview_engine_version), "%d.%d.%d.%d", major, minor, build, patch);
    else mg_warn("java: Native WebView: invalid Chromium engine version");
}

/* WebSettings getters may run before the first Android UI event. Let the Qt host answer them
 * directly rather than blocking on an event that the calling Java thread would have to deliver. */
typedef struct webview_profile_read {
    int id, flags;
    bool done;
    struct webview_profile_read *next;
} webview_profile_read;
static mg_lock g_profile_lock = MG_LOCK_INIT;
static mg_cond g_profile_changed = MG_COND_INIT;
static webview_profile_read *g_profile_reads;

typedef struct webview_profile_request {
    int id;
    bool done;
    char *reply;
    struct webview_profile_request *next;
} webview_profile_request;
static webview_profile_request *g_webview_requests;
static unsigned g_webview_request_serial;

bool megler_webview_profile_result(int id, const char *reply)
{
    bool found = false;
    if (id < 0 || (!id && reply) || (reply && strlen(reply) > MEGLER_UI_MAX_PAYLOAD_BYTES)) return false;
    mg_lock_acquire(&g_profile_lock);
    for (webview_profile_request *r = g_webview_requests; r; r = r->next) {
        if (r->done || (id && r->id != id)) continue;
        r->reply = reply ? mg_strdup(reply) : NULL;
        r->done = true;
        found = true;
    }
    mg_cond_broadcast(&g_profile_changed);
    mg_lock_release(&g_profile_lock);
    return found;
}

static void webview_profile_reply(int id, int flags)
{
    mg_lock_acquire(&g_profile_lock);
    for (webview_profile_read *r = g_profile_reads; r; r = r->next) {
        if (r->done || (id && r->id != id)) continue;
        r->flags = flags;
        r->done = true;
    }
    mg_cond_broadcast(&g_profile_changed);
    mg_lock_release(&g_profile_lock);
}

bool megler_webview_call(const char *request, unsigned timeout_ms, megler_webview_reply reply, void *user)
{
    int slot;
    i32 id;
    char *answer = NULL;
    u64 until;
    if (!request || !reply || strlen(request) > 1048576 || !J.config || !J.main || J.ended) return false;
    mg_lock_acquire(&WV.lock);
    for (slot = 0; slot < WV_CALLS && WV.call[slot].state != WV_FREE; ++slot) {}
    if (slot == WV_CALLS) {
        mg_lock_release(&WV.lock);
        mg_warn("java: WebView bridge has no free call slot");
        return false;
    }
    if (++WV.next <= 0) WV.next = 1;
    id = WV.next;
    WV.call[slot].request = mg_strdup(request);
    if (!WV.call[slot].request) {
        mg_lock_release(&WV.lock);
        return false;
    }
    WV.call[slot].id = id;
    WV.call[slot].state = WV_QUEUED;
    WV.call[slot].reply = NULL;
    mg_cond_broadcast(&WV.more);
    until = mg_time_monotonic_ns() + (u64)timeout_ms * 1000000ull;
    while (WV.call[slot].state != WV_ANSWERED) {
        u64 now = mg_time_monotonic_ns();
        if (now >= until || J.ended) break;
        mg_cond_wait_ns(&WV.done, &WV.lock, until - now);
    }
    if (WV.call[slot].state == WV_ANSWERED) {
        answer = WV.call[slot].reply;
        WV.call[slot].reply = NULL;
        WV.call[slot].state = WV_FREE;
    } else if (WV.call[slot].state == WV_QUEUED) {
        free(WV.call[slot].request);
        WV.call[slot].request = NULL;
        WV.call[slot].state = WV_FREE;
    } else {
        WV.call[slot].state = WV_ABANDONED;
    }
    mg_lock_release(&WV.lock);
    if (!answer) {
        mg_warn("java: WebView bridge call %d got no answer in %u ms", (int)id, timeout_ms);
        return false;
    }
    reply(user, answer);
    free(answer);
    return true;
}

bool megler_set_activity_frame_observer(void *user, megler_activity_frame_observer observer)
{
    bool ok;
    mg_lock_acquire(&g_activity_frame_lock);
    ok = !g_activity_frame_observer || g_activity_frame_user == user;
    if (ok) {
        g_activity_frame_user = observer ? user : NULL;
        g_activity_frame_observer = observer;
        if (!observer) mg_atomic_xchg(&g_activity_frame_generation, 0);
    }
    mg_lock_release(&g_activity_frame_lock);
    return ok;
}

int megler_current_activity_frame(void) { return t_activity_frame_generation; }

N(Native_activityFrame)
{
    int generation = c->args[0].i;
    mg_lock_acquire(&g_activity_frame_lock);
    if (g_activity_frame_observer)
        g_activity_frame_observer(g_activity_frame_user, generation, c->args[1].z);
    mg_atomic_xchg(&g_activity_frame_generation, generation);
    mg_lock_release(&g_activity_frame_lock);
}

N(Native_activityFrameStep)
{
    int generation = c->args[0].i;
    mg_lock_acquire(&g_activity_frame_lock);
    if (g_activity_frame_observer)
        g_activity_frame_observer(g_activity_frame_user, generation, c->args[1].i);
    mg_atomic_xchg(&g_activity_frame_generation, generation);
    mg_lock_release(&g_activity_frame_lock);
}

/*
 * log(int priority, String tag, String msg): Android's priorities, 2 verbose to 7 assert, as logcat letters them. A line of
 * the layer's log holds 1 KB, and a message with a stack trace is longer: it goes in pieces, each cut at the end of one of its
 * lines, the first with the tag; at most 64. Cut at 1 KB, Yandex Maps' crash said its cause's class and half its message and
 * not one of its frames (package 507).
 */
N(Native_log)
{
    static const char letters[] = "??VDIWEF";
    int priority = c->args[0].i, level = priority >= 6 ? MG_LOG_ERROR : priority == 5 ? MG_LOG_WARN : MG_LOG_INFO, piece = 0;
    const char *tag = text_of(c->args[1].l), *msg = text_of(c->args[2].l);
    char letter = priority >= 2 && priority <= 7 ? letters[priority] : 'I';
    size_t len = strlen(msg), at = 0;
    do {
        size_t n = len - at;
        if (n > 900) {
            size_t cut = 900;
            while (cut > 0 && msg[at + cut] != '\n') cut--;
            n = cut ? cut : 900;
        }
        if (!piece) mg_log(level, "%c/%s: %.*s", letter, tag, (int)n, msg + at);
        else mg_log(level, "%.*s", (int)n, msg + at);
        at += n;
        if (at < len && msg[at] == '\n') at++;
    } while (at < len && ++piece < 64);
}

static mg_jobj *bytes_of(const u8 *data, size_t size)
{
    mg_jobj *a = mg_dvm_new_array("[B", (i32)size);
    if (a && size) memcpy(a->u.arr.data, data, size);
    return a;
}

static mg_lock g_theme_icon_lock = MG_LOCK_INIT;
static void *g_theme_icon_user;
static megler_theme_icon_read g_theme_icon_read;

void megler_set_theme_icon_source(void *user, megler_theme_icon_read read)
{
    mg_lock_acquire(&g_theme_icon_lock);
    g_theme_icon_user = read ? user : NULL;
    g_theme_icon_read = read;
    mg_lock_release(&g_theme_icon_lock);
}

typedef struct theme_icon_bytes {
    u8 *data;
    size_t size;
    bool failed;
} theme_icon_bytes;

static bool MEGLER_CB theme_icon_write(void *sink, const void *data, size_t size)
{
    theme_icon_bytes *out = (theme_icon_bytes *)sink;
    u8 *grown;
    if (out->failed || (!data && size) || size > 4 * 1024 * 1024 - out->size) {
        out->failed = true;
        return false;
    }
    if (!size) return true;
    grown = (u8 *)realloc(out->data, out->size + size);
    if (!grown) { out->failed = true; return false; }
    out->data = grown;
    if (size) memcpy(out->data + out->size, data, size);
    out->size += size;
    return true;
}

N(SystemThemeIcons_read)
{
    theme_icon_bytes out = { NULL, 0, false };
    bool ok = false;
    c->ret.l = NULL;
    mg_lock_acquire(&g_theme_icon_lock);
    if (g_theme_icon_read && c->args[0].l)
        ok = g_theme_icon_read(g_theme_icon_user, text_of(c->args[0].l), theme_icon_write, &out);
    mg_lock_release(&g_theme_icon_lock);
    if (ok && !out.failed && out.size) c->ret.l = bytes_of(out.data, out.size);
    free(out.data);
}

/* A file of one of the APKs, whole; null when it is not there. */
static mg_jobj *apk_file(int apk, const char *path)
{
    const mg_zip_entry *e;
    size_t size = 0;
    u8 *data;
    mg_jobj *a;
    if (apk < 0 || apk >= MAX_APKS || !J.apk_open[apk]) return NULL;
    e = mg_zip_find(&J.apk[apk], path);
    if (!e) return NULL;
    data = mg_zip_read(&J.apk[apk], e, 256u << 20, &size);
    if (!data) return NULL;
    a = bytes_of(data, size);
    free(data);
    return a;
}

/*
 * A file of an APK as a descriptor and where in it the file starts, packed
 * as the framework unpacks it: descriptor << 40 | offset. Only a file that is
 * stored, not deflated, can be read that way; -1 otherwise.
 */
static i64 apk_fd(int apk, const char *path)
{
    const mg_zip_entry *e;
    u64 offset = 0;
    int fd;
    if (apk < 0 || apk >= MAX_APKS || !J.apk_open[apk]) return -1;
    e = mg_zip_find(&J.apk[apk], path);
    if (!e || !mg_zip_stored_at(&J.apk[apk], e, &offset)) return -1;
    fd = mg_fd_open_host(J.apk_path[apk], MG_O_READ);
    if (fd < 0) return -1;
    return ((i64)fd << 40) | (i64)offset;
}

static i64 apk_length(int apk, const char *path)
{
    const mg_zip_entry *e = apk >= 0 && apk < MAX_APKS && J.apk_open[apk] ? mg_zip_find(&J.apk[apk], path) : NULL;
    return e ? (i64)e->usize : -1;
}

/*
 * The APK's entry an asset path names: "x" is assets/x. A path that begins with "/" is from the APK's root instead: the
 * framework's AssetManager.openNonAsset and openNonAssetFd pass "/" and the path (SoLoader reads lib/<abi>/ so;
 * Chromium's ApkAssets opens "assets/icudtl.dat" so). Those were looked for under assets/ -- assets/lib/...,
 * assets/assets/icudtl.dat -- and never found.
 */
static char *asset_name(mg_jobj *path)
{
    const char *p = text_of(path);
    if (*p == '/') {
        while (*p == '/') p++;
        return mg_strdup(p);
    }
    return mg_sprintf("assets/%s", p);
}

/*
 * Which of the app's APKs has an entry: the base, else the first split that has it. An app in several APKs has assets in
 * its splits too -- an asset pack is a split of assets alone -- and AssetManager finds them there as it finds the base's,
 * as on Android, whose AssetManager has every split of the app among its APKs. (Android looks in the last added first;
 * a name in two of the app's APKs is no app's intent, and the base's is taken.) -1 when none has it.
 */
static int app_apk_with(const char *name)
{
    int i;
    if (J.apk_open[0] && mg_zip_find(&J.apk[0], name)) return 0;
    for (i = 0; i < J.nsplits; i++)
        if (J.apk_open[FIRST_SPLIT_APK + i] && mg_zip_find(&J.apk[FIRST_SPLIT_APK + i], name)) return FIRST_SPLIT_APK + i;
    return -1;
}

N(Native_readAsset)
{
    char *name = asset_name(c->args[0].l);
    c->ret.l = apk_file(app_apk_with(name), name);
    free(name);
}

N(Native_assetFd)
{
    char *name = asset_name(c->args[0].l);
    c->ret.j = apk_fd(app_apk_with(name), name);
    free(name);
}

/*
 * (String name) -> long[] { descriptor of the APK, where the entry's deflated bytes begin, how many }: an asset the APK
 * deflates, which AssetManager.open inflates as it is read (InflatedAssetStream) rather than whole into a byte[] -- WhatsApp
 * opened five of 20 MB as it started, and the arrays stayed, held through stale words of stacks. null for any other.
 */
N(Native_assetDeflated)
{
    char *name = asset_name(c->args[0].l);
    int apk = app_apk_with(name);
    const mg_zip_entry *e = apk >= 0 && apk < MAX_APKS && J.apk_open[apk] ? mg_zip_find(&J.apk[apk], name) : NULL;
    u64 at = 0;
    c->ret.l = NULL;
    if (e && e->method == 8 && mg_zip_data_at(&J.apk[apk], e, &at)) {
        int fd = mg_fd_open_host(J.apk_path[apk], MG_O_READ);
        mg_jobj *a = fd >= 0 ? mg_dvm_new_array("[J", 3) : NULL;
        if (a) {
            i64 *v = (i64 *)a->u.arr.data;
            v[0] = fd;
            v[1] = (i64)at;
            v[2] = (i64)e->csize;
            c->ret.l = a;
        } else if (fd >= 0) {
            mg_fd_close(fd);
        }
    }
    free(name);
}

N(Native_assetLength)
{
    char *name = asset_name(c->args[0].l);
    c->ret.j = apk_length(app_apk_with(name), name);
    free(name);
}

typedef struct asset_list {
    const char *dir;                   /* "assets/sub/" */
    size_t dir_len;
    char **names;
    int n, cap;
} asset_list;

/* An entry under the folder: its own name if it is a file there, the name of the folder it is in if it lies deeper; each once. */
static void list_one(const mg_zip_entry *e, void *user)
{
    asset_list *l = (asset_list *)user;
    const char *rest = e->name + l->dir_len, *slash = strchr(rest, '/');
    size_t len = slash ? (size_t)(slash - rest) : strlen(rest);
    int i;
    if (!len) return;
    for (i = 0; i < l->n; i++)
        if (strlen(l->names[i]) == len && !memcmp(l->names[i], rest, len)) return;
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 32;
        l->names = (char **)mg_realloc(l->names, sizeof(char *) * (size_t)l->cap);
    }
    l->names[l->n] = (char *)mg_alloc(len + 1);
    memcpy(l->names[l->n], rest, len);
    l->names[l->n++][len] = 0;
}

/* megler.Native.dnsServers: the phone's name servers (mg_net_dns_servers), for LinkProperties.getDnsServers. */
N(Native_dnsServers)
{
    char servers[8][48];
    int n = mg_net_dns_servers(servers, 8), i;
    mg_jobj *a = mg_dvm_new_array("[Ljava/lang/String;", n);
    for (i = 0; a && i < n; i++) mg_dvm_ref_store(&a->u.oarr.v[i], mg_dvm_new_string(servers[i]));
    c->ret.l = a;
}

N(Native_listAssets)
{
    asset_list l;
    char *dir = asset_name(c->args[0].l), *prefix;
    size_t n = strlen(dir);
    mg_jobj *a;
    int i;
    while (n && dir[n - 1] == '/') dir[--n] = 0;
    prefix = mg_sprintf("%s/", dir);
    memset(&l, 0, sizeof(l));
    l.dir = prefix;
    l.dir_len = strlen(prefix);
    /* The base's, then what the splits have besides, each name once (list_one sees to that). */
    if (J.apk_open[0]) mg_zip_each(&J.apk[0], prefix, list_one, &l);
    for (i = 0; i < J.nsplits; i++)
        if (J.apk_open[FIRST_SPLIT_APK + i]) mg_zip_each(&J.apk[FIRST_SPLIT_APK + i], prefix, list_one, &l);
    a = mg_dvm_new_array("[Ljava/lang/String;", l.n);
    for (i = 0; i < l.n; i++) {
        if (a) mg_dvm_ref_store(&a->u.oarr.v[i], mg_dvm_new_string(l.names[i]));
        free(l.names[i]);
    }
    free(l.names);
    free(prefix);
    free(dir);
    c->ret.l = a;
}

N(Native_readApkFile) { c->ret.l = apk_file(c->args[0].i, text_of(c->args[1].l)); }

/*
 * A file of an APK that is stored, not deflated, viewed where it lies in the APK -- read only, never copied -- as a direct
 * java.nio.ByteBuffer; NULL for one that is deflated, empty, or cannot be viewed (the caller reads it then). An app built
 * for Android 11 or later stores its resources.arsc, and Spotify's is 49.8 MB: read into a byte[], it was a fifth of the
 * heap on a Lumia 650, memory the phone did not have to spare, and the collector ran every second or two to keep the rest
 * within what was free (package 664). The view is kept for the process's life: Resources keeps its tables.
 */
static mg_jobj *apk_view(int apk, const char *path)
{
    const mg_zip_entry *e;
    u64 offset = 0;
    mg_file *f;
    void *base = NULL;
    size_t mapped = 0;
    const u8 *b = NULL;
    int err = 0;
    if (apk < 0 || apk >= MAX_APKS || !J.apk_open[apk]) return NULL;
    e = mg_zip_find(&J.apk[apk], path);
    if (!e || !e->usize || e->usize > 0x7FFFFFFFu || !mg_zip_stored_at(&J.apk[apk], e, &offset)) return NULL;
    f = mg_file_open(J.apk_path[apk], MG_O_READ, &err);
    if (!f) return NULL;
    b = (const u8 *)mg_file_map(f, offset, (size_t)e->usize, &base, &mapped);
    mg_file_close(f);
    if (!b) {
        mg_warn("java: %s of %s could not be viewed where it is (error %d): it is read instead", path, J.apk_path[apk], err);
        return NULL;
    }
    mg_info("java: %s of %s viewed where it is in the APK, %.1f MB, not read into the heap", path, J.apk_path[apk], (double)e->usize / 1048576.0);
    return mg_jni_new_direct_buffer((void *)b, (i64)e->usize);
}

N(Native_mapApkFile) { c->ret.l = apk_view(c->args[0].i, text_of(c->args[1].l)); }

/*
 * readApkResourceTable(apk, languages): the APK's resources.arsc, cut down to the resources of no language and of
 * `languages` (mg_arsc_keep_languages), or whole where nothing goes or it cannot be cut; null when there is none. For
 * another package's resources in the app (Google Play services' 84 MB table, of which the phone's language and English
 * are a tenth: apk/mg_arsc.h says why).
 */
N(Native_readApkResourceTable)
{
    int apk = c->args[0].i, n = 0, i;
    mg_jobj *list = c->args[1].l;
    char names[8][8], joined[80];
    const char *langs[8], *file;
    const mg_zip_entry *e;
    size_t size = 0, cut_size = 0;
    u8 *data, *cut;
    char *kept = NULL;
    c->ret.l = NULL;
    if (apk < 0 || apk >= MAX_APKS || !J.apk_open[apk]) return;
    e = mg_zip_find(&J.apk[apk], "resources.arsc");
    if (!e) return;
    joined[0] = 0;
    for (i = 0; list && i < (int)list->u.oarr.len && n < 8; i++)
        if (list->u.oarr.v[i]) {
            const char *l = text_of(list->u.oarr.v[i]);
            size_t at = strlen(joined);
            if (!*l || strspn(l, "abcdefghijklmnopqrstuvwxyz") != strlen(l)) continue;
            mg_strlcpy(names[n], l, sizeof(names[n]));
            langs[n] = names[n];
            snprintf(joined + at, sizeof(joined) - at, "-%s", names[n]);
            n++;
        }
    file = strrchr(J.apk_path[apk], '/');
    if (!file) file = strrchr(J.apk_path[apk], '\\');
    file = file ? file + 1 : J.apk_path[apk];
    /*
     * The table cut down is kept beside the APK, named for the table's CRC-32 and the languages, and read from there the next
     * time, by every app: Google Play services' 84 MB were read and cut at every app's start (0.7 s on the phone), for the
     * same 9 MB each time. The APK is in the services' shared folder, which all of Megler's packages can write to.
     */
    if (e->usize >= (1u << 20) && n &&
        (!J.config->gms_apk_path || strcmp(J.apk_path[apk], J.config->gms_apk_path)) &&
        (!J.config->vending_apk_path || strcmp(J.apk_path[apk], J.config->vending_apk_path))) {
        size_t have = 0;
        u8 *bytes;
        kept = mg_sprintf("%s.%08x%s.arsc", J.apk_path[apk], (unsigned)e->crc, joined);
        bytes = mg_file_read_all(kept, &have);
        if (bytes && have >= 12 && bytes[0] == 2 && bytes[1] == 0) {
            c->ret.l = bytes_of(bytes, have);
            mg_info("java: %s's resource table: %u KB with the languages the app has (%s), as cut before", file, (unsigned)(have >> 10), joined + 1);
            free(bytes);
            free(kept);
            return;
        }
        free(bytes);
    }
    if (!(data = mg_zip_read(&J.apk[apk], e, 256u << 20, &size))) {
        free(kept);
        return;
    }
    cut = size >= (1u << 20) && n ? mg_arsc_keep_languages(data, size, langs, n, &cut_size) : NULL;
    if (cut) {
        mg_info("java: %s's resource table: %u KB, %u KB with the languages the app has (%s)", file, (unsigned)(size >> 10), (unsigned)(cut_size >> 10),
                joined + 1);
        c->ret.l = bytes_of(cut, cut_size);
        if (kept) {
            /* Written aside and renamed: another app may read it meanwhile, or write it too. */
            char *part = mg_sprintf("%s.%u.part", kept, (unsigned)mg_thread_self_id());
            int err = 0;
            if (!mg_file_write_all(part, cut, cut_size) || !mg_path_rename(part, kept, &err)) mg_path_remove(part, &err);
            free(part);
        }
        free(cut);
    } else {
        c->ret.l = bytes_of(data, size);
    }
    free(data);
    free(kept);
}


static void open_apk(int index, const char *host_path);

/*
 * addApk(String path): a shared library's APK, which the framework's AssetManager adds to the app's resources and files
 * (addAssetPathAsSharedLibrary; the WebView's, /system/app/webview/webview.apk). The path is the app's, as Android names it;
 * the APK is opened after the app split slots, and its number is the answer: the same number for a
 * path already open, -1 when it cannot be opened or there is no room.
 */
N(Native_addApk)
{
    const char *path = text_of(c->args[0].l);
    char *host = path[0] ? mg_fs_host_path(path) : NULL;
    int i, free_at = -1;
    c->ret.i = -1;
    if (!host) return;
    mg_lock_acquire(&J.lock);
    for (i = FIRST_LIBRARY_APK; i < MAX_APKS; i++) {
        if (J.apk_open[i] && !strcmp(J.apk_path[i], host)) {
            c->ret.i = i;
            break;
        }
        if (!J.apk_open[i] && free_at < 0) free_at = i;
    }
    if (c->ret.i < 0 && free_at >= 0) {
        open_apk(free_at, host);
        if (J.apk_open[free_at]) {
            c->ret.i = free_at;
            mg_info("java: %s is APK %d of the app's resources and files", path, free_at);
        }
    } else if (c->ret.i < 0) {
        mg_warn("java: %s cannot be added: all %d places for more APKs are taken", path, MAX_APKS - FIRST_LIBRARY_APK);
    }
    mg_lock_release(&J.lock);
    free(host);
}

/* listApkFiles(int apk, String prefix): what lies under the prefix ("assets/x/") in that APK, each name once (as listAssets). */
N(Native_listApkFiles)
{
    asset_list l;
    int apk = c->args[0].i, i;
    mg_jobj *a;
    memset(&l, 0, sizeof(l));
    l.dir = text_of(c->args[1].l);
    l.dir_len = strlen(l.dir);
    if (apk >= 0 && apk < MAX_APKS && J.apk_open[apk]) mg_zip_each(&J.apk[apk], l.dir, list_one, &l);
    a = mg_dvm_new_array("[Ljava/lang/String;", l.n);
    for (i = 0; i < l.n; i++) {
        if (a) mg_dvm_ref_store(&a->u.oarr.v[i], mg_dvm_new_string(l.names[i]));
        free(l.names[i]);
    }
    free(l.names);
    c->ret.l = a;
}
N(Native_apkFileFd) { c->ret.j = apk_fd(c->args[0].i, text_of(c->args[1].l)); }
N(Native_apkFileLength) { c->ret.j = apk_length(c->args[0].i, text_of(c->args[1].l)); }

/*
 * The APK as the app's own code names it: under /data/app/<package>-1, where Android installs an app, and readable there
 * (the folder the file is in on the host is mounted at that place), so that the class loader the framework makes over
 * it finds the APK's resources, and code that opens its own APK as a zip file can.
 */
N(Native_apkPath) { c->ret.l = mg_dvm_new_string(J.guest_apk); }

/* setAppClassLoader(loader): the PathClassLoader the framework made for the app; the app's classes name it as theirs from now on. */
N(Native_setAppClassLoader) { mg_dvm_set_app_loader(c->args[0].l); }

/*
 * The splits as the app's own code names them, beside the base where Android installs them:
 * /data/app/<package>-1/split_<name>.apk (mount_apk). The framework makes ApplicationInfo.splitNames and splitSourceDirs
 * of these, and the app's class loader's path.
 */
N(Native_splitPaths)
{
    mg_jobj *a = mg_dvm_new_array("[Ljava/lang/String;", J.nsplits);
    int i;
    for (i = 0; a && i < J.nsplits; i++) mg_dvm_ref_store(&a->u.oarr.v[i], mg_dvm_new_string(J.guest_splits[i]));
    c->ret.l = a;
}

N(Native_splitCount) { c->ret.i = J.nsplits; }

N(Native_isolatedSplitGraph)
{
    mg_jobj *a;
    int i;
    if (!J.isolated_splits) return;
    a = mg_dvm_new_array("[I", J.nsplits * 2);
    for (i = 0; a && i < J.nsplits; ++i) {
        ((i32 *)a->u.arr.data)[i * 2] = J.split_feature[i];
        ((i32 *)a->u.arr.data)[i * 2 + 1] = J.split_parent[i];
    }
    c->ret.l = a;
}

N(Native_isolatedSplitLoaded) { c->ret.z = mg_dvm_isolated_apk_loaded(c->args[0].i, c->args[1].l); }

/*
 * Google Play services' splits as the app sees them, /system/priv-app/GmsCore/split_<name>.apk (mount_gms_splits), sorted by
 * name; none where they came in one APK. megler.MicroG adds them to their resources and names them in their ApplicationInfo.
 */
N(Native_gmsSplitPaths)
{
    mg_jobj *a = mg_dvm_new_array("[Ljava/lang/String;", J.ngms_splits);
    int i;
    for (i = 0; a && i < J.ngms_splits; i++) mg_dvm_ref_store(&a->u.oarr.v[i], mg_dvm_new_string(J.gms_guest_splits[i]));
    c->ret.l = a;
}

/*
 * Looper.prepare() and every turn of a message loop: the thread's native
 * looper, for native code that watches descriptors on its UI thread
 * (ALooper_forThread, ALooper_addFd). See ndk/mg_ndk.h. nativeLooperPoll
 * answers whether there is one, which is what makes an idle loop of a thread
 * other than the main one come round every 8 ms instead of sleeping.
 */
N(Native_looperPrepare) { (void)c; mg_looper_java_thread(); }
N(Native_looperPoll) { c->ret.z = mg_looper_poll_thread(); }
N(Native_nothing) { (void)c; }
N(Native_dataDir) { c->ret.l = mg_dvm_new_string(mg_fs_internal_dir()); }
N(Native_externalDir) { c->ret.l = mg_dvm_new_string(mg_fs_external_dir()); }
N(Native_packageName) { c->ret.l = mg_dvm_new_string(J.package); }
N(Native_lockSharedPreference)
{
    mg_jvalue descriptor, fd;
    c->ret.i = GE_BADF;
    if (c->args[0].l && mg_dvm_get_field(c->args[0].l, "fd", &descriptor) && descriptor.l &&
            mg_dvm_get_field(descriptor.l, "descriptor", &fd))
        c->ret.i = mg_fd_lock_file(fd.i, 2000);
}
/* The package name the hosted Google Play services go by (megler_run_config.gms_package): a microG of another name, MicroG RE's. */
static const char *gms_package(void) { return J.config->gms_package ? J.config->gms_package : "com.google.android.gms"; }
static const char companion_apk[] = "/system/priv-app/Vending/Companion.apk";
N(Native_companionApk) { c->ret.l = J.config->vending_apk_path ? mg_dvm_new_string(companion_apk) : NULL; }
N(Native_gmsPackage) { c->ret.l = mg_dvm_new_string(gms_package()); }
/*
 * The screen as it is now (mg_run_surface: megler_run_config's until megler_set_surface says otherwise), for DisplayMetrics,
 * Configuration, Display and the windows' layout; the framework asks again when an EV_SURFACE event says it changed.
 */
N(Native_screenWidth)
{
    mg_surface s;
    mg_run_surface(&s);
    c->ret.i = s.width;
}
N(Native_screenHeight)
{
    mg_surface s;
    mg_run_surface(&s);
    c->ret.i = s.height;
}
N(Native_density)
{
    mg_surface s;
    mg_run_surface(&s);
    c->ret.f = (float)(s.density_dpi > 0 ? s.density_dpi : 160) / 160.0f;
}
/* displayRotation(): Display.getRotation's Surface.ROTATION_0 to _270, which way up the surface is drawn. */
N(Native_displayRotation)
{
    mg_surface s;
    mg_run_surface(&s);
    c->ret.i = s.rotation & 3;
}
N(Native_uptimeNanos) { c->ret.j = (i64)mg_time_monotonic_ns(); }
/* flag(name): a switch for trying something on the phone (mg_flag): a file of that name in the data folder's flags. */
N(Native_flag) { c->ret.z = mg_flag(text_of(c->args[0].l)); }
N(Native_systemProperty)
{
    const char *name = c->args[0].l ? text_of(c->args[0].l) : NULL;
    const char *value = name ? mg_sysprop(name) : NULL;
    c->ret.l = value ? mg_dvm_new_string(value) : NULL;
}
N(Native_setSystemProperty)
{
    if (!c->args[0].l || !c->args[1].l) {
        mg_dvm_throw("java/lang/NullPointerException", "system property");
        return;
    }
    mg_sysprop_set(text_of(c->args[0].l), text_of(c->args[1].l));
}

/*
 * listFolder(String path): a folder of the app's storage listed with each entry's kind, size and time, for the media
 * provider (megler.MediaProvider), in one string: "d" or "f", the size in bytes, "/", the time of its last change in
 * milliseconds since 1970, "/", its id (0 where the host does not say one), "/", its name, "/" -- one after another, the
 * folder itself first as "." (mg_path_list_stat). A name never has a '/' in it. Null when the folder cannot be listed.
 * One listing, where File.listFiles() and each entry's length() and lastModified() asked of every file in the phone's own
 * folders were two calls to Windows' broker a file.
 */
typedef struct folder_text {
    char *text;
    size_t len, cap;
} folder_text;

static MG_HOSTCB void folder_entry(const char *name, const mg_stat *st, void *user)
{
    folder_text *t = (folder_text *)user;
    char head[96];
    size_t n = strlen(name), h;
    if (!n || strchr(name, '/')) return;
    h = (size_t)snprintf(head, sizeof(head), "%c%llu/%lld/%llu/", st->is_dir ? 'd' : 'f', (unsigned long long)st->size,
                         (long long)(st->mtime_ns / 1000000), (unsigned long long)st->id);
    if (h >= sizeof(head)) return;
    if (t->len + h + n + 2 > t->cap) {
        size_t cap = (t->len + h + n + 2) * 2 + 4096;
        char *grown = (char *)realloc(t->text, cap);
        if (!grown) return;
        t->text = grown;
        t->cap = cap;
    }
    memcpy(t->text + t->len, head, h);
    memcpy(t->text + t->len + h, name, n);
    t->len += h + n;
    t->text[t->len++] = '/';
    t->text[t->len] = 0;
}

N(Native_listFolder)
{
    char *host = c->args[0].l ? mg_fs_host_path(text_of(c->args[0].l)) : NULL;
    folder_text t;
    int err = 0;
    memset(&t, 0, sizeof(t));
    if (host && mg_path_list_stat(host, folder_entry, &t, &err)) c->ret.l = mg_dvm_new_string(t.text ? t.text : "");
    free(t.text);
    free(host);
}

/*
 * storageThumbnail(String path, int size, int mode): Windows' own picture of a file in one of the phone's folders, from
 * the shell (megler_storage_host.thumbnail, mg_run_storage_thumbnail): the bytes of an image file, or null -- a file in no
 * link, a shell that makes none, none to be had, or none within eight seconds. For megler.MediaProvider's thumbnails: a
 * video's frame, which nothing else here gives, and a photo out of Windows' cache, sooner than it is decoded.
 */
N(Native_storageThumbnail)
{
    char *host = c->args[0].l ? mg_fs_host_path(text_of(c->args[0].l)) : NULL;
    void *data = NULL;
    size_t len = 0;
    int status = 0;
    if (host && mg_run_storage_thumbnail(host, c->args[1].i, c->args[2].i, 8000, &data, &len, &status) && len <= 0x7fffffff)
        c->ret.l = bytes_of((const u8 *)data, len);
    free(data);
    free(host);
}
/* askClearData(): this app's data cleared when it next starts (megler_ask_clear_data), for Android's app info screen. */
N(Native_askClearData) { c->ret.z = megler_ask_clear_data(J.package); }
/* askClearCache(): this app's cache cleared when it next starts (megler_ask_clear_cache), for Android's app info screen. */
N(Native_askClearCache) { c->ret.z = megler_ask_clear_cache(J.package); }
static void Native_frameMark(mg_jcall *c);
static void Native_mainStarted(mg_jcall *c);
static void Native_mainWaitsForMe(mg_jcall *c);
static void Native_mainStands(mg_jcall *c);
static void Native_presentRect(mg_jcall *c);
static void Native_checkPartial(mg_jcall *c);

/*
 * The battery has been set to something else since the app was last told (mg_battery_set, from any thread; this is the
 * app's main thread). Android broadcasts ACTION_BATTERY_CHANGED to whoever is registered for it, and before that
 * ACTION_POWER_CONNECTED or ACTION_POWER_DISCONNECTED when it went between running on its battery and not; the
 * framework's megler.Broadcasts sends them (the overlay's batteryChanged). What is compared is what the app was told last
 * with what is there now, so a battery that changed and changed back between two looks is no news, and nothing is sent
 * more often than the charge, the status or the plug changes.
 */
static void battery_news(void)
{
    mg_battery now;
    mg_jvalue power;
    J.battery_changes = mg_battery_changes();
    mg_battery_read(&now);
    if (now.level == J.battery.level && now.scale == J.battery.scale && now.status == J.battery.status && now.plugged == J.battery.plugged) return;
    power.j = 0;
    power.i = (now.plugged != 0) == (J.battery.plugged != 0) ? 0 : now.plugged ? 1 : 2;
    J.battery = now;
    if (!mg_dvm_call_static("megler/Broadcasts", "batteryChanged", "(I)V", &power, NULL)) {
        mg_note_once("java: the battery changed and the app was not told: %s", mg_dvm_pending() ? mg_dvm_class_of(mg_dvm_pending())->name : "megler.Broadcasts.batteryChanged did not run");
        mg_dvm_clear_pending();
    }
}

/*
 * An activity another app asked for (megler_start_activity, from the shell's thread): kept until the main loop next asks
 * for input, which hands it to megler.AppRunner.startRequested on the app's main thread. The latest ask wins.
 */
static char g_requested_activity[200];
static volatile i32 g_activity_requested;
static mg_lock g_requested_lock = MG_LOCK_INIT;

void mg_java_start_activity(const char *activity_class)
{
    if (!activity_class || !activity_class[0]) return;
    mg_lock_acquire(&g_requested_lock);
    mg_strlcpy(g_requested_activity, activity_class, sizeof(g_requested_activity));
    mg_lock_release(&g_requested_lock);
    mg_atomic_xchg(&g_activity_requested, 1);
    mg_info("java: another app asks for the activity %s", activity_class);
}

static void requested_activity(void)
{
    char name[200];
    mg_jvalue arg;
    if (!g_activity_requested || mg_atomic_cas(&g_activity_requested, 1, 0) != 1) return;
    mg_lock_acquire(&g_requested_lock);
    mg_strlcpy(name, g_requested_activity, sizeof(name));
    mg_lock_release(&g_requested_lock);
    arg.j = 0;
    arg.l = mg_dvm_new_string(name);
    if (!mg_dvm_call_static("megler/AppRunner", "startRequested", "(Ljava/lang/String;)V", &arg, NULL)) {
        mg_warn("java: the activity %s another app asked for was not started: %s", name,
                mg_dvm_pending() ? mg_dvm_class_of(mg_dvm_pending())->name : "megler.AppRunner.startRequested did not run");
        mg_dvm_clear_pending();
    }
}

static void push_event(int phase, int id, i32 x, i32 y);

/*
 * The surface changed since the app was last told (megler_set_surface, from any thread): an EV_SURFACE event after what is
 * queued, which megler.AppRunner hands to megler.Screen -- the configuration change, the windows laid out again -- and the
 * NDK's AConfiguration of the app's native code made the new size's. Looked for at every poll, as the battery is, so that a
 * change said while the app was still starting is not lost: the framework reads the size itself as it starts.
 */
static void surface_news(void)
{
    mg_surface s;
    mg_run_surface(&s);
    if (s.seq == J.surface_seq) return;
    J.surface_seq = s.seq;
    mg_configuration_set(s.width, s.height, s.density_dpi > 0 ? s.density_dpi : 160);
    push_event(EV_SURFACE, (int)s.seq, 0, 0);
}

static int consume_input_events_locked(int n)
{
    if (n > J.nevents) n = J.nevents;
    int more = J.nevents - n;
    if (more) {
        memmove(J.events, J.events + 4 * n, sizeof(i32) * 4 * (size_t)more);
        memmove(J.event_ms, J.event_ms + n, sizeof(J.event_ms[0]) * (size_t)more);
        memmove(J.event_axes, J.event_axes + n, sizeof(J.event_axes[0]) * (size_t)more);
    }
    J.nevents = more;
    if (J.mouse_buttons_event_pending && J.nevents < MAX_EVENTS) {
        int at = J.nevents++;
        memcpy(J.events + 4 * at, J.pending_mouse_buttons_event, sizeof(J.pending_mouse_buttons_event));
        J.event_ms[at] = J.pending_mouse_buttons_ms;
        J.event_axes[at][0] = J.event_axes[at][1] = 0;
        J.mouse_buttons_event_pending = false;
    }
    return more;
}

static mg_jobj *take_input_events(void)
{
    mg_lock_acquire(&J.lock);
    int n = J.nevents;
    mg_lock_release(&J.lock);
    if (!n) return NULL;

    /* A Java allocation may wait for GC; producers must be able to keep queuing input meanwhile. */
    mg_jobj *a = mg_dvm_new_array("[I", 1 + 8 * n);
    if (!a) return NULL;

    i32 *v = (i32 *)a->u.arr.data;
    mg_lock_acquire(&J.lock);
    if (n > J.nevents) n = J.nevents;
    int more = J.nevents - n;
    v[0] = n;
    memcpy(v + 1, J.events, sizeof(i32) * 4 * (size_t)n);
    for (int i = 0; i < n; i++) {
        v[1 + 4 * n + 2 * i] = (i32)(u32)J.event_ms[i];
        v[2 + 4 * n + 2 * i] = (i32)(J.event_ms[i] >> 32);
    }
    memcpy(v + 1 + 6 * n, J.event_axes, sizeof(J.event_axes[0]) * (size_t)n);
    consume_input_events_locked(n);
    mg_lock_release(&J.lock);
    if (more) mg_note_once("ACL input: queued events during Java array allocation");
    return a;
}

/*
 * pollInput(): n, then (phase, id, x bits, y bits) for each, then each timestamp as two words,
 * then (vertical, horizontal) float bits for each entry (only read for EV_WHEEL). Called by the main
 * loop between messages, so this is also where a stop asked from outside
 * reaches the app: every activity is finished, on the thread they live on.
 * And where news of the battery and of the surface does.
 */
N(Native_pollInput)
{
    if (J.stop == 1 && mg_atomic_cas(&J.stop, 1, 2) == 1) {
        mg_dvm_call_static("megler/AppRunner", "finishAll", "()V", NULL, NULL);
        if (mg_dvm_pending()) return;
    }
    if (mg_battery_changes() != J.battery_changes) battery_news();
    surface_news();
    requested_activity();
    c->ret.l = take_input_events();
    mg_atomic_add(&J.stats.polls, 1);
}

/* The shell's input devices (megler_input_device), a line each: "id<TAB>kind<TAB>vendor<TAB>product<TAB>name" (android.view.InputDevice). */
N(Native_inputDevices)
{
    char *text = mg_run_input_devices();
    c->ret.l = mg_dvm_new_string(text);
    free(text);
}

/* A game controller's axes as last said (megler_gamepad_axes, MEGLER_AXIS_* order), or null where there is no such controller. */
N(Native_gamepadAxes)
{
    float axes[MEGLER_GAMEPAD_AXES];
    mg_jobj *a = NULL;
    if (mg_run_gamepad_axes_now(c->args[0].i, axes)) {
        a = mg_dvm_new_array("[F", MEGLER_GAMEPAD_AXES);
        if (a) memcpy(a->u.arr.data, axes, sizeof(axes));
    }
    c->ret.l = a;
}

/* The clipboard is the app's own until the shell has one to offer. */
N(Native_setClipboard) { J.clipboard = c->args[0].l; }
N(Native_getClipboard) { c->ret.l = J.clipboard; }

/* The battery as the core has it (mg_battery_read, run/mg_run.h), in the order megler.Native.battery's comment gives. */
N(Native_battery)
{
    mg_battery b;
    mg_jobj *a = mg_dvm_new_array("[I", 8);
    mg_battery_read(&b);
    if (a) {
        i32 *v = (i32 *)a->u.arr.data;
        v[0] = b.level;
        v[1] = b.scale;
        v[2] = b.status;
        v[3] = b.plugged;
        v[4] = b.health;
        v[5] = b.voltage_mv;
        v[6] = b.temperature;
        v[7] = b.present ? 1 : 0;
    }
    c->ret.l = a;
}

/*
 * The microphone (megler_microphone_host): what an AudioRecord reads, out of the ring the shell pushes what it hears into
 * (ndk/mg_mic.c, which OpenSL ES's recorder reads too). When nothing comes for a second (the microphone gone), a blocking
 * read is given silence, so that the app does not hang. One recording at a time, as on Android: a second start takes the
 * microphone over. `g_mic` is the recording the last micStart began: the one micRead reads and micStop ends.
 */
static mg_lock g_mic_lock = MG_LOCK_INIT;
static u32 g_mic;

/* micStart(rate, channels): the microphone asked of the shell; true when it hears. */
N(Native_micStart)
{
    const megler_microphone_host *h = &J.config->microphone;
    int rate = c->args[0].i, channels = c->args[1].i == 2 ? 2 : 1;
    bool ok;
    if (rate < 4000 || rate > 192000) rate = 44100;
    mg_lock_acquire(&g_mic_lock);
    g_mic = mg_mic_start(h, rate, channels);
    ok = g_mic != 0;
    mg_lock_release(&g_mic_lock);
    mg_info("java: the app records at %d Hz in %d channel%s: %s", rate, channels, channels == 2 ? "s" : "",
            ok ? "the microphone hears" : h->start ? "the microphone was refused; the app reads silence" : "no microphone here; the app reads silence");
    c->ret.z = ok;
}

/* micStop(): the microphone no longer wanted. */
N(Native_micStop)
{
    (void)c;
    mg_lock_acquire(&g_mic_lock);
    mg_mic_stop(g_mic);
    g_mic = 0;
    mg_lock_release(&g_mic_lock);
}

/* audioRoute(route): where the app's sound is to go, as its AudioManager has it (megler_audio_host.route). */
N(Native_audioRoute)
{
    const megler_audio_host *h = &J.config->audio;
    int route = c->args[0].i;
    if (route < MEGLER_AUDIO_ROUTE_DEFAULT || route > MEGLER_AUDIO_ROUTE_SPEAKER) route = MEGLER_AUDIO_ROUTE_DEFAULT;
    mg_info("java: the app's sound %s", route == MEGLER_AUDIO_ROUTE_EARPIECE ? "goes to the earpiece, for a call"
                                        : route == MEGLER_AUDIO_ROUTE_SPEAKER ? "goes to the loudspeaker, for a call on speaker"
                                                                              : "goes where it always does");
    if (h->route) h->route(h->user, route);
}

/* micRead(short[] buffer, offset, count, blocking): samples heard, into the buffer; how many. */
N(Native_micRead)
{
    mg_jobj *a = c->args[0].l;
    i32 off = c->args[1].i, want = c->args[2].i;
    u32 mic;
    bool blocking = c->args[3].z != 0;
    c->ret.i = 0;
    if (!a || off < 0 || want <= 0 || (u32)off + (u32)want > a->u.arr.len) return;
    mg_lock_acquire(&g_mic_lock);
    mic = g_mic;
    mg_lock_release(&g_mic_lock);
    c->ret.i = mg_mic_read(mic, (i16 *)a->u.arr.data + off, want, blocking);
}

/* memoryLimit(), memoryInUse(): the process's limit (1 GB where the shell gives none, as sysconf has it) -- or the memory the
   flag memory-<MB> tells of (mg_mem_told), which ActivityManager says too -- and its use, in bytes. */
N(Native_memoryLimit)
{
    u64 limit = mg_mem_told();
    c->ret.j = (i64)(limit ? limit : 1024ull * 1024 * 1024);
}
N(Native_memoryInUse)
{
    u64 used = mg_mem_usage();
#if !MG_HOST_WINDOWS
    if (!used) used = mg_process_resident_bytes();
#endif
    c->ret.j = (i64)used;
}

/*
 * The phone's check of its user (megler_biometric_host), for megler.Biometrics: whether it can, and its dialog, which
 * blocks the thread megler.Biometrics asks on until the user is done; cancel closes it from another.
 */
N(Native_biometricAvailable)
{
    const megler_biometric_host *h = &J.config->biometric;
    c->ret.i = h->available ? h->available(h->user) : MEGLER_BIOMETRIC_NONE;
    mg_info("java: the phone's check of its user: %s", c->ret.i == MEGLER_BIOMETRIC_READY ? "ready" :
            c->ret.i == MEGLER_BIOMETRIC_NOT_SET_UP ? "not set up" : h->available ? "nothing on the phone checks" : "none here");
}
N(Native_biometricVerify)
{
    const megler_biometric_host *h = &J.config->biometric;
    const char *message = c->args[0].l ? text_of(c->args[0].l) : "";
    static const char *const said[] = { "verified the user", "was canceled", "is locked: too many tries", "could not check" };
    mg_info("java: the app asks the phone to check its user (\"%s\")%s", message, h->verify ? "" : ": nothing here checks");
    c->ret.i = h->verify ? h->verify(h->user, message) : MEGLER_BIOMETRIC_UNAVAILABLE;
    if (c->ret.i < 0 || c->ret.i > MEGLER_BIOMETRIC_UNAVAILABLE) c->ret.i = MEGLER_BIOMETRIC_UNAVAILABLE;
    mg_info("java: the phone's check %s", said[c->ret.i]);
}
N(Native_biometricCancel)
{
    const megler_biometric_host *h = &J.config->biometric;
    (void)c;
    if (h->cancel) h->cancel(h->user);
}

/*
 * The phone's voices (megler_speech_host), for megler.Speech, the engine every app's TextToSpeech binds.
 *
 * speechVoices(): the voices, a line each, its fields separated by tabs: id, name, language, gender (megler.h's
 * MEGLER_SPEECH_*), 1 for Windows' default voice or 0. "" when there are none, null when the shell has no speech at all.
 */
N(Native_speechVoices)
{
    const megler_speech_host *h = &J.config->speech;
    megler_speech_voice *v;
    char *text, *p;
    int n, i;
    if (!h->voices) {
        c->ret.l = NULL;
        return;
    }
    v = (megler_speech_voice *)mg_alloc(sizeof(*v) * 64);
    n = h->voices(h->user, v, 64);
    if (n < 0) n = 0;
    if (n > 64) n = 64;
    text = (char *)mg_alloc((size_t)n * (sizeof(*v) + 16) + 1);
    p = text;
    for (i = 0; i < n; i++) {
        char *field[3] = { v[i].id, v[i].name, v[i].language }, *s;
        int f;
        v[i].id[sizeof(v[i].id) - 1] = v[i].name[sizeof(v[i].name) - 1] = v[i].language[sizeof(v[i].language) - 1] = 0;
        /* (a tab or a line's end in a field would split it: none is meant there) */
        for (f = 0; f < 3; f++)
            for (s = field[f]; *s; s++)
                if (*s == '\t' || *s == '\n' || *s == '\r') *s = ' ';
        p += sprintf(p, "%s\t%s\t%s\t%d\t%d\n", v[i].id, v[i].name, v[i].language, v[i].gender, v[i].is_default ? 1 : 0);
    }
    c->ret.l = mg_dvm_new_string(text);
    free(text);
    free(v);
}

/* What speak hands over (megler_speech_sink), gathered for speechSynthesize: the samples, and each mark's number and frame. */
typedef struct speech_made {
    i16 *pcm;
    size_t samples, cap;
    int rate, channels;
    i32 *marks;
    int nmarks, capmarks;
} speech_made;

static MG_HOSTCB void speech_format(void *user, int sample_rate, int channels)
{
    speech_made *m = (speech_made *)user;
    m->rate = sample_rate;
    m->channels = channels;
}

static MG_HOSTCB void speech_audio(void *user, const int16_t *samples, int frames)
{
    speech_made *m = (speech_made *)user;
    size_t n;
    if (!samples || frames <= 0 || m->channels <= 0) return;
    n = (size_t)frames * (size_t)m->channels;
    if (m->samples + n > m->cap) {
        m->cap = (m->samples + n) * 2;
        m->pcm = (i16 *)mg_realloc(m->pcm, m->cap * sizeof(i16));
    }
    memcpy(m->pcm + m->samples, samples, n * sizeof(i16));
    m->samples += n;
}

static MG_HOSTCB void speech_mark(void *user, const char *name, long long frame)
{
    speech_made *m = (speech_made *)user;
    if (!name || !*name) return;
    if (m->nmarks >= m->capmarks) {
        m->capmarks = m->capmarks ? m->capmarks * 2 : 64;
        m->marks = (i32 *)mg_realloc(m->marks, (size_t)m->capmarks * 2 * sizeof(i32));
    }
    m->marks[2 * m->nmarks] = (i32)strtol(name, NULL, 10);
    m->marks[2 * m->nmarks + 1] = (i32)(frame < 0 ? 0 : frame > 0x7fffffff ? 0x7fffffff : frame);
    m->nmarks++;
}

/*
 * speechSynthesize(String voice, String ssml, int[] info): the SSML spoken by the voice of that id, blocking until it is all
 * made: its samples, 16-bit and interleaved, or null when it was stopped or failed. `info` is told what happened (megler.h's
 * MEGLER_SPEECH_*), the rate, the channels, how many marks came, then each mark's number and frame, as many as it holds.
 */
N(Native_speechSynthesize)
{
    const megler_speech_host *h = &J.config->speech;
    mg_jobj *info = c->args[2].l;
    speech_made m;
    megler_speech_sink sink;
    i32 *out = info && info->u.arr.len >= 4 ? (i32 *)info->u.arr.data : NULL;
    int status, i;
    c->ret.l = NULL;
    memset(&m, 0, sizeof(m));
    if (!h->speak) {
        if (out) out[0] = MEGLER_SPEECH_FAILED;
        return;
    }
    memset(&sink, 0, sizeof(sink));
    sink.user = &m;
    sink.format = speech_format;
    sink.audio = speech_audio;
    sink.mark = speech_mark;
    status = h->speak(h->user, c->args[0].l ? text_of(c->args[0].l) : NULL, text_of(c->args[1].l), &sink);
    if (status == MEGLER_SPEECH_DONE && (m.rate <= 0 || m.channels <= 0)) {
        mg_warn("java: speech: the shell said the speech was made and gave no format");
        status = MEGLER_SPEECH_FAILED;
    }
    if (out) {
        out[0] = status;
        out[1] = m.rate;
        out[2] = m.channels;
        out[3] = m.nmarks;
        for (i = 0; i < m.nmarks && 4 + 2 * i + 1 < (int)info->u.arr.len; i++) {
            out[4 + 2 * i] = m.marks[2 * i];
            out[4 + 2 * i + 1] = m.marks[2 * i + 1];
        }
    }
    if (status == MEGLER_SPEECH_DONE) {
        mg_jobj *a = mg_dvm_new_array("[S", (i32)m.samples);
        if (a && m.samples) memcpy(a->u.arr.data, m.pcm, m.samples * sizeof(i16));
        c->ret.l = a;
    }
    free(m.pcm);
    free(m.marks);
}

/* speechStop(): the synthesis that runs on another thread ends now (megler_speech_host.stop). */
N(Native_speechStop)
{
    const megler_speech_host *h = &J.config->speech;
    (void)c;
    if (h->stop) h->stop(h->user);
}

/* cellular(): the SIM as the core has it (mg_cellular_read): "1" or "0" for a SIM ready, the operator's name, MCC and MNC,
   the network's type and "1" or "0" for roaming, separated by tabs. */
N(Native_cellular)
{
    mg_cellular s;
    char *line;
    mg_cellular_read(&s);
    line = mg_sprintf("%d\t%s\t%s\t%d\t%d", s.sim_ready ? 1 : 0, s.operator_name, s.mcc_mnc, s.network_type, s.roaming ? 1 : 0);
    c->ret.l = mg_dvm_new_string(line);
    free(line);
}

N(Native_batteryTechnology)
{
    mg_battery b;
    mg_battery_read(&b);
    c->ret.l = mg_dvm_new_string(b.technology);
}

/*
 * How much of each edge of the surface the phone's bars cover (megler_set_insets), kept apart from J, which a start clears:
 * the shell may say it before the app runs.
 */
static volatile i32 g_bar_insets[4];

N(Native_insets)
{
    /* Left, top, right, bottom of the screen the app must keep clear -- what the phone's bars cover -- and what the keyboard covers of its bottom. */
    mg_jobj *a = mg_dvm_new_array("[I", 5);
    int i;
    if (a) {
        for (i = 0; i < 4; i++) ((i32 *)a->u.arr.data)[i] = g_bar_insets[i];
        ((i32 *)a->u.arr.data)[4] = J.keyboard_height;
    }
    c->ret.l = a;
}

/* systemBars(bars): the bars the app's window wants hidden, and whether its status bar is light (megler.h, megler_system_bars_host). */
N(Native_systemBars)
{
    const megler_system_bars_host *b = &J.config->bars;
    if (b->wanted) b->wanted(b->user, c->args[0].i & (MEGLER_BAR_STATUS | MEGLER_BAR_NAVIGATION | MEGLER_BAR_LIGHT_STATUS));
}

/* ----------------------------------------------------------- the keyboard */

/*
 * The shell's keyboard asked for, for the field being edited. Android's two words about the field are turned into the
 * shell's three (megler.h): what is typed there, more about it (and `more`, MEGLER_KEYBOARD_F_AGAIN or 0), and what Enter
 * does. Called on the app's main thread; the shell's function returns at once.
 */
static void keyboard_show(i32 type, i32 ime, int more)
{
    const megler_keyboard_host *k = &J.config->keyboard;
    int cls = type & 0xF, variation = type & 0xFF0, action = ime & 0xFF, kind, flags = more, enter;
    if (cls == 2) {
        /* TYPE_CLASS_NUMBER; its variation 0x10 is a PIN. */
        kind = variation == 0x10 ? MEGLER_KEYBOARD_NUMBER_PASSWORD : MEGLER_KEYBOARD_NUMBER;
        if (type & 0x1000) flags |= MEGLER_KEYBOARD_F_SIGNED;
        if (type & 0x2000) flags |= MEGLER_KEYBOARD_F_DECIMAL;
    } else if (cls == 3) {
        kind = MEGLER_KEYBOARD_PHONE;
    } else if (cls == 4) {
        kind = MEGLER_KEYBOARD_DATETIME;
    } else {
        /* TYPE_CLASS_TEXT: passwords (0x80, visible 0x90, web 0xE0), e-mail addresses (0x20, web 0xD0), URIs (0x10). */
        kind = variation == 0x80 || variation == 0x90 || variation == 0xE0 ? MEGLER_KEYBOARD_PASSWORD
               : variation == 0x20 || variation == 0xD0 ? MEGLER_KEYBOARD_EMAIL : variation == 0x10 ? MEGLER_KEYBOARD_URL : MEGLER_KEYBOARD_TEXT;
        if (type & 0x20000) flags |= MEGLER_KEYBOARD_F_MULTILINE;
        if (type & 0x80000) flags |= MEGLER_KEYBOARD_F_NO_SUGGESTIONS;
        if (type & 0x4000) flags |= MEGLER_KEYBOARD_F_CAP_SENTENCES;
        if (type & 0x2000) flags |= MEGLER_KEYBOARD_F_CAP_WORDS;
        if (type & 0x1000) flags |= MEGLER_KEYBOARD_F_CAP_ALL;
    }
    /*
     * What Enter does. IME_FLAG_NO_ENTER_ACTION (0x40000000) is the field saying that Enter is no action there but a new
     * line; a TextView of several lines sets it, on Android and in this framework. Otherwise Enter is the editor's action.
     */
    if (ime & 0x40000000) enter = MEGLER_ENTER_NEWLINE;
    else enter = action == 2 ? MEGLER_ENTER_GO : action == 3 ? MEGLER_ENTER_SEARCH : action == 4 ? MEGLER_ENTER_SEND : action == 5 ? MEGLER_ENTER_NEXT : action == 7 ? MEGLER_ENTER_PREVIOUS : MEGLER_ENTER_DONE;
    mg_atomic_xchg(&J.enter_newline, enter == MEGLER_ENTER_NEWLINE);
    if (k->show) k->show(k->user, kind, flags, enter);
    else mg_note_once("java: the app asked for the keyboard, and the shell gave the layer none to ask (megler_run_config.keyboard)");
}

/*
 * showKeyboard(show, inputType, imeOptions): the framework wants the shell's keyboard for the field being edited -- a field
 * to begin afresh in -- or wants it gone.
 */
N(Native_showKeyboard)
{
    const megler_keyboard_host *k = &J.config->keyboard;
    if (!c->args[0].z) {
        if (k->hide) k->hide(k->user);
        return;
    }
    keyboard_show(c->args[1].i, c->args[2].i, 0);
}

/*
 * showKeyboardAgain(inputType, imeOptions): the framework wants the keyboard for the field it last asked it for, once
 * more, the field's text and cursor as the keyboard left them (megler.InputMethods.ask decides that): the shell is told so
 * (MEGLER_KEYBOARD_F_AGAIN), and leaves its keyboard what it is composing.
 */
N(Native_showKeyboardAgain)
{
    keyboard_show(c->args[0].i, c->args[1].i, MEGLER_KEYBOARD_F_AGAIN);
}

/* pollText(): the oldest thing the keyboard sent, as a String[1], or null. Asked once for each EV_TEXT event. */
N(Native_pollText)
{
    char *item = NULL;
    mg_jobj *a;
    mg_lock_acquire(&J.lock);
    if (J.ntext) {
        item = J.text[0];
        memmove(&J.text[0], &J.text[1], sizeof(char *) * (size_t)--J.ntext);
    }
    mg_lock_release(&J.lock);
    c->ret.l = NULL;
    if (!item) return;
    a = mg_dvm_new_array("[Ljava/lang/String;", 1);
    if (a) mg_dvm_ref_store(&a->u.oarr.v[0], mg_dvm_new_string(item));
    free(item);
    c->ret.l = a;
}

N(Native_pollUiText)
{
    int slot = c->args[0].i;
    char *payload = NULL;
    if (slot >= 0 && slot < 64) {
        mg_lock_acquire(&J.lock);
        payload = J.ui_text[slot];
        J.ui_text[slot] = NULL;
        mg_lock_release(&J.lock);
    }
    c->ret.l = payload ? mg_dvm_new_string(payload) : NULL;
    free(payload);
}

/* pollPhone(): the oldest of the phone's messages and calls the app has not taken (J.phone), as a String[1], or null. */
N(Native_pollPhone)
{
    char *item = NULL;
    mg_jobj *a;
    mg_lock_acquire(&J.lock);
    if (J.nphone) {
        item = J.phone[0];
        memmove(&J.phone[0], &J.phone[1], sizeof(char *) * (size_t)--J.nphone);
    }
    mg_lock_release(&J.lock);
    c->ret.l = NULL;
    if (!item) return;
    a = mg_dvm_new_array("[Ljava/lang/String;", 1);
    if (a) mg_dvm_ref_store(&a->u.oarr.v[0], mg_dvm_new_string(item));
    free(item);
    c->ret.l = a;
}

/* mediaSessionState(state, actions): the app's active media session's PlaybackState (megler.h, megler_media_session_host). */
N(Native_mediaSessionState)
{
    const megler_media_session_host *m = &J.config->media_session;
    if (m->state) m->state(m->user, (int)c->args[0].i, (long long)c->args[1].j);
}

/* mediaSessionMetadata(title, artist, album, art, artWidth, artHeight): what that session says it plays; art is ARGB, or null. */
N(Native_mediaSessionMetadata)
{
    const megler_media_session_host *m = &J.config->media_session;
    mg_jobj *art = c->args[3].l;
    i32 w = c->args[4].i, h = c->args[5].i;
    const uint32_t *px = NULL;
    if (!m->metadata) return;
    if (art && art->kind == MG_J_PRIM_ARRAY && art->u.arr.etype == 'I' && w > 0 && h > 0 && w <= 256 && h <= 256 &&
        art->u.arr.len >= (u32)(w * h))
        px = (const uint32_t *)art->u.arr.data;
    m->metadata(m->user, c->args[0].l ? text_of(c->args[0].l) : NULL, c->args[1].l ? text_of(c->args[1].l) : NULL,
                c->args[2].l ? text_of(c->args[2].l) : NULL, px, px ? w : 0, px ? h : 0);
}

/* The phone's look as the shell told it (megler_set_theme). paletteTone(seed, palette, tone). */
N(Native_nightMode) { c->ret.z = g_theme_night != 0; }
N(Native_nativeUiEnabled) { c->ret.z = g_native_ui_disabled == 0; }
N(Native_accentColor) { c->ret.i = g_theme_accent; }
N(Native_themeBackgroundColor) { c->ret.i = g_theme_background; }
N(Native_materialYouColors)
{
    uint32_t colors[2 * MEGLER_MATERIAL_COLOR_COUNT];
    mg_lock_acquire(&g_material_colors_lock);
    bool ready = g_material_colors_ready;
    if (ready) memcpy(colors, g_material_colors, sizeof(colors));
    mg_lock_release(&g_material_colors_lock);
    c->ret.l = NULL;
    if (!ready) return;
    mg_jobj *a = mg_dvm_new_array("[I", 2 * MEGLER_MATERIAL_COLOR_COUNT);
    if (!a) return;
    memcpy(a->u.arr.data, colors, sizeof(colors));
    c->ret.l = a;
}
N(Native_paletteTone) { c->ret.i = (i32)megler_palette_tone((uint32_t)c->args[0].i, (int)c->args[1].i, (int)c->args[2].i); }

/* share(text), openUrl(uri): to the shell (megler_system_host); said in the log either way. */
N(Native_share)
{
    const megler_system_host *s = &J.config->system;
    mg_info("java: the app shares \"%s\"%s", text_of(c->args[0].l), s->share_text ? "" : " (nothing here to share it with)");
    if (s->share_text) s->share_text(s->user, text_of(c->args[0].l), NULL);
}
N(Native_openUrl)
{
    const megler_system_host *s = &J.config->system;
    mg_info("java: the app requested a system link handler%s", s->open_url ? "" : " (none configured)");
    if (s->open_url) s->open_url(s->user, text_of(c->args[0].l));
}

N(Native_imageViewerAvailable)
{
    c->ret.z = J.config->system.open_image != NULL;
}

N(Native_openImage)
{
    const megler_system_host *s = &J.config->system;
    char *host = c->args[1].l ? mg_fs_host_path(text_of(c->args[1].l)) : NULL;
    const char *mime = c->args[2].l ? text_of(c->args[2].l) : NULL;
    c->ret.z = host && mime && s->open_image &&
        s->open_image(s->user, (unsigned)c->args[0].i, host, mime);
    if (!c->ret.z) mg_info("java: native image viewer request was not accepted");
    free(host);
}

/* installApk(path, name): an APK (or a folder of one app's APKs) the app wants installed, by its path in the app's files; true when the shell took it. */
N(Native_installApk)
{
    const megler_system_host *s = &J.config->system;
    const char *guest = text_of(c->args[0].l), *name = text_of(c->args[1].l);
    char *host = mg_fs_host_path(guest);
    c->ret.z = false;
    mg_info("java: the app asks to install %s (%s)%s", name, host ? host : guest, s->install_apk ? "" : ": nothing here to install it with");
    if (host && s->install_apk) c->ret.z = s->install_apk(s->user, host, name);
    free(host);
}

/* launchApp(package, activity): another app the phone has, started; true when the shell started it. */
N(Native_launchApp)
{
    const megler_system_host *s = &J.config->system;
    const char *package = text_of(c->args[0].l);
    const char *activity = c->args[1].l ? text_of(c->args[1].l) : NULL;
    mg_info("java: the app starts %s%s%s%s", package, activity ? "/" : "", activity ? activity : "", s->launch_app ? "" : " (nothing here to start it)");
    c->ret.z = s->launch_app ? s->launch_app(s->user, package, activity && activity[0] ? activity : NULL) : false;
}

N(Native_requestedActivity)
{
    char name[200];
    c->ret.l = NULL;
    if (!g_activity_requested || mg_atomic_cas(&g_activity_requested, 1, 0) != 1) return;
    mg_lock_acquire(&g_requested_lock);
    mg_strlcpy(name, g_requested_activity, sizeof(name));
    mg_lock_release(&g_requested_lock);
    c->ret.l = mg_dvm_new_string(name);
}

/* uninstallApp(package): another app the phone has, to uninstall; true when the shell asks the user (megler_system_host). */
N(Native_uninstallApp)
{
    const megler_system_host *s = &J.config->system;
    const char *package = text_of(c->args[0].l);
    mg_info("java: the app asks to uninstall %s%s", package, s->uninstall_app ? "" : " (nothing here to uninstall it with)");
    c->ret.z = s->uninstall_app ? s->uninstall_app(s->user, package) : false;
}

/*
 * permission(group, ask): whether the app may have what a dangerous permission group guards, MEGLER_PERMISSION_*, as the shell
 * keeps it (megler_system_host.permission); with `ask`, the user asked first, this thread waiting (megler.Permissions asks
 * on a thread of its own). A shell without it grants every group. What was asked, and the answer, is said in the log.
 */
N(Native_permission)
{
    static const char *const said[] = { "undecided", "granted", "denied", "denied for good" };
    const megler_system_host *s = &J.config->system;
    const char *group = text_of(c->args[0].l);
    bool ask = c->args[1].i != 0;
    int answer = s->permission ? s->permission(s->user, group, ask) : MEGLER_PERMISSION_GRANTED;
    if (answer < MEGLER_PERMISSION_UNDECIDED || answer > MEGLER_PERMISSION_DENIED_FIXED) answer = MEGLER_PERMISSION_UNDECIDED;
    if (ask) mg_info("java: the app asks for the permission group %s: %s%s", group, said[answer], s->permission ? "" : " (nothing here asks the user)");
    c->ret.i = answer;
}

N(Native_notification)
{
    const megler_notification_host *host = &J.config->notifications;
    c->ret.z = host->send && host->send(host->user, c->args[0].i, J.package,
        c->args[1].l ? text_of(c->args[1].l) : NULL, c->args[2].i,
        c->args[3].l ? text_of(c->args[3].l) : NULL,
        c->args[4].l ? text_of(c->args[4].l) : NULL);
}

static void notification_detailed(mg_jcall *c, bool classified)
{
    const megler_notification_host *host = &J.config->notifications;
    const char *tag = c->args[0].l ? text_of(c->args[0].l) : NULL;
    const char *title = c->args[2].l ? text_of(c->args[2].l) : NULL;
    const char *body = c->args[3].l ? text_of(c->args[3].l) : NULL;
    if (host->send_detailed)
        c->ret.z = host->send_detailed(host->user, J.package, tag, c->args[1].i, title, body,
                                       c->args[4].i, c->args[5].i, c->args[6].i, c->args[7].i != 0,
                                       classified ? c->args[8].i : -1,
                                       classified && c->args[9].i != 0);
    else
        c->ret.z = host->send && host->send(host->user, MEGLER_NOTIFICATION_POST, J.package,
                                             tag, c->args[1].i, title, body);
}

N(Native_notificationDetailed) { notification_detailed(c, false); }
N(Native_notificationClassified) { notification_detailed(c, true); }
N(Native_notificationVisible)
{
    const megler_notification_host *host = &J.config->notifications;
    if (!host->send_visible) { notification_detailed(c, true); return; }
    c->ret.z = host->send_visible(host->user, J.package,
        c->args[0].l ? text_of(c->args[0].l) : NULL, c->args[1].i,
        c->args[2].l ? text_of(c->args[2].l) : NULL,
        c->args[3].l ? text_of(c->args[3].l) : NULL,
        c->args[4].i, c->args[5].i, c->args[6].i, c->args[7].i != 0,
        c->args[8].i, c->args[9].i != 0, c->args[10].i);
}
/* What a file's name says of it in the log: its extension alone (".jpg"), never the name the user gave it. */
static const char *extension_of(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot && dot[1] && strlen(dot) <= 8 && !strchr(dot, ' ') ? dot : "(no extension)";
}

/*
 * pick(id, kind, types, multiple, max, folder, durationS, quality, start): the phone's picker of files or its camera, for
 * megler.Pickers (megler_system_host.pick, megler_pick_request): `folder` is the request's folder as the app sees it, which
 * the shell is given as a host path. True when the shell will answer (megler_pick_done); false when it will not, or there
 * is nothing here that picks -- the app hears RESULT_CANCELED then. What was asked is said in the log; no name of a file.
 */
N(Native_uiRequest)
{
    int operation = c->args[0].i;
    int id = c->args[1].i;
    const char *payload = c->args[2].l ? text_of(c->args[2].l) : "";
    c->ret.z = false;
    if (id <= 0 || operation < MEGLER_UI_OPEN || operation > MEGLER_UI_WEBVIEW_CLOSE) return;
    if (operation >= MEGLER_UI_WEBVIEW_OPEN && operation != MEGLER_UI_WEBVIEW_CLOSE &&
        (!g_webview_available || !payload || strlen(payload) > MEGLER_UI_MAX_PAYLOAD_BYTES)) return;
    if (operation == MEGLER_UI_WEBVIEW_CLOSE) webview_profile_reply(id, -1);
    mg_lock_acquire(&g_ui_host_lock);
    if (g_ui_host_request)
        c->ret.z = g_ui_host_request(g_ui_host_user, operation, id, payload);
    else if (operation == MEGLER_UI_CLOSE || operation == MEGLER_UI_APPBAR_CLOSE || operation == MEGLER_UI_WEBVIEW_CLOSE)
        c->ret.z = true;
    mg_lock_release(&g_ui_host_lock);
}

N(Native_webViewAvailable) { c->ret.z = g_webview_available != 0; }
N(Native_webViewEngineVersion) {
    c->ret.l = g_webview_engine_version[0] ? mg_dvm_new_string(g_webview_engine_version) : NULL;
}

N(Native_webViewProfile)
{
    webview_profile_read read = {c->args[0].i, -1, false, NULL};
    bool sent = false;
    c->ret.i = -1;
    if (read.id <= 0 || !g_webview_available || J.ended) return;
    mg_lock_acquire(&g_profile_lock);
    read.next = g_profile_reads;
    g_profile_reads = &read;
    mg_lock_release(&g_profile_lock);
    mg_lock_acquire(&g_ui_host_lock);
    if (g_ui_host_request)
        sent = g_ui_host_request(g_ui_host_user, MEGLER_UI_WEBVIEW_UPDATE, read.id, "{\"action\":\"readProfile\"}");
    mg_lock_release(&g_ui_host_lock);
    mg_lock_acquire(&g_profile_lock);
    const u64 until = mg_time_monotonic_ns() + 1500000000ull;
    while (sent && !read.done) {
        const u64 now = mg_time_monotonic_ns();
        if (now >= until || !mg_cond_wait_ns(&g_profile_changed, &g_profile_lock, until - now)) break;
    }
    webview_profile_read **link = &g_profile_reads;
    while (*link != &read) link = &(*link)->next;
    *link = read.next;
    c->ret.i = read.flags;
    mg_lock_release(&g_profile_lock);
    if (c->ret.i < 0) mg_warn("java: Native WebView: system profile unavailable");
}

static char *webview_profile_request_sync(const char *payload, unsigned timeout_ms)
{
    webview_profile_request request = {0, false, NULL, NULL};
    bool sent = false;
    if (!g_webview_available || J.ended || !payload || !payload[0]
            || strlen(payload) > MEGLER_UI_MAX_PAYLOAD_BYTES) return NULL;
    mg_lock_acquire(&g_profile_lock);
    int count = 0;
    for (webview_profile_request *r = g_webview_requests; r; r = r->next) ++count;
    if (count >= 16) {
        mg_lock_release(&g_profile_lock);
        mg_warn("java: Native WebView: profile request queue is full");
        return NULL;
    }
    bool used;
    do {
        g_webview_request_serial = g_webview_request_serial >= 0x7fffffffu ? 1 : g_webview_request_serial + 1;
        request.id = (int)g_webview_request_serial;
        used = false;
        for (webview_profile_request *r = g_webview_requests; r; r = r->next)
            if (r->id == request.id) used = true;
    } while (used);
    request.next = g_webview_requests;
    g_webview_requests = &request;
    mg_lock_release(&g_profile_lock);
    mg_lock_acquire(&g_ui_host_lock);
    if (g_ui_host_request)
        sent = g_ui_host_request(g_ui_host_user, MEGLER_UI_WEBVIEW_PROFILE_REQUEST, request.id, payload);
    mg_lock_release(&g_ui_host_lock);
    mg_lock_acquire(&g_profile_lock);
    const u64 until = mg_time_monotonic_ns() + (u64)timeout_ms * 1000000ull;
    while (sent && !request.done) {
        const u64 now = mg_time_monotonic_ns();
        if (now >= until || !mg_cond_wait_ns(&g_profile_changed, &g_profile_lock, until - now)) break;
    }
    webview_profile_request **link = &g_webview_requests;
    while (*link != &request) link = &(*link)->next;
    *link = request.next;
    mg_lock_release(&g_profile_lock);
    if (!request.reply) mg_warn("java: Native WebView: profile request failed or timed out");
    return request.reply;
}

N(Native_webViewProfileRequest)
{
    const char *payload = c->args[0].l ? text_of(c->args[0].l) : NULL;
    char *reply = webview_profile_request_sync(payload, 5000);
    c->ret.l = reply ? mg_dvm_new_string(reply) : NULL;
    free(reply);
}

/* webViewWaitCall(timeoutMs): the oldest page call (megler_webview_call) as "id\nrequest", or null after timeoutMs. */
N(Native_webViewWaitCall)
{
    int timeout_ms = c->args[0].i, slot, best = -1;
    char *request = NULL, *text;
    i32 id = 0;
    u64 until = mg_time_monotonic_ns() + (u64)(timeout_ms < 0 ? 0 : timeout_ms > 5000 ? 5000 : timeout_ms) * 1000000ull;
    c->ret.l = NULL;
    mg_lock_acquire(&WV.lock);
    for (;;) {
        u64 now;
        for (slot = 0; slot < WV_CALLS; ++slot)
            if (WV.call[slot].state == WV_QUEUED && (best < 0 || WV.call[slot].id < WV.call[best].id)) best = slot;
        if (best >= 0) break;
        now = mg_time_monotonic_ns();
        if (now >= until) break;
        mg_cond_wait_ns(&WV.more, &WV.lock, until - now);
    }
    if (best >= 0) {
        id = WV.call[best].id;
        request = WV.call[best].request;
        WV.call[best].request = NULL;
        WV.call[best].state = WV_TAKEN;
    }
    mg_lock_release(&WV.lock);
    if (!request) return;
    text = mg_sprintf("%d\n%s", (int)id, request);
    free(request);
    if (text) c->ret.l = mg_dvm_new_string(text);
    free(text);
}

/* webViewReplyCall(id, reply): the app's JSON answer to page call `id`. */
N(Native_webViewReplyCall)
{
    i32 id = c->args[0].i;
    char *reply = mg_strdup(c->args[1].l ? text_of(c->args[1].l) : "null");
    int slot;
    mg_lock_acquire(&WV.lock);
    for (slot = 0; slot < WV_CALLS; ++slot) {
        if (WV.call[slot].id != id) continue;
        if (WV.call[slot].state == WV_TAKEN && reply) {
            WV.call[slot].reply = reply;
            WV.call[slot].state = WV_ANSWERED;
            reply = NULL;
            mg_cond_broadcast(&WV.done);
        } else if (WV.call[slot].state == WV_ABANDONED) {
            WV.call[slot].state = WV_FREE;
        }
        break;
    }
    mg_lock_release(&WV.lock);
    free(reply);
}

N(Native_pick)
{
    static const char *const kinds[] = { "files", "a photo", "a video" };
    const megler_system_host *s = &J.config->system;
    megler_pick_request r;
    char *host, *types, more[64] = "";
    size_t i;
    bool ok = false;
    memset(&r, 0, sizeof(r));
    r.id = (unsigned)c->args[0].i;
    r.kind = c->args[1].i >= MEGLER_PICK_FILES && c->args[1].i <= MEGLER_PICK_VIDEO ? c->args[1].i : MEGLER_PICK_FILES;
    r.types = c->args[2].l ? text_of(c->args[2].l) : "";
    r.multiple = c->args[3].i != 0;
    r.max = c->args[4].i > 0 ? c->args[4].i : 0;
    host = c->args[5].l ? mg_fs_host_path(text_of(c->args[5].l)) : NULL;
    r.folder = host ? host : "";
    r.duration_s = c->args[6].i > 0 ? c->args[6].i : 0;
    r.quality = c->args[7].i >= 0 && c->args[7].i <= 1 ? c->args[7].i : -1;
    r.start = c->args[8].i >= MEGLER_PICK_START_DOCUMENTS && c->args[8].i <= MEGLER_PICK_START_MUSIC ? c->args[8].i : MEGLER_PICK_START_DOCUMENTS;
    /* (The types on one line, for the log.) */
    types = mg_strdup(r.types[0] ? r.types : "any type");
    for (i = 0; types[i]; i++)
        if (types[i] == '\n') types[i] = types[i + 1] ? ' ' : 0;
    if (host && s->pick) ok = s->pick(s->user, &r);
    if (r.kind == MEGLER_PICK_FILES) {
        if (r.multiple && r.max) snprintf(more, sizeof(more), ", at most %d", r.max);
        mg_info("java: the app asks for the phone's picker (request %u): %s of %s%s%s", r.id, r.multiple ? "several files" : "a file", types, more,
                ok ? "" : s->pick ? ": the shell will not show one" : ": nothing here picks files");
    } else {
        if (r.duration_s) snprintf(more, sizeof(more), ", at most %d s", r.duration_s);
        mg_info("java: the app asks for the phone's camera (request %u): %s%s%s%s", r.id, kinds[r.kind], more,
                r.quality >= 0 ? (r.quality ? ", high quality" : ", low quality") : "", ok ? "" : s->pick ? ": the shell will not show it" : ": nothing here takes them");
    }
    free(types);
    free(host);
    c->ret.z = ok;
}

/* pickAnswer(id): the shell's answer to request `id` -- { status, the files' names... } -- taken from the queue; null while there is none. */
N(Native_pickAnswer)
{
    char *item = NULL, *at, *end;
    char head[24];
    size_t hlen;
    int i, n = 0;
    mg_jobj *a;
    snprintf(head, sizeof(head), "%u\n", (unsigned)c->args[0].i);
    hlen = strlen(head);
    c->ret.l = NULL;
    mg_lock_acquire(&J.lock);
    for (i = 0; i < J.npicked; i++)
        if (!strncmp(J.picked[i], head, hlen)) {
            item = J.picked[i];
            memmove(&J.picked[i], &J.picked[i + 1], sizeof(char *) * (size_t)(J.npicked - i - 1));
            J.npicked--;
            break;
        }
    mg_lock_release(&J.lock);
    if (!item) return;
    for (at = item + hlen; *at; at++)
        if (*at == '\n') n++;
    a = mg_dvm_new_array("[Ljava/lang/String;", n);
    for (i = 0, at = item + hlen; a && i < n && (end = strchr(at, '\n')) != NULL; i++, at = end + 1) {
        *end = 0;
        mg_dvm_ref_store(&a->u.oarr.v[i], mg_dvm_new_string(at));
    }
    free(item);
    c->ret.l = a;
}

/* appsList(): apps.txt of the apps the phone has (megler_run_config.apps_dir), or null when there is none. */
N(Native_appsList)
{
    char *path, *text;
    size_t size = 0;
    c->ret.l = NULL;
    if (!J.config->apps_dir) return;
    path = mg_sprintf("%s/apps.txt", J.config->apps_dir);
    text = (char *)mg_file_read_all(path, &size);
    free(path);
    if (!text) return;
    text = (char *)realloc(text, size + 1);
    if (!text) return;
    text[size] = 0;
    c->ret.l = mg_dvm_new_string(text);
    free(text);
}

/* An Android package's name, which has letters, digits, '.' and '_' only: nothing that leaves the apps folder. */
static bool apps_package_ok(const char *package)
{
    const char *p;
    if (!J.config->apps_dir || !package[0] || package[0] == '.') return false;
    for (p = package; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '.' || *p == '_')) return false;
    return true;
}

/* A file of the apps folder, `path` (freed here), as bytes; null when there is none. */
static mg_jobj *apps_file(char *path)
{
    size_t size = 0;
    u8 *bytes = mg_file_read_all(path, &size);
    mg_jobj *o = bytes ? bytes_of(bytes, size) : NULL;
    free(bytes);
    free(path);
    return o;
}

/* appIcon(package): that app's icon, a PNG, from the same folder; null when there is none. */
N(Native_appIcon)
{
    const char *package = text_of(c->args[0].l);
    c->ret.l = apps_package_ok(package) ? apps_file(mg_sprintf("%s/%s.png", J.config->apps_dir, package)) : NULL;
}

/* appActivities(package): that app's activities as the shell described them (megler_apk_describe_activities), the bytes of
   <package>/activities.json in the same folder; null when there are none. */
N(Native_appActivities)
{
    const char *package = text_of(c->args[0].l);
    c->ret.l = apps_package_ok(package) ? apps_file(mg_sprintf("%s/%s/activities.json", J.config->apps_dir, package)) : NULL;
}

N(Native_appServices)
{
    const char *package = text_of(c->args[0].l);
    c->ret.l = apps_package_ok(package) ? apps_file(mg_sprintf("%s/%s/services.json", J.config->apps_dir, package)) : NULL;
}

/* appResIcon(package, id): the picture of that app's icon resource `id`, a PNG, from <package>/ in the same folder; null when
   there is none. */
N(Native_appResIcon)
{
    const char *package = text_of(c->args[0].l);
    c->ret.l = apps_package_ok(package) ? apps_file(mg_sprintf("%s/%s/%08x.png", J.config->apps_dir, package, (unsigned)c->args[1].i)) : NULL;
}

/* appInstall(name): what Megler last wrote of the APK the app handed it under `name` (megler.Installs: <package>.apk or
   <package>.apks), the bytes of installs/<name>.txt in the same folder; null when it has written nothing. */
N(Native_appInstall)
{
    const char *name = text_of(c->args[0].l);
    c->ret.l = apps_package_ok(name) ? apps_file(mg_sprintf("%s/installs/%s.txt", J.config->apps_dir, name)) : NULL;
}
/*
 * setOrientation(requested): how the activity in front wants the screen held, Android's SCREEN_ORIENTATION_* (megler.AppRunner
 * says it as activities come and go and as one calls setRequestedOrientation, "behind" already resolved), to the shell
 * (megler_display_host.orientation) when it changes. The shell turns the screen or gives the app another surface, which
 * comes back as megler_set_surface.
 */
N(Native_setOrientation)
{
    const megler_display_host *d = &J.config->display;
    int requested = c->args[0].i;
    if (mg_atomic_xchg(&J.orientation, requested) == requested) return;
    mg_info("java: the app asks for the screen held %d (Android's SCREEN_ORIENTATION_*)%s", requested,
            d->orientation ? "" : "; the shell takes no such request, and the screen stays as it is");
    if (d->orientation) d->orientation(d->user, requested);
}

/*
 * exit(): the framework calls it when the last activity is gone. The main
 * loop is told to end, and megler.AppRunner.run returns to main_thread below.
 */
/*
 * thrownInService(Throwable t), asked on the thread that threw it (an uncaught exception's handler runs there): the class scope
 * of the service the thread is one of (megler.ServiceClassLoader: Google Play services' code hosted here), else 0. The thread
 * is the service's when the outermost frame of code of an app's own or of a service's -- not of the boot class path's, which
 * every thread starts in -- is the service's: a worker of a pool GmsCore made runs GmsCore's task under the platform's frames.
 * Once the exception's frames have been made StackTraceElements (a handler before printed them), libcore keeps no backtrace:
 * then whose code started the thread says (mg_dvm_thread.owner_scope). Its uncaught exceptions are its process's on Android.
 */
N(Native_thrownInService)
{
    mg_jobj *e = c->args[0].l, *trace;
    const i64 *v;
    i32 n, i;
    c->ret.i = mg_dvm_self()->owner_scope;
    if (!e || !g_dvm.f_backtrace || !mg_dvm_is_instance(e, g_dvm.c_throwable)) return;
    trace = mg_dvm_slots(e)[g_dvm.f_backtrace->slot].l;
    if (!trace || trace->kind != MG_J_PRIM_ARRAY || trace->u.arr.etype != 'J') return;
    v = (const i64 *)trace->u.arr.data;
    n = (i32)(trace->u.arr.len / 2);
    for (i = n - 1; i >= 0; i--) {
        const mg_dvm_method *m = (const mg_dvm_method *)(mg_addr)v[2 * i];
        if (!m || !m->cls) continue;
        if (m->cls->scope > 0) { c->ret.i = mg_dvm_scope_root(m->cls->scope); return; }
        if (mg_dvm_class_is_app(m->cls)) { c->ret.i = 0; return; }
    }
}

/* threadNice(int): Process.setThreadPriority for the calling thread (mg_gthread_set_nice). */
N(Native_threadNice) { mg_gthread_set_nice(mg_gthread_self(), c->args[0].i); }
N(Native_threadPriority) { c->ret.i = mg_dvm_thread_nice(c->args[0].l, c->args[1].i, c->args[2].z); }

static void back_wake(void);

N(Native_storeRestart)
{
    c->ret.i = mg_store_restart_request(J.package);
}

N(Native_exit)
{
    mg_jvalue looper;
    (void)c;
    mg_atomic_xchg(&J.exited, 1);
    /* A Back being waited for (java_back) hears of the end: an app that finishes itself a moment after its Back. */
    back_wake();
    looper.j = 0;
    if (mg_dvm_call_static("android/os/Looper", "getMainLooper", "()Landroid/os/Looper;", NULL, &looper) && looper.l) mg_dvm_call_virtual(looper.l, "quit", "()V", NULL, NULL);
}

N(Native_backgroundWorkChanged)
{
    mg_atomic_xchg(&J.background_work, c->args[0].i ? 1 : 0);
}

/*
 * The phone's Back and what the app did with it (megler_back). The shell's Back waits for the main thread's answer:
 * AppRunner.back says, once the key has been through the app, whether the app went to the back (moveTaskToBack, and
 * Android 12's Back on a task's root activity), ended its last activity, changed what it shows, or none of these; an app
 * of the last kind -- React Native's and Flutter's, whose Back goes on to JavaScript or Dart -- is given quiet_ms more to
 * go to the back from there. When it goes to the back with no Back waiting (later, or by itself), notify the registered
 * observer, or make the next Back within five seconds the system's unless a finger has touched the app since.
 */
enum { BACK_TAKEN = 0, BACK_QUIET = 1, BACK_TO_BACK = 2, BACK_ENDED = 3 };   /* AppRunner.back's answers */
static struct {
    mg_lock lock;
    mg_cond cond;
    volatile i32 ready;                /* 2 once the lock and the condition are made */
    u32 sent;                          /* the last Back sent, by number (never 0: megler_key's Back is 0) */
    u32 answered;                      /* the last one the main thread answered, and how */
    int answer;
    u32 left;                          /* the Back that was being waited for when the app went to the back */
    bool waiting;
    u64 late_ns;                       /* when the app went to the back with no Back waiting; 0: not since the last Back or touch */
    void *observer_user;
    megler_background_observer observer;
} B;

static void back_init(void)
{
    if (B.ready == 2) return;
    if (mg_atomic_cas(&B.ready, 0, 1) == 0) {
        mg_lock_init(&B.lock);
        mg_cond_init(&B.cond);
        mg_atomic_xchg(&B.ready, 2);
        return;
    }
    while (B.ready != 2) mg_thread_yield();
}

static void back_wake(void)
{
    if (B.ready != 2) return;
    mg_lock_acquire(&B.lock);
    mg_cond_broadcast(&B.cond);
    mg_lock_release(&B.lock);
}

bool megler_set_background_observer(void *user, megler_background_observer observer)
{
    bool ok;
    back_init();
    mg_lock_acquire(&B.lock);
    ok = !B.observer || B.observer_user == user;
    if (ok) {
        B.observer_user = observer ? user : NULL;
        B.observer = observer;
    }
    mg_lock_release(&B.lock);
    return ok;
}

/* Native.backDone(seq, answer): what the app did with Back number seq, as AppRunner.back found once it had been through. */
N(Native_backDone)
{
    back_init();
    mg_lock_acquire(&B.lock);
    B.answered = (u32)c->args[0].i;
    B.answer = c->args[1].i;
    mg_cond_broadcast(&B.cond);
    mg_lock_release(&B.lock);
}

/* Native.toBack(): the app went to the back (AppRunner.moveTaskToBack). */
N(Native_toBack)
{
    bool late, notified = false;
    (void)c;
    back_init();
    mg_lock_acquire(&B.lock);
    late = !B.waiting;
    if (late && B.observer) {
        B.late_ns = 0;
        B.observer(B.observer_user);
        notified = true;
    } else if (late) B.late_ns = mg_time_monotonic_ns();
    else B.left = B.sent;
    mg_cond_broadcast(&B.cond);
    mg_lock_release(&B.lock);
    if (late && !notified) mg_info("java: the app went to the back with no Back waiting: the next Back within five seconds is the system's");
}

static bool g_shared_microg_worker;
void mg_java_enable_shared_microg_worker(void) { g_shared_microg_worker = true; }
N(SharedMicrogWorker_enabled) { c->ret.i = g_shared_microg_worker ? 1 : 0; }

static const mg_jhle k_native[] = {
    { "megler/SystemThemeIcons", "read", "(Ljava/lang/String;)[B", SystemThemeIcons_read },
    { "megler/SharedMicrogWorker", "enabled", "()Z", SharedMicrogWorker_enabled },
    { "megler/Native", "log", NULL, Native_log },
    { "megler/Native", "thrownInService", NULL, Native_thrownInService },
    { "megler/Native", "readAsset", NULL, Native_readAsset },
    { "megler/Native", "listAssets", NULL, Native_listAssets },
    { "megler/Native", "assetFd", NULL, Native_assetFd },
    { "megler/Native", "assetDeflated", NULL, Native_assetDeflated },
    { "megler/Native", "assetLength", NULL, Native_assetLength },
    { "megler/Native", "readApkFile", NULL, Native_readApkFile },
    { "megler/Native", "mapApkFile", NULL, Native_mapApkFile },
    { "megler/Native", "readApkResourceTable", NULL, Native_readApkResourceTable },
    { "megler/Native", "addApk", NULL, Native_addApk },
    { "megler/Native", "listApkFiles", NULL, Native_listApkFiles },
    { "megler/Native", "apkFileFd", NULL, Native_apkFileFd },
    { "megler/Native", "apkFileLength", NULL, Native_apkFileLength },
    { "megler/Native", "apkPath", NULL, Native_apkPath },
    { "megler/Native", "splitPaths", NULL, Native_splitPaths },
    { "megler/Native", "isolatedSplitGraph", NULL, Native_isolatedSplitGraph },
    { "megler/Native", "isolatedSplitLoaded", NULL, Native_isolatedSplitLoaded },
    { "megler/Native", "splitCount", "()I", Native_splitCount },
    { "megler/Native", "gmsSplitPaths", NULL, Native_gmsSplitPaths },
    { "megler/Native", "setAppClassLoader", NULL, Native_setAppClassLoader },
    { "megler/Native", "nativeLooperPrepare", NULL, Native_looperPrepare },
    { "megler/Native", "nativeLooperPoll", NULL, Native_looperPoll },
    { "megler/Native", "dataDir", NULL, Native_dataDir },
    { "megler/Native", "systemProperty", NULL, Native_systemProperty },
    { "megler/Native", "setSystemProperty", NULL, Native_setSystemProperty },
    { "megler/Native", "externalDir", NULL, Native_externalDir },
    { "megler/Native", "battery", NULL, Native_battery },
    { "megler/Native", "batteryTechnology", NULL, Native_batteryTechnology },
    { "megler/Native", "cellular", NULL, Native_cellular },
    { "megler/Native", "micStart", NULL, Native_micStart },
    { "megler/Native", "micStop", NULL, Native_micStop },
    { "megler/Native", "micRead", NULL, Native_micRead },
    { "megler/Native", "memoryLimit", NULL, Native_memoryLimit },
    { "megler/Native", "memoryInUse", NULL, Native_memoryInUse },
    { "megler/Native", "biometricAvailable", NULL, Native_biometricAvailable },
    { "megler/Native", "biometricVerify", NULL, Native_biometricVerify },
    { "megler/Native", "biometricCancel", NULL, Native_biometricCancel },
    { "megler/Native", "speechVoices", NULL, Native_speechVoices },
    { "megler/Native", "speechSynthesize", NULL, Native_speechSynthesize },
    { "megler/Native", "speechStop", NULL, Native_speechStop },
    { "megler/Native", "audioRoute", NULL, Native_audioRoute },
    { "megler/Native", "packageName", NULL, Native_packageName },
    { "megler/Native", "lockSharedPreference", NULL, Native_lockSharedPreference },
    { "megler/Native", "gmsPackage", NULL, Native_gmsPackage },
    { "megler/Native", "companionApk", NULL, Native_companionApk },
    { "megler/Native", "screenWidth", NULL, Native_screenWidth },
    { "megler/Native", "screenHeight", NULL, Native_screenHeight },
    { "megler/Native", "density", NULL, Native_density },
    { "megler/Native", "displayRotation", NULL, Native_displayRotation },
    { "megler/Native", "setContentView", NULL, Native_nothing },
    { "megler/Native", "pollInput", NULL, Native_pollInput },
    { "megler/Native", "inputDevices", NULL, Native_inputDevices },
    { "megler/Native", "gamepadAxes", NULL, Native_gamepadAxes },
    { "megler/Native", "pollText", NULL, Native_pollText },
    { "megler/Native", "pollUiText", NULL, Native_pollUiText },
    { "megler/Native", "pollPhone", NULL, Native_pollPhone },
    { "megler/Native", "showKeyboard", NULL, Native_showKeyboard },
    { "megler/Native", "showKeyboardAgain", NULL, Native_showKeyboardAgain },
    { "megler/Native", "systemBars", NULL, Native_systemBars },
    { "megler/Native", "mediaSessionState", NULL, Native_mediaSessionState },
    { "megler/Native", "installApk", NULL, Native_installApk },
    { "megler/Native", "launchApp", NULL, Native_launchApp },
    { "megler/Native", "requestedActivity", NULL, Native_requestedActivity },
    { "megler/Native", "uninstallApp", NULL, Native_uninstallApp },
    { "megler/Native", "permission", NULL, Native_permission },
    { "megler/Native", "notification", NULL, Native_notification },
    { "megler/Native", "notificationDetailed", NULL, Native_notificationDetailed },
    { "megler/Native", "notificationClassified", NULL, Native_notificationClassified },
    { "megler/Native", "notificationVisible", NULL, Native_notificationVisible },
    { "megler/Native", "uiRequest", NULL, Native_uiRequest },
    { "megler/Native", "webViewAvailable", NULL, Native_webViewAvailable },
    { "megler/Native", "webViewEngineVersion", NULL, Native_webViewEngineVersion },
    { "megler/Native", "webViewProfile", NULL, Native_webViewProfile },
    { "megler/Native", "webViewProfileRequest", NULL, Native_webViewProfileRequest },
    { "megler/Native", "webViewWaitCall", NULL, Native_webViewWaitCall },
    { "megler/Native", "webViewReplyCall", NULL, Native_webViewReplyCall },
    { "megler/Native", "pick", NULL, Native_pick },
    { "megler/Native", "pickAnswer", NULL, Native_pickAnswer },
    { "megler/Native", "appsList", NULL, Native_appsList },
    { "megler/Native", "appIcon", NULL, Native_appIcon },
    { "megler/Native", "appActivities", NULL, Native_appActivities },
    { "megler/Native", "appServices", NULL, Native_appServices },
    { "megler/Native", "appResIcon", NULL, Native_appResIcon },
    { "megler/Native", "appInstall", NULL, Native_appInstall },
    { "megler/Native", "mediaSessionMetadata", NULL, Native_mediaSessionMetadata },
    { "megler/Native", "setClipboard", NULL, Native_setClipboard },
    { "megler/Native", "getClipboard", NULL, Native_getClipboard },
    { "megler/Native", "share", NULL, Native_share },
    { "megler/Native", "setOrientation", NULL, Native_setOrientation },
    { "megler/Native", "insets", NULL, Native_insets },
    { "megler/Native", "nightMode", NULL, Native_nightMode },
    { "megler/Native", "nativeUiEnabled", NULL, Native_nativeUiEnabled },
    { "megler/Native", "accentColor", NULL, Native_accentColor },
    { "megler/Native", "themeBackgroundColor", NULL, Native_themeBackgroundColor },
    { "megler/Native", "materialYouColors", "()[I", Native_materialYouColors },
    { "megler/Native", "paletteTone", NULL, Native_paletteTone },
    { "megler/Native", "dnsServers", NULL, Native_dnsServers },
    { "megler/Native", "vibrate", NULL, Native_nothing },
    { "megler/Native", "openUrl", NULL, Native_openUrl },
    { "megler/Native", "imageViewerAvailable", NULL, Native_imageViewerAvailable },
    { "megler/Native", "openImage", NULL, Native_openImage },
    { "megler/Native", "storeRestart", NULL, Native_storeRestart },
    { "megler/Native", "exit", NULL, Native_exit },
    { "megler/Native", "backgroundWorkChangedNative", "(Z)V", Native_backgroundWorkChanged },
    { "megler/Native", "backDone", NULL, Native_backDone },
    { "megler/Native", "toBack", NULL, Native_toBack },
    { "megler/Native", "threadNice", NULL, Native_threadNice },
    { "megler/Native", "threadPriority", "(Ljava/lang/Thread;IZ)I", Native_threadPriority },
    { "megler/Native", "uptimeNanos", NULL, Native_uptimeNanos },
    { "megler/Native", "frameMark", NULL, Native_frameMark },
    { "megler/Native", "activityFrameNative", "(IZ)V", Native_activityFrame },
    { "megler/Native", "activityFrameStepNative", "(II)V", Native_activityFrameStep },
    { "megler/Native", "mainStarted", NULL, Native_mainStarted },
    { "megler/Native", "mainWaitsForMe", NULL, Native_mainWaitsForMe },
    { "megler/Native", "mainStands", NULL, Native_mainStands },
    { "megler/Native", "presentRect", NULL, Native_presentRect },
    { "megler/Native", "checkPartial", NULL, Native_checkPartial },
    { "megler/Native", "flag", NULL, Native_flag },
    { "megler/Native", "listFolder", NULL, Native_listFolder },
    { "megler/Native", "storageThumbnail", NULL, Native_storageThumbnail },
    { "megler/Native", "askClearData", NULL, Native_askClearData },
    { "megler/Native", "askClearCache", NULL, Native_askClearCache },
    { NULL, NULL, NULL, NULL },
};

/* ------------------------------------------- what is not answered yet */

/*
 * The framework's other native classes: web views. Not written here yet. Each
 * of their methods answers zero, false or null, said once in the log for the
 * class, and the framework's own Java makes of that what an app can live with:
 * a web view an empty rectangle. (Databases, megler.Sqlite, are mg_java_sqlite.c;
 * sensors, megler.Sensors, mg_java_sensors.c; sound, megler.Audio,
 * mg_java_audio.c; the decoders behind MediaCodec, megler.MediaCodecNative,
 * mg_java_media.c; OpenGL ES and EGL, mg_java_gl.c and mg_java_gles.c, whose
 * tables are registered after this one: the entries here for their classes are
 * only for a native the framework might declare and they do not bind.)
 */
N(Absent)
{
    /* (The native method's own frame is the top one: its class is what is missing.) The callers say who wanted it. */
    static const mg_dvm_class *said[16];
    static volatile i32 nsaid;
    const mg_dvm_frame *f = mg_dvm_self()->top, *up;
    const mg_dvm_class *cls = f && f->m ? f->m->cls : NULL;
    char who[500];
    size_t k = 0;
    int n, i;
    c->ret.j = 0;
    /* Once for each class, whoever asks. (Two threads asking at the same moment may each say it.) */
    for (i = 0; i < nsaid && i < (int)MG_COUNT(said); i++)
        if (said[i] == cls) return;
    i = mg_atomic_add(&nsaid, 1) - 1;
    if (i < (int)MG_COUNT(said)) said[i] = cls;
    who[0] = 0;
    for (up = f ? f->prev : NULL, n = 0; up && n < 5 && k + 120 < sizeof(who); up = up->prev, n++)
        k += (size_t)snprintf(who + k, sizeof(who) - k, "%s%s.%s", n ? " < " : "", up->m->cls->name, up->m->name);
    mg_warn("java: %s is not there yet: its native methods answer nothing (first asked by %s)", cls ? cls->name : "a class of the framework", who[0] ? who : "the layer");
}
static const mg_jhle k_absent[] = {
    { "megler/Web", NULL, NULL, Absent },
    { "megler/EGLNative", NULL, NULL, Absent },
    { "android/opengl/GLES10", NULL, NULL, Absent },
    { "android/opengl/GLES10Ext", NULL, NULL, Absent },
    { "android/opengl/GLES11", NULL, NULL, Absent },
    { "android/opengl/GLES11Ext", NULL, NULL, Absent },
    { "android/opengl/GLES20", NULL, NULL, Absent },
    { "android/opengl/GLES30", NULL, NULL, Absent },
    { "android/opengl/GLES31", NULL, NULL, Absent },
    { "android/opengl/GLES32", NULL, NULL, Absent },
    { NULL, NULL, NULL, NULL },
};

/* ------------------------------------------------------------ the screen */

/* The time each thread has spent in present: the frame meter's. */
static MG_THREAD_LOCAL u64 t_present_ns;
/* Native.presentRect: what the next present on this thread changed, left, top, right, bottom; right 0: not said, all of it. */
static MG_THREAD_LOCAL i32 t_part[4];

N(Native_presentRect)
{
    int i;
    for (i = 0; i < 4; i++) t_part[i] = c->args[i].i;
}

/* The same, said by the render thread for a frame it is about to show (mg_java_gfx.c, Gfx.frame). */
static void present_part(const i32 part[4])
{
    int i;
    if (!part) {
        t_activity_frame_generation = 0;
        t_activity_frame_pending = false;
        memset(t_part, 0, sizeof(t_part));
        return;
    }
    for (i = 0; i < 4; i++) t_part[i] = part[i];
    t_activity_frame_pending = true;
    t_activity_frame_generation = mg_atomic_add(&g_activity_frame_generation, 0);
}

/*
 * A picture of the whole window to the shell, of which `part` (left, top, right, bottom) changed; part[2] 0: all of it.
 * The views' (present, below) and, once the app draws with EGL on a view, the window composed of the views and the GL
 * frames (mg_java_gl.c), on the main thread and on the threads that swap, one call at a time.
 */
static void show(const void *pixels, int width, int height, int stride, const i32 part[4])
{
    if (part[2] > part[0] && part[3] > part[1] && J.config->window.present_pixels_part)
        J.config->window.present_pixels_part(J.config->window.user, pixels, width, height, stride, part[0], part[1], part[2] - part[0], part[3] - part[1]);
    else if (J.config->window.present_pixels)
        J.config->window.present_pixels(J.config->window.user, pixels, width, height, stride);
}

/* Gfx.present: the window's views, drawn. The shell is handed the picture; a frame is counted either way, so that a run with no shell can be followed. */
static void present(void *user, const void *pixels, int width, int height, int stride)
{
    u64 started;
    (void)user;
    if (!pixels) return;
    started = mg_time_monotonic_ns();
    t_activity_frame_generation = t_activity_frame_pending ? mg_atomic_add(&g_activity_frame_generation, 0) : 0;
    if (!mg_java_gl_views(pixels, width, height, stride, t_part)) show(pixels, width, height, stride, t_part);
    t_activity_frame_generation = 0;
    t_activity_frame_pending = false;
    t_part[0] = t_part[1] = t_part[2] = t_part[3] = 0;
    mg_run_count_frame();
    mg_atomic_add(&J.stats.frames, 1);
    t_present_ns += mg_time_monotonic_ns() - started;
}

/*
 * Gfx.present, the window's views, shown by the shell from its own picture of the canvas that draws them, without the memory
 * (megler_gfx_host.present): what mg_java_gfx.c tries before it brings the memory up to date. Not while OpenGL frames are
 * composed under the views, which needs the views' memory; and false when the shell cannot, the memory's way then following.
 */
static bool present_canvas(void *user, void *canvas, int width, int height)
{
    u64 started;
    bool shown;
    (void)user;
    if (!J.config->gfx.present || mg_java_gl_composing()) return false;
    started = mg_time_monotonic_ns();
    mg_java_gl_views_shown();
    t_activity_frame_generation = t_activity_frame_pending ? mg_atomic_add(&g_activity_frame_generation, 0) : 0;
    if (t_part[2] > t_part[0] && t_part[3] > t_part[1])
        shown = J.config->gfx.present(J.config->gfx.user, canvas, t_part[0], t_part[1], t_part[2] - t_part[0], t_part[3] - t_part[1]);
    else
        shown = J.config->gfx.present(J.config->gfx.user, canvas, 0, 0, width, height);
    t_activity_frame_generation = 0;
    if (!shown) return false;
    t_activity_frame_pending = false;
    t_part[0] = t_part[1] = t_part[2] = t_part[3] = 0;
    mg_run_count_frame();
    mg_atomic_add(&J.stats.frames, 1);
    t_present_ns += mg_time_monotonic_ns() - started;
    return true;
}

void mg_java_get_stats(mg_java_stats *out) { *out = J.stats; }

const struct mg_zip *mg_java_apk(int number)
{
    const mg_zip *z;
    if (number < 0 || number >= MAX_APKS) return NULL;
    mg_lock_acquire(&J.lock);
    z = J.apk_open[number] ? &J.apk[number] : NULL;
    mg_lock_release(&J.lock);
    return z;
}

static bool g_check_partial;
void mg_java_check_partial(bool on) { g_check_partial = on; }
N(Native_checkPartial) { c->ret.z = g_check_partial; }

/* ------------------------------------------------------- the frame meter */

/*
 * Where the main thread's time goes while the app draws, from the core's side and in summed counters: nothing is logged per
 * call or per frame. megler.ViewRoot.doFrame (overlaid for this) calls Native.frameMark(1) as a frame begins with its measure
 * and layout, frameMark(2) as its draw traversal begins and frameMark(3, pixels drawn) as it ends. At each mark the main
 * thread's clock, its time in the shell's drawing (mg_java_gfx_host_ns), in handing pictures over (present, above), in
 * Object.wait and Thread.sleep, in native methods, allocating and waiting for monitors, and its instructions
 * (mg_dvm_thread_costs) are read, and what passed since the mark before
 * goes to the part of the frame it was spent in: between frames (input, messages, and waiting for them), measure and
 * layout, the draw traversal. A line every five seconds while the app draws; at its end the last of them and one for the
 * whole run. docs/JAVA.md ("The frame meter") says what each figure is.
 */
enum { PART_BETWEEN, PART_LAYOUT, PART_DRAW, PARTS };

typedef struct {
    u64 wall, host, present, waited, executed, native, natives, alloc, allocs, blocked, cpu;
} meter_sum;

typedef struct {
    u64 started, all_executed, object_bytes; /* at the beginning: the clock, every thread's instructions, the objects made */
    u64 collections, collecting_ns;          /* and the collector's count and time (mg_dvm_gc_totals) */
    u32 frames, drawn;
    u64 longest, redrawn;                    /* the longest frame from mark 1 to mark 3; pixels drawn */
    meter_sum part[PARTS];
} meter_window;

static struct {
    const mg_dvm_thread *thread;             /* the main thread, at its first mark; NULL: no frame yet */
    meter_sum last;                          /* the readings at the last mark (wall: the clock) */
    int part;                                /* where the time since the last mark goes */
    u64 frame_started;
    meter_window window, run;
} M;

#define METER_EVERY_NS 5000000000ull

static void meter_read(meter_sum *r)
{
    r->wall = mg_time_monotonic_ns();
    r->cpu = mg_thread_cpu_ns(NULL);
    r->host = mg_java_gfx_host_ns();
    mg_dvm_costs c;
    r->present = t_present_ns;
    mg_dvm_thread_costs(&c);
    r->executed = c.executed;
    r->waited = c.waited_ns;
    r->native = c.native_ns;
    r->natives = c.natives;
    r->alloc = c.alloc_ns;
    r->allocs = c.allocs;
    r->blocked = c.blocked_ns;
}

static void meter_start(meter_window *w, u64 now)
{
    mg_dvm_stats s;
    memset(w, 0, sizeof(*w));
    mg_dvm_get_stats(&s);
    w->started = now;
    w->all_executed = mg_dvm_executed_all();
    w->object_bytes = s.object_bytes;
    mg_dvm_gc_totals(&w->collections, &w->collecting_ns);
}

/* What has passed since the last mark, to the part it was spent in, in the window and in the run. */
static void meter_advance(const meter_sum *now)
{
    meter_window *w[2];
    int i;
    w[0] = &M.window;
    w[1] = &M.run;
    for (i = 0; i < 2; i++) {
        meter_sum *p = &w[i]->part[M.part];
        p->wall += now->wall - M.last.wall;
        p->host += now->host - M.last.host;
        p->present += now->present - M.last.present;
        p->waited += now->waited - M.last.waited;
        p->executed += now->executed - M.last.executed;
        p->native += now->native - M.last.native;
        p->natives += now->natives - M.last.natives;
        p->alloc += now->alloc - M.last.alloc;
        p->allocs += now->allocs - M.last.allocs;
        p->blocked += now->blocked - M.last.blocked;
    }
    M.last = *now;
}

static double per_frame_ms(u64 ns, u32 frames) { return frames ? (double)ns / 1e6 / frames : 0; }

/*
 * Whose a private allocation of the process is, as the core knows it (mg_host_address_census, "addresses by kind"): the Java
 * heap's arenas; an app's mapping by the library that made it, Go's runtime among them (mg_mmap_whose); a native library's
 * image; the runtime's frame stacks; the threads' stacks for system calls; or NULL, not known. A library's image is named
 * as the library, a name kept for it (the census tells owners apart by their names' pointers): on the census's thread.
 */
static struct { const mg_lib *lib; char name[80]; } g_image_names[24];
static u32 g_nimage_names;

static MG_HOSTCB const char *address_whose(const void *base, size_t size)
{
    const char *mapping;
    mg_lib *lib;
    u32 i;
    if (mg_dvm_heap_arena_at(base)) return "the Java heap's arenas";
    if ((mapping = mg_mmap_whose(base)) != NULL) return mapping;
    if ((lib = mg_ld_lib_of(base)) != NULL) {
        for (i = 0; i < g_nimage_names && g_image_names[i].lib != lib; i++) {}
        if (i == g_nimage_names) {
            if (i == MG_COUNT(g_image_names)) return "native libraries' images";
            g_image_names[i].lib = lib;
            snprintf(g_image_names[i].name, sizeof(g_image_names[i].name), "%s's image", mg_ld_lib_name(lib));
            g_nimage_names++;
        }
        return g_image_names[i].name;
    }
    if (mg_dvm_frames_in(base, size)) return "the runtime's frame stacks";
    if (mg_tls_syscall_stack_in(base, size)) return "stacks for system calls";
    return NULL;
}

/*
 * The memory's lines: what the process holds and what holds its addresses, and the JIT's work. They walk the whole address
 * space (VirtualQuery) and every thread: some 300 ms of the main thread every five seconds when the frames line said them,
 * the frame meter (Native.frameMark) 6% of Yandex Maps' main thread (package 530). Said every ten seconds by the sampler's
 * thread (hot_main), and once at the run's end.
 */
static void meter_census(void)
{
    u64 process = mg_mem_usage();
    mg_dvm_stats s;
    char mem[800];
    mg_dvm_get_stats(&s);
    mem[0] = 0;
    if (process) {
        /* And the parts of it the core can name: the Java heap's memory, the DEX files, what madvise has given back. */
        mg_dvm_heap_info hi;
        u64 dex_read = 0, dex_viewed = 0, given = 0, again = 0, anon = 0, files = 0, cached = 0;
        u32 caches = 0;
        mg_dvm_heap_stats(&hi);
        mg_dvm_dex_memory(&dex_read, &dex_viewed);
        mg_mmap_given_back(&given, &again);
        mg_mmap_usage(&anon, &files);
        /* (And what the threads that allocate fast keep of the blocks they freed, for their next: mg_libc_mem.c, "each thread's cache".) */
        mg_g_malloc_caches(&caches, &cached);
        snprintf(mem, sizeof(mem), "the process %u MB (the heap's blocks %u MB in %u arenas of 1 MB, %u given back so far, and large objects "
                 "%u MB; DEX files %u MB in memory, %u MB viewed in their APKs; native libraries %u MB; the app's malloc %u MB, and %u KB of "
                 "freed blocks in %u threads' caches; the app's mappings %u MB anonymous and %u MB of files; %u MB given back with madvise, %u MB "
                 "of it touched again)", (unsigned)(process >> 20),
                 (unsigned)(hi.reserved >> 20), (unsigned)hi.arenas, (unsigned)hi.released,
                 (unsigned)(hi.large_bytes >> 20), (unsigned)(dex_read >> 20), (unsigned)(dex_viewed >> 20), (unsigned)(mg_ld_image_bytes() >> 20),
                 (unsigned)(mg_g_malloc_bytes() >> 20), (unsigned)(cached >> 10), (unsigned)caches, (unsigned)(anon >> 20), (unsigned)(files >> 20),
                 (unsigned)(given >> 20), (unsigned)(again >> 20));
        /*
         * And the addresses: a 32-bit process has 2 GB of them, and what the next allocation needs is a stretch of them free,
         * whoever makes it. Yandex Maps ran out of them with 1.2 GB of its 2 GB of memory used, and the shell's own drawing
         * failed first (package 489); its memory line had not said so.
         */
        {
            u32 free_mb = 0, largest = 0, reserved = 0, committed = 0;
            size_t used = strlen(mem);
            if (mg_host_address_space(&free_mb, &largest, &reserved, &committed))
                snprintf(mem + used, sizeof(mem) - used, "; addresses %u MB free (the largest stretch %u), %u reserved, %u committed", (unsigned)free_mb,
                         (unsigned)largest, (unsigned)reserved, (unsigned)committed);
        }
        /* And the machine's free memory, by which the collector sizes its budget (mg_dvm_gc.c, memory_pressed). */
        {
            const u64 available = mg_mem_available();
            size_t used = strlen(mem);
            if (available) snprintf(mem + used, sizeof(mem) - used, "; the machine %u MB free", (unsigned)(available >> 20));
        }
    }
    /* Its own line, which the frames line had no room left for. */
    if (mem[0]) mg_info("java: memory: %s", mem);
    /*
     * And what holds the addresses, by kind (mg_host_address_census): of the private memory, in allocations of which sizes
     * most of it is; the threads (each with its stack, 1 MB of addresses, and the runtime's with a frame stack besides); what
     * the runtime's tables and classes take of the heap; and the graphics processor's own memory as DXGI says it. A host
     * stack is committed whole for Android code (mg_thread_whole_stack), so it is memory, not only addresses. Where the
     * memory line's parts do not add up, this says where the rest is.
     */
    if (process) {
        mg_host_address_kinds k;
        u32 gpu_used = 0, gpu_budget = 0, threads = 0, attached = 0;
        u64 frames = 0, c_reserved = 0, c_peak = 0;
        char sizes[700];
        int i, o;
        if (mg_host_address_census(&k, address_whose)) {
            sizes[0] = 0;
            /* Each size with whose its allocations are: "599 of 1024 KB (the Java heap's arenas 420, thread stacks 170, others 9)". */
            for (i = 0; i < k.nsizes; i++) {
                size_t used = strlen(sizes);
                snprintf(sizes + used, sizeof(sizes) - used, "%s%u of %u KB", i ? ", " : "", (unsigned)k.sizes[i].count, (unsigned)k.sizes[i].kb);
                for (o = 0; o < MG_ADDRESS_OWNERS && k.sizes[i].by[o].count; o++) {
                    const char *whose = k.sizes[i].by[o].whose ? k.sizes[i].by[o].whose : "others";
                    used = strlen(sizes);
                    if (k.sizes[i].by[o].count == k.sizes[i].count)
                        snprintf(sizes + used, sizeof(sizes) - used, " (%s)", whose);
                    else
                        snprintf(sizes + used, sizeof(sizes) - used, "%s%s %u", o ? ", " : " (", whose, (unsigned)k.sizes[i].by[o].count);
                }
                if (o && k.sizes[i].by[0].count != k.sizes[i].count) {
                    used = strlen(sizes);
                    snprintf(sizes + used, sizeof(sizes) - used, ")");
                }
            }
            mg_egl_gpu_memory(&gpu_used, &gpu_budget);
            mg_dvm_thread_census(&threads, &attached, &frames, &c_reserved, &c_peak);
            mg_info("java: addresses by kind: the program and its DLLs %u MB, views of files and shared memory %u MB, private memory %u MB "
                    "committed and %u reserved, the most of it in allocations of %s; threads the core started %u, the runtime's %u (%u of "
                    "them attached by native code), their frame stacks %u MB and their host stacks %u MB (the deepest used %u KB); the "
                    "runtime's tables and classes %u MB (classes %u, methods %u, fields %u, vtables %u, the DEX files' tables %u (their caches %u), names %u, those of "
                    "files not viewed yet %u); "
                    "the graphics processor's memory %u MB of %u",
                    (unsigned)k.images_mb, (unsigned)k.views_mb, (unsigned)k.private_mb, (unsigned)k.private_reserved_mb, sizes[0] ? sizes : "none",
                    (unsigned)mg_thread_live_count(), (unsigned)threads, (unsigned)attached, (unsigned)(frames >> 20), (unsigned)(c_reserved >> 20),
                    (unsigned)(c_peak >> 10), (unsigned)(s.meta_bytes >> 20), (unsigned)(s.meta_classes >> 20), (unsigned)(s.meta_methods >> 20),
                    (unsigned)(s.meta_fields >> 20), (unsigned)(s.meta_vtables >> 20), (unsigned)(s.meta_dex >> 20), (unsigned)(s.meta_dex_caches >> 20), (unsigned)(s.meta_names >> 20),
                    (unsigned)(s.meta_pools >> 20), (unsigned)gpu_used, (unsigned)gpu_budget);
            {
                /* And the reserved, by whose it is, where the core can tell: what is left is the stacks and the DLLs' own. */
                u64 frames_reserved = 0, frames_committed = 0, deepest = 0, spanned = 0, mapped_reserved = 0, libs_reserved = mg_ld_reserved_bytes(), known;
                mg_dvm_frame_census(&frames_reserved, &frames_committed, &deepest);
                mg_g_mapped_addresses(&spanned, &mapped_reserved);
                known = (frames_reserved - frames_committed) + mapped_reserved + libs_reserved;
                mg_info("java: of the private memory reserved and not committed: the frame stacks' %u MB (of the %u MB their segments reserve; "
                        "the deepest thread's frames %u KB now), the app's mappings' %u MB (of the %u MB they span), its libraries' %u MB, "
                        "the rest %u MB (thread stacks, the shell's and the system's DLLs')",
                        (unsigned)((frames_reserved - frames_committed) >> 20), (unsigned)(frames_reserved >> 20), (unsigned)(deepest >> 10),
                        (unsigned)(mapped_reserved >> 20), (unsigned)(spanned >> 20), (unsigned)(libs_reserved >> 20),
                        (unsigned)(((u64)k.private_reserved_mb << 20) > known ? (((u64)k.private_reserved_mb << 20) - known) >> 20 : 0));
            }
        }
    }
    {
        /* The JIT's work (mg_dvm_jit.c): how much of the app runs compiled, and what its code takes. */
        mg_dvm_jit_stats j;
        mg_dvm_jit_census(&j);
        if (j.methods || j.refused)
            mg_info("java: the JIT: %u methods compiled (%u of them waiting for their page to be made executable), %u not worth it; "
                    "%u KB of code on %u KB of pages; calls compiled code made: %.2f M the quick way, %.2f M left by it to the general way, "
                    "%.2f M the general way in all",
                    (unsigned)j.methods, (unsigned)j.waiting, (unsigned)j.refused, (unsigned)(j.code_bytes >> 10), (unsigned)(j.page_bytes >> 10),
                    (double)j.calls_fast / 1e6, (double)j.calls_declined / 1e6, (double)j.calls_general / 1e6);
    }
}

static void meter_line(const char *what, const meter_window *w, u64 now)
{
    mg_dvm_stats s;
    u64 busy[PARTS], java = 0, host = 0, present = 0, waited = 0, executed = 0, elapsed = now - w->started, screen;
    u64 native = 0, natives = 0, alloc = 0, allocs = 0, blocked = 0, wall = 0, other, interpreted, live_bytes;
    u64 bitmap_bytes = 0, list_bytes = 0, collections = 0, collecting_ns = 0;
    u32 bitmaps = 0, nodes = 0, n = w->frames;
    char of[40], redrawn[60], rates[300], gc[120];
    int i;
    for (i = 0; i < PARTS; i++) {
        const meter_sum *p = &w->part[i];
        /* The main thread's time in this part less its waiting and its presenting: Java, the shell's drawing included. */
        busy[i] = p->wall > p->waited + p->present ? p->wall - p->waited - p->present : 0;
        java += busy[i];
        host += p->host;
        present += p->present;
        waited += p->waited;
        executed += p->executed;
        native += p->native;
        natives += p->natives;
        alloc += p->alloc;
        allocs += p->allocs;
        blocked += p->blocked;
        wall += p->wall;
    }
    mg_dvm_get_stats(&s);
    live_bytes = mg_dvm_live_bytes();
    mg_java_gfx_stats(&bitmap_bytes, &bitmaps);
    /* And what RenderNodes and Pictures take: their display lists, which are the core's memory as bitmaps are. */
    mg_java_gfx_list_stats(&list_bytes, NULL, &nodes);
    {
        mg_surface sf;
        mg_run_surface(&sf);
        screen = (u64)(sf.width > 0 ? sf.width : 0) * (u64)(sf.height > 0 ? sf.height : 0);
    }
    of[0] = 0;
    if (w->drawn != n) snprintf(of, sizeof(of), " of %u frames", (unsigned)n);
    if (w->drawn && screen)
        snprintf(redrawn, sizeof(redrawn), "redrawn %u%% of the screen a frame", (unsigned)(w->redrawn * 100 / (screen * w->drawn)));
    else
        mg_strlcpy(redrawn, "nothing drawn", sizeof(redrawn));
    /*
     * Where Java's time went besides the shell's drawing. The shell's drawing, present and the waits all happen inside native
     * methods, so the other natives are what is left of the natives' time without them. Bytecode is the rest: the time
     * outside native methods, allocation and waits for monitors -- interpreted and compiled (mg_dvm_jit.c), calls and returns,
     * resolution, the interpreter's own work. The instructions counted are the interpreter's alone (compiled code counts
     * none), so their pace over that time says how much of it was interpreted. And what every thread's interpreter executed.
     */
    other = native > host + present + waited ? native - host - present - waited : 0;
    interpreted = wall > native + alloc + blocked ? wall - native - alloc - blocked : 0;
    snprintf(rates, sizeof(rates), "in other native methods %.1f (%.0f calls), allocating %.1f (%.0f objects), waiting for monitors %.1f, "
             "bytecode %.1f, interpreted and compiled (%.1f M instructions a second interpreted); %.1f M instructions interpreted on all threads",
             per_frame_ms(other, n), n ? (double)natives / n : 0.0, per_frame_ms(alloc, n), n ? (double)allocs / n : 0.0, per_frame_ms(blocked, n),
             per_frame_ms(interpreted, n), interpreted ? (double)executed * 1e3 / (double)interpreted : 0.0,
             (double)(mg_dvm_executed_all() - w->all_executed) / 1e6);
    /* The collector, as its own part: what it took in the time the line covers, every thread of the runtime's stopped for most of it. */
    mg_dvm_gc_totals(&collections, &collecting_ns);
    snprintf(gc, sizeof(gc), "collecting %.1f ms in %u collections", (double)(collecting_ns - w->collecting_ns) / 1e6, (unsigned)(collections - w->collections));
    mg_info("java: frames %s%.1f s: %u drawn%s, %.1f ms of work each on average (the longest frame %.1f without input and messages): Java %.1f "
            "(input and messages %.1f, measure and layout %.1f, "
            "draw traversal %.1f), of it in the shell's drawing %.1f, %s; present %.1f; idle %u%%; %s; heap %u MB (objects %u live, %u "
            "made in these %.1f s; bitmaps %u; display lists %u KB, %u nodes); %s",
            what, (double)elapsed / 1e9, (unsigned)w->drawn, of, per_frame_ms(java + present, n), per_frame_ms(w->longest, 1), per_frame_ms(java, n),
            per_frame_ms(busy[PART_BETWEEN], n), per_frame_ms(busy[PART_LAYOUT], n), per_frame_ms(busy[PART_DRAW], n), per_frame_ms(host, n), rates,
            per_frame_ms(present, n), (unsigned)(elapsed ? waited * 100 / elapsed : 0), gc,
            (unsigned)((live_bytes + bitmap_bytes) >> 20), (unsigned)(live_bytes >> 20), (unsigned)((s.object_bytes - w->object_bytes) >> 20),
            (double)elapsed / 1e9, (unsigned)(bitmap_bytes >> 20), (unsigned)(list_bytes >> 10), (unsigned)nodes, redrawn);
    /* The memory's lines, at the end of the run here; meanwhile the sampler's thread says them (hot_main), off the main thread. */
    if (what[0]) meter_census();
}

/*
 * Where the main thread's time goes: every 5 ms the method it runs (mg_dvm_thread.running, which it writes itself: always
 * a method or nothing), counted, and every 10 s the ones counted most said, with their share of the samples -- a native
 * one marked, the looper's wait among them. Yandex Maps' main thread took 15 s after its first picture to draw much else,
 * its time bytecode and 100,000 native calls, and nothing said whose.
 */
#define HOT_SLOTS 4096
static struct {
    const mg_dvm_method *m;
    const mg_dvm_method *from; /* a native method's caller (mg_dvm_thread.running_from): Object.wait's 10% was nobody's */
    u32 n;
} g_hot[HOT_SLOTS];

/*
 * `collecting`: the samples taken while a collection was under way, whatever the main thread's method; the thread is stopped
 * then, or waits for the heap to make an object. Each was the method that made an object when the heap was due, 9% of Yandex
 * Maps' main thread "in" String.toCharArray (package 531).
 */
static void hot_say(u32 samples, u32 outside, u32 collecting)
{
    char line[2400];
    size_t at;
    int k;
    at = (size_t)snprintf(line, sizeof(line), "hot: the main thread, %u samples in 10 s: outside Java %u%%, the collector %u%%", (unsigned)samples,
                          (unsigned)(samples ? outside * 100 / samples : 0), (unsigned)(samples ? collecting * 100 / samples : 0));
    for (k = 0; k < 14 && at + 240 < sizeof(line); k++) {
        u32 best = 0, i, at_best = 0;
        for (i = 0; i < HOT_SLOTS; i++)
            if (g_hot[i].m && g_hot[i].n > best) {
                best = g_hot[i].n;
                at_best = i;
            }
        if (!best || best * 100 < samples) break;
        if (g_hot[at_best].from)
            at += (size_t)snprintf(line + at, sizeof(line) - at, ", %u%% %s.%s (native, from %s.%s)", (unsigned)(best * 100 / samples),
                                   g_hot[at_best].m->cls->name, g_hot[at_best].m->name, g_hot[at_best].from->cls->name, g_hot[at_best].from->name);
        else
            at += (size_t)snprintf(line + at, sizeof(line) - at, ", %u%% %s.%s%s", (unsigned)(best * 100 / samples), g_hot[at_best].m->cls->name,
                                   g_hot[at_best].m->name, (g_hot[at_best].m->flags & DVM_ACC_NATIVE) ? " (native)" : "");
        g_hot[at_best].n = 0;
    }
    mg_info("%s", line);
}

/*
 * Whether the main thread is in a wait: Object.wait (a lock's, a latch's, Thread.join's, LockSupport's here), or waiting to
 * enter a monitor. One it stands in for STUCK_AFTER_NS on one object, with no more than 250 ms out of it at a time (a wait in a
 * loop of short ones), is said with the stacks once each time (mg_dvm_stuck_say), three times a run at most: an app whose
 * screen stays black or frozen with its main thread waiting says on what. Its looper's wait for the next message is not one:
 * the first that stands so long is found to be the looper's (its queue is then known, `idle_on`, and its waits are passed by).
 */
#define STUCK_AFTER_NS 5000000000ull
static bool main_waits(const mg_dvm_thread *t, const mg_dvm_method *m)
{
    if (t->waiting_monitor) return true;
    return m && (m->flags & DVM_ACC_NATIVE) && !strcmp(m->name, "wait") && !strcmp(m->cls->name, "java/lang/Object");
}

/* The thread hot_main samples: the app's main thread, from hot_watch on. */
static const mg_dvm_thread *volatile g_hot_main;

static bool hot_rests(void) { return mg_run_paused() && !mg_audio_heard_within(10000); }

static MG_HOSTCB void hot_main(void *arg)
{
    u32 samples = 0, outside = 0, collecting = 0, stuck_said = 0;
    u64 since = mg_time_monotonic_ns(), wait_since = 0, wait_last = 0;
    const void *wait_on = NULL, *idle_on = NULL;
    bool wait_said = false;
    (void)arg;
    for (;;) {
        const mg_dvm_thread *t;
        const mg_dvm_method *m, *from = NULL;
        u64 now;
        mg_sleep_ns(5000000ull);
        if (mg_run_over()) return;
        t = g_hot_main;
        mg_dvm_frame_trace_poll(t);
        m = t ? t->running : NULL;
        if (m && (m->flags & DVM_ACC_NATIVE)) from = t->running_from;
        samples++;
        /* (A collection stops the main thread whatever it does: its samples neither start nor end a wait.) */
        if (t && !mg_dvm_gc_busy()) {
            const u64 at = mg_time_monotonic_ns();
            if (main_waits(t, m)) {
                /* What it waits on, by its address alone (the object may go once the wait is over): another object, another wait. */
                const void *on = t->waiting_monitor ? (const void *)t->waiting_monitor : (const void *)t->waiting_on;
                if (on && on == idle_on) {
                    wait_since = 0;
                } else {
                    if (!wait_since || (on && on != wait_on)) {
                        wait_since = at;
                        wait_on = on;
                        wait_said = false;
                    }
                    wait_last = at;
                    if (!wait_said && stuck_said < 3 && at - wait_since >= STUCK_AFTER_NS) {
                        const void *idle = NULL;
                        wait_said = true;
                        if (mg_dvm_stuck_say((mg_dvm_thread *)t, (double)(at - wait_since) / 1e9, &idle)) stuck_said++;
                        else if (idle) idle_on = idle;
                    }
                }
            } else if (wait_since && at - wait_last > 250000000ull) {
                wait_since = 0;
                wait_said = false;
            }
        }
        if (mg_dvm_gc_busy()) {
            collecting++;
        } else if (!m) {
            outside++;
        } else {
            u32 i = (u32)((((mg_addr)m >> 4) ^ ((mg_addr)from >> 2)) * 2654435761u) & (HOT_SLOTS - 1), tries;
            for (tries = 0; tries < 64 && g_hot[i].m && (g_hot[i].m != m || g_hot[i].from != from); tries++) i = (i + 1) & (HOT_SLOTS - 1);
            if (!g_hot[i].m) {
                g_hot[i].m = m;
                g_hot[i].from = from;
            }
            if (g_hot[i].m == m && g_hot[i].from == from) g_hot[i].n++;
        }
        now = mg_time_monotonic_ns();
        if (now - since >= 10000000000ull) {
            hot_say(samples, outside, collecting);
            mg_dvm_made_say();
            meter_census();
            memset(g_hot, 0, sizeof(g_hot));
            samples = outside = collecting = 0;
            if (hot_rests()) {
                u32 seconds = 0;
                mg_note_once("ACL runtime: background sampling reduced");
                while (hot_rests() && !mg_run_over()) {
                    mg_sleep_ns(1000000000ull);
                    if (++seconds % 60 == 0) {
                        mg_dvm_made_say();
                        meter_census();
                    }
                }
                if (mg_run_over()) return;
                wait_since = 0;
                wait_said = false;
                now = mg_time_monotonic_ns();
            }
            since = now;
        }
    }
}

static void hot_start(void)
{
    mg_thread *t = mg_thread_start(hot_main, NULL, (size_t)64 << 10, "hot");
    if (t) mg_thread_detach(t);
}

/*
 * The sampler (hot_main) watches the app's main thread from now on, once: from the moment the app starts on it
 * (megler.Native.mainStarted, which megler.AppRunner.run calls first), or else from its first frame. It began at the first
 * frame alone, and an app whose main thread never got to one said nothing of where its time went, nor of a wait it stood
 * in: Apktool M on a Lumia 650 stayed on Megler's "starting" for minutes in its Application.onCreate, its log silent for 90 s.
 */
static void hot_watch(const mg_dvm_thread *t)
{
    if (g_hot_main || !t) return;
    g_hot_main = t;
    /* (On the main thread itself: the collector lets it make more before it waits for a collection alongside it.) */
    mg_dvm_gc_main_thread();
    hot_start();
}

/* megler.Native.mainStarted(), from megler.AppRunner.run on the app's main thread, before anything of the app runs. */
N(Native_mainStarted) { hot_watch(mg_dvm_self()); }

/*
 * megler.Native.mainWaitsForMe(): whether the app's main thread stands waiting to enter a monitor that the calling thread
 * holds, or one whose holder waits for one of the calling thread's (mg_dvm_waits_for): it runs nothing until this thread lets
 * its monitor go. megler.MicroG asks while it waits for the main thread to attach Google Play services' Application. False on
 * the main thread, and before the app's main thread has started.
 */
N(Native_mainWaitsForMe)
{
    const mg_dvm_thread *t = g_hot_main;
    c->ret.z = t && t != mg_dvm_self() && mg_dvm_waits_for((mg_dvm_thread *)t, mg_thread_self_id());
}

/*
 * megler.Native.mainStands(notIn): a number for the wait() the app's main thread stands in, or 0 when it is in none or in one
 * of `notIn` (its message queue: there it takes what is posted to it). The number is the time the thread has spent in the
 * waits it has left, which grows as each ends: the same number twice is the same wait, or two with none of any length
 * between them, and megler.MicroG, which asks, takes a quarter of a second of one number for a main thread that runs
 * nothing posted to it. The thread's fields alone are read, and the objects compared, not looked into. 0 on the main thread,
 * and before the app's main thread has started.
 */
N(Native_mainStands)
{
    const mg_dvm_thread *t = g_hot_main;
    const mg_jobj *on = t && t != mg_dvm_self() ? t->waiting_on : NULL;
    c->ret.j = !on || on == c->args[0].l ? 0 : (i64)(t->waited_ns + 1);
}

/* megler.Native.frameMark(phase, redrawn), from megler.ViewRoot.doFrame on the main thread. */
N(Native_frameMark)
{
    int phase = c->args[0].i;
    const mg_dvm_thread *self = mg_dvm_self();
    meter_sum now;
    if (M.thread && M.thread != self) return;
    meter_read(&now);
    if (!M.thread) {
        M.thread = self;
        hot_watch(self);
        M.last = now;
        M.part = PART_BETWEEN;
        meter_start(&M.window, now.wall);
        M.run = M.window;
    }
    meter_advance(&now);
    {
        mg_frame_clock point;
        point.wall = now.wall;
        point.cpu = now.cpu;
        point.waited = now.waited;
        point.blocked = now.blocked;
        point.host = now.host;
        point.present = now.present;
        point.text_calls = mg_java_gfx_text_calls();
        point.has_sched = mg_thread_sched_read(&point.sched);
        mg_dvm_frame_trace_mark(phase, &point);
    }
    if (phase == 1) {
        M.frame_started = now.wall;
        M.part = PART_LAYOUT;
    } else if (phase == 2) {
        M.part = PART_DRAW;
    } else if (phase == 3 && M.part != PART_BETWEEN) {
        u64 took = now.wall - M.frame_started;
        meter_window *w[2];
        int i;
        w[0] = &M.window;
        w[1] = &M.run;
        for (i = 0; i < 2; i++) {
            w[i]->frames++;
            if (c->args[1].i > 0) {
                w[i]->drawn++;
                w[i]->redrawn += (u64)c->args[1].i;
            }
            if (took > w[i]->longest) w[i]->longest = took;
        }
        M.part = PART_BETWEEN;
        if (now.wall - M.window.started >= METER_EVERY_NS) {
            meter_line("", &M.window, now.wall);
            meter_start(&M.window, now.wall);
        }
    }
}

/* The app has ended (its main thread, AppRunner.run returned): the window that was not said yet, and the whole run. */
static void meter_end(void)
{
    meter_sum now;
    if (!M.thread || M.thread != mg_dvm_self()) return;
    meter_read(&now);
    meter_advance(&now);
    if (M.window.frames) meter_line("", &M.window, now.wall);
    meter_line("in all, ", &M.run, now.wall);
}

/* ------------------------------------------------------- the main thread */

static void open_apk(int index, const char *host_path)
{
    char err[200];
    if (index >= MAX_APKS || !host_path) return;
    if (mg_zip_open(&J.apk[index], host_path, err, sizeof(err))) {
        J.apk_open[index] = true;
        J.apk_path[index] = mg_strdup(host_path);
    } else if (index != 1) {
        mg_warn("java: %s: %s", host_path, err);
    }
}

/*
 * Google Play services' splits, where they came in several APKs (megler_run_config.gms_splits_dir: the folder's .apk files,
 * named split_<name>.apk as megler_bundle_unpack names those it keeps), each mounted beside GmsCore.apk under the name Android
 * gives an installed split, for megler.MicroG to add to their resources (Native.gmsSplitPaths). Play Store installs Google's
 * own Play services as a base and splits of the phone's density and languages, and a resource whose every value is a
 * density's is in the density's split alone: the Google logo of their account screens (ProductLockupView's default,
 * googlelogo_standard_color_74x24: four densities' PNGs and an anydpi vector, nothing of no density) was not there for an
 * app that hosted them, and "Manage your Google Account" in Play Store ended the app on Resources$NotFoundException
 * (0.1.0.685, the Lumia 650). Their names are the files' own: nothing of the splits is read here, which every app's start
 * would pay for.
 */
static void mount_gms_splits(void)
{
    char **paths = NULL, names[400];
    int n = mg_apk_list_splits(J.config->gms_splits_dir, &paths), i;
    size_t at = 0;
    names[0] = 0;
    for (i = 0; i < n; i++) {
        const char *slash = strrchr(paths[i], '/'), *back = strrchr(paths[i], '\\');
        const char *file = back && (!slash || back > slash) ? back + 1 : slash ? slash + 1 : paths[i];
        char name[96];
        size_t len;
        if (!strncmp(file, "split_", 6)) file += 6;
        mg_strlcpy(name, file, sizeof(name));
        len = strlen(name);
        if (len > 4 && !strcmp(name + len - 4, ".apk")) name[len - 4] = 0;
        if (!name[0]) continue;
        if (J.ngms_splits == MAX_GMS_SPLITS) {
            mg_warn("java: Google Play services have more than %d splits: %s and those after it are left out", MAX_GMS_SPLITS, name);
            break;
        }
        J.gms_guest_splits[J.ngms_splits] = mg_sprintf("/system/priv-app/GmsCore/split_%s.apk", name);
        mg_fs_mount(J.gms_guest_splits[J.ngms_splits], paths[i]);
        J.ngms_splits++;
        if (at + strlen(name) + 3 < sizeof(names)) at += (size_t)snprintf(names + at, sizeof(names) - at, "%s%s", at ? ", " : "", name);
    }
    if (J.ngms_splits) mg_info("java: Google Play services are in %d APKs, their base and the split%s %s", J.ngms_splits + 1, J.ngms_splits == 1 ? "" : "s", names);
    mg_apk_free_list(paths, n);
}

/*
 * Gives the APK its Android path, /data/app/<package>-1/base.apk, and tells the runtime that its classes are on the class path under that name. And the
 * splits theirs, beside it, under the names Android gives installed splits (split_config.armeabi_v7a.apk), each a mount of
 * its own file wherever the shell keeps it; those with code are on the class path under their names too.
 */
static char *other_apk_find(const char *package, void *user)
{
    char *path, *text, *line, *end, *apk = NULL;
    size_t size = 0;
    mg_stat st;
    (void)user;
    if (!apps_package_ok(package)) return NULL;
    path = mg_sprintf("%s/%s/source.txt", J.config->apps_dir, package);
    text = (char *)mg_file_read_all(path, &size);
    free(path);
    if (!text) return NULL;
    line = (char *)memchr(text, '\n', size);
    if (line && (end = (char *)memchr(line + 1, '\n', size - (size_t)(line + 1 - text))) != NULL && end > line + 1) {
        *end = 0;
        if (end[-1] == '\r') end[-1] = 0;
        if (mg_path_stat(line + 1, &st, NULL) && !st.is_dir) apk = mg_strdup(line + 1);
    }
    free(text);
    return apk;
}

static bool mount_apk(void)
{
    const char *path = J.config->apk_path, *slash = strrchr(path, '/'), *back = strrchr(path, '\\');
    const char *name = back && (!slash || back > slash) ? back + 1 : slash ? slash + 1 : path;
    char *dir = name > path ? mg_strdup(path) : mg_strdup("."), *guest_dir = mg_sprintf("/data/app/%s-1", J.package);
    int i;
    bool ok = true;
    if (name > path) dir[name - path - 1] = 0;
    mg_fs_mount(guest_dir, dir);
    if (J.config->gms_apk_path && strcmp(J.package, "com.google.android.gms") && strcmp(J.package, gms_package())) {
        mg_fs_mount_host_file("/system/priv-app/GmsCore/GmsCore.apk", J.config->gms_apk_path);
        if (J.config->gms_splits_dir) mount_gms_splits();
    }
    if (J.config->vending_apk_path)
        mg_fs_mount_host_file(companion_apk, J.config->vending_apk_path);
    if (J.config->gsf_apk_path && strcmp(J.package, "com.google.android.gsf"))
        mg_fs_mount("/system/priv-app/GoogleServicesFramework/GoogleServicesFramework.apk", J.config->gsf_apk_path);
    /* Each app retains Android's stable base.apk path, regardless of the picked filename. */
    snprintf(J.guest_apk, sizeof(J.guest_apk), "%s/base.apk", guest_dir);
    mg_fs_mount(J.guest_apk, path);
    mg_dvm_dex_source_added(J.guest_apk);
    for (i = 0; i < J.nsplits; i++) {
        J.guest_splits[i] = mg_sprintf("%s/split_%s.apk", guest_dir, J.split_names[i]);
        mg_fs_mount(J.guest_splits[i], J.config->split_apks[i]);
        if (J.split_code[i]) mg_dvm_dex_source_added(J.guest_splits[i]);
        if (J.isolated_splits && !mg_dvm_register_isolated_apk(i, J.guest_splits[i], J.config->split_apks[i],
                                                             J.split_feature[i], J.split_parent[i])) {
            mg_warn("java: cannot register isolated split %s", J.guest_splits[i]);
            ok = false;
            break;
        }
    }
    if (J.config->apps_dir) mg_fs_other_apks(other_apk_find, NULL);
    free(dir);
    free(guest_dir);
    return ok;
}

/*
 * The host's own fonts (megler_run_config.host_fonts) after Android's in the font list the app's own code reads,
 * /system/etc/fonts.xml: a WebView's Chromium and Flutter draw their text with Skia, which takes its fonts from that list
 * and the files it names, and the root has none for Chinese, Japanese, Korean and more (issue #7: such text in a WebView
 * was boxes). The list is made in Megler's data folder, a file for each app (fonts/<the package>.xml), since two apps
 * may start at once; the root's own is left as it is (bionic/mg_libc_io.c, mg_fs_host_fonts).
 */
static void mount_host_fonts(void)
{
    const megler_host_font *fonts = J.config->host_fonts;
    const char *megler_dir = megler_data_dir();
    int count = J.config->host_font_count, i, n;
    mg_fs_font *given;
    char *list, *made, said[480];
    if (!fonts || count <= 0) return;
    if (!megler_dir || !megler_dir[0]) {
        mg_info("java: the host's %d fonts are not added to Android's font list: there is no folder of Megler's to make the list in", count);
        return;
    }
    if (count > 64) count = 64;
    given = (mg_fs_font *)mg_alloc((size_t)count * sizeof(*given));
    for (i = 0; i < count; i++) {
        given[i].path = fonts[i].path;
        given[i].index = fonts[i].index;
        given[i].langs = fonts[i].langs;
    }
    list = mg_sprintf("%s/etc/fonts.xml", J.root);
    made = mg_sprintf("%s/fonts/%s.xml", megler_dir, J.package);
    n = mg_fs_host_fonts("/system", list, made, given, count, said, sizeof(said));
    if (n)
        mg_info("java: Android's font list (/system/etc/fonts.xml) has %d of the host's %d fonts after its own, for %s", n, count, said);
    else
        mg_info("java: Android's font list is the root's own: none of the host's %d fonts could be added (their files, the root's etc/fonts.xml, or %s)",
                count, made);
    free(list);
    free(made);
    free(given);
}

/*
 * The app's native libraries, where Android puts them when it installs an
 * app: the folder the framework names as ApplicationInfo.nativeLibraryDir
 * (<data>/lib), each a file of its own. The class loader looks there
 * (BaseDexClassLoader.findLibrary, which System.loadLibrary asks, opens the
 * file to see that it is there), and so do apps: loaders that read a
 * library's ELF header to load what it needs first (Facebook's SoLoader, in
 * every React Native app), loaders that sum the files against the APK's
 * entries (ByteDance's librarian), and code that lists the folder. The folder
 * holds this version's libraries and nothing else, as Android's installer
 * leaves it at each update (ld/mg_ld_place.c): a file is written when it is
 * not the APK's entry, as an index in Megler's data folder (lib-index/<the
 * package>) and the APK's central directory say without reading a library, so
 * the second start of an app writes nothing; what an older version had and
 * this one has not is removed. The library that runs is still the APK's,
 * taken from there by the linker (dvm/mg_dvm_jvm.c).
 */
static void place_libraries(void)
{
    const char *data = mg_fs_internal_dir(), *abi = mg_ld_abi(), *megler_dir = megler_data_dir();
    char *guest = mg_sprintf("%s/lib", data ? data : ""), *host = data && data[0] ? mg_fs_host_path(guest) : NULL;
    char *index = megler_dir && megler_dir[0] ? mg_sprintf("%s/lib-index/%s", megler_dir, J.package) : NULL;
    const mg_zip *apks[MG_LD_MAX_APKS];
    mg_ld_placed placed;
    int n = 0;
    if (host && mg_path_mkdirs(host)) {
        mg_ld_add_search_dir(host);
        while (n < MG_LD_MAX_APKS && (apks[n] = mg_ld_apk_at(n)) != NULL) n++;
        mg_ld_place_libs(apks, n, abi, host, index, &placed);
        n = placed.libs;
        if (n) {
            char what[400];
            int w = 0;
            what[0] = 0;
            if (placed.written) w += snprintf(what + w, sizeof(what) - (size_t)w, "%s%d written", w ? ", " : "", placed.written);
            if (placed.summed) w += snprintf(what + w, sizeof(what) - (size_t)w, "%s%d summed against the APK's", w ? ", " : "", placed.summed);
            if (placed.failed) w += snprintf(what + w, sizeof(what) - (size_t)w, "%s%d could not be written", w ? ", " : "", placed.failed);
            if (placed.removed)
                snprintf(what + w, sizeof(what) - (size_t)w, "%s%d of an older version's, which this one has not, removed: %s", w ? "; " : "", placed.removed,
                         placed.removed_names);
            mg_info("java: the app's %d native librar%s (%s) %s in %s%s%s%s", n, n == 1 ? "y" : "ies", abi, n == 1 ? "is" : "are", guest, what[0] ? " (" : "",
                    what, what[0] ? ")" : "");
        } else if (placed.removed) {
            mg_info("java: the app has no native libraries now: %d of an older version's removed from %s: %s", placed.removed, guest, placed.removed_names);
        }
    }
    free(index);
    free(host);
    free(guest);
}

/*
 * Where an exception came from, for a person: the innermost method on its stack trace that is the app's own
 * ("com.example.Main.onCreate"), or, when none of the app's is on it, the innermost of all. Asked of the exception itself
 * (Throwable.getStackTrace), which still has its trace after the framework has logged it. Empty when it has none.
 */
static void thrown_in(mg_jobj *e, char *out, size_t n)
{
    mg_jvalue trace, cls, method;
    u32 i;
    int pass;
    out[0] = 0;
    trace.j = 0;
    if (!e || !mg_dvm_call_virtual(e, "getStackTrace", "()[Ljava/lang/StackTraceElement;", NULL, &trace) || !trace.l) {
        mg_dvm_clear_pending();
        return;
    }
    for (pass = 0; pass < 2 && !out[0]; pass++) {
        for (i = 0; i < trace.l->u.oarr.len && !out[0]; i++) {
            mg_jobj *el = trace.l->u.oarr.v[i];
            char slashed[300];
            const char *name;
            size_t k;
            cls.j = method.j = 0;
            if (!el || !mg_dvm_call_virtual(el, "getClassName", "()Ljava/lang/String;", NULL, &cls) || !mg_dvm_call_virtual(el, "getMethodName", "()Ljava/lang/String;", NULL, &method)) {
                mg_dvm_clear_pending();
                continue;
            }
            name = text_of(cls.l);
            for (k = 0; name[k] && k + 1 < sizeof(slashed); k++) slashed[k] = name[k] == '.' ? '/' : name[k];
            slashed[k] = 0;
            if (pass == 0 && !(mg_dvm_class_exists(slashed) && mg_dvm_class_is_app(mg_dvm_find_class(slashed)))) continue;
            snprintf(out, n, "%s.%s", name, text_of(method.l));
        }
    }
    mg_dvm_clear_pending();
}

/* Cuts a text to `max` bytes with "..." for the rest, at a character's boundary (the text is UTF-8). */
static void clip(char *s, size_t max)
{
    size_t k;
    if (strlen(s) <= max || max < 4) return;
    for (k = max - 3; k > 0 && ((u8)s[k] & 0xC0) == 0x80; k--) { }
    memcpy(s + k, "...", 4);
}

/*
 * An exception and its causes as the runtime describes them, "A: text | caused by B: text | caused by C: text", made
 * short enough for a dialog: the exception itself and the innermost cause, which is the one that says what went wrong,
 * each cut to 150 bytes, and what lies between left to the log. The result is at most some 330 bytes.
 */
static void shorten(char *what)
{
    static const char sep[] = " | caused by ";
    char first[160], last[160], *cause = strstr(what, sep), *inner = cause;
    if (!cause) {
        clip(what, 150);
        return;
    }
    while (strstr(inner + 1, sep)) inner = strstr(inner + 1, sep);
    mg_strlcpy(last, inner + sizeof(sep) - 1, sizeof(last));
    *cause = 0;
    mg_strlcpy(first, what, sizeof(first));
    clip(first, 150);
    clip(last, 150);
    snprintf(what, 340, "%s, caused by %s", first, last);
}

/* A flag trace-calls-<prefix>: the calls of the classes under that prefix are said (mg_dvm_call_trace_add); trace-calls-within-<prefix>:
   the calls made inside theirs (mg_dvm_call_trace_within_add). */
static void call_trace_flag(const char *rest, void *user)
{
    (void)user;
    if (!strncmp(rest, "within-", 7)) mg_dvm_call_trace_within_add(rest + 7);
    else mg_dvm_call_trace_add(rest);
}

/*
 * The platform's libraries the app's class loader has before the app's own code, as Android's LoadedApk puts a shared
 * library's jar ahead of the APK: Android's legacy Apache HTTP client (org.apache.http.legacy.dex in the Android root's
 * framework, tools/dvm-android-root.sh), when apache_http_wanted says so. Instagram's network library (liger) finds
 * org.apache.http.Header in its JNI_OnLoad; without it its start ended in "Failed to call JNI_OnLoad from 'liger'". And
 * android.test.base (android.test.base.dex, Megler's own: core/shared-libraries), when test_base_wanted says so: Zombie Road
 * Trip 3.30's Facebook SDK asserts with junit.framework.Assert that its activity callbacks are on the main thread, and the
 * app ended at its first activity's onCreate on "NoClassDefFoundError: junit/framework/Assert" (a Lumia 950, 0.1.0.681).
 * A library's absence from the root is said and the app runs on.
 */
static void add_shared_libraries(void)
{
    char *path;
    if (J.test_base) {
        path = mg_sprintf("%s/framework/android.test.base.dex", J.root);
        if (mg_dvm_add_app_library_file(path)) mg_info("java: the app's class path has android.test.base (JUnit 3's junit.framework, android.test) before its own code");
        else mg_warn("java: the app gets android.test.base (JUnit 3's junit.framework, android.test), and it is not in the Android root (%s)", path);
        free(path);
    }
    if (!J.apache_http) return;
    path = mg_sprintf("%s/framework/org.apache.http.legacy.dex", J.root);
    if (mg_dvm_add_dex_file(path)) mg_info("java: the app's class path has Android's legacy Apache HTTP client (org.apache.http.legacy) before its own code");
    else mg_warn("java: the app asks for Android's legacy Apache HTTP client (org.apache.http.legacy), and it is not in the Android root (%s)", path);
    free(path);
}

/*
 * An app of the platform's own -- its manifest's sharedUserId is android.uid.system, as Android's Settings' is -- uses the
 * platform's hidden classes as freely as its public ones: Settings 9 names 225 classes of Android 9's framework that
 * Megler's does not have (android.provider.SearchIndexablesProvider, android.util.KeyValueListParser,
 * com.android.internal.*), and ended at its start on the first of them. Such an app has Android 9's own framework on its
 * class path after Megler's (framework/platform-framework*.dex, tools/dvm-android-root.sh): a class Megler's framework has
 * is Megler's, and one it lacks is the platform's own. Any other app has Megler's alone, as before.
 */
static void add_platform_framework(void)
{
    static const char *const parts[] = { "platform-framework.dex", "platform-framework-classes2.dex", "platform-framework-classes3.dex" };
    int i, added = 0;
    if (!J.platform_app) return;
    for (i = 0; i < (int)MG_COUNT(parts); i++) {
        char *path = mg_sprintf("%s/framework/%s", J.root, parts[i]);
        added += mg_dvm_add_dex_file(path) ? 1 : 0;
        free(path);
    }
    if (added) mg_info("java: an app of the platform's own: Android 9's framework is on its class path after Megler's (%d files)", added);
    else mg_warn("java: an app of the platform's own, and Android 9's framework is not in the Android root (framework/platform-framework.dex)");
}

/*
 * The framework's further DEX files, where it has outgrown one -- a DEX file holds 65536 methods, fields and types of each
 * kind at most, and d8 writes megler-framework-classes2.dex and on beside megler-framework.dex once it has more
 * (tools/build-framework.sh) -- after the first and before anything else: a class of Megler's framework is Megler's in
 * whichever of them d8 put it, before Android 9's own for an app of the platform's.
 */
static int add_framework_parts(void)
{
    int n, added = 0;
    for (n = 2; n < 10; n++) {
        char *path = mg_sprintf("%s/framework/megler-framework-classes%d.dex", J.root, n);
        mg_stat st;
        bool there = mg_path_stat(path, &st, NULL) && !st.is_dir;
        if (there) {
            if (mg_dvm_add_dex_file(path)) added++;
            else mg_err("java: the Java framework's DEX file %s cannot be added: the classes d8 put there are missing", path);
        }
        free(path);
        if (!there) break;
    }
    return added;
}

/* The framework's methods that are signatures alone, beside it in the Android root: each one's first call is said (mg_dvm_stubs_load). */
static void stubs_load(void)
{
    char *path = mg_sprintf("%s/framework/megler-stubs.txt", J.root);
    if (!mg_dvm_stubs_load(path)) mg_info("api: no list of the framework's methods that are signatures alone (%s): their calls are not said", path);
    free(path);
}

static MG_HOSTCB void main_thread(void *arg)
{
    char *framework = mg_sprintf("%s/framework/megler-framework.dex", J.root), *res = mg_sprintf("%s/framework/framework-res.apk", J.root);
    char why[1600], stack[8000];
    mg_jvalue args[2];
    int i;
    (void)arg;
    /* Android's main thread is one of the app's own: libcore's native libraries run on it. */
    mg_gthread_self();
    why[0] = 0;
    if (!mg_dvm_start_android(J.root)) snprintf(why, sizeof(why), "the Java runtime did not start on the Android root %s", J.root);
    else if (stubs_load(), !mg_dvm_add_dex_file(framework)) snprintf(why, sizeof(why), "the Java framework is not in the Android root (%s)", framework);
    else if (add_framework_parts(), add_platform_framework(), mg_dvm_app_follows(), add_shared_libraries(), mg_dvm_add_apk(J.config->apk_path) < 1)
        snprintf(why, sizeof(why), "the APK has no classes.dex that can be read");
    if (!why[0]) {
        mg_jvalue sdk;
        static const struct { const char *cls, *field, *prop; } build_props[] = {
            { "android/os/Build$VERSION", "RELEASE", "ro.build.version.release" },
            { "android/os/Build$VERSION", "INCREMENTAL", "ro.build.version.incremental" },
            { "android/os/Build$VERSION", "SECURITY_PATCH", "ro.build.version.security_patch" },
            { "android/os/Build", "ID", "ro.build.id" },
            { "android/os/Build", "DISPLAY", "ro.build.display.id" },
            { "android/os/Build", "FINGERPRINT", "ro.build.fingerprint" },
            { "android/os/Build", "MODEL", "ro.product.model" },
            { "android/os/Build", "BRAND", "ro.product.brand" },
            { "android/os/Build", "PRODUCT", "ro.product.name" },
            { "android/os/Build", "DEVICE", "ro.product.device" },
            { "android/os/Build", "BOARD", "ro.product.board" },
            { "android/os/Build", "MANUFACTURER", "ro.product.manufacturer" },
            { "android/os/Build", "HARDWARE", "ro.hardware" },
        };
        size_t prop_index;
        if (mg_flag("trace-monitors")) mg_dvm_monitor_trace_start();
        if (mg_flag("trace-stacks")) mg_dvm_stacks_trace_start();
        mg_flags_each("trace-calls-", call_trace_flag, NULL);
        /*
         * One process, one answer to "which Android is this": what the framework's Build.VERSION.SDK_INT tells the app's Java
         * is what its native code is told too (the property, android_get_device_api_level, AConfiguration_getSdkVersion).
         */
        sdk.j = 0;
        if (mg_dvm_get_static("android/os/Build$VERSION", "SDK_INT", &sdk) && sdk.i > 0) {
            char level[16];
            snprintf(level, sizeof(level), "%d", (int)sdk.i);
            mg_sysprop_set("ro.build.version.sdk", level);
        } else {
            mg_dvm_clear_pending();
        }
        /* Java apps use the framework overlay's Build. Native libraries in the same
           process must report the same release, build and device via system properties. */
        for (prop_index = 0; prop_index < MG_COUNT(build_props); prop_index++) {
            mg_jvalue value;
            const char *text;
            if (!mg_dvm_get_static(build_props[prop_index].cls, build_props[prop_index].field, &value) || !value.l) {
                mg_dvm_clear_pending();
                continue;
            }
            text = mg_dvm_string_utf8(value.l);
            if (text) mg_sysprop_set(build_props[prop_index].prop, text);
        }
        if (!J.isolated_splits)
            for (i = 0; i < J.nsplits; i++) J.split_code[i] = mg_dvm_add_apk(J.config->split_apks[i]) > 0;
        if (!mount_apk()) snprintf(why, sizeof(why), "the APK's isolated split paths could not be registered");
    }
    if (!why[0]) {
        mount_host_fonts();
        place_libraries();
        open_apk(0, J.config->apk_path);
        open_apk(1, res);
        for (i = 0; i < J.nsplits; i++) open_apk(FIRST_SPLIT_APK + i, J.config->split_apks[i]);
        if (!J.apk_open[1]) mg_info("java: no framework-res.apk in the Android root: the platform's own resources (themes, widgets' pictures) are not there");
        mg_dvm_register(k_native);
        mg_dvm_register(mg_java_shortcuts_natives());
        mg_dvm_register(k_absent);
        mg_dvm_register(mg_java_sqlite_natives());
        mg_dvm_register(mg_java_webview_natives());
        mg_dvm_register(mg_java_audio_natives());
        mg_java_media_set_host(&J.config->codec);
        mg_dvm_register(mg_java_media_natives());
        mg_java_camera_set_host(&J.config->camera);
        mg_dvm_register(mg_java_camera_natives());
        mg_dvm_register(mg_java_shared_microg_client_natives());
        mg_dvm_register(mg_java_shared_microg_fd_natives());
        mg_dvm_register(mg_java_input_queue_natives());
        mg_dvm_register(mg_java_surface_texture_natives());
        mg_java_location_set_host(&J.config->location);
        mg_dvm_register(mg_java_location_natives());
        mg_dvm_register(mg_java_sensors_natives());
        mg_dvm_register(mg_java_bluetooth_natives());
        mg_dvm_register(mg_java_nfc_natives());
        mg_java_wifi_set_host(&J.config->wifi);
        mg_dvm_register(mg_java_wifi_natives());
        mg_java_gfx_set_host(&J.config->gfx);
        mg_java_gfx_set_present(present, NULL);
        mg_java_gfx_set_present_canvas(present_canvas, NULL);
        mg_java_gfx_set_present_probe(mg_java_gl_views_probe_due, mg_java_gl_views_probe);
        mg_java_gfx_set_present_part(present_part);
        /* What C keeps of the app's objects across calls: the collector keeps it too. */
        mg_dvm_add_root(&J.clipboard);
        mg_dvm_register(mg_java_gfx_natives());
        /* OpenGL ES and EGL from Java, and the window they are shown in: composed by the shell where it can. (At the surface's
           size as the app starts; the composing follows the views' picture when the surface changes, mg_java_gl_views.) */
        {
            mg_surface sf;
            mg_run_surface(&sf);
            mg_java_gl_start(sf.width, sf.height, show);
        }
        mg_java_gl_set_shell(&J.config->gfx);
        mg_dvm_register(mg_java_gles_natives());
        mg_dvm_register(mg_java_gl_natives());
        memset(args, 0, sizeof(args));
        args[0].l = mg_run_is_headless() ? NULL : mg_dvm_new_string(J.activity);
        args[1].l = J.application[0] ? mg_dvm_new_string(J.application) : NULL;
        mg_info("java: starting %s%s%s", mg_run_is_headless() ? "without an activity" : J.activity,
                J.application[0] ? " in " : "", J.application);
        if (!mg_dvm_call_static("megler/AppRunner", "run", "(Ljava/lang/String;Ljava/lang/String;)V", args, NULL)) {
            /*
             * An exception nothing caught came all the way up the main thread: thrown in an activity's onCreate, a
             * listener, a message. Android ends the app there as well -- its default handler logs "FATAL EXCEPTION: main",
             * kills the process and tells the user that the app has stopped -- so there is nothing to carry on with. What is
             * left to do is to say why, once, in a sentence a person can be shown: the exception, and the method of the
             * app's that threw it. The whole stack is in the log.
             */
            char what[2400], where[300];
            mg_jobj *thrown = mg_dvm_pending();
            stack[0] = 0;
            mg_dvm_pending_stacks(stack, sizeof(stack));
            if (!mg_dvm_describe_pending(what, sizeof(what))) mg_strlcpy(what, "an exception", sizeof(what));
            mg_dvm_clear_pending();
            mg_err("java: the main thread ended with %s", what);
            {
                /*
                 * Its stack and its causes', whole, a few frames to a line of the log (which holds 1024 bytes): one thrown
                 * from a layout's view has twenty of the inflater's frames above the app's own, and in one line with the
                 * exception it stopped at "at android.view." (Niagara Launcher's); and what went wrong is the cause's, where
                 * the cause was thrown (XDurak's InstantiationException is an Xposed class's static initializer's).
                 */
                const char *p = stack;
                while (*p) {
                    const char *end = p, *cut = NULL;
                    while (*end && end - p < 900) {
                        if (*end == '\n') cut = end;
                        end++;
                    }
                    if (!*end || !cut) cut = end;
                    mg_err("java:\n%.*s", (int)(cut - p), p);
                    p = *cut == '\n' ? cut + 1 : cut;
                }
            }
            thrown_in(thrown, where, sizeof(where));
            shorten(what);
            snprintf(why, sizeof(why), "the app stopped because nothing caught %s%s%s%s, which ends an app on Android too", what, where[0] ? " (in " : "", where, where[0] ? ")" : "");
        }
        mg_java_gfx_frames_finish();
        meter_end();
    }
    free(framework);
    free(res);
    /* A camera the app left open is let go of: its light off, the phone's camera free for whatever comes next. */
    mg_java_camera_close_all();
    J.end_status = why[0] ? -1 : 0;
    mg_strlcpy(J.end_reason, why[0] ? why : J.stop ? mg_run_stopped_reason() : "", sizeof(J.end_reason));
    mg_java_shortcuts_stop();
    mg_lock_acquire(&J.lock);
    mg_atomic_xchg(&J.ended, 1);
    for (int i = 0; i < 64; ++i) {
        free(J.ui_text[i]);
        J.ui_text[i] = NULL;
    }
    mg_lock_release(&J.lock);
    /* The reason is megler_last_error's too: the shell may ask after the app is gone. */
    webview_profile_reply(0, -1);
    megler_webview_profile_result(0, NULL);
    mg_java_close_shared_microg_client();
    if (why[0]) mg_run_set_error("%s", why);
    if (why[0]) mg_run_ended(-1, why);
    else mg_run_ended(0, J.stop ? mg_run_stopped_reason() : NULL);
}

bool mg_java_ended(int *status, const char **reason)
{
    if (!J.ended) return false;
    if (status) *status = J.end_status;
    if (reason) *reason = J.end_reason;
    return true;
}

bool mg_java_background_work_active(void)
{
    return mg_atomic_cas(&J.background_work, 0, 0) != 0;
}

/*
 * The Android the app is made for, as the package manager reads it: its manifest's target, else its minimum, else Android 1.
 * (YouTube 2.4.4, of 2011, names neither: made for Android 1 so, it has the Apache HTTP client below, without which it ended
 * at its start on NoClassDefFoundError: org/apache/http/params/BasicHttpParams.)
 */
static int target_sdk(const mg_apk_info *info)
{
    return info->target_sdk > 0 ? info->target_sdk : info->min_sdk > 0 ? info->min_sdk : 1;
}

/*
 * Whether the app gets Android's old Apache HTTP client, org.apache.http.legacy, on its class path: as Android 9's package
 * manager gives it -- to an app whose manifest asks for it (<uses-library>, required or not) and to every app that targets
 * an Android before 9 (OrgApacheHttpLegacyUpdater). Since Android 9 it is not on the boot class path, so an app that has
 * its own copy of those classes and asks for neither keeps its own.
 */
static bool apache_http_wanted(const mg_apk_info *info)
{
    int i;
    if (target_sdk(info) < 28) return true;
    for (i = 0; i < info->nuses_libraries; i++)
        if (!strcmp(info->uses_libraries[i], "org.apache.http.legacy")) return true;
    return false;
}

/*
 * Whether the app gets android.test.base -- JUnit 3's junit.framework and Android's android.test base classes -- on its class
 * path, as the package manager of Android 14, the Android Megler says it is, gives it (AndroidTestBaseUpdater): to every app
 * that targets Android 10 or before, and to one whose manifest asks for it or for android.test.runner, which is built on it
 * (<uses-library>, required or not). Up to Android 9 those classes were on the boot class path, every app's; an app made
 * for Android 11 or later that asks for neither keeps its own copy of them, or has none.
 */
static bool test_base_wanted(const mg_apk_info *info)
{
    int i;
    if (target_sdk(info) <= 29) return true;
    for (i = 0; i < info->nuses_libraries; i++)
        if (!strcmp(info->uses_libraries[i], "android.test.base") || !strcmp(info->uses_libraries[i], "android.test.runner")) return true;
    return false;
}

static bool java_start(const megler_run_config *config, const mg_apk_info *info)
{
    mg_stat st;
    char *probe;
    int i;
    memset(&J, 0, sizeof(J));
    mg_lock_init(&J.lock);
    J.config = config;
    J.root = config->android_root && config->android_root[0] ? mg_strdup(config->android_root) : mg_sprintf("%s/android", megler_package_dir());
    mg_strlcpy(J.activity, info->activity, sizeof(J.activity));
    mg_strlcpy(J.application, info->application, sizeof(J.application));
    mg_strlcpy(J.package, info->package, sizeof(J.package));
    J.apache_http = apache_http_wanted(info);
    J.test_base = test_base_wanted(info);
    J.platform_app = !strcmp(info->shared_user_id, "android.uid.system");
    /* The splits, in megler_run's order, which is info->splits' (run/mg_run.c): as many as the framework reads. */
    J.nsplits = config->split_count < info->nsplits ? config->split_count : info->nsplits;
    J.isolated_splits = info->isolated_splits;
    for (i = 0; i < J.nsplits; i++) {
        mg_strlcpy(J.split_names[i], info->splits[i], sizeof(J.split_names[0]));
        J.split_feature[i] = info->split_feature[i];
        J.split_parent[i] = info->split_parent[i];
    }
    /* The battery the app starts with is not news to it; what it becomes afterwards is (battery_news). */
    J.battery_changes = mg_battery_changes();
    mg_battery_read(&J.battery);
    probe = mg_sprintf("%s/framework/core-oj.dex", J.root);
    if (!mg_path_stat(probe, &st, NULL)) {
        mg_run_set_error("this app is Java, and the files to run Java (Android's libcore and the framework) are not in %s", J.root);
        free(probe);
        return false;
    }
    free(probe);
    if (!mg_run_is_headless() && !J.activity[0]) {
        mg_run_set_error("the manifest names no launcher activity");
        return false;
    }
    /*
     * The surface the app starts on: mg_run_start made it the config's, and a test that starts this driver without megler_run
     * has it made so here. A change from now on is the app's news at its next poll (surface_news), one said before this
     * included, for the framework reads the size as it starts.
     */
    if (!mg_run_active()) mg_run_surface_start(config->width, config->height, config->density_dpi, config->rotation);
    J.orientation = -2;
    {
        mg_surface sf;
        mg_run_surface(&sf);
        J.surface_seq = sf.seq;
        /* The device as the NDK describes it to the app's native code (AConfiguration): this surface. */
        mg_configuration_set(sf.width, sf.height, sf.density_dpi > 0 ? sf.density_dpi : 160);
    }
    /* A stack the size Android gives an app's main thread would be 8 MB; bytecode's frames are not on it, and 4 is room for libcore's native code. */
    mg_java_shortcuts_start();
    J.main = mg_thread_start(main_thread, NULL, 4u << 20, "android-main");
    if (!J.main) mg_java_shortcuts_stop();
    return J.main != NULL;
}

static void push_event_with_axes(int phase, int id, i32 x, i32 y, i32 vertical, i32 horizontal)
{
    u64 event_ms = mg_time_monotonic_ns() / 1000000u;
    mg_lock_acquire(&J.lock);
    if (J.nevents == MAX_EVENTS && (phase == EV_MOVE || phase == EV_WHEEL || phase == EV_HOVER_MOVE)) {
        /* Coalescible motion can be lost; other events evict old input unless only UI actions remain. */
        mg_lock_release(&J.lock);
        return;
    }
    if (J.nevents == MAX_EVENTS) {
        int drop = 0;
        while (drop < J.nevents && (J.events[4 * drop] == EV_UI || J.events[4 * drop] == EV_UI_TEXT)) drop++;
        if (drop == J.nevents) {
            if (phase == EV_MOUSE_BUTTONS) {
                J.mouse_buttons_event_pending = true;
                J.pending_mouse_buttons_event[0] = phase;
                J.pending_mouse_buttons_event[1] = id;
                J.pending_mouse_buttons_event[2] = x;
                J.pending_mouse_buttons_event[3] = y;
                J.pending_mouse_buttons_ms = event_ms;
                mg_lock_release(&J.lock);
                return;
            }
            mg_lock_release(&J.lock);
            mg_warn("java: input queue is full of UI actions; input event dropped");
            return;
        }
        memmove(J.events + 4 * drop, J.events + 4 * (drop + 1), sizeof(i32) * 4 * (MAX_EVENTS - drop - 1));
        memmove(J.event_ms + drop, J.event_ms + drop + 1, sizeof(J.event_ms[0]) * (MAX_EVENTS - drop - 1));
        memmove(J.event_axes + drop, J.event_axes + drop + 1, sizeof(J.event_axes[0]) * (MAX_EVENTS - drop - 1));
        J.nevents--;
    }
    J.event_ms[J.nevents] = event_ms;
    J.events[4 * J.nevents] = phase;
    J.events[4 * J.nevents + 1] = id;
    J.events[4 * J.nevents + 2] = x;
    J.events[4 * J.nevents + 3] = y;
    J.event_axes[J.nevents][0] = vertical;
    J.event_axes[J.nevents][1] = horizontal;
    J.nevents++;
    mg_lock_release(&J.lock);
}

static void push_event(int phase, int id, i32 x, i32 y)
{
    push_event_with_axes(phase, id, x, y, 0, 0);
}

static void java_scroll(float x, float y, float vertical, float horizontal, int meta_state)
{
    if (vertical == 0 && horizontal == 0) return;
    push_event_with_axes(EV_WHEEL, meta_state, bits_of(x), bits_of(y), bits_of(vertical), bits_of(horizontal));
}

static void java_hover(bool leaving, float x, float y, int meta_state)
{
    push_event(leaving ? EV_HOVER_EXIT : EV_HOVER_MOVE, meta_state, bits_of(x), bits_of(y));
}

static void java_mouse(int what, float x, float y, float amount)
{
    if (what != MEGLER_MOUSE_BUTTONS || !(amount >= 0 && amount <= 31) || amount != (int)amount) return;
    push_event(EV_MOUSE_BUTTONS, (int)amount, bits_of(x), bits_of(y));
}

static void java_touch(int phase, int pointer_id, float x, float y)
{
    if (phase < EV_DOWN || phase > EV_CANCEL) return;
    /* A finger on the app: a Back after it is the app's again, whatever it said of going to the back before. */
    if (phase == EV_DOWN && B.ready == 2 && B.late_ns) {
        mg_lock_acquire(&B.lock);
        B.late_ns = 0;
        mg_lock_release(&B.lock);
    }
    push_event(phase, pointer_id, bits_of(x), bits_of(y));
}

static void java_key_event(int android_keycode, bool down, int repeat_count, int meta_state, int scan_code)
{
    /* Back is its own event to the framework, once, when the key comes up; every other key is passed as it is. */
    if (android_keycode == 4) {
        if (!down) push_event(EV_BACK, 0, 0, 0);
    } else {
        push_event_with_axes(EV_KEY, android_keycode, down ? 1 : 0, repeat_count < 0 ? 0 : repeat_count,
                             meta_state, scan_code);
    }
}

/*
 * A key of one of the shell's devices (megler_device_key): EV_KEY as above, with the device plus one above bit 8 of x (0, as
 * every other key has, is the virtual keyboard's); its repeat is counted by megler.AppRunner from the downs it sees.
 */
static void java_device_key(int device_id, int android_keycode, bool down, int meta_state)
{
    if (android_keycode == 4 && device_id < MEGLER_DEVICE_ID_GAMEPADS) {
        if (!down) push_event(EV_BACK, 0, 0, 0);
        return;
    }
    if (device_id < 0 || device_id > 0xfffff) device_id = -1;
    push_event_with_axes(EV_KEY, android_keycode, (down ? 1 : 0) | (i32)((u32)(device_id + 1) << 8), -1, meta_state, 0);
}

/* Whether an event of that phase and id waits in the queue already (the main thread has not polled since). */
static bool event_queued(int phase, int id)
{
    int i;
    bool found = false;
    mg_lock_acquire(&J.lock);
    for (i = 0; i < J.nevents && !found; i++) found = J.events[4 * i] == phase && J.events[4 * i + 1] == id;
    mg_lock_release(&J.lock);
    return found;
}

/* A game controller's axes changed: EV_JOY, which megler.AppRunner reads the axes of as they are when it gets there; one
   waiting for a device already is enough, as Android merges the moves an app has not taken. */
static void java_gamepad_axes(int device_id)
{
    if (!event_queued(EV_JOY, device_id)) push_event(EV_JOY, device_id, 0, 0);
}

/* The shell's devices changed: EV_DEVICES, and the framework reads the list again (Native.inputDevices). */
static void java_devices_changed(void)
{
    if (!event_queued(EV_DEVICES, 0)) push_event(EV_DEVICES, 0, 0, 0);
}

static void java_key(int android_keycode, bool down)
{
    java_key_event(android_keycode, down, 0, 0, 0);
}

static void java_set_paused(bool paused) { push_event(EV_HOST_PAUSE, paused ? 1 : 0, 0, 0); }

/* Whether there is a Java app for the keyboard to talk to. */
static bool java_runs(void) { return J.config && J.main && !J.ended; }

bool mg_java_ui_action(int id, int action, int value)
{
    bool queued = false;
    if (id <= 0 || !java_runs()) return false;
    if (action == MEGLER_UI_WEBVIEW_PROFILE) {
        if (value < 0 || value > 7) return false;
        webview_profile_reply(id, value);
        return true;
    }
    if (action < MEGLER_UI_SELECT || action > MEGLER_UI_FAILED) return false;
    if (action == MEGLER_UI_FAILED) webview_profile_reply(id, -1);
    mg_lock_acquire(&J.lock);
    if (J.nevents < MAX_EVENTS) {
        int n = J.nevents++;
        J.event_ms[n] = mg_time_monotonic_ns() / 1000000u;
        J.events[4 * n] = EV_UI;
        J.events[4 * n + 1] = id;
        J.events[4 * n + 2] = action;
        J.events[4 * n + 3] = value;
        J.event_axes[n][0] = J.event_axes[n][1] = 0;
        queued = true;
    }
    mg_lock_release(&J.lock);
    if (!queued) mg_warn("java: UI action queue is full");
    return queued;
}

bool mg_java_ui_text_action(int id, const char *payload)
{
    bool queued = false;
    if (id <= 0 || !payload || strlen(payload) > MEGLER_UI_MAX_PAYLOAD_BYTES || !java_runs()) return false;
    mg_lock_acquire(&J.lock);
    if (!J.ended && J.nevents < MAX_EVENTS) {
        int slot;
        for (slot = 0; slot < 64 && J.ui_text[slot]; ++slot) {}
        if (slot < 64) {
            J.ui_text[slot] = mg_strdup(payload);
            if (J.ui_text[slot]) {
                int n = J.nevents++;
                J.event_ms[n] = mg_time_monotonic_ns() / 1000000u;
                J.events[4 * n] = EV_UI_TEXT;
                J.events[4 * n + 1] = id;
                J.events[4 * n + 2] = slot;
                J.events[4 * n + 3] = 0;
                J.event_axes[n][0] = J.event_axes[n][1] = 0;
                queued = true;
            }
        }
    }
    mg_lock_release(&J.lock);
    if (!queued) mg_warn("java: native text action queue is full; caller must retry");
    return queued;
}

/*
 * One thing the keyboard sent, queued for megler.InputMethods. The first that arrives is said in the log, with whether it was
 * queued, so that a phone's log shows where typed text was lost: the shell says that it sent it, this that the core queued it,
 * and the framework (the overlay's InputMethods) where it went. Never the text itself.
 */
static void push_text(const char *kind, const char *utf8)
{
    static volatile i32 said;
    char *item;
    bool queued = false;
    if (!java_runs()) {
        mg_note_once("java: the keyboard sent something while no Java app runs: it is dropped");
        return;
    }
    item = mg_sprintf("%s%s", kind, utf8 ? utf8 : "");
    mg_lock_acquire(&J.lock);
    if (J.ntext < MAX_TEXT) {
        J.text[J.ntext++] = item;
        queued = true;
    }
    mg_lock_release(&J.lock);
    /* (Said before the event is queued, so that it comes before what the framework says of it.) */
    if (kind[0] != 'h' && mg_atomic_cas(&said, 0, 1) == 0)
        mg_info("java: the first thing the keyboard sent (%s) reached the core %s", kind[0] == 't' ? "text" : kind[0] == 'd' ? "a Backspace" : "an Enter",
                queued ? "and waits for the app's main thread" : "and is dropped: the app has not taken what was sent before");
    if (queued) push_event(EV_TEXT, 0, 0, 0);
    else free(item);                   /* the app has not taken five hundred of them: it is not listening */
}

void mg_java_text(const char *utf8)
{
    if (utf8 && utf8[0]) push_text("t", utf8);
}

/* A message or a call for megler.Phone: queued with its event, or dropped (no Java app, or it takes none). What it says never goes in the log. */
static void push_phone(char *item, const char *what)
{
    bool queued = false;
    if (!java_runs()) {
        mg_info("java: %s, while no Java app runs: not given to an app", what);
        free(item);
        return;
    }
    mg_lock_acquire(&J.lock);
    if (J.nphone < MAX_PHONE) {
        J.phone[J.nphone++] = item;
        queued = true;
    }
    mg_lock_release(&J.lock);
    mg_info("java: %s%s", what, queued ? ", for the app" : ", and the app has not taken the ones before: dropped");
    if (queued) push_event(EV_PHONE, 0, 0, 0);
    else free(item);
}

/* A line of an item may not hold the line end that ends it. */
static char *one_line(const char *s)
{
    char *d = mg_strdup(s ? s : ""), *p;
    for (p = d; *p; p++)
        if (*p == '\n' || *p == '\r') *p = ' ';
    return d;
}

void mg_java_phone_sms(const char *from, const char *body, i64 time_ms)
{
    char *who = one_line(from);
    push_phone(mg_sprintf("s%lld\n%s\n%s", (long long)time_ms, who, body ? body : ""), "the phone has a text message");
    free(who);
}

void mg_java_phone_call(const char *number, i64 time_ms, int type, int duration_s)
{
    static const char *const kinds[] = { "a call", "an incoming call", "an outgoing call", "a missed call", "a call", "a rejected call" };
    char *who = one_line(number), *what;
    what = mg_sprintf("the phone's history has %s", kinds[type >= 0 && type <= 5 ? type : 0]);
    push_phone(mg_sprintf("c%lld\n%d\n%d\n%s", (long long)time_ms, type, duration_s < 0 ? 0 : duration_s, who), what);
    free(what);
    free(who);
}

/*
 * The answer of the phone's picker or camera (megler_pick_done): queued for megler.Pickers with its event, or dropped (no Java
 * app, or it has not taken sixteen before). The log has what came back -- how many files, their extensions -- and no names.
 */
void mg_java_picked(unsigned id, int status, int count, const char *const *names)
{
    static const char *const said[] = { "", "the user backed out", "Windows could not" };
    char *item, *exts, files[32] = "";
    int i, kept = 0;
    bool queued = false;
    if (status < MEGLER_PICK_OK || status > MEGLER_PICK_FAILED) status = MEGLER_PICK_FAILED;
    if (status != MEGLER_PICK_OK || count < 0 || !names) count = 0;
    item = mg_sprintf("%u\n%d\n", id, status);
    exts = mg_strdup("");
    for (i = 0; i < count; i++) {
        const char *name = names[i];
        char *more;
        /* (A name, not a path: nothing that would take the app's provider out of the request's folder.) */
        if (!name || !name[0] || strchr(name, '/') || strchr(name, '\\') || strchr(name, '\n') || !strcmp(name, ".") || !strcmp(name, "..")) continue;
        more = mg_sprintf("%s%s\n", item, name);
        free(item);
        item = more;
        more = mg_sprintf("%s%s%s", exts, kept ? " " : "", extension_of(name));
        free(exts);
        exts = more;
        kept++;
    }
    if (status == MEGLER_PICK_OK && kept == 0) {
        /* Picked, and nothing usable came: as Windows not managing it. */
        free(item);
        item = mg_sprintf("%u\n%d\n", id, MEGLER_PICK_FAILED);
        status = MEGLER_PICK_FAILED;
    }
    if (status == MEGLER_PICK_OK) snprintf(files, sizeof(files), "%d file%s: ", kept, kept == 1 ? "" : "s");
    if (!java_runs()) {
        mg_info("java: the phone's answer to request %u came while no Java app runs: dropped", id);
        free(item);
        free(exts);
        return;
    }
    mg_lock_acquire(&J.lock);
    if (J.npicked < MAX_PICKED) {
        J.picked[J.npicked++] = item;
        queued = true;
    }
    mg_lock_release(&J.lock);
    mg_info("java: the phone's answer to request %u: %s%s%s%s", id, said[status], files, status == MEGLER_PICK_OK ? exts : "",
            queued ? "" : ", and the app has not taken the ones before: dropped");
    free(exts);
    if (queued) push_event(EV_PICKED, (int)id, 0, 0);
    else free(item);
}

void mg_java_text_key(int key)
{
    /* Android's key codes for the keys that go to the field as a hardware keyboard's would. */
    static const int codes[] = { 0, 0, 0, 112 /* FORWARD_DEL */, 21, 22, 19, 20 /* DPAD_LEFT, RIGHT, UP, DOWN */, 122, 123 /* MOVE_HOME, MOVE_END */ };
    if (key == MEGLER_TEXT_BACKSPACE) push_text("d", NULL);
    /*
     * Enter is a new line where the field said so when the keyboard was shown for it, and typed as one. (The framework's
     * own "e" would decide it again, and decides it the wrong way round: megler.InputMethods makes a new line only where
     * IME_FLAG_NO_ENTER_ACTION is not set, which is never in a field of several lines.) Anywhere else it is the editor's
     * action.
     */
    else if (key == MEGLER_TEXT_ENTER) push_text(J.enter_newline ? "t\n" : "e", NULL);
    else if (key >= MEGLER_TEXT_DELETE && key <= MEGLER_TEXT_END && java_runs()) {
        push_event(EV_KEY, codes[key], 1, 0);
        push_event(EV_KEY, codes[key], 0, 0);
    }
}

void mg_java_keyboard_closed(void) { push_text("h", NULL); }

void mg_java_keyboard_height(int pixels)
{
    if (!java_runs()) return;
    mg_atomic_xchg(&J.keyboard_height, pixels > 0 ? pixels : 0);
    push_event(EV_INSETS, 0, 0, 0);
}

void mg_java_set_theme(uint32_t accent_argb, bool night)
{
    mg_atomic_xchg(&g_theme_accent, (i32)accent_argb);
    mg_atomic_xchg(&g_theme_night, night ? 1 : 0);
}

void mg_java_set_theme_background(uint32_t background_argb)
{
    mg_atomic_xchg(&g_theme_background, (i32)background_argb);
}

void mg_java_set_native_ui(bool enabled)
{
    mg_atomic_xchg(&g_native_ui_disabled, enabled ? 0 : 1);
}

void megler_set_material_you_colors(const uint32_t *light, const uint32_t *dark)
{
    mg_lock_acquire(&g_material_colors_lock);
    g_material_colors_ready = light && dark;
    if (g_material_colors_ready) {
        memcpy(g_material_colors, light, MEGLER_MATERIAL_COLOR_COUNT * sizeof(*light));
        memcpy(g_material_colors + MEGLER_MATERIAL_COLOR_COUNT, dark, MEGLER_MATERIAL_COLOR_COUNT * sizeof(*dark));
    }
    mg_lock_release(&g_material_colors_lock);
}

void mg_java_set_insets(int left, int top, int right, int bottom)
{
    int in[4], i;
    bool changed = false;
    in[0] = left; in[1] = top; in[2] = right; in[3] = bottom;
    for (i = 0; i < 4; i++) {
        if (in[i] < 0) in[i] = 0;
        if (mg_atomic_xchg(&g_bar_insets[i], in[i]) != in[i]) changed = true;
    }
    if (changed && java_runs()) push_event(EV_INSETS, 0, 0, 0);
}

static void java_stop(void)
{
    /* Before the main loop runs there is nobody to ask. */
    mg_atomic_cas(&J.stop, 0, 1);
}

static int java_back(unsigned quiet_ms, unsigned max_ms)
{
    const u64 ms = 1000000ull, start = mg_time_monotonic_ns();
    u64 quiet_from = 0;
    int verdict = MEGLER_BACK_TAKEN;
    bool answered;
    u32 seq;
    if (!java_runs()) return MEGLER_BACK_TAKEN;
    back_init();
    mg_lock_acquire(&B.lock);
    if (B.late_ns && start - B.late_ns < 5000 * ms) {
        B.late_ns = 0;
        mg_lock_release(&B.lock);
        mg_info("java: Back after the app went to the back by itself: the system's, not the app's");
        return MEGLER_BACK_LEAVE;
    }
    B.late_ns = 0;
    seq = ++B.sent;
    if (!seq) seq = ++B.sent;
    B.waiting = true;
    mg_lock_release(&B.lock);
    push_event(EV_BACK, (int)seq, 0, 0);
    mg_lock_acquire(&B.lock);
    for (;;) {
        u64 now = mg_time_monotonic_ns(), until = start + (u64)max_ms * ms;
        if (B.left == seq) {
            verdict = MEGLER_BACK_LEAVE;
            break;
        }
        /* The app ended while its Back was waited for: one that finishes its last activity a moment after the key
           (CoolReader posts it), which said it had shown nothing new. */
        if (J.exited) {
            verdict = MEGLER_BACK_ENDED;
            break;
        }
        if (B.answered == seq) {
            if (B.answer == BACK_TO_BACK) verdict = MEGLER_BACK_LEAVE;
            else if (B.answer == BACK_ENDED) verdict = MEGLER_BACK_ENDED;
            if (B.answer != BACK_QUIET) break;
            if (!quiet_from) quiet_from = now;
            if (quiet_from + (u64)quiet_ms * ms < until) until = quiet_from + (u64)quiet_ms * ms;
        }
        /* No answer in time, or nothing more within quiet_ms of a quiet one: the app's. */
        if (now >= until) break;
        mg_cond_wait_ns(&B.cond, &B.lock, until - now);
    }
    answered = B.answered == seq;
    B.waiting = false;
    mg_lock_release(&B.lock);
    mg_info("java: Back: %s, in %u ms", verdict == MEGLER_BACK_LEAVE ? "the app went to the back" : verdict == MEGLER_BACK_ENDED ? "the app ended its last activity"
            : quiet_from ? "the app showed nothing new" : answered ? "the app took it" : "no answer in time", (unsigned)((mg_time_monotonic_ns() - start) / ms));
    return verdict;
}

const mg_driver mg_driver_java = { "java", java_start, java_touch, java_key, java_set_paused, NULL, java_stop, java_back, NULL,
                                    java_scroll, java_hover, java_mouse, java_key_event,
                                    java_device_key, java_gamepad_axes, java_devices_changed };
