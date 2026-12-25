/*
 * The runtime and the JNI layer as one Java world.
 *
 * First from this side, on every host: the JNIEnv's own functions, called as
 * native code calls them (through the table, by their places in it), on
 * classes the fixtures define -- classes found, methods and fields looked up,
 * virtual and exact calls, objects made, strings and arrays both ways,
 * exceptions across the boundary -- and on a class no DEX file defines, which
 * stays the layer's own and whose objects bytecode can still hold.
 *
 * Then, where guest code can run, with a guest library (guest/t_jni.c): its
 * native methods called from bytecode and from here, and calling back.
 */
#include <stdio.h>

#include "../src/arm/mg_stubs.h"
#include "../src/bionic/mg_bionic.h"
#include "../src/dvm/mg_dvm_internal.h"
#include "../src/jni/mg_jni.h"
#include "../src/ld/mg_ld.h"
#include "mg_dvm_tests.h"

typedef void *ENV;
#define E ((ENV)mg_jni_env())
/* The n-th function of the JNIEnv. */
#define J(n, type) ((type)(*(void ***)mg_jni_env())[n])

static mg_jobj *find(const char *name) { return J(6, mg_jobj *(*)(ENV, const char *))(E, name); }
static void *method(mg_jobj *cls, const char *name, const char *sig) { return J(33, void *(*)(ENV, mg_jobj *, const char *, const char *))(E, cls, name, sig); }
static void *smethod(mg_jobj *cls, const char *name, const char *sig) { return J(113, void *(*)(ENV, mg_jobj *, const char *, const char *))(E, cls, name, sig); }
static void *field(mg_jobj *cls, const char *name, const char *sig) { return J(94, void *(*)(ENV, mg_jobj *, const char *, const char *))(E, cls, name, sig); }
static mg_jobj *make(mg_jobj *cls, void *ctor, const mg_jvalue *args) { return J(30, mg_jobj *(*)(ENV, mg_jobj *, void *, const mg_jvalue *))(E, cls, ctor, args); }
static i32 call_int(mg_jobj *o, void *m, const mg_jvalue *args) { return J(51, i32 (*)(ENV, mg_jobj *, void *, const mg_jvalue *))(E, o, m, args); }
static mg_jobj *call_obj(mg_jobj *o, void *m, const mg_jvalue *args) { return J(36, mg_jobj *(*)(ENV, mg_jobj *, void *, const mg_jvalue *))(E, o, m, args); }
static i32 scall_int(mg_jobj *c, void *m, const mg_jvalue *args) { return J(131, i32 (*)(ENV, mg_jobj *, void *, const mg_jvalue *))(E, c, m, args); }
static bool check(void) { return J(228, u8 (*)(ENV))(E) != 0; }
static const char *utf(mg_jobj *s) { return J(169, const char *(*)(ENV, mg_jobj *, u8 *))(E, s, NULL); }

static void thing_answer(mg_jcall *c) { c->ret.i = c->self ? 42 + c->args[0].i : -1; }

static const mg_jhle k_thing[] = {
    { "megler/test/Thing", "answer", "(I)I", thing_answer },
    { NULL, NULL, NULL, NULL },
};

typedef struct jni_thread_env {
    mg_addr address;
    void **initial;
    bool stable;
} jni_thread_env;

static MG_HOSTCB void read_thread_env(void *arg)
{
    jni_thread_env *result = (jni_thread_env *)arg;
    void ***env = (void ***)mg_jni_env();
    void *other[1] = {NULL};
    result->address = (mg_addr)env;
    result->initial = *env;
    *env = other;
    result->stable = mg_jni_env() == env && *env == other;
    *env = result->initial;
}

static void test_env_per_thread_aurora(void)
{
    void ***env = (void ***)mg_jni_env();
    void **original = *env;
    void *temporary[1] = {NULL};
    jni_thread_env result = {0};
    mg_thread *thread;
    say("JNIEnv keeps each thread's table pointer separate");
    *env = temporary;
    thread = mg_thread_start(read_thread_env, &result, 256 * 1024, "jni-env");
    if (thread) mg_thread_join(thread);
    CHECK(thread != NULL);
    CHECK(result.address != 0 && result.address != (mg_addr)env);
    CHECK(result.initial == original && result.stable);
    CHECK(mg_jni_env() == env && *env == temporary);
    *env = original;
}

/* Another thread's notify of the object the test thread waits on: once the wait has let go of its monitor (mg_dvm_tests_jni's monitors). */
static mg_jobj *volatile g_notify_on;
static volatile u32 g_notifier_id;     /* its id as the host gives it to the thread itself (mg_thread_id has none on POSIX) */
static MG_HOSTCB void notifier_main(void *arg)
{
    (void)arg;
    g_notifier_id = mg_thread_self_id();
    mg_sleep_ns(50000000ull);
    mg_dvm_monitor_enter(g_notify_on);
    mg_dvm_monitor_notify(g_notify_on, true);
    mg_dvm_monitor_exit(g_notify_on);
}

