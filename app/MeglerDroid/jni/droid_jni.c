/*
 * The Android shell's native half: org.megler.droid.Native's methods (registered in JNI_OnLoad), what the core asks of
 * the phone handed to Native's static methods in Java, and the threads of the core attached to the host's Java VM.
 */
#include "droid_shell.h"

#include <android/native_window_jni.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

JavaVM *g_droid_vm;
int g_droid_api;

static jclass g_native;
static jmethodID m_on_media_state, m_on_media_metadata;
static jmethodID m_on_keyboard, m_on_orientation, m_on_keep_awake, m_on_bars, m_on_open_url, m_on_share_text, m_on_launch_app,
    m_on_install_apk, m_on_permission, m_on_exit;

/* --------------------------------------------------------------- threads */

static pthread_key_t g_env_key;
static pthread_once_t g_env_once = PTHREAD_ONCE_INIT;

static void env_end(void *p)
{
    (void)p;
    /* A thread of the core's that the VM was given is let go of as it ends (DetachCurrentThread wants that). */
    if (g_droid_vm) (*g_droid_vm)->DetachCurrentThread(g_droid_vm);
}

static void env_key(void) { pthread_key_create(&g_env_key, env_end); }

JNIEnv *droid_env(void)
{
    JNIEnv *env = NULL;
    if (!g_droid_vm) return NULL;
    if ((*g_droid_vm)->GetEnv(g_droid_vm, (void **)&env, JNI_VERSION_1_6) == JNI_OK) return env;
    {
        JavaVMAttachArgs args;
        args.version = JNI_VERSION_1_6;
        args.name = "megler";
        args.group = NULL;
        if ((*g_droid_vm)->AttachCurrentThreadAsDaemon(g_droid_vm, &env, &args) != JNI_OK) return NULL;
    }
    pthread_once(&g_env_once, env_key);
    pthread_setspecific(g_env_key, (void *)1);
    return env;
}

bool droid_check(JNIEnv *env, const char *what)
{
    if (!env || !(*env)->ExceptionCheck(env)) return false;
    droid_err("Java threw in %s:", what);
    (*env)->ExceptionDescribe(env);
    (*env)->ExceptionClear(env);
    return true;
}

static char *utf(JNIEnv *env, jstring s)
{
    const char *c;
    char *copy;
    if (!s) return NULL;
    c = (*env)->GetStringUTFChars(env, s, NULL);
    if (!c) return NULL;
    copy = strdup(c);
    (*env)->ReleaseStringUTFChars(env, s, c);
    return copy;
}

static jstring jstr(JNIEnv *env, const char *s) { return s ? (*env)->NewStringUTF(env, s) : NULL; }

/* ------------------------------------------------------------------ log */

static pthread_mutex_t g_log_lock = PTHREAD_MUTEX_INITIALIZER;
static FILE *g_log_file;

static void MEGLER_CB on_log(int level, const char *line, void *user)
{
    static const int prio[] = { ANDROID_LOG_DEBUG, ANDROID_LOG_INFO, ANDROID_LOG_WARN, ANDROID_LOG_ERROR };
    (void)user;
    __android_log_write(prio[level >= 0 && level <= 3 ? level : 1], DROID_TAG, line);
    if (g_log_file) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        pthread_mutex_lock(&g_log_lock);
        fprintf(g_log_file, "%ld.%03ld %c %s\n", (long)ts.tv_sec, ts.tv_nsec / 1000000L, "DIWE"[level >= 0 && level <= 3 ? level : 1], line);
        fflush(g_log_file);
        pthread_mutex_unlock(&g_log_lock);
    }
}

/* ------------------------------------------------- what the app asks */

