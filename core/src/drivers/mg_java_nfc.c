/*
 * megler.Nfc: the phone's NFC behind a Java app's android.nfc (framework-overlay/megler/Nfc.java), over run/mg_nfc.c. The
 * Java side keeps Android's objects -- the adapter, the tags and their technologies, the activity that reads tags, the
 * app's HostApduServices and their AID groups -- and hands each event to them; this asks the controller and hands its events
 * over one at a time. A transceive blocks its caller until the tag answers, as Android's does.
 */
#include "mg_java.h"

#include <string.h>

#include "../dvm/mg_dvm.h"
#include "../host/mg_host.h"
#include "../run/mg_nfc.h"

#define N(name) static void name(mg_jcall *c)

static mg_jobj *bytes_of(const u8 *data, int size)
{
    mg_jobj *a = mg_dvm_new_array("[B", size > 0 ? size : 0);
    if (a && size > 0) memcpy(a->u.arr.data, data, (size_t)size);
    return a;
}

static const u8 *bytes(mg_jobj *a) { return a ? (const u8 *)a->u.arr.data : NULL; }
static int length(mg_jobj *a) { return a ? (int)a->u.arr.len : 0; }

/* state(): MEGLER_NFC_NONE, OFF, ON; features(): MEGLER_NFC_FEATURE_* */
N(Nfc_state) { c->ret.i = mg_nfc_state(NULL); }
N(Nfc_features)
{
    int f = 0;
    mg_nfc_state(&f);
    c->ret.i = f;
}
N(Nfc_alive) { c->ret.z = mg_nfc_alive(); }
/* reader(boolean on) */
N(Nfc_reader) { c->ret.z = mg_nfc_allowed() && mg_nfc_reader(c->args[0].z != 0); }
N(Nfc_present) { c->ret.z = mg_nfc_allowed() && mg_nfc_tag_present(c->args[0].i); }

/*
 * transceive(int tag, int kind, byte[] data, int timeoutMs, int[] status): the response's bytes, or null with megler.h's
 * MEGLER_NFC_ERROR_* in status[0].
 */
N(Nfc_transceive)
{
    u8 *out = NULL;
    int size = 0, st;
    mg_jobj *d = c->args[2].l, *status = c->args[4].l;
    st = mg_nfc_allowed() ? mg_nfc_transceive(c->args[0].i, c->args[1].i, bytes(d), length(d), c->args[3].i, &out, &size) : MEGLER_NFC_ERROR_IO;
    c->ret.l = st ? NULL : bytes_of(out, size);
    if (status && status->u.arr.len > 0) ((i32 *)status->u.arr.data)[0] = st;
    free(out);
}
/* writeNdef(int tag, byte[] message, int timeoutMs): 0 or MEGLER_NFC_ERROR_* */
N(Nfc_writeNdef)
{
    mg_jobj *d = c->args[1].l;
    c->ret.i = mg_nfc_allowed() ? mg_nfc_write_ndef(c->args[0].i, bytes(d), length(d), c->args[2].i) : MEGLER_NFC_ERROR_IO;
}

