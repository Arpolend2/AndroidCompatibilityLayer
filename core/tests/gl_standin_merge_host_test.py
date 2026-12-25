"""Check drawing across the merged native, Mesa, and keyed surface modes."""

import pathlib
import subprocess
import sys

root = pathlib.Path(sys.argv[1]).resolve()
out = pathlib.Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
code = r"""
#include <assert.h>
#include "core/tests/mg_gl_standin.c"

void mg_lock_acquire(mg_lock *lock) { (void)lock; }
void mg_lock_release(mg_lock *lock) { (void)lock; }
void mg_sleep_ns(u64 ns) { (void)ns; }
i32 mg_atomic_add(volatile i32 *value, i32 delta) { return *value += delta; }
i32 mg_atomic_xchg(volatile i32 *value, i32 next) { i32 old = *value; *value = next; return old; }

int main(void) {
    u8 pixel[4] = { 0 };
    sb_surface surface = { 1, 1, pixel, 0, 0 };
    sb_context context = { 0 };
    t_ctx = g_renderer = &context;
    t_surf = &surface;
    g_ClearColor(1, 0, 0, 1);
    g_Clear(GL_COLOR_BUFFER_BIT);
    assert(pixel[0] == 0 && S.stats.dropped == 1);
    surface.km = 1;
    g_Clear(GL_COLOR_BUFFER_BIT);
    assert(pixel[0] == 255 && S.stats.clears == 1);
    surface.km = 0;
    pixel[0] = 0;
    mg_gl_standin_native_surfaces(true);
    g_Clear(GL_COLOR_BUFFER_BIT);
    assert(pixel[0] == 255 && S.stats.clears == 2);
    mg_gl_standin_native_surfaces(false);
    mg_gl_standin_set_mesa_sharing(true);
    pixel[0] = 0;
    g_Clear(GL_COLOR_BUFFER_BIT);
    assert(pixel[0] == 255 && S.stats.clears == 3);
    mg_gl_standin_set_mesa_sharing(false);
    pixel[0] = 0;
    g_Clear(GL_COLOR_BUFFER_BIT);
    assert(pixel[0] == 0 && S.stats.dropped == 2);
#if !MG_MOBILE_GRAPHICS
    mg_gl_standin_timeout_fence_at(2);
    assert(e_ClientWaitSyncKHR(NULL, &surface, 0, 0) == 0x30F6);
    assert(e_ClientWaitSyncKHR(NULL, &surface, 0, 0) == 0x30F5);
    assert(e_ClientWaitSyncKHR(NULL, &surface, 0, 0) == 0x30F6);
#endif
    return 0;
}
"""
test = out / "gl_standin_merge_host_test.c"
test.write_text(code, encoding="utf-8")
for mobile in (0, 1):
    binary = out / ("gl_standin_merge_host_test_" + str(mobile))
    flags = [] if mobile else ["-DMG_TEST_XBOX_GRAPHICS"]
    subprocess.run(["cc", "-std=gnu11", "-D_GNU_SOURCE"] + flags + ["-ffunction-sections",
                    "-fdata-sections", "-I", str(root), str(test),
                    "-Wl,--gc-sections", "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
print("gl_standin_merge_host_test passed")
