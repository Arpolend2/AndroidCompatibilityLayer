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
    mg_fatal("F/%s: assertion failed: %s %s", tag ? tag : "", cond ? cond : "", line);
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
    MG_WRAP("__android_log_is_loggable", g_log_is_loggable),
    MG_WRAP("android_set_abort_message", g_set_abort_message),
    MG_END
};
