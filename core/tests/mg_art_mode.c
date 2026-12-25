/*
 * mg_tests --art: Android 9's own runtime, ART (libart.so, built by tools/android9-art.sh), loaded by Megler's linker
 * as guest code and started through its JNI_CreateJavaVM, running one class's main (docs/ART-PLAN.md, milestone 2).
 *
 *   mg_tests --art <art libs> <natives> <android root> <data dir> <dex> <class> [argument...]
 *
 *   <art libs>      libart.so, libdexfile.so, libopenjdkjvm.so (build/android9/lib-art)
 *   <natives>       libcore's natives and libnativehelper.so (build/android9/lib)
 *   <android root>  the folder tools/dvm-android-root.sh makes (build/android9/root), seen by ART as /system
 *   <data dir>      a scratch folder, seen as /data
 *   <dex>           the program, seen as /data/local/tmp/art-main.dex and given as java.class.path
 *   <class>         its class with `public static void main(String[])`, as JNI names it (com/example/Hello)
 *
 * ART runs as the plan's first step has it: the interpreter alone (-Xint), which checks for null itself and so needs no
 * fault to reach ART's handler (Megler does not deliver a fault to a guest handler yet; the handlers are installed all
 * the same, tools/android9-art/sigchain.cc), no boot image (it starts from the boot class path's DEX files,
 * ClassLinker::InitWithoutImage) and none made (-Xnoimage-dex2oat).
 *
 * ART's JNIEnv and JavaVM are guest structures: their functions are called through the tables by index (jni.h's
 * JNINativeInterface and JNIInvokeInterface, as libnativehelper/include_jni/jni.h numbers them), with MG_GFN. None of the
 * calls made here passes a float, so the guest's soft-float convention and the host's agree on all of them.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/bionic/mg_bionic.h"
#include "../src/bionic/mg_fd.h"
#include "../src/host/mg_host.h"
#include "../src/ld/mg_ld.h"
#include "../src/mg_core.h"
#include "../src/artvm/mg_artvm.h"
#include "mg_art_mode.h"

/* JNINativeInterface's entries used here (jni.h). */
enum {
    JNI_FIND_CLASS = 6,
    JNI_EXCEPTION_DESCRIBE = 16,
    JNI_EXCEPTION_CLEAR = 17,
    JNI_GET_STATIC_METHOD_ID = 113,
    JNI_CALL_STATIC_VOID_METHOD_A = 143,
    JNI_NEW_STRING_UTF = 167,
    JNI_NEW_OBJECT_ARRAY = 172,
    JNI_SET_OBJECT_ARRAY_ELEMENT = 174,
    JNI_EXCEPTION_CHECK = 228,
};
/* JNIInvokeInterface's: DestroyJavaVM. */
enum { JVM_DESTROY = 3 };

typedef struct guest_vm_option {
    const char *option;
    void *extra;
} guest_vm_option;

typedef struct guest_vm_args {
    i32 version;
    i32 count;
    guest_vm_option *options;
    u8 ignore_unrecognized;
} guest_vm_args;

#define GUEST_JNI_VERSION_1_6 0x00010006

static void *jni_fn(void *env, int index) { return (*(void ***)env)[index]; }

/*
 * The natives of tools/android9-art/hello/Bridge.java, written as the framework's are (mg_jhle, over mg_dvm.h's calls, here
 * mg_artvm's): the test of the bridge between ART and Megler's C natives (core/src/artvm/mg_artvm.c).
 */
