/* The tests' stand-in for the shell's NFC controller: mg_nfc_standin.h. */
#include "mg_nfc_standin.h"

#include <stdio.h>
#include <string.h>

#include "../src/mg_core.h"
#include "../src/host/mg_host.h"

#define MAX_JOBS 64
#define DATA_MAX 64

/* What the worker does next, in order. */
enum { JOB_TAG = 1, JOB_LOST, JOB_ANSWER, JOB_WRITTEN, JOB_GROUP, JOB_VISIT_OTHER, JOB_VISIT_PAYMENT };

typedef struct job {
    int kind, tag, request, status, value;
    u8 data[DATA_MAX];
    int size;
    char group[160];
} job;

static mg_lock g_lock = MG_LOCK_INIT;
static job g_jobs[MAX_JOBS];
static int g_njobs;
static bool g_thread;
static int g_next_tag = 7, g_tag;
static bool g_visited[2];
static mg_nfc_standin_counts g_n;
/* The response the app's card gave the reader's last command, waited for by the visit (respond_fn). */
static volatile i32 g_responded;
static u8 g_response[DATA_MAX];
static int g_response_size;

static const u8 k_uid[] = { 0x04, 0xA1, 0xB2, 0xC3, 0xD4, 0xE5, 0xF6 };
static const u8 k_hist[] = { 0x80 };
/* One URI record, https://megler.example/nfc: MB ME SR, well known, "U", the prefix 04 (https://). */
static const u8 k_ndef[] = { 0xD1, 0x01, 0x13, 0x55, 0x04, 'm', 'e', 'g', 'l', 'e', 'r', '.', 'e', 'x', 'a', 'm', 'p', 'l', 'e', '/', 'n', 'f', 'c' };

static void queue_locked(const job *j)
{
    if (g_njobs < MAX_JOBS) g_jobs[g_njobs++] = *j;
}

static void hex_append(char *out, size_t cap, int conn, const u8 *data, int size)
{
    size_t at = strlen(out);
    int i;
    at += (size_t)snprintf(out + at, at < cap ? cap - at : 0, "%s%d:", at ? " " : "", conn);
    for (i = 0; i < size && at + 3 < cap; i++) at += (size_t)snprintf(out + at, cap - at, "%02X", data[i]);
}

/* A reader's command to the app's card on `conn`, its response waited for (up to 20 s: qemu is slow) and kept. */
static void command(int conn, const u8 *apdu, int size)
{
    megler_nfc_event e;
    int i;
    mg_atomic_xchg(&g_responded, 0);
    memset(&e, 0, sizeof(e));
    e.kind = MEGLER_NFC_EVENT_APDU;
    e.conn = conn;
    e.data = apdu;
    e.size = size;
    megler_nfc_push(&e);
    for (i = 0; i < 2000 && !g_responded; i++) mg_sleep_ns(10000000ull);
    mg_lock_acquire(&g_lock);
    if (g_responded) hex_append(g_n.responses, sizeof(g_n.responses), conn, g_response, g_response_size);
    else hex_append(g_n.responses, sizeof(g_n.responses), conn, NULL, 0);
    mg_lock_release(&g_lock);
}

static void field_lost(int conn)
{
    megler_nfc_event e;
    memset(&e, 0, sizeof(e));
    e.kind = MEGLER_NFC_EVENT_DEACTIVATED;
    e.conn = conn;
    e.value = 0;
    megler_nfc_push(&e);
}

