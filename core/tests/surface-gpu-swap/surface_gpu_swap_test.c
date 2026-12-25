#include "../../src/drivers/mg_java_ndk.c"
#include <assert.h>

static bool supported = true, shared = true, id_call_ok = true, frame_call_ok = true;
static int gpu_id = 7, swaps, announcements, clears;
static int surface_width = 160, surface_height = 120;
static int expected_width = 160, expected_height = 120;
static bool routed, art_released;

void mg_log(int level, const char *format, ...) { (void)level; (void)format; }
void mg_note_once(const char *format, ...) { (void)format; }
bool mg_artvm_routed(void) { return routed; }
bool mg_dvm_get_field(mg_jobj *object, const char *name, mg_jvalue *value)
{
    (void)object;
    assert(!strcmp(name, "mReleased"));
    value->z = art_released;
    return true;
}
bool mg_egl_is_mesa(void) { return false; }
bool mg_flag(const char *name) { (void)name; return false; }
void mg_nwindow_buffer_size(const mg_nwindow *w, int *width, int *height)
{ (void)w; *width = 320; *height = 240; }
void mg_nwindow_surface_size(const mg_nwindow *w, int *width, int *height)
{ mg_nwindow_buffer_size(w, width, height); }
bool mg_java_gfx_textures(void) { return supported; }
void mg_dvm_clear_pending(void) { clears++; }
bool mg_dvm_call_virtual(mg_jobj *self, const char *name, const char *sig, const mg_jvalue *args, mg_jvalue *ret)
{
    (void)self;
    if (!strcmp(name, "meglerGpuId")) {
        assert(!strcmp(sig, "()I"));
        if (id_call_ok) ret->i = gpu_id;
        return id_call_ok;
    }
    assert(!strcmp(name, "meglerGpuFrame") && !strcmp(sig, "(III)V"));
    assert(args[0].i == gpu_id && args[1].i == expected_width && args[2].i == expected_height);
    announcements++;
    return frame_call_ok;
}
bool mg_java_gl_window_swap_texture(void *surface, int width, int height, int id)
{
    (void)surface;
    assert(width == 320 && height == 240 && id == gpu_id && id > 0);
    swaps++;
    surface_width = 320;
    surface_height = 240;
    return shared;
}
void *mg_java_gl_window_handle(void *surface, int *width, int *height)
{ *width = surface_width; *height = surface_height; return surface; }
void mg_java_gl_window_content(void *surface, int width, int height) { (void)surface; (void)width; (void)height; }
bool mg_java_gl_window_swap(void *surface, int width, int height) { (void)surface; (void)width; (void)height; return shared; }

int main(void)
{
    union { mg_jobj align; u8 bytes[MG_DVM_HEADER + sizeof(mg_jvalue)]; } texture = {0};
    view_window window = {0};
    view_surface surface = {0};
    window.valid = 1;
    window.texture = (mg_jobj *)texture.bytes;
    surface.w = &window;
    surface.gl = &window;

    assert(vw_egl_swap(&surface));
    assert(swaps == 1 && announcements == 1);
    expected_width = 320;
    expected_height = 240;
    shared = false;
    assert(!vw_egl_swap(&surface));
    assert(swaps == 2 && announcements == 1);
    gpu_id = 0;
    assert(!vw_egl_swap(&surface));
    assert(swaps == 2 && announcements == 1);
    supported = false;
    assert(!vw_egl_swap(&surface));
    assert(swaps == 2 && announcements == 1);
    supported = true;
    gpu_id = 7;
    id_call_ok = false;
    assert(!vw_egl_swap(&surface) && clears == 1);
    id_call_ok = true;
    shared = true;
    frame_call_ok = false;
    assert(!vw_egl_swap(&surface));
    assert(swaps == 3 && announcements == 2 && clears == 2);
    mg_dvm_slots(window.texture)[ST.released].z = 1;
    assert(!vw_egl_swap(&surface) && swaps == 3);
    routed = true;
    art_released = false;
    frame_call_ok = true;
    assert(vw_egl_swap(&surface) && swaps == 4);
    art_released = true;
    assert(!vw_egl_swap(&surface) && swaps == 4);
    puts("SurfaceTexture GPU swap checks passed");
    return 0;
}
