"""Exercise the actual stack-guard range check without changing host protections."""

import pathlib
import subprocess
import sys

root = pathlib.Path(sys.argv[1])
out = pathlib.Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
source = (root / "core/src/bionic/mg_libc_mem.c").read_text(encoding="utf-8")
function = source[source.index("static bool own_stack_bottom("):
                  source.index("static int mprotect_impl(")]
prefix = r"""
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef unsigned char u8;
typedef uintptr_t mg_addr;
#define MG_PAGE 4096
static mg_addr lower, upper;
static void mg_thread_stack_bounds(void **lo, void **hi) {
    *lo = (void *)lower;
    *hi = (void *)upper;
}
"""
suffix = r"""
int main(void) {
    lower = 0x100000; upper = 0x200000;
    assert(own_stack_bottom((u8 *)0x101000, 4096));
    assert(own_stack_bottom((u8 *)0x10f000, 4096));
    assert(!own_stack_bottom((u8 *)0x100000, 4096));
    assert(!own_stack_bottom((u8 *)0x10f000, 8192));
    assert(!own_stack_bottom((u8 *)0x110000, 1));
    assert(!own_stack_bottom((u8 *)0x101000, 0));
    assert(!own_stack_bottom((u8 *)0x101000, SIZE_MAX));
    assert(!own_stack_bottom((u8 *)(UINTPTR_MAX - 4095), 8192));
    upper = 0x102000;
    assert(own_stack_bottom((u8 *)0x101000, 4096));
    assert(!own_stack_bottom((u8 *)0x101000, 4097));
    upper = lower;
    assert(!own_stack_bottom((u8 *)0x101000, 1));
    lower = 0;
    assert(!own_stack_bottom((u8 *)0x101000, 1));
    return 0;
}
"""
test = out / "stack_guard_host_test.c"
binary = out / "stack_guard_host_test"
test.write_text(prefix + function + suffix, encoding="utf-8")
subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror",
                "-fsanitize=undefined", str(test), "-o", str(binary)], check=True)
subprocess.run([str(binary)], check=True)
print("stack_guard_host_test passed")