static void test_env(void)
{
    mg_jobj *rect_c, *square_c, *area_i, *arith, *wide, *exc, *rect, *square, *blob, *s, *a, *e, *thing_c, *thing;
    void *ctor, *area, *iarea, *describe, *w, *name, *sj, *m;
    mg_jvalue v[4];
    i32 n = 0;
    static const u16 wide_text[] = { 'z', 0x4E2D };
    static const i32 four[] = { 1, 2, 3, 4 };
    i32 back[4];
    say("the JNIEnv on the runtime's classes");
    memset(v, 0, sizeof(v));

    /* classes */
    rect_c = find("t/Rect");
    square_c = find("t/Square");
    area_i = find("t/HasArea");
    CHECK(rect_c && rect_c->kind == MG_J_CLASS && rect_c->dvm && rect_c == mg_dvm_class_object("t/Rect") && rect_c == mg_jni_class_object("t/Rect"));
    CHECK_STR(mg_jni_class_name(rect_c), "t/Rect");
    CHECK(J(10, mg_jobj *(*)(ENV, mg_jobj *))(E, square_c) == rect_c);                         /* GetSuperclass */
    CHECK(J(10, mg_jobj *(*)(ENV, mg_jobj *))(E, area_i) == NULL);
    CHECK(J(11, u8 (*)(ENV, mg_jobj *, mg_jobj *))(E, square_c, area_i) == 1);                 /* IsAssignableFrom */
    CHECK(J(11, u8 (*)(ENV, mg_jobj *, mg_jobj *))(E, rect_c, square_c) == 0);
    CHECK(find("[Lt/Rect;") == mg_dvm_class_object("[Lt/Rect;"));
    CHECK(!check());
    CHECK(find("t/NotThereAtAll") != NULL);                                                    /* nothing defines it: one of the layer's own, as ever */
    CHECK(find("t/Orphan") == NULL && check());                                                /* something defines it and it cannot be linked */
    CHECK_STR(thrown(), "java.lang.NoClassDefFoundError: no/such/Parent (needed by t/Orphan)");
    /* Finding a class does not initialise it (Android's FindClass does not either); asking for something of it does. This one's initialiser threw, long ago. */
    CHECK(find("t/Boom") != NULL && !check());
    CHECK(smethod(find("t/Boom"), "touch", "()I") == NULL && check());
    CHECK(!strncmp(thrown(), "java.lang.NoClassDefFoundError: Could not initialize class t/Boom | caused by java.lang.ExceptionInInitializerError", 115));

    /* objects and calls: virtual, exact, through an interface */
    ctor = method(rect_c, "<init>", "(II)V");
    area = method(rect_c, "area", "()I");
    CHECK(ctor && area);
    v[0].i = 3;
    v[1].i = 4;
    rect = make(rect_c, ctor, v);
    v[0].i = 4;
    square = make(square_c, method(square_c, "<init>", "(I)V"), v);
    v[0].i = 5;
    blob = make(find("t/Blob"), method(find("t/Blob"), "<init>", "(I)V"), v);
    CHECK(rect && square && blob && rect->dvm && !check());
    CHECK_INT(call_int(rect, area, NULL), 12);
    CHECK_INT(call_int(square, area, NULL), 1016);                                             /* Rect's id, Square's method */
    CHECK_INT(J(81, i32 (*)(ENV, mg_jobj *, mg_jobj *, void *, const mg_jvalue *))(E, square, rect_c, area, NULL), 16);   /* CallNonvirtualIntMethodA */
    iarea = method(area_i, "area", "()I");
    describe = method(area_i, "describe", "()Ljava/lang/String;");
    CHECK_INT(call_int(blob, iarea, NULL), 5);
    CHECK_INT(call_int(square, iarea, NULL), 1016);
    CHECK_STR(utf(call_obj(rect, describe, NULL)), "area 12");
    CHECK(J(31, mg_jobj *(*)(ENV, mg_jobj *))(E, square) == square_c);                         /* GetObjectClass */
    CHECK(J(32, u8 (*)(ENV, mg_jobj *, mg_jobj *))(E, square, area_i) == 1);                   /* IsInstanceOf */
    CHECK(J(32, u8 (*)(ENV, mg_jobj *, mg_jobj *))(E, blob, rect_c) == 0);
    arith = find("t/Arith");
    v[0].i = 2;
    v[1].i = 3;
    CHECK_INT(scall_int(arith, smethod(arith, "sum", "(II)I"), v), 5);
    wide = find("t/Wide");
    v[0].i = 7;
    v[1].j = 0x100000000ll;
    v[2].i = -3;
    v[3].j = 5;
    CHECK(J(134, i64 (*)(ENV, mg_jobj *, void *, const mg_jvalue *))(E, wide, smethod(wide, "mix", "(IJIJ)J"), v) == (7 + 0x100000000ll) * -3 - 5);
    CHECK(!check());

    /* what is not there is an exception and no id, as on Android */
    CHECK(method(rect_c, "nothing", "()V") == NULL && check());
    CHECK_STR(thrown(), "java.lang.NoSuchMethodError: no non-static method \"t/Rect.nothing()V\"");
    CHECK(smethod(rect_c, "area", "()I") == NULL);
    CHECK_STR(thrown(), "java.lang.NoSuchMethodError: no static method \"t/Rect.area()I\"");
    CHECK(field(rect_c, "w", "J") == NULL);
    CHECK_STR(thrown(), "java.lang.NoSuchFieldError: no \"J\" field \"w\" in class \"t/Rect\" or its superclasses");
    CHECK_INT(call_int(rect, NULL, NULL), 0);                                                  /* and a caller that goes on with no id gets zero */

    /* fields */
    w = field(rect_c, "w", "I");
    name = field(square_c, "name", "Ljava/lang/String;");                                      /* Shape's, asked of Square */
    CHECK(w && name);
    CHECK_INT(J(100, i32 (*)(ENV, mg_jobj *, void *))(E, rect, w), 3);                         /* GetIntField */
    J(109, void (*)(ENV, mg_jobj *, void *, i32))(E, rect, w, 7);                              /* SetIntField */
    CHECK_INT(call_int(rect, area, NULL), 28);
    CHECK_STR(utf(J(95, mg_jobj *(*)(ENV, mg_jobj *, void *))(E, square, name)), "square");    /* GetObjectField */
    sj = J(144, void *(*)(ENV, mg_jobj *, const char *, const char *))(E, wide, "sj", "J");    /* GetStaticFieldID */
    J(160, void (*)(ENV, mg_jobj *, void *, i64))(E, wide, sj, 0x1122334455667788ll);          /* SetStaticLongField */
    CHECK(J(151, i64 (*)(ENV, mg_jobj *, void *))(E, wide, sj) == 0x1122334455667788ll);       /* GetStaticLongField */
    CHECK(mg_dvm_get_static("t/Wide", "sj", &v[0]) && v[0].j == 0x1122334455667788ll);
    CHECK(mg_jni_get_field(rect, "h").i == 4);
    v[0].j = 0;
    v[0].i = 2;
    mg_jni_set_field(rect, "h", 'I', v[0]);
    CHECK_INT(call_int(rect, area, NULL), 14);

    /* strings: made here, read by bytecode; made by bytecode, read here */
    s = J(167, mg_jobj *(*)(ENV, const char *))(E, "h\xc3\xa9llo");                             /* NewStringUTF */
    CHECK(s && s->dvm && s->kind == MG_J_STRING);
    CHECK_INT(J(164, i32 (*)(ENV, mg_jobj *))(E, s), 5);                                       /* GetStringLength */
    CHECK_INT(J(165, const u16 *(*)(ENV, mg_jobj *, u8 *))(E, s, NULL)[1], 0xE9);              /* GetStringChars */
    CHECK_STR(utf(s), "h\xc3\xa9llo");
    CHECK_INT(J(168, i32 (*)(ENV, mg_jobj *))(E, s), 6);                                       /* GetStringUTFLength */
    CHECK_STR(mg_jni_string(s), "h\xc3\xa9llo");
    exc = find("t/Exc");
    v[0].j = 0;
    v[0].l = s;
    v[1].i = 1;
    CHECK_INT(scall_int(exc, smethod(exc, "charAt", "(Ljava/lang/String;I)I"), v), 0xE9);
    s = J(163, mg_jobj *(*)(ENV, const u16 *, i32))(E, wide_text, 2);                          /* NewString */
    CHECK_STR(utf(s), "z\xe4\xb8\xad");
    s = J(116, mg_jobj *(*)(ENV, mg_jobj *, void *, const mg_jvalue *))(E, find("t/Strings"), smethod(find("t/Strings"), "grown", "()Ljava/lang/String;"), NULL);
    CHECK_INT(J(164, i32 (*)(ENV, mg_jobj *))(E, s), 40);
    CHECK_STR(utf(s), "0123456789012345678901234567890123456789");
    s = make(find("java/lang/String"), method(find("java/lang/String"), "<init>", "(Ljava/lang/String;)V"), v);   /* NewObject of a String */
    CHECK(s && s != v[0].l && s->kind == MG_J_STRING);
    CHECK_STR(utf(s), "h\xc3\xa9llo");

    /* arrays */
    a = J(179, mg_jobj *(*)(ENV, i32))(E, 4);                                                  /* NewIntArray */
    CHECK(a && a->dvm && a->kind == MG_J_PRIM_ARRAY && J(171, i32 (*)(ENV, mg_jobj *))(E, a) == 4);
    CHECK_STR(mg_jni_class_name(a), "[I");
    J(211, void (*)(ENV, mg_jobj *, i32, i32, const void *))(E, a, 0, 4, four);                /* SetIntArrayRegion */
    v[0].l = a;
    CHECK_INT(scall_int(find("t/Guest"), smethod(find("t/Guest"), "sumArray", "([I)I"), v), 10);
    J(203, void (*)(ENV, mg_jobj *, i32, i32, void *))(E, a, 1, 2, back);                      /* GetIntArrayRegion */
    CHECK(back[0] == 2 && back[1] == 3);
    CHECK(((i32 *)J(187, void *(*)(ENV, mg_jobj *, u8 *))(E, a, NULL))[3] == 4);                /* GetIntArrayElements */
    a = J(172, mg_jobj *(*)(ENV, i32, mg_jobj *, mg_jobj *))(E, 2, find("java/lang/String"), mg_jni_new_string("x"));   /* NewObjectArray */
    CHECK(a && a->dvm && a->kind == MG_J_OBJ_ARRAY && a->u.oarr.len == 2);
    CHECK_STR(mg_jni_class_name(a), "[Ljava/lang/String;");
    J(174, void (*)(ENV, mg_jobj *, i32, mg_jobj *))(E, a, 1, mg_jni_new_string("y"));         /* SetObjectArrayElement */
    v[0].l = a;
    CHECK_STR(utf(J(116, mg_jobj *(*)(ENV, mg_jobj *, void *, const mg_jvalue *))(E, find("t/Guest"),
                                                                                  smethod(find("t/Guest"), "join", "([Ljava/lang/String;)Ljava/lang/String;"), v)), "x,y");
    CHECK_STR(utf(J(173, mg_jobj *(*)(ENV, mg_jobj *, i32))(E, a, 0)), "x");                   /* GetObjectArrayElement */
    CHECK(!check());
    J(174, void (*)(ENV, mg_jobj *, i32, mg_jobj *))(E, a, 0, rect);
    CHECK_STR(thrown(), "java.lang.ArrayStoreException: t/Rect cannot be stored in an array of type [Ljava/lang/String;");
    J(174, void (*)(ENV, mg_jobj *, i32, mg_jobj *))(E, a, 2, NULL);
    CHECK_STR(thrown(), "java.lang.ArrayIndexOutOfBoundsException: length=2; index=2");
    a = mg_jni_new_prim_array('D', 3);
    CHECK(a && a->dvm && a->u.arr.esz == 8 && a->u.arr.len == 3);
    a = mg_jni_new_object_array("t/Rect", 2);
    CHECK(a && a->dvm);
    CHECK_STR(mg_jni_class_name(a), "[Lt/Rect;");

    /* exceptions: bytecode's seen here, and one thrown here seen by the runtime */
    v[0].i = 7;
    v[1].i = 0;
    scall_int(exc, smethod(exc, "wrongCatch", "(II)I"), v);
    CHECK(check());
    e = J(15, mg_jobj *(*)(ENV))(E);                                                           /* ExceptionOccurred */
    CHECK(e && J(32, u8 (*)(ENV, mg_jobj *, mg_jobj *))(E, e, find("java/lang/RuntimeException")) == 1);
    J(17, void (*)(ENV))(E);                                                                   /* ExceptionClear */
    CHECK(!check() && mg_dvm_pending() == NULL);
    J(14, i32 (*)(ENV, mg_jobj *, const char *))(E, find("java/lang/IllegalStateException"), "from C");   /* ThrowNew */
    CHECK(check() && mg_dvm_pending() != NULL);
    CHECK_STR(thrown(), "java.lang.IllegalStateException: from C");
    J(13, i32 (*)(ENV, mg_jobj *))(E, e);                                                      /* Throw */
    CHECK_STR(thrown(), "java.lang.ArithmeticException: divide by zero");
    mg_jni_throw("java/lang/UnsupportedOperationException", "said the layer");
    CHECK(mg_jni_exception_clear() && !mg_jni_exception_clear());

    /* monitors */
    CHECK_INT(J(217, i32 (*)(ENV, mg_jobj *))(E, rect), 0);
    /*
     * A wait() says, for the main thread's profile, the class of what it waits on, and whose notify ended it: none when its
     * time ran out, the notifying thread's when one woke it (mg_java.c, hot_waits_say).
     */
    {
        mg_dvm_thread *self = mg_dvm_self();
        mg_thread *th;
        CHECK(mg_dvm_monitor_wait(rect, 1));
        CHECK(self->waiting_cls == mg_dvm_class_of(rect) && self->woken_by == 0);
        g_notify_on = rect;
        th = mg_thread_start(notifier_main, NULL, (size_t)64 << 10, "notifier");
        CHECK(th != NULL);
        if (th) {
            CHECK(mg_dvm_monitor_wait(rect, 5000));
            CHECK_INT(self->woken_by, g_notifier_id);
            mg_thread_join(th);
        }
    }
    CHECK(mg_dvm_monitor_notify(rect, false));                                                 /* only the owner may */
    CHECK_INT(J(218, i32 (*)(ENV, mg_jobj *))(E, rect), 0);
    CHECK_INT(J(218, i32 (*)(ENV, mg_jobj *))(E, rect), -1);
    CHECK_STR(thrown(), "java.lang.IllegalMonitorStateException: MonitorExit on an object this thread has not locked");

    /* RegisterNatives: a method the class declares is bound; one it does not is said, and is not an error */
    {
        struct { mg_addr name, sig, fn; } table[2];
        mg_dvm_method *bound = mg_dvm_find_method(mg_dvm_find_class("t/Natives"), "viaJni", "(IJ)J", true);
        table[0].name = (mg_addr)"viaJni";
        table[0].sig = (mg_addr)"(IJ)J";
        table[0].fn = (mg_addr)0x1234;
        table[1].name = (mg_addr)"notDeclared";
        table[1].sig = (mg_addr)"()V";
        table[1].fn = (mg_addr)0x5678;
        if (sizeof(mg_addr) == 4) {
            /* The table is the guest's, of 32-bit words: it can only be made here where a pointer is one. */
            CHECK_INT(J(215, i32 (*)(ENV, mg_jobj *, const void *, i32))(E, find("t/Natives"), table, 2), 0);
            CHECK(bound && bound->nat && bound->nat->jni == (void *)(mg_addr)0x1234);
            if (bound && bound->nat) {
                bound->nat->jni = NULL;
                bound->nat->bound = false;
            }
        }
        CHECK(bound != NULL && !check());
    }
    /* RegisterNatives on a subclass for a native method its superclass declares: bound there, as ART looks up the superclasses
       (Reanimated registers NativeProxyCommon's installJSIBindings on NativeProxy; Discord drew nothing for the miss). */
    {
        struct { mg_addr name, sig, fn; } table[1];
        mg_dvm_method *inherited = mg_dvm_find_method(mg_dvm_find_class("t/NativeBase"), "installBindings", "()V", false);
        table[0].name = (mg_addr)"installBindings";
        table[0].sig = (mg_addr)"()V";
        table[0].fn = (mg_addr)0x4321;
        if (sizeof(mg_addr) == 4) {
            CHECK_INT(J(215, i32 (*)(ENV, mg_jobj *, const void *, i32))(E, find("t/NativeChild"), table, 1), 0);
            CHECK(inherited && inherited->nat && inherited->nat->jni == (void *)(mg_addr)0x4321);
            if (inherited && inherited->nat) {
                inherited->nat->jni = NULL;
                inherited->nat->bound = false;
            }
        }
        CHECK(inherited != NULL && !check());
    }

    /* A class no DEX file defines: the layer's own, implemented in C as before, and its objects are objects bytecode can hold. */
    mg_jni_register(k_thing);
    thing_c = find("megler/test/Thing");
    thing = mg_jni_new_object("megler/test/Thing");
    CHECK(thing_c && thing && thing->dvm && thing_c->dvm && thing_c == mg_jni_class_object("megler/test/Thing"));
    CHECK_STR(mg_jni_class_name(thing), "megler/test/Thing");
    m = method(thing_c, "answer", "(I)I");
    v[0].j = 0;
    v[0].i = 8;
    CHECK(m != NULL);
    CHECK_INT(call_int(thing, m, v), 50);
    CHECK(method(thing_c, "anythingElse", "()V") != NULL && !check());                         /* never refused: it logs when called */
    v[0].i = 9;
    mg_jni_set_field(thing, "n", 'I', v[0]);
    CHECK_INT(mg_jni_get_field(thing, "n").i, 9);
    CHECK_INT(J(100, i32 (*)(ENV, mg_jobj *, void *))(E, thing, field(thing_c, "n", "I")), 9);
    v[0].l = thing;
    CHECK_STR(utf(J(116, mg_jobj *(*)(ENV, mg_jobj *, void *, const mg_jvalue *))(E, find("t/Shapes"),
                                                                                  smethod(find("t/Shapes"), "className", "(Ljava/lang/Object;)Ljava/lang/String;"), v)),
              "megler.test.Thing");
    CHECK_INT(scall_int(find("t/Shapes"), smethod(find("t/Shapes"), "what", "(Ljava/lang/Object;)I"), v), 0);
    a = mg_jni_new_object_array("java/lang/Object", 1);
    J(174, void (*)(ENV, mg_jobj *, i32, mg_jobj *))(E, a, 0, thing);
    CHECK(a->u.oarr.v[0] == thing && !check());
    a = mg_jni_new_object_array("megler/test/Thing", 3);
    CHECK(a && a->dvm);
    CHECK_STR(mg_jni_class_name(a), "[Lmegler/test/Thing;");
    (void)n;
}

