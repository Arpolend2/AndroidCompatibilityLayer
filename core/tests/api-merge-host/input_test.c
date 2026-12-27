#include "../../src/run/mg_run.c"
#include <assert.h>
#include <stdio.h>

static int called, keycode, repeats, meta, scan, mouse_action;
static bool pressed, hover_leaving;
static float x_value, y_value, vertical_value, horizontal_value;
static int resize_calls;

void mg_lock_acquire(mg_lock *lock) { (void)lock; }
void mg_lock_release(mg_lock *lock) { (void)lock; }
static void resize(void) { ++resize_calls; }

static void key_full(int key, bool down, int repeat, int state, int code)
{
    called = 1; keycode = key; pressed = down; repeats = repeat; meta = state; scan = code;
}
static void key_with_meta(int key, bool down, int state)
{
    called = 2; keycode = key; pressed = down; meta = state;
}
static void key_basic(int key, bool down) { called = 3; keycode = key; pressed = down; }
static void scroll(float x, float y, float v, float h, int state)
{
    called = 4; x_value = x; y_value = y; vertical_value = v; horizontal_value = h; meta = state;
}
static void hover(bool leaving, float x, float y, int state)
{
    called = 5; hover_leaving = leaving; x_value = x; y_value = y; meta = state;
}
static void mouse(int action, float x, float y, float amount)
{
    called = 6; mouse_action = action; x_value = x; y_value = y; vertical_value = amount;
}

int main(void)
{
    mg_driver driver = {0};
    mg_surface before, after;
    driver.key_event = key_full;
    driver.key_meta = key_with_meta;
    driver.key = key_basic;
    driver.scroll = scroll;
    driver.hover = hover;
    driver.mouse = mouse;
    g_driver = &driver;

    mg_run_surface(&before);
    assert(!mg_run_request_surface_frame());
    mg_run_surface(&after);
    assert(after.seq == before.seq);
    g_active = 1;
    g_driver = NULL;
    assert(!mg_run_request_surface_frame());
    mg_run_surface(&after);
    assert(after.seq == before.seq);
    g_driver = &driver;
    assert(mg_run_request_surface_frame());
    mg_run_surface(&after);
    assert(after.seq == before.seq + 1 && resize_calls == 0);
    driver.resize = resize;
    assert(mg_run_request_surface_frame());
    mg_run_surface(&after);
    assert(after.seq == before.seq + 2 && resize_calls == 1);
    g_active = 0;

    assert(!megler_scroll_supported() && !megler_hover_supported() && !megler_mouse_supported());
    assert(!megler_scroll(1, 2, 3, 4, 5) && !megler_hover(true, 1, 2, 3));
    megler_key_event(10, true, 2, 7, 42);
    assert(called == 0);

    g_active = 1;
    megler_key_event(10, true, 2, 7, 42);
    assert(called == 1 && keycode == 10 && pressed && repeats == 2 && meta == 7 && scan == 42);
    driver.key_event = NULL;
    megler_key_event(11, false, 3, 8, 43);
    assert(called == 2 && keycode == 11 && !pressed && meta == 8);
    driver.key_meta = NULL;
    megler_key_event(12, true, 4, 9, 44);
    assert(called == 3 && keycode == 12 && pressed);

    assert(megler_scroll_supported() && megler_scroll(1, 2, 3, 4, 5));
    assert(called == 4 && x_value == 1 && y_value == 2 && vertical_value == 3 && horizontal_value == 4 && meta == 5);
    assert(megler_hover_supported() && megler_hover(true, 6, 7, 8));
    assert(called == 5 && hover_leaving && x_value == 6 && y_value == 7 && meta == 8);
    assert(megler_mouse_supported());
    megler_mouse(9, 10, 11, 12);
    assert(called == 6 && mouse_action == 9 && x_value == 10 && y_value == 11 && vertical_value == 12);
    driver.scroll = NULL;
    driver.hover = NULL;
    driver.mouse = NULL;
    assert(!megler_scroll_supported() && !megler_hover_supported() && !megler_mouse_supported());
    assert(!megler_scroll(1, 2, 3, 4, 5) && !megler_hover(false, 1, 2, 3));
    puts("Public input dispatch checks passed");
    return 0;
}