#define CALL_NATIVE(kind, method, ...)                                                                                         \
    do {                                                                                                                       \
        JNIEnv *env_ = droid_env();                                                                                            \
        if (env_ && (method)) {                                                                                                \
            (*env_)->CallStatic##kind##Method(env_, g_native, (method), __VA_ARGS__);                                          \
            droid_check(env_, #method);                                                                                        \
        }                                                                                                                      \
    } while (0)

static void MEGLER_CB keyboard_show(void *user, int kind, int flags, int enter)
{
    (void)user;
    CALL_NATIVE(Void, m_on_keyboard, (jboolean)JNI_TRUE, (jint)kind, (jint)flags, (jint)enter);
}

static void MEGLER_CB keyboard_hide(void *user)
{
    (void)user;
    CALL_NATIVE(Void, m_on_keyboard, (jboolean)JNI_FALSE, (jint)0, (jint)0, (jint)0);
}

static void MEGLER_CB display_orientation(void *user, int requested)
{
    (void)user;
    CALL_NATIVE(Void, m_on_orientation, (jint)requested);
}

/* The app's media session (megler_media_session_host): Native.onMediaState / onMediaMetadata, for MediaKeeper. */
static void MEGLER_CB media_state(void *user, int state, long long actions)
{
    (void)user;
    CALL_NATIVE(Void, m_on_media_state, (jint)state, (jlong)actions);
}

static void MEGLER_CB media_metadata(void *user, const char *title, const char *artist, const char *album, const uint32_t *art, int art_w,
                                     int art_h)
{
    JNIEnv *env = droid_env();
    jstring t, a, b;
    jintArray pixels = NULL;
    (void)user;
    if (!env || !m_on_media_metadata) return;
    t = title ? (*env)->NewStringUTF(env, title) : NULL;
    a = artist ? (*env)->NewStringUTF(env, artist) : NULL;
    b = album ? (*env)->NewStringUTF(env, album) : NULL;
    if (art && art_w > 0 && art_h > 0 && art_w <= 256 && art_h <= 256) {
        pixels = (*env)->NewIntArray(env, art_w * art_h);
        if (pixels) (*env)->SetIntArrayRegion(env, pixels, 0, art_w * art_h, (const jint *)art);
    }
    (*env)->ExceptionClear(env);
    (*env)->CallStaticVoidMethod(env, g_native, m_on_media_metadata, t, a, b, pixels, (jint)art_w, (jint)art_h);
    droid_check(env, "onMediaMetadata");
    if (t) (*env)->DeleteLocalRef(env, t);
    if (a) (*env)->DeleteLocalRef(env, a);
    if (b) (*env)->DeleteLocalRef(env, b);
    if (pixels) (*env)->DeleteLocalRef(env, pixels);
}

static void MEGLER_CB display_awake(void *user, bool on)
{
    (void)user;
    CALL_NATIVE(Void, m_on_keep_awake, (jboolean)on);
}

static void MEGLER_CB bars_wanted(void *user, int bars)
{
    (void)user;
    CALL_NATIVE(Void, m_on_bars, (jint)bars);
}

static void MEGLER_CB open_url(void *user, const char *uri)
{
    JNIEnv *env = droid_env();
    jstring u;
    (void)user;
    if (!env) return;
    u = jstr(env, uri);
    CALL_NATIVE(Void, m_on_open_url, u);
    (*env)->DeleteLocalRef(env, u);
}

static void MEGLER_CB share_text(void *user, const char *text, const char *subject)
{
    JNIEnv *env = droid_env();
    jstring t, s;
    (void)user;
    if (!env) return;
    t = jstr(env, text);
    s = jstr(env, subject);
    CALL_NATIVE(Void, m_on_share_text, t, s);
    (*env)->DeleteLocalRef(env, t);
    if (s) (*env)->DeleteLocalRef(env, s);
}

static bool MEGLER_CB launch_app(void *user, const char *package, const char *activity)
{
    JNIEnv *env = droid_env();
    jstring p, a;
    jboolean r;
    (void)user;
    if (!env || !m_on_launch_app) return false;
    p = jstr(env, package);
    a = jstr(env, activity);
    r = (*env)->CallStaticBooleanMethod(env, g_native, m_on_launch_app, p, a);
    if (droid_check(env, "onLaunchApp")) r = JNI_FALSE;
    (*env)->DeleteLocalRef(env, p);
    if (a) (*env)->DeleteLocalRef(env, a);
    return r;
}

static bool MEGLER_CB install_apk(void *user, const char *host_path, const char *name)
{
    JNIEnv *env = droid_env();
    jstring p, n;
    jboolean r;
    (void)user;
    if (!env || !m_on_install_apk) return false;
    p = jstr(env, host_path);
    n = jstr(env, name);
    r = (*env)->CallStaticBooleanMethod(env, g_native, m_on_install_apk, p, n);
    if (droid_check(env, "onInstallApk")) r = JNI_FALSE;
    (*env)->DeleteLocalRef(env, p);
    if (n) (*env)->DeleteLocalRef(env, n);
    return r;
}

static int MEGLER_CB permission(void *user, const char *group, bool ask)
{
    JNIEnv *env = droid_env();
    jstring g;
    jint r;
    (void)user;
    if (!env || !m_on_permission) return MEGLER_PERMISSION_GRANTED;
    g = jstr(env, group);
    r = (*env)->CallStaticIntMethod(env, g_native, m_on_permission, g, (jboolean)ask);
    if (droid_check(env, "onPermission")) r = MEGLER_PERMISSION_GRANTED;
    (*env)->DeleteLocalRef(env, g);
    return r;
}

static void MEGLER_CB on_exit(void *user, int status, const char *reason)
{
    JNIEnv *env = droid_env();
    jstring r;
    (void)user;
    on_log(reason ? MEGLER_LOG_WARN : MEGLER_LOG_INFO, reason ? reason : "the app has ended", NULL);
    if (!env) return;
    r = jstr(env, reason);
    CALL_NATIVE(Void, m_on_exit, (jint)status, r);
    if (r) (*env)->DeleteLocalRef(env, r);
}

/* -------------------------------------------------------- OpenGL ES */

/* core/src/ndk/mg_egl.h: where the core's EGL and GLES come from (ANGLE's DLLs on Windows). */
void mg_egl_set_provider(void *(*resolve)(const char *name));

static void *g_host_egl, *g_host_gles;

/*
 * The phone's own EGL and OpenGL ES as the app's (docs/ANDROID.md, "OpenGL ES"): the same ABI as the app's code, so the
 * core's wrappers call them as they are. The core takes an EGL that is not ANGLE's the way it takes Mesa's (the flag
 * egl-default-display, which the profile writes): the default display, window surfaces as pbuffers taking turns, their
 * frames read back and composed with the views. Extensions' functions are the libraries' exports (Android's libGLESv2
 * exports those of its gl2ext.h); EGL's own through eglGetProcAddress, which answers NULL for a name it does not know.
 */
static void *host_gl(const char *name)
{
    void *p = NULL;
    if (!g_host_egl) g_host_egl = dlopen("libEGL.so", RTLD_NOW | RTLD_LOCAL);
    if (!g_host_gles) g_host_gles = dlopen("libGLESv2.so", RTLD_NOW | RTLD_LOCAL);
    if (g_host_egl) p = dlsym(g_host_egl, name);
    if (!p && g_host_gles) p = dlsym(g_host_gles, name);
    if (!p && g_host_egl && name[0] == 'e' && name[1] == 'g' && name[2] == 'l') {
        typedef void *(*fn_proc)(const char *);
        fn_proc get = (fn_proc)dlsym(g_host_egl, "eglGetProcAddress");
        if (get) p = get(name);
    }
    return p;
}

/* ------------------------------------------------------------ natives */

static jboolean JNICALL n_init(JNIEnv *env, jclass c, jstring data_dir, jstring package_dir, jstring storage_dir, jstring log_path, jint api)
{
    megler_config cfg;
    char *data = utf(env, data_dir), *pkg = utf(env, package_dir), *storage = utf(env, storage_dir), *log = utf(env, log_path);
    jboolean ok;
    (void)c;
    g_droid_api = api;
    if (log) {
        g_log_file = fopen(log, "we");
        free(log);
    }
    memset(&cfg, 0, sizeof(cfg));
    /* (Kept for the process's life: the core holds on to the strings.) */
    cfg.data_dir = data;
    cfg.package_dir = pkg;
    cfg.storage_dir = storage;
    cfg.log = on_log;
    ok = megler_init(&cfg) ? JNI_TRUE : JNI_FALSE;
    droid_info("Megler %s on Android API %d: %s", megler_version(), (int)api, ok ? "ready" : "this process cannot run Android code");
    return ok;
}

static jstring JNICALL n_version(JNIEnv *env, jclass c)
{
    (void)c;
    return jstr(env, megler_version());
}

static jstring JNICALL n_apk_report(JNIEnv *env, jclass c, jstring apk, jstring splits)
{
    char *a = utf(env, apk), *s = utf(env, splits), *json;
    jstring r;
    (void)c;
    json = s ? megler_apk_report_splits(a, s) : megler_apk_report(a);
    r = jstr(env, json);
    megler_free(json);
    free(a);
    free(s);
    return r;
}

static jbyteArray JNICALL n_apk_icon(JNIEnv *env, jclass c, jstring apk, jstring splits)
{
    char *a = utf(env, apk), *s = utf(env, splits);
    uint8_t *data = NULL;
    size_t size = 0;
    jbyteArray r = NULL;
    (void)c;
    if (s ? megler_apk_icon_splits(a, s, &data, &size) : megler_apk_icon(a, &data, &size)) {
        r = (*env)->NewByteArray(env, (jsize)size);
        if (r) (*env)->SetByteArrayRegion(env, r, 0, (jsize)size, (const jbyte *)data);
    }
    megler_free(data);
    free(a);
    free(s);
    return r;
}

static jstring JNICALL n_bundle_unpack(JNIEnv *env, jclass c, jstring bundle, jstring apk, jstring splits, jint dpi, jstring langs)
{
    char *b = utf(env, bundle), *a = utf(env, apk), *s = utf(env, splits), *l = utf(env, langs), *json;
    jstring r;
    (void)c;
    json = megler_bundle_unpack(b, a, s, dpi, l, NULL, NULL);
    r = jstr(env, json);
    megler_free(json);
    free(b);
    free(a);
    free(s);
    free(l);
    return r;
}

static jboolean JNICALL n_run(JNIEnv *env, jclass c, jstring apk, jstring splits, jstring root, jstring apps, jstring gms_apk,
                              jstring gms_splits, jstring gsf_apk, jint width, jint height, jint dpi, jint rotation, jobjectArray fonts,
                              jboolean host_gles)
{
    static megler_run_config cfg; /* (kept: the core reads it while the app runs) */
    static megler_host_font font_list[16];
    int i, nfonts = 0;
    (void)c;
    memset(&cfg, 0, sizeof(cfg));
    cfg.apk_path = utf(env, apk);
    cfg.splits_dir = utf(env, splits);
    cfg.android_root = utf(env, root);
    cfg.apps_dir = utf(env, apps);
    /* Google Play services (Google's own as an app of Megler's, or microG's published service) and their splits, and Google
       Services Framework: the shell's choice (PlayerActivity.services), as the Windows player makes it. */
    cfg.gms_apk_path = utf(env, gms_apk);
    cfg.gms_splits_dir = utf(env, gms_splits);
    cfg.gsf_apk_path = utf(env, gsf_apk);
    cfg.width = width;
    cfg.height = height;
    cfg.density_dpi = dpi;
    cfg.rotation = rotation;
    droid_window_size(width, height);
    cfg.window = droid_window_host();
    cfg.audio = droid_audio_host();
    cfg.codec = droid_codec_host();
    cfg.gfx = droid_gfx_host();
    cfg.keyboard.show = keyboard_show;
    cfg.keyboard.hide = keyboard_hide;
    cfg.display.orientation = display_orientation;
    cfg.media_session.state = media_state;
    cfg.media_session.metadata = media_metadata;
    cfg.display.keep_awake = display_awake;
    cfg.display.window_awake = display_awake;
    cfg.bars.wanted = bars_wanted;
    cfg.system.open_url = open_url;
    cfg.system.share_text = share_text;
    cfg.system.launch_app = launch_app;
    cfg.system.install_apk = install_apk;
    cfg.system.permission = permission;
    /* The device's own fonts after Android's: "path|index|langs" each (Native.java picks them out of /system/fonts). */
    if (fonts) {
        int n = (*env)->GetArrayLength(env, fonts);
        for (i = 0; i < n && nfonts < (int)(sizeof(font_list) / sizeof(font_list[0])); i++) {
            jstring s = (jstring)(*env)->GetObjectArrayElement(env, fonts, i);
            char *spec = utf(env, s), *bar1, *bar2;
            if (s) (*env)->DeleteLocalRef(env, s);
            if (!spec || !(bar1 = strchr(spec, '|')) || !(bar2 = strchr(bar1 + 1, '|'))) {
                free(spec);
                continue;
            }
            *bar1 = *bar2 = 0;
            font_list[nfonts].path = spec;
            font_list[nfonts].index = atoi(bar1 + 1);
            font_list[nfonts].langs = bar2 + 1;
            nfonts++;
        }
    }
    cfg.host_fonts = nfonts ? font_list : NULL;
    cfg.host_font_count = nfonts;
    cfg.on_exit = on_exit;
    if (host_gles) mg_egl_set_provider(host_gl);
    return megler_run(&cfg) ? JNI_TRUE : JNI_FALSE;
}

static jstring JNICALL n_last_error(JNIEnv *env, jclass c)
{
    (void)c;
    return jstr(env, megler_last_error());
}

static void JNICALL n_surface_created(JNIEnv *env, jclass c, jobject surface)
{
    (void)c;
    droid_window_set(env, surface);
}

static void JNICALL n_surface_destroyed(JNIEnv *env, jclass c)
{
    (void)env;
    (void)c;
    droid_window_clear();
}

static void JNICALL n_set_surface(JNIEnv *env, jclass c, jint w, jint h, jint dpi, jint rotation)
{
    (void)env;
    (void)c;
    droid_window_size(w, h);
    megler_set_surface(w, h, dpi, rotation);
}

static void JNICALL n_touch(JNIEnv *env, jclass c, jint phase, jint id, jfloat x, jfloat y)
{
    (void)env;
    (void)c;
    megler_touch(phase, id, x, y);
}

static void JNICALL n_key(JNIEnv *env, jclass c, jint code, jboolean down, jint meta)
{
    (void)env;
    (void)c;
    megler_key_meta(code, down, meta);
}

static void JNICALL n_mouse(JNIEnv *env, jclass c, jint what, jfloat x, jfloat y, jfloat amount)
{
    (void)env;
    (void)c;
    megler_mouse(what, x, y, amount);
}

static jint JNICALL n_back(JNIEnv *env, jclass c)
{
    (void)env;
    (void)c;
    return megler_back(300, 2000);
}

static void JNICALL n_text_commit(JNIEnv *env, jclass c, jstring text)
{
    char *t = utf(env, text);
    (void)c;
    if (t) megler_text_commit(t);
    free(t);
}

static void JNICALL n_text_key(JNIEnv *env, jclass c, jint key)
{
    (void)env;
    (void)c;
    megler_text_key(key);
}

static void JNICALL n_keyboard_closed(JNIEnv *env, jclass c)
{
    (void)env;
    (void)c;
    megler_keyboard_closed();
}

static void JNICALL n_keyboard_height(JNIEnv *env, jclass c, jint px)
{
    (void)env;
    (void)c;
    megler_keyboard_height(px);
}

static void JNICALL n_insets(JNIEnv *env, jclass c, jint l, jint t, jint r, jint b)
{
    (void)env;
    (void)c;
    megler_set_insets(l, t, r, b);
}

static void JNICALL n_paused(JNIEnv *env, jclass c, jboolean paused)
{
    (void)env;
    (void)c;
    droid_audio_pause(paused);
    megler_set_paused(paused);
}

static void JNICALL n_focused(JNIEnv *env, jclass c, jboolean focused)
{
    (void)env;
    (void)c;
    megler_set_focused(focused);
}

static void JNICALL n_stop(JNIEnv *env, jclass c)
{
    (void)env;
    (void)c;
    megler_stop();
}

static jboolean JNICALL n_running(JNIEnv *env, jclass c)
{
    (void)env;
    (void)c;
    return megler_running();
}

static void JNICALL n_set_locale(JNIEnv *env, jclass c, jstring tag)
{
    char *t = utf(env, tag);
    (void)c;
    if (t) megler_set_locale(t);
    free(t);
}

static void JNICALL n_set_timezone(JNIEnv *env, jclass c, jstring id)
{
    char *t = utf(env, id);
    (void)c;
    if (t) megler_set_timezone(t);
    free(t);
}

static void JNICALL n_start_activity(JNIEnv *env, jclass c, jstring cls)
{
    char *t = utf(env, cls);
    (void)c;
    if (t) megler_start_activity(t);
    free(t);
}

static void MEGLER_CB selftest_line(const char *line, void *user)
{
    (void)user;
    on_log(MEGLER_LOG_INFO, line, NULL);
}

static jint JNICALL n_self_test(JNIEnv *env, jclass c)
{
    (void)env;
    (void)c;
    return megler_selftest(selftest_line, NULL);
}

/* The ABI this library is of: the self-test's guest libraries are that ABI's (PlayerActivity.selfTest). */
static jstring JNICALL n_abi(JNIEnv *env, jclass c)
{
    (void)c;
#if defined(__aarch64__)
    return jstr(env, "arm64-v8a");
#elif defined(__arm__)
    return jstr(env, "armeabi-v7a");
#elif defined(__x86_64__)
    return jstr(env, "x86_64");
#else
    return jstr(env, "x86");
#endif
}

static const JNINativeMethod g_methods[] = {
    { "abi", "()Ljava/lang/String;", (void *)n_abi },
    { "initCore", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;I)Z", (void *)n_init },
    { "version", "()Ljava/lang/String;", (void *)n_version },
    { "apkReport", "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;", (void *)n_apk_report },
    { "apkIcon", "(Ljava/lang/String;Ljava/lang/String;)[B", (void *)n_apk_icon },
    { "bundleUnpack", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;ILjava/lang/String;)Ljava/lang/String;", (void *)n_bundle_unpack },
    { "run", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;IIII[Ljava/lang/String;Z)Z",
      (void *)n_run },
    { "lastError", "()Ljava/lang/String;", (void *)n_last_error },
    { "surfaceCreated", "(Landroid/view/Surface;)V", (void *)n_surface_created },
    { "surfaceDestroyed", "()V", (void *)n_surface_destroyed },
    { "setSurface", "(IIII)V", (void *)n_set_surface },
    { "touch", "(IIFF)V", (void *)n_touch },
    { "key", "(IZI)V", (void *)n_key },
    { "mouse", "(IFFF)V", (void *)n_mouse },
    { "back", "()I", (void *)n_back },
    { "textCommit", "(Ljava/lang/String;)V", (void *)n_text_commit },
    { "textKey", "(I)V", (void *)n_text_key },
    { "keyboardClosed", "()V", (void *)n_keyboard_closed },
    { "keyboardHeight", "(I)V", (void *)n_keyboard_height },
    { "insets", "(IIII)V", (void *)n_insets },
    { "paused", "(Z)V", (void *)n_paused },
    { "focused", "(Z)V", (void *)n_focused },
    { "stop", "()V", (void *)n_stop },
    { "running", "()Z", (void *)n_running },
    { "setLocale", "(Ljava/lang/String;)V", (void *)n_set_locale },
    { "setTimezone", "(Ljava/lang/String;)V", (void *)n_set_timezone },
    { "startActivity", "(Ljava/lang/String;)V", (void *)n_start_activity },
    { "selfTest", "()I", (void *)n_self_test },
};

static jmethodID callback(JNIEnv *env, const char *name, const char *sig)
{
    jmethodID m = (*env)->GetStaticMethodID(env, g_native, name, sig);
    if (!m) {
        (*env)->ExceptionClear(env);
        droid_err("Native.%s%s is missing", name, sig);
    }
    return m;
}

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved)
{
    JNIEnv *env;
    jclass c;
    (void)reserved;
    g_droid_vm = vm;
    if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) != JNI_OK) return JNI_ERR;
    c = (*env)->FindClass(env, "org/megler/droid/Native");
    if (!c) return JNI_ERR;
    g_native = (jclass)(*env)->NewGlobalRef(env, c);
    if ((*env)->RegisterNatives(env, c, g_methods, (jint)(sizeof(g_methods) / sizeof(g_methods[0]))) != 0) return JNI_ERR;
    m_on_keyboard = callback(env, "onKeyboard", "(ZIII)V");
    m_on_orientation = callback(env, "onOrientation", "(I)V");
    m_on_keep_awake = callback(env, "onKeepAwake", "(Z)V");
    m_on_bars = callback(env, "onBars", "(I)V");
    m_on_open_url = callback(env, "onOpenUrl", "(Ljava/lang/String;)V");
    m_on_share_text = callback(env, "onShareText", "(Ljava/lang/String;Ljava/lang/String;)V");
    m_on_launch_app = callback(env, "onLaunchApp", "(Ljava/lang/String;Ljava/lang/String;)Z");
    m_on_install_apk = callback(env, "onInstallApk", "(Ljava/lang/String;Ljava/lang/String;)Z");
    m_on_permission = callback(env, "onPermission", "(Ljava/lang/String;Z)I");
    m_on_exit = callback(env, "onExit", "(ILjava/lang/String;)V");
    m_on_media_state = callback(env, "onMediaState", "(IJ)V");
    m_on_media_metadata = callback(env, "onMediaMetadata", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;[III)V");
    if (!droid_gfx_init(env)) droid_err("drawing: HostGfx is incomplete, Java apps will not be drawn");
    droid_codec_init(env);
    return JNI_VERSION_1_6;
}