#if MG_HOST_ARM32
/*
 * A native call under a guard (mg_jni_call_native_guarded, as the runtime calls the native methods of code Android runs in a
 * process of its own): guest code that faults beyond repair -- the stubs' udf, an undefined instruction -- ends the call,
 * which says it faulted, and the thread goes on: its guard is cleared, and the calls after it, guarded or not, are made.
 */
static void test_guarded_call(void)
{
    void *udf = mg_stub(MG_STUB_UDF), *read_tp = mg_stub(MG_STUB_READ_TPIDRURW);
    bool faulted = true;
    mg_jvalue v;
    int i;
    say("a guarded native call: a fault in it ends the call, not the process");
    CHECK(udf != NULL && read_tp != NULL);
    if (!udf || !read_tp) return;
    v = mg_jni_call_native_guarded(read_tp, NULL, "()I", NULL, &faulted);
    CHECK(!faulted);
    for (i = 0; i < 3; i++) {
        faulted = false;
        v = mg_jni_call_native_guarded(udf, NULL, "()I", NULL, &faulted);
        CHECK(faulted && v.j == 0);
        CHECK(mg_gthread_self()->fault_guard == NULL);
    }
    v = mg_jni_call_native_guarded(read_tp, NULL, "()I", NULL, &faulted);
    CHECK(!faulted);
    (void)mg_jni_call_native(read_tp, NULL, "()I", NULL);
}
#endif

