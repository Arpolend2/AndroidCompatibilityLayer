/*
 * The phone's NFC between the shell and the framework (mg_nfc.h, megler.h's megler_nfc_host; docs/NFC.md).
 *
 * The shell's calls are made outside the lock: a shell may push an event from inside one (the tests' stand-in does). What it
 * pushes is copied whole into one block and queued for the framework's thread for NFC, which reads one at a time
 * (mg_nfc_next) and hands each to Android's objects: a tag to the activity reading tags, a command APDU to the app's
 * HostApduService. A transceive's and a write's answers are not queued: the thread that asked waits for them here, by the
 * request's number, as Android's tag technologies block their caller until the tag answers.
 *
 * Besides the queue the core keeps the controller's state, the tags held to the phone now (a transceive on one that has
 * gone fails at once, as Android's TagLostException), and what each AID group the app registered is.
 */
#include "mg_nfc.h"

#include <stdio.h>
#include <string.h>

#include "../host/mg_host.h"

#define MAX_TAGS 16
#define MAX_PENDING 16
#define MAX_GROUPS 32
/* No more than this many events wait for an app that does not take them: a tag held and taken away again and again. */
#define MAX_WAITING 256

typedef struct queued {
    megler_nfc_event e;   /* first: an event handed out is its block */
    struct queued *next;
} queued;

typedef struct pending {
    int request, tag;
    bool used, done;
    int status;
    u8 *data;
    int size;
} pending;

typedef struct group {
    char name[160];
    int policy;
} group;

static megler_nfc_host g_host, g_next_host;
static bool g_has_next_host;
static bool g_has_host, g_ended = true, g_reading, g_allowed;
static mg_lock g_lock = MG_LOCK_INIT;
static mg_cond g_cond;
static bool g_cond_ready;
static queued *g_head, *g_tail;
static int g_waiting;
static int g_state = -1, g_features;
static int g_tags[MAX_TAGS], g_ntags;
static pending g_pending[MAX_PENDING];
static int g_next_request = 1;
static group g_groups[MAX_GROUPS];
static int g_ngroups;
static u64 g_tags_seen, g_apdus, g_transceives;

static void cond_ready_locked(void)
{
    if (!g_cond_ready) {
        mg_cond_init(&g_cond);
        g_cond_ready = true;
    }
}

static const char *state_name(int s) { return s == MEGLER_NFC_ON ? "on" : s == MEGLER_NFC_OFF ? "off" : "not there"; }

static const char *policy_name(int p)
{
    return p == MEGLER_NFC_GROUP_ENABLED ? "enabled" : p == MEGLER_NFC_GROUP_FOREGROUND ? "enabled while the app is in front"
         : p == MEGLER_NFC_GROUP_DISABLED ? "disabled" : "not registered (the phone refused it)";
}

/* The tag's technologies, as Android names them, for the log. */
static void techs_text(int techs, char *out, size_t size)
{
    static const char *const names[] = { NULL, "NfcA", "NfcB", "IsoDep", "NfcF", "NfcV", "Ndef", "NdefFormatable", "MifareClassic", "MifareUltralight" };
    size_t at = 0;
    int i;
    out[0] = 0;
    for (i = 1; i < (int)MG_COUNT(names); i++)
        if (techs & (1 << i)) at += (size_t)snprintf(out + at, at < size ? size - at : 0, "%s%s", at ? " " : "", names[i]);
    if (!out[0]) snprintf(out, size, "none known");
}

static void hex_text(const u8 *data, int size, char *out, size_t cap)
{
    size_t at = 0;
    int i;
    out[0] = 0;
    for (i = 0; i < size && at + 3 < cap; i++) at += (size_t)snprintf(out + at, cap - at, "%02X", data[i]);
}

static group *group_locked(const char *name, bool make)
{
    int i;
    for (i = 0; i < g_ngroups; i++)
        if (!strcmp(g_groups[i].name, name)) return &g_groups[i];
    if (!make || g_ngroups == MAX_GROUPS) return NULL;
    mg_strlcpy(g_groups[g_ngroups].name, name, sizeof(g_groups[0].name));
    g_groups[g_ngroups].policy = -2;
    return &g_groups[g_ngroups++];
}

static bool tag_present_locked(int tag)
{
    int i;
    for (i = 0; i < g_ntags; i++)
        if (g_tags[i] == tag) return true;
    return false;
}

