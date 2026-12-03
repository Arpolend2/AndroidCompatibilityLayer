#include "../../src/drivers/mg_java.c"
#include <assert.h>

static mg_jobj string_result;
static char delivered[128];

void mg_lock_init(mg_lock *lock) { pthread_mutex_init(&lock->m, NULL); }
void mg_lock_acquire(mg_lock *lock) { pthread_mutex_lock(&lock->m); }
void mg_lock_release(mg_lock *lock) { pthread_mutex_unlock(&lock->m); }
u64 mg_time_monotonic_ns(void) { return 1000000; }
void mg_log(int level, const char *format, ...) { (void)level; (void)format; }
char *mg_strdup(const char *text) { return strdup(text); }
mg_jobj *mg_dvm_new_string(const char *text)
{
    assert(strlen(text) < sizeof(delivered));
    strcpy(delivered, text);
    return &string_result;
}

int main(void)
{
    megler_run_config config = {0};
    J.config = &config;
    J.main = (void *)1;
    mg_lock_init(&J.lock);
    for (int i = 0; i < 64; ++i) {
        char payload[64];
        snprintf(payload, sizeof(payload), "{\"seq\":%d,\"text\":\"a\\n\\ud83d\\ude00\"}", i + 1);
        assert(mg_java_ui_text_action(100 + i, payload));
        assert(J.events[4 * i] == EV_UI_TEXT && J.events[4 * i + 1] == 100 + i);
    }
    assert(!mg_java_ui_text_action(999, "busy") && J.nevents == 64);
    for (int i = 64; i < MAX_EVENTS; ++i) {
        J.events[4 * i] = EV_UI;
        J.event_ms[i] = i;
    }
    J.nevents = MAX_EVENTS;
    push_event(EV_DOWN, 1, 0, 0);
    assert(J.nevents == MAX_EVENTS && J.events[0] == EV_UI_TEXT);
    J.events[4 * 100] = EV_MOVE;
    push_event(EV_UP, 1, 0, 0);
    assert(J.nevents == MAX_EVENTS && J.events[4 * (MAX_EVENTS - 1)] == EV_UP);
    for (int i = 0; i < 64; ++i) {
        mg_jvalue args[1] = {{0}};
        mg_jcall call = {0};
        call.args = args;
        args[0].i = J.events[4 * i + 2];
        Native_pollUiText(&call);
        char expected[64];
        snprintf(expected, sizeof(expected), "{\"seq\":%d,\"text\":\"a\\n\\ud83d\\ude00\"}", i + 1);
        assert(call.ret.l == &string_result && !strcmp(delivered, expected));
        Native_pollUiText(&call);
        assert(call.ret.l == NULL);
    }
    J.nevents = 0;
    assert(mg_java_ui_text_action(999, "retry") && J.events[2] == 0);
    assert(!mg_java_ui_text_action(0, "invalid") && !mg_java_ui_text_action(1, NULL));
    J.ended = 1;
    assert(!mg_java_ui_text_action(999, "stopped") && J.nevents == 1);
    free(J.ui_text[0]);
    pthread_mutex_destroy(&J.lock.m);
    puts("Native text queue tests passed");
    return 0;
}
