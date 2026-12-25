/*
 * The runtime on Android's own libcore: what mg_dvm_tests_run does when it is
 * given an Android root, a folder laid out like Android's /system
 * (tools/dvm-android-root.sh makes one from build/android9): the boot class
 * path as DEX files in framework/, and, where they have been built, libcore's
 * native libraries in lib/ with ICU's data and the time zones beside them.
 *
 * A process has one runtime and one boot class path: a run is on libcore or
 * on the built-in java.lang, and the fixtures are run on whichever it is.
 *
 * What is asked here, before the fixtures: that the runtime starts on those
 * files, and what that costs before anything is linked that is not needed;
 * and that programs javac and d8 compiled give what the JVM gave for the same
 * class files (d8t.dex, which uses java.lang alone; lib.dex, which uses
 * java.util, java.io and java.text: the parts of it that need libcore's
 * native libraries run only where those are loaded). After the fixtures:
 * that every class of the boot class path can be linked.
 */
#include <stdio.h>

#include "../src/bionic/mg_bionic.h"
#include "../src/bionic/mg_fd.h"
#include "../src/dvm/mg_dvm_internal.h"
#include "../src/ld/mg_ld.h"
#include "mg_dvm_tests.h"

const char *mg_dvm_art_host_output(void);

/* The line "name=..." of a file of such lines, or NULL: where Android's answer to a test is not the JVM's (lib-android.txt). */
static const char *android_answer(const char *overrides, const char *name, char *out, size_t n)
{
    size_t len = strlen(name);
    const char *p;
    for (p = overrides; p && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL) {
        if (!strncmp(p, name, len) && p[len] == '=') {
            const char *end = strchr(p, '\n');
            size_t k = end ? (size_t)(end - (p + len + 1)) : strlen(p + len + 1);
            if (k && p[len + k] == '\r') k--;
            if (k >= n) k = n - 1;
            memcpy(out, p + len + 1, k);
            out[k] = 0;
            return out;
        }
    }
    return NULL;
}

/*
 * Each "name=result" line of a file the JVM wrote, against the same method
 * run here. Lines whose name starts with `skip` are left out and counted.
 * `android_name` is a file of the answers that are Android's own.
 */
static void run_expected(const char *fixtures, const char *expected_name, const char *android_name, const char *cls, const char *skip, int *ran,
                         int *skipped)
{
    char *path = mg_sprintf("%s/%s", fixtures, expected_name);
    char *apath = android_name ? mg_sprintf("%s/%s", fixtures, android_name) : NULL;
    size_t size = 0;
    char *expected = (char *)mg_file_read_all(path, &size), *line, *next;
    char *overrides = apath ? (char *)mg_file_read_all(apath, &size) : NULL;
    static char theirs[4096];
    free(apath);
    *ran = *skipped = 0;
    CHECK(expected != NULL);
    free(path);
    if (!expected) return;
    for (line = expected; *line; line = next) {
        char *eq, *end = strchr(line, '\n'), stack[1600];
        mg_jvalue r;
        next = end ? end + 1 : line + strlen(line);
        if (end) *end = 0;
        if (end && end > line && end[-1] == '\r') end[-1] = 0;
        eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        if (skip && !strncmp(line, skip, strlen(skip))) {
            (*skipped)++;
            continue;
        }
        (*ran)++;
        r.j = 0;
        if (!mg_dvm_call_static(cls, line, "()Ljava/lang/String;", NULL, &r)) {
            mg_dvm_pending_stack(stack, sizeof(stack));
            say("  %s threw %s\n%s", line, thrown(), stack);
            r.l = NULL;
        }
        {
            const char *want = android_answer(overrides, line, theirs, sizeof(theirs));
            g_checks++;
            if (strcmp(text_of(r.l), want ? want : eq + 1) != 0) {
                g_failed++;
                say("  FAIL %s.%s():\n    got      %s\n    expected %s%s", cls, line, text_of(r.l), want ? want : eq + 1, want ? "\n    (Android's own answer, from the file of those)" : "");
            } else if (want) {
                say("  %s: Android's own answer, not the JVM's (%s says why)", line, android_name);
            }
        }
    }
    free(expected);
    free(overrides);
}

/*
 * Java 9's covariant returns of java.nio's buffers (t/Nio): ByteBuffer.position(I)Ljava/nio/ByteBuffer; and the rest, as
 * code built against a later android.jar names them, resolved to Buffer's, which return the same buffer. A name that is
 * not one of them is still not found.
 */