static void b_mix(mg_jcall *c)
{
    const mg_jvalue *a = c->args;
    mg_jobj *arr = a[5].l;
    i64 sum = (i64)a[0].i + a[1].j + (i64)a[2].d + (i64)(a[3].f * 2) + (i64)strlen(mg_artvm_string_utf8(a[4].l) ? mg_artvm_string_utf8(a[4].l) : "");
    if (arr && arr->kind == MG_J_PRIM_ARRAY) {
        sum += arr->u.arr.len;
        ((i32 *)arr->u.arr.data)[0] = 99;
    }
    sum += a[6].z + a[7].s + a[8].b + a[9].c;
    c->ret.j = sum;
}
static void b_twice(mg_jcall *c) { c->ret.j = c->args[0].j * 2; }
static void b_greet(mg_jcall *c)
{
    mg_jvalue count;
    char text[64];
    if (mg_artvm_get_field(c->self, "count", &count)) {
        count.i++;
        mg_artvm_set_field(c->self, "count", count);
    }
    snprintf(text, sizeof(text), "hi %s (%s)", mg_artvm_string_utf8(c->args[0].l), mg_artvm_class_name(c->self));
    c->ret.l = mg_artvm_new_string(text);
}
static void b_boom(mg_jcall *c) { mg_artvm_throw_msg("java/lang/IllegalStateException", mg_artvm_string_utf8(c->args[0].l)); }
static void b_callback(mg_jcall *c)
{
    mg_jvalue arg, ret;
    arg.i = c->args[0].i + 1;
    c->ret.i = mg_artvm_call_static("Bridge", "fromC", "(I)I", &arg, &ret) ? ret.i : -1;
}
static void b_keep(mg_jcall *c) { if (c->args[0].l) c->args[0].l->native = (void *)(mg_addr)c->args[1].i; }
static void b_peek(mg_jcall *c) { c->ret.i = c->args[0].l ? (i32)(mg_addr)c->args[0].l->native : -1; }
static void b_names(mg_jcall *c)
{
    mg_jobj *a = mg_artvm_new_array("[Ljava/lang/String;", c->args[0].i);
    char name[16];
    i32 i;
    for (i = 0; a && i < c->args[0].i; i++) {
        snprintf(name, sizeof(name), "n%d", (int)i);
        a->u.oarr.v[i] = mg_artvm_new_string(name);
    }
    c->ret.l = a;
}
static void b_half(mg_jcall *c) { c->ret.d = c->args[0].d / 2; }
static void b_third(mg_jcall *c) { c->ret.f = c->args[0].f / 3; }

static const mg_jhle k_bridge_natives[] = {
    { "Bridge", "mix", "(IJDFLjava/lang/String;[IZSBC)J", b_mix },
    { "Bridge", "twice", NULL, b_twice },
    { "Bridge", "greet", "(Ljava/lang/String;)Ljava/lang/String;", b_greet },
    { "Bridge", "boom", "(Ljava/lang/String;)V", b_boom },
    { "Bridge", "callback", "(I)I", b_callback },
    { "Bridge", "keep", "(Ljava/lang/Object;I)V", b_keep },
    { "Bridge", "peek", "(Ljava/lang/Object;)I", b_peek },
    { "Bridge", "names", "(I)[Ljava/lang/String;", b_names },
    { "Bridge", "half", "(D)D", b_half },
    { "Bridge", "third", "(F)F", b_third },
    { NULL, NULL, NULL, NULL },
};

/* An exception the last call left: said (ExceptionDescribe prints it to the log) and cleared; true when there was one. */
static bool exception(void *env, const char *after)
{
    if (!MG_GFN(u8 (*)(void *), jni_fn(env, JNI_EXCEPTION_CHECK))(env)) return false;
    printf("art: an exception after %s:\n", after);
    fflush(stdout);
    MG_GFN(void (*)(void *), jni_fn(env, JNI_EXCEPTION_DESCRIBE))(env);
    MG_GFN(void (*)(void *), jni_fn(env, JNI_EXCEPTION_CLEAR))(env);
    return true;
}