/* registerGroup(String group, int category, byte[][] aids, String description) */
N(Nfc_registerGroup)
{
    mg_jobj *list = c->args[2].l;
    int count = list ? (int)list->u.oarr.len : 0, total = 0, i, *sizes;
    u8 *aids;
    const char *group = c->args[0].l ? mg_dvm_string_utf8(c->args[0].l) : NULL;
    const char *description = c->args[3].l ? mg_dvm_string_utf8(c->args[3].l) : NULL;
    c->ret.z = false;
    if (!group || !mg_nfc_allowed()) return;
    for (i = 0; i < count; i++) total += length(list->u.oarr.v[i]);
    aids = (u8 *)mg_alloc((size_t)total + 1);
    sizes = (int *)mg_alloc(sizeof(int) * (size_t)(count + 1));
    total = 0;
    for (i = 0; i < count; i++) {
        mg_jobj *a = list->u.oarr.v[i];
        sizes[i] = length(a);
        if (sizes[i]) memcpy(aids + total, bytes(a), (size_t)sizes[i]);
        total += sizes[i];
    }
    c->ret.z = mg_nfc_register_group(group, c->args[1].i, aids, sizes, count, description);
    free(aids);
    free(sizes);
}
/* activate(String group, int policy) */
N(Nfc_activate) { c->ret.z = mg_nfc_allowed() && c->args[0].l && mg_nfc_activate(mg_dvm_string_utf8(c->args[0].l), c->args[1].i); }
/* groupPolicy(String group): MEGLER_NFC_GROUP_*, -2 when the shell has said nothing of it */
N(Nfc_groupPolicy) { c->ret.i = mg_nfc_allowed() && c->args[0].l ? mg_nfc_group_policy(mg_dvm_string_utf8(c->args[0].l)) : -2; }
/* respond(int conn, byte[] apdu) */
N(Nfc_respond)
{
    mg_jobj *d = c->args[1].l;
    c->ret.z = mg_nfc_allowed() && mg_nfc_respond(c->args[0].i, bytes(d), length(d));
}
N(Nfc_settings) { c->ret.z = mg_nfc_settings(c->args[0].i); }

/* What next() fills in of its meta, by index (megler.Nfc's constants). */
enum { M_KIND, M_TAG, M_CONN, M_STATUS, M_VALUE, M_EXTRA, M_FLAGS, M_ATQA, M_SAK, M_COUNT };

/* next(long[] meta, int timeoutMs): the next event, its numbers into meta and as {byte[] id, byte[] data, String group}; null when none came. */
N(Nfc_next)
{
    mg_jobj *meta = c->args[0].l, *out;
    megler_nfc_event *e;
    i64 *m;
    c->ret.l = NULL;
    if (!meta || meta->u.arr.len < M_COUNT) return;
    e = mg_nfc_next(c->args[1].i);
    if (!e) return;
    m = (i64 *)meta->u.arr.data;
    m[M_KIND] = e->kind;
    m[M_TAG] = e->tag;
    m[M_CONN] = e->conn;
    m[M_STATUS] = e->status;
    m[M_VALUE] = e->value;
    m[M_EXTRA] = e->extra;
    m[M_FLAGS] = e->flags;
    m[M_ATQA] = (i64)e->atqa[0] | (i64)e->atqa[1] << 8;
    m[M_SAK] = e->sak;
    out = mg_dvm_new_array("[Ljava/lang/Object;", 3);
    if (out) {
        if (e->id) out->u.oarr.v[0] = bytes_of(e->id, e->id_size);
        if (e->data) out->u.oarr.v[1] = bytes_of(e->data, e->size);
        if (e->group) out->u.oarr.v[2] = mg_dvm_new_string(e->group);
    }
    mg_nfc_free(e);
    c->ret.l = out;
}

static const mg_jhle k_nfc[] = {
    { "megler/Nfc", "state", NULL, Nfc_state },
    { "megler/Nfc", "features", NULL, Nfc_features },
    { "megler/Nfc", "alive", NULL, Nfc_alive },
    { "megler/Nfc", "reader", NULL, Nfc_reader },
    { "megler/Nfc", "present", NULL, Nfc_present },
    { "megler/Nfc", "transceive", NULL, Nfc_transceive },
    { "megler/Nfc", "writeNdef", NULL, Nfc_writeNdef },
    { "megler/Nfc", "registerGroup", NULL, Nfc_registerGroup },
    { "megler/Nfc", "activate", NULL, Nfc_activate },
    { "megler/Nfc", "groupPolicy", NULL, Nfc_groupPolicy },
    { "megler/Nfc", "respond", NULL, Nfc_respond },
    { "megler/Nfc", "settings", NULL, Nfc_settings },
    { "megler/Nfc", "next", NULL, Nfc_next },
    { NULL, NULL, NULL, NULL },
};

const mg_jhle *mg_java_nfc_natives(void) { return k_nfc; }