void test_libcore_nio(void)
{
    mg_jvalue r;
    say("java.nio's covariant returns (ByteBuffer.position(I)Ljava/nio/ByteBuffer; and the rest) on Android 9's libcore");
    memset(&r, 0, sizeof(r));
    CHECK(mg_dvm_call_static("t/Nio", "chain", "()I", NULL, &r));
    CHECK_INT(r.i, 6576);
    CHECK_STR(thrown(), "");
    memset(&r, 0, sizeof(r));
    CHECK(mg_dvm_call_static("t/Nio", "chars", "()I", NULL, &r));
    CHECK_INT(r.i, 6);
    CHECK_STR(thrown(), "");
    CHECK(!mg_dvm_call_static("t/Nio", "stranger", "()I", NULL, &r));
    CHECK(strstr(thrown(), "NoSuchMethodError") != NULL);
}

void test_libcore_link_all(void)
{
    u32 total = mg_dvm_defined_count(), i, linked = 0, failed = 0;
    mg_dvm_stats before, after;
    char first[300] = "";
    mg_dvm_get_stats(&before);
    for (i = 0; i < total; i++) {
        mg_dvm_dex *d = NULL;
        const char *name = mg_dvm_defined_name(i, &d);
        if (!d || !d->boot) continue;
        if (mg_dvm_find_class(name)) linked++;
        else {
            if (!failed) mg_dvm_describe_pending(first, sizeof(first));
            failed++;
            mg_dvm_clear_pending();
        }
    }
    mg_dvm_get_stats(&after);
    say("every class of the boot class path: %u linked, %u not%s%s (%u were linked before this, in %u KB of tables and classes; now %u, in %u KB)", (unsigned)linked,
        (unsigned)failed, failed ? ", the first: " : "", first, (unsigned)before.classes_linked, (unsigned)(before.meta_bytes >> 10), (unsigned)after.classes_linked,
        (unsigned)(after.meta_bytes >> 10));
    CHECK(linked > 5000);
    CHECK_INT(failed, 0);
}

/* The default zone's name and its offset from Greenwich, after libcore has been made to forget the one it had worked out (TimeZone.setDefault(null)), so that it asks again. */
static const char *default_zone(i32 *offset_ms)
{
    mg_jvalue zone;
    memset(A, 0, sizeof(A));
    call("java/util/TimeZone", "setDefault", "(Ljava/util/TimeZone;)V");
    zone = call("java/util/TimeZone", "getDefault", "()Ljava/util/TimeZone;");
    *offset_ms = -1;
    if (!zone.l) return "(none)";
    *offset_ms = vcall(zone.l, "getRawOffset", "()I").i;
    return text_of(vcall(zone.l, "getID", "()Ljava/lang/String;").l);
}

/*
 * The default time zone is the phone's, which the shell names (megler_set_timezone; mg_timezone_set underneath): with none
 * named it is GMT, as libcore says by itself; with a zone of tzdata's, that zone; with a name tzdata does not have, GMT
 * again and nothing thrown. The property persist.sys.timezone says the name, "UTC" while there is none.
 */
static void test_timezone(void)
{
    i32 offset;
    say("the default time zone");
    CHECK_STR(default_zone(&offset), "GMT");
    CHECK_INT(offset, 0);
    mg_timezone_set("Asia/Kolkata");
    CHECK_STR(default_zone(&offset), "Asia/Kolkata");
    CHECK_INT(offset, 19800000);
    CHECK_STR(mg_sysprop("persist.sys.timezone"), "Asia/Kolkata");
    mg_timezone_set("Nowhere/At_All");
    CHECK_STR(default_zone(&offset), "GMT");
    CHECK_INT(offset, 0);
    mg_timezone_set("");
    CHECK_STR(default_zone(&offset), "GMT");
    CHECK_STR(mg_sysprop("persist.sys.timezone"), "UTC");
    CHECK_STR(thrown(), "");
}

/*
 * The phone's language and region (megler_set_locale; mg_locale_set underneath): "en-US" until set; a tag kept as given, an
 * underscore taken for a hyphen; its language and region apart, past a script and to a region of three digits; one that does
 * not begin with a language "en-US" again. The properties persist.sys.locale and ro.product.locale say it.
 */
