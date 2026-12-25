#include <assert.h>

#include "../../src/drivers/mg_java_webview.c"

static int unbound, destroyed, host_freed;
static u32 make_current(EGLDisplay display, EGLSurface draw, EGLSurface read, EGLContext context)
{
    (void)display;
    assert(!draw && !read && !context);
    unbound++;
    return 1;
}
static u32 destroy_surface(EGLDisplay display, EGLSurface surface)
{
    (void)display;
    assert(surface == (void *)1);
    destroyed++;
    return 1;
}
void mg_java_gl_native_surface_free(void *token) { assert(token == (void *)2); host_freed++; }

int main(void)
{
    wv_functor f = {0};
    W.make_current = make_current;
    W.destroy_surface = destroy_surface;
    f.surface = (void *)1;
    f.pw = 64;
    f.ph = 32;
    memset(&f.share, 0x7f, sizeof(f.share));
    wv_surface_free(&f);
    assert(unbound == 1 && destroyed == 1 && !host_freed);
    assert(!f.surface && !f.host_surface && !f.pw && !f.ph);
    {
        mg_java_gl_share empty = {0};
        assert(!memcmp(&f.share, &empty, sizeof(empty)));
    }
    wv_surface_free(&f);
    assert(unbound == 1 && destroyed == 1);
    f.surface = (void *)1;
    f.host_surface = (void *)2;
    wv_surface_free(&f);
    assert(unbound == 2 && destroyed == 1 && host_freed == 1);
    assert(!f.surface && !f.host_surface);
    return 0;
}