/* A copy of the event in one block: its UID, its bytes and its group's name after it. */
static queued *copy_of(const megler_nfc_event *in)
{
    size_t id = in->id && in->id_size > 0 ? (size_t)in->id_size : 0, data = in->data && in->size > 0 ? (size_t)in->size : 0;
    size_t name = in->group ? strlen(in->group) + 1 : 0;
    queued *q = (queued *)mg_alloc(sizeof(queued) + id + data + name);
    u8 *at = (u8 *)(q + 1);
    q->e = *in;
    q->e.id = NULL;
    q->e.id_size = 0;
    q->e.data = NULL;
    q->e.size = 0;
    q->e.group = NULL;
    if (id) {
        memcpy(at, in->id, id);
        q->e.id = at;
        q->e.id_size = (int)id;
        at += id;
    }
    if (data) {
        memcpy(at, in->data, data);
        q->e.data = at;
        q->e.size = (int)data;
        at += data;
    }
    if (name) {
        memcpy(at, in->group, name);
        q->e.group = (const char *)at;
    }
    return q;
}

void megler_nfc_push(const megler_nfc_event *in)
{
    char said[400], techs[120];
    bool take = true, reader_available = false;
    int i;
    said[0] = 0;
    if (!in) return;
    mg_lock_acquire(&g_lock);
    cond_ready_locked();
    if (!g_has_host || g_ended) {
        mg_lock_release(&g_lock);
        return;
    }
    switch (in->kind) {
    case MEGLER_NFC_EVENT_STATE:
        reader_available = in->value == MEGLER_NFC_ON && (in->extra & MEGLER_NFC_FEATURE_READER) &&
                           (g_state != in->value || !(g_features & MEGLER_NFC_FEATURE_READER));
        if (in->value != g_state) snprintf(said, sizeof(said), "nfc: the controller is %s now", state_name(in->value));
        g_state = in->value;
        g_features = in->extra;
        break;
    case MEGLER_NFC_EVENT_TAG:
        if (!tag_present_locked(in->tag)) {
            if (g_ntags == MAX_TAGS) memmove(g_tags, g_tags + 1, sizeof(int) * (MAX_TAGS - 1)), g_ntags--;
            g_tags[g_ntags++] = in->tag;
        }
        g_tags_seen++;
        techs_text(in->value, techs, sizeof(techs));
        snprintf(said, sizeof(said), "nfc: a tag held to the phone (%d): %s%s", in->tag, techs,
                 g_reading ? "" : "; no activity reads tags now: dropped");
        take = g_reading;
        break;
    case MEGLER_NFC_EVENT_NDEF:
        take = g_reading && tag_present_locked(in->tag);
        break;
    case MEGLER_NFC_EVENT_TAG_LOST:
        for (i = 0; i < g_ntags; i++)
            if (g_tags[i] == in->tag) {
                memmove(g_tags + i, g_tags + i + 1, sizeof(int) * (size_t)(g_ntags - i - 1));
                g_ntags--;
                break;
            }
        /* (A transceive that waits for this tag fails now, as Android's does when the tag leaves.) */
        for (i = 0; i < MAX_PENDING; i++)
            if (g_pending[i].used && !g_pending[i].done && g_pending[i].tag == in->tag) {
                g_pending[i].done = true;
                g_pending[i].status = MEGLER_NFC_ERROR_LOST;
            }
        break;
    case MEGLER_NFC_EVENT_TRANSCEIVED:
    case MEGLER_NFC_EVENT_WRITTEN:
        take = false;
        for (i = 0; i < MAX_PENDING; i++) {
            pending *p = &g_pending[i];
            if (!p->used || p->done || p->request != in->request) continue;
            p->done = true;
            p->status = in->status;
            if (in->data && in->size > 0) {
                p->data = (u8 *)mg_alloc((size_t)in->size);
                memcpy(p->data, in->data, (size_t)in->size);
                p->size = in->size;
            }
            break;
        }
        break;
    case MEGLER_NFC_EVENT_GROUP:
        if (in->group) {
            group *g = group_locked(in->group, true);
            if (g && g->policy != in->value) snprintf(said, sizeof(said), "nfc: the AID group %s is %s", in->group, policy_name(in->value));
            if (g) g->policy = in->value;
        }
        break;
    case MEGLER_NFC_EVENT_APDU:
        g_apdus++;
        if (g_apdus <= 4) {
            snprintf(said, sizeof(said), "nfc: a reader's command APDU on connection %d (%d bytes)", in->conn, in->size);
        }
        break;
    case MEGLER_NFC_EVENT_DEACTIVATED:
        snprintf(said, sizeof(said), "nfc: the reader's connection %d has ended (%s), %llu APDUs so far", in->conn,
                 in->value ? "another AID selected" : "the link lost", (unsigned long long)g_apdus);
        break;
    default:
        take = false;
        break;
    }
    if (take && g_waiting >= MAX_WAITING && in->kind != MEGLER_NFC_EVENT_APDU && in->kind != MEGLER_NFC_EVENT_DEACTIVATED) take = false;
    if (take) {
        queued *q = copy_of(in);
        q->next = NULL;
        if (g_tail) g_tail->next = q;
        else g_head = q;
        g_tail = q;
        g_waiting++;
    }
    mg_cond_broadcast(&g_cond);
    mg_lock_release(&g_lock);
    if (said[0]) mg_info("%s", said);
    if (reader_available) mg_info("ACL NFC: reader available");
}