static void test_locale(void)
{
    char language[8], region[8];
    say("the language and region");
    CHECK_STR(mg_locale_tag(), "en-US");
    mg_locale_set("ru-RU");
    CHECK_STR(mg_locale_tag(), "ru-RU");
    CHECK_STR(mg_sysprop("persist.sys.locale"), "ru-RU");
    CHECK_STR(mg_sysprop("ro.product.locale"), "ru-RU");
    mg_locale_parts(language, sizeof(language), region, sizeof(region));
    CHECK_STR(language, "ru");
    CHECK_STR(region, "RU");
    mg_locale_set("zh_Hant_tw");
    CHECK_STR(mg_locale_tag(), "zh-Hant-tw");
    mg_locale_parts(language, sizeof(language), region, sizeof(region));
    CHECK_STR(language, "zh");
    CHECK_STR(region, "TW");
    mg_locale_set("es-419");
    mg_locale_parts(language, sizeof(language), region, sizeof(region));
    CHECK_STR(language, "es");
    CHECK_STR(region, "419");
    mg_locale_set("de");
    mg_locale_parts(language, sizeof(language), region, sizeof(region));
    CHECK_STR(language, "de");
    CHECK_STR(region, "");
    mg_locale_set("1x-RU");
    CHECK_STR(mg_locale_tag(), "en-US");
    mg_locale_set("");
    CHECK_STR(mg_locale_tag(), "en-US");
    CHECK_STR(mg_sysprop("persist.sys.locale"), "en-US");
}

/*
 * A DEX file handed over in memory, as a library that carries Java code inside its native one hands it over
 * (dalvik.system.InMemoryDexClassLoader; JUCE, which comScore in MX Player is built with, does): m.dex, which nothing has
 * put on the path, read into a byte array, wrapped in a ByteBuffer and given to the loader, whose class then runs.
 */
