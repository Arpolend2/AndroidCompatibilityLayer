#include <assert.h>
#include <stdio.h>

#include "../../src/drivers/mg_native_activity.c"

static mg_input_desc last_key;
static int scroll_calls, hover_calls, end_hover_calls;
static float last_vertical, last_horizontal;
static int last_scroll_meta, last_hover_meta;
static bool last_leaving;
static u64 now;
static int java_request, java_arg1, java_arg2;
static mg_surface test_surface;
static mg_nwindow test_windows[8];
static int window_count, destroyed_count, created_count, configuration_count;
static int last_rotation;

void mg_run_surface(mg_surface *out) { *out = test_surface; }
void mg_jni_android_set_screen(int width, int height, int density, int rotation)
{
    assert(width == test_surface.width && height == test_surface.height && density == test_surface.density_dpi);
    last_rotation = rotation;
}
mg_nwindow *mg_nwindow_create(int width, int height)
{
    mg_nwindow *window = &test_windows[window_count++];
    memset(window, 0, sizeof(*window));
    window->width = width;
    window->height = height;
    return window;
}
void mg_nwindow_release(mg_nwindow *window) { assert(window != NULL); }
mg_addr mg_code_entry(mg_addr fn) { return fn; }
static void window_destroyed(g_activity *activity, void *window)
{
    assert(activity == &N.activity && window == N.window);
    ++destroyed_count;
}
static void window_created(g_activity *activity, void *window)
{
    assert(activity == &N.activity && window == N.window);
    assert(N.window->surface_sequence == (u64)test_surface.seq + 1);
    ++created_count;
}
static void configuration_changed(g_activity *activity)
{
    assert(activity == &N.activity);
    ++configuration_count;
}

void mg_lock_acquire(mg_lock *lock) { (void)lock; }
void mg_lock_release(mg_lock *lock) { (void)lock; }
void mg_cond_signal(mg_cond *cond) { (void)cond; }
void mg_log(int level, const char *fmt, ...) { (void)level; (void)fmt; }
u64 mg_time_monotonic_ns(void) { return now; }
bool mg_java_native_activity_ask(mg_na_activity *activity, int what, i32 arg1, i32 arg2)
{
    assert(activity != &N.activity);
    java_request = what;
    java_arg1 = arg1;
    java_arg2 = arg2;
    return true;
}
void mg_input_queue_event(mg_input_queue *q, const mg_input_desc *event) { (void)q; last_key = *event; }
void mg_input_queue_scroll(mg_input_queue *q, float x, float y, float vertical, float horizontal, int meta)
{
    (void)q; (void)x; (void)y;
    scroll_calls++;
    last_vertical = vertical;
    last_horizontal = horizontal;
    last_scroll_meta = meta;
}
void mg_input_queue_hover(mg_input_queue *q, bool leaving, float x, float y, int meta)
{
    (void)q; (void)x; (void)y;
    hover_calls++;
    last_leaving = leaving;
    last_hover_meta = meta;
}
void mg_input_queue_end_hover(mg_input_queue *q) { (void)q; end_hover_calls++; }

int main(void)
{
    g_activity java_activity = {0};
    mg_nwindow *old;
    na_scroll(1, 2, -3, 4, 7);
    assert(scroll_calls == 1 && last_vertical == -3 && last_horizontal == 4 && last_scroll_meta == 7);
    na_hover(true, 1, 2, 9);
    assert(hover_calls == 1 && last_leaving && last_hover_meta == 9);
    na_set_paused(true);
    na_set_focused(false);
    assert(end_hover_calls == 2 && N.nrequests == 2);

    now = 100;
    na_key_meta(29, true, 1);
    assert(last_key.key && last_key.device == MEGLER_DEVICE_ID_KEYBOARD && last_key.keycode == 29 &&
           last_key.meta == 1 && last_key.action == 0 && last_key.repeat == 0);
    now = 200;
    na_key_meta(29, true, 1);
    assert(last_key.repeat == 1 && last_key.down_ago_ns == 100);
    now = 300;
    na_key_meta(29, false, 1);
    assert(last_key.action == 1 && last_key.down_ago_ns == 200);

    g_na_set_window_flags(&java_activity, 2, 4);
    assert(java_request == MG_NA_WINDOW_FLAGS && java_arg1 == 2 && java_arg2 == 4);
    g_na_finish(&java_activity);
    assert(java_request == MG_NA_FINISH && N.nrequests == 2 && !N.finishing);
    g_na_finish(&N.activity);
    assert(N.finishing && N.nrequests == 3 && N.requests[2] == REQ_STOP);

    test_surface.width = 480;
    test_surface.height = 800;
    test_surface.density_dpi = 160;
    N.window = mg_nwindow_create(480, 800);
    N.window->surface_sequence = N.surface_sequence = 1;
    N.density = 160;
    N.callbacks.onNativeWindowDestroyed = (mg_addr)window_destroyed;
    N.callbacks.onNativeWindowCreated = (mg_addr)window_created;
    N.callbacks.onConfigurationChanged = (mg_addr)configuration_changed;
    resized();
    assert(window_count == 1 && !destroyed_count && !created_count);
    old = N.window;
    test_surface.seq = 1;
    test_surface.rotation = 2;
    resized();
    assert(N.window != old && old->surface_sequence == 1 && N.window->surface_sequence == 2);
    assert(destroyed_count == 1 && created_count == 1 && configuration_count == 0 && last_rotation == 2);
    test_surface.seq = 2;
    test_surface.width = 800;
    test_surface.height = 480;
    test_surface.rotation = 1;
    resized();
    assert(N.window->surface_sequence == 3 && N.window->width == 800 && N.window->height == 480);
    assert(destroyed_count == 2 && created_count == 2 && configuration_count == 1);
    old = N.window;
    test_surface.seq = 4;
    resized();
    assert(N.window != old && old->surface_sequence == 3 && N.window->surface_sequence == 5);
    assert(destroyed_count == 3 && created_count == 3 && configuration_count == 1);
    puts("NativeActivity input host checks passed");
    return 0;
}