megler_nfc_event *mg_nfc_next(int wait_ms)
{
    queued *q = NULL;
    u64 until = wait_ms > 0 ? mg_time_monotonic_ns() + (u64)wait_ms * 1000000ull : 0;
    mg_lock_acquire(&g_lock);
    cond_ready_locked();
    for (;;) {
        if (g_head) {
            q = g_head;
            g_head = q->next;
            if (!g_head) g_tail = NULL;
            g_waiting--;
            break;
        }
        if (wait_ms == 0 || g_ended) break;
        if (wait_ms < 0) {
            mg_cond_wait(&g_cond, &g_lock);
        } else {
            u64 now = mg_time_monotonic_ns();
            if (now >= until) break;
            mg_cond_wait_ns(&g_cond, &g_lock, until - now);
        }
    }
    mg_lock_release(&g_lock);
    return q ? &q->e : NULL;
}

void mg_nfc_free(megler_nfc_event *e) { free(e); }

/* ------------------------------------------------------------- the run */

static void drop_locked(void)
{
    queued *q;
    int i;
    while ((q = g_head) != NULL) {
        g_head = q->next;
        free(q);
    }
    g_tail = NULL;
    g_waiting = 0;
    for (i = 0; i < MAX_PENDING; i++)
        if (g_pending[i].used && !g_pending[i].done) {
            g_pending[i].done = true;
            g_pending[i].status = MEGLER_NFC_ERROR_IO;
        }
}

static void set_host_locked(const megler_nfc_host *host)
{
    cond_ready_locked();
    if (host) g_host = *host;
    else memset(&g_host, 0, sizeof(g_host));
    g_has_host = host && host->state;
    g_ended = false;
    g_allowed = false;
    drop_locked();
    g_state = -1;
    g_features = 0;
    g_reading = false;
    g_ntags = g_ngroups = 0;
    g_tags_seen = g_apdus = g_transceives = 0;
}

void mg_nfc_start(const megler_nfc_host *host, bool allowed)
{
    mg_lock_acquire(&g_lock);
    if ((!host || !host->state) && g_has_next_host) host = &g_next_host;
    set_host_locked(host);
    g_allowed = allowed;
    memset(&g_next_host, 0, sizeof(g_next_host));
    g_has_next_host = false;
    mg_lock_release(&g_lock);
}

void megler_nfc_set_host(const megler_nfc_host *host)
{
    mg_lock_acquire(&g_lock);
    if (host) g_next_host = *host;
    else memset(&g_next_host, 0, sizeof(g_next_host));
    g_has_next_host = host && host->state;
    mg_lock_release(&g_lock);
}

bool mg_nfc_allowed(void)
{
    bool allowed;
    mg_lock_acquire(&g_lock);
    allowed = g_allowed && !g_ended;
    mg_lock_release(&g_lock);
    return allowed;
}

bool mg_nfc_alive(void)
{
    bool alive;
    mg_lock_acquire(&g_lock);
    alive = !g_ended;
    mg_lock_release(&g_lock);
    return alive;
}

