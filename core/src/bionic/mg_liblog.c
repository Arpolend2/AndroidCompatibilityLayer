/* liblog: Android's log, into ours. */
#include "mg_bionic.h"

#include <stdio.h>

static int level_of(int prio)
{
    /* ANDROID_LOG_VERBOSE 2, DEBUG 3, INFO 4, WARN 5, ERROR 6, FATAL 7 */
    if (prio <= 3) return MG_LOG_DEBUG;
    if (prio == 4) return MG_LOG_INFO;
    if (prio == 5) return MG_LOG_WARN;
    return MG_LOG_ERROR;
}

static char letter_of(int prio)
{
    static const char l[] = "??VDIWEF";
    return prio >= 0 && prio < 8 ? l[prio] : '?';
}

static int g_log_write(int prio, const char *tag, const char *text)
{
    mg_log(level_of(prio), "%c/%s: %s", letter_of(prio), tag ? tag : "", text ? text : "");
    return 1;
}

static int g_log_vprint(int prio, const char *tag, const char *fmt, va_list ap)
{
    char line[1024];
    vsnprintf(line, sizeof(line), fmt, ap);
    return g_log_write(prio, tag, line);
}

static int g_log_print(int prio, const char *tag, const char *fmt, ...)
{
    va_list ap;
    int r;
    va_start(ap, fmt);
    r = g_log_vprint(prio, tag, fmt, ap);
    va_end(ap);
    return r;
}

static int g_log_buf_write(int buf, int prio, const char *tag, const char *text)
{
    (void)buf;
    return g_log_write(prio, tag, text);
}

static int g_log_buf_print(int buf, int prio, const char *tag, const char *fmt, ...)
{
    va_list ap;
    int r;
    (void)buf;
    va_start(ap, fmt);
    r = g_log_vprint(prio, tag, fmt, ap);
    va_end(ap);
    return r;
}

static void g_log_assert(const char *cond, const char *tag, const char *fmt, ...)
{
    char line[1024];
    line[0] = 0;
    if (fmt) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(line, sizeof(line), fmt, ap);
        va_end(ap);
    }
    mg_guest_fatal("F/%s: assertion failed: %s %s", tag ? tag : "", cond ? cond : "", line);
}

/*
 * The event log's binary entries, as Android's liblog writes them to logd's events buffer, which any app may write to
 * (android.util.EventLog's natives write so): __android_log_bwrite (a tag and its payload), __android_log_btwrite (with the
 * payload's type before it), __android_log_bswrite (a string). Each answers the bytes of the entry, as liblog's
 * write_to_log, and the first few are said in the log by tag and size. The code T-Bank's and Mir Pay's protection unpacks
 * finds __android_log_btwrite in liblog.so's symbols through the linker's list and writes an event with it; with none there
 * its JNI_OnLoad took its error path (709).
 */
static int event_said(int tag, size_t bytes)
{
    static volatile i32 said;
    if (mg_atomic_add(&said, 1) <= 8) mg_info("event: tag %d, %u bytes written to the event log", tag, (unsigned)bytes);
    return (int)bytes;
}

static int g_log_bwrite(i32 tag, const void *payload, size_t len)
{
    (void)payload;
    return event_said(tag, sizeof(tag) + len);
}

static int g_log_btwrite(i32 tag, char type, const void *payload, size_t len)
{
    (void)type;
    (void)payload;
    return event_said(tag, sizeof(tag) + 1 + len);
}

static int g_log_bswrite(i32 tag, const char *payload)
{
    /* (A string's entry: its type, its length as a 32-bit number, its bytes.) */
    return event_said(tag, sizeof(tag) + 1 + 4 + (payload ? strlen(payload) : 0));
}

/*
 * android_errorWriteLog's entry (log/log.h): a SafetyNet event, with the tag 0x534e4554 ("SNET") and a bug's number as its
 * subTag. Platform code calls it where it caught bad input: libutils' String16 and Unicode, which ART links in.
 */
static int g_log_error_write(int tag, const char *sub_tag, i32 uid, const char *data, u32 data_len)
{
    (void)data;
    mg_info("event: error entry, tag 0x%x, %s, uid %d, %u bytes", tag, sub_tag ? sub_tag : "", uid, (unsigned)data_len);
    return 0;
}

/*
 * The event list (log/log_event_list.h): an entry of several values, begun with create_android_logger, written with
 * android_log_write_list, ended with android_log_destroy. ART logs lock contention so (monitor_android.cc). The values
 * are counted, not kept; the entry is said as the binary ones above are.
 */
typedef struct event_list {
    u32 tag, values, bytes;
} event_list;

static void *g_create_android_logger(u32 tag)
{
    event_list *l = (event_list *)mg_alloc(sizeof(*l));
    l->tag = tag;
    return l;
}

static int g_log_write_int32(event_list *l, i32 value)
{
    (void)value;
    if (!l) return -9;          /* -EBADF, as liblog answers a list it never made */
    l->values++;
    l->bytes += 1 + 4;
    return 0;
}

static int g_log_write_string8_len(event_list *l, const char *value, size_t maxlen)
{
    size_t n = value ? strlen(value) : 0;
    if (!l) return -9;
    if (n > maxlen) n = maxlen;
    l->values++;
    l->bytes += 1 + 4 + (u32)n;
    return (int)n;
}

static int g_log_write_string8(event_list *l, const char *value) { return g_log_write_string8_len(l, value, (size_t)-1); }

static int g_log_write_list(event_list *l, int log_id)
{
    (void)log_id;
    if (!l) return -9;
    return event_said((int)l->tag, sizeof(l->tag) + 2 + l->bytes);
}

static int g_log_destroy(event_list **l)
{
    if (!l || !*l) return -9;
    free(*l);
    *l = NULL;
    return 0;
}

/* Whether the device is a debuggable build (ro.debuggable): a phone's, never. */
static int g_log_is_debuggable(void) { return 0; }

static int g_log_is_loggable(int prio, const char *tag, int def) { (void)prio; (void)tag; (void)def; return 1; }
static void g_set_abort_message(const char *msg) { mg_err("abort message: %s", msg ? msg : ""); }

const mg_sym mg_tab_log[] = {
    MG_WRAP("__android_log_write", g_log_write),
    MG_WRAP("__android_log_print", g_log_print),
    MG_WRAP("__android_log_vprint", g_log_vprint),
    MG_WRAP("__android_log_buf_write", g_log_buf_write),
    MG_WRAP("__android_log_buf_print", g_log_buf_print),
    MG_WRAP("__android_log_assert", g_log_assert),
    MG_WRAP("__android_log_bwrite", g_log_bwrite),
    MG_WRAP("__android_log_btwrite", g_log_btwrite),
    MG_WRAP("__android_log_bswrite", g_log_bswrite),
    MG_WRAP("__android_log_error_write", g_log_error_write),
    MG_WRAP("create_android_logger", g_create_android_logger),
    MG_WRAP("android_log_write_int32", g_log_write_int32),
    MG_WRAP("android_log_write_string8", g_log_write_string8),
    MG_WRAP("android_log_write_string8_len", g_log_write_string8_len),
    MG_WRAP("android_log_write_list", g_log_write_list),
    MG_WRAP("android_log_destroy", g_log_destroy),
    MG_WRAP("__android_log_is_debuggable", g_log_is_debuggable),
    MG_WRAP("__android_log_is_loggable", g_log_is_loggable),
    MG_WRAP("android_set_abort_message", g_set_abort_message),
    MG_END
};