static void run(const job *j)
{
    megler_nfc_event e;
    memset(&e, 0, sizeof(e));
    switch (j->kind) {
    case JOB_TAG:
        e.kind = MEGLER_NFC_EVENT_TAG;
        e.tag = j->tag;
        e.value = MEGLER_NFC_TECH_NFCA | MEGLER_NFC_TECH_ISODEP;
        e.id = k_uid;
        e.id_size = (int)sizeof(k_uid);
        e.atqa[0] = 0x44;
        e.sak = 0x20;
        e.data = k_hist;
        e.size = (int)sizeof(k_hist);
        megler_nfc_push(&e);
        memset(&e, 0, sizeof(e));
        e.kind = MEGLER_NFC_EVENT_NDEF;
        e.tag = j->tag;
        e.data = k_ndef;
        e.size = (int)sizeof(k_ndef);
        e.value = 4;                   /* Ndef.TYPE_4 */
        e.extra = 2048;
        e.flags = 1;                   /* writable */
        megler_nfc_push(&e);
        break;
    case JOB_LOST:
        e.kind = MEGLER_NFC_EVENT_TAG_LOST;
        e.tag = j->tag;
        megler_nfc_push(&e);
        break;
    case JOB_ANSWER:
    case JOB_WRITTEN:
        e.kind = j->kind == JOB_ANSWER ? MEGLER_NFC_EVENT_TRANSCEIVED : MEGLER_NFC_EVENT_WRITTEN;
        e.tag = j->tag;
        e.request = j->request;
        e.status = j->status;
        e.data = j->size ? j->data : NULL;
        e.size = j->size;
        megler_nfc_push(&e);
        break;
    case JOB_GROUP:
        e.kind = MEGLER_NFC_EVENT_GROUP;
        e.group = j->group;
        e.value = j->value;
        megler_nfc_push(&e);
        break;
    case JOB_VISIT_OTHER: {
        static const u8 select[] = { 0x00, 0xA4, 0x04, 0x00, 0x07, 0xF0, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06 };
        static const u8 get_data[] = { 0x80, 0xCA, 0x9F, 0x7F, 0x00 };
        static const u8 nobody[] = { 0x00, 0xA4, 0x04, 0x00, 0x07, 0xA0, 0x00, 0x00, 0x00, 0x99, 0x99, 0x99 };
        command(1, select, (int)sizeof(select));
        command(1, get_data, (int)sizeof(get_data));
        command(1, nobody, (int)sizeof(nobody));
        field_lost(1);
        break;
    }
    case JOB_VISIT_PAYMENT: {
        static const u8 ppse[] = { 0x00, 0xA4, 0x04, 0x00, 0x0E, '2', 'P', 'A', 'Y', '.', 'S', 'Y', 'S', '.', 'D', 'D', 'F', '0', '1', 0x00 };
        command(2, ppse, (int)sizeof(ppse));
        field_lost(2);
        break;
    }
    default:
        break;
    }
}

static MG_HOSTCB void worker(void *arg)
{
    (void)arg;
    for (;;) {
        job j;
        bool have = false;
        mg_sleep_ns(5000000ull);
        mg_lock_acquire(&g_lock);
        if (g_njobs) {
            j = g_jobs[0];
            memmove(g_jobs, g_jobs + 1, sizeof(job) * (size_t)(g_njobs - 1));
            g_njobs--;
            have = true;
        }
        mg_lock_release(&g_lock);
        if (have) run(&j);
    }
}

static void queue(const job *j)
{
    mg_lock_acquire(&g_lock);
    queue_locked(j);
    if (!g_thread) {
        g_thread = true;
        mg_thread_start(worker, NULL, 128 * 1024, "nfc stand-in");
    }
    mg_lock_release(&g_lock);
}

static MEGLER_CB int state_fn(void *user, int *features)
{
    (void)user;
    if (features) *features = MEGLER_NFC_FEATURE_READER | MEGLER_NFC_FEATURE_HCE;
    return MEGLER_NFC_ON;
}

static MEGLER_CB void reader_fn(void *user, bool on)
{
    job j;
    (void)user;
    memset(&j, 0, sizeof(j));
    mg_lock_acquire(&g_lock);
    if (on) {
        g_n.readers_on++;
        g_tag = g_next_tag++;
        j.kind = JOB_TAG;
    } else {
        g_n.readers_off++;
        j.kind = g_tag ? JOB_LOST : 0;
    }
    j.tag = g_tag;
    if (!on) g_tag = 0;
    mg_lock_release(&g_lock);
    if (j.kind) queue(&j);
}

static MEGLER_CB void transceive_fn(void *user, int tag, int request, int kind, const unsigned char *data, int size)
{
    job j;
    (void)user;
    memset(&j, 0, sizeof(j));
    j.kind = JOB_ANSWER;
    j.tag = tag;
    j.request = request;
    mg_lock_acquire(&g_lock);
    g_n.transceives++;
    mg_lock_release(&g_lock);
    if (kind == MEGLER_NFC_TX_APDU && size >= 2 && data[0] == 0x00 && data[1] == 0xA4) {
        j.data[0] = 0x90;
        j.size = 2;
    } else if (kind == MEGLER_NFC_TX_APDU && size >= 2 && data[0] == 0x00 && data[1] == 0xB0) {
        static const u8 r[] = { 0xCA, 0xFE, 0x90, 0x00 };
        memcpy(j.data, r, sizeof(r));
        j.size = 4;
    } else if (kind == MEGLER_NFC_TX_APDU) {
        j.data[0] = 0x6D;
        j.size = 2;
    } else if (kind == MEGLER_NFC_TX_NFCA && size == 2 && data[0] == 0x30) {
        int i;
        for (i = 0; i < 16; i++) j.data[i] = i < 7 ? k_uid[i] : (u8)i;
        j.size = 16;
    } else {
        j.status = MEGLER_NFC_ERROR_UNSUPPORTED;
    }
    queue(&j);
}