void mg_nfc_end(void)
{
    megler_nfc_host host;
    bool had, reading;
    u64 tags, apdus, transceives;
    mg_lock_acquire(&g_lock);
    cond_ready_locked();
    had = g_has_host && !g_ended;
    host = g_host;
    reading = g_reading;
    tags = g_tags_seen;
    apdus = g_apdus;
    transceives = g_transceives;
    g_ended = true;
    g_reading = false;
    drop_locked();
    mg_cond_broadcast(&g_cond);
    mg_lock_release(&g_lock);
    if (!had) return;
    if (reading && host.reader) host.reader(host.user, false);
    if (tags || apdus)
        mg_info("nfc: the app has ended: %llu tags read, %llu transceives, %llu command APDUs answered for its card emulation",
                (unsigned long long)tags, (unsigned long long)transceives, (unsigned long long)apdus);
}

/* ------------------------------------------------------------- the app's asking */

int mg_nfc_state(int *features)
{
    megler_nfc_host host;
    int state, f = 0;
    mg_lock_acquire(&g_lock);
    host = g_host;
    state = g_has_host ? g_state : MEGLER_NFC_NONE;
    f = g_features;
    mg_lock_release(&g_lock);
    if (state < 0) {
        state = host.state ? host.state(host.user, &f) : MEGLER_NFC_NONE;
        if (state < MEGLER_NFC_NONE || state > MEGLER_NFC_ON) state = MEGLER_NFC_NONE;
        if (state == MEGLER_NFC_NONE) f = 0;
        mg_lock_acquire(&g_lock);
        if (g_state < 0) {
            g_state = state;
            g_features = f;
            mg_info("nfc: the controller is %s%s%s", state_name(state), (f & MEGLER_NFC_FEATURE_READER) ? "; it reads tags and cards" : "",
                    (f & MEGLER_NFC_FEATURE_HCE) ? "; it emulates cards for the apps (host card emulation)" : "");
            if (state == MEGLER_NFC_ON && (f & MEGLER_NFC_FEATURE_READER))
                mg_info("ACL NFC: reader available");
        }
        state = g_state;
        f = g_features;
        mg_lock_release(&g_lock);
    }
    if (features) *features = f;
    return state;
}

bool mg_nfc_reader(bool on)
{
    megler_nfc_host host;
    bool change, available;
    mg_lock_acquire(&g_lock);
    host = g_host;
    available = g_has_host && !g_ended;
    change = g_has_host && !g_ended && host.reader && g_reading != on;
    if (change) g_reading = on;
    if (!on) g_ntags = 0;
    mg_lock_release(&g_lock);
    if (!available || !host.reader) return false;
    if (change) {
        host.reader(host.user, on);
        mg_info("nfc: tags %s", on ? "wanted: an activity of the app reads them" : "no longer wanted");
    }
    return true;
}

bool mg_nfc_tag_present(int tag)
{
    bool present;
    mg_lock_acquire(&g_lock);
    present = tag_present_locked(tag);
    mg_lock_release(&g_lock);
    return present;
}

/* A request waited for: the slot's status, its data handed over (the caller frees it). */
static int wait_request(int slot, int timeout_ms, u8 **out, int *out_size)
{
    u64 until = mg_time_monotonic_ns() + (u64)(timeout_ms > 0 ? timeout_ms : 1000) * 1000000ull;
    int status;
    pending *p = &g_pending[slot];
    mg_lock_acquire(&g_lock);
    while (!p->done) {
        u64 now = mg_time_monotonic_ns();
        if (now >= until) {
            p->done = true;
            p->status = MEGLER_NFC_ERROR_IO;
            break;
        }
        mg_cond_wait_ns(&g_cond, &g_lock, until - now);
    }
    status = p->status;
    if (out) {
        *out = p->data;
        *out_size = p->size;
    } else {
        free(p->data);
    }
    p->data = NULL;
    p->size = 0;
    p->used = false;
    mg_lock_release(&g_lock);
    return status;
}

