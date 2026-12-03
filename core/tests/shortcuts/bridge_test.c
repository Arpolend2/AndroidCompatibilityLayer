#include "../../src/drivers/mg_java_shortcuts.h"
#include "../../src/host/mg_host.h"
#include "../../src/dvm/mg_dvm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

static int log_count;
static char last_log[128];
void mg_log(int level, const char *fmt, ...) {
    va_list args;
    (void)level;
    va_start(args, fmt);
    vsnprintf(last_log, sizeof(last_log), fmt, args);
    va_end(args);
    log_count++;
}
static u64 now;
void mg_lock_acquire(mg_lock *lock) { pthread_mutex_lock(&lock->m); }
void mg_lock_release(mg_lock *lock) { pthread_mutex_unlock(&lock->m); }
u64 mg_time_monotonic_ns(void) { return now; }
const char *mg_dvm_string_utf8(mg_jobj *string) { return string ? string->u.str.utf8 : NULL; }
mg_jobj *mg_dvm_new_string(const char *text) {
    mg_jobj *value = calloc(1, sizeof(*value));
    value->kind = MG_J_STRING;
    value->u.str.utf8 = strdup(text);
    return value;
}
mg_jobj *mg_dvm_new_array(const char *type, i32 length) {
    mg_jobj *value = calloc(1, sizeof(*value));
    (void)type;
    value->kind = MG_J_OBJ_ARRAY;
    value->u.oarr.len = (u32)length;
    value->u.oarr.v = calloc((size_t)length, sizeof(mg_jobj *));
    return value;
}

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "failed: %s (%d)\n", #x, __LINE__); return 1; } } while (0)
static mg_jhle_fn method(const char *name) {
    const mg_jhle *entry = mg_java_shortcuts_natives();
    for (; entry->cls; entry++) if (!strcmp(entry->name, name)) return entry->fn;
    abort();
}
static void publish(uint64_t revision, mg_jobj *entries) {
    mg_jvalue args[2] = {{0}};
    mg_jcall call = {0};
    args[0].j = (i64)revision;
    args[1].l = entries;
    call.args = args;
    method("publish")(&call);
}
static void invalidate(void) { mg_jcall call = {0}; method("invalidate")(&call); }
static bool native_boolean(const char *name, uint64_t request) {
    mg_jvalue arg = {0};
    mg_jcall call = {0};
    arg.j = (i64)request; call.args = &arg;
    method(name)(&call);
    return call.ret.z != 0;
}
static void finish(uint64_t request, int status) {
    mg_jvalue args[2] = {{0}};
    mg_jcall call = {0};
    args[0].j = (i64)request; args[1].i = status; call.args = args;
    method("finish")(&call);
}
static mg_jobj *take(void) {
    mg_jcall call = {0};
    method("take")(&call);
    return call.ret.l;
}

int main(void) {
    mg_shortcut_snapshot snapshot;
    uint64_t generation, request;
    mg_jobj *entries = mg_dvm_new_array("[Ljava/lang/String;", 8);
    const char *values[] = {"id1", "One", "id2", "Two", "id3", "Three", "id4", "Four"};
    for (int i = 0; i < 8; i++)
        mg_dvm_ref_store(&entries->u.oarr.v[i], mg_dvm_new_string(values[i]));
    mg_java_shortcuts_start();
    CHECK(mg_java_shortcuts_snapshot(&snapshot) && snapshot.count == 0);
    generation = snapshot.generation;
    publish(generation, entries);
    CHECK(mg_java_shortcuts_snapshot(&snapshot) && snapshot.count == 3 && !strcmp(snapshot.labels[2], "Three"));
    CHECK(log_count == 1 && !strcmp(last_log, "SHORTCUTS received=3"));
    generation = snapshot.generation;
    publish(generation, entries);
    CHECK(mg_java_shortcuts_snapshot(&snapshot) && snapshot.generation == generation);
    CHECK(log_count == 1);
    CHECK(!mg_java_shortcuts_request(generation - 1, 0));
    CHECK(!mg_java_shortcuts_request(generation, 3));
    request = mg_java_shortcuts_request(generation, 0);
    CHECK(request && mg_java_shortcuts_status(request) == MG_SHORTCUT_PENDING);
    CHECK(!mg_java_shortcuts_request(generation, 1));
    CHECK(mg_java_shortcuts_cancel(request));
    CHECK(mg_java_shortcuts_status(request) == MG_SHORTCUT_CANCELLED);
    CHECK(!native_boolean("claim", request));
    request = mg_java_shortcuts_request(generation, 1);
    CHECK(!native_boolean("claim", request));
    mg_jobj *delivery = take();
    CHECK(delivery && delivery->u.oarr.len == 2);
    CHECK(!strcmp(mg_dvm_string_utf8(delivery->u.oarr.v[1]), "id2"));
    CHECK(!take());
    CHECK(request && native_boolean("claim", request));
    CHECK(!mg_java_shortcuts_cancel(request));
    finish(request, MG_SHORTCUT_DISPATCHED);
    CHECK(mg_java_shortcuts_status(request) == MG_SHORTCUT_DISPATCHED);
    request = mg_java_shortcuts_request(generation, 0);
    CHECK(request);
    now += 5000000000ull;
    CHECK(mg_java_shortcuts_status(request) == MG_SHORTCUT_EXPIRED);
    request = mg_java_shortcuts_request(generation, 0);
    invalidate();
    CHECK(mg_java_shortcuts_status(request) == MG_SHORTCUT_REJECTED);
    CHECK(log_count == 1);
    publish(generation, entries);
    CHECK(mg_java_shortcuts_snapshot(&snapshot) && snapshot.count == 0 && snapshot.generation != generation);
    CHECK(log_count == 1);
    publish(snapshot.generation, entries);
    CHECK(mg_java_shortcuts_snapshot(&snapshot) && snapshot.count == 3);
    CHECK(log_count == 2 && !strcmp(last_log, "SHORTCUTS received=3"));
    invalidate();
    CHECK(mg_java_shortcuts_snapshot(&snapshot) && snapshot.count == 0);
    mg_jobj *empty = mg_dvm_new_array("[Ljava/lang/String;", 0);
    publish(snapshot.generation, empty);
    CHECK(log_count == 3 && !strcmp(last_log, "SHORTCUTS received=0"));
    publish(snapshot.generation, empty);
    CHECK(log_count == 3);
    publish(snapshot.generation, entries);
    CHECK(mg_java_shortcuts_snapshot(&snapshot) && snapshot.count == 3);
    request = mg_java_shortcuts_request(snapshot.generation, 0);
    mg_java_shortcuts_stop();
    CHECK(mg_java_shortcuts_status(request) == MG_SHORTCUT_REJECTED);
    CHECK(mg_java_shortcuts_snapshot(&snapshot) && snapshot.count == 0);
    puts("shortcut native bridge checks passed");
    return 0;
}
