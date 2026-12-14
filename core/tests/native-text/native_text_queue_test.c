#include "../../src/drivers/mg_java.c"
#include <assert.h>

static mg_jobj string_result;
static char delivered[128];
static mg_jobj array_result;
static i32 words[1 + 8 * MAX_EVENTS];
static i32 array_size;
static bool push_during_alloc, fail_alloc;
static u64 millis = 1;

void mg_lock_init(mg_lock *lock) { pthread_mutex_init(&lock->m, NULL); }
void mg_lock_acquire(mg_lock *lock) { pthread_mutex_lock(&lock->m); }
void mg_lock_release(mg_lock *lock) { pthread_mutex_unlock(&lock->m); }
u64 mg_time_monotonic_ns(void) { return millis * 1000000; }
void mg_log(int level, const char *format, ...) { (void)level; (void)format; }
void mg_note_once(const char *format, ...) { (void)format; }
char *mg_strdup(const char *text) { return strdup(text); }
mg_jobj *mg_dvm_new_string(const char *text)
{
    assert(strlen(text) < sizeof(delivered));
    strcpy(delivered, text);
    return &string_result;
}

mg_jobj *mg_dvm_new_array(const char *type, i32 size)
{
    assert(!strcmp(type, "[I") && size <= (i32)(sizeof(words) / sizeof(words[0])));
    assert(pthread_mutex_trylock(&J.lock.m) == 0);
    pthread_mutex_unlock(&J.lock.m);
    if (push_during_alloc) push_event(EV_UP, 8, 102, 202);
    if (fail_alloc) return NULL;
    array_size = size;
    array_result.u.arr.data = words;
    return &array_result;
}

static void test_poll_events(void)
{
    assert(take_input_events() == NULL);
    push_event(EV_DOWN, 8, 100, 200);
    J.event_ms[0] = ((u64)3 << 32) + 71;
    millis = ((u64)4 << 32) + 72;
    push_during_alloc = true;
    assert(take_input_events() == &array_result);
    assert(array_size == 9 && words[0] == 1 && words[1] == EV_DOWN && words[2] == 8);
    assert(words[3] == 100 && words[4] == 200 && words[5] == 71 && words[6] == 3);
    assert(J.nevents == 1);

    push_during_alloc = false;
    fail_alloc = true;
    assert(take_input_events() == NULL && J.nevents == 1);
    fail_alloc = false;
    assert(take_input_events() == &array_result);
    assert(array_size == 9 && words[0] == 1 && words[1] == EV_UP && words[2] == 8);
    assert(words[3] == 102 && words[4] == 202 && words[5] == 72 && words[6] == 4);
    assert(take_input_events() == NULL);

    java_scroll(100.5f, 200.25f, 0, 0, 0);
    assert(take_input_events() == NULL);
    push_event(EV_MOVE, 8, 102, 202);
    java_scroll(100.5f, 200.25f, -0.5f, 0.125f, MEGLER_META_SHIFT | MEGLER_META_CTRL);
    push_during_alloc = true;
    assert(take_input_events() == &array_result && array_size == 17 && words[0] == 2 && J.nevents == 1);
    assert(words[1] == EV_MOVE && words[5] == EV_WHEEL && words[6] == (MEGLER_META_SHIFT | MEGLER_META_CTRL));
    assert(words[7] == bits_of(100.5f) && words[8] == bits_of(200.25f) && words[11] == 72 && words[12] == 4);
    assert(words[15] == bits_of(-0.5f) && words[16] == bits_of(0.125f));
    push_during_alloc = false;
    assert(take_input_events() == &array_result && words[1] == EV_UP && words[7] == 0 && words[8] == 0);

    java_hover(false, 40.25f, 50.5f, MEGLER_META_ALT);
    java_hover(true, 40.25f, 50.5f, 0);
    assert(take_input_events() == &array_result && array_size == 17 && words[0] == 2);
    assert(words[1] == EV_HOVER_MOVE && words[2] == MEGLER_META_ALT && words[3] == bits_of(40.25f));
    assert(words[5] == EV_HOVER_EXIT && words[8] == bits_of(50.5f));
}

int main(void)
{
    megler_run_config config = {0};
    J.config = &config;
    J.main = (void *)1;
    mg_lock_init(&J.lock);
    test_poll_events();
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
    java_hover(false, 15, 25, 0);
    assert(J.nevents == MAX_EVENTS && J.events[4 * 100] == EV_MOVE);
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
