/*
 * Megler's Java API (dvm/mg_dvm.h) over Android's own runtime, ART (docs/ART-PLAN.md, milestone 3).
 *
 * The framework's native methods (megler.*, android.opengl.*, ...) and the driver are written against mg_dvm.h: objects are
 * mg_jobj pointers, a native is an mg_jhle_fn that reads its arguments from an mg_jcall. Under ART the objects are ART's,
 * reached only through JNI. This layer stands between: every Java object that reaches C is given an mg_jobj of its own -- a
 * "handle" holding a JNI global reference, one per object (found again by identity), so that a native's ->native state
 * stays with its object -- and every registered mg_jhle native is registered with ART by RegisterNatives, through a
 * trampoline that turns ART's call (JNIEnv, this, arguments as AAPCS softfp words) into an mg_jcall and back.
 *
 * What a handle shows of its object, as the natives read it directly:
 *   a string     u.str.utf8, u.str.u16, u.str.len16: read when the handle is made (strings do not change)
 *   an array     u.arr (a primitive one) or u.oarr (of objects): a copy of the elements, read again each time the handle
 *                is given to C (a native's argument, a field read, an element), and written back to the array when the
 *                native returns or C calls into Java (mg_artvm_flush), as JNI's Get/Release<Type>ArrayElements do
 *   a class      u.klass.jc: this layer's mg_jclass of the class's name
 *
 * Handles are kept for good for now (each a global reference): enough for the test apps, not for a long-running app
 * (ART allows 51200 global references). Weak handles, strong while C holds them, are the next step.
 *
 * Only on 32-bit ARM, where guest and host code share one calling convention (softfp) and one address space.
 */
#ifndef MG_ARTVM_H
#define MG_ARTVM_H

#include "../mg_base.h"
#include "../jni/mg_jni.h"

#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Starts the layer over a VM that JNI_CreateJavaVM made: `vm` its JavaVM, `env` the calling thread's JNIEnv. */
bool mg_artvm_start(void *vm, void *env);
bool mg_artvm_on(void);

/*
 * The driver's way in (mg_dvm_start_android with the flag `art`): the Android root (a host folder, seen as /system) kept,
 * and nothing started yet. The DEX files and APKs the driver adds after it are collected -- the framework's before
 * mg_artvm_app_follows, the app's after -- and ART is made at the first call that needs it (mg_artvm_env), with libcore
 * (Megler's overlay first) on its boot class path and the rest on the class path of its system class loader, one
 * namespace as the dvm's. ART cannot add to its boot class path once started, so nothing is started before.
 * mg_artvm_routed: whether the dvm's API goes here.
 */
bool mg_artvm_prepare(const char *root);
/* Whether the app runs on ART (mg_artvm_set_root decided it): the loader leaves out Megler's own libart.so then (ld/mg_ld.c). */
bool mg_artvm_flagged(void);
/* Before the Java driver's root is known: whether ART is likely (no flag dvm, and Windows or the flag art). */
bool mg_artvm_presumed(void);
/* The Java driver's Android root: ART chosen where it has lib-art/libart.so (on Windows) or the flag art says so, Megler's
 * VM where the flag dvm does or there is no ART; once, the first call deciding. */
void mg_artvm_set_root(const char *root);
bool mg_artvm_routed(void);
bool mg_artvm_add_path(const char *host_path);
void mg_artvm_app_follows(void);
/* An APK of the driver's: the framework's on the system class path; the app's left to the app's loader (set_app_loader). */
bool mg_artvm_add_apk(const char *host_path);
/*
 * One of the app's splits, as the app's class loader has it after its base (not one it loads in isolation): its host path
 * and its name from its manifest ("df_vk"), the guest's /data/app/<package>-1/split_<name>.apk. Told in their order,
 * before ART starts, so that their code is compiled ahead of time with the base's (compile_app).
 */
