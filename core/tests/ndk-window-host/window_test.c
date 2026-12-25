#include "../../src/ndk/mg_ndk.c"
#include <assert.h>

static bool gone(const mg_nwindow *w) { (void)w; return false; }

int main(void)
{
    const mg_nwindow_ops ops = { .valid = gone };
    mg_nwindow window = { 0 };

    assert(g_nw_dataspace(&window) == 0);
    assert(g_nw_set_dataspace(&window, 281083904) == 0);
    assert(g_nw_dataspace(&window) == 281083904);
    assert(g_nw_set_dataspace(NULL, 1) == NW_BAD_VALUE);
    window.ops = &ops;
    assert(g_nw_set_dataspace(&window, 1) == NW_GONE);
    assert(g_nw_dataspace(&window) == NW_GONE);
    puts("Native window dataspace host checks passed");
    return 0;
}
