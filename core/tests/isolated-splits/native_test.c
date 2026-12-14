#include "../../src/bionic/mg_fd.h"
#include "../../src/dvm/mg_dvm_internal.h"
#include "../../src/ld/mg_ld.h"
#include "../../src/mg_core.h"

#include <stdio.h>
#include "zlib.h"

static int failed;
static volatile i32 empty_factory_lookups;

mg_dvm_method *__real_mg_dvm_find_method(mg_dvm_class *c, const char *name, const char *sig, bool is_static);
mg_dvm_method *__wrap_mg_dvm_find_method(mg_dvm_class *c, const char *name, const char *sig, bool is_static)
{
    if (c == g_dvm.c_string_factory && !strcmp(name, "newEmptyString")) mg_atomic_add(&empty_factory_lookups, 1);
    return __real_mg_dvm_find_method(c, name, sig, is_static);
}

static void check(bool passed, const char *what)
{
    if (!passed) {
        char pending[512];
        failed++;
        if (mg_dvm_describe_pending(pending, sizeof(pending))) fprintf(stderr, "%s: %s\n", what, pending);
        else fprintf(stderr, "%s\n", what);
    }
    mg_dvm_clear_pending();
}

static mg_jobj *loader(const char *path, mg_jobj *parent)
{
    mg_jvalue a[3] = { { .l = mg_dvm_new_string(path) }, { .l = NULL }, { .l = parent } };
    return mg_dvm_new("dalvik/system/PathClassLoader", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/ClassLoader;)V", a);
}