/* Wherever guest code runs: the library is the build's own ABI's (tools/build-guest.sh <abi>). */
#if MG_GUEST_CODE
/*
 * What JNI costs native code, call by call (guest/t_jni.c, g_bench): each kind run in a loop of the guest library's long
 * enough to take 20 ms or more, less the loop's own time, as nanoseconds a call; and a native method called from bytecode,
 * less a static method of bytecode called the same way. Printed, not checked (the numbers are the machine's; under qemu
 * only their proportions say anything), but every kind must come back with its sum: no kind fails.
 */
static const char *const k_bench_kinds[] = {
    "the loop", "GetObjectClass+DeleteLocalRef", "FindClass+DeleteLocalRef", "GetMethodID", "GetStaticMethodID", "GetFieldID",
    "CallIntMethod", "CallStaticIntMethod", "CallVoidMethod", "NewObject+DeleteLocalRef", "AllocObject+DeleteLocalRef",
    "Get+SetIntField", "Set+GetObjectField+DeleteLocalRef", "NewIntArray+DeleteLocalRef", "Set+GetIntArrayRegion",
    "Get+ReleasePrimitiveArrayCritical", "New+DeleteGlobalRef", "New+DeleteWeakGlobalRef", "New+DeleteLocalRef",
    "Push+PopLocalFrame", "NewStringUTF+DeleteLocalRef", "Get+ReleaseStringUTFChars", "GetStringLength+GetStringRegion",
    "ExceptionCheck", "IsInstanceOf", "IsSameObject", "MonitorEnter+Exit", "malloc(48)+free", "malloc(1000)+free",
};