/* A slot for a request to `tag`, its number into *request; -1 for none (the tag has gone, no NFC, too many at once). */
static int take_slot(int tag, int *request, int *why)
{
    int i;
    *why = MEGLER_NFC_ERROR_IO;
    if (!g_has_host || g_ended) return -1;
    if (!tag_present_locked(tag)) {
        *why = MEGLER_NFC_ERROR_LOST;
        return -1;
    }
    for (i = 0; i < MAX_PENDING; i++) {
        if (g_pending[i].used) continue;
        memset(&g_pending[i], 0, sizeof(g_pending[i]));
        g_pending[i].used = true;
        g_pending[i].tag = tag;
        g_pending[i].request = *request = g_next_request++;
        return i;
    }
    return -1;
}

int mg_nfc_transceive(int tag, int kind, const u8 *data, int size, int timeout_ms, u8 **out, int *out_size)
{
    megler_nfc_host host;
    int slot, request = 0, why;
    *out = NULL;
    *out_size = 0;
    mg_lock_acquire(&g_lock);
    cond_ready_locked();
    host = g_host;
    slot = host.transceive ? take_slot(tag, &request, &why) : -1;
    if (!host.transceive) why = MEGLER_NFC_ERROR_UNSUPPORTED;
    if (slot >= 0) g_transceives++;
    mg_lock_release(&g_lock);
    if (slot < 0) return why;
    host.transceive(host.user, tag, request, kind, data, size);
    return wait_request(slot, timeout_ms, out, out_size);
}

int mg_nfc_write_ndef(int tag, const u8 *data, int size, int timeout_ms)
{
    megler_nfc_host host;
    int slot, request = 0, why, status;
    mg_lock_acquire(&g_lock);
    cond_ready_locked();
    host = g_host;
    slot = host.write_ndef ? take_slot(tag, &request, &why) : -1;
    if (!host.write_ndef) why = MEGLER_NFC_ERROR_UNSUPPORTED;
    mg_lock_release(&g_lock);
    if (slot < 0) return why;
    host.write_ndef(host.user, tag, request, data, size);
    status = wait_request(slot, timeout_ms, NULL, NULL);
    mg_info("nfc: an NDEF message of %d bytes written to tag %d: %s", size, tag, status ? "failed" : "done");
    return status;
}

bool mg_nfc_register_group(const char *name, int category, const u8 *aids, const int *sizes, int count, const char *description)
{
    megler_nfc_host host;
    char list[300];
    size_t at = 0;
    int i, off = 0;
    mg_lock_acquire(&g_lock);
    host = g_host;
    if (g_has_host && !g_ended) group_locked(name, true);
    mg_lock_release(&g_lock);
    if (!g_has_host || !host.register_group) return false;
    list[0] = 0;
    for (i = 0; i < count && at + 40 < sizeof(list); i++) {
        char hex[40];
        hex_text(aids + off, sizes[i] < 16 ? sizes[i] : 16, hex, sizeof(hex));
        at += (size_t)snprintf(list + at, sizeof(list) - at, "%s%s", i ? " " : "", sizes[i] ? hex : "(every APDU)");
        off += sizes[i];
    }
    mg_info("nfc: the app's AID group %s (%s) registered: %s", name, category == MEGLER_NFC_CATEGORY_PAYMENT ? "payment" : "other", list);
    host.register_group(host.user, name, category, aids, sizes, count, description);
    return true;
}

bool mg_nfc_activate(const char *name, int policy)
{
    megler_nfc_host host;
    mg_lock_acquire(&g_lock);
    host = g_host;
    mg_lock_release(&g_lock);
    if (!g_has_host || !host.activate) return false;
    mg_info("nfc: the AID group %s asked to be %s", name, policy_name(policy));
    host.activate(host.user, name, policy);
    return true;
}

int mg_nfc_group_policy(const char *name)
{
    group *g;
    int policy;
    mg_lock_acquire(&g_lock);
    g = group_locked(name, false);
    policy = g ? g->policy : -2;
    mg_lock_release(&g_lock);
    return policy;
}

bool mg_nfc_respond(int conn, const u8 *data, int size)
{
    megler_nfc_host host;
    mg_lock_acquire(&g_lock);
    host = g_host;
    mg_lock_release(&g_lock);
    if (!g_has_host || !host.respond) return false;
    host.respond(host.user, conn, data, size);
    return true;
}

bool mg_nfc_settings(int which)
{
    megler_nfc_host host;
    mg_lock_acquire(&g_lock);
    host = g_host;
    mg_lock_release(&g_lock);
    if (!g_has_host || !host.settings) return false;
    host.settings(host.user, which);
    return true;
}