static mg_jobj *load(mg_jobj *l, const char *name)
{
    mg_jvalue a = { .l = mg_dvm_new_string(name) }, r = { .l = NULL };
    return l && mg_dvm_call_virtual(l, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;", &a, &r) ? r.l : NULL;
}

static mg_jobj *class_loader(mg_jobj *cls)
{
    mg_jvalue r = { .l = NULL };
    return cls && mg_dvm_call_virtual(cls, "getClassLoader", "()Ljava/lang/ClassLoader;", NULL, &r) ? r.l : NULL;
}

static mg_jobj *loader_dex(mg_jobj *loader)
{
    mg_jvalue path, elements, dex;
    if (!loader || !mg_dvm_get_field(loader, "pathList", &path) || !path.l ||
        !mg_dvm_get_field(path.l, "dexElements", &elements) || !elements.l ||
        elements.l->kind != MG_J_OBJ_ARRAY || !elements.l->u.oarr.len ||
        !elements.l->u.oarr.v[0] || !mg_dvm_get_field(elements.l->u.oarr.v[0], "dexFile", &dex))
        return NULL;
    return dex.l;
}

static void check_cookie(mg_jobj *dexfile, mg_jobj *cookie, int slot, const char *path, const char *label)
{
    i64 *slots;
    const mg_addr *obj;
    const u8 *bytes;
    mg_dvm_dex *dex;
    if (!cookie || cookie->kind != MG_J_PRIM_ARRAY || cookie->u.arr.etype != 'J' || cookie->u.arr.len <= (u32)slot) {
        check(false, label);
        return;
    }
    slots = (i64 *)cookie->u.arr.data;
    dex = mg_dvm_cookie_dex(cookie, slot);
    if (!dex || slots[0] || slots[slot] <= 0) {
        check(false, label);
        return;
    }
    obj = (const mg_addr *)(mg_addr)slots[slot];
    bytes = (const u8 *)obj[1];
    check(bytes && !memcmp(bytes, "dex\n", 4) && obj[2] == mg_dvm_rd32(bytes + 32) &&
          obj[3] == obj[1] && obj[4] == obj[2] && (obj[5] & 1) &&
          (path ? obj[6] == strlen(path) && !memcmp((const void *)obj[7], path, obj[6])
                : obj[6] >= 18 && !memcmp((const void *)obj[7], "Anonymous-DexFile@", 18)) &&
          *(const u32 *)&obj[8] == (u32)crc32(0, bytes, (uInt)obj[2]) &&
          obj[9] == obj[1] && obj[10] == obj[1] + mg_dvm_rd32(bytes + 0x3c) &&
          dex->art_dexfile == obj, label);
    (void)dexfile;
}

static void check_cookie_jni(mg_jobj *loader, int slot, const char *path)
{
    void ***env = (void ***)mg_jni_env();
    void *(*get_class)(void ***, void *) = (void *(*)(void ***, void *))(*env)[31];
    void *(*get_field_id)(void ***, void *, const char *, const char *) =
        (void *(*)(void ***, void *, const char *, const char *))(*env)[94];
    mg_jobj *(*get_object_field)(void ***, void *, void *) =
        (mg_jobj *(*)(void ***, void *, void *))(*env)[95];
    mg_jobj *dexfile = loader_dex(loader);
    void *cls = dexfile ? get_class(env, dexfile) : NULL;
    void *field = cls ? get_field_id(env, cls, "mCookie", "Ljava/lang/Object;") : NULL;
    mg_jobj *cookie = field ? get_object_field(env, dexfile, field) : NULL;
    check_cookie(dexfile, cookie, slot, path, "JNI DexFile.mCookie ART layout");
}

static void check_cookie_reflection(mg_jobj *loader, const char *path)
{
    mg_jobj *dexfile = loader_dex(loader);
    mg_jvalue field, cookie, arg;
    mg_jobj *mirror = dexfile ? mg_dvm_mirror(mg_dvm_class_of(dexfile)) : NULL;
    arg.l = mg_dvm_new_string("mInternalCookie");
    field.l = cookie.l = NULL;
    if (mirror && mg_dvm_call_virtual(mirror, "getDeclaredField", "(Ljava/lang/String;)Ljava/lang/reflect/Field;", &arg, &field) && field.l) {
        arg.l = dexfile;
        mg_dvm_call_virtual(field.l, "get", "(Ljava/lang/Object;)Ljava/lang/Object;", &arg, &cookie);
    }
    check_cookie(dexfile, cookie.l, 1, path, "reflection DexFile.mInternalCookie ART layout");
}

int main(int argc, char **argv)
{
    static const char *const guest[] = {
        "/data/app/splitfixture/base.apk",
        "/data/app/splitfixture/split_parent.apk",
        "/data/app/splitfixture/split_child.apk",
        "/data/app/splitfixture/split_config.apk"
    };
    static const char *alias = "/data/app/splitfixture/alias.apk";
    static const char *library = "/data/app/splitfixture/libsplitprobe.so";
    static const char *plugin_apk = "/data/app/splitfixture/plugin.apk", *plugin2_apk = "/data/app/splitfixture/plugin2.apk";
    static const char *ordinary_apk = "/data/app/splitfixture/ordinary.apk";
    static const char *multi_apk = "/data/app/splitfixture/multi.apk";
    mg_jobj *base, *parent, *child, *bad, *base_dup, *feature, *refuse, *plugin, *plugin_dup;
    if (argc != 14) {
        fprintf(stderr, "usage: %s android-root base.apk parent.apk child.apk config.apk parent-alias.apk libsplitprobe.so plugin.apk plugin-loader.dex plugin2.apk ordinary.apk memory-cookie.dex multi.apk\n", argv[0]);
        return 2;
    }
    mg_core_init();
    if (!mg_dvm_start_android(argv[1])) return 1;
    {
        mg_jobj *first = NULL, *second = NULL;
        int after_first;
        check(mg_dvm_string_init("()V", NULL, &first) && first != NULL, "first StringFactory lookup");
        after_first = empty_factory_lookups;
        check(mg_dvm_string_init("()V", NULL, &second) && second != NULL, "cached StringFactory lookup");
        check(empty_factory_lookups == after_first, "repeated String constructor must reuse its factory");
    }
    for (int i = 0; i < 4; ++i) mg_fs_mount(guest[i], argv[i + 2]);
    mg_fs_mount(alias, argv[6]);
    mg_fs_mount(library, argv[7]);
    mg_fs_mount(plugin_apk, argv[8]);
    mg_fs_mount(plugin2_apk, argv[10]);
    mg_fs_mount(ordinary_apk, argv[11]);
    mg_fs_mount(multi_apk, argv[13]);
    mg_dvm_app_follows();
    if (mg_dvm_add_apk(argv[2]) != 1) return 1;
    if (!mg_dvm_add_dex_file(argv[9])) return 1;
    mg_dvm_dex_source_added(guest[0]);
    /* A high index must not consume any of the service or module slots. */
    if (!mg_dvm_register_isolated_apk(95, guest[1], argv[3], true, -1) ||
        !mg_dvm_register_isolated_apk(0, guest[2], argv[4], true, 95) ||
        !mg_dvm_register_isolated_apk(1, guest[3], argv[5], false, 95)) return 1;

    base = loader(guest[0], NULL);
    check(base != NULL, "base PathClassLoader");
    if (!base) return 1;
    mg_dvm_set_app_loader(base);
    check_cookie_jni(base, 1, guest[0]);
    base_dup = load(base, "t.Dup");
    check(base_dup && class_loader(base_dup) == base, "base class identity");

    {
        mg_jvalue a[2] = { { .l = mg_dvm_new_string(plugin_apk) }, { .l = base } };
        int scope, parent_scope;
        bool own_first;
        plugin = mg_dvm_new("t/OwnFirstLoader", "(Ljava/lang/String;Ljava/lang/ClassLoader;)V", a);
        scope = plugin ? mg_dvm_loader_scope(plugin) : 0;
        plugin_dup = load(plugin, "t.Dup");
        check_cookie_reflection(plugin, plugin_apk);
        check(scope > 0 && mg_dvm_scope_child(scope, &parent_scope, &own_first) &&
              parent_scope == 0 && own_first && mg_dvm_library_scope(scope) == 0 && mg_dvm_scope_root(scope) == 0,
              "own-first plugin uses a child class scope and the app native scope");
        check(plugin_dup && plugin_dup != base_dup && class_loader(plugin_dup) == plugin,
              "own-first plugin resolves its own duplicate");
        check(load(base, "t.Dup") == base_dup, "plugin does not replace the base class");
        {
            mg_jobj *bytes, *memory_loader, *memory_class;
            mg_jvalue wrap, ma[2];
            size_t size = 0;
            u8 *data = mg_file_read_all(argv[12], &size);
            bytes = data ? mg_dvm_new_array("[B", (i32)size) : NULL;
            if (bytes) memcpy(bytes->u.arr.data, data, size);
            free(data);
            ma[0].l = bytes;
            wrap.l = NULL;
            if (bytes) mg_dvm_call_static("java/nio/ByteBuffer", "wrap", "([B)Ljava/nio/ByteBuffer;", ma, &wrap);
            ma[0].l = wrap.l;
            ma[1].l = base;
            memory_loader = wrap.l ? mg_dvm_new("dalvik/system/InMemoryDexClassLoader",
                                                "(Ljava/nio/ByteBuffer;Ljava/lang/ClassLoader;)V", ma) : NULL;
            memory_class = load(memory_loader, "cookie.MemoryOnly");
            check(memory_class && class_loader(memory_class) == memory_loader && !load(base, "cookie.MemoryOnly"),
                  "in-memory DEX remains owned by its loader");
            check_cookie_jni(memory_loader, 1, NULL);
        }
        a[0].l = mg_dvm_new_string(plugin2_apk);
        plugin = mg_dvm_new("t/OwnFirstLoaderTwoArgs", "(Ljava/lang/String;Ljava/lang/ClassLoader;)V", a);
        scope = plugin ? mg_dvm_loader_scope(plugin) : 0;
        plugin_dup = load(plugin, "t.Dup");
        check(scope > 0 && mg_dvm_scope_child(scope, &parent_scope, &own_first) &&
              parent_scope == 0 && own_first && mg_dvm_library_scope(scope) == 0,
              "two-argument override uses its own app plugin scope");
        check(plugin_dup && plugin_dup != base_dup && class_loader(plugin_dup) == plugin,
              "two-argument override resolves its own duplicate");
    }

    bad = loader(guest[2], base);
    check(!mg_dvm_isolated_apk_loaded(0, bad) && !load(base, "t.Refuse"), "wrong parent must not attach to the base");
    bad = loader(guest[3], base);
    check(!mg_dvm_isolated_apk_loaded(1, bad) && !load(base, "u.Sub"), "config APK code must not join the base");

    parent = loader(alias, base);
    check(mg_dvm_isolated_apk_loaded(95, parent) &&
          mg_dvm_loader_scope(parent) != mg_dvm_library_scope(mg_dvm_loader_scope(parent)), "same-file alias uses the dedicated split scope");
    feature = load(parent, "u.Sub");
    check(feature && class_loader(feature) == parent, "feature class resolves its base superclass and retains feature identity");
    check(base_dup && load(parent, "t.Dup") == base_dup, "feature delegates a duplicate to the base first");
    child = loader(guest[2], parent);
    check(mg_dvm_isolated_apk_loaded(0, child) && mg_dvm_library_scope(mg_dvm_loader_scope(child)) == 0,
          "dependent split has a distinct Java scope but the app's library scope");
    refuse = load(child, "t.Refuse");
    check(refuse && class_loader(refuse) == child, "dependent split class identity");
    check(feature && load(child, "u.Sub") == feature, "dependent split sees its parent's definition");
    check(!load(parent, "t.Refuse"), "parent cannot resolve a class from its child");
    check(!load(base, "u.Sub"), "base cannot resolve a feature class");
    mg_dvm_set_app_loader(base);
    check(refuse && class_loader(refuse) == child, "updating app loader does not reassign feature classes");

    if (child) {
        mg_jvalue a[2] = { { .l = mg_dvm_new_string(library) }, { .l = child } }, r = { .l = NULL };
        bool ok = mg_dvm_call_static("java/lang/Runtime", "nativeLoad",
                                     "(Ljava/lang/String;Ljava/lang/ClassLoader;)Ljava/lang/String;", a, &r);
        if (ok && r.l) fprintf(stderr, "nativeLoad: %s\n", mg_dvm_string_utf8(r.l));
        check(ok && !r.l && mg_ld_find_lib("libsplitprobe.so"), "JNI_OnLoad sees split classes while the library is in the app namespace");
    }
    plugin = loader(ordinary_apk, base);
    check(plugin && mg_dvm_loader_scope(plugin) == 0 && load(plugin, "t.Dup") == base_dup,
          "ordinary app loader remains parent-first");
    {
        mg_jvalue a[2] = { { .l = mg_dvm_new_string(multi_apk) }, { .l = base } };
        mg_jobj *multi = mg_dvm_new("t/OwnFirstLoader", "(Ljava/lang/String;Ljava/lang/ClassLoader;)V", a);
        check(multi != NULL, "multidex loader");
        check_cookie_jni(multi, 1, multi_apk);
        check_cookie_jni(multi, 2, "/data/app/splitfixture/multi.apk!classes2.dex");
    }
    {
        mg_jobj *cookie = mg_dvm_new_array("[J", 2);
        char pending[256];
        if (cookie) ((i64 *)cookie->u.arr.data)[1] = INT64_MIN;
        if (cookie) mg_dvm_cookie_seen(NULL, cookie);
        check(cookie && mg_dvm_describe_pending(pending, sizeof(pending)) &&
              strstr(pending, "java.lang.InternalError") != NULL,
              "invalid cookie fails without interpreting an index as a pointer");
    }

    if (!failed) puts("ISOLATED_SPLIT_DVM_OK");
    return failed != 0;
}