/* The ns one run of `n` takes, n made larger until a run takes 20 ms; *n_out the n run. */
static u64 bench_run(const char *cls, const char *name, const char *sig, int kind, bool with_kind, int *n_out, i64 *result)
{
    int n = 64;
    for (;;) {
        u64 t0, dt;
        mg_jvalue r;
        A[0].i = with_kind ? kind : n;
        A[1].i = n;
        t0 = mg_time_monotonic_ns();
        r = call(cls, name, sig);
        dt = mg_time_monotonic_ns() - t0;
        *result = with_kind ? r.j : r.i;
        if (dt >= 20000000ull || n >= (1 << 22) || (with_kind && *result < 0)) {
            *n_out = n;
            return dt;
        }
        n *= dt < 2000000ull ? 8 : 2;
    }
}

static void bench_jni(void)
{
    char line[1600];
    size_t at = 0;
    double base = 0, per;
    int kind, n, failed = 0;
    i64 r;
    u64 dt, dt2;
    say("what JNI costs native code, ns a call (the loop's own time taken away)");
    for (kind = 0; kind < (int)MG_COUNT(k_bench_kinds); kind++) {
        dt = bench_run("t/Guest", "bench", "(II)J", kind, true, &n, &r);
        if (r < 0 || *thrown()) {
            say("  %s: failed (%lld, %s)", k_bench_kinds[kind], (long long)r, thrown());
            mg_dvm_clear_pending();
            failed++;
            continue;
        }
        per = (double)dt / n;
        if (!kind) {
            base = per;
            continue;
        }
        at += (size_t)snprintf(line + at, sizeof(line) - at, "%s%s %.0f", at ? ", " : "", k_bench_kinds[kind], per > base ? per - base : 0.0);
        if (at > 1200) {
            say("  %s", line);
            at = 0;
        }
    }
    if (at) say("  %s", line);
    CHECK_INT(failed, 0);
    dt = bench_run("t/Guest", "nativeLoop", "(I)I", 0, false, &n, &r);
    per = (double)dt / n;
    dt2 = bench_run("t/Guest", "javaLoop", "(I)I", 0, false, &n, &r);
    say("  a static native method called from bytecode: %.0f ns a call, a static method of bytecode %.0f", per, (double)dt2 / n);
}

static void test_guest_natives(const char *guest_dir)
{
    mg_lib *lib;
    void *onload;
    mg_jobj *g, *sub, *made, *arr;
    mg_jvalue v;
    int i;
    say("native methods in a guest library");
    mg_ld_add_search_dir(guest_dir);
    lib = mg_ld_load("libt_jni.so");
    CHECK(lib != NULL);
    if (!lib) return;
    CHECK(mg_ld_init(lib));
    onload = mg_ld_sym(lib, "JNI_OnLoad");
    CHECK(onload != NULL);
    if (!onload) return;
    /* It registers twelve methods and a thirteenth the class does not have, which is said and not fatal. */
    CHECK_INT(MG_GFN(i32 (*)(void *, void *), onload)(mg_jni_vm(), NULL), 0x10006);
    CHECK_STR(thrown(), "");

    /* called from here: by its exported name, and registered ones with every kind of argument */
    A[0].i = 40;
    A[1].i = 2;
    CHECK_INT(call("t/Guest", "add", "(II)I").i, 42);
    A[0].i = 7;
    A[1].j = (i64)1 << 40;
    A[2].d = 2.5;
    A[3].f = 1.5f;
    A[4].l = mg_dvm_new_string("abc");
    arr = mg_dvm_new_array("[I", 3);
    for (i = 0; i < 3; i++) ((i32 *)arr->u.arr.data)[i] = i + 1;
    A[5].l = arr;
    CHECK(call("t/Guest", "mix", "(IJDFLjava/lang/String;[I)J").j == 7 + ((i64)1 << 40) + 25 + 15 + 3 + 6);
    /* and from bytecode */
    CHECK(call("t/Guest", "runMix", "()J").j == 7 + ((i64)1 << 40) + 25 + 15 + 3 + 6);
    for (i = 0; i < 14; i++) A[i].j = ((i64)1 << 33) + i;
    CHECK(call("t/Guest", "many", "(JJJJJJJJJJJJJJ)J").j == 105 * ((i64)1 << 33) + 910);
    A[0].d = 1.5;
    A[1].f = 2.5f;
    CHECK(call("t/Guest", "fmul", "(DF)D").d == 3.75);

    /* strings and arrays, each way */
    A[0].l = mg_dvm_new_string("w\xc3\xb6rld");
    CHECK_STR(text_of(call("t/Guest", "greet", "(Ljava/lang/String;)Ljava/lang/String;").l), "hello, w\xc3\xb6rld!");
    CHECK_STR(text_of(call("t/Guest", "runArrays", "()Ljava/lang/String;").l), "30:one,two,three");

    /* the library calling back: a static method, a virtual one as the object's own class has it, fields */
    v.j = 0;
    v.i = 3;
    g = mg_dvm_new("t/Guest", "(I)V", &v);
    sub = mg_dvm_new("t/GuestSub", "(I)V", &v);
    A[0].i = 5;
    CHECK_INT(vcall(g, "callBack", "(I)I").i, 10 + 15);
    A[0].i = 5;
    CHECK_INT(vcall(sub, "callBack", "(I)I").i, 10 + 1015);
    CHECK(mg_dvm_get_field(g, "count", &v) && v.i == 4);
    CHECK(mg_dvm_get_static("t/Guest", "total", &v) && v.i == 10);
    A[0].i = 77;
    made = call("t/Guest", "make", "(I)Lt/Guest;").l;
    CHECK(made && mg_dvm_get_field(made, "count", &v) && v.i == 77);
    CHECK_STR(mg_dvm_class_name(made), "t/Guest");
    CHECK_STR(thrown(), "");

    /* exceptions each way: the library's caught by bytecode, bytecode's seen and cleared by the library */
    CHECK_INT(call("t/Guest", "runCatch", "()I").i, 10);
    CHECK_STR(thrown(), "");
    call("t/Guest", "thrower", "()V");
    CHECK_STR(thrown(), "java.lang.IllegalStateException: from guest");
    CHECK_INT(call("t/Guest", "catcher", "()I").i, 1);
    CHECK_STR(thrown(), "");
    CHECK_INT(vcall(g, "locked", "()I").i, 0);
    CHECK_STR(thrown(), "");

    /*
     * The main thread's census of its native methods (mg_java.c, hot_native): the calling thread counts the JNI calls its
     * native code makes, by kind, and its mallocs and frees, and is in none of them once the method has returned.
     */
    {
        mg_dvm_thread *self = mg_dvm_self();
        u32 objects = self->jni_calls[DVM_JNI_NEW_OBJECT], ids = self->jni_calls[DVM_JNI_IDS], refs = self->jni_calls[DVM_JNI_REF];
        u32 mallocs = self->mallocs, frees = self->frees;
        A[0].i = 9;                    /* B_NEW_OBJECT */
        A[1].i = 10;
        CHECK(call("t/Guest", "bench", "(II)J").j == 10);
        /* (Its own NewObject before the loop, and the loop's ten; GetMethodID and GetFieldID before it; a DeleteLocalRef each.) */
        CHECK_INT(self->jni_calls[DVM_JNI_NEW_OBJECT] - objects, 11);
        CHECK_INT(self->jni_calls[DVM_JNI_IDS] - ids, 6);
        CHECK(self->jni_calls[DVM_JNI_REF] - refs >= 13);
        A[0].i = 27;                   /* B_MALLOC_SMALL */
        A[1].i = 5;
        CHECK(call("t/Guest", "bench", "(II)J").j == 5);
        CHECK(self->mallocs - mallocs >= 5 && self->frees - frees >= 5);
        CHECK_INT(self->jni_kind, DVM_JNI_NONE);
        CHECK_INT(self->in_malloc, 0);
    }
    bench_jni();
}