static void test_in_memory_dex(const char *fixtures)
{
    char *path = mg_sprintf("%s/m.dex", fixtures);
    size_t size = 0;
    u8 *bytes = (u8 *)mg_file_read_all(path, &size);
    mg_jobj *array, *buffer, *parent, *loader = NULL, *cls = NULL;
    say("a DEX file handed over in memory (InMemoryDexClassLoader)");
    free(path);
    CHECK(bytes != NULL && !mg_dvm_class_exists("t/FromMemory"));
    if (!bytes) return;
    array = mg_dvm_new_array("[B", (i32)size);
    if (array) memcpy(array->u.arr.data, bytes, size);
    free(bytes);
    memset(A, 0, sizeof(A));
    A[0].l = array;
    buffer = call("java/nio/ByteBuffer", "wrap", "([B)Ljava/nio/ByteBuffer;").l;
    parent = call("java/lang/ClassLoader", "getSystemClassLoader", "()Ljava/lang/ClassLoader;").l;
    memset(A, 0, sizeof(A));
    A[0].l = buffer;
    A[1].l = parent;
    if (buffer) loader = mg_dvm_new("dalvik/system/InMemoryDexClassLoader", "(Ljava/nio/ByteBuffer;Ljava/lang/ClassLoader;)V", A);
    CHECK_STR(thrown(), "");
    memset(A, 0, sizeof(A));
    A[0].l = mg_dvm_new_string("t.FromMemory");
    /* A parent's file path cannot claim a child's memory DEX. This matters for
       Class.getClassLoader().getParent().findLibrary in dynamically loaded code. */
    CHECK(vcall(parent, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;").l == NULL);
    CHECK(strstr(thrown(), "ClassNotFoundException") != NULL);
    memset(A, 0, sizeof(A));
    A[0].l = mg_dvm_new_string("t.FromMemory");
    if (loader) cls = vcall(loader, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;").l;
    CHECK(cls != NULL);
    CHECK_STR(thrown(), "");
    memset(A, 0, sizeof(A));
    CHECK(vcall(cls, "getClassLoader", "()Ljava/lang/ClassLoader;").l == loader);
    CHECK(vcall(loader, "getParent", "()Ljava/lang/ClassLoader;").l == parent);
    CHECK_INT(call("t/FromMemory", "answer", "()I").i, 42);
}

#if MG_GUEST_CODE
/* The class `name` of `loader`, its static answer() called: what it answered, -1 where it was not found. */
static i32 answer_of(mg_jobj *loader, const char *name, const char *internal)
{
    mg_jobj *cls;
    memset(A, 0, sizeof(A));
    A[0].l = mg_dvm_new_string(name);
    cls = loader ? vcall(loader, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;").l : NULL;
    if (!cls || strcmp(thrown(), "")) return -1;
    memset(A, 0, sizeof(A));
    return call(internal, "answer", "()I").i;
}

/*
 * DEX files the app opens, through libart.so's art::DexFileLoader::OpenCommon with a protector's hook on it, as AppGuard
 * (Ark ReCode's) puts one there (core/tests/guest/t_art.cpp): ART 9's entry points found as AppGuard finds them, in the
 * file maps names; OpenCommon hooked inline. Then s.dex handed over in memory enciphered (each byte XORed with the hook's
 * key): the hook sees it -- "Anonymous-DexFile@<begin>-<end>", location checksum 0, as ART 9 names one -- deciphers it into
 * a buffer of its own and opens that through the original, and the class loads from the art::DexFile it handed back,
 * whose bytes are the hook's. f.dex by its path (a DexClassLoader): the hook sees the path and the header's checksum, and
 * the class loads. ArtDexFileLoader::Open called as an app's code calls it: through OpenCommon, the hook sees it. And what
 * a DEX file's open through libart.so costs against the core's own.
 */
static void test_dex_opens_hooked(const char *fixtures, const char *guest_dir, const char *scratch)
{
    enum { KEY = 0x5a, OPENS = 500 };
    char *path;
    u8 *sealed, *plain;
    size_t sealed_size = 0, plain_size = 0, i, n = 0;
    mg_lib *lib;
    mg_jobj *array, *buffer, *parent, *loader;
    const void *art;
    say("DEX files the app opens, through libart.so's OpenCommon with a protector's hook on it (as AppGuard's)");
    if (!mg_ld_find_runtime_lib("libart.so")) {
        say("  (no libart.so of the system's: tools/build-guest.sh copies it beside libc.so)");
        return;
    }
    mg_ld_add_search_dir(guest_dir);
    lib = mg_ld_load("libt_art.so");
    CHECK(lib && mg_ld_init(lib));
    if (!lib) return;
#define ART_FN(type, name) MG_GFN(type, mg_ld_sym(lib, name))
    CHECK_INT(ART_FN(int (*)(void), "t_art_symbols")(), 0);
    CHECK_INT(ART_FN(int (*)(int), "t_art_hook")(KEY), 0);
    parent = call("java/lang/ClassLoader", "getSystemClassLoader", "()Ljava/lang/ClassLoader;").l;

    /* In memory, enciphered. */
    path = mg_sprintf("%s/s.dex", fixtures);
    sealed = (u8 *)mg_file_read_all(path, &sealed_size);
    free(path);
    CHECK(sealed != NULL && !mg_dvm_class_exists("t/Sealed"));
    if (sealed) {
        array = mg_dvm_new_array("[B", (i32)sealed_size);
        for (i = 0; array && i < sealed_size; i++) ((u8 *)array->u.arr.data)[i] = (u8)(sealed[i] ^ KEY);
        memset(A, 0, sizeof(A));
        A[0].l = array;
        buffer = call("java/nio/ByteBuffer", "wrap", "([B)Ljava/nio/ByteBuffer;").l;
        memset(A, 0, sizeof(A));
        A[0].l = buffer;
        A[1].l = parent;
        loader = buffer ? mg_dvm_new("dalvik/system/InMemoryDexClassLoader", "(Ljava/nio/ByteBuffer;Ljava/lang/ClassLoader;)V", A) : NULL;
        CHECK_STR(thrown(), "");
        CHECK_INT(ART_FN(int (*)(void), "t_art_calls")(), 1);
        CHECK(!strncmp(ART_FN(const char *(*)(void), "t_art_location")(), "Anonymous-DexFile@", 18));
        CHECK_INT(ART_FN(size_t (*)(void), "t_art_size")(), sealed_size);
        CHECK_INT(ART_FN(unsigned (*)(void), "t_art_checksum")(), 0);
        CHECK_INT(ART_FN(int (*)(void), "t_art_deciphered")(), 1);
        art = ART_FN(const void *(*)(void), "t_art_returned")();
        CHECK(art && mg_dvm_art_dexfile_bytes(art, &n) == ART_FN(const void *(*)(void), "t_art_plain")() && n == sealed_size);
        CHECK_INT(answer_of(loader, "t.Sealed", "t/Sealed"), 44);
        free(sealed);
    }

    /* By its path. */
    path = mg_sprintf("%s/f.dex", fixtures);
    plain = (u8 *)mg_file_read_all(path, &plain_size);
    free(path);
    path = mg_sprintf("%s/f.dex", scratch);
    mg_path_mkdirs(scratch);
    CHECK(plain && mg_file_write_all(path, plain, plain_size));
    free(path);
    mg_fs_mount("/scratch-java", scratch);
    if (plain) {
        memset(A, 0, sizeof(A));
        A[0].l = mg_dvm_new_string("/scratch-java/f.dex");
        A[3].l = parent;
        loader = mg_dvm_new("dalvik/system/DexClassLoader", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/ClassLoader;)V", A);
        CHECK_STR(thrown(), "");
        CHECK_INT(ART_FN(int (*)(void), "t_art_calls")(), 2);
        CHECK_STR(ART_FN(const char *(*)(void), "t_art_location")(), "/scratch-java/f.dex");
        CHECK_INT(ART_FN(size_t (*)(void), "t_art_size")(), plain_size);
        CHECK_INT(ART_FN(unsigned (*)(void), "t_art_checksum")(), mg_dvm_rd32(plain + 8));
        CHECK_INT(ART_FN(int (*)(void), "t_art_deciphered")(), 1);
        CHECK_INT(answer_of(loader, "t.FromFile", "t/FromFile"), 43);

        /* ArtDexFileLoader::Open from an app's code. */
        art = ART_FN(const void *(*)(const void *, size_t, const char *), "t_art_loader_open")(plain, plain_size, "t_art");
        CHECK(art && mg_dvm_art_dexfile_bytes(art, &n) == plain && n == plain_size);
        CHECK_INT(ART_FN(int (*)(void), "t_art_calls")(), 3);
        CHECK_STR(ART_FN(const char *(*)(void), "t_art_location")(), "t_art");
    }
    CHECK_INT(ART_FN(int (*)(void), "t_art_unhook")(), 0);

    /* What an open costs: through libart.so's OpenCommon (unhooked), against the core's own making of the art::DexFile. */
    if (plain) {
        void *(*own)(const u8 *, size_t, const char *, size_t, u32) =
            (void *(*)(const u8 *, size_t, const char *, size_t, u32))mg_dvm_art_private("art_open_common");
        u64 t0, t1, t2;
        int ok_art = 0, ok_own = 0, k;
        t0 = mg_time_monotonic_ns();
        for (k = 0; k < OPENS; k++) ok_art += mg_dvm_art_open(plain, plain_size, "/scratch-java/f.dex", 0) != NULL;
        t1 = mg_time_monotonic_ns();
        for (k = 0; own && k < OPENS; k++) ok_own += own(plain, plain_size, "/scratch-java/f.dex", 19, 0) != NULL;
        t2 = mg_time_monotonic_ns();
        CHECK(ok_art == OPENS && ok_own == OPENS);
        CHECK_INT(ART_FN(int (*)(void), "t_art_calls")(), 3);
        /* (The art::DexFile objects of those opens are kept, as ART keeps a DEX file it opened: 1000 of some 100 bytes.) */
        say("  a DEX file's open through libart.so's OpenCommon %.2f us, the core's own art::DexFile %.2f us (%d of each; %u bytes)",
            (double)(t1 - t0) / OPENS / 1000.0, (double)(t2 - t1) / OPENS / 1000.0, (int)OPENS, (unsigned)plain_size);
    }
#undef ART_FN
    free(plain);
}
#endif

/*
 * What the interpreter does in place of a call (its intrinsics, the trivial methods) is what the call does, at the edges
 * too: bench.Edges.run() reports each case, first as the interpreter runs it and then with every instruction watched (a
 * step limit no run reaches), when nothing is done in place. The two reports must be the same text, and the JVM's
 * answers where they do not depend on the runtime's messages. The first run is the one that meets Late uninitialised.
 */
static void test_in_place(const char *fixtures)
{
    char fast[2048], watched[2048];
    say("what is done in place of a call: intrinsics and trivial methods, at their edges");
    CHECK(mg_dvm_bench_add(fixtures));
    mg_strlcpy(fast, text_of(call("bench/Edges", "run", "()Ljava/lang/String;").l), sizeof(fast));
    CHECK_STR(thrown(), "");
    mg_dvm_set_step_limit(1000000000000ull);
    mg_strlcpy(watched, text_of(call("bench/Edges", "run", "()Ljava/lang/String;").l), sizeof(watched));
    mg_dvm_set_step_limit(0);
    CHECK_STR(thrown(), "");
    CHECK_STR(fast, watched);
    CHECK(strstr(fast, "charAt ac StringIndexOutOfBoundsException: ") != NULL);
    CHECK(strstr(fast, "length 3 0 truefalse\n") != NULL);
    CHECK(strstr(fast, "equals truetruefalsefalsefalsefalsetrue\n") != NULL);
    CHECK(strstr(fast, "hashCode 0 96354 96354 73471\n") != NULL);
    CHECK(strstr(fast, "arraycopy 11234 y ArrayStoreException: ") != NULL);
    CHECK(strstr(fast, "math -5 3 -2147483648 9 -9223372036854775808 1099511627776 -9223372036854775808 1.4142135623730951 NaN\n") != NULL);
    CHECK(strstr(fast, "getClass java.lang.String Box true\n") != NULL);
    CHECK(strstr(fast, "trivial -12 r -2 233 34359738368 false 7 -3 41 1 41 0 NullPointerException: ") != NULL);
}

void test_libcore(const mg_dvm_test_config *config, u64 started_ns, const mg_dvm_stats *at_start)
{
    const char *fixtures = config->fixtures, *scratch = config->scratch;
    mg_dvm_stats s;
    mg_jvalue v, dir;
    u64 t0;
    int ran = 0, skipped = 0, trace = config->trace;
    i32 registered = 0, unknown = 0, by_name = 0;
    bool natives = mg_dvm_libcore_natives();
    say("libcore (Android's boot class path in %s; its native libraries %s)", config->android_root, natives ? "loaded" : "not loaded");
    say("  started in %u ms: %u DEX files, %u classes defined, %u linked, %u initialised, %u objects (%u KB), %u KB of tables and classes",
        (unsigned)(started_ns / 1000000ull), (unsigned)at_start->dex_files, (unsigned)at_start->classes_defined, (unsigned)at_start->classes_linked,
        (unsigned)at_start->classes_initialised, (unsigned)at_start->objects, (unsigned)(at_start->object_bytes >> 10), (unsigned)(at_start->meta_bytes >> 10));
    if (natives) {
        /*
         * libjavacore's and libopenjdk's JNI_OnLoad have run: 330 and 239 native methods registered, each of them one the
         * boot class path declares.
         */
        mg_jni_native_counts(&registered, &unknown, &by_name);
        say("  native methods registered by libcore's libraries: %d; table entries that named none: %d", (int)registered, (int)unknown);
        CHECK_INT(registered, 569);
        CHECK_INT(unknown, 0);
    }
    /*
     * The two programs' own classes, after the boot class path. The second's (lib.dex) from an APK that stores it, as an app's
     * are, viewed once its first class is linked and then without its code wherever the host can leave a stretch of it out
     * (mg_dvm_dex.c, "The code left out of a DEX file's view"): every method of that program is run, compiled, and throws and
     * catches from a copy of its code item.
     */
    for (ran = 0; ran < 2; ran++) {
        char *dex = mg_sprintf("%s/%s", fixtures, ran ? "lib.dex" : "d8t.dex");
        size_t size = 0, at = 0;
        u8 *bytes = ran && scratch ? mg_file_read_all(dex, &size) : NULL;
        char *apk = bytes ? mg_sprintf("%s/lib-code-out.apk", scratch) : NULL;
        if (apk) {
            mg_path_mkdirs(scratch);
            CHECK(write_stored_apk(apk, "classes.dex", bytes, size, &at));
            mg_dvm_dex_set_code_out(1);
            CHECK_INT(mg_dvm_add_apk(apk), 1);
        } else {
            CHECK(mg_dvm_add_dex_file(dex));
        }
        free(apk);
        free(bytes);
        free(dex);
    }

    /* java.lang.System's own initialiser: properties, the three streams. */
    t0 = mg_time_monotonic_ns();
    v.j = 0;
    CHECK(mg_dvm_get_static("java/lang/System", "out", &v) && v.l != NULL);
    CHECK_STR(thrown(), "");
    if (natives && v.l) {
        /*
         * A line to System.out: through libcore's PrintStream, ICU's converter and libopenjdk's write to descriptor 1, which
         * in this layer is its log, at the level of things said in passing: shown for this.
         */
        mg_log_set_level(MG_LOG_INFO);
        A[0].l = mg_dvm_new_string("hello from libcore");
        vcall(v.l, "println", "(Ljava/lang/String;)V");
        CHECK_STR(thrown(), "");
        mg_log_set_level(trace ? MG_LOG_INFO : MG_LOG_ERROR);
        if (scratch) {
            /*
             * And the same line with System.out's descriptor turned to a file for the moment, by the guest's own dup2:
             * what arrives there is the line and its newline, byte for byte. (The log shows the line; this checks it.)
             * The descriptor is not 1 itself: libcore's FileDescriptor.out is a duplicate of 1 made when the class starts.
             */
            char *host = mg_sprintf("%s/system-out.txt", scratch), *text;
            size_t size = 0;
            int saved, file, out_fd;
            mg_jvalue fdo, number;
            fdo.j = number.j = 0;
            CHECK(mg_dvm_get_static("java/io/FileDescriptor", "out", &fdo) && fdo.l && mg_dvm_get_field(fdo.l, "descriptor", &number));
            out_fd = number.i;
            CHECK(out_fd > 2);
            mg_path_mkdirs(scratch);
            mg_fs_mount("/scratch-java", scratch);
            saved = ((int (*)(int))mg_bionic_find("dup"))(out_fd);
            file = ((int (*)(const char *, int, ...))mg_bionic_find("open"))("/scratch-java/system-out.txt", 01 | 0100 | 01000, 0600);
            CHECK(saved > 2 && file > 2);
            ((int (*)(int, int))mg_bionic_find("dup2"))(file, out_fd);
            A[0].l = mg_dvm_new_string("hello from libcore");
            vcall(v.l, "println", "(Ljava/lang/String;)V");
            CHECK_STR(thrown(), "");
            ((int (*)(int, int))mg_bionic_find("dup2"))(saved, out_fd);
            ((int (*)(int))mg_bionic_find("close"))(saved);
            ((int (*)(int))mg_bionic_find("close"))(file);
            text = (char *)mg_file_read_all(host, &size);
            CHECK(text && size == 19 && !memcmp(text, "hello from libcore\n", 19));
            say("  System.out.println wrote %u bytes to descriptor %d, libcore's duplicate of 1", (unsigned)size, out_fd);
            free(text);
            free(host);
        }
    } else {
        say("  (libcore's native libraries are not loaded: nothing is printed through System.out, which needs ICU's converters)");
    }
    mg_dvm_get_stats(&s);
    say("  System and a line printed, %u ms: %u classes linked, %u initialised, %u objects (%u KB), %u KB of tables and classes",
        (unsigned)((mg_time_monotonic_ns() - t0) / 1000000ull), (unsigned)s.classes_linked, (unsigned)s.classes_initialised, (unsigned)s.objects,
        (unsigned)(s.object_bytes >> 10), (unsigned)(s.meta_bytes >> 10));

    /*
     * A class that asks who is calling it: BufferedInputStream makes an atomic updater for its own protected field, the
     * updater notes its caller's class (three frames up from the native method that says so), and closing the stream
     * goes through the updater, which refuses anyone but that class.
     */
    memset(A, 0, sizeof(A));
    v.l = mg_dvm_new("java/io/BufferedInputStream", "(Ljava/io/InputStream;)V", A);
    CHECK(v.l != NULL);
    if (v.l) vcall(v.l, "close", "()V");
    CHECK_STR(thrown(), "");

    say("the java.lang program (d8t.dex) on libcore");
    /* One of its tests turns a string into bytes, which is ICU's work. */
    run_expected(fixtures, "expected.txt", NULL, "d8t/Main", natives ? NULL : "numbers", &ran, &skipped);
    CHECK_INT(ran + skipped, 10);
    if (skipped) say("  (%d of its 10 tests left out: it needs libcore's native libraries)", skipped);

    say("the java.util, java.io and java.text program (lib.dex)");
    if (natives && scratch) {
        /* Where its file tests write: a folder of the host's, under a name of the guest's, since libcore's libraries see Android's paths. */
        mg_path_mkdirs(scratch);
        mg_fs_mount("/scratch-java", scratch);
        dir.j = 0;
        dir.l = mg_dvm_new_string("/scratch-java");
        CHECK(mg_dvm_set_static("d8t/Lib", "dir", dir));
        CHECK_STR(thrown(), "");
    }
    t0 = mg_time_monotonic_ns();
    run_expected(fixtures, "lib-expected.txt", "lib-android.txt", "d8t/Lib", natives ? NULL : "lib_", &ran, &skipped);
    CHECK_INT(ran + skipped, 20);
    if (skipped) say("  (%d of its 20 tests left out: they need libcore's native libraries)", skipped);
    if (scratch) {
        /*
         * Its file was viewed without its code where the host's granularity leaves a stretch of its 25 KB of code out (a page
         * here; Windows' 64 KB is more than it has): the methods' code items copied, their line numbers read through the copy.
         */
        u64 left_out = 0, copied = 0;
        u32 files = 0;
        mg_dvm_class *lib = mg_dvm_find_class("d8t/Lib");
        mg_dvm_method *m = lib ? mg_dvm_find_method(lib, "pure_lists", "()Ljava/lang/String;", true) : NULL;
        mg_dvm_dex_code_out(&left_out, &copied, &files);
        say("  lib.dex from its APK: %u file(s) viewed without their code, %u KB of it left out, %u KB copied for the methods linked",
            (unsigned)files, (unsigned)(left_out >> 10), (unsigned)(copied >> 10));
        CHECK(m && mg_dvm_code_item(m) && m->insns);
        if (MG_VIEW_GRANULE < 16384) {
            CHECK(files >= 1 && left_out >= MG_VIEW_GRANULE && copied > 0);
            CHECK(m && m->cls->dex->hole_hi > m->cls->dex->hole_lo && (mg_dvm_code_item(m) < m->cls->dex->b || mg_dvm_code_item(m) >= m->cls->dex->b + m->cls->dex->size));
            CHECK(m && mg_dvm_dex_line(m, 0) > 0);
            CHECK(m && mg_dvm_code_end(m) > mg_dvm_code_item(m) && mg_dvm_code_end(m) <= mg_dvm_code_item(m) + 16 + 2 * (size_t)m->ninsns + 8 * (size_t)m->ntries + 4096);
        }
        mg_dvm_dex_set_code_out(-1);
    }
    if (natives) {
        /* java.nio.file's native half is in no table: libopenjdk exports it as Java_sun_nio_fs_... and it is found by those names. */
        mg_jni_native_counts(&registered, &unknown, &by_name);
        say("  native methods found by their JNI names so far: %d", (int)by_name);
        CHECK(by_name > 0);
        CHECK_INT(unknown, 0);
    }
#if MG_ARCH_ARM64
    if (natives) {
        /*
         * No library of the Android root writes x18, which holds the thread's TEB on Windows on ARM64, as the loader counts
         * such writes (arm64/mg_patch_arm64.c) -- conscrypt's three among them, which the program's digests, ciphers and
         * TLS (lib_tls) have loaded by now. Android 9's own arm64 libcrypto.so, which the root carried until it was built
         * from BoringSSL's sources (tools/android9-natives.sh), wrote it in 772 instructions every TLS connection ran
         * through (GitHub issue 4).
         */
        static const char *const names[] = { "libcrypto.so", "libssl.so", "libjavacrypto.so", "libjavacore.so", "libopenjdk.so",
                                             "libicuuc.so", "libicui18n.so", "libnativehelper.so", "libexpat.so" };
        u32 writes = 0;
        int found = 0;
        size_t k;
        for (k = 0; k < MG_COUNT(names); k++) {
            mg_lib *lib = mg_ld_find_runtime_lib(names[k]);
            mg_ld_stats st;
            if (!lib) continue;
            found++;
            mg_ld_get_stats(lib, &st);
            if (st.x18_writes) say("  %s writes x18 in %u instructions", names[k], (unsigned)st.x18_writes);
            writes += st.x18_writes;
        }
        say("  the Android root's libraries: %d of %d loaded, writing x18 in %u instructions", found, (int)MG_COUNT(names), (unsigned)writes);
        CHECK_INT(found, (int)MG_COUNT(names));
        CHECK_INT(writes, 0);
    }
#endif
    mg_dvm_get_stats(&s);
    say("  the two programs, %u ms for the second: %u classes linked, %u initialised, %u objects (%u KB), %u KB of tables and classes",
        (unsigned)((mg_time_monotonic_ns() - t0) / 1000000ull), (unsigned)s.classes_linked, (unsigned)s.classes_initialised, (unsigned)s.objects,
        (unsigned)(s.object_bytes >> 10), (unsigned)(s.meta_bytes >> 10));
    /* The time zones are a file read through libcore's own libraries. */
    if (natives) test_timezone();
    test_locale();
    /* (InMemoryDexClassLoader goes through java.io, whose native half is libcore's.) */
    if (natives) test_in_memory_dex(fixtures);
#if MG_GUEST_CODE
    /* (And through libart.so's OpenCommon with a protector's hook on it, from guest code.) */
    if (natives && config->guest_dir && scratch) test_dex_opens_hooked(fixtures, config->guest_dir, scratch);
#endif
    test_in_place(fixtures);
    /* The interpreter's speed on this machine, said and not checked: so the phone's Self-test brings the phone's own numbers. */
    say("the interpreter's benchmark (printed, not checked)");
    /* With the collector as an app has it (the tests' own is poisoned and runs every megabyte), and as the tests have it after. */
    mg_dvm_gc_set_poison(false);
    mg_dvm_gc_set_min_budget(8u << 20);
    mg_dvm_bench_run(fixtures, 40);
    mg_dvm_gc_set_poison(true);
    mg_dvm_gc_set_min_budget(1u << 20);
}