static MEGLER_CB void write_ndef_fn(void *user, int tag, int request, const unsigned char *data, int size)
{
    job j;
    (void)user, (void)data, (void)size;
    memset(&j, 0, sizeof(j));
    j.kind = JOB_WRITTEN;
    j.tag = tag;
    j.request = request;
    mg_lock_acquire(&g_lock);
    g_n.written++;
    mg_lock_release(&g_lock);
    queue(&j);
}

/* Registered off, as Windows registers a group. */
static MEGLER_CB void register_group_fn(void *user, const char *group, int category, const unsigned char *aids, const int *sizes, int count, const char *description)
{
    job j;
    (void)user, (void)category, (void)aids, (void)sizes, (void)count, (void)description;
    memset(&j, 0, sizeof(j));
    j.kind = JOB_GROUP;
    j.value = MEGLER_NFC_GROUP_DISABLED;
    mg_strlcpy(j.group, group, sizeof(j.group));
    mg_lock_acquire(&g_lock);
    g_n.groups++;
    mg_lock_release(&g_lock);
    queue(&j);
}

/* Whatever is asked is so -- the user, asked, says yes -- and a group turned on has the reader visit it. */
static MEGLER_CB void activate_fn(void *user, const char *group, int policy)
{
    job j;
    (void)user;
    memset(&j, 0, sizeof(j));
    j.kind = JOB_GROUP;
    j.value = policy;
    mg_strlcpy(j.group, group, sizeof(j.group));
    mg_lock_acquire(&g_lock);
    if (policy == MEGLER_NFC_GROUP_ENABLED) g_n.enabled++;
    else if (policy == MEGLER_NFC_GROUP_FOREGROUND) g_n.foreground++;
    else g_n.disabled++;
    mg_lock_release(&g_lock);
    queue(&j);
    if (policy == MEGLER_NFC_GROUP_ENABLED) {
        /* (The app's groups are "<service>#0", its loyalty card, and "<service>#1", its payment card: each visited once.) */
        size_t n = strlen(group);
        int which = n && group[n - 1] == '0' ? 0 : 1;
        bool visit;
        mg_lock_acquire(&g_lock);
        visit = !g_visited[which];
        g_visited[which] = true;
        mg_lock_release(&g_lock);
        memset(&j, 0, sizeof(j));
        j.kind = which == 0 ? JOB_VISIT_OTHER : JOB_VISIT_PAYMENT;
        if (visit) queue(&j);
    }
}

static MEGLER_CB void respond_fn(void *user, int conn, const unsigned char *data, int size)
{
    (void)user, (void)conn;
    mg_lock_acquire(&g_lock);
    g_response_size = size < DATA_MAX ? size : DATA_MAX;
    if (g_response_size > 0) memcpy(g_response, data, (size_t)g_response_size);
    mg_lock_release(&g_lock);
    mg_atomic_xchg(&g_responded, 1);
}

static MEGLER_CB void settings_fn(void *user, int which)
{
    (void)user, (void)which;
    mg_lock_acquire(&g_lock);
    g_n.settings++;
    mg_lock_release(&g_lock);
}

static const megler_nfc_host k_host = { NULL, state_fn, reader_fn, transceive_fn, write_ndef_fn, register_group_fn, activate_fn, respond_fn, settings_fn };

const megler_nfc_host *mg_nfc_standin(void) { return &k_host; }

void mg_nfc_standin_reset(void)
{
    mg_lock_acquire(&g_lock);
    memset(&g_n, 0, sizeof(g_n));
    g_njobs = 0;
    g_next_tag = 7;
    g_tag = 0;
    g_visited[0] = g_visited[1] = false;
    mg_lock_release(&g_lock);
}

void mg_nfc_standin_get(mg_nfc_standin_counts *out)
{
    mg_lock_acquire(&g_lock);
    *out = g_n;
    mg_lock_release(&g_lock);
}