/*
 * A library loaded by Java whose JNI_OnLoad is in a library it needs: Microsoft OneDrive's libcore.so has none, and the
 * libQt.so it needs has the one that keeps the JavaVM, which libcore.so then reads. ART finds JNI_OnLoad with
 * dlsym(handle), which looks in the library and then in what it needs; while only a library's own was run here, OneDrive
 * ended at every start ("JavaVM can't be null for XpJniEnv"). libt_onload.so needs libt_onload_dep.so (guest/t_onload.c).
 */
static void test_onload_of_needed(void)
{
    mg_lib *lib, *dep;
    void *vm_of, *calls_of;
    say("JNI_OnLoad of a library that the one Java loads needs");
    CHECK(mg_dvm_load_library("libt_onload.so"));
    CHECK_STR(thrown(), "");
    lib = mg_ld_find_lib("libt_onload.so");
    dep = mg_ld_find_lib("libt_onload_dep.so");
    CHECK(lib && dep && lib != dep);
    if (!lib || !dep) return;
    CHECK(mg_ld_sym(lib, "JNI_OnLoad") == NULL && mg_ld_sym(dep, "JNI_OnLoad") != NULL);
    vm_of = mg_ld_sym(lib, "t_onload_vm");
    calls_of = mg_ld_sym(lib, "t_onload_calls");
    CHECK(vm_of && calls_of);
    if (!vm_of || !calls_of) return;
    /* The needed library's JNI_OnLoad has run, once, with the JavaVM. */
    CHECK(MG_GFN(void *(*)(void), vm_of)() == mg_jni_vm());
    CHECK_INT(MG_GFN(int (*)(void), calls_of)(), 1);
    /* Loaded by Java already: nothing is run again. */
    CHECK(mg_dvm_load_library("libt_onload.so"));
    CHECK_INT(MG_GFN(int (*)(void), calls_of)(), 1);
    /* The needed one, which Java has not loaded itself yet: its JNI_OnLoad runs for it too, as ART's does. */
    CHECK(mg_dvm_load_library("libt_onload_dep.so"));
    CHECK_INT(MG_GFN(int (*)(void), calls_of)(), 2);
    CHECK_STR(thrown(), "");
}
#endif

/*
 * ThrowNew of a class of another class scope (a service's, megler.ServiceClassLoader: GmsCore's LevelDB throws its own
 * LevelDbIoErrorException) throws that class: a Throwable bytecode can call, not a stand-in made from the class's name, which
 * the app's scope may not have (logging GmsCore's ended Play Store with an IncompatibleClassChangeError) or have as another.
 * The d8 program's DEX file (mg_dvm_tests_d8.c) in a scope of its own, while the app's has none of its classes: its
 * exception Main$Oops is then of that scope alone, as GmsCore's is.
 */
static mg_dvm_class *g_scoped;        /* d8t/Main$Oops of scope 13, once test_scoped_throw has found it */

