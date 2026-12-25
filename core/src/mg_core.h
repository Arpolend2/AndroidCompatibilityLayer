#ifndef MG_CORE_H
#define MG_CORE_H

#include <stdio.h>

#include "mg_base.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Brings the core up: the system libraries' symbol tables, the assembly stubs,
 * the fault handler. Safe to call more than once. False when this process
 * cannot run guest code -- a host that is not 32-bit ARM, or one that refuses
 * executable memory.
 */
bool mg_core_init(void);
/* ", called from <where>; on the stack: <where>, ..." of the current thread from the caller's frame up, for abort() (mg_core.c). */
void mg_core_stack_said(mg_addr caller, char *out, size_t size);
bool mg_core_can_run(void);
bool mg_arm64_translation_available(void);

/* How often a thread was interrupted on a rewritten PLT entry and rescued (arm/mg_patch.c), and how often a write-and-execute page changed sides. */
u32 mg_core_plt_rescues(void);
/*
 * 32-bit ARM: what the fault handler has answered so far, in all threads: system calls at a patched svc's trap or an svc's
 * hardware breakpoint, thread-pointer reads at their breakpoints, and those answered at their value's first use
 * (arm/mg_patch.c). Each is an exception of the host's; the Java runtime says them for a library whose load is slow.
 */
void mg_core_trap_counts(u32 *svc, u32 *tp_breakpoint, u32 *tp_at_use);
u32 mg_core_wx_flips(void);
/*
 * The app's code compiled ahead of time and nothing more run (megler_compile_ahead_only, mg_api.c): whether this process is
 * so, and its end -- the shell told how it went, and the calling thread held until the process ends.
 */
bool mg_compile_only(void);
void mg_compile_only_done(int result, const char *said);
/*
 * 32-bit ARM and ARM64: the system calls of svc led out of their libraries (mg_arm_svc_call, mg_arm64_syscall_call) so
 * far, and how many of them were made on a stack for them, not the thread's own. mg_core_count_svc counts one.
 */
void mg_core_svc_calls(u32 *made, u32 *on_block);
void mg_core_count_svc(bool on_block);
/*
 * Whether this device keeps a thread in ARM (not Thumb) state, as the probe
 * last found it: 1 it does, -1 it does not, 0 not measured yet. Kept in a file
 * under the data directory, so a later start knows without probing again.
 */
int mg_core_arm_state(void);
/* A switch set by a file's presence in <data_dir>/flags (mg_api.c): for trying things on a device. Says so in the log when on. */
bool mg_flag(const char *name);
/* S put on D by a MEGLER_GFX_BLEND_* number (any, Android's BlendModes too): alpha, red, green, blue, premultiplied, 0..1. */
void mg_gfx_blend_pixel(int mode, const float *s, const float *d, float *o);
/* The same, its answer kept a second (megler/Native.flag, which the framework asks at every turn). */
bool mg_flag_kept(const char *name);
/* Every flag whose name starts with `prefix`, the rest of its name given to `fn` (mg_api.c). */
void mg_flags_each(const char *prefix, void (*fn)(const char *rest, void *user), void *user);
/*
 * The system properties a profile of the app's sets (the Android shell's, docs/ANDROID.md, "Profiles"): <data_dir>/props.txt,
 * a line `name=value` each ('#' a comment), given to `fn` in its order. Applied over the device's own (mg_bionic.c) and, where
 * the property is one of Build's fields', to that field, so that the app's Java and its native code are told the same
 * (drivers/mg_java.c). None when the file is not there (mg_api.c).
 */
void mg_props_each(void (*fn)(const char *name, const char *value, void *user), void *user);
/* The memory the app is told the phone has (/proc/meminfo, sysinfo, sysconf, ActivityManager): the flag memory-<MB>'s, else
   the process's limit; 0 where neither is known (mg_api.c). */
u64 mg_mem_told(void);
void mg_core_set_arm_state(int state);

/* Called with a description of a fault in guest code that nothing could repair, before the process ends. */
void mg_core_set_crash_hook(void (*hook)(const char *report));
/*
 * The app has ended by its own exit, with status 0 and no crash (mg_run_ended): a fault of a thread that still runs as the
 * process ends -- a WebView's, tearing down under the exit handlers, as Viber's did at each of its restarts (0.1.0.758) -- is
 * said in two lines at the warning's level, without the report's stack and trace, and the thread stops there, as one that
 * faulted while the app ran is stopped: no crash of the app's.
 */
void mg_core_app_ended_cleanly(void);
/*
 * What a fault's report adds of the thread that faulted, written into `out` (the Java runtime's: the thread's Java frames,
 * mg_dvm_object.c). Run in the fault's handler, on that thread: it may make nothing and take no lock.
 */
void mg_core_set_fault_detail(void (*detail)(char *out, size_t cap));
/* The same detail for the thread that asks, outside any fault (empty when none was set): its Java frames, for a log line. */
void mg_core_thread_detail(char *out, size_t cap);
/*
 * Chromium's end out of memory: when the Thumb code at `pc` is the trap that ends its OnNoMemoryInternal, the address of
 * the global that function put the size it was asked for in; 0 when it is not. The crash report reads it. The code from
 * 18 bytes before pc to 16 after it must be readable.
 */
mg_addr mg_chromium_oom_global(mg_addr pc);

#ifdef __cplusplus
}
#endif

#endif
