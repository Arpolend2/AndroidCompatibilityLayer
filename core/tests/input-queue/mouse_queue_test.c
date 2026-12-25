#include "../../src/drivers/mg_java.c"
#include <assert.h>

void mg_log(int level, const char *format, ...) { (void)level; (void)format; }
void mg_lock_init(mg_lock *lock) { pthread_mutex_init(&lock->m, NULL); }
void mg_lock_acquire(mg_lock *lock) { pthread_mutex_lock(&lock->m); }
void mg_lock_release(mg_lock *lock) { pthread_mutex_unlock(&lock->m); }
char *mg_strdup(const char *text)
{
    const size_t size = strlen(text) + 1;
    char *copy = malloc(size);
    if (copy) memcpy(copy, text, size);
    return copy;
}

u64 mg_time_monotonic_ns(void)
{
    static u64 now = 1000000;
    return now += 1000000;
}

static void fill_ui_queue(void)
{
    J.nevents = MAX_EVENTS;
    for (int i = 0; i < MAX_EVENTS; ++i) {
        J.events[4 * i] = EV_UI;
        J.events[4 * i + 1] = i + 1;
        J.events[4 * i + 2] = 0;
        J.events[4 * i + 3] = 0;
        J.event_ms[i] = (u64)i + 1;
        J.event_axes[i][0] = J.event_axes[i][1] = 0;
    }
}

static void consume_all_events(void)
{
    mg_lock_acquire(&J.lock);
    assert(consume_input_events_locked(MAX_EVENTS) == 0);
    mg_lock_release(&J.lock);
}

int main(void)
{
    memset(&J, 0, sizeof(J));
    mg_lock_init(&J.lock);

    fill_ui_queue();
    java_mouse(MEGLER_MOUSE_BUTTONS, 10.5f, 20.5f, MEGLER_BUTTON_PRIMARY);
    java_mouse(MEGLER_MOUSE_BUTTONS, 11.5f, 21.5f, 0);
    assert(J.nevents == MAX_EVENTS && J.mouse_buttons_event_pending);
    assert(J.pending_mouse_buttons_event[1] == 0);
    assert(J.pending_mouse_buttons_event[2] == bits_of(11.5f));
    assert(J.pending_mouse_buttons_event[3] == bits_of(21.5f));
    for (int i = 0; i < MAX_EVENTS; ++i)
        assert(J.events[4 * i] == EV_UI && J.events[4 * i + 1] == i + 1);
    consume_all_events();
    assert(J.nevents == 1 && !J.mouse_buttons_event_pending);
    assert(J.events[0] == EV_MOUSE_BUTTONS && J.events[1] == 0);

    fill_ui_queue();
    java_mouse(MEGLER_MOUSE_BUTTONS, 30.0f, 40.0f, MEGLER_BUTTON_PRIMARY);
    consume_all_events();
    assert(J.nevents == 1 && J.events[0] == EV_MOUSE_BUTTONS);
    assert(J.events[1] == MEGLER_BUTTON_PRIMARY);
    java_mouse(MEGLER_MOUSE_BUTTONS, 31.0f, 41.0f, 0);
    assert(J.nevents == 2);
    assert(J.events[1] == MEGLER_BUTTON_PRIMARY && J.events[5] == 0);

    J.nevents = 0;
    java_mouse(MEGLER_MOUSE_HOVER, 1.5f, 2.5f, 0);
    java_mouse(MEGLER_MOUSE_LEAVE, 3.5f, 4.5f, 0);
    java_mouse(MEGLER_MOUSE_WHEEL, 5.5f, 6.5f, -1.25f);
    java_mouse(MEGLER_MOUSE_HWHEEL, 7.5f, 8.5f, 0.125f);
    java_mouse(MEGLER_MOUSE_BUTTONS, 9.5f, 10.5f, MEGLER_BUTTON_PRIMARY | MEGLER_BUTTON_SECONDARY);
    assert(J.nevents == 5);
    assert(J.events[0] == EV_HOVER_MOVE && J.events[1] == -1);
    assert(J.events[2] == bits_of(1.5f) && J.events[3] == bits_of(2.5f));
    assert(J.events[4] == EV_HOVER_EXIT && J.events[5] == -1);
    assert(J.events[8] == EV_WHEEL && J.events[9] == -1);
    assert(J.event_axes[2][0] == bits_of(-1.25f) && J.event_axes[2][1] == 0);
    assert(J.events[12] == EV_WHEEL && J.events[13] == -1);
    assert(J.event_axes[3][0] == 0 && J.event_axes[3][1] == bits_of(0.125f));
    assert(J.events[16] == EV_MOUSE_BUTTONS);
    assert(J.events[17] == (MEGLER_BUTTON_PRIMARY | MEGLER_BUTTON_SECONDARY));

    J.nevents = 0;
    java_scroll(1.0f, 2.0f, 0.75f, -0.5f, MEGLER_META_SHIFT | MEGLER_META_CTRL);
    java_hover(false, 3.0f, 4.0f, MEGLER_META_CTRL);
    assert(J.nevents == 2 && J.events[0] == EV_WHEEL);
    assert(J.events[1] == (MEGLER_META_SHIFT | MEGLER_META_CTRL));
    assert(J.event_axes[0][0] == bits_of(0.75f) && J.event_axes[0][1] == bits_of(-0.5f));
    assert(J.events[4] == EV_HOVER_MOVE && J.events[5] == MEGLER_META_CTRL);

    J.nevents = 0;
    java_key_event(30, true, 2, MEGLER_META_CTRL, 48);
    assert(J.nevents == 1 && J.events[0] == EV_KEY);
    assert(J.events[1] == 30 && J.events[2] == 1 && J.events[3] == 2);
    assert(J.event_axes[0][0] == MEGLER_META_CTRL && J.event_axes[0][1] == 48);

    pthread_mutex_destroy(&J.lock.m);
    puts("Java input queue: mouse state survives UI overflow and key metadata is retained");
    return 0;
}