static void test_scoped_throw(const char *fixtures)
{
    enum { SCOPE = 13 };
    static const char OOPS[] = "d8t/Main$Oops";
    char *path;
    static mg_map map;                                   /* (a DEX file is used where it lies: kept mapped) */
    mg_dvm_class *theirs;
    mg_jobj *e;
    say("JNI: ThrowNew of a class of another class scope");
    if (mg_dvm_class_exists(OOPS)) {
        say("  (the app's scope has %s already: the d8 program was run on this runtime first; not tested here)", OOPS);
        return;
    }
    path = mg_sprintf("%s/d8t.dex", fixtures);
    CHECK(mg_map_open(&map, path));
    free(path);
    if (!map.data) return;
    CHECK(mg_dvm_add_dex_scope(map.data, (size_t)map.size, "d8t.dex (scope 13)", SCOPE));
    theirs = mg_dvm_find_class_scope(OOPS, SCOPE);
    CHECK(theirs && theirs->scope == SCOPE && !mg_dvm_class_exists(OOPS));
    if (!theirs) return;
    J(14, i32 (*)(ENV, mg_jobj *, const char *))(E, mg_dvm_mirror(theirs), "from scope 13");   /* ThrowNew */
    e = mg_dvm_pending();
    CHECK(e && mg_dvm_class_of(e) == theirs && mg_dvm_is_instance(e, g_dvm.c_throwable));
    CHECK_STR(thrown(), "d8t.Main$Oops: from scope 13");
    /*
     * NewObjectArray of such a class: an array of that scope, of that class (it was looked for in the app's scope, and
     * Chromium's WebView ended with a NoClassDefFoundError for its AppWebMessagePort[]).
     */
    e = J(172, mg_jobj *(*)(ENV, i32, mg_jobj *, mg_jobj *))(E, 3, mg_dvm_mirror(theirs), NULL);   /* NewObjectArray */
    CHECK_STR(thrown(), "");
    CHECK(e && mg_dvm_array_length(e) == 3 && mg_dvm_class_of(e)->component == theirs && mg_dvm_class_of(e)->scope == SCOPE);
    g_scoped = theirs;
}

static volatile i32 g_lookup_lock_held;

static MG_HOSTCB void hold_lookup_lock(void *unused)
{
    (void)unused;
    mg_dvm_lock();
    mg_atomic_xchg(&g_lookup_lock_held, 1);
    mg_sleep_ns(600000000ull);
    mg_atomic_xchg(&g_lookup_lock_held, 0);
    mg_dvm_unlock();
}

static MG_HOSTCB void intern_from_thread(void *arg)
{
    const char **result = (const char **)arg;
    int i;
    for (i = 0; i < 1000; i++) *result = mg_dvm_intern("concurrent-lookup-regression");
}

static void test_known_lookups_without_lock(void)
{
    mg_dvm_class *rect = mg_dvm_find_class("t/Rect");
    mg_dvm_class *chars = mg_dvm_find_class_desc("[C");
    const char *name = mg_dvm_intern("referent");
    mg_thread *thread;
    mg_thread *interners[4] = {NULL};
    const char *names[4] = {NULL};
    u64 deadline;
    int i, wrong = 0;
    say("known classes and names can be found while another thread holds the runtime lock");
    CHECK(rect && chars && name);
    if (!rect || !chars || !name) return;
    if (g_scoped) CHECK(mg_dvm_find_class_scope("d8t/Main$Oops", 13) == g_scoped);
    mg_atomic_xchg(&g_lookup_lock_held, 0);
    thread = mg_thread_start(hold_lookup_lock, NULL, 128 * 1024, "lookup-lock");
    CHECK(thread != NULL);
    if (!thread) return;
    deadline = mg_time_monotonic_ns() + 2000000000ull;
    while (!g_lookup_lock_held && mg_time_monotonic_ns() < deadline) mg_sleep_ns(1000000ull);
    if (!g_lookup_lock_held) {
        CHECK(false);
        mg_thread_join(thread);
        return;
    }
    for (i = 0; i < 100; i++) {
        wrong += mg_dvm_find_class("t/Rect") != rect;
        wrong += mg_dvm_find_class_desc("[C") != chars;
        wrong += !mg_dvm_class_exists("t/Rect");
        wrong += mg_dvm_intern("referent") != name;
        if (g_scoped) {
            wrong += mg_dvm_find_class_scope("d8t/Main$Oops", 13) != g_scoped;
            wrong += !mg_dvm_class_exists_scope("d8t/Main$Oops", 13);
        }
    }
    CHECK_INT(g_lookup_lock_held, 1);
    CHECK_INT(wrong, 0);
    mg_thread_join(thread);
    for (i = 0; i < 4; i++) interners[i] = mg_thread_start(intern_from_thread, &names[i], 128 * 1024, "interner");
    for (i = 0; i < 4; i++) {
        CHECK(interners[i] != NULL);
        if (interners[i]) mg_thread_join(interners[i]);
    }
    for (i = 0; i < 4; i++) CHECK(names[i] && names[i] == names[0]);
}

/*
 * What native code asks again and again, while another thread holds the runtime's lock as a thread loading a class holds it:
 * a class found before, method and field IDs asked for before, an int[] and an array of a class made before -- none waits
 * for the lock (mg_jni.c: known_class, known_method, known_field, g_prim_arrays, mg_dvm_class.array_of). Each took the lock
 * once or twice, and Facebook's main thread makes 15000 native calls a frame as its feed scrolls (0.1.0.878), beside a
 * hundred threads that load classes.
 */
static volatile i32 g_lock_held, g_lock_hold_ms;
static MG_HOSTCB void runtime_lock_holder(void *arg)
{
    (void)arg;
    mg_dvm_lock();
    mg_atomic_xchg(&g_lock_held, 1);
    mg_sleep_ns((u64)g_lock_hold_ms * 1000000ull);
    mg_dvm_unlock();
    mg_atomic_xchg(&g_lock_held, 2);
}

static void test_lookups_beside_runtime_lock(void)
{
    mg_jobj *rect_c = find("t/Rect"), *arr, *objs;
    mg_dvm_class *ints, *rects;
    void *area, *w;
    mg_thread *t;
    u64 t0, waited;
    int i, wrong = 0;
    say("JNI lookups made before do not wait for the runtime's lock");
    area = method(rect_c, "area", "()I");
    w = field(rect_c, "w", "I");
    CHECK(rect_c && area && w);
    if (!rect_c || !area || !w) return;
    arr = J(179, mg_jobj *(*)(ENV, i32))(E, 2);                                                      /* NewIntArray, once */
    objs = J(172, mg_jobj *(*)(ENV, i32, mg_jobj *, mg_jobj *))(E, 2, rect_c, NULL);                 /* NewObjectArray, once */
    CHECK(arr && objs);
    if (!arr || !objs) return;
    ints = mg_dvm_class_of(arr);
    rects = mg_dvm_class_of(objs);
    CHECK(rects->component == mg_dvm_mirror_class(rect_c));
    /* (A collection, which takes the lock, not due during the rounds: one now.) */
    mg_dvm_gc("the JNI lookups' test", NULL);
    g_lock_held = 0;
    g_lock_hold_ms = 600;
    t = mg_thread_start(runtime_lock_holder, NULL, 128 * 1024, "lock-holder");
    CHECK(t != NULL);
    if (!t) return;
    while (!g_lock_held) mg_sleep_ns(1000000ull);
    t0 = mg_time_monotonic_ns();
    for (i = 0; i < 100; i++) {
        wrong += method(rect_c, "area", "()I") != area;
        wrong += field(rect_c, "w", "I") != w;
        wrong += find("t/Rect") != rect_c;
        arr = J(179, mg_jobj *(*)(ENV, i32))(E, 4);
        objs = J(172, mg_jobj *(*)(ENV, i32, mg_jobj *, mg_jobj *))(E, 3, rect_c, NULL);
        wrong += !arr || mg_dvm_class_of(arr) != ints || mg_dvm_array_length(arr) != 4;
        wrong += !objs || mg_dvm_class_of(objs) != rects || mg_dvm_array_length(objs) != 3;
    }
    waited = mg_time_monotonic_ns() - t0;
    /* (Still held when they were done: none of them waited for it.) */
    CHECK_INT(g_lock_held, 1);
    CHECK_INT(wrong, 0);
    say("  100 rounds of five while the lock was held: %.2f ms", (double)waited / 1e6);
    mg_thread_join(t);
    CHECK(!check());
}

