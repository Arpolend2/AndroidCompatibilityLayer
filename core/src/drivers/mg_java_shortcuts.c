#include "mg_java_shortcuts.h"
#include "../dvm/mg_dvm.h"
#include "../host/mg_host.h"
#include <stdio.h>
#include <string.h>

#define ID_SIZE 1024
#define REQUEST_TIMEOUT_NS (5ull * 1000000000ull)

static mg_lock lock = MG_LOCK_INIT;
static struct {
    bool running, taken, claimed, dirty;
    uint64_t generation, next_request, request, request_generation, deadline;
    int count, status;
    char ids[MG_SHORTCUT_LIMIT][ID_SIZE];
    char labels[MG_SHORTCUT_LIMIT][MG_SHORTCUT_LABEL_SIZE];
    char request_id[ID_SIZE];
} state;

static void expire(void)
{
    if (state.status == MG_SHORTCUT_PENDING && !state.claimed && mg_time_monotonic_ns() >= state.deadline)
        state.status = MG_SHORTCUT_EXPIRED;
}

static void invalidate(void)
{
    if (++state.generation == 0) ++state.generation;
    state.count = 0;
    state.dirty = true;
    memset(state.ids, 0, sizeof(state.ids));
    memset(state.labels, 0, sizeof(state.labels));
    if (state.status == MG_SHORTCUT_PENDING && !state.claimed) state.status = MG_SHORTCUT_REJECTED;
}

void mg_java_shortcuts_start(void)
{
    mg_lock_acquire(&lock);
    state.running = true;
    invalidate();
    mg_lock_release(&lock);
}

void mg_java_shortcuts_stop(void)
{
    mg_lock_acquire(&lock);
    state.running = false;
    invalidate();
    if (state.status == MG_SHORTCUT_PENDING) state.status = MG_SHORTCUT_REJECTED;
    mg_lock_release(&lock);
}

bool mg_java_shortcuts_snapshot(mg_shortcut_snapshot *out)
{
    if (!out) return false;
    mg_lock_acquire(&lock);
    expire();
    memset(out, 0, sizeof(*out));
    out->generation = state.generation;
    out->count = state.running ? state.count : 0;
    memcpy(out->labels, state.labels, (size_t)out->count * MG_SHORTCUT_LABEL_SIZE);
    mg_lock_release(&lock);
    return true;
}

uint64_t mg_java_shortcuts_request(uint64_t generation, int index)
{
    uint64_t result = 0;
    mg_lock_acquire(&lock);
    expire();
    if (state.running && state.status != MG_SHORTCUT_PENDING && generation == state.generation
            && index >= 0 && index < state.count) {
        if (++state.next_request == 0) ++state.next_request;
        result = state.request = state.next_request;
        state.request_generation = generation;
        memcpy(state.request_id, state.ids[index], ID_SIZE);
        state.deadline = mg_time_monotonic_ns() + REQUEST_TIMEOUT_NS;
        state.status = MG_SHORTCUT_PENDING;
        state.taken = false;
        state.claimed = false;
    }
    mg_lock_release(&lock);
    return result;
}

int mg_java_shortcuts_status(uint64_t request)
{
    int result;
    mg_lock_acquire(&lock);
    expire();
    result = request && request == state.request ? state.status : MG_SHORTCUT_UNKNOWN;
    mg_lock_release(&lock);
    return result;
}

bool mg_java_shortcuts_cancel(uint64_t request)
{
    bool cancelled = false;
    mg_lock_acquire(&lock);
    expire();
    if (request && request == state.request && state.status == MG_SHORTCUT_PENDING && !state.claimed) {
        state.status = MG_SHORTCUT_CANCELLED;
        cancelled = true;
    }
    mg_lock_release(&lock);
    return cancelled;
}

static void native_invalidate(mg_jcall *call)
{
    (void)call;
    mg_lock_acquire(&lock);
    if (state.running) invalidate();
    mg_lock_release(&lock);
}