void mg_artvm_note_split(const char *host_path, const char *name);
/*
 * Google Play services' APK and its splits' folder (host paths), for an app whose process runs them (not Google Play
 * services' own): their code compiled ahead of time once for every app, into the shared folder, by the first app's
 * compile out of sight (compile_gms), and that code mounted beside them as their odex (mg_artvm_gms_mount).
 */
void mg_artvm_note_gms(const char *host_apk, const char *splits_dir);
/* And Google Services Framework's APK (host path), compiled and mounted with them (/system/priv-app/GoogleServicesFramework/oat). */
void mg_artvm_note_gsf(const char *host_apk);
/* Google Play services' compiled code, where it is there for these APKs, boot image and framework: mounted as
   /system/priv-app/GmsCore/oat, where ART looks for their odex files. After /system/priv-app/GmsCore is mounted. */
void mg_artvm_gms_mount(void);
/* The app's class loader: classes C asks for by name and the system's loaders have not are looked for there. */
void mg_artvm_set_app_loader(mg_jobj *loader);
/* A slot C keeps an object in (mg_dvm_add_root): its handle keeps its object for good. */
void mg_artvm_add_root(mg_jobj **slot);

/*
 * A jobject the app's native code hands Megler (AAssetManager_fromJava, AndroidBitmap_lockPixels...): under Megler's
 * runtime its JNI's jobjects are the objects themselves; under ART, a reference of ART's, whose handle this gives.
 * mg_artvm_out: an object back to the app's native code, a local reference of ART's under ART.
 */
mg_jobj *mg_artvm_in(void *jobject);
void *mg_artvm_out(mg_jobj *o);

/* Whether `o` is an object of the runtime's (the dvm's, or ART's handle), not one of Megler's own JNI layer's. */
#define MG_RUNTIME_OBJ(o) ((o) && ((o)->dvm || mg_artvm_routed()))

/* The calling thread's JNIEnv, attaching the thread to the VM when it is not yet. */
void *mg_artvm_env(void);

/* Natives in C, as mg_dvm_register takes them: kept, and registered with ART for each class it has (mg_artvm_bind). */
void mg_artvm_register(const mg_jhle *table);
/* Registers the natives kept so far for every class of theirs the VM can find now; returns how many were registered. */
int mg_artvm_bind(void);

/* Handles and references. */
mg_jobj *mg_artvm_handle(void *ref);            /* the handle of a JNI reference (any kind); NULL for null */
void *mg_artvm_ref(const mg_jobj *o);            /* the handle's global reference; NULL for NULL */
void mg_artvm_flush(void);                       /* arrays C changed written back to their objects */