int mg_art_mode(int argc, char **argv)
{
    static const char *const boot[] = {"core-oj", "core-libart", "conscrypt", "okhttp", "bouncycastle", "apache-xml"};
    char boot_path[1024], boot_option[1100], locations_option[1100];
    guest_vm_option options[16];
    guest_vm_args args;
    void *vm = NULL, *env = NULL, *create, *cls, *main_id, *string_class, *jargs;
    mg_lib *art;
    int i, n = 0, rc;
    size_t at = 0;
    if (argc < 8) {
        fprintf(stderr, "usage: %s --art <art libs> <natives> <android root> <data dir> <dex> <class> [argument...]\n", argv[0]);
        return 2;
    }
    if (!mg_core_init()) return 1;
    mg_bionic_set_art_runtime(true);
    mg_fs_mount("/system", argv[4]);
    mg_fs_mount("/data", argv[5]);
    mg_path_mkdirs(argv[5]);
    /* /data/dalvik-cache/arm, where ART looks for (and would write) a program's compiled code. */
    {
        char *cache = mg_sprintf("%s/dalvik-cache/arm", argv[5]);
        mg_path_mkdirs(cache);
        free(cache);
    }
    mg_fs_mount_host_file("/data/local/tmp/art-main.dex", argv[6]);
    mg_ld_set_verbosity(1);
    mg_ld_add_search_dir(argv[2]);
    mg_ld_add_search_dir(argv[3]);

    art = mg_ld_load("libart.so");
    if (!art) {
        printf("art: libart.so did not load (the linker's lines above say why)\n");
        return 1;
    }
    mg_ld_init(art);
    create = mg_ld_sym(art, "JNI_CreateJavaVM");
    if (!create) {
        printf("art: libart.so has no JNI_CreateJavaVM\n");
        return 1;
    }

    for (i = 0; i < (int)MG_COUNT(boot); i++)
        at += (size_t)snprintf(boot_path + at, sizeof(boot_path) - at, "%s/system/framework/%s.jar", i ? ":" : "", boot[i]);
    snprintf(boot_option, sizeof(boot_option), "-Xbootclasspath:%s", boot_path);
    snprintf(locations_option, sizeof(locations_option), "-Xbootclasspath-locations:%s", boot_path);
    options[n++].option = boot_option;
    options[n++].option = locations_option;
    options[n++].option = "-Djava.class.path=/data/local/tmp/art-main.dex";
    options[n++].option = "-Xint";
    options[n++].option = "-Xusejit:false";
    options[n++].option = "-Xnoimage-dex2oat";
    options[n++].option = "-Xms8m";
    options[n++].option = "-Xmx128m";
    for (i = 0; i < n; i++) options[i].extra = NULL;
    args.version = GUEST_JNI_VERSION_1_6;
    args.count = n;
    args.options = options;
    args.ignore_unrecognized = 0;
    printf("art: JNI_CreateJavaVM, %d options:", n);
    for (i = 0; i < n; i++) printf(" %s", options[i].option);
    printf("\n");
    fflush(stdout);

    rc = MG_GFN(i32 (*)(void **, void **, void *), create)(&vm, &env, &args);
    printf("art: JNI_CreateJavaVM -> %d, JavaVM %p, JNIEnv %p\n", rc, vm, env);
    fflush(stdout);
    if (rc != 0 || !env) return 1;

    /* Megler's C natives, through the bridge, for the classes of them the program has (Bridge.java). */
    if (!mg_artvm_start(vm, env)) {
        printf("art: the bridge to Megler's natives did not start\n");
        return 1;
    }
    mg_artvm_register(k_bridge_natives);
    printf("art: %d of Megler's natives registered\n", mg_artvm_bind());
    fflush(stdout);

    cls = MG_GFN(void *(*)(void *, const char *), jni_fn(env, JNI_FIND_CLASS))(env, argv[7]);
    if (exception(env, "FindClass") || !cls) {
        printf("art: no class %s\n", argv[7]);
        return 1;
    }
    main_id = MG_GFN(void *(*)(void *, void *, const char *, const char *), jni_fn(env, JNI_GET_STATIC_METHOD_ID))(
        env, cls, "main", "([Ljava/lang/String;)V");
    if (exception(env, "GetStaticMethodID") || !main_id) {
        printf("art: %s has no main(String[])\n", argv[7]);
        return 1;
    }
    string_class = MG_GFN(void *(*)(void *, const char *), jni_fn(env, JNI_FIND_CLASS))(env, "java/lang/String");
    jargs = MG_GFN(void *(*)(void *, i32, void *, void *), jni_fn(env, JNI_NEW_OBJECT_ARRAY))(env, argc - 8, string_class, NULL);
    for (i = 8; i < argc; i++) {
        void *s = MG_GFN(void *(*)(void *, const char *), jni_fn(env, JNI_NEW_STRING_UTF))(env, argv[i]);
        MG_GFN(void (*)(void *, void *, i32, void *), jni_fn(env, JNI_SET_OBJECT_ARRAY_ELEMENT))(env, jargs, i - 8, s);
    }
    if (exception(env, "making main's arguments")) return 1;

    printf("art: %s.main\n", argv[7]);
    fflush(stdout);
    {
        u64 value = (u64)(mg_addr)jargs;       /* a jvalue: 8 bytes, the array's reference in its low half */
        MG_GFN(void (*)(void *, void *, void *, const u64 *), jni_fn(env, JNI_CALL_STATIC_VOID_METHOD_A))(env, cls, main_id, &value);
    }
    rc = exception(env, "main") ? 1 : 0;
    printf("art: %s.main returned%s\n", argv[7], rc ? " by an exception" : "");
    fflush(stdout);
    /* DestroyJavaVM waits for the runtime's other threads (its daemons are stopped first); the process ends after it. */
    rc |= MG_GFN(i32 (*)(void *), (*(void ***)vm)[JVM_DESTROY])(vm) != 0;
    printf("art: DestroyJavaVM done\n");
    fflush(stdout);
    return rc;
}