static void native_publish(mg_jcall *call)
{
    uint64_t expected = (uint64_t)call->args[0].j;
    mg_jobj *array = call->args[1].l;
    char ids[MG_SHORTCUT_LIMIT][ID_SIZE] = {{0}};
    char labels[MG_SHORTCUT_LIMIT][MG_SHORTCUT_LABEL_SIZE] = {{0}};
    bool report = false;
    int count = 0;
    u32 i;
    if (!array || array->kind != MG_J_OBJ_ARRAY || (array->u.oarr.len & 1)) return;
    for (i = 0; i + 1 < array->u.oarr.len && count < MG_SHORTCUT_LIMIT; i += 2) {
        const char *id = mg_dvm_string_utf8(array->u.oarr.v[i]);
        const char *label = mg_dvm_string_utf8(array->u.oarr.v[i + 1]);
        if (!id || !label || !id[0] || !label[0] || strlen(id) >= ID_SIZE
                || strlen(label) >= MG_SHORTCUT_LABEL_SIZE) continue;
        strcpy(ids[count], id);
        strcpy(labels[count], label);
        count++;
    }
    mg_lock_acquire(&lock);
    if (state.running && expected == state.generation) {
        if (count != state.count || memcmp(ids, state.ids, sizeof(ids))
                || memcmp(labels, state.labels, sizeof(labels))) {
            invalidate();
            state.count = count;
            memcpy(state.ids, ids, sizeof(ids));
            memcpy(state.labels, labels, sizeof(labels));
        }
        report = state.dirty;
        state.dirty = false;
    }
    mg_lock_release(&lock);
    if (report) mg_info("SHORTCUTS received=%d", count);
}

static void native_revision(mg_jcall *call)
{
    mg_lock_acquire(&lock);
    call->ret.j = (i64)state.generation;
    mg_lock_release(&lock);
}

static void native_take(mg_jcall *call)
{
    char id[ID_SIZE], token[32];
    mg_jobj *array;
    call->ret.l = NULL;
    mg_lock_acquire(&lock);
    expire();
    if (!state.running || state.status != MG_SHORTCUT_PENDING || state.taken) {
        mg_lock_release(&lock);
        return;
    }
    state.taken = true;
    memcpy(id, state.request_id, sizeof(id));
    snprintf(token, sizeof(token), "%llu", (unsigned long long)state.request);
    mg_lock_release(&lock);
    array = mg_dvm_new_array("[Ljava/lang/String;", 2);
    if (!array) return;
    mg_dvm_ref_store(&array->u.oarr.v[0], mg_dvm_new_string(token));
    mg_dvm_ref_store(&array->u.oarr.v[1], mg_dvm_new_string(id));
    call->ret.l = array;
}

static void native_valid(mg_jcall *call)
{
    mg_lock_acquire(&lock);
    expire();
    call->ret.z = state.running && state.status == MG_SHORTCUT_PENDING
            && state.request == (uint64_t)call->args[0].j
            && state.request_generation == state.generation;
    mg_lock_release(&lock);
}

static void native_finish(mg_jcall *call)
{
    int result = call->args[1].i;
    mg_lock_acquire(&lock);
    expire();
    if (state.status == MG_SHORTCUT_PENDING && state.request == (uint64_t)call->args[0].j
            && (result == MG_SHORTCUT_DISPATCHED || result == MG_SHORTCUT_REJECTED))
        state.status = result;
    mg_lock_release(&lock);
}

static void native_claim(mg_jcall *call)
{
    mg_lock_acquire(&lock);
    expire();
    call->ret.z = state.running && state.status == MG_SHORTCUT_PENDING && state.taken && !state.claimed
            && state.request == (uint64_t)call->args[0].j
            && state.request_generation == state.generation;
    if (call->ret.z) state.claimed = true;
    mg_lock_release(&lock);
}

const mg_jhle *mg_java_shortcuts_natives(void)
{
    static const mg_jhle methods[] = {
        { "megler/ShortcutsNative", "invalidate", "()V", native_invalidate },
        { "megler/ShortcutsNative", "revision", "()J", native_revision },
        { "megler/ShortcutsNative", "publish", "(J[Ljava/lang/String;)V", native_publish },
        { "megler/ShortcutsNative", "take", "()[Ljava/lang/String;", native_take },
        { "megler/ShortcutsNative", "valid", "(J)Z", native_valid },
        { "megler/ShortcutsNative", "claim", "(J)Z", native_claim },
        { "megler/ShortcutsNative", "finish", "(JI)V", native_finish },
        { NULL, NULL, NULL, NULL }
    };
    return methods;
}
