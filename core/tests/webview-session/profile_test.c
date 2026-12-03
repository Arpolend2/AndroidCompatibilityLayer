#include "../../src/drivers/mg_java.c"
#include <assert.h>

static mg_lock requests_lock = MG_LOCK_INIT;
static mg_cond requests_changed = MG_COND_INIT;
static int requests;
static int profile_count, profile_ids[8];

void mg_log(int level, const char *format, ...) { (void)level; (void)format; }
char *mg_strdup(const char *text) { return strdup(text); }

static bool MEGLER_CB request(void *user, int operation, int id, const char *payload)
{
    (void)user;
    if (operation == MEGLER_UI_WEBVIEW_PROFILE_REQUEST) {
        mg_lock_acquire(&requests_lock);
        assert(profile_count < 8);
        profile_ids[profile_count++] = id;
        mg_cond_broadcast(&requests_changed);
        mg_lock_release(&requests_lock);
        return strcmp(payload, "reject") != 0;
    }
    assert(operation == MEGLER_UI_WEBVIEW_UPDATE && !strcmp(payload, "{\"action\":\"readProfile\"}"));
    mg_lock_acquire(&requests_lock);
    ++requests;
    mg_cond_broadcast(&requests_changed);
    mg_lock_release(&requests_lock);
    return id != 4;
}

typedef struct { int id, result; } reader;
static void *read_profile(void *data)
{
    reader *r = data;
    mg_jvalue arg = {0};
    mg_jcall call = {0};
    arg.i = r->id;
    call.args = &arg;
    Native_webViewProfile(&call);
    r->result = call.ret.i;
    return NULL;
}

typedef struct { const char *request; char *reply; } cookie_reader;
static void *read_cookies(void *data)
{
    cookie_reader *r = data;
    r->reply = webview_profile_request_sync(r->request, 2000);
    return NULL;
}
static void await_profiles(int count)
{
    mg_lock_acquire(&requests_lock);
    while (profile_count < count)
        assert(mg_cond_wait_ns(&requests_changed, &requests_lock, 2000000000ull));
    mg_lock_release(&requests_lock);
}

int main(void)
{
    megler_run_config config = {0};
    J.config = &config;
    J.main = (void *)1;
    mg_lock_init(&J.lock);
    J.nevents = MAX_EVENTS;
    g_webview_available = 1;
    assert(megler_set_ui_host(NULL, request));
    reader a = {1, -2}, b = {2, -2}, lost = {3, -2}, rejected = {4, -2}, timed_out = {5, -2};
    pthread_t ta, tb, tc;
    assert(!pthread_create(&ta, NULL, read_profile, &a));
    assert(!pthread_create(&tb, NULL, read_profile, &b));
    assert(!pthread_create(&tc, NULL, read_profile, &lost));
    mg_lock_acquire(&requests_lock);
    while (requests < 3) assert(mg_cond_wait_ns(&requests_changed, &requests_lock, 2000000000ull));
    mg_lock_release(&requests_lock);
    assert(!mg_java_ui_action(2, MEGLER_UI_WEBVIEW_PROFILE, 8));
    assert(mg_java_ui_action(2, MEGLER_UI_WEBVIEW_PROFILE, 0));
    assert(mg_java_ui_action(1, MEGLER_UI_WEBVIEW_PROFILE, 5));
    assert(!mg_java_ui_action(3, MEGLER_UI_FAILED, 0)); /* Full event queue; getter must still wake. */
    pthread_join(ta, NULL); pthread_join(tb, NULL); pthread_join(tc, NULL);
    assert(a.result == 5 && b.result == 0 && lost.result == -1 && J.nevents == MAX_EVENTS);
    read_profile(&rejected);
    read_profile(&timed_out);
    assert(rejected.result == -1 && timed_out.result == -1);
    assert(mg_java_ui_action(5, MEGLER_UI_WEBVIEW_PROFILE, 7) && !g_profile_reads);
    cookie_reader first = {"first", NULL}, second = {"second", NULL}, canceled = {"canceled", NULL};
    assert(!pthread_create(&ta, NULL, read_cookies, &first));
    await_profiles(1);
    assert(!pthread_create(&tb, NULL, read_cookies, &second));
    await_profiles(2);
    assert(profile_ids[0] != profile_ids[1]);
    assert(megler_webview_profile_result(profile_ids[1], "{\"ok\":true,\"value\":\"second\"}"));
    assert(megler_webview_profile_result(profile_ids[0], "{\"ok\":true,\"value\":\"first\"}"));
    pthread_join(ta, NULL); pthread_join(tb, NULL);
    assert(first.reply && strstr(first.reply, "\"first\"") && second.reply && strstr(second.reply, "\"second\""));
    free(first.reply); free(second.reply);
    assert(!megler_webview_profile_result(profile_ids[0], "{}") && J.nevents == MAX_EVENTS);
    assert(!webview_profile_request_sync("reject", 10));
    assert(!webview_profile_request_sync("timeout", 10));
    assert(!megler_webview_profile_result(profile_ids[3], "{}"));
    assert(!pthread_create(&tc, NULL, read_cookies, &canceled));
    await_profiles(5);
    assert(megler_set_ui_host(NULL, NULL));
    pthread_join(tc, NULL);
    assert(!canceled.reply && !g_webview_requests && !g_profile_reads && J.nevents == MAX_EVENTS);
    pthread_mutex_destroy(&J.lock.m);
    puts("WebView profile: browser-independent cookies, full UI queue, timeout, late replies and host loss OK");
    return 0;
}
