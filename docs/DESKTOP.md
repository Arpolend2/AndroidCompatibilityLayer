# Megler on desktop Windows: x64, ARM64 and x86

Megler was made for Windows 10 Mobile, a 32-bit ARM system, where the phone's
processor runs an app's `armeabi-v7a` code as it is. Desktop Windows 10 and 11
run on three processors, and Megler runs on each the Android code of that
processor: `x86_64` on x64, `arm64-v8a` on ARM64, `x86` on x86. Nothing is
emulated or translated; an app with no code for the processor cannot run
(its Java, which the Dalvik interpreter runs, can).

This document says how, and what of it is **proven**. The phone's build is
not touched by any of it: its core is still MSVC's, for 32-bit ARM, as
[ARCHITECTURE.md](ARCHITECTURE.md) describes.

The ARM64 package is also Megler for Windows 10 Mobile's ARM64 builds (15254,
`arm64fre.feature2`, on the Lumia 950 and 950 XL): its manifest has the
phone's device family from 15063, and it is linked against SDK 15063's
libraries (`tools/build-appx.sh`), so it imports nothing that Windows lacks.
Its shell takes the phone's ways there by the device family, as the 32-bit
one does; so does the core's network (`loopback_bounded`). That Windows'
unwinder is the first ARM64 one: it refuses the unwind data of functions
that sign their return address (packed CR 2, the code `pac_sign_lr`), which
MSVC's ARM64 C runtime and C++ library have, so no C++ exception could be
dispatched there (0.1.0.813 ended at its first). `tools/build-appx.sh arm64`
rewrites the staged Megler.exe and ANGLE's DLLs with
`tools/arm64-unwind-1703.py`: the Snapdragon 808 and 810 are ARMv8.0, where
`pacibsp` and `autibsp` are NOPs, and the tool describes them as nops. That
kernel also does not emulate a user-mode read of `CurrentEL`, which MSVC's C
runtime makes to check for the LSE atomics (`_InterlockedDetectSupport`), so
the first outlined interlocked call ended the process (0.1.0.814: AIDA64 in
ANGLE's `libGLESv2.dll`). The tool makes each such `mrs Xt, CurrentEL`
`movz Xt, #0`, the value user mode (EL0) reads on every Windows, and stops
the build at any other read of a register user mode may not read, unless it
is in the code that test now skips (`ID_AA64ISAR0_EL1`).

## The core as an ELF

On the phone, guest code and the core share one convention but for how
floats are passed (Android's softfp), and the core bridges that by hand
(ARCHITECTURE.md, "Two ABIs in one process"). On the desktop the two
conventions are further apart:

| | Android's ABI | Windows' |
|---|---|---|
| x86_64 | System V: arguments in rdi, rsi, rdx, rcx, r8, r9 and xmm0-7; rsi, rdi, xmm6-15 the callee's to clobber | arguments in rcx, rdx, r8, r9 (or xmm0-3) by position, 32 bytes of shadow space; rsi, rdi, xmm6-15 kept |
| ARM64 | AAPCS64; a variadic double in v0-v7, `va_list` a structure | AAPCS64; a variadic double in the integer registers, `va_list` a pointer; x18 the TEB |
| x86 | cdecl, the stack 16-byte aligned at a call | cdecl, 4-byte aligned |
| everywhere | `long` 64 bits on the 64-bit ABIs, `wchar_t` 32 bits | `long` 32 bits, `wchar_t` 16 |

Every function an app's code calls -- all of bionic, the NDK, JNI, EGL, the
GLES wrappers, some 1500 of them -- and every callback the core makes into
an app would need a bridge of its own, and `long`, `va_list` and `wchar_t`
would differ in every structure and signature the core shares with apps.

So on the desktop the core is not compiled for Windows at all. It is compiled
by clang for **Android's ABI of that processor**
(`--target=x86_64-linux-android29`, `aarch64-linux-android29`,
`i686-linux-android29`) against the NDK's bionic headers, into an ELF shared
library, `megler-core.so`, and Megler.exe loads it. Its C then is of the
guest's ABI throughout, and an app's code calls the core as it calls bionic:
the same registers, the same `long`, the same `va_list`. What crosses to
Windows is named in three places:

- **the host layer** (`host/mg_host.h`): the core's one door to the operating
  system already, 160 functions and 15 kinds of callback. Each declaration is
  `MG_HOSTAPI`, each callback type `MG_HOSTCB` (`mg_base.h`): Windows'
  convention on x86_64 (`ms_abi`), a realigned stack on x86, nothing on ARM64
  (whose conventions are one for calls that are not variadic) and nothing at
  all in the phone's build;
- **Megler's API** (`include/megler.h`), which the shell calls: `MEGLER_API`
  on each of its 55 functions, `MEGLER_CB` on each of the 107 callbacks of the
  shell's that the core calls (drawing, media, cameras, storage...);
- **the C library** the core itself calls (malloc, the string functions, libm,
  `FILE`), about 150 functions: Windows' own (the UCRT), each wrapped to be
  called with Android's convention (`host/win32/mg_crt_bridge.c`).

A core function given to Windows where that convention is wanted -- a
thread's entry, a fault handler, a directory's walker, a stand-in of the
shell's in the tests -- is a type error for clang on x86_64
(`-Werror=incompatible-function-pointer-types`): 212 of them were found that
way and marked. And `tools/desktop-stubs.py` refuses a core whose imports
from Megler.exe include a function no header declares `MG_HOSTAPI`, which
would be called with the wrong convention without a word from the compiler
(the per-app packages' `mg_appx_*`, the first time).

### The pieces

| | |
|---|---|
| `tools/build-desktop.sh x64\|arm64\|x86 tests` | builds the core's ELF and Megler.exe's half, and runs the tests where the processor is this machine's, with the guest test libraries of `build/guest/<abi>` (`tools/build-guest.sh <abi>`) |
| `tools/build-desktop.sh <arch> app`, `tools/build-appx.sh x64\|arm64\|x86` | the package: Megler.exe of that processor, `megler-core.so` beside it, the Android root of the ABI (`tools/dvm-android-root.sh --abi`) |
| `host/win32/mg_core_loader.c` | loads `megler-core.so`: its segments, its relocations (`RELATIVE`, `GLOB_DAT`, `JUMP_SLOT`, the absolute one), its imports bound by name to Megler.exe's functions, its initialisers. It refuses what the core is built not to have (packed relocations, a TLS segment, a processor not its own) |
| `host/win32/mg_crt_bridge.c` | the C library under Android's names and convention; where the two differ beyond the convention (`long` in `strtol`, `lround`, `scalbln`, `time` and `struct tm`; 32-bit `wchar_t` in `wcslen`; a comparator of the core's for `qsort`), the guest's way |
| `crt/mg_crt_format.c` | printf, scanf and their kin, the core's own: their arguments are Android's, which Windows' functions cannot read. A floating-point conversion alone goes to Windows' `snprintf`, one value at a time |
| `crt/mg_crt_setjmp.c` | setjmp for the collector, which spills its registers before scanning its own stack; `__emutls_get_address` |
| `host/win32/mg_host_base.c` | what the host layer calls of `mg_base.c` (`mg_alloc`, `mg_log`), on Megler.exe's side; its log lines go to the core's log once the core is loaded |
| `tools/desktop-stubs.py` | from the ELF's own symbols: a stub in Megler.exe for each function the core exports, jumping through a slot the loader fills, and the table of Megler.exe's functions the core imports |
| `tools/abi-check.py` | what the core gives guest code -- every binding of bionic's and the NDK's names, 54 structures -- against the NDK's headers, for each of the four ABIs (0 differences) |
| `tools/build-angle.py --arch x64\|x86\|arm64` | ANGLE for the processor, from gecko-w10m's sources and object directory (below, "OpenGL ES") |
| `tools/gl-adapters.py` | `ndk/mg_gl_adapters.inc` from the NDK's EGL and GLES headers and ANGLE's own: an adapter from the guest's convention to ANGLE's for each entry point |

## Guest code of the processor's own

The guest linker (`ld/mg_ld.c`) reads ELF64 and RELA as well as ELF32 and
REL, packed relocations of both kinds (APS2, RELR), and each processor's
relocation types (`elf/mg_elf.h`). An app's libraries are those of the
processor's ABI alone, `MG_GUEST_ABI` (`MG_APK_ABI_ARM` keeps 32-bit ARM's on
the phone): the loader, the APK's analysis and a bundle's splits choose them,
and Build, the system properties and `uname` say it (`megler/Abis.java`).

What compiled Android code does that cannot run as it is here is rewritten
before the code is made executable:

- **x86_64 and x86** (`x86/mg_patch_x86.c`, with an instruction length
  decoder, `x86/mg_x86_decode.c`): bionic's thread pointer and stack guard
  are read straight from the segment, `%fs:0` and `%fs:0x28` (`%gs:0`,
  `%gs:0x14` on x86). Each such instruction is given Windows' segment and a
  slot of the TEB's TlsSlots that holds the same value on every guest thread
  -- `mov %gs:0x1480+8*slot, %rax` -- the same length, in place. The two slots
  are taken as the process starts (`.CRT$XIU`): later, XAML's DLLs have used
  the TEB's 64. A read at another absolute place of the segment is left, and
  said: all of Android 9's libcrypto's are data among its code.
- **An access of `%fs` through a register on x86_64**, the offset in a
  register: Go's runtime reaches its g so (`mov runtime.tls_g(%rip), %r14;
  mov %fs:(%r14), %r14` after every call to its assembly; its stores of g,
  `mov %rdi, %fs:(%rax)`), and C of the initial-exec model its variables
  (`mov x@gottpoff(%rip), %rax; mov %fs:(%rax), %eax`). The instruction and
  whole instructions next to it, as a system call's below, become a jump to
  a piece of the library's island that makes the access on the guest's
  thread pointer: a register the instruction does not use is kept in a third
  TEB slot (the patcher's word: not the stack, a goroutine's has nothing to
  spare), loaded with the thread pointer, the operand's base added by `lea`,
  the instruction made with that register as its base, the register given
  back -- no flag and no register it does not write changes. An interrupted
  thread finds the word as it was (`mg_thread_interrupt` keeps it across
  what it runs there). Only in a library that says it reaches the segment
  so -- `DF_STATIC_TLS`, or Go's build ID note -- since elsewhere such bytes
  have been data (libcrypto's ChaCha constant reads as `and %dh,
  %fs:(%rbx)`).
- **`syscall` in x86_64 code of an app's own** (Go's runtime makes every
  system call so, anti-tamper libraries some): a trap would put Windows'
  exception frame over the 128 bytes below rsp that System V code may keep
  there, so the instruction and whole instructions next to it become a jump
  to a piece of the library's island, which jumps on to the core's
  `mg_x86_syscall_entry` with the guest's thread pointer in r11 and the way
  back in rcx (the two registers `syscall` itself overwrites). The entry
  makes the call by the ABI's number with every other register, the flags
  and the XSAVE state kept, on the thread's own stack below its red zone, or,
  when the code runs on a stack of its own (a goroutine's), on a stack of the
  thread's for system calls (slot 15 of its guest block) that the TEB is told
  while it is used. An instruction taken with it that has an operand relative
  to rip is given the displacement that reaches the same place from the
  piece. A syscall with no such place around it (a jump into it, a jump or a
  return on both sides) is left and said.
- **Code a library unpacks as it runs** (x86_64 and x86): a protection's
  loader may keep a library's code enciphered in its file and decipher it in
  place from an init function of its own outside the sections the file names
  -- Clash of Clans' libsupercell_clashofclans.so, whose .text (4.6 MB) is
  enciphered whole, its one init function and JNI_OnLoad in the 140 KB past
  it. Walked at load, that noise gave 6605 "accesses of the segment" and 25
  "system calls", 20 of which became jumps written into the enciphered bytes.
  A page of the code whose bytes are as even as enciphered ones (chi-square
  against 256 equally likely values under 512: random pages about 255,
  compiled code above 1000) is left at load and marked packed, and walked as
  the rest was once the app has written it and makes it executable again
  (mprotect; or an mmap over it), each site rewritten or led out then, the
  island writable for the while. What no walk saw -- code outside the
  sections, code written into memory of the app's own -- reads the slots as
  the file has them, and on Windows, whose `%fs` has base 0 for a 64-bit
  thread, `mov %fs:0x28, %rax` faults at 0x28 (`mg_patch_tp_fault`): such a
  mov is done by the fault handler -- the register given the value, the
  thread sent on past it -- and its bytes stay as the file has them, at a
  fault each time it runs, since Clash of Clans' protection keys the cipher
  of its code with a sum of its own (its init function's three reads
  rewritten, it deciphered noise and JNI_OnLoad ran into it); any other such
  instruction is rewritten where it is, as the walk would have, and run
  again. x86's `mov %gs:0x14, %eax` does not fault
  under WOW64 (its `%gs` has a base of its own there) and reads what is
  there: on x86 only the walks answer it.
- **ARM64** (`arm64/mg_patch_arm64.c`): `mrs xN, tpidr_el0` is left as it
  is where Windows keeps TPIDR_EL0 with each thread, which the host tries as
  the core starts: the register holds the guest's thread pointer then, as on
  Android (below, "The guest's thread pointer in TPIDR_EL0, and code that
  uses x18"). Elsewhere, and with the flag `tp-in-x18`, it becomes
  `ldr xN, [x18, #0x1480+8*slot]` (x18 is the TEB, and Android's compilers
  leave it alone since Android 10 -- not Android 9's: below, "ARM64's system
  calls, its stacks, and x18"), the canary following through the guest's own block --
  which every thread is given before its first call into guest code
  (`mg_code_entry`): a Java thread's first native method found the slot empty
  otherwise; `svc #0` becomes a branch to a piece of the library's island that
  leads the call out to the core (below, "ARM64's system calls"). TLS
  descriptors (`R_AARCH64_TLSDESC`, ARM64's compilers' way to dynamic TLS)
  are given one resolver that returns the offset in the layer's static block.
- **The patched code shared by a library's copies** in an app's processes,
  and filled as touched (docs/ARCHITECTURE.md, "Code shared between copies,
  and filled as it is touched"): what each processor's patcher writes is the
  same in every copy (branches to the island at the same distance, the
  core's addresses, x86's TEB slots in place), so a copy in another scope
  maps the first copy's views and is not patched. Filled as touched on ARM64
  and x86; on x86_64 filled whole when made, as Windows lays a fault's
  records over System V's red zone, where a leaf function's locals are.
- **System calls by number**: `syscall()` and ARM64's traps take the ABI's
  own numbers, made 32-bit ARM's (`bionic/mg_syscall_abi.c`, its table made
  by `tools/syscall-numbers.py` from the NDK's headers), with the arguments
  ARM's passes otherwise (a 64-bit offset in one register, mmap's in bytes).
- **The vDSO** that Go's runtime reads its clocks through
  (`AT_SYSINFO_EHDR`, `bionic/mg_libc_misc.c`): an image of each processor's
  class and machine with its kernel's names and version --
  `__vdso_clock_gettime` and its kin of LINUX_2.6 on x86_64 and x86,
  `__kernel_clock_gettime` of LINUX_2.6.39 on ARM64 -- each the core's libc
  function of that name.

A native method is called with the processor's convention (`jni/mg_jni.c`,
System V's six and eight registers, AAPCS64's eight and eight, x86's stack);
a fault's and a stopped thread's registers are each processor's; a guest
thread is interrupted where it runs (what a signal does) by its context, the
x64 one below the 128 bytes System V code may keep under its stack pointer --
but not when Windows says it stopped the thread in the kernel
(`CONTEXT_SERVICE_ACTIVE`): inside NtContinue, on its way back from the
interruption before, its pc is guest code's already and the registers kept
for a caller are not yet its own. Sent on from there, an x64 thread went back
with rbx, rsi and rdi of the code that called NtContinue (x86 code had its
own); it is told again a millisecond later instead. The collector stops a
thread with SuspendThread too (`mg_thread_suspend`) and takes its registers,
and its stack from the stack pointer up, for all it holds -- a JNI reference
that native code keeps in a register is the object's address. Found inside
NtContinue, an x64 thread was given to it with the pc and stack pointer it
goes back to and rbx, rsi and rdi of NtContinue's caller, its own lying in
the context NtContinue was given, below that stack pointer. So a stop that
finds `CONTEXT_SERVICE_ACTIVE` at a pc that is not just past a `syscall` (or
`int 0x2e`) -- where a thread in an ordinary system call is found, with its
own registers -- lets the thread go and stops it again 10 us later; x86's
registers there are WOW64's copy, its own, and are taken as they are. So are
ARM64's and the phone's ARM32's, not looked at: no device has said yet what
Windows gives there. The test that says it (`test_stop_signalled`) runs on
every ABI -- the phone's Self-test with it, on the Thumb-2 and the ARM
library -- each spinner with a mark in every register `mg_thread_regs` has
but ARM64's x18, which holds the TEB and is left alone. While
the guest's handler runs, the registers of the code it interrupted are kept
in the thread's record alone (`mg_thread.was`, on the host's heap), and the
landing and the handler use those their callers do not keep -- rax, rcx,
rdx and r8-r11 on x64, eax, ecx and edx on x86 -- so a stop of a thread in
an interruption gives them too (`mg_thread_regs.was`), and the collector
takes them as it takes the thread's own. On Linux the kernel's frame of the
signal holds them, on the thread's stack above the handler's.

Memory an app gives back with madvise is decommitted, to be committed again
at its first touch (`bionic/mg_libc_mem.c`). A goroutine's stack is a piece
of Go's heap, whose free pages Go's scavenger gives back so and soon hands
out again as a stack: the goroutine then touches such a page first itself,
its stack pointer on it, and Windows lays a fault's records right below the
stack pointer -- on that page, which it cannot write; the process ended before
any handler ran. Go says nothing when it uses a page again, and
`GODEBUG=harddecommit`, which would have it map them first, never reaches a
library of Go's on Android: its runtime starts with an argv of "gojni" and no
environment. So madvise made by number from a library of Go's (its build ID
note, `mg_ld_lib_is_go`; the call's place, `mg_bionic_syscall_site`) commits
the pages again at once -- zero, their memory the system's, their commit kept
-- while everyone else's (Chromium's PartitionAlloc, V8) are decommitted as
before. The tests' POSIX host takes its faults on a stack of their own
(sigaltstack), which Windows has no counterpart of.