/*
 * mg_tests --dex2oat: Android 9's ahead-of-time compiler, dex2oat (libdex2oat.so, tools/android9-art.sh), loaded by
 * Megler's linker as guest code and run on the arguments that follow, as the dex2oat program would be
 * (tools/android9-art-image.sh makes the boot image with it).
 *
 *   mg_tests --dex2oat <art libs> <natives> <android root> <data dir> [dex2oat's arguments...]
 *
 *   <art libs>      build/android9/lib-art (libdex2oat.so, libart.so, libdexfile.so)
 *   <natives>       build/android9/lib (libcore's natives, libnativehelper.so)
 *   <android root>  seen by dex2oat as /system: the boot class path's jars are /system/framework/<name>.jar
 *   <data dir>      seen as /data: where what dex2oat writes goes (/data/dalvik-cache/arm, say)
 */
int mg_dex2oat_mode(int argc, char **argv)
{
    char **args;
    mg_lib *lib;
    void *entry;
    int i, rc;
    if (argc < 6) {
        fprintf(stderr, "usage: %s --dex2oat <art libs> <natives> <android root> <data dir> [dex2oat's arguments...]\n", argv[0]);
        return 2;
    }
    if (!mg_core_init()) return 1;
    mg_bionic_set_art_runtime(true);
    mg_fs_mount("/system", argv[4]);
    mg_fs_mount("/data", argv[5]);
    mg_path_mkdirs(argv[5]);
    mg_ld_set_verbosity(1);
    mg_ld_add_search_dir(argv[2]);
    mg_ld_add_search_dir(argv[3]);
    lib = mg_ld_load("libdex2oat.so");
    if (!lib) {
        printf("dex2oat: libdex2oat.so did not load (the linker's lines above say why)\n");
        return 1;
    }
    mg_ld_init(lib);
    entry = mg_ld_sym(lib, "MeglerDex2oat");
    if (!entry) {
        printf("dex2oat: libdex2oat.so has no MeglerDex2oat\n");
        return 1;
    }
    /* dex2oat's argv: its own name, then what follows <data dir>; NULL at the end, as a program's has. */
    args = (char **)calloc((size_t)(argc - 6 + 2), sizeof(*args));
    args[0] = (char *)"/system/bin/dex2oat";
    for (i = 6; i < argc; i++) args[i - 5] = argv[i];
    printf("dex2oat:");
    for (i = 0; i < argc - 5; i++) printf(" %s", args[i]);
    printf("\n");
    fflush(stdout);
    rc = MG_GFN(i32 (*)(i32, char **), entry)(argc - 5, args);
    printf("dex2oat: done, %d\n", rc);
    fflush(stdout);
    free(args);
    return rc;
}