/* The dvm's API, over ART: as mg_dvm.h describes each. */
bool mg_artvm_call_static(const char *cls, const char *name, const char *sig, const mg_jvalue *args, mg_jvalue *ret);
bool mg_artvm_call_virtual(mg_jobj *self, const char *name, const char *sig, const mg_jvalue *args, mg_jvalue *ret);
mg_jobj *mg_artvm_new(const char *cls, const char *ctor_sig, const mg_jvalue *args);
mg_jobj *mg_artvm_class_object(const char *cls);
const char *mg_artvm_class_name(const mg_jobj *o);
bool mg_artvm_instance_of(mg_jobj *o, const char *cls);
mg_jobj *mg_artvm_new_string(const char *utf8);
mg_jobj *mg_artvm_new_string_utf16(const u16 *chars, i32 len);
const u16 *mg_artvm_string_utf16(mg_jobj *s, i32 *len);
const char *mg_artvm_string_utf8(mg_jobj *s);
mg_jobj *mg_artvm_new_array(const char *array_class, i32 len);
bool mg_artvm_get_static(const char *cls, const char *name, mg_jvalue *out);
bool mg_artvm_set_static(const char *cls, const char *name, mg_jvalue v);
bool mg_artvm_get_field(mg_jobj *o, const char *name, mg_jvalue *out);
bool mg_artvm_set_field(mg_jobj *o, const char *name, mg_jvalue v);
bool mg_artvm_throw_msg(const char *cls, const char *msg);
/* What Megler's jni layer (jni/mg_jni.c) does with the dvm's objects, done with ART's. */
void *mg_artvm_vm(void);
mg_jobj *mg_artvm_alloc_object(const char *cls);
mg_jobj *mg_artvm_new_direct_buffer(void *address, i64 capacity);
void *mg_artvm_direct_buffer(mg_jobj *o, i64 *capacity);
/* A primitive array's elements where ART keeps them (CMS moves no object: valid while it lives), NULL where it cannot say. */
void *mg_artvm_array_address(mg_jobj *o);
/* A host thread as one of the app's (mg_dvm_thread_attach) and its end (mg_dvm_thread_detach); an object thrown. */
bool mg_artvm_attach(const char *name, bool daemon);
void mg_artvm_detach(void);
void mg_artvm_throw_object(mg_jobj *e);
/* A shared library of the app's on its own class loader (megler.Native.appLibraryPaths), and those so far ("a:b"), or NULL. */
bool mg_artvm_add_app_library(const char *host_path);
const char *mg_artvm_app_libraries(void);
/* A scope loader (megler.ServiceClassLoader under ART) and its scope: native methods of its classes run in that scope. */
void mg_artvm_note_scope_loader(mg_jobj *loader, int scope);
mg_jobj *mg_artvm_throwable_loader(mg_jobj *t);
struct mg_thread *mg_artvm_host_of_peer(mg_jobj *peer);
void mg_artvm_gc_totals(u64 *collections, u64 *ns);
/* ART's collector asked for what Megler's natives want (dvm/mg_dvm_gc.c routes here): a collection, finalization, native memory made. */
bool mg_artvm_gc(const char *reason);
void mg_artvm_run_finalization(void);
void mg_artvm_native_allocation(i64 bytes);
/*
 * The heap's tail (mg_artvm.c): the heap starts with a growth limit below its capacity, its main space in pieces.
 * mg_artvm_heap_bound: the app is bound (megler.AppRunner): without largeHeap the heap is clamped to the limit, as Android
 * clamps it. mg_artvm_heap_short: the addresses run short (any thread, a literal `why`): the next check clamps the heap where
 * it does not need its tail. mg_artvm_heap_tick: that check, on the main thread as frames are drawn (it clears the limit
 * where the heap comes near it). mg_artvm_heap_give: a picture found no room (on its attached thread): the heap clamped now
 * where it does not need its tail, true where it was. mg_artvm_heap_said: "; the heap's growth limit ..." for the memory
 * line, or "".
 */
void mg_artvm_heap_bound(bool large_heap);
void mg_artvm_heap_short(const char *why);
void mg_artvm_heap_tick(void);
bool mg_artvm_heap_give(const char *why);
void mg_artvm_heap_said(char *out, size_t cap);
/* The heap's growth limit in MB (ActivityManager.getMemoryClass's), 0 where ART does not run or none is set. */
u32 mg_artvm_heap_limit_mb(void);
/* The bridge's handles: all, those holding a strong reference, the weak global references they hold, and those of live strings and arrays let go of unused so far. */
void mg_artvm_handle_counts(u32 *handles, u32 *strong, u32 *weak, u32 *released);
bool mg_artvm_throw_fmt(const char *cls, const char *fmt, va_list ap);
mg_jobj *mg_artvm_pending(void);
void mg_artvm_clear_pending(void);
const char *mg_artvm_describe_pending(char *buf, size_t n);

#ifdef __cplusplus
}
#endif

#endif

/* At the top of a dvm/mg_dvm.h function: the call done by mg_artvm when ART runs the app (32-bit ARM only). */
#if MG_ARCH_ARM32
#define MG_ART_ROUTE(call) do { if (mg_artvm_routed()) return call; } while (0)
#define MG_ART_ROUTE_VOID(call) do { if (mg_artvm_routed()) { call; return; } } while (0)
#else
#define MG_ART_ROUTE(call) ((void)0)
#define MG_ART_ROUTE_VOID(call) ((void)0)
#endif