/*
 * And the runtime's own lookups the layer's natives make, by name: an array class (pollInput's int[], String.toCharArray's
 * char[], CharsetUtils.toUtf8Bytes's byte[]), a class and a descriptor linked before, a name interned before (a field by its
 * name: Reference.clearReferent), a class of a service's scope found before (ServiceClassLoader.findClassNative) -- none
 * waits for the runtime's lock (mg_dvm_class.c: known_class, intern_known). Each took it every time, and Facebook's main
 * thread waited there while its pool threads linked classes (0.1.0.881).
 */
static void test_runtime_lookups_beside_lock(void)
{
    mg_jobj *rect_c = find("t/Rect"), *o, *a;
    mg_dvm_class *rect, *ints, *chars, *object;
    const char *referent = mg_dvm_intern("referent"), *w = mg_dvm_intern("w");
    mg_jvalue v;
    mg_thread *t;
    u64 t0, waited;
    int i, wrong = 0;
    say("the runtime's lookups by name of what was found before do not wait for its lock");
    CHECK(rect_c != NULL);
    if (!rect_c) return;
    rect = mg_dvm_mirror_class(rect_c);
    ints = mg_dvm_find_class("[I");
    chars = mg_dvm_find_class_desc("[C");
    object = mg_dvm_find_class_desc("Ljava/lang/Object;");
    o = mg_dvm_alloc_object(rect);
    CHECK(rect && ints && chars && object && o);
    if (!rect || !ints || !chars || !object || !o) return;
    if (g_scoped) CHECK(mg_dvm_find_class_scope("d8t/Main$Oops", 13) == g_scoped && mg_dvm_class_exists_scope("d8t/Main$Oops", 13));
    mg_dvm_gc("the runtime lookups' test", NULL);
    g_lock_held = 0;
    g_lock_hold_ms = 600;
    t = mg_thread_start(runtime_lock_holder, NULL, 128 * 1024, "lock-holder");
    CHECK(t != NULL);
    if (!t) return;
    while (!g_lock_held) mg_sleep_ns(1000000ull);
    t0 = mg_time_monotonic_ns();
    for (i = 0; i < 100; i++) {
        wrong += mg_dvm_find_class("[I") != ints;
        wrong += mg_dvm_find_class("t/Rect") != rect;
        wrong += mg_dvm_find_class_desc("[C") != chars;
        wrong += mg_dvm_find_class_desc("Ljava/lang/Object;") != object;
        wrong += !mg_dvm_class_exists("t/Rect");
        wrong += mg_dvm_intern("referent") != referent || mg_dvm_intern("w") != w;
        v.j = 0;
        v.i = i;
        wrong += !mg_dvm_set_field(o, "w", v);
        v.i = -1;
        wrong += !mg_dvm_get_field(o, "w", &v) || v.i != i;
        a = mg_dvm_new_array("[C", 5);
        wrong += !a || mg_dvm_class_of(a) != chars || mg_dvm_array_length(a) != 5;
        if (g_scoped) {
            wrong += mg_dvm_find_class_scope("d8t/Main$Oops", 13) != g_scoped;
            wrong += !mg_dvm_class_exists_scope("d8t/Main$Oops", 13);
        }
    }
    waited = mg_time_monotonic_ns() - t0;
    CHECK_INT(g_lock_held, 1);
    CHECK_INT(wrong, 0);
    say("  100 rounds of %d while the lock was held: %.2f ms", g_scoped ? 12 : 10, (double)waited / 1e6);
    mg_thread_join(t);
    CHECK(!mg_dvm_pending());
}

/*
 * Each thread its own JNIEnv, as ART's: a table native code puts in its thread's JNIEnv is that thread's alone. Chrome 158
 * puts one in with its own FindClass, which then calls the FindClass of the table it replaced, kept for its thread; with
 * one JNIEnv for the process, Google Play services' threads in Chrome's process had its table too and ended Chrome.
 */
typedef struct other_env {
    void *env, *table;
} other_env;
static MG_HOSTCB void env_of_other_thread(void *arg)
{
    other_env *o = (other_env *)arg;
    o->env = mg_jni_env();
    o->table = *(void **)o->env;
}
static void test_env_per_thread(void)
{
    static void *replaced[240];
    void *env = mg_jni_env(), *table = *(void **)env;
    other_env o;
    mg_thread *t;
    say("each thread its own JNIEnv: a table put in one is that thread's alone");
    CHECK(env == mg_jni_env() && table != NULL);
    memcpy(replaced, table, sizeof(replaced));
    *(void **)env = replaced;
    o.env = o.table = NULL;
    t = mg_thread_start(env_of_other_thread, &o, 256 * 1024, "jni-env");
    CHECK(t != NULL);
    if (t) mg_thread_join(t);
    CHECK(o.env != NULL && o.env != env && o.table == table);
    CHECK(*(void **)mg_jni_env() == (void *)replaced);
    *(void **)env = table;
}

void test_jni(const char *guest_dir, const char *fixtures)
{
    test_env_per_thread_aurora();
    test_env();
    test_lookups_beside_runtime_lock();
    test_env_per_thread();
    if (fixtures) test_scoped_throw(fixtures);
    test_known_lookups_without_lock();
    test_runtime_lookups_beside_lock();
#if MG_HOST_ARM32
    test_guarded_call();
#endif
#if MG_GUEST_CODE
    if (guest_dir) {
        test_guest_natives(guest_dir);
        test_onload_of_needed();
    } else say("(no guest libraries were named: native methods in a guest library are not tested)");
#else
    (void)guest_dir;
#endif
}