On x86, a 32-bit process as the phone's is, Go's runtime's reservations of 64
MB and more for its heap as it starts (an arena of 512, 256 or 128 MB) are
refused as on the phone, made by number from a library of Go's -- its `int
0x80`, which the core makes at the fault it gives, sets the call's place
(ARCHITECTURE.md, "Go's heap's addresses"). On x86_64 and ARM64 they are left
as they are: there Go reserves its arenas at its hints far above anything else.
`libt_go.so` is built for x86 too now, for that test alone (`t_go_reserve`):
its goroutines' stacks are not tried there, x86's own system calls not being
led out to the core.

### ARM64's system calls, its stacks, and x18

An `svc #0` of an app's ARM64 code was a UDF, and every system call of a
library's own a fault the core's handler made the call at. On Windows a fault
is an exception, and it is dispatched on the faulting thread's own stack:
KiUserExceptionDispatcher lays the CONTEXT (0x390 bytes) and the exception's
record below sp, RtlDispatchException takes 0x2a0 bytes more, then come the
vectored handlers and the core's fault handler, whose frame is 5.6 KB -- some
8 KB for each call -- and ntdll's code reads the TEB through x18 before any
handler of the core's has run. On a Snapdragon X Elite (Windows 11 build
26340, GitHub issue 4) Telegram 13.2.0, Via and Spotify ended in ntdll's
RtlDispatchException as they started, at +0x34 (its first store into its new
frame: no stack was left under the exception's records) and at +0xA0 (`ldr
x8, [x18, #0x60]`: x18 was not the TEB); the loader had made the 119 system
calls of Telegram's libtmessages.49.so traps. x64's are led out to the core
with no exception (`syscall`, above), and the same apps ran there.

So ARM64's are led out too (`arm64/mg_patch_arm64.c`): each `svc #0` becomes a
branch to a piece of the library's island, which puts x16 and x30 below the
guest's sp, loads the guest's thread pointer, and calls the core's
`mg_arm64_syscall_entry`. The entry takes a frame of 848 bytes below that, on
the thread's own stack -- x0..x30 (x18 read, never written), the guest's sp,
NZCV, FPSR, FPCR and q0..q31 whole, since a function of the core's keeps only
the lower halves of v8..v15 -- and makes the call as the fault handler made it
(`mg_bionic_syscall`: the number in x8, the arguments in x0..x5, the svc's
place as the site, -errno in x0 and the guest's errno as it was; a signal's
handler that the call runs on the thread runs inside it, as inside the trap's
handler); then every register but x0 is as the kernel keeps them, and the
thread goes on after the svc. Where the guest's sp is on a stack of its own (a
goroutine's), the call is made on the thread's stack for system calls (256 KB,
slot 15 of its guest block), the TEB told it while it is used, as on x86_64.
The entry keeps the guest's sp and its way back on that call's frame, not in
the thread's block: a signal's handler that runs inside the call may make a
call of its own on the same thread. Where no island is in a branch's reach
(128 MB), or a thread has no stack for system calls (the piece then goes to a
UDF of its own), the call is the trap it was; the flag `trap-svc` makes every
site a trap that is not answered, as before. The loader says, for each
library: `ld: <library>: N system calls of its own led out to the core, M left
traps`.

**Stacks.** A Java thread's stack is at least 1 MB on the 64-bit processors,
ART's own default, and 160 KB on 32-bit ARM, where the phones' memory is why
it is small (`mg_dvm_art.c`). On Windows ARM64 a guest thread (pthread_create)
and a Java thread get 64 KB more than they ask for (`MG_STACK_FAULT_ROOM`): a
fault or a call left a trap at the bottom of a stack an app sized for its own
code still finds room there for Windows' exception frame and the core's
handler.

**What the reporter's machine is asked.** As each ARM64 library is loaded,
the instructions of its code that write x18 are counted and said, on every
host (a warning on Windows): `ld: <library>: N instructions write x18, the
first at +0x<offset>: ...`. Android's compilers keep x18 since Android 10;
Android 9's did not, and Android 9's own arm64 `libcrypto.so`, which the
Android root carried until it was built here (below), writes it in 772
instructions of ordinary C (X25519, AES, DES, MD5, BN, poly1305, the TLS
PRF), which every TLS connection of a Java app's runs through Conscrypt; none
of the libraries built here does. A thread that has run one has x18 that is
not its TEB until its next exception, or its next call into Windows, ends the
process. On Windows ARM64 alone, two things more, once each:

- a fault of guest code with less than 64 KB between its sp and the bottom of
  its thread's stack: `fault: thread <id> faulted at <library>+0x<offset>
  with <n> KB of its stack left below sp (<m> KB in all)`, once a thread;
- a thread stopped (the collector's `mg_thread_suspend`, a signal's
  `mg_thread_interrupt`) with x18 other than its TEB, recorded at its start:
  `x18: thread <id> was stopped at <library>+0x<offset> with x18 <value>, not
  its TEB <teb> (<n> such stops so far)`, once a pc. Nothing is said while a
  thread is stopped: the table is said once no thread is (the last
  `mg_thread_resume`, the end of an interruption). The pc names the code that
  wrote x18, or code after it.

### The guest's thread pointer in TPIDR_EL0, and code that uses x18

What Windows 10 Mobile 15254's kernel (`ntoskrnl.exe` of
15254.0.arm64fre.feature2, the Lumia 950 XL's; RVAs) does with the two
registers:

- **x18 is never the user's.** Every entry from user mode loads it with the
  processor's KPCR before anything is saved (`mrs x18, tpidr_el1; and x18,
  x18, #~0xfff`: the synchronous and IRQ vectors at 0x29C24 and 0x29C80, the
  system call's at 0x28940), and every return loads it with the thread's TEB
  (`ldr x18, [x18, #0x988]; ldr x18, [x18, #0xe8]`, KTHREAD.Teb: 0x2A184 and
  0x2A194, the system call's 0x28AB0 and 0x28AC0). A value of user code's own
  in x18 lasts until the thread's next interrupt, system call or exception.
  The context of a fault says nothing of it either: CONTEXT.X18 is the
  trap frame's slot, the KPCR there (the owner's patched kernel writes the
  TEB into it).
- **TPIDR_EL0 is each thread's own.** The context switch saves the old
  thread's to KTHREAD+0x218 (0x3B38C) and loads the next one's from there
  (0xFA7F8); neither the kernel otherwise nor 15254's ntdll reads or writes
  it.

So the guest's thread pointer is in TPIDR_EL0 now, as on Android: the host
tries the register once as the core starts (`mg_host_win32.c`,
`tpidr_kept`: a value written on this thread and another on a second thread
at once each stay across waits that switch threads; the log says `host:
TPIDR_EL0 keeps each thread's own value here`), gives it the guest's thread
pointer wherever it gives the TLS slot one (`mg_guest_tp_set`), and the
patcher leaves every `mrs` and `msr` of it as it is (`ld: <library>: N
accesses of TPIDR_EL0 left as Android has them`); a system call's piece reads
it with one `mrs`. The flag `tp-in-x18` keeps the slot through x18. The
system call entry makes x18 the thread's TEB for the call (slot 14 of the
guest's thread block holds it, `MG_TCB_HOST`, copied into the block of the
thread's stack for system calls) and gives the guest its own back after.

**Why: Unity 6's libunity.so.** Its code writes x18 in 2485 instructions
(Unity 6000.0.59f2, Muv-Luv Girls Garden X): 1997 in 412 functions the
unwind tables name and 487 in FMOD's code, which has no unwind tables
(libunity.so+0x184415c..0x18d5c4c), all in the third-party code at the end of
the library -- PhysX, Enlighten, NvCloth and FMOD (+0x14b0000..+0x18d6000);
Unity's own code writes it once. They are compiled code that took x18 as its
last scratch register: 408 of the 412 functions name every one of x9..x17
too, and FMOD's +0x185a4e8 walks a table of 0x38-byte entries with x18 as
its pointer (`mov x18, x13; ... ldr w1, [x18]; ... add x18, x18, #0x38`).
The 950 XL ran FMOD's +0x185a4e8 and then +0xc2a290, the check of FMOD's
results, whose stack guard was read through the patched `ldr x26, [x18,
#0x14b0]`: FMOD's own data, 0x29800000015, and the read of the guard at +0x28
faulted at 0x2980000003d (+0x185a618, the walk's return address, was on the
faulting thread's stack just above +0xc2af1c, the check's caller). The
fault's context said x18 was the TEB: the kernel had put it there.

Two things were left: such code's own value replaced by the TEB under it at
an interrupt, on 15254 (with the flag `no-virtual-x18`, the first time a
library that writes x18 is loaded, the loading thread watches a mark in x18
over 40 million turns of a loop and the warning says whether the kernel kept
it); and a call into the core or Windows made with such a value in x18, or an
exception taken with it, on any Windows. Both are mended now, below.

### A virtual x18

What was not mended -- such code's own value replaced by the TEB under it at
any interrupt, and a call into the core or Windows, or an exception, made with
its value in x18 -- is mended in user mode, with no change to the kernel: no
instruction of such code touches the real x18 any more
(`arm64/mg_x18_arm64.c`). As a library the walk finds writing x18 is loaded
(the line above), every instruction of its code that reads or writes x18 is
replaced, one word for one, by a branch to a piece of its island that does the
same with another register standing in for x18 -- loaded from a word of the
guest's thread block where the instruction reads x18, stored back there where
it writes it -- and branches back. The word is slot 13 of the block
(`MG_TCB_X18`), reached through TPIDR_EL0 (the TEB's slot through x18 with the
flag `tp-in-x18`, the host's TLS under Linux): the virtual x18. The piece keeps
the register it takes on the stack, below the old sp only once sp is below it
(`str x16, [sp, #-16]!`: Windows lays an exception's records below sp, the
core's demand faults among them), and changes no flag the instruction does not:

        str   x16, [sp, #-16]!          ; ldr w1, [x18, #4], FMOD's walk
        mrs   x16, tpidr_el0
        ldr   x16, [x16, #104]          ; the virtual x18
        ldr   w1, [x16, #4]
        ldr   x16, [sp], #16
        b     <the site + 4>

So the real x18 is the TEB throughout, as Windows wants it: an interrupt, a
system call, an exception, a call into the core or Windows find it so, on any
Windows ARM64. A branch into the middle of what is rewritten lands on an
instruction that is a branch of its own.

The forms (`a64_decode` says which fields of an instruction are general
registers, read or written, and where 31 is sp there -- ARMv8.0 to 8.4):

- **One instruction renamed**: data processing with x18 as a source or the
  destination (mov, movk, add and sub shifted and extended, logic,
  cmp/cmn/tst, the csel family, madd and its kin, bitfields, extr, rbit, clz),
  loads and stores with x18 as the base (offsets, pre- and post-index, a
  register offset) or as the register moved (ldr, str, ldp, stp, w18,
  ldrsw, ldrsh, LSE's atomics and cas, ldar, stlr), moves between x18 and the
  vector registers (fmov, ins, dup, umov, smov, scvtf, fcvtzs with and without
  fixed point), mrs and msr. One that only reads x18 takes one register, one
  that writes it a second for the thread block. With sp among its operands: a
  load or store at an offset that does not reach below sp gets 16 more on it
  (sp is 16 lower in the piece), `add x18, sp, #n` is followed by `add x16,
  x16, #16`, and anything else names a third register holding the old sp in
  sp's place, a writeback to sp becoming a fixed add once the registers are
  back (the piece's registers below whatever the instruction reaches below the
  old sp). x18 written into sp is not rewritten (no compiled code does it).
- **Runs**: a site and its neighbours up to the last site among the next 16
  words, where nothing between is a branch, names sp, reads the pc or is
  otherwise not to be moved, and two registers are left that none of them
  names, are one piece: x18 loaded once and stored once, the instructions
  between copied as they are. The run's first site branches to it; every other
  site keeps a piece of its own, for a branch into the middle.
- **cbz, cbnz, tbz, tbnz** of x18: the test on the stand-in, and a way back for
  each outcome.
- **adr, adrp, ldr of a literal** into x18: the address, or the literal, from the
  island by adrp and add (the island is as far from the code in every copy of
  the library, and both are page-aligned alike: what the copies share stays
  the same, `ld/mg_ld_text.c`).
- **blr x18**: x16 given the slot's value and x30 the site's own way back (adrp,
  add), then `br x16`: x16 is free at a call, AAPCS64's veneers may take it.
- **br x18** of a jump table, as clang makes the dispatch (`ldrsw x18, [xB, xI,
  lsl #2]; add x18, x18, xB; br x18`, or with the table's address in x18 itself
  and the entry loaded elsewhere, `ldrsw xT, [x18, xI, lsl #2]; add x18, xT,
  x18`, as FreeType's switches in Minecraft's libminecraftpe.so have it; the
  table found by xB's adrp and add, or
  the adr lld relaxes them into, its length by the `cmp wI, #n` before): the
  piece takes the lowest target from the slot's value and compares the rest by
  subtraction and cbz -- no flags -- to a branch to each. A value none of them
  is, any other br x18 and ret x18 go to `udf #0xa7`, where the fault handler
  sends the thread to the slot's value, every register as it was
  (`mg_patch_x18_fault`): correct, and slow.
- **An exclusive sequence** that names x18 (`ld[a]xr ... st[l]xr`, and the cbnz
  that tries again): one piece, x18 loaded before the exclusive load and
  stored after the store, its branches within it kept within it and those out
  of it each through a piece of its own that stores x18 -- nothing writes
  memory between the exclusive load and the store, which could clear the
  monitor and loop for ever. Its head, the exclusive load, becomes the branch.

**Which words are code.** The walk's own (the executable sections, less what
mapping symbols mark as data); where the library has unwind tables
(.eh_frame_hdr), a word in a function they name, each function's extent read
from its FDE only when a site near it asks; a word between two of them only
where the whole stretch between reads as instructions -- no word of the
encodings no ARMv8.0 instruction has (op0 0000 to 0011, which zeros, small
numbers and text are full of). The rest is left as it is and said ("in
doubt").

**A signal's handler** that runs on the thread finds the slot as the code it
interrupted left it, and the slot is put back after it (`mg_libc_misc.c`,
call_handler), as the kernel keeps a register across a handler.

**Where.** Libraries the walk finds writing x18, on Windows ARM64 by default;
the flag `no-virtual-x18` leaves them as they are (and the warning above, with
what the kernel did to a mark in x18); elsewhere the flag `virtual-x18` makes
it (the tests turn it on themselves). One line a library: `ld: <library>: x18
made a word of the thread's block, a virtual x18: N instructions rewritten (R
read it alone, W write it; O of them outside the unwind tables' functions, in S
stretches that read as code), Q exclusive sequences whole, J jump tables, T
branches by trap, U leading a run of neighbours made one piece (...); K KB of
island, M ms; L left as they are (...); D in doubt (...)`.

**libunity.so** (Unity 6000.0.59f2) names x18 in 5492 instructions -- every
one llvm-objdump finds -- 3006 that only read it and 2486 that write it (the
walk's count says 2485: it misses `fcvtzs w18, s16, #15`, a conversion to
fixed point, at +0x189b394). 4417 are in functions of its unwind tables; 1073
in FMOD's 583 KB without them (+0x184415c..0x18d5c4c, whose 149180 words all
read as code, as LLVM's disassembler reads them too) and 2 in LLVM libunwind's
`__unw_getcontext` and `__libunwind_Registers_arm64_jumpto` at the end of its
`.text` (`stp x18, x19, [x0, #0x90]`, `ldp x18, x19, [x0, #0x90]`: the
context saved and put back is the virtual x18 then): none in doubt, none
left. 5300 are renamed where they stand (168 of them with sp, every one by
the offset or the add of 16, none needing a third register), 65 cbz or cbnz
and 82 tbz or tbnz, 43 adrp, and 2 br x18 -- FMOD's UTF-8 decoder's two jump
tables (+0x18bc784 and +0x18bc800, 21 and 4 entries to 5 and 4 targets),
both recognised: no trap. None of its 2214 exclusive loads and stores is in a
sequence that names x18. 4366 of its sites have another within 16 words of
straight-line code: 2822 sites lead a run. 228 KB of island (155 KB without
the runs). libil2cpp.so and libc++_shared.so write x18 once each, in the same
libunwind's two functions: 2 sites each.

**Checked against the file, site by site** (`tools/x18-verify.py`): `mg_tests
--load` with `MG_TESTS_LOAD_VIRTUAL_X18=1 MG_TESTS_LOAD_NO_INIT=1
MG_TESTS_LOAD_CODE_DUMP=<prefix>` under qemu-aarch64 writes the library as
the loader left it (its image, a shared text's pages filled as they are read,
its islands); the script checks that every word capstone reads as naming x18
or w18 was changed, that every changed word is a branch into an island,
`udf #0xa7` or the walk's own patch, and runs each piece under unicorn from
its site against the file's code from the same random registers, flags,
vectors and memory -- registers, flags, vectors, memory at and above sp and x18
(the slot) must come out the same, the real x18 untouched; br, blr and ret x18
with each target the piece names and one it does not. Minecraft 1.14.60's
libminecraftpe.so names x18 in 19518 instructions, 13328 of them in 10
stretches without unwind tables that its symbols say are code (its input --
Multitouch, InputDeviceMapper, the input mappings -- OpenSSL, cohtml, leveldb,
FreeType): all 19518 pieces and its 11118 runs come out as the file's code
does, as do libfmod.so's 547 and libc++_shared.so's 45 (two minutes). Its
FreeType's two switches with the table's address in x18 trapped at every turn
until the form above was recognised.

**Under qemu-aarch64** (`core/tests/guest/t_x18.c`; `core/tests/mg_tests.c`,
test_virtual_x18): code that uses x18 in every form above, loaded with x18
made virtual (libt_x18.so: 215 sites, 2 exclusive sequences, a jump table, 2
traps, 140 runs) and without (libt_x18_plain.so, never run on Windows), while
the tests' host gives x18 junk at a timer's signal (SIGPROF every 100 us of the
process's time: `mg_tests_x18_clobber`, `MG_TESTS_X18_CLOBBER=<us>` for any
mode of mg_tests), as Windows' interrupts put the TEB there. The rewritten copy
gives every word the plain one gives untouched (the forms' 128, every
register of a function that has no other but x18 to work with, a jump
table's targets, the traps, blr x18 and ret x18, a branch into the middle, a
signal's handler that writes x18 inside a system call, compare and swap and
four threads adding by an exclusive sequence -- whose island holds no store
between the exclusive load and store) and the core called by blr x18 finds
x18 as it was -- 280 calls and a spin of 30 million turns with x18 clobbered
some 120 times, none wrong; the plain copy's spin, clobbered 7 or 8 times,
goes wrong, as it must. Muv-Luv Girls Garden X
in the Java driver, x18 made virtual and clobbered every 200 us: as far as
untouched in five minutes (docs/STATUS.md); not rewritten and clobbered it got
as far too, as qemu gives a signal only between its blocks of translated code
and the core never reads x18 here -- on Windows a call into the core with
FMOD's value in x18 ends the thread.

**The cost.** At the game's menu, under qemu, the process took 1.240 cores
rewritten and clobbered, 1.243 untouched: FMOD's audio thread stays under a
hundredth of a core either way. FMOD's walk through a table by x18 (three sites
in a loop of seven instructions, the worst case: t_x18_walk) took 22 ms for
1.28 million entries rewritten, 2 ms not -- under qemu every branch between the
code's page and the island's is a lookup of translated code, which a processor
has no counterpart of; llvm-mca's model of a Cortex-A57 gives the loop 3 cycles
a turn as it was, 7 to 16 with the run's piece (the bound depends on whether
the load of the slot waits for the store before it) and 16 to 31 with a piece
for each instruction. The walk that finds the sites is the loader's own, one
more test of four fields a word: libunity.so's took 124 ms under qemu, its
rewriting included.

### arm64's libcrypto.so and libssl.so, built

The Android root's other natives are built with the NDK
(`tools/android9-natives.sh`), whose clang keeps off x18; BoringSSL's two
libraries were Android 9's own prebuilt copies (the VNDK snapshot's), for
every ABI. Android 9's arm64 `libcrypto.so` writes x18 in 772 instructions
(above), and every Java app's TLS runs through it -- a likely end of Telegram,
Spotify and Via on GitHub issue 4's machine. So for arm64-v8a both are built
from Android 9's own sources at the same tag (`external/boringssl`, which
`tools/android9-sources.sh` fetches: `src/crypto`, `src/ssl`,
`src/third_party/fiat`, `err_data.c`, the aarch64 assembly, `Android.bp` and
`sources.bp`), as the rest is built: the NDK's clang at API 28, `-ffixed-x18`,
emulated TLS, libc++ static and hidden in libssl, and the modules' own flags
as Soong reads them (`tools/android9-natives/bp.py`: `-DOPENSSL_SMALL`,
`-fvisibility=hidden`, `-std=c99`, the assembly's `-march=armv8-a+crypto`).
armeabi-v7a, x86_64 and x86 keep Android's copies: x18 is ARM64's alone.

**The assembly is kept.** None of BoringSSL's seven aarch64 files (ChaCha20;
AES, GHASH, SHA-1, SHA-256, SHA-512 with ARMv8's crypto instructions and
without; Montgomery multiplication) names x18: OpenSSL's perlasm leaves it to
the platform. What of it runs is `getauxval(AT_HWCAP)`'s to say, and the core
says fp and asimd, nothing of ARMv8's crypto instructions (`mg_libc_misc.c`),
so AES and GHASH are BoringSSL's C and SHA its integer assembly -- as with
Android's copy; telling apps of the crypto instructions a Windows on ARM
processor has would make TLS faster, and is not done here.

**They stand in for Android's**, held against its arm64 copies (`abidiff.py
replaces`): the same SONAME and DT_NEEDED (libc, libm, libdl; libcrypto first
for libssl); every name Android's export but six that their link put there --
GNU ld's `__bss_start`, `_edata`, `_end`, and in libcrypto libgcc's
`__udivti3`, `__umodti3`, `__clz_tab`, exported with it -- and no other (2144
of 2150, 483 of 486); the same imports but for FORTIFY's checked and plain
forms of one call (`read` and `__read_chk`, `write`, `vsnprintf` and
`__vsnprintf_chk`; libssl's 345 are Android's 345). libjavacore, libopenjdk
and libjavacrypto are linked against them with `--no-undefined`. No
instruction of either names x18; for arm64 that check is fatal again.

**Data among the code.** BoringSSL's assembly keeps its constants and banners
in `.text` (ChaCha20's "expand 32-byte k", SHA-256's and SHA-512's tables,
"CRYPTOGAMS by ..."), and eight of those words read as writes of x18 to the
loader's count, which goes through the code a word at a time: it would have
said 8 for `libcrypto.so`, where it said 772. The AArch64 ELF ABI marks data
among code with mapping symbols (`$d` where data starts, `$x` where code
does), and the assembler writes them: where a library has a symbol table the
loader reads them (`mg_ld.c`'s `read_data_spans`, a table of up to 4 MB) and
leaves those words out of the count; `libcrypto.so` keeps its symbol table for
that (its strip is `--strip-debug`: 1.40 MB in place of 1.16), and
`tools/android9-natives/x18.py`, the loader's count done on the file, holds
every arm64 library the script ships to none. (The count is still a word at a
time in a stripped library: an app's own with such data says it.)

The only other code in the arm64 root not built here is Android's System
WebView (`tools/webview-fetch.sh`, Chromium's prebuilt), whose
`libwebviewchromium.so` counts 3: two banners of its own BoringSSL's assembly
("Montgomery Multiplication for ARMv8", "GHASH for ARMv8": data, the library
stripped), and `ldp x18, x19, [x0, #0x90]` in LLVM libunwind's
`__libunwind_Registers_arm64_jumpto`, which restores a context its own thread
saved (x18 then gets back the thread's own value). The other three roots hold
no ARM64 code.

### ARM64's cache type and cache maintenance

Linux lets user code read CTR_EL0, the cache's type (`SCTLR_EL1.UCT`), and
make cache maintenance by address (`UCI`: `DC CVAU`, `DC CIVAC`, `IC IVAU`);
code that makes code reads the one for the line sizes the other steps by. The
WebView's V8 does at every flush of what it compiled
(`CpuFeatures::FlushICache`: `mrs x8, ctr_el0`, `DC CIVAC` over the data
cache's lines, `IC IVAU` over the instruction cache's), compiler-rt's
`__clear_cache` once. Windows refuses the read in user mode -- an illegal
instruction (0xC000001D) -- and 0.1.0.673's Telegram ended as its reCAPTCHA's
page started on a Snapdragon X Elite (GitHub issue 4: `libwebviewchromium.so
+0x3cf9460`, V8's `mrs x8, ctr_el0`). Google Play services' DroidGuard ended
every start of its VM with an illegal instruction too (`libd89AE7BF53CAA.so
+0x33870`, right after a call returned there); its library comes from Google at
run time and was not at hand, so whether that is a read of CTR_EL0 -- likely,
as code that unpacks code flushes it -- is not known here.

The loader makes each `mrs xN, ctr_el0` of a library's code a branch to a
piece of its island that puts `MG_ARM64_CTR_EL0` in xN (`movz`, `movk`) and
comes back (`arm64/mg_patch_arm64.c`; `ld: <library>: N reads of CTR_EL0
... made an ARMv8 core's value`). The value is 0x8444C004: 64-byte lines of
both caches, as every ARMv8 core Windows runs on has (a step smaller than the
real line would only make more of the maintenance), neither cache coherent of
itself (IDC, DIC clear), so the maintenance is made by address as on a phone.
Whether Windows lets user code make it is not known here (no ARM64 Windows
machine; Windows' own code calls `FlushInstructionCache`, which V8 and
compiler-rt do on Windows too). Where it does not, and for a read of CTR_EL0
in code made at run time, the fault handler does what the instruction would
(`mg_patch_sys_fault`, said once of each kind: `arm64: ... is refused by
Windows in user mode ...: done here`): the read gives the same value, a data
cache's clean is nothing to do (no device reads the memory past the caches,
and the invalidation that follows it is made whole), and `IC IVAU` is
`FlushInstructionCache` over the line, which cleans the data cache's lines of
it first. `DC ZVA` zeroes memory and is not among them: `DCZID_EL0`, which
user code reads anywhere, says whether it may be used. The test library
`libt_svc.so` reads CTR_EL0 three ways and makes V8's flush itself
(`t_svc64_ctr`, `t_svc64_flush`); `mg_tests` checks the reads made constant
and what the fault handler does for each instruction it answers.

### Where the two sides meet on x86

Android's x86 ABI aligns a 64-bit field at 4 bytes, MSVC's x86 at 8:
`mg_host.h`'s and `megler.h`'s structures are packed to 4 on both sides. And
the stack is 16-aligned for Android's code, 4 for Windows': what Windows calls
of the core realigns it (`MG_HOSTCB`, `MEGLER_API`).

What the core needs of the processor's ABI that Windows does not give is
taken care of at compile time:

- **Thread-local variables** are emulated (`-femulated-tls`): no ELF TLS, whose
  thread pointer (`%fs`, `TPIDR_EL0`) Windows does not keep for code of
  Android's. The bridge keeps them in fiber-local storage, freed when a thread
  ends.
- **Stack probes.** Windows hands out a thread's stack a page at a time,
  through a guard page; code built for Android moves the stack pointer by any
  amount (ARCHITECTURE.md, "a thread's stack"). The core's ELF is compiled with
  `-fstack-clash-protection`, which touches each page of a large frame in
  turn, as Windows' own code does.
- **No stack protector**: its canary is read through `%fs` (or `%gs` on x86).
- **x18** on ARM64 holds the TEB: the core is compiled `-ffixed-x18`.

The phone's build, MSVC's x64 build of the tests and the Linux builds see
none of this: the macros are empty there, `MG_CORE_ELF` and `MG_ELF_HOST` are
not defined, and the new files compile to nothing.

## OpenGL ES

**ANGLE** is the phone's, gecko-w10m's (with Megler's patches, `angle/`),
built for the processor from the sources and the object directory of
gecko-w10m on this PC: `python tools/build-angle.py --arch x64|x86|arm64`
compiles every object its build linked `libGLESv2.dll` and `libEGL.dll` from,
with the flags it used, for that processor and without Gecko -- no
`mozilla-config.h`, no mozglue allocator, the C runtime linked in, Megler's
zlib -- into `build/angle/<arch>/dist`. Still for an app container
(`ANGLE_ENABLE_WINDOWS_UWP`). The two DLLs import the system's alone
(`d3d11`, `dxgi`, `d3dcompiler_47`); `tools/build-appx.sh` stages them beside
Megler.exe, and the shell looks for those two (`shell/Platform.cpp`).

**Its functions are of Windows' convention**: the Khronos headers'
`KHRONOS_APIENTRY` is `__stdcall` on Windows, so on x86 an ANGLE function takes
its arguments off the stack itself, where Android's cdecl leaves them to the
caller; on x86_64 it is Microsoft's x64 convention. Guest code and the core
call with Android's. So on those two every function of ANGLE's is given as an
**adapter** (`ndk/mg_gl_adapters.c`): a function of the guest's convention
that calls ANGLE's, typed `MG_GLAPI`. `tools/gl-adapters.py` writes one for
each of the 1177 entry points of the NDK's headers and the 180 more of ANGLE's
own, those of its own extensions among them (`mg_gl_adapters.inc`);
`mg_egl.c`'s `angle()`, where every ANGLE function is found -- for guest
imports and `dlsym`, `eglGetProcAddress`, the core's own calls and the Java
natives -- gives the adapter, so nothing gets ANGLE's own. The seven functions
that take a function of the caller's (debug callbacks, `EGL_ANDROID_blob_cache`)
are written by hand: ANGLE is given a function of the adapters' own, of
Windows' convention (`MG_GLCB`, `MG_HOSTCB`), which calls the caller's.
`eglGetProcAddress` is the core's; a name in no header has no adapter and is
"no such function". ARM64's conventions are one for calls that are not
variadic, and none of these is: ANGLE's functions are given as they are. The
float adapters of 32-bit ARM's softfp are that processor's alone.

The tests' stand-ins for ANGLE are of its convention too (`MG_GLAPI`), so the
adapters are what the GL tests go through on x86_64 and x86; on x86 the
stand-in's functions that do nothing come in one size of arguments each, as
`__stdcall` functions must.

**Calls take turns** on the desktop as on the phone (`mg_egl.c`,
"turns"): ANGLE serves all the contexts of a display with one state manager,
so once two threads have contexts of one display current, every EGL and GLES
call holds that display's lock and makes its thread's context current again
when another thread's was last. The thunks that take the turn are machine code
made at run time, one body for each processor and an entry per function: the
function is called with the caller's stack as it was (on x86 and x86_64 the
body takes the caller's return address and puts its own in its place; on
ARM64 it calls with the caller's stack pointer, as 32-bit ARM's does), the
argument and result registers kept around `turn_enter` and `turn_leave`.
Without them, Chromium's threads drew in the WebView's display at once and
ANGLE ended in `glDrawArrays`, marking a freed framebuffer's attachments.

**The WebView** is Android's System WebView of the processor
(`tools/webview-fetch.sh x86_64|x86|arm64-v8a`: the phone's release, Chromium
128, built for that processor, from the same AOSP commit), drawn through the
draw functor on the graphics processor as on the phone. Its PartitionAlloc
reserves pools of 16 GB with no access; mappings of 4 GB and more are the
app's like any other since `MG_ALIGN_UP` keeps a 64-bit size's upper half.

## Java's bytecode

The Dalvik runtime's JIT ([JIT.md](JIT.md)) compiles what is hot of an app's bytecode on each desktop processor as on
the phone: A64 on ARM64, following AAPCS64 and never touching x18, Windows' TEB there; x86-64 and x86 under the core's
own conventions (System V's, i386's cdecl), with SSE2, never naming fs or gs, the TEB on x86 and x64. There a call from
compiled code of a method whose body runs interpreted costs more than the interpreter's own call, and a loop made mostly
of such calls is left to the interpreter (JIT.md). Its code goes on pages of the host's (VirtualProtect, with the RWX
probe's answer), which FlushInstructionCache makes runnable. x64 and x86 are proven here, natively: the desktop suites
with every loop compiled and with the JIT off. A64 is proven under qemu-aarch64; on an ARM64 machine it is built (the
package) and not yet run.

## Google's apps

A desktop package brings Google Play services, Google Play Store, Google
Services Framework and microG as the phone's does (`tools/build-appx.sh
<arch> --java --bitgapps ZIP --gms APK --play-store APK --microg APK`), and the
shell offers them the same way: the library lists Google Play services and
Play Store, the first start asks whether Google Play is wanted and installs
both as apps of their own, and microG is published for the apps set to it.
What differs:

- **Google Play services of the processor**: Google's variant for it
  (APKMirror's `x86 + x86_64` for x64, `x86` for x86, `arm64-v8a +
  armeabi-v7a` for ARM64; [PER-APP-PACKAGES.md](PER-APP-PACKAGES.md), "Google's
  APKs for each processor"). `tools/bitgapps-check.py` refuses an APK whose
  native code is not wholly the package's processor's. The x86 builds Google
  makes are for Android 7 and later (or 12), which deflate their DEX files:
  each app inflates them once into its `dex` folder (103 MB).
- **The WebView**: Google's sign-in is Google Play services' MinuteMaid, a web
  page in a WebView, so the package's Android root must have the processor's
  (`tools/webview-fetch.sh <abi>` before building); `build-appx.sh` refuses
  Google's apps without it. Released desktop packages had none -- `build/webview`
  held 32-bit ARM's alone -- and Play Store's Sign In came back at once ("this
  phone's Android root has no WebView package").
- **The certificate of the apps' packages**: desktop Windows installs Google
  Play services' and Play Store's packages only once `LocalState\signing\
  MeglerApps.cer` is trusted for the machine (0x800b0109 until then), which an
  administrator does once (`Import-Certificate ... Cert:\LocalMachine\
  TrustedPeople`). Windows opens no certificate an app hands it, so an app's
  page offers **Copy the Command** (that command, for PowerShell run as
  administrator) and **Show the Certificate** (its folder in File Explorer,
  where it opens with Install Certificate); Google Play's installs wait for the
  user meanwhile, and the Library says so. A test identity (MeglerTest) has a
  certificate of its own.

## The window

Megler's window on a PC opens phone-shaped (400 x 760) and is the user's to
resize, maximize or put in full screen; the running app's surface follows it,
as an Android app's window follows a freeform window on a Chromebook or in
Samsung DeX (`ui/PlayerScreen.cpp`, docs/JAVA.md "The screen resized and
turned").

- **Resizing.** The surface follows the window once its size has held for a
  poll of the player (250 to 500 ms): while it is dragged the app's last
  picture is scaled into the window, undistorted, and touches map onto it;
  then the app is told the new size (`megler_set_surface`). A Java app keeps
  its density, as Android keeps a window's density when it is resized, so its
  layout gets more room rather than larger text, and it has Android's
  configuration change: an activity is relaunched only for a change of
  orientation, or of a size its resources are made for (`w600dp`,
  `sw720dp`...), else its views are laid out again where they are. A window
  moved to a screen of another scale gives the app that screen's density.
- **A game's surface** is the window's pixels within the Render Size setting
  (the render cap, 1280 by default), however large the window grows: the
  swap chain scales it up to the window. Its window is made again at the new
  size (docs/ARCHITECTURE.md, "Graphics").
- **An app that asks for an orientation.** Its window is turned when it is
  not of that shape -- as wide as it was tall and as tall as it was wide
  (`ApplicationView::TryResizeView`), as Chrome OS opens and turns an Android
  app's window -- once for each wish the app has, never a window in full
  screen. A window that is not turned, or that the user makes the other shape
  again, gives the app a surface of its shape in its middle -- the window's
  proportions turned the other way, as tall as the window for an app that
  asks for portrait, as wide for one that asks for landscape -- letterboxed in
  black, as Android shows such an app on a large screen. A game, which asks
  for landscape, so opens in a landscape window.
- **The rotation** an app is told is the display's own (`Display.getRotation`,
  0 on a PC's monitor); a tablet turned turns the window too, the ways the app
  allows (`AutoRotationPreferences`).
- **An Xbox** has the whole television, which never changes size: an app
  that asks for portrait gets the strip in the middle, and nothing else is
  turned. The flag `as-xbox` has a PC's Megler take those ways (its window
  opened at 960 by 540 and never turned; docs/XBOX.md). **Windows RT**'s tablets are desktop Windows: the same as a PC's,
  with the tablet's turning as above.

## Proven

On this PC (x64, Windows 11 26300), 2026-11-05 and 06:

- `tools/build-desktop.sh x64 tests`, the core in `megler-core.so` loaded into
  a Windows x64 process, with the x86_64 guest test libraries: 5371 checks, 0
  failed (now and then one under load: the herd test's timing check of a few
  milliseconds). The GL tests go through the adapters to stand-ins of ANGLE's
  convention, floats and all. ELF64 with RELA, APS2 and RELR relocations,
  IFUNC, 90 patched thread-pointer and canary reads in one library,
  initial-exec and global-dynamic thread-local variables, PLT calls, JNI with
  every kind of argument, threads, a thread interrupted twenty times where it
  was, setjmp, system calls by number, the vDSO, an app from its APK through
  NativeActivity; and an app's own `syscall` led out to the core in six places
  of the seven t_raw_syscall has (the seventh, with a jump into it, left):
  every register but rax, the flags with DF set, xmm0, xmm15, ymm1's upper
  half and the red zone as they were, six arguments, a stack of the caller's
  own, four threads at once. And its accesses of `%fs` through a register, 19
  of t_fs_access's 20 led out to pieces (the 20th, a jump to it and nothing to
  move around it, left): Go's forms -- its reload of g, its stores, rt0_go's --
  and C's initial-exec ones through the GOT, an index too, on two threads; the
  flags, every register the access does not write and the red zone as they
  were; and a thread interrupted two hundred times in the middle of them by a
  handler that makes them too (with the patcher's word not kept across an
  interruption, its registers came back changed: t_fs_access 32, on Linux as
  well; with a thread sent on from inside NtContinue, on Windows alone: 37 of
  7200 calls of `mg_tests --load` with 8 processes at once, and 0 of 7200
  since it is not). And a goroutine's stack in a heap of a library of Go's
  (libt_go.so), given back by number as Go's runtime gives it back and run on
  again with a 64 KB frame written bottom first: committed still, zero, not a
  page taken back (without that, the process ended there). And a thread that
  some 10,000 signals a run keep sending back through NtContinue, stopped
  20000 times as the collector stops one (test_stop_signalled): its own
  registers at every stop in its loop -- 0 of 190,544 in twelve runs, where
  the same build with the look at its context switched off gave 980 of
  189,534 rbx, rsi and rdi of NtContinue's caller. And a thread stopped 200
  times as the collector stops one while the handler of a signal sent to it
  waits, spinning in guest code or in sigsuspend (test_stop_in_handler):
  every register the signal found it with among what the collector takes,
  at every stop -- 0 of 3200 stops short in four runs, where the same build
  with the interrupted code's registers left out of the stop gave 3200 of
  3200 without rax, rcx, rdx and r8-r11 (rbx, rbp, rsi, rdi and r12-r15 were
  on the stack, saved by the functions the handler runs in).
- `tools/build-desktop.sh x86 tests` (through WOW64): 5362 checks, 0 failed
  (now and then 1 under load: the same timing check), the GL tests through
  `__stdcall` stand-ins; the signalled thread stopped as the collector stops
  one had its own registers with no look at its context (0 of some 26,000
  stops in its loop); a thread stopped while its signal's handler waits, 0
  of 3200 stops short, where 3200 of 3200 lacked eax, ecx and edx with the
  interrupted code's registers left out.
- The registers a function keeps for its caller, kept across signals on
  every ABI (t_signal_regs: a thread spinning with a mark in each, Android's
  and Windows' both, sent 300 signals, each some microseconds after its
  handler ran for the one before, so that the next finds it on its way back
  from the landing): none came back changed on x64, x86, Linux x86_64, ARM
  (Thumb-2 and ARM mode, qemu-arm) and ARM64 (qemu-aarch64) -- 5339, 5330,
  5337, 5451 and 5328 checks with it. With x64's check of a thread stopped in
  the kernel skipped, 344 of 2000 `mg_tests --load` calls with 8 processes at
  once had rbx 0 and rsi and rdi addresses on the thread's stack, from 442
  threads sent on from inside NtContinue; 0 of 2000 with it, 492 left there.
- A library of Go's: a c-shared one for android/amd64 that Go 1.27.1 made
  here (with the NDK's clang for cgo; not in the repository), loaded by
  `mg_tests --load` on x64 and on WSL's Linux: its 468 accesses of `%fs`
  through a register and its 40 system calls all led out, its runtime started
  on a thread of its own (runtime.main ran, tls_g 16, the vDSO taken), and its
  exports called from the loading thread (`MG_TESTS_LOAD_CALL`: cgocallback,
  needm) -- 1000 goroutines allocating and sending, the collector run, the
  sums right: 20 of 20 runs on both, and 20 of 20 of five such rounds with
  `debug.FreeOSMemory()` between them, which put each round's goroutines on
  pages given back (and 3 of 3 runs again on x64 with everything merged).
  Before, none of 10 of those ended well on either: the process ended at a
  goroutine's first write, `movb $0,0x17(%rsp)` after `sub $0x10038,%rsp` (a
  second-chance access violation on Windows, exit 139 on Linux).
- `tools/build-tests.sh win` (MSVC's x64 build of the tests): 5023 checks, 0
  failed, and 5087 on Android's libcore, 0 failed; `tools/build-tests.sh
  linux64` (x86_64 on WSL's Linux): 5369 checks, 0 failed, and 5453 on
  Android's libcore, 0 failed, the registers a signal found a thread with on
  its stack while the handler waits, an app's own `syscall` and accesses of
  `%fs` through a register led out there too, and a goroutine's first touch
  of its own stack's page that libc's madvise gave back repaired on the
  handler's stack of its own (its bundle tests, which expect 32-bit ARM's
  split kept, fail there where the test app's bundles are built: an x86_64
  build keeps the processor's own); `tools/abi-check.py`: 0 differences on all
  four ABIs; the phone's core compiles for ARM32 with MSVC, and its tests
  under qemu-arm (`tools/build-tests.sh arm`) give 5463 checks, 0 failed: the
  signalled thread stopped as the collector stops one had its own r0-r12 and
  lr at every stop in its loop, Thumb-2 and ARM (0 of 65,659 in the four
  libraries' runs on libcore and without), where a host that reported r4 and
  lr changed at every 97th stop failed it (165 of 16,273 stops in the loop,
  and 165 of 16,202).
- `tools/build-tests.sh arm64`: ARM64's core and tests as one static program
  of the NDK's bionic, under qemu-aarch64 in WSL with the POSIX host: 5627
  checks, 0 failed, and 5779 checks, 0 failed on Android's libcore with
  arm64-v8a's natives, BoringSSL's two built here among them (2026-11-08,
  branch boringssl-arm64; 5776 before, on Android 9's own libcrypto and
  libssl): conscrypt's digests, HMAC, AES-CBC and AES-GCM, and `lib_tls`'s
  TLS 1.2 handshake on loopback over x25519, and the root's nine libraries
  writing x18 nowhere (the release 0.1.0.671's root fails that check with
  libcrypto's 772). ELF64, the
  patched TPIDR_EL0 reads (through the island there, bionic's own thread
  pointer being the host's), TLS descriptors, svc led out to the core
  (libt_svc.so, t_svc.c: 1310 calls through its three pieces; results, -errno
  and the guest's errno kept; x1..x30, the flags, FPSR, FPCR and q0..q31
  whole as they were; rt_sigprocmask by svc letting a held signal through,
  its handler's own call by svc inside it; 500 calls on goroutines' stacks of
  two kilobytes with no memory below, made on the threads' stacks for system
  calls, nothing written below sp but the piece's 16 bytes; the piece's trap
  where a thread has no stack for system calls; trap-svc's traps -- and an
  entry that changed x13 on its way out was caught, 113 from the two tests
  that keep registers, and one that took its way back from the thread's
  block after the call, as x86_64's and ARM32's entries do, went back from
  the call the handler's call was made inside to that call's place and
  ended at the mark in x30), the writes of x18 the loader counts (ten of
  ten kinds in t_svc64_x18_writer and not the two words of data after it,
  none in clang's code for Android, 772 in Android 9's arm64 libcrypto.so
  loaded by `mg_tests --load` and none in the one built here, whose
  SHA-256, AES-128 and BN_mul give the same answers), AAPCS64's
  native calls, faults; the signalled
  thread's own x0-x28 (but x18), fp and lr at every stop in its loop (0 of
  63,814), and a failure where the host reported x19 and lr changed at every
  97th stop (160 of 16,044). (A run of the tests once hung in t_threads, every
  thread asleep on a futex: a lost wakeup in `mg_pthread.c`'s mutex_acquire,
  shared code; fixed since, and t_mutex_stress checks it.)
- The x64 and x86 packages (`tools/build-appx.sh x64 --java --auto java`),
  registered from their stage folder in developer mode and started: the core
  loads, "megler core on win32-x64"; Android 9's libcore runs its natives
  through the runtime's tests (the x86 package's Self-test: 2437 checks, 3
  failed, none of them the port's); and the Java test app hello.apk starts,
  draws (its first picture after 3.8 s on x64, 0.8 s on x86, through Direct2D
  and Direct3D 11.1), counts presses of its button and goes through onPause,
  onStop and onDestroy on Back, status 0.
- OpenGL ES, in the x64 and x86 packages with ANGLE in them
  (`--java --auto probe,play` and the flag `app-gl`): ANGLE's display made
  through the adapters -- Direct3D 11, EGL 1.5, feature level 12_1, OpenGL ES
  3.0 on the PC's GeForce -- and the Java test app gl.apk drawing as on the
  phone: a GLSurfaceView's shader triangle with a view over it, a SurfaceView
  cleared with EGL10 and GL10 in a 565 configuration, an EGL14 pbuffer read
  back, 30 frames in about half a second, when-dirty rendering, a queued
  event, a fixed size; ANGLE's program cache on.
- ARM64 builds -- the core's ELF, the tests' program, ANGLE, the package; on
  Windows it is not run: there is no ARM64 machine here.
- The APKs of a Downloads folder, 2026-11-06: each started for 30 seconds in
  a test package of its own (one Megler process an app, its first pictures
  taken), on x64 the 144 that have x86-64 code or none, on x86 the 153
  that have x86 code or none. On the last builds (x64 923, x86 924, made from
  apk-fixes 0415d152; what came after it changes tests and documents alone):
  on x64 135 started, of which 124 still ran after their 30 seconds, 5 ended
  themselves with status 0 as they do on a phone (a sound recorder,
  ACBridge's System.exit, Accuweather's widget app, the two test videos), 4
  were closed by a Back from outside the test, and 2 ended on their own
  errors (below); on x86 145 started, 134 still running, the same 5 ended
  themselves, 4 closed by a Back, 2 on their own errors; no fault on either.
  RUTUBE plays its films on both. What did not start does not on a phone
  either: VirtualHere's server archives (not APKs), a widget with no
  activity, Android's framework-res, Google Play Store without Google Play
  services, and on x64 a WhatsApp bundle whose x86-64 split is damaged in the
  bundle itself (95% of it zeros; its x86 split runs). What the runs found
  is mended in the branch apk-fixes, a commit each: an app's own `int 0x80`
  on x86 (Asphalt 9, WhatsApp, Discord, MAX ended at their start), the
  guest's malloc at bionic's alignment and of jemalloc's sizes (x86-64's
  16-byte SSE stores faulted in exteraGram, Spotify, Google Maps and others;
  MaxVibe wrote into a malloc(0) and corrupted Windows' heap), a library page
  that writes itself (Titanium Backup stood still), SDL apps run as Java
  (Minecraft: Story Mode), fonts, styles and colours of newer API levels
  (Apple Music, Niagara), a view in Compose's AndroidView drawn again when it
  changes (RUTUBE's films were black), BluetoothManager's adapter
  (VectorWatch), and the log written out when an app ends itself. What is the
  apps' own: XDurakLite (LSPlant hooks ART, which is not here), Tekken Mobile
  (INCA AppGuard ends it), Fake Device Test (reads /proc/cpuinfo into a
  buffer of 10000 characters until it is told -1, which sixteen cores'
  cpuinfo never tells), com.example.app (Flutter for arm64 alone), Titanium
  Backup (asks for root, and Megler starts no programs), Minecraft: Story
  Mode (wants its OBB), Aurora Store (restarts itself: below). The suites
  with desktop-release merged into apk-fixes (26b772a0): x64 5484 checks, x86
  5472, Linux x86_64 5482 and 5566 on libcore, ARM under qemu 5553, ARM64
  under qemu 5451 and 5535 on libcore, 0 failed each; the MSVC build 5118 and
  5182 on libcore, 0 failed (0415d152, the same but for tests of guest code).
- Google's apps in the x64 package (2026-11-07, 0.1.0.942 under the test
  identity MeglerTest, branch desktop-gms): Google Play services 26.41.31
  (`040800`, x86_64), Play Store 53.7.23, microG 0.3.17. The library offered
  both, the first start asked, and once the user had trusted the test
  identity's certificate Windows's deployment engine installed both (options
  0x1); Update All made them again for the next build without copying their
  APKs. Play Store's own package started with Google's own Google Play
  services, whose x86_64 libraries loaded under the core (`libgmscore.so`,
  `libconscrypt_gmscore_jni.so`, its security provider installed,
  `libleveldbjni.so`); the check-in succeeded
  (`android.googleapis.com/checkin`); Play Store showed its page for no
  account; Sign In opened Google's sign-in page in the x86_64 WebView, drawn
  with OpenGL ES 3 through ANGLE; the user signed in with an account of theirs
  through its two-step verification, and Play Store showed its home page.
  The user installed Gmail from it: Play Store handed the bundle to its own
  Megler (`meglertest:install`, opened in that package by name), which
  unpacked it (a base and three splits), installed it as an app of its own in
  2 s, and Play Store started it. The microG test app, as an app of its own
  set to microG, ran with microG's and passed ("PASS isolated GmsCore
  broker..."), microG's x86_64 `libconscrypt_gmscore_jni.so` loaded. In the
  x86 package (0.1.0.943, MeglerTestX86) the x86 WebView ran the WebView test
  app (pages, the JavaScript bridge, a redirect, input). Seen on the way: Google Play
  services asks again and again for a module it may not download
  (`Appsearch.optional`, "logged 6000 times" in two minutes), and some of
  Chromium's TLS handshakes were reset (`net_error -101`) on this PC's
  network.

In developer mode the first start after the stage folder was registered again
over an earlier build is refused the package's files ("core: not loaded: ...
access denied"); the next start is not. Registering it a second time before
the first start mends it too: the second registration gives the rebuilt
folder the package's access.

## What is left

1. **OpenGL ES**: ARM64's ANGLE is built and not run.
2. **Go on x86_64**: its g, its system calls, its clock and its goroutines'
   stacks on pages its scavenger gave back are the core's now, and a
   library's exports run (above). A fault in Go's code is not given to its
   handler off 32-bit ARM (`mg_signal_fault`): a nil dereference ends the
   process instead of panicking. What Go's heap gives back stays committed:
   the commit limit counts that heap at its largest.
3. **`int 0x80` in x86 code of an app's own** is made a system call at the
   access violation Windows gives at it (`mg_core.c`): every one is a fault,
   slow for code that makes many (none of the apps seen does).
4. **WebView on ARM64**: fetched and packed as x86_64's and x86's are, and not
   run on an ARM64 device.
5. **ARM64 on a device**: what is Windows' alone -- the TPIDR_EL0 reads
   patched through x18, the context of a faulting, stopped or interrupted
   thread; and of the system calls led out, the own stack told by the TEB, the
   TEB told the stack for system calls while a goroutine's call is made
   there, and a call left a trap dispatched by Windows. The rest runs under
   qemu-aarch64 (above). The first such machine, GitHub issue 4's, ended in
   RtlDispatchException with x18 not the TEB at +0xA0, which leading the
   calls out does not mend by itself (a thread takes far fewer exceptions,
   but one with x18 so still ends at its next). x18 was not left alone by all
   guest code: Android 9's prebuilt arm64 `libcrypto.so`, which the Android
   root carried, writes it in 772 places; the root's is built from BoringSSL's
   sources now and writes it nowhere ("arm64's libcrypto.so and libssl.so,
   built", above), which a device has yet to confirm. An app's library made
   by a compiler of before Android 10 may write it still (the loader says
   which), and an app's own library cannot be rebuilt. Unity 6's libunity.so
   does, in 2486 places ("The guest's thread pointer in TPIDR_EL0", above):
   the thread pointer's reads no longer go through x18 (TPIDR_EL0 holds it),
   and no instruction of such a library touches the real x18 any more ("A
   virtual x18", above) -- under qemu-aarch64 with x18 clobbered behind the
   code's back, not on a device yet. What it leaves: x18 written into sp, the
   forms it does not know (pointer authentication's, casp, memory tags), an
   exclusive access of x18 outside a sequence it recognises, and code made at
   run time (a JIT's) are left as they are and said; a br x18 or ret x18 that
   is not a jump table's dispatch it recognises is a fault each time it runs;
   and the pieces cost time -- FMOD's walk through a table by x18 (three sites
   in a loop of seven instructions) takes 7 to 16 cycles a turn where it took
   3 on a Cortex-A57 by llvm-mca's model of it, and an x18 of code compiled for
   Android 10's shadow call stack (bionic sets it to the thread's stack of
   return addresses) would start at zero.
6. **Ping in a desktop app container**: Windows gives an app container no
   ICMP echo at all -- IcmpCreateFile fails with ERROR_ACCESS_DENIED whatever
   the package's capabilities (the NSI service turns away the echo's
   registration, and `\\.\Nsi` any process of Low integrity) -- so the ping
   socket is refused with EACCES, as Linux refuses one, and isReachable goes
   on to its TCP connection. A real echo would take a helper outside the
   container.
7. **An app that restarts itself** -- the library ProcessPhoenix, which
   Aurora Store calls after its first-start pages: its activity in a process
   of its own starts the app's first activity again and ends its process with
   Runtime.exit. A Megler process runs one app, once, so the app ends there,
   on the phone as here, and is started again by hand. Windows 10 1803 and
   later can restart a packaged app (CoreApplication.RequestRestartAsync);
   Windows 10 Mobile cannot.
8. **A system call made inside one led out, on x86_64 and 32-bit ARM**: their
   entries (`mg_x86_syscall_entry`, `mg_stub_svc_entry`) keep the guest's
   stack pointer and way back in the thread's block across the call, where a
   signal's handler that runs inside it (one let through by the call, one the
   thread sent itself) and makes a call of its own the same way would write
   them again, and the first call would go back to the second's place.
   ARM64's keeps them on its frame. Go's runtime, whose signals' handlers do
   make such calls, has its preemption's signal dropped here (tgkill by
   number does nothing), which keeps it from happening there so far.
9. **Code unpacked on ARM and ARM64**: only x86's patcher leaves enciphered
   pages at load and walks them once they are unpacked. Clash of Clans'
   armeabi-v7a and arm64-v8a libsupercell_clashofclans.so are packed the
   same way (a .text section of noise, the init function past it), so the
   32-bit ARM and ARM64 patchers still read that noise at load and never see
   the deciphered code's thread-pointer reads.
10. **What Clash of Clans' protection asks of the process** (its
   libsupercell_clashofclans.so, x86_64, under `mg_tests --load` with its APK
   as base.apk, the system's libc.so and MG_TESTS_LOAD_JNI): its init function
   looks up execl, syscall, prctl, eventfd, dlopen, dl_iterate_phdr, fork,
   inotify_init, dladdr, inotify_add_watch, __system_property_get and killpg
   by dlsym, reads /proc/self/maps line by line, ended itself with exit(101)
   while maps had no /system/lib64/libc.so and exit(102) while that file was
   no ELF; with the system's libc.so (docs/ARCHITECTURE.md, "The system's
   libc.so") it opens the file, reads /proc/self/status, deciphers two regions
   of its own (282 KB before its .text, 100 KB after it) and returns. Its
   JNI_OnLoad then starts a thread, calls fork() -- which Megler answers
   ENOSYS, where Android forks (the child of a protection like this one
   attaches to its parent with ptrace) --, prctl(PR_SET_DUMPABLE, 1) and
   prctl(PR_SET_PTRACER, -1), and goes on into its .text, which is still
   enciphered: an illegal instruction at +0x584276. Not looked into further:
   where .text is deciphered (the thread, the forked child that is not, or a
   signal handler for its faults, which a guest does not get here).
