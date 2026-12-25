# How Megler runs Android code on Windows 10 Mobile

Megler runs Android games on Windows 10 Mobile by loading their native libraries
into its own process and standing in for Android around them. It is a translation
layer only: there is no emulated Android system here, and no QEMU.

The phone's CPU runs the app's code directly. Nothing is emulated or recompiled.
What this layer does is everything else: load the libraries, be the C library and
the NDK they link against, be the Java side they call through JNI, and turn their
OpenGL ES into Direct3D.

Each section below says what is **proven** (by a test that runs under qemu-arm, or
on this PC, or on a phone), and what is only **expected** until it has run on a
phone. [STATUS.md](STATUS.md) keeps the list of what has.

## The one fact everything follows from

Windows 10 Mobile is a 32-bit ARM system, on every phone, including those with
64-bit processors. A 32-bit kernel does not save or restore AArch64 state, and user
code cannot enter it. So:

- **`arm64-v8a` libraries cannot run.** Only `armeabi-v7a` (and the older `armeabi`).
- An APK that has dropped its 32-bit libraries cannot run here at all. The app page
  says so. Older versions of most games still have them.

## The stack

```
┌──────────────────────────────────────────────────────────────────┐
│ Megler.exe: C++/WinRT shell (app/Megler)                          │
│   library, app page, SwapChainPanel, touch, device checks         │
├─────────────────────────── megler.h ────────────────────────────────┤
│ core (C11, core/src)                                               │
│   run/      one app: APKs, data directories, the driver            │
│   drivers/  the Java side of each kind of app (NativeActivity)     │
│   jni/      JNIEnv over a Java world implemented in C              │
│   ndk/      libandroid, EGL/GLES over ANGLE, OpenSL ES, AAudio     │
│   bionic/   libc, libm, libdl, liblog, pthreads, files             │
│   ld/       the dynamic linker; guest thread-local storage         │
│   arm/      what is rewritten in guest code; the assembly stubs    │
│   apk/ zip/ the APK, its manifest and resources; bundles of splits │
│   host/     the OS: Win32 app container, or POSIX for the tests    │
├──────────────────────────────────────────────────────────────────┤
│ ANGLE (libEGL.dll, libGLESv2.dll) → Direct3D 11                    │
└──────────────────────────────────────────────────────────────────┘
```

The core is plain C that three compilers build: MSVC for ARM (the phone), GCC for
`arm-linux-gnueabihf` (the same code under qemu-arm, where the tests execute guest
code) and MSVC for x64 (this PC, for what needs no ARM). `host/` is the only place
that includes an OS header.

## Two ABIs in one process

Guest code is compiled for Android's `armeabi-v7a`; the host is Windows on ARM. Both
are AAPCS, both are little-endian ILP32, and the phone's build of the core is
Thumb-2 like most guest code. A guest function calling a host function is an
ordinary call. The differences, and how each is bridged:

### Floating point: softfp against hard-float

Android passes floating-point arguments and results in the integer registers
(`softfp`); Windows on ARM passes them in VFP registers. A host function that takes
a `double` would look for it in `d0` while the guest put it in `r0:r1`.

So **nothing that crosses the boundary has a float in its signature.** A wrapper for
`sin` is `u64 g_sin(u64 x)`: a 64-bit integer goes in an even pair of registers,
exactly where softfp puts a double, and a 32-bit one where it puts a float. The
wrapper converts bits to a value (`mg_d`, `mg_f`), calls the host's function, and
converts back. All of libm, every OpenGL ES function with a float parameter, the JNI
calls that return floats, and the NDK's `AMotionEvent_getX` are written this way; no
assembly is involved. The conversion is one `vmov` between the register files each
way: MSVC's intrinsics for it (`_CopyFloatFromInt32` and its kin), where a `memcpy`
became a store to the stack and a load into the other register file.

libm's rounding to a whole number (`floor`, `ceil`, `trunc`, `round`, `rint`,
`nearbyint`, `lround`, `lrint`, `llround`, `llrint`, of floats and doubles) is not
the host's: it is worked out on the bits in the integer registers they come in, as
bionic's FreeBSD libm does it (`round_f`, `round_d` in `bionic/mg_libm.c`). The
UCRT's on the phone take the value apart in halfwords on the stack, with a call or
three for each, and image code calls these once or twice a pixel: Geekbench 5's
Horizon Detection calls `lroundf` and `roundf` for 21 angles at every edge pixel of
its Hough transform, and was the one workload slower than Android's on the same
phone. *Proven:* `test_libm_rounding` (every exponent of a float and a double at the
fractions a rounding decides at, against the host's libm, on qemu and on the PC),
and `t_round_sum` through a library's PLT, Thumb and ARM.

The same holds the other way: the host calls a guest function through a pointer
typed with integers, passing each float as its bits.

*Proven:* `core/tests` calls guest functions with mixed int/float/double arguments
across the stack boundary, has guest code call libm and a host callback, and checks
that floats given to `glClearColor`/`glUniform4f`/`glLineWidth` by a guest arrive
intact in a stand-in OpenGL ES that takes real floats. The host under qemu is
hard-float, like the phone.

Not bridged: a structure of only floats passed **by value** to a host function (the
hard-float rules put it in VFP registers). No NDK interface does that.

### Variadic functions and `va_list`

Variadic functions take everything in integer registers and on the stack in both
conventions, and a `va_list` is a single pointer in both. A host `printf` is called
by the guest as it is; a guest `va_list` is handed to the host's `vsnprintf`.

*Proven:* the tests format and scan through guest calls, including 64-bit and
floating-point arguments.

### The thread pointer

bionic keeps its thread pointer in `TPIDRURO`, and compiled code reads it inline:
`mrc p15, 0, rX, c13, c0, 3`. On Windows that register is the kernel's; the TEB is
in `TPIDRURW`.

The loader finds every such instruction in a library's code and replaces it with a
branch to three instructions in the library's island: read the host's thread block
(`mrc ... c13, c0, 2`, the TEB), load the guest's thread pointer from a fixed offset
in it (a `TlsAlloc` slot: the first 64 are an array inside the TEB), branch back. No
other register or flag changes, which is what the original instruction promised.
The offset of the slot array in the TEB (0xE10) is checked against `TlsGetValue`
before it is trusted.

What the guest's thread pointer points at is this layer's own block: bionic's slots,
then each loaded library's thread-local data (ELF TLS, variant 1). Slot 1 is the
thread. Slot 2 is `TLS_SLOT_APP`, the app's own from Android 10 on, and empty on
every thread until the app sets it: Go's runtime keeps its `g` there when the
device says API 29 or later, which a Java app is told here (34). It held the
thread's errno, as Android 9 had it there, and a Java thread calling into Go
found the errno's address where Go looks for its `g`. errno is the thread's own
record's, through `__errno`. The guest test `t_tls_app_slot` reads the slot as
Go does, on this thread and a new one.

*Proven:* under qemu, with glibc's thread pointer standing where the TEB will be:
initial-exec TLS in a Thumb library (four rewritten reads), `__tls_get_addr` in an
ARM one, per-thread values across eight threads. *Expected:* the TEB offset; the
device probe prints both registers and whether the check passed.

### ARM mode

This is the part that Windows makes hard. Windows on ARM runs Thumb-2 only. A thread
that is in ARM (not Thumb) state when the kernel rebuilds its context comes back
in Thumb state, and whatever it was executing is then decoded as Thumb. Microsoft's
ABI document says a switch to ARM "may succeed", and that exceptions or interrupts
may then fault the application.

Android libraries contain ARM code in two forms:

**PLT entries.** A linker writes them in ARM mode even in a library that is
otherwise Thumb, so every library has them. The loader recognises each entry by its
instructions and the GOT slot it jumps through, and rewrites it into one ARM
instruction and a literal:

```
ldr pc, [pc, #-4]     ; E51FF004
.word thunk | 1       ; Thumb code in the island: jump through the GOT slot
```

A single instruction leaves no "middle" to be interrupted in, only "before". And
those four bytes read as Thumb are `F004 E51F`: a `BLX` with its low bit set, which
the architecture defines as UNDEFINED. A thread resumed there in Thumb state takes
an illegal-instruction exception at once, and the fault handler finishes the jump.
The entry works in either state.

*Proven:* the rewriting, on lld's and on OpenSSL's PLTs; and that entering those
bytes in Thumb state faults and is rescued (qemu raises the illegal instruction, as
a CPU must); and on a phone, that Windows delivers that exception to a vectored
handler with a context that can be resumed: the device probe does exactly this 200
times, at 5 µs each on a Snapdragon 820. One thing differs from Linux there. Windows
takes the state a thread resumes in from bit 0 of the context's `Pc` and ignores
the T bit of `Cpsr`, so the handler resumes Thumb code at an odd address
(`mg_fault_resume_at`).

**Whole functions.** Real libraries are built in ARM mode too: all 3885 functions
of the OpenSSL build the loader was tried on, and 42 of the 44 in CPU-Z's
`libcpuid.so`. The loader counts them and the app page reports them. **They are called as they are**, in ARM state.
Under qemu that is correct (Linux keeps a thread's state), so the tests pass on ARM
libraries too.

Whether a phone keeps a thread in ARM state is something Windows does not promise
(its ABI is Thumb-2 only), so the device probe measures it: a loop in ARM state for
a thousand iterations, then a million, up to a billion and a half, on a thread whose
faults are caught. **On the phone tried (a Snapdragon 820, build 15254) it survives**
all of it, an undefined instruction met in ARM state is reported and resumed like
one met in Thumb state, and the ARM-mode test library passes every test there. So
ARM libraries run as they are. The probe's verdict is kept
(`LocalState/arm-state.txt`), and on a phone where it says otherwise they would need
translating to Thumb-2 first. Thumb-2 has an equivalent for nearly every ARM
instruction, so the translation keeps addresses and layout; it is designed
([ARM-TO-THUMB.md](ARM-TO-THUMB.md)) and not written, having not been needed.

### Direct system calls

Before making a library executable, the loader replaces recognised Linux `svc 0`
sites with UDF and records their addresses. The fault handler dispatches `r7`
with arguments in `r0` through `r5` to the bionic syscall shims, writes the raw
result (negative Linux errno on failure) to `r0`, and resumes after the instruction.
Guest errno, sp and the other registers are preserved. Unknown numbers return
`-ENOSYS` rather than entering the host kernel.

**Code an app writes into memory of its own.** A protection that unpacks its
code at run time maps anonymous memory, makes it writable, writes the code,
and makes it executable with `mprotect`: T-Bank's `libprotector.ydsb.so` and
Mir Pay's `libgp.so` (one packer, soname `liblinker.so`) unpack some 370 KB
so, whose code makes about 240 Linux calls by `svc 0` itself (`readlinkat`,
`openat`, `read`, `mmap2`, `prctl`, `ioctl`...). No library holds that code,
so the loader never saw it: on Windows each `svc` went to Windows' own
dispatcher, which answered with a status of its own, and under qemu to Linux.
When the app makes pages of its anonymous memory
executable (and not writable), `mprotect` has them walked as the loader walks
a file's code while they are still writable (`arm/mg_patch.c`,
`mg_patch_code_written`): a Thumb `svc 0` with `r7` set within the eight
halfwords before it and an ARM one with `r7` set within the six words before
it (no section headers say what is code there, so a literal `0xEF000000` after
a return is left) become the registered trap, kept by address rather than by
library and let go when the app unmaps them; the fault handler answers them as
a library's. 32-bit ARM only. This changes the app's bytes, and that
protection sums them: its `JNI_OnLoad` takes a SipHash of its unpacked code
(T-Bank's +0x102f0 to +0x566ec, where 237 of its 238 sites are) and compares
it with the one it was built with. A library that sums itself is left as the
file has it, its sites at hardware breakpoints ("Libraries left as the file
has them", below), and a phone has six of those for 238 sites; an `svc` of
Windows cannot be made to fault instead. So at first it was done only with the
flag `written-svc`. But without it no such code gets past its first calls on
Windows: T-Bank's and Mir Pay's read through the null they kept for `r_debug`
(0.1.0.778), and Avito's -- DexProtector's code, which
`libdexprotector.*.so` unpacks for Avito's fingerprint library -- took
`0xC000001C` (`STATUS_INVALID_SYSTEM_SERVICE`, Windows' answer) for an address
and wrote to it (0.1.0.799; on 0.1.0.735 that library stopped earlier, at a
`/proc/self/exe` it could not read, and Avito went on without it). With the
flag, T-Bank's code got as far as under qemu and the app to its sign-in screen
on the phone, and under qemu Avito 238.0's makes its 11 calls through the core
and the app goes on. So now, with no flag, a site is made a trap where it has
a system call stub's shape: `r7` set by the instruction just before the `svc`
and set again by the one just after it (`mov ip, r7; ldr r7, =NR; svc 0;
mov r7, ip` and its kin), as each of T-Bank's 238 sites and Avito's 11 has;
a JIT's code makes no system call (V8's, whose context register
is `r7`, calls into its runtime), and data among it would need an `svc` with
`r7` set on both sides. `written-svc` makes every site found one, and
`no-written-svc` none. Under qemu T-Bank 8.7.0's protection makes its calls
through the core and its Mir payment provider starts its checks (docs/NFC.md,
"T-Bank"). `t_anon_code_svc` (with the flag) writes `getpid` by number in Thumb
and in ARM into memory mapped with no access and made writable, makes it
executable and calls both (the layer's pid, not the host's), and checks that
an `svc` after a return and a literal are left, with the flag and without;
`t_anon_code_svc_shape` writes a stub, one with a `nop` before the `svc` and
one with a `nop` after it, and finds each answered by the core or left to the
host (Linux, under qemu) as each mode says.

A trap's handler runs on the stack the `svc` was made on, below its `sp`: Windows
has no other stack for an exception's records, and the core's fault handler has a
frame of 5.6 KB. On a thread's own stack that is room enough. **Go's runtime**
makes its calls on its goroutines' stacks, of two to eight kilobytes cut from its
heap, and the handler wrote far below such a stack, into the stacks and the heap
under it or into memory that is not there: MCO Advanced's `libgojni.so` (Go 1.27.2,
its Tailscale) ended with no word of the core's a tenth of a second into its
runtime's start (package 669); under qemu its first seconds make 53 calls on such
stacks, with 1448 to 7164 bytes below `sp`. So in a library of Go's (its build ID
note) each ARM `svc 0` is **led out** instead (`arm/mg_patch.c`, `lead_out_svc`):
a branch to a piece of the library's island that puts `r12` and `lr` by on the
guest's stack (eight bytes, where the kernel writes none) and calls
`mg_stub_svc_entry` (`arm/mg_stubs.S`). The entry finds the thread's block for
system calls through the guest's thread pointer (slot `MG_TCB_SYSCALL`,
`ld/mg_tls.c`: 128 KB at the top of which its words are, given to every thread
once such a library is loaded), and makes the call (`mg_arm_svc_call`, which
dispatches as the trap does) below the guest's `sp` where that is on the thread's
own stack, as the trap did, and on the block's stack where it is not, the TEB
told that stack (`StackBase`, `StackLimit`, `DeallocationStack`) while it is
there, as a fiber's switch tells it. Every register but `r0`, the flags (NZCVQ
and GE) and the VFP registers a call may change are as they were after it; the
piece goes back to the instruction after the site. A thread with no block takes
the piece's own trap, which the handler answers as before. The log says
"N of its M system calls by number led out to the core".

**Go's runtime**, loaded as a library (WhatsApp's `libgojni.so`, Psiphon's
tunnel core), has no libc calls of its own on Linux and calls the kernel by
number for everything: these come here. It installs handlers for the faults'
signals with `rt_sigaction` and ends at once when one is refused ("sigaction
failed", read as an access violation at 0x18: `g.m` with no `g` yet): taken,
as libc's `sigaction` takes them, and never called, since a fault is this
layer's. The old `sigaction`'s number keeps refusing them, for mozglue (below,
"syscall()"). Its sleeps (`nanosleep`: without it sysmon spun), its threads'
signal masks (`rt_sigprocmask`, the kernel's 64-bit sets), `madvise`,
`mincore`, its network poller's `epoll_pwait` (without which it ends:
"netpoll failed"), `fcntl`, `exit_group` and `fallocate` are answered too.
So are the calls of Go's `net`, `os` and `syscall` packages, which Psiphon
makes as WhatsApp starts its tunnel: the sockets' (`socket` through
`recvmsg`, `accept4`, `recvmmsg`, `sendmmsg`), each the libc's call of the
name; `splice`, refused as for sockets it will not splice (`EINVAL`), on
which Go copies between two sockets itself, where `ENOSYS` would have been
the copy's error; the files' that its Bolt database opens, locks, reads,
writes, syncs and grows its file with (`pread64` and `pwrite64` with the
offset in the register pair after a pad, `flock`, `fdatasync`,
`ftruncate64`), a directory's entries (`getdents64`, the kernel's records,
from a directory descriptor's position, which `lseek` sets back), and the
limit on descriptors that its `syscall` package reads as it starts
(`prlimit64`: `getrlimit64`'s limits are 64-bit now, where they were
`getrlimit`'s 32-bit pair, the upper halves left as they were).
A library's init functions get `argv`, an empty `envp` and the auxiliary
vector (the page size, `AT_RANDOM`'s 16 bytes, the hardware's capabilities,
the vDSO) in one block (`mg_bionic_initial_argv`), as the kernel lays them
out on a process's first stack, where they got a separate `envp` and whatever
came after it: a Go library built for Linux finds its vector there. One built
for Android, as WhatsApp's is, takes nothing from its loader:
`_rt0_arm_android_lib` gives the runtime an `argv` of its own ("gojni") with
an empty vector, and the runtime reads `/proc/self/auxv` for one. That file
is the same vector now, as the kernel's file has it (32-bit pairs up to
`AT_NULL`, `mg_bionic_auxv_words`). Without it the runtime probed the page
size with `mincore`, had no `AT_RANDOM`, and found no vDSO.

**Go's heap's addresses.** On a 32-bit processor Go's runtime stakes out its
heap as it starts (`runtime/malloc.go`, `mallocinit`): it reserves its arenas'
metadata (0x242000 bytes in Go 1.26, the "~258 MB" of the source's comment
being from before Go 1.22's allocation headers) and then an arena of 512 MB,
or 256 where that is not to be had, or 128, each with 4 MB more to line it up
(`sysReserveAligned`), all with no access and by number -- on Linux, where a
32-bit process has 3 GB. WhatsApp's `libgojni.so` (Psiphon's tunnel core, Go
1.26.5) took 516 MB of the HP Elite x3's 2 GB so in one run and 260 MB in
another where 516 were not to be had ("1 of 528384 KB", "1 of 266240 KB" in
the addresses' census), for a heap of a few megabytes, and the process ran
out of addresses (0.1.0.671). On a 32-bit host -- the phone, Windows RT,
desktop x86 -- a reservation of 64 MB or more with no access, anonymous,
private and not at a fixed address, made by number from a library of Go's
(its build ID note, and the call's place in its code:
`mg_bionic_syscall_site`, which the led-out `svc` and x86's `int 0x80` set),
is refused with `ENOMEM` (`go_up_front_refused`, `bionic/mg_libc_mem.c`),
said once for each library ("go: libgojni.so's runtime asked to reserve 516
MB up front: refused on a 32-bit Windows, Go reserves as it grows"). Go
takes a refusal for none to be had: `sysReserve` gives nil, the next size is
tried, then none, and the heap grows as it is used, 4 MB at a hint past its
library's image (`mheap.sysAlloc`) or, the hint taken, an arena's size and 4
MB more anywhere, of which Go keeps the part lined up on 4 MB and gives the
ends back -- which stayed reserved here until the rest went, twice the
addresses for every such arena. Such a reservation of Go's (by number, a
multiple of 4 MB) is made lined up on a 32-bit host (`go_lined_up`), which
Go takes for one it may use whole, nothing given back. That is so in
the binary WhatsApp carries (its `mallocinit`, `sysReserveAligned` and
`sysReserveOS` read from its `.gopclntab` and disassembled) and in Go 1.27's
source. What Go asks for so on a 64-bit host, what the library's own C code
maps through libc, and every other library's reservations (Chromium's,
Unity's) are left as they are. A single object of Go's of 60 MB or more
would be refused with them: Go's own heap then ends with "out of memory", as
a 32-bit process with no such stretch free would. `t_go_reserve` (the guest
library `libt_go.so`, `test_go_reserve`) makes `mallocinit`'s calls by
number: refused with -12 on 32-bit ARM under qemu and on x86, granted on
x86_64 and ARM64; its 4 MB at the hint, made readable and writable with
`MAP_FIXED`, takes writes; 60 MB by number and 64 MB through libc are not
refused; 8 MB asked anywhere by number comes lined up on 4 MB on a 32-bit
host. `mg_mmap_go_refused` counts what was refused.

**The vDSO.** Go's runtime reads its clocks (`nanotime`, `walltime`) through
the vDSO's `__vdso_clock_gettime` (version `LINUX_2.6`) where the vector
names one (`AT_SYSINFO_EHDR`), and otherwise by number. By number each reading
is a fault here (the `svc` is an undefined instruction), answered from the
fault handler: 270 in the first three seconds of WhatsApp's `libgojni.so`
under qemu, idle. The layer's vDSO is an ELF image of 348 bytes in its own
data (`vdso_image`, `mg_libc_misc.c`): an ELF header, a `PT_LOAD` at 0 and a
`PT_DYNAMIC`, the dynamic table (`DT_HASH`, `DT_SYMTAB`, `DT_STRTAB`,
`DT_VERSYM`, `DT_VERDEF`; Go reads the definitions without looking whether
there are any), one hash bucket, the symbol, whose value is the distance
from the image to libc's `clock_gettime`, its version, and the names. With
it, the runtime's `vdsoClockgettimeSym` (read from `libgojni.so`'s data after
the start, `mg_tests --load` with `MG_TESTS_LOAD_PEEK`) is that function, and
no clock is read by number. `getauxval` does not name it: libraries that read
a vDSO's unwind tables through `getauxval` find none, as before.

**The executable and the linker's list.** Code that finds the process's
libraries without asking the linker -- a protector that imports nothing, as
Mir Pay's `libgp.so` -- reads what the kernel and bionic's linker leave in an
Android process: `/proc/self/stat`'s startstack (the first stack: argc, argv,
envp, the auxiliary vector), the vector's `AT_PHDR` and `AT_PHNUM`, the
executable's `PT_DYNAMIC`, its `DT_DEBUG` (the linker's `r_debug`) and
r_debug's `link_map` list, whose entries' dynamic sections it parses for
symbols. `ld/mg_ld_debug.c` makes them: an image of `app_process32`
(`PT_PHDR`, `PT_INTERP`, `PT_LOAD`, `PT_DYNAMIC` with `DT_DEBUG`, an empty
symbol table), r_debug, and the list -- the executable, the system's
libraries (`libc.so`, `libm.so`, `libdl.so`, `liblog.so`, `libz.so`,
`libandroid.so`...: one ELF image whose symbol table is every registered shim,
about 1800, each symbol's value its distance from the image, listed under each
name, as an import is bound by name whichever of them it names), then each
library as it is linked, with its own dynamic section, under the path
`/proc/self/maps` gives it. Made once, when the executable is first asked for
(the first library's constructors). The block init functions get begins with
argc, and `/proc/self/stat` has the kernel's 52 fields (docs/NFC.md, "Mir Pay").
The code that protection unpacks finds `r_debug` again another way, from the
executable's file: `readlink("/proc/self/exe")`, that file opened and its ELF
header and program headers read, `PT_DYNAMIC`'s distance from the first
`PT_LOAD` added to the start of the file's first line in `/proc/self/maps`,
and `DT_DEBUG` there. So `/system/bin/app_process32` (and `/proc/self/exe`,
followed) is a file of its own whose bytes are the image's (`-rwxr-xr-x`,
`bionic/mg_libc_io.c`, `synthetic`), and maps lists it, `r-xp` at offset 0,
where the image is; `t_exe_file_walk` finds the list so. `dl_iterate_phdr` walks
the process as bionic's does: the executable first, then the system's libraries
(the one image, under each path), then every library loaded. It walked the app's
alone, and ByteDance's xDL, which opens `libc.so` so -- the entry whose name ends
in `libc.so`, its `PT_DYNAMIC`, hash table and symbols -- found none: shadowhook's
init (Discord Phoenix's) failed with `SHADOWHOOK_ERRNO_INIT_SAFE` ("init-errno:
11") looking for `pthread_getspecific`, `pthread_setspecific`,
`pthread_mutex_lock`, `pthread_mutex_unlock` and `abort` (its `sh_safe_init`;
`t_iterate_phdr_libc`).

**The system's libc.so.** Android's libc is a file, `/system/lib/libc.so`
(`lib64` on the 64-bit ABIs), mapped from itself, named so in maps, in
`dl_iterate_phdr` and in the linker's list; dladdr of any of its functions
names it, and an app's GOT entries of the C library point into it. Protection
code checks that these agree, and that libc's code in memory is the file's:
Clash of Clans' (19.32.4, x86_64) reads maps as its init function starts and
ends the process (`exit(101)`) where no `/system/lib64/libc.so` is there, and
with one opens the file next (`exit(102)` when it is not an ELF). So Megler's
libc is such a library too, for every ABI: `tools/libc-so.py` writes, from the
NDK's `libc.so` of API level 28 (Android 9's exports and their versions, LIBC,
LIBC_N, LIBC_O, LIBC_P and LIBC_DEPRECATED: 1300 functions on the 64-bit ABIs,
1358 on x86, 1378 on 32-bit ARM), a stub for each function, and
`tools/build-libc.sh` links them with the NDK's clang into a `libc.so` of
about 300 KB (12 to 32 KB of code, padded to its last page so that the file's
pages of code are memory's whole). A stub is a jump through its entry of the
library's GOT, the import `__megler_<name>`, never a call: the caller's return
address, stack and argument registers reach the core's function as they were,
and only a register a call's veneer may change is used (`r12` on ARM, `x16` on
ARM64, `ecx` on x86 -- through a thunk that reads its return address --, none
on x86_64, whose jump is through memory). It is the Android root's
`lib/libc.so` (`tools/dvm-android-root.sh`) and the guest tests'
`system/libc.so`.

The loader (`ld/mg_ld.c`, "the system's libc.so") loads it once, as the
runtime's, from the first runtime folder that has it as an ELF, the first time
a library loads after one is known, and mounts `/system/lib64/libc.so` on that
file. Its imports `__megler_*` are bound to the core's functions by the rest
of their names; one the core has not becomes a stub that says the function's
name when it is called (the load says how many: some 300 of Android's). Nothing
of its code is patched: the walks find nothing to change in the stubs, and the
text in memory is the file's. From then on an import of a function of the C
library that the core has is bound to libc.so's export, so the GOT entry
points into libc.so, whose stub goes on to the core (`system_function`); the
same for `dlsym(RTLD_DEFAULT)`, `dlsym` on a system library's handle, and
`dlopen("libc.so")`, which gives the library itself. What stays as it was:
the data objects (`environ`, `__sF`, `optind`...: the core's, bound to the
core's objects as before), a function the core has not (an import nothing
provides, said as before, and `dlsym` gives nothing), and the other system
libraries (`libm.so`, `libdl.so`, `liblog.so`... still the one image of the
shims in the list, in `dl_iterate_phdr` and in dladdr). `dl_iterate_phdr` and
the linker's list give libc.so the image's place right after the executable
(in place, where the list was made before it loaded), under
`/system/lib64/libc.so`; dladdr names the runtime's libraries by their paths
as Android does; maps shows libc.so's `r--p` headers and symbols, `r-xp` code
and `r--p` RELRO (the GOT), each at its offset in the file -- every library's
RELRO is a line of its own now, `r--p`, as Android's maps has it once the
linker has protected it. The flag `libc-direct` binds every import to the
core's function, as before. A call through the stub costs one indirect jump
more (`test_system_libc` times strlen through it and to the core).

Android 9's libc.so has more functions than it exports: its `.symtab` lists
bionic's own system calls behind the C library's -- `___close`, the one
`close()` makes, local on every ABI, and `__openat`, `open()`'s and
`openat()`'s, exported on the 32-bit ABIs and local on the 64-bit ones.
Protection code that hooks below the exports finds them there: AppGuard (Ark
ReCode's) reads `/system/lib/libc.so` into memory, takes its SYMTAB section and
the last STRTAB section, looks among the FUNCs for `___close` (or `__close`) and
`__openat` (or `__open`), and hooks each inline at libc.so's base in maps plus
its value. Its search has no end: with no such name in the table it went on past
it, through the strings, and ended in `strcmp` with a pointer made of their
bytes. So Megler's libc.so has both where Android's has them (`tools/libc-so.py`,
INTERNAL): `___close` a local function on every ABI, which `dlsym` does not find;
`__openat` an export on the 32-bit ABIs, a name of the core's there, and local on
the 64-bit ones. Each stub jumps on through the GOT entry of the core's `close`
or `openat`, behind 32 bytes of `nop`s that a hook copies into its trampoline as
they are, as the core's own hookable entries are made (`make_hookable_exports`).
A page of libc.so that an app makes writable and executable is so at once
where the host allows it (`rwx_on`), as Android's runs while it is written:
the other stubs on it run on meanwhile (`__aeabi_memcpy` shares `__openat`'s
page on 32-bit ARM, and a hook's own memcpy runs from it); another library's
pages are made writable and executable by turns, a fault flipping them.
The guest test `t_libc_internal_hooks` finds both as AppGuard does, hooks each
(8, 16, 14 and 5 bytes overwritten), calls them through the addresses found, and
puts them back.

The same pad begins the exports a crash reporter hooks inline (HOOKABLE): those
that set a signal's handler (`sigaction`, `sigaction64`, `signal`, `bsd_signal`,
`sysv_signal`), those that send one (`kill`, `killpg`, `raise`, `tgkill`, `tkill`,
`pthread_kill`) and those that end the process (`abort`, `exit`, `_exit`,
`_Exit`, `execve`). Facebook's libdexload finds them in libc.so's symbols,
writes its trap (`sti`) over their first byte and calls each original through a
copy of its first instruction; that was the stub's jump through the GOT,
relative to the pc, and on x64 the copy read 0x3100 bytes past its own page
(issue #69). A `nop` runs anywhere. Test: `t_libc_signal_hooks` hooks
`sigaction` and `signal` at their exports and calls them through.

A hook there sees every open and close of the app's code, as on Android, by
bionic 9's call graph (`libc/bionic/open.cpp`, `close.cpp`): libc.so's `open`,
`open64`, `__open_2`, `openat`, `openat64`, `__openat_2`, `creat`, `creat64` and
`close` are no stubs but bionic's code, in C (`tools/libc-calls.c`, which
`tools/build-libc.sh` compiles with the NDK's clang, freestanding, first in the
text): `open` goes on to `__openat` with `AT_FDCWD`, `O_LARGEFILE` added on the
32-bit ABIs and the mode only where the flags ask for one; `close` calls
`___close` and takes `EINTR` for done. Their mode is taken as a named argument --
every ABI here passes a variadic int as a named one -- so that `open` reaches
`__openat` by a jump, the return address the core's function sees the app's (the
flags `trace-files-<library>`; not on x86, whose `open` must push a fourth
argument). Calls inside the libc.so are direct (`-Bsymbolic-functions`): no PLT
entry, nothing for the walks to change. And what bionic's C library opens and
closes inside itself for an app's call goes there too: the core's `fopen`,
`freopen`, `fclose`, `tmpfile`, `mkstemp` and zlib's `gzopen` and `gzclose`
open and close through libc.so's `open` and `close` (`mg_guest_open`,
`mg_guest_close`, with no lock of the core's held: the hook is the app's code,
and may open files of its own). The core's own files -- the APKs, the Android
root, its logs -- stay the core's. `t_libc_hooks_see_opens` hooks both and sees
`open`, `openat`, `__open_2`, `__openat_2`, `creat` and `fopen` reach `__openat`
once each with what bionic passes, and `close` and `fclose` reach `___close`;
`test_system_libc` times an open and a close of `/dev/null` through libc.so and
to the core.

The guest tests `t_init_auxv` (an init function reading the block as a Linux
Go library does), `t_vdso` (`/proc/self/auxv` read, the image parsed as
`runtime/vdso_linux.go` parses one, the clock called), `t_go_calls`,
`t_go_net_files` (a TCP connection on loopback and a socket pair by number,
a file as Bolt uses it, a directory read twice, the limits), and `t_ffcalls`
for the two sigactions; `t_link_map_walk` (the list found as `libgp.so` finds it,
and `libc.so`'s `getpid` called through the image's hash table).

The Thumb scanner recognises immediate/register moves and literal loads into
`r7` within the eight halfwords before `svc 0` (Chromium's and bionic's
`syscall()` set it a few instructions back), stopping at an instruction after
which straight-line code ends (`mov pc`, `bx`, `b`, `pop {pc}`): an `svc`
right behind one is not reached by falling through. TikTok Lite's
`libmetasec_ov.so` has 554 of those in its anti-disassembly stubs, which jump
over them, and sums code that holds some: one of its init functions ends the
process (the thread sent to `0x4000` with `sp` `0x2b`) when a byte of it has
changed. The ARM scanner recognises unconditional `svc 0`. Both look only at
the library's executable sections when its section headers say which they are
and agree with its segments (`read_code_sections`): read-only data shares the
segment, and a table in that library's `.rodata` holds `0xEF000000`, the word
of an ARM `svc 0`, which became a UDF before. The thread-pointer reads too. It does not replace every DF00 halfword: executable segments also hold
literal data and Thumb-2 instructions. Other sequences and newly generated JIT
code still need interception support.

Chromium's wrapper at `libwebviewchromium.so+0x2489a50` loads `0x000f0002`
(`__ARM_NR_cacheflush`) from a literal and executes SVC at `+0x2489a58`.
It now reaches the existing cache-flush shim. Its `push {r7}` leaves the guest
stack at 4 mod 8; dispatch runs below it, Windows' exception dispatcher aligning
the records it lays there (above). ARM/Thumb
tests under qemu cover this shape, the shim's synthetic pid (which detects
accidental pass-through to Linux), raw errors and unchanged errno. The Windows
exception path with this wrapper still needs a phone run.

The diagnostic flag `trap-svc` instead writes an unregistered `udf #165` and
leaves the fault fatal, named by library and offset in the crash report.

### Libraries left as the file has them

Some libraries sum their own code and end the process when a byte of it has
changed. TikTok Lite's `libmetasec_ov.so` (ByteDance's protection) does: an
init function sums code around its anti-disassembly stubs, the function at
`+0x86d54` sums its ARM `syscall()` stub (13 words, with a real `svc 0`), and
a sum that differs calls one of three routines that put `0x2b` in `r1`, `r11`,
`r12`, `lr` and `sp`, fill the stack below with `0x2b` to `0x7a` (`r7` ends at
123) and jump to `0x1000`, `0x4000` or `0x8000` in ARM state. The process ends
with no report. Windows' crash dump (the Device Portal's, once enabled for the
package) shows the thread; `sp` was `r0` + 320, and the frame above it, with the
saved `lr` of whoever called that function, says which check it was.

Nothing in such a library is written. Its PLT stays the linker's (ARM code,
which runs as it is on the phones tried), and its system calls and
thread-pointer reads stop at **hardware breakpoints**: the processor's
breakpoint registers, which Windows on ARM keeps in each thread's context
(`Bvr`, `Bcr`). The shell's flag `ui-probe-breakpoints` showed that on the
Elite x3 (build 15254) a thread given them, by `SetThreadContext` while it is
suspended or through an exception's context that `NtContinue` takes back,
stops before the instruction with `STATUS_BREAKPOINT`, in Thumb and in ARM
code. The list is the process's (at most six, what a Snapdragon 820 has), and
every guest thread is given it: those alive when such a library is loaded,
each stopped for a moment and its registers read back, and new ones as they
start. At a stop the fault handler does the instruction as it does a patched
one's UDF: the system call by number, or the guest's thread pointer into the
register. A site past the breakpoints is patched as in any other library, and
said. A sigreturn's `svc` is neither: a handler returns to this layer here,
never through its restorer. Where the host has none (qemu's Linux), such a
library is patched as any other. Which libraries: `mg_patch_lib_pristine`
(`arm/mg_patch.c`); the flag `pristine-<library>` adds one, for trying. In
`libmetasec_ov.so` up to TikTok Lite 47.7 that was four sites: its `syscall()`
stub's `svc`, its `vfork`'s, and two thread-pointer reads.

**Six were too few.** TikTok Lite 47.8.2's `libmetasec_ov.so` (1291976 bytes,
which the app's Zoin unpacks from `libtiktok.so`, a Komprese archive, into
`files/zoin/`) has seven: the two `svc` and five thread-pointer reads. The reads
were given breakpoints first, the vfork's `svc` the sixth, and the `syscall()`
stub's `svc` (`+0xe9fdc`, in the 13 words from `+0xe9fbc`) was patched. Before
ten of the stub's 66 callers, the function at `+0xe9ef4` sums those 13 words
from 0x20210523 and wants 0x8106df74 -- the file's bytes give it, the trap gives
0x8b03dd84 -- and else calls `+0xf0770`, which puts 0x2b in `sp` and jumps to
0x8000 in ARM state. On a Lumia 930 with 0.1.0.758 the app's log said "1 more
patched as in any other library", stood four seconds in that `System.load`, and
stopped, with no report.

So the system calls take the breakpoints first, then the thread-pointer reads
whose value goes elsewhere, and a read whose value is only the base of a load or
a store a few instructions on takes none: it is **answered at its use**. Windows
keeps a processor's number in `TPIDRURO` (0 to 3), so the read left as it is
gives that, and the load or store through it touches the first 64 KB, which
Windows never maps. At that access fault the handler puts the guest's thread
pointer in the register and has the thread make the access again: what the read
and the access do on Android, no byte changed, no breakpoint used. The use must
come within four instructions of straight-line code with nothing between
reading or writing the register (only loads and stores of other registers: no
branch, no IT block, no arithmetic); an unconditional ARM `LDR`/`STR`(`B`) with a
12-bit offset not written back, or Thumb's 16-bit forms with a 5-bit offset and
its 32-bit ones with a 12-bit offset. Three of 47.8.2's five reads are so
(`+0xbc6d8` and `+0xbc9ec`, ART's `Thread*` where the API level is 30, and its
vfork's `+0xe9b34`); its two `mrc r0; bx lr` helpers, whose callers compare the
thread's slot with `pthread_self`, keep breakpoints. That is four of the six,
and two left for DroidGuard, whose VM loads beside it in TikTok's process.

`mg_tests --load <dir> libmetasec_ov.so` (with its `libnpth_dl.so` and
`libc++_shared.so` beside it; `MG_TESTS_LOAD_NO_INIT=1` leaves its constructors
alone, which under qemu meet the patched stub) lists, for such a library, each
site and what a phone's loader gives it, from the file's bytes. A load of an
app's library that takes a second or more is said in the log ("dvm: ... took N
ms to load"), with how many system calls and thread-pointer reads the fault
handler answered meanwhile. And `ui-probe-breakpoints` now tries each of the
context's eight slots alone and says which stop a thread: the loader takes six
to be there.

**Breakpoints that do not stop.** The kernel takes the registers from any
context and reads them back as given, whatever the processor does with them. So
the first time such a library loads, the host tries each of the six slots alone
on the calling thread (`bp_check` in `host/mg_host_win32.c`: a function of its
own given a breakpoint in that slot through an exception's context, called) and
says in the log which stop it ("host: a hardware breakpoint stops a thread here
... in slots 0 1 2 3 4 5" or "does not stop"); the loader gives sites only the
slots from the first that do (the list fills them in order). On a Lumia 930
(Snapdragon 800, 0.1.0.758) DroidGuard's one `svc`, in the first slot, went to
Windows' dispatcher instead, which answered its `exit_group` and cleared `r1` to
`r3` and `r12` as Windows' system calls do. Where no slot stops, the sites that
would take one -- the system calls, the reads whose value goes elsewhere -- are
patched as in any other library, which the core answers, and what needs none
stays as the file has it: the reads answered at their use and the PLT. A library
that sums the patched bytes then ends itself as before; one that sums only what
is left gets past.

A thread given the list has every slot of its context's breakpoints and its
watchpoint set, the slots after the list cleared (`bp_fill`): a context an
exception made holds whatever was on the stack there, and `NtContinue` sets
them all. With 0.1.0.608 one such slot was an enabled context-ID breakpoint,
which matched every instruction: the thread stopped at the first one of the
exception dispatcher, again and again, until its stack ran out.

**A library past the breakpoints.** DANA's `libjabe.so` (2.151.0; Guardsquare's
DexGuard, its name chosen by DexGuard) sums its own code the same way, and much
of it: its function at `+0xedd8c` (ARM) asks `+0x16d84` for a length and a sum
(0x129c, 0x5e77), sums its own first 0x129c bytes with sdbm's hash (each byte
added to the hash times 65599, from 0x8c53fbfe), and where the low 16 bits differ
it puts 20 in its frame's saved `lr` and 24 in the saved `r11` and returns
(`+0xeed18`): the thread goes on at 0x14 with `r11` 0x18, `r12` the length and
`r0` the stack guard's difference, 0. Those bytes hold three ARM `svc 0`
(`+0xeebac`, `+0xeebc8`, `+0xeec54`), which the loader made traps. Eleven such
functions giving a length (up to 64 KB) and a sum are found by their shape, and
some 27 blocks that put small numbers in their frame's saved `r11` and `lr`; the
phone's third fault (pc 0x28, `r11` 0xc, `r3` 669df417, `r4` 0x504) is the next
check's. The library has 417 system calls by number (352 ARM, 65 Thumb) in 164 of
its 306 pages of code, and under qemu it made them at 35 sites before that second
check -- far past the six breakpoints, and one page of it holds twenty. Under qemu,
with the three `svc` of the first sum's bytes left as the file has them (made by
qemu's Linux itself, for the trial), the first check passes and the second ends
the thread as on the phone, with the same registers; with all of them left so, the
library's checks pass and the app goes on, as far as a fault in another library
(`libakamaibmp.so`, Akamai's, which unpacks itself). What would run it on the phone
is its code as the file has it where it is read, and the traps where it runs: the
image twice, the copy that runs patched and the one the library's pointers name
never executed, their writable segments one memory -- not done.
Meanwhile the crash report no longer calls such an end a call through a null
pointer: a small pc whose `lr` is no return address (no BL or BLX before it, or in
a library's data, or on the stack) is said to be a jump or a return there, with how
much of `lr`'s library's code the loader changed (`mg_ld_after_call`; the guest
test `t_return_smashed` ends as libjabe.so does).

### The kernel's user helpers

Linux maps a page of code at `0xffff0000` into every ARM process, which old
code calls for what ARMv5 had no instructions for: `__kuser_cmpxchg64`
(`0xffff0f60`), `__kuser_memory_barrier` (`0xffff0fa0`), `__kuser_cmpxchg`
(`0xffff0fc0`), `__kuser_get_tls` (`0xffff0fe0`), and the helpers' version
word at `0xffff0ffc`. Windows has its kernel there, so a call faults on
executing the helper's address; the fault handler does the helper
(`arm/mg_kuser.c`: the swap with an interlocked operation, r0 0 and C set when
it swapped; the thread pointer; a full barrier) and resumes at the caller's
`lr`. A read of the version faults on reading it: the load is decoded (Thumb's
16-bit `ldr` with an immediate or a register, `ldr.w` with 12 bits, `ldr` with
8 bits and writeback, ARM's `ldr`), given 5, and the thread goes on past it.
Each call is a fault, so code that calls them in a tight loop is slow, not
wrong. The Weather Channel's `libsqliteJni.so` called the barrier and ended
the app (package 501). `mg_tests`' "the kernel's user helpers" checks each
helper and each form of load.

### A fault in another process's code

A fault the layer cannot repair ends the app: the thread is parked, the crash
report goes to the log, and the shell shows it. On Android, though, much of
what runs in an app's process here runs in processes of its own there: Google
Play services' code (its sign-in, its DroidGuard VM in `:unstable`), whose
crash ends that process alone, and the app it served is told. So a native
method of such code is called under a guard (`mg_jni_call_native_guarded`):
the runtime saves the thread's registers with the stubs' `setjmp`, and a fault
beyond repair in guest code under it (not in the layer's own modules, which may
hold their locks) sends the thread back there with the stubs' `longjmp`. The
call then ends with a `RuntimeException` that says so, and the app runs on. The
report is in the log all the same, with `fault: contained` after it.

On Linux ARM64 the report also says `ARM64 syndrome access: read`, `write`,
`execute`, or `unknown`, decoded from the kernel's ESR signal record. A missing
or unrecognized record is unknown; this diagnostic does not change fault
recovery or memory permissions. To match a report to the executable, record
the SHA-256 and, if available, ELF build ID of the running process's
`/proc/<pid>/exe`, and retain that exact binary and its matching debug symbols.
Do not assume a later build with the same filename is the one that crashed.

On Linux, `Linux SIGSEGV reason` reports the kernel's `si_code`: `MAPERR` means
the address was not mapped, `ACCERR` means access was denied, and other codes
are reported without guessing. Executable guest `mprotect` requests also leave
a bounded trace line `mprotect result`: `ret` and `ge` are the guest result and
errno (errno is meaningful on failure); `c` records the commit attempt and `p`
the host protection attempt, including an RW fallback after failed RWX. `skip`
means no corresponding attempt. These are operation results, not a snapshot of
current permissions; a successful guest result need not mean execution was
granted.

Such code is that of a service's class scope, a dex whose loader's parents
include a service's loader (DroidGuard's VM, a `DexClassLoader` of Google Play
services'), or the platform's own on a thread a service's code started. What a
native library leaves behind when it is cut short stays: its own locks and its
globals. A thread a native library started itself has no guard, and a fault on
it still ends the app.

The same for the process's end such code asks for: `exit`, `_exit`, or
`exit_group` by number (an svc's trap, an svc at its hardware breakpoint, libc's
`syscall`, a Go library's led-out call) under a guard ends that call, not the app
(`mg_jni_exit_guard`): the thread goes back to the guard's `setjmp` -- from a fault's
handler by resuming its context at the stub `longjmp`, as a contained fault does --
and the call ends with a `RuntimeException` that says the code ended its process,
with its status. DroidGuard's VM ends its process so when it decides to: `mov r0,
#248; blx` its `syscall()` stub, with data after the call. On Android that ends
`com.google.android.gms.unstable` alone, and the app it served is told its service
died; here it ended the app (and every service hosted with it). Only from the
guarded call's own native code: where Java has been called again under the guard
(the runtime's top frame is another than as the call began), a jump back would
leave its frames behind, and the exit is made as before. An isolated process of
the app's (a pid of its own) ends alone as before (`process_exit`), and code
under no guard still ends the app. `test_droidguard_syscall` ends a guarded call
the three ways, by a stub of DroidGuard's shape, libc's `syscall` and `_exit`.

### Everything else that differs

Some apps overwrite libc entry points to install inline hooks. On ARM, `abort`,
`signal`, `bsd_signal`, `sysv_signal` and `sigaction` therefore resolve to separate
guest mmap pages, each with a relocatable Thumb NOP prefix and a tail jump to the
host implementation. Imports and dlsym see the same stable entry. A hook can copy
the prefix into a trampoline and resume the original without modifying Megler's
executable image. Each entry has its own page so protection changes do not affect
the other functions. The existing mmap write/execute handling applies; host text
still rejects executable mprotect requests. Other exports remain direct shims.

The ARM/Thumb guest test installs a sysv_signal hook, calls its copied original,
restores the entry, and temporarily replaces abort. It requests write access
before installation and removal and tests execution after an RWX request.
This passes under qemu; the Instagram run on Windows still needs verification.

| | Android (bionic, 32-bit) | Here |
|---|---|---|
| `pthread_mutex_t`, `pthread_cond_t`, `sem_t` | one 32-bit word each, statically initialised | implemented in that word, bionic's bit layout, waiting on its address (`WaitOnAddress`; a futex under Linux) |
| `wchar_t` | 32 bits, UTF-8 multibyte | all of `<wchar.h>` is this layer's own (Windows' is 16 bits) |
| `errno` | Linux numbers, per thread | the guest's own; host errors are translated |
| `struct stat`, `dirent`, `sigaction`, `tm` | bionic's layouts | filled in field by field |
| `FILE` | `__sF[3]`, 84 bytes apart, fields old headers read inline | this layer's own, with that layout at its start |
| `malloc`/`memalign`/`free` | one `free` for all; jemalloc's per-thread caches | every block has a header saying where the host's block starts; a thread that allocates fast keeps the small blocks it frees (4 KB and less, 32 KB of them at most) in a cache of its own, given back when it ends, and counts what it allocates there: threads that allocate at once wait neither for one word all of them add to nor for the host heap's lock (`bionic/mg_libc_mem.c`, "each thread's cache"; flag `no-malloc-cache`: none) |
| file descriptors | pipes, eventfd, epoll, sockets | this layer's own table; pipes and eventfds are implemented here, sockets are the host's behind it (see "The network") |
| paths | `/data/data/<pkg>`, `/sdcard`, `/proc/cpuinfo` | a mount table onto folders under `LocalState` (see "Files and the shared storage"); the `/proc` and `/sys` files code reads are made up |
| signals | delivered asynchronously | between the app's own threads they are: a thread in the middle of Android code is stopped, sent to the handler and put back (`SuspendThread`, `SetThreadContext`, the vectored handler); one that waits or sleeps in this layer is woken for it. Nothing comes from outside the process |
| a thread's stack | all there from the start; code moves `sp` by any amount and writes | Windows hands a stack out a page at a time, through a guard page that code built for Windows touches in order. Android code does not, and a write beyond the guard page ends the process with no handler run. So the whole stack is committed, down to a guard page of its own, the first time a thread is given a guest thread pointer (`mg_thread_whole_stack`) |
| `mmap`/`munmap` | any range of pages, unmapped in any pieces; an address asked for without `MAP_FIXED` is a hint, followed when that range is free | a reservation of the host's, which gives addresses back only whole: a region remembers which of its pages the app still has, decommits what is unmapped, and is released with its last page. A big reservation (anonymous, no access, 16 MB or more) on a 32-bit host is made of pieces of a megabyte, each a reservation of the host's, and a piece the app has unmapped all of goes back to the system at once, the region cut there: Chrome's linker reserves 192 MB for its libchrome.so (101 MB) and unmaps what the library did not take, and two such ranges kept 186 MB of a 2 GB process taken (0.1.0.782). Commit, protection and decommit go over the pieces a host allocation at a time, and `munmap` unmaps every region its range meets. Such a reservation, and a library's image, is made at the top of what is free (`MEM_TOP_DOWN`), apart from what comes and goes at the bottom, where Windows puts everything else: a process of the app's that ends leaves its copies' range there for the next one's, where small allocations had cut the ranges of two ended copies of libchrome.so into stretches of 17 MB at most (0.1.0.792). A hint is followed where the host can reserve the range (on its 64 KB granularity): Chromium's PartitionAlloc picks the addresses of its 2 MB super pages itself, and gave up (an out-of-memory crash) when every answer was the same place. On a 32-bit host the hint of a reservation (anonymous, no access, as Chromium reserves) is followed only next to a mapping of the app's, or for Go's runtime, or when the thread's last answer was given back untouched (the caller looking for a place); otherwise it only says how to line the mapping up, and the mapping goes where Windows has room: Chromium picks its pages' addresses at random over a gigabyte, and followed in Windows's 2 GB they scattered and left no stretch of 15 MB free (issue #38). Anonymous memory mapped with no access (`PROT_NONE`) is reserved and not committed until `mprotect` gives part of it access, and mapped again over itself with no access (`MAP_FIXED`) it is decommitted, zero when it comes back, as Linux has it: Windows charges committed memory against the app whether it is touched or not, and allocators such as PartitionAlloc reserve that way. A file mapped read-only and shared, from a descriptor opened read-only, is a view of the file itself (no memory of the app's); any other mapping of a file is a copy, and a shared one is kept in step with what is written to the file through any descriptor of it (`mg_mem_file_written`), as Bolt, LMDB and SQLite with `mmap_size` read what they wrote with `pwrite` through the mapping. So is one mapped with `MAP_FIXED` over memory of the app's, where it begins at the start of that reservation or goes on from where the copy of the file there ends (`fixed_file_join`): Realm reserves 64 MB with no access for its reader's view of a database and maps the file over it page by page, and read its commits there as zeros. Anonymous memory given back with `madvise` (`MADV_DONTNEED`, `MADV_FREE`) is decommitted and stays the app's: a page touched again is committed again, zero, by the fault handler, and one the system is about to write into (a read into it) before the call; PartitionAlloc and V8 give their free pages back so, and PartitionAlloc counts on them being zero |
| shared memory (ashmem, `memfd_create`, `ASharedMemory`) | every `MAP_SHARED` mapping of a region is the same memory | a section of the host's (`mg_section`: a pagefile-backed file mapping on Windows, `MapViewOfFileFromApp`; a memfd on Linux), of which each mapping is a view at an address of its own; the descriptor holds no view of its own, its read and write mapping what they copy for the copy (a view of its own took a region's size in address space once more while the descriptor was open: Spotify's WebView ended out of memory on an image of 126 MB). Chromium maps a region twice, once where it writes and once where it reads (Mojo's data pipes, which carry everything between its browser and its renderer); with each mapping a copy of the region, as mappings of a file still are, every page the WebView loaded arrived empty |
| address space | about 4 GB for a 32-bit process on a 64-bit kernel | 2 GB. An APK is read, never mapped; large textures an app uploads as plain RGBA8 are kept as DXT5 once it has asked for a great deal (and, while the process is short of addresses, those of 1024x1024 and more as BC1 or DXT5 at once), and ETC textures, which ANGLE would keep as RGBA8, go to it as BC1 or DXT5, their own size (`mg_gltex.c`); ASTC ones, which it has not at all, are decoded on their way and go as BC1 or DXT5 too (`mg_astc.c`). Go's runtime's reservations for its heap up front (512 MB and more) are refused, and it grows its heap as it uses it ("Go's heap's addresses", above). The Java heap gives the arenas a collection leaves empty back whole, and its collections' budget stays within a quarter of the free addresses beyond 192 MB; short of 128 MB free, every thread that allocates waits for them while they mark alongside, the others going on ([JAVA.md](JAVA.md), "When it runs"). The memory line of an app's log says the addresses free and the largest stretch, and the line after it ("addresses by kind") whose the private allocations are: the Java heap's arenas, a library's mappings or Go's runtime in one, a library's image, the runtime's frame stacks, the stacks for system calls, threads' stacks. As they run short (or the phone's limit for the app's memory does), the app is told so as Android tells a process whose memory runs low: onTrimMemory's RUNNING levels, and onLowMemory with a collection at the critical one ([JAVA.md](JAVA.md), "Memory") |

## Loading a library

`ld/mg_ld.c` follows Android's linker where that decides whether a library works: an
import is looked up first in the global group (libraries opened with `RTLD_GLOBAL`,
and those that loaded with them, or marked `DF_1_GLOBAL`), then in the importing
library's own scope (itself, then its `DT_NEEDED` closure breadth-first) and only
then in the system; dependencies are mapped, relocated and initialised first;
initialisers get `(argc, argv, envp)`.

An import that none of those has is looked for in every library of its kind loaded
so far, where Android would refuse to load the library at all -- but not a weak one:
Android leaves that 0, and the library looks before it calls. A weak import is
looked for only among the libraries of the load's root closure loaded so far (the
rest of bionic's local group). Discord Phoenix's `liblibdiscord_wasm_host.so`
imports folly's `sdallocx` weakly and calls it for a sized free when it is there;
React Native's `libreactnative.so`, which it does not need, exports a variable of
that name in its `.bss` (folly's pointer to the function, 0). Where
`libreactnative.so` had loaded first, the import was bound to the variable, and
the first sized free executed it: "access violation executing at pc ... in
libreactnative.so sdallocx", in ARM state, the variable's address being even
(0.1.0.758, a Surface 2). The guest libraries `libt_weak*.so` (`t_weak.c`,
`test_weak_imports`) are that case, the global group and a sibling's export.

One reservation holds `[island] image [island]`. Segments are committed read-write,
filled, relocated (REL, Android's packed APS2, RELR) and patched, and then each gets
its final protection: text becomes execute-read. Nothing is written to it again.
Standalone libraries and stored APK entries are read by offset, without
allocating another buffer as large as the file; compressed APK entries are
inflated into a buffer. Shared text and demand refill are included in the merged loader; their
Aurora device behavior has not yet been validated.
That order is what the app container allows: with the `codeGeneration` capability,
`VirtualProtectFromApp` turns a committed read-write page into an executable one,
and never both at once.

The guest's synthetic `app_process` ELF image supplies the same program
headers to the initial stack's auxiliary vector, `getauxval`,
`/proc/self/auxv`, `/proc/self/maps` and executable enumeration.
`/proc/self/stat` points back to the same initial stack. `DT_DEBUG` leads
to the executable and loaded libraries. System shims are described under
their library names by a synthetic ELF symbol image; their symbols retain
the same native addresses used by direct imports, not independent library
mappings.

### Code shared between copies, and filled as it is touched

The following describes the upstream implementation and its upstream
measurements, not results from the merged Aurora runtime on a device.

An app's processes are scopes of its one Windows process (`megler.Processes`), and
each scope loads copies of its own of the app's libraries. Microsoft Edge's renderer
runs in processes of its own; each copy of its `libchrome.so` (222 MB) was committed
read-write, read from the APK, patched and protected: about 230 MB of private memory
per copy, and the browser with two renderers came to 2.01 GB on a Lumia 950 XL,
which Windows ended. The design (`ld/mg_ld_text.c`):

- **What is shared.** A library's PT_LOADs that are not writable -- code and read-only
  data, as the patcher leaves them -- from the image's first page up to the view
  granule (`MG_VIEW_GRANULE`, Windows' 64 KB) below its first writable page. That span
  is a section's (a pagefile-backed file mapping, a memfd under the tests), a "text",
  and each copy maps it with copy-on-write views at its own address: a page an app
  writes into becomes its own, as Linux's `MAP_PRIVATE` has it. What relocation and
  the process write stays private: the writable segments, the pages past the span,
  the islands.
- **Why patched code can be shared.** The patcher writes nothing that depends on where
  a copy is, but for 32-bit ARM's absolute words (a rewritten PLT entry's thunk
  address, a far piece's way back): a branch to the island is relative, and the island
  is at the same distance in every copy (the layout is the file's); a system call's
  piece and a read of `CTR_EL0` likewise; the core's own addresses are the same for all
  copies of one process. Those absolute words are told to the loader
  (`mg_patch_abs`); the granules that hold them are private to every copy, filled with
  the words moved by the distance between the copies.
- **The first copy** is patched as before, in a reservation of the span of its own,
  but right after it is read and before relocation (relocation writes nothing into the
  span; a library with text relocations keeps its private copy). The patch is then
  recorded against the file -- the bytes it changed, the absolute words, the islands'
  code, its traps and counts -- the text is made, and the span's reservation is
  swapped for the text's views. **Another copy** with the same bytes (its APK's path,
  the entry's CRC-32 and size), the same layout and the patcher's same flags maps the
  views and is not patched: its islands are the first copy's, its traps the first
  copy's, moved.
- **Filled as touched.** A text whose library can be read again (an APK's stored
  entry, a file of its own -- the Android root's, or the app's loaded by its path or
  found in a folder of such) is not filled at all at first: its views'
  pages are no-access, and the first access to one -- an instruction's fetch, a read of
  its data, by guest code, the core or Windows' own code in the process -- faults; the
  fault handler reads the page from the file through a writable view of the section,
  puts the patch's bytes over it, and gives that copy's page its access. Other threads
  wait on the text's own lock (never one of the loader's); a page another copy filled
  is only given its access. Before the system itself reads an app's buffer (a file's
  or a socket's write) the pages of it not filled yet are filled
  (`mg_mem_set_before_system_read`). Not on x86_64 Windows, whose exceptions are laid
  over System V's red zone, and not for a library of Go's, whose goroutines' stacks are
  a few kilobytes: their texts are filled whole when made.
- **A library that is a file of its own** is read where it is, a piece at a time,
  through a handle the loader keeps for its fills (`lib_source.fh`,
  `open_lib_file`): it was read whole into a buffer, and an app's own file (not the
  Android root's) kept a private copy of its image. Facebook's SoLoader loads
  `libcoldstart.so` (35 MB) and `libscrollmerged.so` (19 MB) from `lib-compressed`
  in its data folder by their paths: a 35 MB buffer of addresses for a moment at
  every start, and 54 MB of private memory of every page of their code (0.1.0.877,
  "native libraries 55 MB"). As Linux's linker maps the file, a write over a
  library loaded changes what is filled of it later; a file deleted stays readable
  through the handle (`mg_path_unlink` moves a file in use aside). Its text is the
  copy's own (no CRC-32 known: not shared with another scope's copy), and its
  section is charged whole as any text's (see Commit below): what it saves is the
  memory of the pages never touched and the buffer. `test_shared_text` loads
  `libt_text.so` by its path, deletes the file and runs it.
- **Pages of no segment's.** A library linked for 16 KB pages (the NDK's
  `libc++_shared.so` since r27, `-z max-page-size=16384`) has its code 16 KB past its
  read-only data: three pages between them in the span belong to no segment. A copy
  never commits them (no access, as bionic leaves them), and a text filled whole is
  written from its segments' pages alone, the rest of the section zero; reading the span
  whole ended HŽPP at every start on x86_64 Windows (0.1.0.825), where React Native's
  `libfbjni.so` needs that `libc++_shared.so`. `mg_tests --load` with
  `MG_TESTS_LOAD_LIBS=<apk>` takes the libraries from that APK's `lib/<abi>/`, as an
  app's are, their texts made as the app has them (from a folder alone a library has
  none on x86_64 Windows).
- **Windows 10 Mobile 1703** has no placeholders and no `MapViewOfFile3`: a view goes
  only where nothing is reserved, and part of a reservation cannot be given back. So
  such a library's addresses are found as one range, given back, and reserved again at
  once in parts -- the island below, the span, the rest -- again elsewhere should
  another thread take some of it meanwhile. Views of a section that run code may be
  refused in an app container: probed once (`mg_section_code_views`), and where they
  are, every copy stays private, as before. A library placed in the app's own
  reservation (`android_dlopen_ext`, Chromium's linker on 32-bit) keeps its private
  copy: that reservation is not the loader's to cut.
- On Linux, including Aurora, `mg_section_code_views` checks once that a private
  `memfd` mapping created with no access can be filled through the descriptor,
  changed to RX and read back. If not, the loader keeps private copies before
  replacing any library's image, for both eager and on-demand loading.
- The flag `ld-private-copies` keeps every copy private, to compare; the flag
  `ld-no-demand` fills every text whole when it is made.
- **What a page fault does here.** The fault handler asks the loader first
  (`mg_ld_text_fault`, before anything that takes a lock or says something):
  the copy's span is found in a list read with no lock, the page filled under
  the text's lock, the faulting copy's page given its access, and the access
  made again. A thread that faults on a page another thread gave its access
  meanwhile tries again, unless the page's access does not allow what it did
  (a write to code, a jump into data): that fault is not the loader's. A page
  the app takes over (`mprotect` of its library's pages, an `mmap` over them:
  `mg_ld_text_settle`) is filled first, and from then on its access and its
  faults are the app's; written, it becomes a copy of its own.
- **A library another thread is still linking.** A library is in
  `/proc/self/maps` from the moment it is mapped (the loader lists it before
  its dependencies load), and its code is the app's only once it is relocated,
  patched and protected. An app's thread that changes the access of its pages
  in between waits in `mprotect` for that (`mg_ld_wait_linked`, ten seconds at
  most; never the loading thread itself), and then gets what it asked as for
  any library: Asphalt 9's mod menu (`libXaViewMenu.so`) reads maps every
  second from a thread of its own until `libAsphalt9.so` is there, then
  patches its code with `mprotect(PROT_READ | PROT_WRITE | PROT_EXEC)` and
  `memcpy`, the answer unread; `mprotect` had taken the page for the host's and
  refused it, and the `memcpy` ended the game at its start whenever its
  second came while the main thread was linking (0.1.0.836). The log says
  "ld: libX.so was being linked: a thread of the app's that acts on its pages
  waited N ms for that to end".
- **Commit.** Windows 10 Mobile has no pagefile, and what an app commits is
  what it may use. A text's section is committed whole when it is made, and
  charged to the process that makes it (its "shared commit": a 200 MB section,
  +200 MB at once, on Windows 11) -- once for every copy; its pages take
  memory only as they are filled. The copies' views are mapped read and
  execute, which is charged nothing: a copy-on-write view
  (`PAGE_EXECUTE_WRITECOPY`) is charged its whole size to the process as it is
  mapped, and given back only as its pages are made no-access or read-only. A
  page an app makes writable is made copy-on-write then, a page at a time
  (the host keeps which views are texts': `copy_view`). A section reserved
  instead (`SEC_RESERVE`) would charge only what is filled, but it is not safe
  without placeholders, which Windows 10 Mobile 1703 does not have: a page
  committed through the writable view shows in every view at once, before it
  is filled, a view's pages cannot be made no-access before they are
  committed, and a view mapped no-access cannot be given access later (all
  three tried on Windows 11) -- another thread would read the page half
  written. The memory line says the commit as Windows counts it: "commit N MB
  private and M MB of the sections it made".
- **What is said.** The first copy: "ld: libX.so: N KB of its code and read-only
  data in a section its copies in other scopes share, filled as it is
  touched"; another copy: "N KB of text shared with scope S's copy (M KB of it
  filled so far), K KB its own"; the memory line, "native libraries N MB, and
  their code and read-only data X MB filled of Y MB, Z MB more mapped by their
  copies in other scopes", and a line of its own of the largest texts ("java:
  memory: libraries' code: libX.so N KB of M KB filled as touched, C copies").

`mg_tests` checks it with `libt_text.so` (`guest/t_text.c`: 96 functions a
page each, 128 KB of read-only data, a thread-pointer read on a page of its own
and one across a page's end, a system call of its own, a read of `CTR_EL0`, a
call through the PLT) loaded from a stored APK in two scopes
(`test_shared_text`): the first copy has 8 KB of its 536 KB filled once loaded
(qemu-aarch64; 4 KB pages), all of it once run; the second maps the same pages
with 4 KB of private memory of its own (8 KB on 32-bit ARM: its PLT's
granule), and runs on what the first filled, nothing more read; each copy's
end gives its views back, and the text goes with the last; a third copy, of a
text of its own again, is run by eight threads at once from its first touch.

An island is the library's own bit of executable memory, within a branch's reach
(16 MB) of its text: the thread-pointer trampolines, the PLT thunks, and a stub for
every import nothing provides (it logs the name when called and returns zero, so a
missing function is a line in the log and not a crash at load). The library's line
as it loads names those imports, each once however many relocations ask for it, as
many as the line has room for and then how many more ("ld: libjabe.so: 1 imports
are not provided: killpg"), where DANA's log (0.1.0.678) said only how many.
`mg_tests` checks it on the guest libraries `libt_unres.so` and
`libt_unres_many.so` (`guest/t_unres.c`).

Memory an app asks for as writable and executable at once (a JIT's code heap) cannot
exist. Such a region is writable until something executes in it and executable until
something writes to it: the fault handler flips the page.

So is a page of one of the app's own libraries asked for so: an inline hook patching
the app's code. Instagram's `libdistract.so` hooks a function of its
`libc++_shared.so`; the page stayed executable only, and the app ended on the
write. Up to 64 such ranges are kept (`g_wx_code` in `bionic/mg_libc_mem.c`), never
given back, as a hook stays as long as its library. Executable access to Megler's
own code is still refused (above).

The guest test `t_own_code_hook` hooks a function of its library on a page of its
own, runs it, restores it and runs it again. Code that writes to its own page
needs a write fault told from an execute fault: Windows tells them apart, and a
real ARM Linux kernel by the fault status in the signal's context; qemu-user
leaves that status 0, so the Linux host takes a fault there that is no fetch,
at an address `write(2)` can read out of, for a write (`host/mg_host_posix.c`):
libAppGuard.so (Ark ReCode's) makes its own code writable and executable and
writes it, and the write, taken for a read, ended the app under qemu. A 32-bit
Thumb instruction whose second halfword is on the next page faults at that
page's first byte, the pc 2 bytes before it: a fetch too.

**What a hook changed.** What such a page held when the app asked for it writable
is kept until the app makes it not writable again; then the log says each span the
app changed, by library, function and offset, with the bytes before and after:

    mprotect: the app changed 2 bytes of its code at 0C72BDEC (libc++_shared.so+0x1bdec __wrap___cxa_throw+0x0): fade, was 70b5

The flag `trace-hooks` also says the first 128 bytes of memory the app mapped
writable and executable at once as it makes them executable only: a hook's
trampoline (and a JIT's code, which is why it is a flag).

**Traps for the app's SIGILL.** Facebook's `libdistract.so` (Instagram's) does not
put a jump at the start of the function it hooks: it puts `udf #0xfa` there, and
its SIGILL handler, called through `libsigmux.so`, finds the hook by the
ucontext's pc and moves the pc to it (registers otherwise untouched). The
trampoline it builds holds the overwritten instruction and a jump back. On the
phone, Windows keeps Thumb's `udf #0xf8` to `#0xff` for its own uses: `udf #0xfa`
in an app's code reached no fault handler, and the thread went on at the next
instruction with r0 to r2 changed. Instagram's own test of its `__cxa_throw` hook
(`liblyramanager.so`, right after hooking) then went into the function with
garbage for its arguments and ended writing through it.

So when the app makes a library page not writable again, an undefined
instruction it wrote there, alone (the halfwords on either side as they were; for
ARM's `udf`, the words), is taken for its trap and recorded (`g_app_traps` in
`bionic/mg_libc_mem.c`, up to 256), and one of the system's `#0xf8` to `#0xff` is
made `udf #0`, which reaches the fault handler as any other. A fault at a recorded
trap, still there, is the app's SIGILL (`mg_signal_fault` in
`bionic/mg_libc_misc.c`): its handler, one that takes a siginfo, is called on the
faulting thread, inside the fault handler, with a siginfo (`ILL_ILLOPC`, the pc) and
a ucontext laid out as bionic's for ARM (registers from 0x20, pc at 0x5c, cpsr at
0x60), and the thread goes on with the registers the ucontext then holds. This is
the one fault delivered to a guest handler; the others stay this layer's to repair
or report (`mg_core.c`). A trap the app writes and later reads back reads `udf #0`.

The guest test `t_trap_hook` hooks a function so, Thumb's `udf #0xfa` in the Thumb
library and an ARM `udf` in the ARM one, with a handler that moves the pc as
libdistract's does, calls it twice and restores it.

**A library that unpacks its code in place.** A packer's stub can be a library's
init function: UPX's layout for a shared library, and that of Ark ReCode's
`libil2cpp.so` (Bangcle's mark in its stub; its `libAppGuard.so` and
`libappsec_hg.so` are packed the same way), an executable segment of its own past
the library's data, named its `DT_INIT`. Until it has run, the library's other code
is the packer's bytes; the stub (ARM code, its own `svc 0` stubs: mmap2, mprotect,
cacheflush, munmap) copies 1.4 MB of them out, asks for the whole image up to its
last code page writable and executable (63 MB), inflates 5 MB of code in place,
XORs 46 MB past it with a key, and asks for it all back as read-execute. Three things
here went wrong with it on 0.1.0.844, where the game stood on "Starting…" for good:

- the loader walked those bytes as code and made two of them traps (a Thumb
  `svc 0` with `r7` set before it), one in what the stub inflates and one in what
  it XORs, which garbled the unpacked code. Now the executable segments before such
  an init function's are not walked as the library loads: their pages are marked
  packed (`mg_lib`'s `packed`, as x86's code that reads as enciphered is) and walked
  when the app makes them executable again (`mg_patch_unpacked`) -- by mprotect, or
  at a page's first run where the stub never asks for its code back as
  read-execute, as `libAppGuard.so`'s does -- as code an app writes into memory of
  its own is: its system calls with a stub's shape made traps, kept by address
  (`arm/mg_patch.c`, `mg_patch_packed_by_init`);
- on Windows the first mprotect was refused whole -- the range runs from the
  library's text, a copy-on-write view its copies share, into the image's own
  memory past it, two allocations -- and mprotect said nothing of it; each page the
  stub then wrote faulted and was made writable alone, and each fault asked
  VirtualQuery about its page, which Windows answers by walking the page tables to
  the end of the run of pages like it: the rest of the view. 13000 faults, each a
  walk of what was left: 96 s on the HP Elite x3 in Windows' kernel before the stub
  ran on. `mg_mem_protect` now gives such a range its access an allocation at a time,
  the view's as copies (`PAGE_WRITECOPY`) (`host/mg_host_win32.c`, `by_allocation`);
- the account of what the app changed looked the library's symbols up (a walk of
  its 5400) for each of the 25 million halfwords that changed, as it looked for
  traps among them: minutes in Megler's code after the unpacking. It looks them up
  for what it says alone now.

`test_unpack_in_place` (every guest processor) rewrites `libt_text.so`'s table and a
function between one mprotect over all its code and read-only data and one back,
and counts the lookups; `test_packed_by_init` (32-bit ARM) checks the rule on
`libil2cpp.so`'s program headers and walks `libt_text.so`'s code, loaded as a
packer's, once it is made executable again; the host's test makes a view and the
memory after it writable and read-execute again in one call each.

## Graphics

ANGLE turns OpenGL ES into Direct3D 11, and most GLES calls are bound straight to
ANGLE's functions. This layer adds the display, the window, and the float adapters.

- The display is made as an ANGLE Direct3D 11 display, falling back to feature level
  9_3, which most Windows phones are. At 9_3 ANGLE gives OpenGL ES 2.0 only. Where
  the graphics processor is below 9_3 -- a Surface RT's or a Surface 2's 9_1, which
  ANGLE cannot use (docs/RT.md) -- and only there, a third attempt makes it on WARP,
  Direct3D in software: OpenGL ES, slowly. No phone is below 9_3.
  The WebView's Chromium, whose GPU thread draws while the app's threads do, gets a
  second display with a Direct3D device of its own (`eglGetDisplay` called from
  `libwebviewchromium.so`): ANGLE's Direct3D 11 renderer, one to a display, does not
  take two contexts of one display drawing at once (docs/JAVA.md, "A display of its
  own").
- The threads of an app's own that draw on one display at once take turns
  (`ndk/mg_egl.c`, "turns"): each call of EGL's and OpenGL ES's holds the
  display's lock, and a thread's context is made current again when another's was
  last. The turns go round: a thread whose calls have had the display for 4 ms
  while another waits lets that one in, and a swap lets go of its turn while it
  waits for its pacing or for the shell to take its frame
  (`mg_egl_turn_pause`). Up to package 681 a thread drawing without a pause kept
  the others out, and a swap held them out for the sixtieth of a second it slept:
  HERE WeGo's map's render thread and Flutter's raster thread (the app's whole
  interface) shared the display so. Tested under qemu (`mg_gl_tests.c`,
  `test_turns_fair`; the natives app's stack, a call of another thread's going on
  while a frame is handed over). The layer's own calls of ANGLE take the turn
  too, and a make-current of its own tells the turns whose context ANGLE has
  current: every make-current resets the state manager the display's contexts
  share. Up to package 815 the WebView's functor took its pbuffer's keyed mutex
  back after the shell's copy (`mg_egl_keyed_mutex_back`) in no turn, and
  Chromium's GPU thread drew on with no program in ANGLE's state manager (Play
  Store's sign-in, Lumia 950 XL; `test_turns_keyed_back`).
- The app's window is an `ANativeWindow`; its window surface is a pbuffer over a
  texture the shell provides, on ANGLE's own Direct3D device. `eglSwapBuffers` hands
  the finished frame to the shell, which copies it to its swap chain's back buffer
  and presents. The shell owns the swap chain because it has to live on a
  `SwapChainPanel` in the app's XAML.
- `ANativeWindow_setBuffersGeometry` sets the size frames are rendered at, as on
  Android.
- The surface can change size while the app runs (`megler_set_surface`: a PC's
  window resized, a phone turned; `run/mg_run.c` keeps it as `mg_run_surface`,
  which every driver reads). A pbuffer over the shell's texture cannot grow, so
  a NativeActivity's window is made again at the new size -- `onNativeWindowDestroyed`,
  then `onNativeWindowCreated` with the new window, as Android does when an
  activity's surface is made again, which `android_native_app_glue` answers with
  a new EGL window surface (a new texture of the shell's, `acquire_target`) --
  then `onContentRectChanged` and `onConfigurationChanged`; it is never
  relaunched, its library being loaded once in the process. Unity is given its
  surface again (`nativeRecreateGfxState`, as UnityPlayer does when its
  SurfaceView changes). The JNI's `Display`, `DisplayMetrics` and the NDK's
  `AConfiguration` say the new size and rotation; a screen turned upside down
  changes only the rotation. `Activity.setRequestedOrientation` through JNI goes
  to the shell (`megler_display_host`). A Java app's side is docs/JAVA.md's
  "The screen resized and turned".
- In a Java app, the window of a `SurfaceView`'s `Surface` (from
  `ANativeWindow_fromSurface`) is drawn on as the view would be from Java:
  "Native code on a SurfaceView", under "OpenGL ES from an app's Java" below.
- Hardware buffers (`AHardwareBuffer`, `ndk/mg_ahb.c`) are memory of the layer's
  for the CPU and, from the first EGL image of one
  (`EGL_ANDROID_image_native_buffer`), a texture of ANGLE's made for it in a
  context of the layer's own, on a thread of its own that keeps that context
  current (`ndk/mg_egl.c`; one of each for each display, the buffer's texture on
  the display of its first image); the image is an image of that texture
  (`EGL_KHR_gl_texture_2D_image`). A lock for reading reads the texture back
  when the graphics processor may have drawn into it; an unlock after writing
  uploads what was written. A buffer is laid out as Android's `GraphicBuffer`
  is on 32-bit ARM, its `ANativeWindowBuffer` two words in, where ANGLE looks.
  Chromium's WebView draws a page's canvases and WebGL into them.

*Proven:* the EGL and GLES plumbing, against a stand-in; and on a phone, that ANGLE
loads from the package and makes a display and a context (Direct3D 11 at feature
level 11_1 and OpenGL ES 3.0 on an Adreno 530; the device probe prints these and
which texture formats there are). *Expected:* the window surface over the shell's
texture and everything after it, up to the picture on the screen. Configurations
that are alike in every attribute can differ in channel order, which decides whether
ANGLE takes the texture, so the surface is made with the first candidate that
works, the app's own first.

There is no Vulkan on Windows 10 Mobile, so apps that need it cannot run.

### Mesa's freedreno, chosen per app

Windows 10 Mobile's package (`tools/build-appx.sh arm`; not Windows RT's, the desktop's or the Xbox's) carries a second
OpenGL ES beside ANGLE: Mesa's freedreno over D3DKMT (`drivers/mesa-arm32`, built by `tools/build-mesa-arm32.cmd` from
OpenGLES-For-Windows-Phone's source beside it, `drivers/mesa-arm32/src`, and Mesa 26.2.7) -- and so does the ARM64
package, for Windows 10 Mobile's arm64 builds (the Lumia 950 and 950 XL), with the same source built for ARM64
(`drivers/mesa-arm64`, `tools/build-mesa-arm32.cmd arm64`), offered on a phone alone (the ARM64 PCs that share that
package have Snapdragons Mesa's D3DKMT core does not know: `shell/AppPackage.cpp`, `mesaChoosable`) -- which draws
on the phone's Adreno itself through Windows 10 Mobile's kernel-mode graphics driver instead of turning OpenGL ES into
Direct3D 11. Which of the two an app draws with is a setting, **Graphics** (`megler.gles`, `app/Megler/shell/Graphics.h`,
`ui/SettingsScreen.cpp`): Megler's for every app, and each app's own over it ("As in Megler" at its top), shown only where
Megler's package has Mesa. ANGLE is the default; a package built with `MEGLER_GLES=mesa` makes Mesa the default
(`gles-default.txt` in it), one built with `MEGLER_GLES=angle` has no Mesa and no setting.

- **Side by side.** ANGLE's DLLs keep their names at the package's root; Mesa's are `libEGL_mesa.dll`,
  `libGLESv2_mesa.dll` and their driver `libgallium_wgl.dll`, which the other two import and Windows finds beside them.
  Not a folder of their own with the same names: Windows takes a DLL asked for by name for any module of that name loaded
  already, and ANGLE's `libEGL.dll` imports `libGLESv2.dll` by name, so a Mesa loaded first would have stood in for
  ANGLE's. With names of their own a Mesa that loaded and then failed can stay loaded (a driver that has begun is not
  let go of safely) while ANGLE loads as ever.
- **One per process, chosen at the start.** The shell reads the app's choice as it starts it
  (`player/Session.cpp`) and gives it to the core (`megler_run_config.gles`); the core loads that library at the first use
  of EGL (`ndk/mg_egl.c`, `mesa_load`). A process cannot have both: an app's libraries bind their OpenGL ES functions to
  the host's as they are loaded, before they ask for a display. So Mesa is taken only once it has passed everything that
  can fail -- its three DLLs in the package, a graphics processor that is an Adreno (Qualcomm's vendor id 0x5143 or
  "Adreno" in the name DXGI gives; the flag `mesa-any-gpu` leaves that out), both DLLs loaded, its default display made
  and initialized -- before any function of it is handed out; anything short of that, and the app draws with ANGLE, the
  log saying why in one line: `egl: Mesa's freedreno was asked for, ANGLE instead: <why>`. Taken, it says
  `egl: OpenGL ES is Mesa's freedreno, as the app's setting asks: EGL x.y, on <the GPU>`. `megler_gles` tells the shell
  which it came to.
- **Mesa's own diagnosis, by the flag `mesa-diag`.** Megler's patch to it (`megler-0025`, drivers/mesa-arm32/README.md)
  leaves off what the project had always on: a vectored exception handler for the whole process, put in front of
  Megler's own, which unwound and printed on every guest fault, hardware breakpoint and thread stop Megler takes through
  exceptions, and log files in `%TEMP%`. The flag (in `LocalState\flags`, or `Pictures\Megler\diag\<package>\flags`)
  asks for both as `mesa_load` loads Mesa, in the process's environment before its DLLs load (`MESA_CRASH_HANDLERS=1`,
  `MESA_LOG_DIR` the data folder: `mg_host_setenv`), the log saying so; the driver's `fdkmt.log` (its allocations,
  submits and waits, a line every 2 s) and `fd_egl_share.log` (the shared pbuffers it could not make) then sit beside
  `megler.log`, and the package's log copies take them along (`shell/LogMirror.h`: Save All Logs; `shell/PicturesDiag.h`);
  so do the first two dumps of a hung GPU's command buffers (`FDKMT_DUMP_HANG=1`, which the flag sets too:
  `fdkmt_hang_1.bin`, `fdkmt_hang_2.bin`, the core's `dump_hang`, written where `MESA_LOG_DIR` is), for whoever reads PM4.
- **What fits a 32-bit process, LV's patches 0025 to 0035.** A game the size of Asphalt 9 filled the 2 GB of the
  app's process and the Qualcomm kernel driver's allocations on Mesa. LV's patches keep less of it: NIR released once a
  shader is compiled and GLSL's kept serialized between links (some 370 MB of Asphalt 9's), small buffers, rings and
  shader binaries suballocated from 4 MiB blocks (the kernel refused at some 3000 allocations a process), texture and
  shader blocks mapped for the CPU only while used, no binning-pass work while rendering is in system memory, and
  glthread (OpenGL's state and draws on a worker thread of Mesa's) with a5xx's program state emitted from a cache.
  Their switches are the variables of drivers/mesa-arm32/README.md (`IR3_RELEASE_NIR=0`, `FD_D3DKMT_HEAP=0`,
  `mesa_glthread=false` ...), set by `mesa-env-<NAME>=<value>` below. Under `mesa-diag`, `fdkmt.log` also has a
  `fdkmt mem:` line every 10 seconds (`FDKMT_MEMSTATS_S`): the D3DKMT core's buffers, mapped, imported and cached, the
  heap, Mesa's own malloc, shaders and programs. Not without the flag: it walks the process's heap, holding every
  malloc of the app's while it goes. A buffer that cannot be allocated is said in the log in any case, with the kernel's
  video memory budget (`mesa: fdkmt: alloc FAIL ...`).
- **LV's patches 0036 to 0063, with which Asphalt 9 ran at 30 to 50 frames a second on LV's phone.** GMEM (tiled) rendering by default, always
  with hardware binning on Windows (a GMEM pass without it hung the GPU at random), the tiles kept out of the CCU caches
  at the top of GMEM, a pass that cannot be binned sent to system memory; a5xx's autotune choosing GMEM or system memory
  for each render target; `u_threaded_context` for a5xx (Mesa's own work on a thread of its own, constant buffer 0
  uploaded by the frontend: 15 to 20 % more frames); no wait for the GPU on a context switch or a fence's wait; a shader
  cache on Windows (0037, 0047: a file a key, keyed by a hash of the compiler's sources, in the app's data folder's
  `mesa-cache`, which Megler empties at an app's start once it is over 256 MB, as that kind evicts nothing:
  `mg_egl_mesa_cache_bound`); Mesa's own heap for its allocations (the GL thread had waited for the process heap's lock);
  and in the D3DKMT core, allocations destroyed on a thread of their own, spare 4 MB blocks made ahead, residency waited
  for by the GPU rather than the CPU. Their switches are drivers/mesa-arm32/README.md's (`FD5_TC=0`, `FD5_AUTOTUNE=0`,
  `FD_MESA_HEAP=0`, `FDKMT_ASYNC_RESIDENT=0` ...), and files in the app's `%TEMP%` (`fd_tc_off.on`, `fd_sysmem.on` ...).
- **GMEM tiles by default, system memory by the flag `mesa-sysmem`.** The project's patch 0017 had Mesa render every
  batch in system memory (bypass) on D3DKMT: in GMEM, the tiled rendering an Adreno is made for, the GPU hung in some
  25-35 % of dEQP's `color_clear` runs, the KMD ending the packet after 2.5 s (a TDR), and GTA: Vice City within half a
  minute. One cause was the D3DKMT core's: it gave each piece of a pass's growable command stream its own DMA packet,
  between which the compositor's work ran; it submits them as one now (drivers/mesa-arm32/src/ISSUES.md, 1). The other,
  LV found, was a GMEM pass without hardware binning, which hung the GPU even with one bin: their 0036 bins every pass
  on Windows and makes GMEM the default again, 0057 sends a pass that still cannot be binned to system memory. The flag
  `mesa-sysmem` sets `FD_D3DKMT_GMEM=0` before Mesa loads (every batch in system memory, to tell a fault of GMEM's from
  another), the log saying `egl: the flag mesa-sysmem: ...`; `mesa-gmem` sets `FD_D3DKMT_GMEM=1`. That binning is
  a5xx's alone: Mesa's a4xx bins only a pass of more than two bins, so its small passes would be GMEM without binning,
  and the one Adreno 430 that ran Mesa hung the GPU on a game's first submit; Megler's `megler-0032` has an Adreno 4xx
  render in system memory unless `mesa-gmem` asks for GMEM.
- **Mesa's errors in the log, always.** What Mesa says of its errors goes to its C runtime's stderr (`mesa_log`, its
  D3DKMT core's failures with their NTSTATUS, EGL's warnings), which an app's process has nowhere to go. Its DLLs, which
  take the standard handles as they load, are given a pipe of the host's as their stderr while `mesa_load` loads them
  (`mg_host_stderr_to_log_begin`, `_end`), whose lines the log takes as `mesa: <line>` (2000 a process at most, then
  counted); warnings and errors (`MESA_LOG_LEVEL=warning`; Mesa's default, information too, under `mesa-diag`). A
  texture GTA: Vice City's map could not be given memory for ended the game, its reason lost (package 745).
- **A lost device ends the drawing, as on Android, and then the app.** Mesa has one D3DKMT device a process (its WGL
  screen is the process's), and once the kernel has reset it -- the GPU hung, a fault -- every submit is refused
  (`0xc01e0200`) and keeps what it used: the refused submits' fences never pass, so their buffers are never free again,
  and Mesa's d3dkmt backend counts no faults, so the app was told nothing. Royal Revolt 2 on a Lumia 950 XL's Adreno 430
  (0.1.0.826) hung the GPU at its first frame and went on at 55 frames a second into the lost device, 100 MB more every
  10 s (4 MiB heap blocks of Mesa's), until the process had no addresses left. Every line Mesa writes on its stderr
  also goes to `mg_egl_mesa_said` (`mg_host_stderr_watch`): the core's `fdkmt: device lost (...): execution state <n>`
  (hung, reset, a fault: not 1, active) or `fdkmt: device lost for good (...)`, a `SubmitCommand` refused with
  `0xc01e0200` or `0xc00002b6`, or -- where the core says nothing of its refused submits -- Mesa's
  `fd_kmt_submit failed: -5` three times. From then on (`ndk/mg_egl.c`, "a lost device") the app's contexts are lost as
  Android's after a GPU reset: `eglSwapBuffers` and `eglMakeCurrent` of a context say `EGL_CONTEXT_LOST`,
  `glGetGraphicsResetStatus` `GL_UNKNOWN_CONTEXT_RESET`, `glGetError` `GL_CONTEXT_LOST` once to a thread whose context
  went; a thread's context is let go of at its next `eglSwapBuffers`, `eglMakeCurrent`, `glGetError` or
  `glGetGraphicsResetStatus` (`mg_egl_lost_take_current`: the calls that run through Megler's own code on Mesa, where the
  rest may go to Mesa straight, through no thunk), so that its calls go nowhere from then on (Mesa's functions with no
  context do nothing) and nothing more is submitted -- a frame's draws until its swap still reach Mesa, and are refused
  there; a new context is refused
  (`EGL_BAD_ALLOC`: it could only draw into the same device). The app's Java says the same (MeglerEGL, through
  `EGLNative.error`), and a GLSurfaceView's thread lets its surface and context go and throws, as Android's GLThread
  does when it cannot make a context again. The log says it once (`egl: Mesa's graphics device is lost (...)`, with the
  memory), then the refused calls at 1, 10, 100...; 10 s later (`mg_egl_lost_grace_ns`) the app is ended with the
  reason, unless it ended itself (`mg_run_stop_because`: on_exit's reason and `megler_last_error`). What Mesa itself
  should do -- report the loss (`FD_CTX_FAULTS`), let the refused submits' buffers go, stop submitting --
  drivers/mesa-arm32/README.md, "A lost device, and the Adreno 430".
- **A GPU the D3DKMT core was never verified on: a journal on the disk, a self-test, and ANGLE after a failure.** The
  Lumia 950 XL's Adreno 430 on Windows 10 Mobile 15254 arm64 (WOA's desktop qcdx) restarted the whole phone at
  Minecraft's first frames on Mesa (0.1.0.908): the end of `megler.log`, and Mesa's shader cache written seconds before,
  came back as zeros, written and never on the disk. For a GPU `gpu_table.c` has as not verified (8994, 8992) the core
  writes each step of bringing it up into `LocalState\fdkmt-steps.txt` and flushes it before the next (`mesa_load` sets
  `FDKMT_STEPS_FILE`): the adapter, its driver, WDDM, the GPU MMU's address bits, the device and context, the first
  allocations with their GPU addresses, its own self-test -- NOPs, then CP_MEM_WRITE of a word it reads back, each waited
  for 3 s; failing it fails Mesa's display, and the app draws with ANGLE -- and the first submits, the first six dumped
  with their command buffers in `fdkmt-submit-<n>.bin` before the kernel has them (`tools/fdkmt-dump.py` prints them as
  PM4), until `ok:`, `failed:` or `closed:`. At the app's next start `mesa_load` reads it (`mesa_journal`): one that did
  not end well goes into the log line by line and the app draws with ANGLE -- the start before took the phone or the app
  down, or failed -- at every start until the flag `mesa-retry`, or until another package of the app (an update) tries
  again; flags `mesa-steps`/`mesa-no-steps` and `mesa-selftest`/`mesa-no-selftest` set them for any GPU or none. The log
  copies take the journal and the dumps. An a3xx's or a4xx's buffers are mapped below 4 GB (their command streams' GPU
  addresses are 32 bits).
  drivers/mesa-arm32/README.md, "The Snapdragon 810 restarts the phone".
- **Mesa's own switches, by flags `mesa-env-<NAME>=<value>`.** Each sets that variable in the process's environment
  before Mesa's DLLs load (`FD_MESA_DEBUG=gmem`, `FDKMT_DEBUG=1`, `FD_MAX_BATCH_DRAWS=...`: the switches the project's
  patches and Mesa read, drivers/mesa-arm32/README.md), the log saying `egl: Mesa's environment: NAME=value`. Set through
  the Device Portal (`tools/phone-flags.py --app <package> set mesa-env-FD_MESA_DEBUG=gmem`): `=` is not among the
  characters a flag in `Pictures\Megler\diag` may have.
- **A GPU Mesa was never tried on, by the flag `mesa-probe`.** LV's checks of a new GPU (the D3DKMT core's README:
  kmtquery, kmtctx, kmtalloc, fdkmt_probe, egltest) are console programs; a phone runs none, so Megler makes them at the
  core's start, in whatever process has the flag -- Megler's own, opened once, is enough -- on a thread of the host's
  (`host/mg_kmt_probe.c`): (1) each adapter's type, user-mode driver names (the SoC the core reads from their digits),
  WDDM version, registry strings, segments, WDDM 2.0 caps, the GPU MMU's address bits and its engines; (2) a device, a
  virtual context, a paging queue and a monitored fence; (3) an allocation with the core's `kmd_qcom.c` private data,
  resident, mapped for the GPU and the CPU, written and read, and the private data the driver's own Direct3D 11 gives
  shared textures, opened on the probe's device; (4) a command buffer of NOPs, then one of CP_MEM_WRITE of 0xC0FFEE01
  (type-7 packets on an a5xx, type-3 on an a3xx or a4xx), each fenced and waited for 3 s at most; (5) ANGLE and (6) Mesa
  drawing the same frames into pbuffers -- a clear and a triangle read back, then fill, shading and draw calls timed at
  720x1280. Each line is in the log as `mesa-probe: ...` as it is found and in `LocalState\mesa-probe.txt`;
  `mesa-probe-nosubmit`, `mesa-probe-noangle` and `mesa-probe-nomesa` leave steps out, `mesa-sysmem` and `mesa-gmem`
  choose Mesa's rendering. Mesa's step runs with the core's debugging lines on (`FDKMT_DEBUG=1`) and dumps a hung GPU's
  command buffers into the data folder.
- **A build of Mesa tried without a package, by the flag `mesa-local`.** `mesa_load` takes Mesa's three DLLs from the
  data folder's `mesa\` (`LocalState\mesa`) instead of the package's, by their paths (`mg_dl_open_file`, `LoadLibraryExW`;
  the driver first, which the other two import by name), where all three are there; the log says which. They get there
  from the phone's Pictures over USB: the shell copies the files of the newest `Pictures\Megler\diag\<package>\mesa-<n>`
  (the largest n; a new folder a build, MTP writing no file over another) into `LocalState\mesa` as the app starts, once
  a folder (`shell/PicturesDiag.cpp`, `placeMesa`; `LocalState\mesa\from.txt` names it).
- **What goes to the kernel's driver, by the flag `kmt-trace`.** Every call of the graphics kernel's functions the
  app's process makes from the first use of EGL on -- ANGLE's Direct3D 11 device through Qualcomm's own driver, the
  shell's, Mesa's D3DKMT core -- with its arguments, its private driver data and the command buffers it submits (and the
  buffers they call), into `LocalState\kmt-trace.bin` (96 MB at most), and the context creations, escapes, adapter
  queries and first submits in the log as `kmt: ...` (`host/mg_kmt_trace.c`). Windows 10 Mobile's win32u.dll has one
  stub a function, `movw r12, #<call>; svc #1; bx lr`, which every caller comes to (gdi32's D3DKMT functions jump to them,
  dxgi.dll looks gdi32's up by name): each is copied to a page of the trace's and made a jump to the trace's function,
  which calls the copy. A buffer is read where its allocation was seen mapped for the CPU (`Lock2`, `Lock`) and the GPU
  (`MapGpuVirtualAddress`, `UpdateGpuVirtualAddress`). `tools/kmt-trace.py` prints the calls and decodes the buffers as
  PM4 packets with a5xx's register names (Mesa's freedreno XML). For comparing Mesa with Qualcomm's driver, which renders
  in GMEM tiles without hanging the GPU (drivers/mesa-arm32/src/ISSUES.md, 1).
- **The shell's composition follows the choice.** Mesa renders a pbuffer's shared Direct3D texture with its rows top
  first, as Direct3D lays a texture out, where ANGLE's keep OpenGL's bottom row first: the shell turns a frame
  (`gl_frame`) and a picture (`texture_frame`: a TextureView's, the WebView's pages) the other way up where `megler_gles`
  says `mesa` (`player/GfxHost.cpp`, `glFramesTopFirst`), not by what files the package has -- the phone's has both.
  Mesa's shared textures have rows to spare below the frame (`megler-0028`), which the shell leaves out (`framePart`).
  And on Mesa, LV's ways of showing a frame without copying it: a texture of the core's ring that comes again is drawn
  from as it is (`directFrame`; the shell's flag `gl-copy-frames` copies it as ANGLE's are), a window whose one layer
  has a frame and nothing of the views over it has that frame put straight into the swap chain's buffer
  (`showStraight`), and a NativeActivity's window surface is three pbuffers taking turns whose textures the shell shows
  (`mesa_ring`, `megler_gfx_host.window_frame`; the flag `mesa-window-readback` reads it back as before, `mesa_present`).
  An EGL surface on a view's window is the view's size on Mesa, where the size `ANativeWindow_setBuffersGeometry` asked
  for hung the GPU with LV's DLLs (Asphalt 9's 1198x674 on a 1280x720 view), and the shell shows the part the app asked
  for (`gl_content`); on ANGLE it is that size, as on Android (the flag `mesa-buffer-size` has Mesa so too).
- **The WebView follows the app.** Chromium's GPU code runs in the app's process, and its EGL and OpenGL ES calls go to
  the one library the process has; it cannot be given ANGLE while the app has Mesa. What it needs is asked of whichever
  it is at run time: a pbuffer whose texture is shared (`mg_java_webview.c`, `wv_pick`; else its pages are drawn in
  software, and the log says so), fences and images of textures (`EGL_KHR_fence_sync`, `EGL_KHR_gl_texture_2D_image`,
  both Mesa's). The log's `webview:` line says when Chromium draws on Mesa.
- **An app's own package carries Mesa only while the app goes by it.** Its package is made of Megler's installed files
  (docs/PER-APP-PACKAGES.md), and Mesa's are some 20 MB: on the owner's phone's 58 apps that would have been 1.2 GB. So
  `appPackage::make` leaves them out unless the app's Graphics are Mesa's then, says so in `MeglerApp.ini` (`gles=mesa`
  or `gles=angle`), and writes down which packages have them (`<shared>\apks\<identity>\graphics.txt`, a line
  `<full name> mesa|angle` each), since Megler cannot read another package's install folder. An installed app whose
  package has Mesa where its Graphics no longer ask for it, or lacks it where they do, is "to update" in the Library
  (`ui/SeparateApps.cpp`; its row says "its Graphics changed", its page says which way): its **Update**, or **Update All**,
  makes its package again. The setting says so where it is changed. Until then an app set to Mesa whose package lacks it
  draws with ANGLE, and its log says that its package is to be made again (`session: graphics: ANGLE -- ...`). Megler's
  own package always has both, and so does an app run in Megler itself (an auto run).

*Proven* on a PC (`tools/build-tests.sh win`): the choice from an app's own setting, Megler's and the default, what an
app's process starts with where its package lacks Mesa, the record of the packages made with it
(`core/tests/mg_shell_windows.cpp`, Graphics); and Mesa asked for where it cannot be had -- its DLLs missing, a
graphics processor that is no Adreno, DLLs that do not load -- each falling back to ANGLE with its one line, ANGLE then
drawing OpenGL ES 1's scenes as ever (`mg_tests --angle-windows ... mesa-missing|mesa|mesa-any-gpu`); and the flags
`mesa-diag` and `mesa-gmem` setting Mesa's variables in the process's environment before its DLLs are loaded, and
nothing setting them without them; and the standard error the DLLs take as they load, a pipe whose lines the log has as `mesa: <line>`,
put back after. *Not proven here*: anything of Mesa itself, which drives an Adreno alone -- the phone (nor whether its
DLLs' C runtime takes the pipe as it loads, which a test DLL with a C runtime of its own would show).

### What an app is told of the graphics processor

A game chooses its detail, its shaders and its driver's workarounds by the name OpenGL ES gives the graphics processor,
and its tables of devices hold the names Android's drivers give. The host's are not those: on the HP Elite x3 ANGLE's
`GL_RENDERER` is "ANGLE (Qualcomm, Qualcomm Adreno 530 (0x46363432) Direct3D11 vs_5_0 ps_5_0, D3D11-11.18.1052.29)" by
"Google Inc. (Qualcomm)", which World of Tanks Blitz logged as its GPU model and put in its Medium tier as a device it did
not know, and Mesa's is "FD530" by "freedreno". Android on the same Snapdragon 820 says "Adreno (TM) 530" by "Qualcomm".
So an app is told what Android would tell it (`ndk/mg_gpuname.c`):

- **A Qualcomm Adreno**, found in ANGLE's renderer or Windows' name of the adapter ("Qualcomm Adreno 530" on Windows 10
  Mobile, "Qualcomm(R) Adreno(TM) 690 GPU" on a PC) or in Mesa's "FDnnn": "Adreno (TM) nnn" by "Qualcomm", as Qualcomm's
  Android driver names every Adreno -- the Lumia 650's "Adreno (TM) 304", the Lumia 950 XL's "Adreno (TM) 430". A
  Snapdragon X's is "Adreno (TM) X1-85" or "X1-45" in the same form (no Android device has one); where Windows' name
  has no model ("Snapdragon(R) X Elite - X1E78100 - Qualcomm(R) Adreno(TM) GPU") it is told by the chip's part number.
- **Any other adapter** (a desktop's Intel, NVIDIA or AMD, Microsoft's WARP): its name as Windows gives it, "Intel(R)
  UHD Graphics 620", by its vendor as that vendor's own drivers name themselves to OpenGL on Android and Linux --
  "Intel", "NVIDIA Corporation", "AMD". Their Android and Linux renderers carry what Windows does not say (Mesa's
  "Mesa Intel(R) UHD Graphics 620 (KBL GT2)" a chip's code name, radeonsi's LLVM and kernel versions, NVIDIA's
  "/PCIe/SSE2"), so the adapter's own name stands for them.
- **A renderer this does not know** (the tests' stand-in): the host's strings, as before.

That is `GL_RENDERER` and `GL_VENDOR` from native code however it reaches `glGetString` (an import of libGLESv2.so's or
libGLESv3.so's, `eglGetProcAddress`, `dlsym`: everything goes through `mg_egl.c`'s `w_get_string`) and from Java's
`GLES10`, `GLES20` and on (`drivers/mg_java_gl.c`), on ANGLE and on Mesa alike; and `EGL_VENDOR`, "Android", as Android's
EGL loader says on every device (`eglQueryString`; Java's EGL10 too), where ANGLE said "Google Inc. (Qualcomm)".
`GL_VERSION` and `GL_SHADING_LANGUAGE_VERSION` are never changed: the version is what the OpenGL ES in use is. The first
time, the log says what apps are told: `gl: apps are told of "Adreno (TM) 530" by "Qualcomm", as Android names this
graphics processor (the host's OpenGL ES says "..." by "...")`.

Not told so: Chromium's code -- the WebView's (`libwebviewchromium.so`) and Chrome's and its kin's (`libchrome.so`,
`libmonochrome.so`) -- whose GPU code and ANGLE choose their ways and their driver bug workarounds by these strings and
were made to work on what they say now (a Qualcomm driver's workarounds would be taken for ANGLE over Direct3D 11);
which code called is told by where the call returns to, as for the extensions the WebView is not told at feature level
9_3. Nor the core's own drawing and logs (the shell's Direct2D, the device probe's and `mesa-probe`'s `gles-renderer`
lines, the `stand-in` the probe looks for), which ask the host's OpenGL directly. And an app with the flag
`gpu-host-name` is told the host's strings, as before, said once in its log.

*Proven* under qemu and on the PC: the names from ANGLE's, Mesa's and Windows' (`test_gpu_names`); glGetString through a
guest library's import, an app's told "Adreno (TM) 530" by "Qualcomm" with the host's version strings and one named as
the WebView's the host's (`test_gpu_name_guest`, `guest/t_gpuname.c`); Java's GLES20 and GLES10 and EGL_VENDOR (the GL
tests' `test_gpu_name`); the flag; and on this PC's own ANGLE, an app told the name of its graphics processor
(`mg_tests --angle-windows`). *Not proven*: what a game then chooses, on a phone.

### A Java app's views, on the graphics processor

An app whose user interface is Java draws its views through `megler_gfx_host`
(core/include/megler.h): the core keeps the bitmaps in memory and asks the shell to
draw into them (`app/Megler/player/GfxHost.cpp`). The first shell drew with
Direct2D's software rasterizer straight into that memory. On the phone that was
slow: a frame that redraws a caret (5% of a 720 x 1280 window, a dozen calls)
cost 18-20 ms of drawing, half of it in Direct2D's `EndDraw`, and a full window
11-26 ms. So the shell draws on the graphics processor now, with the same
contract, and keeps the software way for when there is no device for it.

- **One device.** At the first call the shell makes a hardware Direct3D 11 device
  with BGRA support (the phone's Adreno 530 has feature level 11), an
  `ID2D1Device` over it, and from then on Direct2D 1.1 draws: shapes, text
  (DirectWrite's glyph runs, in grey levels), bitmaps, gradients and effects.
  Where there is none, or the flag file `gfx-software` asks for it, canvases are
  software render targets over memory as before, said once in the log.
- **A lost device is made again.** A device the driver gives up on
  (`DXGI_ERROR_DEVICE_HUNG`, removed, reset) is said once in the log, and
  canvases draw in memory until a new one is made: at the next call of any
  canvas, at once after a first loss (`GfxHost.h`, "A lost device"). Every
  canvas comes back to the new device at its next call with no layer open, its
  memory going up first; what was kept on the lost one (bitmaps, shadows, a
  shader's brushes, the window's composition, the pictures kept for views) is
  made again there as it is next drawn, and ANGLE's shared textures are opened
  there again by their handles. The window host sees the device change
  (`GfxHost::deviceGeneration`) and makes its swap chain on the new device (and
  goes back to it from a device of its own it took meanwhile); the decoders
  (`CodecHost.cpp`) take a device manager of the new device's, a decoder whose
  device was lost is made again on the new one at its next sample, and one made
  in software while the device was lost moves at its next flush. A device lost
  again soon after it was made waits longer before the next (1, 4, 16 s);
  after the fourth such loss in a row, or after eight devices made again in a
  run, everything is drawn in memory for good, said in the log. Before this,
  one loss left an app in memory for the rest of its run: TikTok Lite on an HP
  Elite x3 (0.1.0.933, `DXGI_ERROR_DEVICE_HUNG`) was drawn in memory and its
  videos decoded in software for half an hour. ANGLE's own device is not made
  again: ANGLE keeps its display lost until it is terminated, which it puts off
  while any context of it is current (`egl::Display`, `mState.deviceLost`), so
  an app's contexts made again are refused.
- **A canvas** is a device context of its own and a target bitmap of its size on
  the processor. What the memory holds is uploaded before the first drawing after
  `canvas_new` or `touched`, unless that drawing replaces every pixel (a window's
  frame begins with `drawColor`). At `flush` the box round everything drawn since
  the last flush is copied to a bitmap the processor can read and mapped, and its
  rows go into the memory, which the core reads. Mapping waits for the processor
  to finish: that is the price of keeping the contract, and the log's `gfx:` line
  says what it is. The window's canvas is not flushed for its pictures (below).
- **Layers** are target bitmaps of their extent, drawn back at their restore.
  **Bitmaps** drawn from the core's memory are uploaded once and kept under the
  core's id and version (`megler_gfx_image`) until `bitmap_gone` or a memory budget.
- **The host's own arithmetic** (the other seventeen transfer modes, colour
  filters, shadows, `drawColor`, layers put on by a mode) is done by Direct2D's
  built-in effects where their formula is megler.h's (Composite, Blend,
  ArithmeticComposite, Flood, GaussianBlur); what is left reads back the box it
  changes, is put on in memory as before, and is uploaded again. GfxHost.cpp
  lists which is which.
- **Display lists.** A `RenderNode` or a `Picture` is a list of the calls
  recorded on its canvas, kept by the core (`mg_java_gfx.c`), and drawing it
  is those calls again on the canvas that draws it: the shell sees only
  ordinary drawing calls, and no canvas, target or read-back for a node.
  Before, every node was a bitmap of its size, drawn into through a canvas
  of its own (a target of that size on the processor, read back to memory)
  and uploaded again to be drawn: Compose's screen-sized layers cost that
  each, in the app's memory and on the processor, and Spotify ran out of
  both (`EndDraw` failing with `E_OUTOFMEMORY`, then an `OutOfMemoryError`).
- **Canvases drawn into canvases.** A bitmap that one canvas alone draws into (a
  `SurfaceTexture`'s buffer, a view drawn into a bitmap) is drawn elsewhere
  from that canvas's target with the optional `draw_canvas`, without the
  read-back settling the bitmap would cost, with the paint's mode, alpha,
  filter, matrix and clip. A part of the source, a shadow, a canvas drawn into
  itself, a source with an open layer and the software host say false, and
  the core draws the bitmap as before. A RenderNode's temporary bitmap is let
  go with `canvas_discard`, which skips the read-back of its last drawing; a
  blit outside the clip is dropped before its source is settled; and a large
  image whose version keeps changing is uploaded into a texture of the
  drawing canvas's own (up to 4 MiB), not kept anew for every version. The
  flag `no-canvas-copy` turns `draw_canvas` off. (mayconus's work,
  docs/LUMIA-950XL.md: in TikTok Lite, 17.4 presents a second against 7.4.)
- **`ALPHA_8` bitmaps.** Every bitmap keeps four bytes a pixel and whatever
  colours are drawn into it; an `ALPHA_8` one is a mask on Android, which Skia
  draws as its alpha in the paint's colour (opaque black without a paint),
  through the paint's colour filter. `Canvas.drawBitmap` says so to the core
  for such a bitmap (a copy of the paint's packet with `PF_ALPHA_MASK`), and
  the core gives the shell the paint's colour, filtered, as a `SRC_IN` filter
  of its own (`alpha_mask_paint`): the shell draws it as any tinted bitmap.
  Instagram Lite and Facebook Lite rasterise their icon font's glyphs into
  `ALPHA_8` bitmaps with a black paint and draw them in the text's colour; on
  their dark theme the bars' icons were black on black. Not done: a
  `BitmapShader` of an `ALPHA_8` bitmap, and `getPixel` or a copy to another
  config answering the stored colours where Android has black.
- **Threads.** The Direct2D factory is the multithreaded kind: it serialises
  every call, contexts' and the device's included, and with them Direct2D's use
  of the Direct3D device, which the shell never calls itself. Each canvas is
  drawn by one thread at a time (megler.h), and its context, targets and read-back
  bitmap are its own; the kept bitmaps, and the contexts and targets kept for the
  next canvas, have locks.

`tools/build-tests.sh win` draws the scenes (core/tests/mg_gfx_scenes.c) both
ways, on this PC's graphics processor and in memory, and replays the Java test
apps' recorded drawing.

**The window, shown straight from the processor.** Measured on the phone, every
read-back cost 10-17 ms whatever its size -- the wait for the processor, not the
bytes -- which left a frame's drawing as dear as the software rasterizer had
made it. So the window's picture is not read back:

- megler_gfx_host has an optional `present(canvas, x, y, width, height)`: show the
  part of the window that changed from the shell's own picture of the canvas,
  without a flush. False when it cannot; the core then flushes and calls
  `present_pixels` as before, which is also what NULL means.
- The core (`G_present` in `drivers/mg_java_gfx.c`, `present_canvas` in
  `drivers/mg_java.c`) calls it in place of flushing the window's bitmap and
  calling `present_pixels(_part)`, when one canvas alone draws the bitmap,
  nothing was written into its memory behind it, and the core does not compose
  OpenGL frames under the views itself (`mg_java_gl_composing`; where the shell
  composes them, "OpenGL ES from an app's Java" below). The canvas then stays
  unflushed: whatever reads the window's memory later flushes it first, as the
  core always does before a read (`bm_settle`), and the shell reads back then.
  Flush keeps its meaning; nothing else in the contract changed.
- The shell's window host makes its swap chain on GfxHost's device
  (`GfxHost::device`), and GfxHost draws the changed part of the canvas into the
  window host's target texture there, flipped (the texture keeps a game's
  bottom-up rows, which the panel's transform turns over), then the window
  host presents (`GfxHost::setWindow`). Every use of the device's context by the
  window host is under Direct2D's lock (`ID2D1Multithread`). Nothing waits for
  the processor: no Map, the swap chain keeps three buffers, and a frame
  latency of two makes `Present` hold the app's thread when it runs ahead of
  the display.
- The read-backs left are those of other canvases (bitmaps an app draws into
  and then reads, which megler.h's flush has to put into memory), counted apart in
  the log's `gfx:` line, and the window's own when something reads its memory.

`tools/build-tests.sh win` checks the window's path on the PC's processor (shown
with no read-back, a part alone, and after a flush the memory exactly the picture
shown); under qemu the Java test apps' pictures come through `present` too, the
stand-in showing its canvas's memory.

**Blur.** A view with Android's `RenderEffect.createBlurEffect`
(`View.setRenderEffect`) is drawn into a layer that is put onto the picture
blurred: megler.h's `save_layer_blur`, from `View.drawFromParent` through
`Canvas.meglerSaveLayerBlur` (all overlaid). The radii are Android's, and the
blur's standard deviation is Skia's, 0.57735 * radius + 0.5, grown with the
matrix's scale as a shadow's is. Past the layer's edge is transparent for
`Shader.TileMode.DECAL`, or the edge carried on for the others.

- On the graphics processor (`gpuBlurRestore` in `GfxHost.cpp`): the layer's
  part is copied out and cropped to that part (the work surface may be
  larger, with older pictures in the rest), then goes through Direct2D's
  GaussianBlur, the soft border for DECAL and the hard one otherwise, and is
  laid over the picture at the layer's alpha, under the clip.
- In memory: three box blurs each way, which make the same Gaussian at the
  same cost whatever its width.

A blur of a blur, or two chained, is one blur of both, their deviations added
as squares. Other kinds of effect are drawn as if absent. The log's `gfx:`
line counts the layers blurred. The scene "25-layer-blur" checks both paths
on the PC: a square inside a layer comes out soft, its colour a little past
its edges and not far, nothing beyond the layer; a square that fills its layer
stays solid to the edge when clamped and fades there with DECAL. Instagram's
sign-up screen is pastel patches blurred into one another so (its Bloks and
React Native views' "filter"); without the blur they were hard-edged bands.

### OpenGL ES from an app's Java

An app whose user interface is Java draws its views in memory (megler_gfx_host, and
`present_pixels` hands the shell the whole window as a picture). Some of its views
can be OpenGL ES surfaces: a `GLSurfaceView` with a `Renderer`, or any
`SurfaceView` (or `SurfaceHolder`, or `Surface`) an app makes an EGL window surface
on through `EGL14` or `EGL10`. And some apps use EGL with no view at all: a pbuffer
to ask the GPU's name, or to draw off the screen. This is how that is done here.
Android's picture of it is kept: the surface lies *under* the window, and the
views are drawn over it with a hole where the `SurfaceView` is -- or, for a
`SurfaceView` ordered on top of the window (`setZOrderOnTop`), *over* it, with
no hole, and translucent where its format has alpha (below, "Surfaces over the
window").

**One OpenGL ES in the process.** The Java natives call the very functions native
code is bound to, ANGLE's, by name through the core (`mg_egl_host`). Two things
differ from a guest's binding: a function with float parameters is ANGLE's own and
not its adapter (the caller is the core, which passes floats as the host does),
and nothing is traced. The texture policy (`mg_gltex.c`) is the same for both.
EGL is the core's too: its display (made on the layer's service thread), its
configuration rules (no 10-bit configurations), contexts made without a
configuration where ANGLE allows it (all but OpenGL ES 1's, below).

On Aurora, recognized Adreno hardware names from Mesa, Turnip or ANGLE are
presented to apps as `Adreno (TM) <model>` with vendor `Qualcomm`. This only
changes the two GLES strings; it does not switch drivers or claim a different
version or extension. Native Chromium/WebView libraries still see the
driver's original strings.

**The GLES classes** (`android.opengl.GLES10` to `GLES32`) declare 832 native
methods in the framework. They are mechanical and generated:
`tools/gles-natives.py` reads the framework's Java declarations and Khronos' C
prototypes (the NDK's headers) and lays one onto the other in order, as Android's
own generator does, into `core/src/drivers/mg_java_gles.c` (checked in). An array
and the offset after it are one pointer: the array's own memory from that element
on (the runtime never moves or copies an array). A `java.nio` buffer is one
pointer: what Android's `NIOAccess` gives -- a direct buffer's address plus its
position times its element size, or for a buffer over an array, that array's
memory from `arrayOffset + position`. An `int` or `long` where C has a pointer is
an offset into the bound buffer object (`glDrawElements(..., int offset)`). A
`String` where C has `const GLchar *` is its UTF-8. What returns a string or a
buffer, takes a `String[]` or a callback, or otherwise differs from C (39 of the
832) is written by hand in `core/src/drivers/mg_java_gl.c`.

**EGL14 is the native EGL** (since 0.1.0.889, `mg_java_gl.c`, "EGL14"): each of
`android.opengl.EGL14`'s calls is the very function native code is bound to
(`ndk/mg_egl.c` through `mg_egl_host`), and its handles are that EGL's, as on Android:
what `getNativeHandle()` hands native code is what native code would have made, and
a handle native code made is one EGL14 takes. A window surface is native code's
window surface on `ANativeWindow_fromSurface`'s window of the Surface (a SurfaceView's,
a SurfaceTexture's; a SurfaceView or SurfaceHolder is its Surface, a SurfaceTexture a
Surface made on it), so a swap of it presents whichever side asks. `EGLExt`'s
presentation time is the native EGL's where it has one. And `eglQueryContext`'s
`EGL_CONFIG_ID` is the configuration the context was made with, as Android's EGL
says, though ANGLE makes it without one. Before, EGL14 was a layer over EGL10 below
with handles of its own numbering, and Spotify's Rive renderer, which makes its
context through EGL14 and draws with it in native code, had its `eglMakeCurrent`
refused with `EGL_BAD_DISPLAY`: the Wrapped cards were never drawn.
(`core/tests/app/natives`, WindowTest.egl14, holds both sides to it.)

**EGL from Java** for EGL10 is the framework's own Java -- `javax.microedition.khronos.egl`
(`MeglerEGL`, EGL10 and EGL11), which `GLSurfaceView` uses -- on the natives
of `megler.EGLNative`: a context (an OpenGL ES version, a context to share with),
a pbuffer surface, a window surface (a pbuffer the size of its view, bound to the
view), make current, swap, destroy. Every context and every surface is one
configuration, 8 bits a channel, 24 bits of depth and 8 of stencil; the Java side
offers the app several configurations (8888, 888, 565, each with and without
depth and stencil) so that a chooser looking for an exact match finds one, and
all of them are that one underneath. A version-1 context (`GL10`, the default of
`GLSurfaceView`) is ANGLE's OpenGL ES 1: its front end makes version 1 itself,
drawing the fixed-function pipeline with OpenGL ES 3 shaders of its own, but
only for a context made with a configuration -- one made without, as every
other version is made here (`EGL_KHR_no_config_context`), it refuses with
`EGL_BAD_MATCH`. So a version-1 context, the Java side's or native code's, is
made with the configuration its window surface is made with (`mg_egl.c`,
`context_config`: the app's own where it is 8888 and not multisampled, else
the 8888 one like it), with which ANGLE finds the surface compatible. Where an
EGL makes no version 1 at all, the Java side's is a version-2 one, said in the
log, whose fixed-function calls do nothing. Up to 0.1.0.675 version-1
contexts were made without a configuration too, and ANGLE refused them all:
native code's failed, and the Java side's were version 2 -- Google Maps'
legacy renderer, which is OpenGL ES 1 throughout (`GL10`, `GL11`), drew
Transit's map black.

On a display of OpenGL ES 2 at most -- Direct3D feature level 9_x, a Lumia
650's Adreno 304 and most Lumias' -- ANGLE's shaders for version 1 as
gecko-w10m builds it are OpenGL ES 3's, which it does not compile there: an
app's first draw of version 1 was refused, and its second ended the app in
ANGLE (gl::Program::id on null: Transit on a Lumia 650, 0.1.0.683). Megler's own
ANGLE (`angle/0004-gles1-feature-level-9.patch`, `tools/build-angle.py`) writes
them in OpenGL ES 2's language there, for the state each draw is in, as its
uber shader would decide (the same pictures as at feature level 10_1 and up;
but no flat shade model and no logic op, which that language and level do not
have),
and refuses a draw it has no program for instead of ending the app. Which
ANGLE the package has is found out by drawing: before the first version-1
context on such a display, one of the layer's own draws once on a pbuffer
(`mg_egl.c`, `es1_drawn_here`); where it does not draw, version-1 contexts are
made of version 2, whose fixed-function calls do nothing, as 0.1.0.684 made
them on every such display. The flag `egl-level-9_3` makes the app's display
at feature level 9_3 on any graphics processor, to see a Lumia's way on an
HP Elite x3 or a PC; `core/tests/mg_angle_windows.c` draws Google Maps' ways
of drawing with GL10 on this PC's own build of that ANGLE, at 9_3 and at the
PC's own level, and checks the pictures (`tools/build-tests.sh win`).

**`GLSurfaceView`.** `megler.Native.startGL(view, renderer, version)` starts a GL
thread of the layer's own for that view (C, in `mg_java_gl.c`), a thread of the
app's (Java attached, named `GLThread N`, and a guest thread, since the renderer
may call the app's native code). It makes its context, and then each turn asks the
view (`GLSurfaceView.meglerFrame`, the overlay's) what to do: the events queued with
`queueEvent` are run there, on the GL thread with the context current, and the
answer is one of: end, no surface, paused, draw, or nothing to draw. It draws --
`onSurfaceCreated` once for each context, `onSurfaceChanged` for each new surface
or size, `onDrawFrame`, then a swap -- when the render mode is
`RENDERMODE_CONTINUOUSLY`, or for `RENDERMODE_WHEN_DIRTY` when `requestRender`
was called; otherwise it waits until something wakes it (`requestRender`,
`queueEvent`, the surface made, changed or destroyed, `onPause`, `onResume`,
the view leaving its window). As Android's `GLThread` does: on `onPause` the
surface is released and, unless `setPreserveEGLContextOnPause(true)`, the
context too, so `onSurfaceCreated` comes again after `onResume`; a new surface
is always followed by `onSurfaceChanged`; when the view leaves its window the
thread ends and its context goes; a renderer that throws ends its thread as an
exception nothing catches ends any Java thread here (logged as `FATAL
EXCEPTION`). EGL called by the renderer on that thread answers for the
thread's own context and surface, which are real objects that other threads
can share (`eglGetCurrentContext` as the share of a context made elsewhere).
The configuration `onSurfaceCreated` is given is what the app's
`EGLConfigChooser` chose, or one of the sizes it asked for.

A surface that cannot be made does not end the thread. Refused beside a context
that holds what the renderer made (a surface here is memory of the same Direct3D
device as the app's textures, so a game that fills it leaves no room for one:
Age of History II after a suspension), the context is lost, as Android's is when
an app in the background loses its graphics memory: it is let go of with all it
held, a new one is made, the surface is asked for again at once, and the
renderer gets `onSurfaceCreated`. Refused beside a new context as well, it is
asked for again every second. A frame the view asked for meanwhile
(`RENDERMODE_WHEN_DIRTY` is asked once) is drawn on the surface made later. The
log says each (`java: GLThread N has no surface to draw on ...`), and with an
`EGL_BAD_ALLOC` whether the Direct3D device is there and what memory is left
(`egl: as it was refused, ...`).

**Composition, as built (the first way; `mg_java_gl.c`).** A window surface is a pbuffer on
ANGLE's device. At each swap its frame is read back into memory (`glReadPixels`
on the default framebuffer, whatever the app had bound; as B, G, R, A where
ANGLE offers `GL_EXT_read_format_bgra`, so that rows are copied as they are).
The core then composes the window: the views' last picture over the frames of
the surfaces where the views left a hole, premultiplied "over" (a dimmed dialog
over a GL view dims it), a surface of another size than its view scaled into
the view's rectangle. It hands the result to the shell through `present_pixels`
-- or `present_pixels_part` with the rectangle of the GL view, for a new GL
frame under unchanged views. The shell is unchanged. To compose again when only
one of the two changed, the core keeps a copy of the views' picture and of the
composed one, from the moment the app first makes a window surface (an app
without one pays nothing). When the views' picture changes, each row of a GL
view's rectangle is classified once: wholly hole (the frame's row is copied),
wholly covered (left alone), or mixed (composed pixel by pixel). Where a
surface is on the screen comes from the `SurfaceView` itself, which says so
(`EGLNative.place`) each time it is drawn with its hole: the hole and the frame
come from the same picture of the views. A surface's first frames before the
views have shown the hole are not shown, as on Android.

`present_pixels` is now called on the app's main thread (the views) and on the
threads that swap (GL frames), one call at a time under the compositor's lock.

**Pacing.** A swap of a window surface returns no sooner than a sixtieth of a
second after the one before was due, as a swap interval of 1 would have it, so
a renderer in `RENDERMODE_CONTINUOUSLY` draws about sixty frames a second and
not as many as it can. Late frames are owed their time, a tenth of a second at
the most, and the quick ones after them wait for nothing until it is made up; a
swap later than that, and a surface's first, wait for nothing (`mg_java_gl_pace`,
which paces a native window's posts too). The shell's own `Present(1)` paces the
screen as well. A swap of a pbuffer does nothing and returns at once, as on
Android.

**What a swap costs.** The log says it every five seconds while GL frames
are shown (`java: OpenGL frames ...`: reading back, composing, the shell's
part, the longest). Measured so far only without ANGLE, on the stand-in that
draws, whose read-back is a copy of memory: at 720 x 1280 with a 720 x 1182
surface under the views (AIDA64's main screen), 1.45 ms of a swap's own work
on this PC -- 1.27 reading back, 0.12 composing (the hole's rows are copied
as they come), 0.06 the shell's copy of the rectangle -- and 0.9 ms to
compose a new picture of the views over the last frame; under qemu (an
emulated ARM core) AIDA64's 720 x 1182 surface, 8.1 ms reading back and 0.4
composing. On the phone the read-back is ANGLE's: a copy of the surface to
a staging texture and a wait for the GPU to finish the frame, on top of
copying 3.4 MB out of it. That is the number to read in the phone's log
before deciding on the faster way.

Measured on the phone (AIDA64, two GLSurfaceViews, 2026-10-14): 14 ms of a
swap's own work, 11 of it reading back; and every picture of the views flushed
and read back as well (15-20 ms a frame in the shell's drawing), since the
composition needs the views in memory.

**The window composed by the shell, on the graphics processor (built).** Where
the shell's drawing is on the graphics processor (`GfxHost`), the window is
composed there and nothing is read back, neither the frames nor the views:

- megler_gfx_host has `gl_frame(layer, share_handle, width, height)` and
  `gl_place(layer, x, y, width, height)` beside `present`. A view that draws
  with EGL is a layer, 0..7. ANGLE's pbuffers have Direct3D textures with DXGI
  shared handles (`EGL_ANGLE_surface_d3d_texture_2d_share_handle`, which the
  phone's ANGLE offers): at a swap the core finishes the frame (`glFinish`, on
  the GL thread, which may wait) and hands the handle over. Where the views say
  their surfaces are (`EGLNative.place`) reaches the shell by `gl_place`,
  before the picture of the views it belongs to.
- The core decides at the first window surface (`use_window`): the shell
  composes when it has the three callbacks and EGL shares the textures. The
  views then go through `present` as for an app without GL. Should the shell
  refuse a frame, or not show the views, the core composes the window itself
  from then on, the way described above, said in the log.
- The shell (`GfxHost.cpp`, "The window composed of OpenGL ES frames and the
  views") opens each surface's texture on its own device (both are ANGLE's
  and the shell's devices on the one adapter), copies the frame into a texture
  of the layer's own, and waits for that copy with an event query -- on the GL
  thread, so that the app can draw the next frame into the same texture; no
  other thread waits. It keeps the views' picture as `present` last showed it
  (a copy on the processor of the part that changed), and composes the window
  into the window host's texture: the views copied in, turned over (the texture
  keeps a game's bottom-up rows, as does a GL frame, which therefore goes in as
  it is), and in each layer's rectangle the frame, scaled and opaque, with the
  views over it. A new frame composes its rectangle again; a picture of the
  views composes the part that changed; a GL view that stopped drawing costs
  nothing. One surface a view is enough, since the copy is made before the
  swap returns: the app never draws into a frame being shown.
- **Keyed mutexes.** ANGLE as gecko-w10m builds it (`ANGLE_ENABLE_KEYEDMUTEX`)
  makes the texture of every pbuffer it can share with a DXGI keyed mutex
  (`D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX`) and never acquires it: that is left
  to its user, as Firefox does around its drawing. Direct3D drops whatever a
  device does with such a texture without holding the mutex -- a clear, a
  draw, a read, a copy (measured on this PC: a clear and a copy made without
  it leave zeros). So every frame of an app's was nothing, and every copy the
  shell made of one too; the first app to show it on the phone was Asphalt 9,
  black while it swapped 28 frames a second (package 270). Now the layer's
  `eglCreatePbufferSurface` has ANGLE's device acquire a new pbuffer's mutex
  at once (`ndk/mg_egl.c`; its device is made safe for several threads first,
  since the app's other threads draw on it meanwhile), and keeps it, as an
  Android app's pbuffer is simply its own; a swap that hands a frame to the
  shell releases it for the call, the shell copies holding it (`AcquireSync`,
  `ReleaseSync`), and the core takes it back before the app draws again
  (`mg_egl_keyed_mutex_back`) -- and has ANGLE bind its framebuffer to the
  device afresh, by making the thread's context current again inside ANGLE:
  Direct3D unbinds the texture from the device's output as its mutex is
  released, and ANGLE, which keeps what it has bound, binds again only when a
  framebuffer is bound or the context made current. An app that draws every
  frame straight into its window, no framebuffer object between, had its first
  frame and then only its clears (`ClearRenderTargetView` names its target),
  its draws going nowhere: Unciv showed its clear colour, DevilutionX black
  (issues #26, #41), on a PC with the shell composing.
- Tests: under qemu the Java test app `gl` runs twice, once with a test shell
  that composes from what the core hands it (the GL stand-in's surfaces by
  their "share handles"), once with a shell that refuses frames, the core
  composing; the same picture checks hold for both. The stand-in's surfaces
  have keyed mutexes as ANGLE's do and drop what is done without one held, and
  a draw into a surface whose mutex the core let go of since its context was
  made current on it (Direct3D's unbinding), and
  the test shell takes it before it copies a frame. On the PC's graphics
  processor a second Direct3D device stands for ANGLE's (`mg_gfx_windows.cpp`),
  its texture shared plainly and then with a keyed mutex. And on ANGLE itself
  (`mg_angle_windows.c`, `tools/build-tests.sh win`): a pbuffer's next frame
  after its mutex was let go of and taken back as the core takes it.

**Surfaces over the window.** Android orders a `SurfaceView`'s surface by its
sublayer: under the window (the default), under it but over those
(`setZOrderMediaOverlay`), or over it (`setZOrderOnTop`) -- where the view makes
no hole, and where a format with alpha (`PixelFormat.TRANSLUCENT`,
`TRANSPARENT`, `RGBA_8888`) lets the window be seen where the surface's frame is
clear, its colours premultiplied. The overlay's `SurfaceView` says its place with
how (`EGLNative.place`'s flags: megler.h's `MEGLER_GL_ABOVE`,
`MEGLER_GL_TRANSLUCENT`, `MEGLER_GL_OVERLAY`), the core hands that to the shell
with the place (`gl_place`'s `flags`), and the window is composed so, by the
shell (`composeWindow` in `GfxHost.cpp`: the layers under the views, those with
`MEGLER_GL_OVERLAY` after the others, the views over them, the videos, then the
layers over the views, opaque or, translucent, over what is there through a
premultiplied bitmap of the same copy) or by the core (`compose_part` in
`mg_java_gl.c`: a part where a layer over the views is composed whole, in that
order). Up to package 681 a surface on top was shown nowhere: its view drew
neither its hole nor its place, and the log's OpenGL frames said "layer 0
nowhere". HERE WeGo is a Flutter app whose `FlutterActivity` is transparent
(`TransparencyMode.transparent`): its whole interface is `FlutterSurfaceView`,
`setZOrderOnTop(true)` with `PixelFormat.TRANSPARENT`, over the SurfaceView its
map (HERE SDK's native renderer) draws on, which its activity puts under it; only
the map was seen, and the taps went to the interface no one saw (its map's
gestures come through Flutter's Dart code, which drives the map by FFI). A
hidden `SurfaceView` (`setVisibility` other than `VISIBLE`) has its surface
destroyed and made again when it is shown, as Android's has, so that a hidden
surface over the window is not left there. Tested by the natives app's stack
(two SurfaceViews one over the other, a render thread drawing each, two boxes of
the views between them), under qemu both ways, and by the PC's test of the
shell's composing, a translucent and an opaque layer over the views. Not as on
Android: the app's windows are one picture of the views here (megler.ViewRoot
draws its dialogs, popups and toasts into the screen's one bitmap), so a surface
on top of an activity's window is over that activity's dialogs too, where Android
has them over it.

**Native code on a SurfaceView.** A game with a Java activity and a native
engine (Asphalt 9) hands its `SurfaceView`'s `Surface` to native code, which
asks `ANativeWindow_fromSurface` for its window and draws there with EGL from
a thread of its own (docs/JAVA.md, "A SurfaceView drawn by native code"). The
window is an `mg_nwindow` with operations of its own (`mg_nwindow_ops`,
`ndk/mg_ndk.h`; `drivers/mg_java_ndk.c`): its size follows the view's surface,
and it is no longer valid once the view has said its surface is gone
(`EGLNative.forget`). An EGL window surface on it is not over the shell's
texture, as on the app's whole window, but the same as a window surface Java
makes on the view: a pbuffer on the view's layer, swapped by the same swap,
composed by the shell on the graphics processor or by the core, paced alike
(`mg_java_gl_window_*` in `mg_java_gl.c`). Two things differ. The context is
the app's own, made by its `eglCreateContext` (without a configuration, so it
goes with the pbuffer's 8888 one), and the swap asks its version for what a
read-back must restore. And a window's buffers change size with its surface
or its geometry at the next frame on Android, while a pbuffer of ANGLE's has
one size: so the app's `EGLSurface` for such a window is an entry of the
layer's (`ndk/mg_egl.c`), which stands for the window's pbuffer now; a swap
that finds the size changed makes a new pbuffer, current in the old one's
place, and EGL's calls that take a surface are given whichever it stands for.
For a live view window, `eglQuerySurface(EGL_WIDTH/EGL_HEIGHT)` reads the
current window buffer geometry, including any `ANativeWindow_setBuffersGeometry`
override, without waiting for or triggering that swap.
A `SurfaceTexture`'s `Surface` (a `TextureView`'s) has a window of the texture
the same way; its EGL surface is a pbuffer on no layer, whose frame is read
back at each swap and handed to the texture in memory, as Java's EGL on a
`TextureView` does.

## Sound

An app's PCM goes through OpenSL ES buffer queues. Each player enforces the
capacity requested in its buffer-queue locator (up to the mixer's 64 entries),
and returns `SL_RESULT_BUFFER_INSUFFICIENT` when full. A zero capacity retains
the compatibility default. `ndk/mg_opensles.c` is the object
model and `ndk/mg_audio.c` a mixer. Each player is a voice: a queue of the app's own
buffers in the app's own format. One thread mixes the playing voices to 16-bit
stereo at 44.1 kHz, ten milliseconds at a time. A voice gives back each completed buffer
and invokes its callback without the mixer lock before reading any sample
from the next buffer. To resample across a boundary it copies the last sample
before the callback, then reads the next one after it; a callback can refill,
clear or stop the queue without a stale buffer pointer. The shell's output
paces the mixer. With no output the queues
are still consumed in real time, so an app that paces itself by its audio callbacks
keeps running.

Java `AudioTrack` watches the mixer's consumed-frame position while playing.
It posts marker and periodic notifications to the listener's Handler, or the
construction Looper with main-Looper fallback. Pause suspends the watch; stop
resets its position thresholds, and release cancels pending callbacks.

*Proven:* a guest playing three buffers at 22050 Hz mono through the callback chain
arrives as the right number of frames at the right level on both channels.

The engine also makes audio recorders (`CreateAudioRecorder`), which a call's native
voice engine hears the microphone through: from the audio input into a buffer queue of
16-bit (or float) PCM, mono or stereo. A recorder has a thread of its own, started the
first time it is set recording. It asks the shell for the microphone as Java's
`AudioRecord` does (`ndk/mg_mic.c`, the ring both read from; at the rate and in the
channels of the recorder's format, so nothing is resampled in the core), copies what is
heard, ten milliseconds at a time, into the buffers the app queued, and calls the
queue's callback for each one filled, where the app queues it again. What is heard while
no buffer is queued is dropped; stopping keeps the queue and `Clear` empties it;
`Destroy` returns once no callback runs. `SLAndroidConfigurationItf` keeps the recording
preset and the performance mode, before `Realize` as after it. With no microphone, or
after the user's no, the app is given silence at the microphone's pace. One recording
has the microphone at a time: a second one takes it over, and the first hears silence.
The recorder's calls are logged (`opensl: recorder: ...`, the first 120). The echo
canceller, gain control and noise suppressor interfaces are not there (the shell's
capture is in the Communications category during a call, which takes the echo out).

*Proven:* a guest that drives two recorders in the order WebRTC's
`opensles_recorder.cc` makes its calls, while its player plays: the harness's
microphone is asked for 16000 Hz mono and its ramp reaches the callback whole and in
order in the queued buffers; a second, refused microphone gives silence; a third
buffer in a queue of two is refused, and no callback comes after `Destroy`.

AAudio's output streams (`ndk/mg_aaudio.c`, as `libaaudio.so`) are voices of the same
mixer, each fed from a ring of sixteen buffers of its own, a burst long (10 ms, or the
frames per callback the app asked for), of which four wait to be played at a time
(`setBufferSizeInFrames` changes how many). A stream with a data callback starts on
four buffers of silence, and each buffer the mixer finishes is refilled by the app's
callback on the mixer's thread. A stream without one is written to: `AAudioStream_write`
copies the app's frames into the ring and waits, up to its timeout, while every buffer
waits to be played. There is no input stream (no microphone), and 24-bit packed samples
are refused as an invalid format.

*Proven:* a guest that opens `libaaudio.so` by name and looks its functions up, as
Spotify's native core does (`core/tests/guest/t_aaudio.c`):
- a callback stream of stereo float at 48 kHz has a 480-frame burst and is called
  back about thirty times in 300 ms, and not after it is stopped;
- a written stream takes a second of sound in about a second, and while paused a
  write that does not wait takes nothing;
- an input stream is unavailable, 24-bit packed an invalid format;
- a callback that returns STOP is not called again and its stream is stopped.

### Films

The core decodes nothing. An app that plays a film asks Android for an extractor
(the film's tracks and samples) and a decoder for each track; `ndk/mg_media.c` is
both, as `libmediandk.so`, and passes the work through. The extractor copies the
film (a range of the APK, or whatever a data source reads) to a file under the data
folder and has the shell open it: `megler_media_host` in `megler.h` is open, the next
picture as RGBA, the next block of sound as 16-bit PCM, seek, close. A sample the
extractor hands out is a ticket naming the film and the track; a decoder given
tickets asks the shell for as many pictures or blocks, in order. It is full after
a handful that nobody has taken the output of, as a real decoder is, because an
engine paces itself by that. A picture released "to the surface" goes to the
`SurfaceTexture` the surface was made from: the listener is told on its handler's
thread, and `updateTexImage`, on the thread with the app's context, uploads it and
binds it to the app's external texture through an EGLImage. The shell's side is
`player/MediaHost.cpp`: Media Foundation's source reader, two readers to a film
(one stream each), on a thread of its own.

An app whose Java plays video or music reads the file itself (ExoPlayer does)
and hands `android.media.MediaCodec` one sample at a time. Those decoders are a
second call of the shell's, `megler_codec_host`: a decoder of a kind (H.264,
H.265, AAC, MP3) is opened with the stream's configuration, pushed one sample
at a time, and gives pictures (NV12) and blocks of 16-bit sound back.
`drivers/mg_java_media.c` takes whatever form an app hands the samples in and
gives the shell one: Annex-B with the parameter sets in front of the first
unit, raw AAC with its AudioSpecificConfig, MP3 frames; it puts pictures in
display order where a decoder does not, and turns NV12 into the `Bitmap`
MediaCodec draws into the app's `Surface`. The shell's side is
`player/CodecHost.cpp`: Media Foundation's synchronous decoder transforms
(`MFTEnumEx`, `ProcessInput`, `ProcessOutput`), a thread for each decoder.
docs/JAVA.md, "Decoders for MediaCodec", has the details and the tests. What
a phone's decoders are and how fast they go is what a package built with
`tools/build-appx.sh arm --auto codec` finds out, into `megler-auto.log`.

## Cameras

An app whose Java opens a camera (`android.hardware.Camera`, the old API that
code scanners use) gets the phone's own, through a call of the shell's,
`megler_camera_host` in `megler.h`: the cameras by number, which way each faces
and how far its picture is turned, open (with the sizes it streams at and
whether it focuses and has a light), start with NV12 pictures to a callback,
stop, focus, torch, close. Everything Android about it -- the parameters, the
buffers, the threads the callbacks run on, the picture turned and mirrored for
the view -- is the core's and the framework's (docs/JAVA.md, "The cameras").

The shell's side is `player/CameraHost.cpp`, over Windows.Media.Capture with
what 1703 has (frame readers and source groups came with 1607):

- **The cameras** are the colour streams of the media frame source groups
  (`MediaFrameSourceGroup`), or the video capture devices where there are no
  groups; the back panel's first, as Android numbers them. Which way a camera
  faces is its enclosure's panel. How far its picture is turned: on a device
  upright by nature (a phone) the sensor is read a quarter turn off the
  screen's upright, which with the rotation the camera is mounted at
  (`EnclosureLocation.RotationAngleInDegreesClockwise`) is the 90 a back
  camera and the 270 a front camera of an Android phone say; a camera with no
  panel (on a stand) is 0. A flag file `camera-orientation-<n>-<degrees>`
  puts another number in its place, should a phone's pictures come turned
  some other way.
- **Opening** is `MediaCapture.InitializeAsync` with the camera's source group,
  exclusive control, video only and frames in memory. It is made on the UI
  thread, because the first time that is where Windows asks the user whether
  Megler may use the camera (the package declares `webcam`). A refusal is
  `E_ACCESSDENIED`, which the core turns into Android's "Fail to connect to
  camera service", and the log has Windows' answer and what its privacy
  setting for the camera says of the app ("not yet asked", "allowed",
  "denied by the user", "denied by the system").
- **Streaming**: the format of the size the app chose, NV12 where the camera
  has it, at the nearest rate; a `MediaFrameReader` asked for NV12; each
  picture handed to the core while its `SoftwareBitmap`'s buffer is locked,
  one at a time, and none once stop has begun (a driver that hands pictures
  over on the graphics processor all the same has each copied to memory,
  said once in the log). The sizes offered go up to
  1280 x 720, since every picture is copied into the app's Java (the flag
  file `camera-large-sizes` offers up to 1920 x 1080).
- **Focus** is the `FocusControl`'s: once (`FocusMode::Single`), close up
  (`AutoFocusRange::Macro`), continuous, its answer passed on unless something
  was asked since; **the light** is the `TorchControl`'s.
- What a camera was seen to do when opened (focus, a light) is kept in
  `LocalState\camera.txt`, so that an app that asks the package manager
  before it opens one is told on the next start.
- **Threads.** The core's calls come on the app's threads, which have no COM
  apartment: each is done on a thread of the host's own in the multithreaded
  apartment while the caller waits (and given up on after 15 s, three minutes
  for an open, which includes the user's answer). Pictures and focus's
  answers come on Windows' own threads.

*Proven:* under qemu and on this PC, the core's side and the framework's on a
stand-in for the shell's cameras (`core/tests/mg_camera_standin.c`: the core's
tests, and the test app `camera` under qemu, whose previews' pictures are
checked in the window). `tools/build-tests.sh win` builds `CameraHost.cpp`
into the test program and runs `mg_tests --camera-windows`, which opens the
PC's first camera through it and the core's camera code: on the PC this was
written on, Windows' one camera is DroidCam's virtual one, which the host
finds as a source group with no panel, opens, and streams from (640 x 480 at
30 frames a second, RGB24 turned into NV12 by the frame reader): ten
pictures, 9 checks. *Expected:* that a phone's
cameras are found as source groups, open after the prompt, and stream NV12
in memory at the sizes they list, turned as said above. None of it has run on
a phone.

## The system's picker and camera app

An app's "attach a file", "choose a picture" and "take a photo" send intents
to Android's own apps: its documents UI and gallery (`ACTION_GET_CONTENT`,
`ACTION_OPEN_DOCUMENT`, `ACTION_PICK` of pictures, Android 13's photo picker
`MediaStore.ACTION_PICK_IMAGES`, which androidx's `PickVisualMedia` sends on
Android 14) and its camera app (`ACTION_IMAGE_CAPTURE`, `ACTION_VIDEO_CAPTURE`;
`INTENT_ACTION_STILL_IMAGE_CAMERA`). Megler answers them with Windows' own:

- **The framework** (`megler.Pickers`) takes such an intent in
  `AppRunner.startActivity` before the app's own activities and Google Play
  services' (also wrapped in a chooser, `EXTRA_INITIAL_INTENTS` left out, and
  named by the documents UI's or the camera's package, as an app starts what
  `resolveActivity` answered), and asks the shell (`megler_system_host.pick`,
  `core/include/megler.h`) with the intent's MIME types, one file or several
  (`EXTRA_ALLOW_MULTIPLE`, `EXTRA_PICK_IMAGES_MAX`), a video's limit and
  quality, and a folder of the app's data for the request
  (`megler-picked/<request>`). The answer (`megler_pick_done`, from any
  thread) reaches the main thread as an event of its own and goes to the
  activity that asked once the app is in front again -- a phone's picker hides
  the app's window, as another app's activity hides the caller on Android --
  before it resumes, as `onActivityResult`: as Android's documents UI
  answers, one file as the data and several as the `ClipData`; a photo written
  to the app's `EXTRA_OUTPUT` through its own `ContentResolver` and answered
  with no data, or a thumbnail of at most 50,000 pixels in `data`; a video to
  its `EXTRA_OUTPUT`, its URI the data. `INTENT_ACTION_STILL_IMAGE_CAMERA`
  opens Windows' camera app (`microsoft.windows.camera:`).
- **The files** are the shell's copies, served as
  `content://megler.picked/<request>/<name>` by a provider of the
  framework's: `OpenableColumns`, `mime_type`, the photo picker's columns,
  the documents' and `_data` (the copy's path); read only. Copies, because an
  app reads a picked file after the picker has gone, and the access Windows'
  broker gives to a picked file is the shell's alone, through the
  `StorageFile` the picker handed it. A request's folder goes a week later.
- **The package manager** answers those intents with the system's activity
  of them (`com.android.documentsui`, and `com.android.camera2` where the
  device has a camera), so that apps that ask before they offer the button
  offer it; Google Play services' photo picker action no longer reads GmsCore.
- **A WebView's** `<input type=file>` opens the picker whether the app's
  chrome client leaves `onShowFileChooser` or the app gives none (Megler's
  own client then, which is none to the app); an app's own client that
  starts `FileChooserParams.createIntent` reaches it as `GET_CONTENT`.
- **The shell** (`player/PickerHost.cpp`) shows `FileOpenPicker` --
  filtered by the extensions of the types asked for, opening in the
  pictures, videos or music library for an app that takes those -- or
  `CameraCaptureUI` (Windows 10 Mobile's since 1511, a PC's with a camera),
  on the UI thread, one at a time, and copies what came into the request's
  folder. The flags `pick-cancel` and `pick-file-<name>` (the file `<name>`
  in the Pictures library's folder `Megler`) answer the next request in the
  user's place, nothing shown, for runs no one picks in.

*Proven:* under qemu, the test app `pickers` on a stand-in for the shell's
picker (`core/tests/mg_java_tests.c`, `system_pick`): every round trip above,
the provider's columns and reading, the package manager's answers, the result
waiting for the window and coming before `onResume`; and the `webview` app's
form, a WebView with no chrome client whose file input, tapped, is given the
stand-in's picture and read by the page. On this PC, `mg_shell_tests.exe`: the
shell's filters, flags and copies. *Not yet seen:* Windows' picker and camera
themselves, which need a user, on a phone and on a PC.

## Sensors

An app's `android.hardware.SensorManager` and its native code's
`ASensorManager` (libandroid) get the phone's sensors through a call of the
shell's, `megler_sensor_host` in `megler.h`: what the device has, start one
at an interval, stop it; what each reads comes back through
`megler_sensor_push`, as Windows reads it. The core (`ndk/mg_sensors.c`)
makes Android's sensors of those, one of each of Windows' kinds:

| Windows (`Windows.Devices.Sensors`) | Android | made so |
|---|---|---|
| `Accelerometer`, g | `TYPE_ACCELEROMETER`, m/s² | every axis -9.80665 times Windows' |
| `Accelerometer` of `AccelerometerReadingType.Gravity` | `TYPE_GRAVITY` | the same |
| `Accelerometer` of `AccelerometerReadingType.Linear` | `TYPE_LINEAR_ACCELERATION` | the same |
| `Gyrometer`, degrees a second | `TYPE_GYROSCOPE`, rad/s | times π/180 |
| `Magnetometer`, µT | `TYPE_MAGNETIC_FIELD`, µT | as it is; its `DirectionalAccuracy` the event's accuracy |
| `OrientationSensor` (absolute), its quaternion | `TYPE_ROTATION_VECTOR` | x, y, z, w as they are (w kept positive, the same rotation), heading accuracy -1 |
| `OrientationSensor` for relative readings | `TYPE_GAME_ROTATION_VECTOR` | the same, four values |
| `Inclinometer`, pitch, roll, yaw | `TYPE_ORIENTATION` (deprecated) | the rotation they make taken apart again as Android's old sensor's azimuth, pitch, roll |
| `LightSensor`, lux | `TYPE_LIGHT` | as it is; reports changes |
| `ProximitySensor`: near or not, the distance in mm if it says | `TYPE_PROXIMITY`, cm | near at a distance: that /10; near: 0; far: the maximum range (`MaxDistanceInMillimeters`, else 5 cm); reports changes, wakes the device as Android's default does |
| `Barometer`, hPa | `TYPE_PRESSURE`, hPa | as it is |

**Axes and signs.** Both systems give a sensor's values on the device's own
axes as its natural (native) orientation has them -- x to the right, y up, z
out of the screen -- and neither turns them with the display: on a phone
that is upright, on a laptop or a tablet made for landscape that is
landscape, on both sides alike. What differs is the accelerometer's sign:
Windows' points along gravity, Android's against it. The Windows hardware
lab kit's accelerometer tests expect (0, -1, 0) g standing upright, (+1, 0, 0)
turned a quarter clockwise, (0, 0, -1) lying face up and (0, 0, +1) face
down; Windows' own overview says a device lying face up reads -1 g on Z.
Android's SensorEvent reads +9.81 on z lying face up and +9.81 on y upright.
So every axis is turned, and scaled -- which is also what Chromium's Windows
sensors do for the web's accelerometer ("change sign of values, to report
'reaction force'"). The gyroscope needs no turning: the lab kit's gyro tests
expect z below -40 degrees a second turning the device clockwise lying face
up, y below -40 turning it clockwise looked at from above while upright, x
above 40 turning it clockwise looked at from above while on its side with x
pointing down: counterclockwise is positive looking from an axis's end, the
right-hand rule, Android's own. The magnetic field is a vector both measure
the same way. The quaternion is the device's rotation from the earth's frame
(east, north, up): Chromium hands Windows' quaternion to the web's
AbsoluteOrientationSensor as it is, and Android's rotation vector to the same
as it is. The inclinometer's angles are, by the same token, the web's
DeviceOrientation angles (Chromium hands yaw, pitch and roll over as alpha,
beta and gamma): yaw about z counterclockwise, then pitch about x, then roll
about y, which the core composes into the rotation and takes apart as AOSP's
OrientationSensor does: azimuth clockwise from north 0..360, pitch about x
-180..180, positive when z turns towards y (-90 standing upright), roll about
y -90..90, positive when x turns towards z.

**Times.** An event's time is when Windows read it: the reading's
`Timestamp` is Windows' clock (UTC), moved onto the monotonic clock that is
Android's `elapsedRealtimeNanos` and `CLOCK_BOOTTIME` by how long ago it was,
up to a second (one older, or from a clock ahead, is now), and never at or
before the sensor's previous event. The same reading handed over twice
(the one a sensor has when it starts, then the same as its first change)
is one event.

**Rates.** The core keeps queues of events: the Java framework's one and one
for each `ASensorEventQueue`. Each of Windows' sensors runs at the shortest
period a queue wants of it (`ReportInterval`, never below the sensor's
`MinimumReportInterval`), and each queue is given its sensor's events no
sooner than four fifths of its own period apart (so that a sensor's jitter
does not halve the rate), as Android runs its sensors at the fastest a
client asks and hands each about what it asked for. Periods are clamped as
Android's SensorService clamps them, to the sensor's least (`minDelay`, from
`MinimumReportInterval`) and to a second. A queue holds 256 events; one that
is not read loses its oldest.

**Paused.** While the app is paused (`megler_set_paused`: the shell hid it or
the phone was locked) Windows' sensors are stopped and nothing is delivered,
as Android delivers no sensor events to an app in the background; they run
again as they were when it is resumed, and stop for good when it ends.

**Native code.** libandroid's sensor functions are all there:
`ASensorManager_getInstance` and `...ForPackage`, the list, the default sensor
(and `...Ex`), `createEventQueue` -- which adds the queue's descriptor to the
looper it is given, for input, with the app's identifier or callback, as
Android's does, so that `ALooper_pollAll` returns or calls back when events
wait -- `enableSensor` (at 200 ms, Android's own default, until
`setEventRate`), `registerSensor`, `disableSensor`, `hasEvents`, `getEvents`
(never waiting; 0 when there are none), `destroyEventQueue`, every `ASensor_*`
(name, vendor, type, string type, resolution, min delay, reporting mode,
wake-up, handle). An event is the NDK's `ASensorEvent`, 104 bytes on every ABI,
its vector's accuracy in the byte after the three values. Direct channels and
dynamic sensors are not there (none of these sensors has one).

**What the device has** is what Windows has: the shell (`player/SensorHost.cpp`)
asks Windows for each kind once, on a thread of its own in the multithreaded
apartment, as the app starts; each with its device's name and maker where
Windows has them (else "Windows" for the maker), and its least interval.
What Windows does not say -- a sensor's range, except the proximity's,
its resolution, its power -- is a typical phone part's (8 g, 2000 degrees a
second, 4912 µT, 10000 lux, 1100 hPa). Start and stop are queued to that
thread and return at once (the core calls them on the app's threads, its main
thread among them); start subscribes to `ReadingChanged` and hands over the
reading the sensor has (`GetCurrentReading`), which is how a light or a
proximity, which report changes only, tells an app what it reads now.
Readings come on Windows' threads and go to the core as they are.

*Proven:* under qemu and on this PC, on a stand-in for the shell's sensors
(`core/tests/mg_sensor_standin.c`, one of each kind, each reading a known
value in Windows' units and signs): the core's tests (`mg_sensor_tests.c`: the
list, every conversion, times, rates, two queues, pause, flush, a queue
nobody reads, the descriptor, libandroid's functions called as native code
calls them), the data app's step `sensors` (Java: the list, every sensor's
first event to the last digit on the main thread, `onAccuracyChanged`,
`SENSOR_DELAY_GAME`'s rate, a flush) and the natives app's step `sensors`
(native code: a queue on the main thread's looper with a callback). That
`SensorHost.cpp` builds into the phone's package and into the PC's test
program, whose `--sensors-windows` lists this PC's sensors through it and the
core's -- none on the PC this was written on, which it says. *Expected:* that a
phone's sensors are found and read as said, with the signs above; none of it
has run on a phone. A Lumia 650 has an accelerometer, a light sensor and a
proximity sensor and no gyrometer or magnetometer: Windows' fusion makes its
orientation sensor, inclinometer, gravity and linear acceleration of a
gyrometer and a magnetometer, so an app there should see those three alone
(whatever Windows does make of them, the app gets). A PC without sensors
offers none, and an app sees an empty list.

## Bluetooth LE

An app's `android.bluetooth` -- its `BluetoothAdapter`, `BluetoothLeScanner`,
`BluetoothDevice.connectGatt` and `BluetoothGatt` -- gets the phone's radio,
Bluetooth Low Energy's central side, through a call of the shell's,
`megler_bluetooth_host` in `megler.h`: the radio's state, a scan, a connection,
its services, a read, a write, the MTU, a pairing and its answers. Each returns
at once; what the radio did comes back through `megler_bluetooth_push`, from
any thread, as an event, which the core (`run/mg_bluetooth.c`) queues for the
framework's one thread for Bluetooth (`megler.Bluetooth`, "BluetoothEventThread")
to hand to Android's object it is for (docs/JAVA.md, "Bluetooth LE"). The core
keeps what Android answers without asking the radio: the radio's state and
name, the devices heard or paired (an address's kind, public or random, as it
was heard; a device's name as its advertisement gives it; its bond; the last
advertisement's RSSI), the connections the app has open, and nothing of a
connection the app has closed. Advertisements come by the dozen a second: no
more than 256 wait for an app that does not take them, the newest dropped,
while every answer the app asked for waits. The log says each device heard (the
first 32), each connection made, dropped or ended, each device's database in
numbers, each pairing's question and answer, and at the app's end how many
advertisements, notifications and writes there were.

**What MeshCore's app uses.** MCO Advanced (`com.meshcore.mcoadvanced`, Flutter
and Go) talks to its LoRa radio through flutter_blue_plus 2.3 (its Android
plugin, `com.jmx.flutter_blue_plus`, and bluetooth_low_energy's beside it):
BluetoothManager's adapter and its state, Android 12's permissions, a scan
with `ScanFilter`s and `ScanSettings` whose results it reads to the last byte
(`ScanRecord.getBytes`, Android 13's `getAdvertisingDataMap`), `connectGatt`
with `TRANSPORT_LE`, `discoverServices`, `requestMtu`, Android 13's
`writeCharacteristic(c, value, type)` and `writeDescriptor(d, value)`,
`setCharacteristicNotification` with the Client Characteristic Configuration
descriptor written, Android 13's callbacks with the value, `readRemoteRssi`,
`createBond`, `removeBond` and `BluetoothGatt.refresh` by reflection, and the
broadcasts of the adapter's state, the bond and the pairing request, whose PIN
it answers with `setPin`. MeshCore's companion radios speak the Nordic UART
service (`6e400001-b5a3-f393-e0a9-e50e24dcca9e`: RX written, TX notified) and
pair with a PIN.

**The shell** (`player/BluetoothHost.cpp`, Windows.Devices.Bluetooth, from
Windows 10 1703, whose GATT client reaches devices it is not paired with): on a
thread of its own in the multithreaded apartment, as the app starts, Windows'
default adapter -- one that cannot be an LE central is no radio -- its radio's
state and every change after, the phone's name, and the LE devices it is paired
with; the rest goes on in coroutines on Windows' threads, never on the UI
thread.

| Android | Windows |
|---|---|
| a scan (`startScan`, `startLeScan`) | `BluetoothLEAdvertisementWatcher`, active unless every scan is opportunistic; an advertisement and its scan response, two of Windows' events, are one record, the device's last of each, their AD structures as Windows got them; connectable from the advertisement's type |
| `connectGatt` | `BluetoothLEDevice.FromBluetoothAddressAsync` (with the address's kind where it was heard) and the device's services asked for afresh, which makes Windows connect: connected once it has them, 133 when it could not reach the device -- or when anything else of Windows' failed; a `GattSession` with `MaintainConnection`, asked for by the device's id where Windows has one (`BluetoothDeviceId`, Windows 10 1709) and, on Windows 10 Mobile, which has none, the one of the device's first service -- with `autoConnect` the services are asked for again there every five seconds until the device answers, there being no session to wait with; then `ConnectionStatusChanged`: a drop is Android's 8 (Windows says not why), and with `autoConnect` Windows makes the connection again whenever it can |
| `discoverServices` | every service's characteristics and descriptors, uncached, by their attribute handles, which are Android's instance ids; a service Windows keeps to itself (HID) left out; a notifying characteristic whose Client Characteristic Configuration descriptor Windows does not list has one made up |
| `readCharacteristic`, `writeCharacteristic`, the descriptors' | `ReadValueAsync`, `WriteValueWithResultAsync` (with or without response); Windows' status made Android's: the ATT error as it is, 133 unreachable, 257 refused |
| the Client Characteristic Configuration descriptor written | `WriteClientCharacteristicConfigurationDescriptorWithResultAsync`, `ValueChanged` subscribed to first: each notification and indication is `onCharacteristicChanged` |
| `requestMtu` | the session's `MaxPduSize` (waited for a moment while it is still 23), never more than asked |
| `readRemoteRssi` | none: Windows tells no connection's signal; the core answers with the last advertisement's |
| `createBond`, `removeBond` | Windows' pairing with a ceremony of Megler's (`DeviceInformationCustomPairing`), `UnpairAsync` |
| `ACTION_REQUEST_ENABLE`, `enable()` | the phone's Bluetooth settings (`ms-settings:bluetooth`): Megler cannot turn the radio on |

**What a Windows lacks.** The host is compiled with a later Windows' headers
than the phone's Windows knows (10.0.15254 has the contracts of Windows 10
1703), and C++/WinRT reaches a member of a class's later interface through a
`QueryInterface` whose answer it does not look at: on a Windows without the
interface the call goes through null, on one of Windows' threads, and the
process ends. That is how 0.1.0.690 ended MeshCore's app as its radio was
tapped: `BluetoothLEDevice.BluetoothDeviceId` is `IBluetoothLEDevice4`'s, and
Windows 10 1709's. So the host calls nothing of a later interface on the class
itself: each is asked for as such -- one it needs gives the interface or
throws (`part<I>`), one the phone's Windows lacks is done without (`try_as`:
the device's id, an advertisement's kind of address) -- no result of an
operation, no element of a list and no argument of an event is taken for an
object before it is looked at, and every coroutine and every handler of an
event ends with a catch-all, an exception that leaves one being the end of the
process as well. What the app hears is what Android says of such a thing: a
connection not made (133, disconnected), a discovery that failed (257, or 133
when the device no longer answers), a read or a write with 133, the MTU 23, a
bond not made; the log says which of Windows' answers it was
("bluetooth: connection 1 to ... not made: ...").

**Pairing.** As on Android, a read or a write the device refuses for want of
pairing (`GATT_INSUFFICIENT_AUTHENTICATION` or `_ENCRYPTION`) while it is not
bonded makes the radio pair, and the request is sent again once it is: the app
hears `ACTION_BOND_STATE_CHANGED` (BONDING, then BONDED or NONE with its reason)
and the answer. Each request of the device's during a pairing -- a PIN, the
number it shows confirmed, a number to enter on it, a consent -- is Android's
ordered `ACTION_PAIRING_REQUEST` with its variant (and the number); a receiver's
`setPin` answers it. Where no receiver answers, the user is asked, as Android's
own pairing dialog asks: Megler's question for a confirmation or a consent, and
for a PIN Windows' own pairing, whose dialog asks for it (the app's ceremony is
given up for Windows').

*Proven:* under qemu, on a stand-in for the shell's radio
(`core/tests/mg_bluetooth_standin.c`: a radio with a MeshCore radio of the
Nordic UART service, which echoes what is written to it as a notification and
answers one characteristic only once bonded with the PIN 123456, and a beacon):
the core's tests (`mg_bluetooth_tests.c`: the state, the paired devices, the
devices heard, a connection's events in order and none after it is closed, the
RSSI from the last advertisement, advertisements dropped past the bound while
the answers wait, nothing after the app's end) and the test app `bluetooth` in
Java, as MeshCore's app uses it (docs/JAVA.md). `BluetoothHost.cpp` builds into
the phone's package and the PC's, and into the PC's test program, whose
`--bluetooth-windows` first has the host connect to devices made up as
Windows gives them (`core/tests/mg_bluetooth_windows.cpp`, C++/WinRT
implementations handed to the host in place of Windows' own,
`BluetoothHost::devicesFrom`; 62 checks): a MeshCore radio as Windows 10
Mobile shows it -- no `IBluetoothLEDevice4`, the session from its first
service, an MTU that is 23 at first, nulls in Windows' lists, a service
Windows refuses, a characteristic and a descriptor without their later
interfaces -- gone through as flutter_blue_plus goes (connect, MTU, services,
notifications on, writes, reads, the link lost and made again, disconnect),
and each way a connection is not made or a discovery fails (no device, an
object that is no device, no `IBluetoothLEDevice3`, out of range, no result,
a throw, no session, a device gone meanwhile, a disconnect while Windows is
asking), with what the app hears of each and no event twice or after a close.
Then it says this PC's radio through the host and the core's and listens
passively for three seconds (nothing sent, connected to or paired with) --
on the PC this was written on, which has no Bluetooth adapter, it says so.
*Expected:* everything the shell does with a real device -- a scan's
records, a connection, its database, writes, notifications, the MTU Windows
negotiates, pairing with a PIN -- which only a phone (or a PC) with a MeshCore
radio in range can show: the made-up devices answer as Windows' interfaces
say, not as the phone's radio does (whether its Windows gives the services of
a device it is not paired with, and a session with them); whether Windows 10
Mobile takes a custom pairing ceremony, or a PIN must go through its own
dialog.

## Wi-Fi

An app's `WifiManager` -- its scans, their results, the network the phone is
connected to -- gets the phone's Wi-Fi through a call of the shell's,
`megler_wifi_host` in `megler.h`: whether it can be scanned, a scan (waited
for), the connection. The core (`drivers/mg_java_wifi.c`) hands what the shell
found to the framework's `megler.Wifi`, which keeps Android's side: one thread
for the scans, the last results as Android's `ScanResult`s, the broadcast, the
rules of who may have them (docs/JAVA.md, "Wi-Fi, and Google's network
location"). What they are for, above all, is Google Play services' network
location, which runs in the app's process and finds the phone from the Wi-Fi
networks around it, as on Android: where Windows' own location gives a phone
the cell network's fixes alone, of 300 to 660 m, Google's Wi-Fi positioning gives
tens of metres.

**The shell** (`player/WifiHost.cpp`, Windows.Devices.WiFi, its work on a
thread of its own in the multithreaded apartment while the core's call waits):

| Android | Windows |
|---|---|
| whether the phone can scan | `WiFiAdapter.RequestAccessAsync` (the package's `wiFiControl`; nothing is shown to the user), the first adapter `FindAllAdaptersAsync` finds, and the Wi-Fi radio's state (Windows.Devices.Radios): on, off, refused, none |
| a scan (`startScan`) | `ScanAsync`, waited for ten seconds at most, then the adapter's `NetworkReport`: its `Timestamp`, and each network's `Bssid`, `Ssid` (text, handed over as UTF-8), `NetworkRssiInDecibelMilliwatts`, `ChannelCenterFrequencyInKilohertz`, `SecuritySettings` (authentication and cipher), `PhyKind`, `NetworkKind` |
| `ScanResult.timestamp` | the report's `Timestamp`, moved onto `elapsedRealtime`'s clock by the framework |
| `getConnectionInfo`'s network | the adapter's connected profile (`GetConnectedProfileAsync`) where it is a Wi-Fi one: its SSID; the access point it is associated with as Windows' WLAN service says it (`WlanQueryInterface`'s current connection, wlanapi.dll found by name: BSSID, PHY, receive and transmit rates, channel), its signal, channel and security as the last scan heard that BSSID; where Windows does not say the association, the access point of that SSID the last scan heard with the connection's signal bars (the strongest such) and the adapter's speeds (`InboundMaxBitsPerSecond`, `OutboundMaxBitsPerSecond`); kept ten seconds |

The core asks for no scan sooner than three seconds after the last began; the
framework answers the requests meanwhile with the scan under way or the next.
The log says what Windows answers of the access, the adapter and the radio as
it changes, a scan or a connection that fails, and what scans find: the first
eight one by one (how many networks, how many on 5 GHz, the strongest, how long
Windows took), then once a minute.

**The packages.** Megler's own manifest declares the device capability
`wiFiControl`, and so does an app's own package where the app holds the
location (docs/PER-APP-PACKAGES.md): Android gives a scan's results only to an
app that may have the location, and Google Play services in the app scans for
it with the app's own capabilities.

*Proven:* under qemu and on this PC, on a stand-in for the shell's Wi-Fi
(`core/tests/mg_wifi_standin.c`: four networks, a UTF-8 name, a hidden one, an
ad hoc one): the core's tests (`mg_wifi_tests.c`: no Wi-Fi, a scan's networks to
the last field, a scan bounded by the room given, the report's time, a scan
refused with the Wi-Fi off, the connection), the test app `wifi` (Java: the
broadcast, the results, the second scan's wait, two requests answered by one
scan, the callback, the connection, a `Parcel`) and the data app (no location
permission: no scan). `WifiHost.cpp` builds into the phone's package and into
the PC's test program, whose `--wifi-windows` scans this PC's Wi-Fi through it
and the core's. *Expected:* that a phone's scan is heard as said, and that
Google's location server answers Google Play services there: only a phone's
log shows it ("Google's network location: its first fix").

## Files and the shared storage

Android's paths are looked up in a mount table (`bionic/mg_libc_io.c`). What an
app sees, and where it is under the data folder (`LocalState` on a phone):

| Android | Here |
|---|---|
| `/data/app/<package>-1/` | the folder the app's APK is in (the shell's library, `LocalState\apks`), and each of its split APKs, wherever it is, as `split_<name>.apk` in it, a mount of that file alone (docs/JAVA.md, "Split APKs and bundles") |
| `/data/data/<package>`, `/data/user/0/<package>` | `apps/<package>/data` |
| `/storage/emulated/0`, and its other names `/sdcard`, `/mnt/sdcard`, `/storage/self/primary`, `/storage/sdcard0` | `sdcard`: **one storage for every app**, with Android's standard folders in it from the start (`Alarms`, `DCIM`, `Documents`, `Download`, `Movies`, `Music`, `Notifications`, `Pictures`, `Podcasts`, `Ringtones`) |
| `/storage/emulated/0/Android/data/<package>`, `.../Android/obb/<package>` | `apps/<package>/sdcard/Android/data/<package>`, `.../obb/<package>`: the app's own part stays with the app. Another package's is that package's own part, if it has run here (`mg_fs_other_app`), as Android 9 lets an app with the storage permission reach every app's; a package that has not run has none |
| `/storage/emulated/0/<name>` for a link | a folder of the phone's own, through the shell |

An app's own part of the storage is written to before the app has ever run
when it comes in an .xapk: the expansion files the bundle brings are put
there as it is unpacked (`megler_bundle_unpack`, which asks `mg_run_own_storage`
where that is), so a game finds its OBB at its first start, as on Android.

The other names of the storage are rewritten to the one before a path is looked
up, as Android's symbolic links would be followed, so `realpath` and `getcwd`
give `/storage/emulated/0/...`. A directory that exists only because something
is mounted below it (`/storage`, `/storage/emulated`, `/mnt`) can be stat'ed,
opened and listed, and a listing shows what is mounted in a directory whether
or not the host's folder has an entry of that name, once. A mount's own name
cannot be removed or renamed (`EBUSY`) and making it finds it there (`EEXIST`).
Below the shared storage a mount's name is matched without regard to the case
of ASCII letters, as Android's storage does not tell `Music` from `music`.
`statfs` and `statvfs` answer for every path with the real size and free room
of the volume the data folder is on, in 4 KB blocks.

A file's mode is not kept, but for its owner's write bit (the app owns its
files): `chmod`, `fchmodat` and `fchmod` keep it as Windows' read-only
attribute (as the owner's write bit on a POSIX host: `mg_path_set_writable`),
and `stat` (0440 for 0660), `access` with `W_OK` and an open for writing go by
it, whoever the process is on the host: 0464 is read-only, as Linux gives an
owner without its own write bit no writing. A read-only file is still removed
and replaced (`mg_path_remove` and `mg_path_rename` clear the attribute first,
as POSIX's unlink and rename look at the folder, not at the file), and the
shell removes an app's folders with such files in them (`files::remove`). Facebook makes each module it downloads
read-only (`File.setReadOnly`) and loads only one that is: "Downloaded module
file must be read only ... read only:false" (0.1.0.671), and none of its
language packs loaded. It asks `File.canExecute` too (a module must be
`!canWrite && !canExecute && canRead`), and `access` with `X_OK` said yes of
every file until 0.1.0.748, though `stat` gave none an execute bit: Messenger
586 still refused its language pack on 0.1.0.734. A file's owner execute bit
is now kept by the core for as long as the process runs (`exec_bit` in
`mg_libc_io.c`: by the host path, taken along by a rename, dropped by an
unlink and by a file made anew), and `stat` (0110 more) and `access` with
`X_OK` go by it: a file the app makes has none, as Android's have none; a
directory may always be searched, and the files of the app's library folder
are executable, as Android's package manager gives its libraries 0755. A new
start finds a file without it. A directory's mode, a file's other bits and the
files of a link to one of the phone's folders are as they were. A file's times are
set as `utimensat` sets them (`mg_path_set_times`: `SetFileTime`, or for a
file in a link through the handle its owner hands out to write it; a folder
there is left as it is), so `File.setLastModified` changes the time. `test_file_modes`
and `test_file_exec_bits` (`mg_storage_tests.c`), and the data app's steps
`file-read-only` and `file-execute` through `java.io.File`.

### The Android filesystem's owners and permissions

On a real Android device the owner and the writability of a file depend on
where it is, not on which app looks at it. The core once gave every path one
owner (uid 10100) and let the app write anything it could reach, its own
installed APK and `/system` included; that is wrong emulation, and it is now a
path/role-aware model (`fs_owner_of` and `fs_write_denied` in
`bionic/mg_libc_io.c`), applied the same way to every app. The owner the app
runs as is `u0_a100`, uid 10100, as `getuid()` and the rest report it
(`bionic/mg_libc_misc.c`). What `stat`, `lstat`, `fstat`, `statx`, `access` and
`faccessat` report, the core enforces: a path reported read-only is refused the
app's writes with the same errno the kernel would give.

| Where (the guest path) | Owner | Mode | A write by the app | AOSP source |
|---|---|---|---|---|
| `/system`, `/system_ext`, `/vendor`, `/product`, `/apex`, `/odm`, `/oem`, `/vendor_dlkm`, `/system_dlkm` | `root:root` (0:0) | dir 0755, file 0644 (0755 with an execute bit), world-readable | `EROFS` | the read-only system image: init mounts these partitions `ro` from the device fstab (`system/core/rootdir`, `system/core/fs_mgr`); ids in `android_filesystem_config.h` (`AID_ROOT` 0) |
| `/data/app/<pkg>-*/` — `base.apk`, `split_*.apk`, `lib/<abi>/*.so`, `oat` | `system:system` (1000:1000) | dir 0755, `base.apk` 0644, libraries 0755, world-readable | `EACCES` | the installed package, left owned `system:system` and world-readable by `PackageManagerService` + `installd` (`frameworks/base`, `frameworks/native/cmds/installd`); `AID_SYSTEM` 1000. The app is not the owner and `/data` is read-write, so the refusal is `EACCES`, not `EROFS` — an Android app cannot write its own APK |
| `/data/data/<pkg>`, `/data/user/0/<pkg>`, `/data/user_de/0/<pkg>`, and `/data/local/tmp`, `/tmp` | the app (10100:10100) | the host file's own writability (`mg_path_set_writable`) and execute bit (`exec_bit`); dir 0771, file 0660/0440 | allowed | the app's own data, created by `installd` owned `appuid:appuid` (`frameworks/native/cmds/installd`, `create_app_data`); the app owns and writes it |
| `/storage/emulated/0` (and its other names) | the app (10100), group `sdcard_rw` (1015) | writable; dir 0771, file 0660/0440 | allowed | the emulated external storage (sdcardfs on Android 9, `fs/sdcardfs`); the app holds `WRITE_EXTERNAL_STORAGE` on API 28. `AID_SDCARD_RW` 1015. A deliberate simplification of sdcardfs's gid derivation — the app owns the files it makes here either way |
| `/proc/self/*` (and the app's own pid, rewritten to `/proc/self`) | the app | as the virtual file is | — | `/proc/<pid>` is the process's own |
| other `/proc`, `/sys`, `/dev`, and the structural roots `/`, `/data`, `/storage`, `/mnt` | `root:root` | as the node/dir is | — | these are root's on Android |

Other packages' data under `/data/data` and `/data/user` is not mounted at all
and so is unreachable (`ENOENT`), as the app isolation already gives — no such
path reads as owned by this app's uid. The enforcement is in the guest syscall
layer only (`g_open` for create/truncate/write, `unlink`/`rmdir`/`mkdir`,
`rename` on either name, `chmod`, `utimensat`, and `access`/`faccessat` with
`W_OK`); the core's own opens that load the APK, a library or a log go through
the host layer (`mg_file_*`, `mg_path_*`) and are not the app, so placing an
app's libraries and staging its splits still work. Reads are never restricted —
the system image and the APK are world-readable, as the app reads its `base.apk`
and `.so`s constantly. The debug flag `files-writable-apk` (off by default)
lifts the refusal on `/data/app` only, to trace an app that wrongly relies on
writing its own files; the default is Android-truthful. `test_fs_ownership`
(`core/tests/mg_tests.c`) checks each owner and mode against the AOSP value and
that `access(W_OK)`, `open`, `unlink` and `mkdir` agree with what `stat` reports.

A rename is Linux's where Windows' would refuse it (`mg_host_win32.c`). Over a
file that is open or mapped, the file in the way is put aside and removed
when its last handle goes, and whoever had it keeps it (Google Play
services writes its Chimera config so). A folder with a file in it open or
mapped, which Windows will not rename whatever the opens shared, is moved
an entry at a time into a folder of the new name, a folder in it whole or
so in its turn, and the old one removed; whatever fails is put back. Play
services stages each module so, its APK open in the folder it renames, and
no module was staged before (576). A folder replaces an empty one, as
POSIX's rename does, and not one with something in it (`ENOTEMPTY`). The
core tests `test_rename_in_use` and `test_rename_dir_in_use` run on both
builds; on the PC's, these are Windows' own refusals.

The `/proc` and `/sys` files code reads to learn about the device are made up
(`synthetic` in `bionic/mg_libc_io.c`):
- `/proc/cpuinfo`, `/proc/meminfo`, `/proc/stat` and `/proc/version`;
- `/proc/self/cmdline` and `/proc/self/status`, whose memory lines are the
  kernel's: the size and resident size what Windows counts the process as
  using, `VmHWM` and `VmPeak` the most it has been seen to use there (Google
  Play services' memory metric reads `VmHWM`, and logged "failed to find:
  VmHWM" without it);
- `/proc/self/maps`, with a region for each loaded library's segment, and the
  JNI function table's page (and the JavaVM's) in a line of
  `/system/lib/libart.so`'s, `r--p`, where Android's ART has it (its RELRO):
  Discord Phoenix's runtime looks for that page in maps before it patches the
  table, and said "JNI table patch failed: ... is not in any mapping"
  (`t_jni_table_in_maps`); and the JNI functions' stubs in a line of
  `libart.so`'s, `r-xp`, as its code ("JNI functions an app may hook", below).
  Where the system's `libart.so` is loaded ("The system's libart.so", below)
  those are its own lines, from its file; before it is (or with no such file)
  the tables are the core's own page and the stubs an anonymous mapping, each
  listed under its name, and `mprotect` of the tables' page is said to work and
  changes nothing;
- `/proc/self/task` (a folder for each guest thread of the calling thread's
  process, by the id `gettid()` gives it, with its `comm`, `stat` and
  `status`: the process's, with the thread's id and name) and `/proc/self/fd`
  (a link for each descriptor open now); `status` and `stat` say the
  process's real number of threads. AppGuard (Ark ReCode's protection) lists
  both (`t_proc_tasks`);
- `/proc/self/smaps`, the same regions, each followed by Linux's fields with
  `KernelPageSize: 4 kB`. Instagram reads the page size there at its start;
  without the file it ended with "Could not get page size". Resident sizes
  are not known here and are 0;
- the CPU folders of `/sys/devices/system/cpu`.

The guest test `t_smaps` reads the page size as Instagram does, and
`t_proc_status` the memory lines of `/proc/self/status`.

**Links.** The user's music, pictures and videos are not the app's to open: on
the phone tried, `CreateFile2` and `FindFirstFileExW` are refused there (error
5) with every library capability declared. What Windows gives an app is
handles, through Windows.Storage's broker. So the host layer has *foreign
paths* (`host/mg_host.h`): `megler-link:/2/Camera Roll/a.jpg` is a file of root
2, and whoever owns the roots is asked for the operating system's own handle
for it -- a file's, a directory's to list, or whichever is there for its size
and times -- and to make, remove and rename by name. Every function of the
host layer that takes a path takes these, and from the handle on a file in a
link is read, written, mapped and listed by the same code as any other. A
link is a mount whose host path is such a root. The owner of the roots is the
shell, through `megler_storage_host` in `megler.h`: its links by name, each
writable or not, and four functions. A link that is not writable is refused
every change in `run/mg_run.c`, before the shell is asked, whichever part of
the layer wanted it. A rename between a link and anything else is `EXDEV`, as
between two file systems: the app copies and removes. A folder is also listed with each
entry's size and times from the listing itself (`mg_path_list_stat`, the
directory's own information: `FileIdBothDirectoryInfo` through its handle),
where asking each entry by its path would be a call to the broker each: the
media provider indexes the phone's folders so (docs/JAVA.md, "The media
provider: MediaStore"). And Windows' own picture of a file there -- out of its
thumbnail cache, a video's frame -- is the shell's to give
(`megler_storage_host.thumbnail`): asked for without waiting, answered on a
thread of the shell's, waited for by the core (`mg_run_storage_thumbnail`)
for so long; an answer that comes later finds its request still there and is
dropped.

The shell's side is `player/StorageHost.cpp`. Its links are the three
libraries' folders to save to as `Music`, `Pictures` and `Movies`
(`StorageLibrary`), the pictures' `Camera Roll` as `DCIM`, and any folder the
user added in Settings with the folder picker, which Windows remembers for the
app (`FutureAccessList`, the name kept as its metadata): the documents
library, the downloads and a memory card come in that way and no other. A
link that cannot be listed when Megler starts is left out, and the log has a
line for each. A handle comes from the folder's object:
`IStorageFolderHandleAccess::Create` for a file by its name,
`IStorageItemHandleAccess::Create` for a folder itself. A path is walked a
folder at a time (`TryGetItemAsync`) and the folders found are kept for half a
minute, so the next file of a folder costs one call. A file or an empty folder
is removed by marking it for deletion through a handle, where the file system
itself refuses a folder that holds something (the broker's `DeleteAsync` would
take the contents with it; it is the fallback, for a folder seen empty). A
rename in a folder is `RenameAsync`, a file to another folder `MoveAsync`; a
folder to another folder is tried through its handle and is `EXDEV` where
Windows will not. The app's threads have stacks of the app's choosing and no
COM apartment, so every call is done on one of up to four threads of the
host's own, in the multithreaded apartment, while the caller waits.

*Proven:* with a stand-in for the shell that opens folders of the tests'
scratch folder with the plain calls (`core/tests/mg_storage_tests.c`), on both
hosts, through the C library's functions as an app binds them: the five names
of the storage, the standard folders and each link once in a listing, files
and folders in a link, renames in a link, between links and refused across,
the app's own part where it was, a link that is only to be read, two threads
at once. And the same tests with the shell's own `StorageHost.cpp` in the
stand-in's place, on a PC (`mg_tests --storage-windows`): Windows.Storage's
real objects, but a test program is no app container and no broker stands in
between. *Expected:* that the broker hands an app on a phone what a PC's
Windows.Storage hands a program there. A phone was seen to give a file handle
that reads, writes, seeks, says its size and deletes, and a folder handle that
lists; everything else -- a handle for the attributes alone, a folder deleted
or renamed through its handle, what a folder's name asked for as a file is
answered with, a picked folder kept across starts -- has not been asked of a
phone. What asks is `megler_storage_check`: in every link the layer does,
through its own C library, what an app does to files, in a folder of its own
(`megler-storage-check`) that it removes again, and says each step and which
way Windows answered. **Settings › Check the Folders** runs it, and so does a
package built with `tools/build-appx.sh arm --auto storage`, into
`megler-auto.log`.

**Named pipes (FIFO).** `mkfifo`, `mkfifoat`, `mknod` and `mknodat` can create
a persistent FIFO node in the app's private data, not in shared storage or
foreign paths. The node is identified by its open backing file, not by its
pathname: renaming it preserves the open pipe, and removing and recreating it
does not reuse the old pipe. The backing file contains metadata only. Pipe
contents live in the guest descriptor layer and disappear with the last open
end. This is not a host FIFO and does not connect separate runtime processes.

Blocking open pairs readers and writers through the guest's interruptible wait
mechanism. The same descriptor layer handles nonblocking open, EOF, broken
pipe, `FIONREAD`, `poll`/`select` and epoll. Stat and directory listings report
the FIFO type. Legacy and `*at` raw syscall numbers are generated from the
Android NDK ABI headers.

**SQLite I/O diagnostics.** The log includes up to 40 warnings per runtime
for failed or short writes, failed resize or flush, mutation of an open
database's path, and locks issued by different loaded images on the same
file. An extensionless file is recognized when it uses SQLite lock bytes;
the lock request's guest ABI selects the offset width and alignment.
Warnings do not change lock or flush semantics. Routine WAL/SHM/journal
removal is not a warning.

**Watches (inotify).** `inotify_init`, `inotify_init1`, `inotify_add_watch`
and `inotify_rm_watch`, in the C library and by number, give a descriptor that
reads the events of what the app's own calls do to the files and directories
it watches (`bionic/mg_libc_io.c`, "inotify"): a file made (`IN_CREATE`, from
an open with `O_CREAT` that made it, and `mkdir`'s with `IN_ISDIR`), opened,
read, written or truncated, closed after writing or not (when its last
descriptor goes, as Linux releases a file), its mode changed, moved
(`IN_MOVED_FROM` and `IN_MOVED_TO` with one cookie, `IN_MOVE_SELF`) and
removed (`IN_DELETE`, `IN_DELETE_SELF`, then `IN_IGNORED`). Every file call of
the app comes through this file, its Java's (libcore's natives) as much as its
native libraries', so what one thread writes another is told of; what another
process changes is not seen. A watch is of a path: a file moved takes its
watches with it. The events are queued and read as Linux's (a record of 16
bytes and the name padded to 16, the same event as the last unread one not
queued twice, `IN_Q_OVERFLOW` past 16384), with `poll`, `select`, `epoll` and
`FIONREAD`; with no watch anywhere the file calls look nothing up.
Firebase Cloud Messaging's C++ library waits in one for the file its Java side
writes the messages into, and asserted that `inotify_init` gave a descriptor:
with `ENOSYS` Jetpack Joyride ended in `abort()` at every start (0.1.0.681).
*Proven:* `mg_tests`' "inotify" (under qemu and on the PC): a thread waiting
in `read` as Firebase's does while another writes the file and closes it, and
each kind of event on a file and on its directory.

**Signals read as data (signalfd).** `signalfd`, and `signalfd4` and
`signalfd` by number, give a descriptor that reads the signals of its mask
that wait -- the reading thread's and the process's, as Linux's
`dequeue_signal` takes them -- as 128-byte `struct signalfd_siginfo` records
(`bionic/mg_libc_io.c`, "signalfd"): its number, `SI_TKILL` for one sent to a
thread and `SI_USER` for `kill`'s, the app's pid and uid. Readable for `poll`,
`select` and `epoll` while one waits; `SFD_NONBLOCK` and `SFD_CLOEXEC`; a
second call with the descriptor changes its mask. A signal waits only where it
is blocked: a thread that blocks one keeps it, whatever its handler, until it
unblocks it (then the handler runs) or a signalfd reads it -- `raise`,
`pthread_kill` and `tgkill` of such a signal leave it so, as Linux does -- and
`kill` of the app's own process by a thread that blocks the signal, which an
open signalfd's mask has, leaves it waiting for the process
(`bionic/mg_libc_misc.c`, "signals"). Apple's libdispatch reads its signal
sources' signals so (Apple Music's `libdispatch.so` imported it, and it was
missing, 0.1.0.826). *Proven:* `mg_tests`' `t_signalfd` (under qemu): raise's
and kill's signals read and seen by `poll` and `epoll`, the mask changed, a
thread blocked in a read woken by a `pthread_kill`, a waiting signal's handler
run as it is unblocked, `signalfd4` by number.

**Arguments (getopt).** `getopt`, `getopt_long` and `getopt_long_only`, with
`optarg`, `optind`, `opterr`, `optopt` and `optreset`, are bionic's -- OpenBSD's
`getopt_long.c` -- written over (`bionic/mg_libc_misc.c`): GNU's permutation
of the arguments that are not options (unless the option string begins with
`+` or `POSIXLY_CORRECT` is set), `-` in front returning them as option 1,
long options by abbreviation and with `=`, `:` in front for a missing
argument, `optind` 0 or `optreset` to start over. Libraries parse argument
vectors of their own with them: Apple Music's `libmediaplatform.so` imports
`getopt_long` (0.1.0.826). *Proven:* `mg_tests`' `t_getopt`.

**Named pipes (mkfifo).** `mkfifo`, `mkfifoat`, `mknod` and `mknodat` with
`S_IFIFO` (in the C library and by number) make a named pipe's node: a file on
the host whose whole content says it is one (`bionic/mg_libc_io.c`, "Named
pipes"), so that it is there after the process ends, goes with `unlink` and
`rename` as any file, and `stat`, `lstat`, `fstat` and `readdir` say `S_IFIFO`
and `DT_FIFO` of it with no size (`opendir` lists a folder with its entries'
sizes, `mg_path_list_stat`, and reads only a file of the mark's size). Opened,
it is an end of one pipe of the process's for that node, shared by every
descriptor of it, as Linux's `fifo_open` gives it: `O_RDWR` never waits,
`O_RDONLY` waits for a writer and `O_WRONLY` for a reader, `O_WRONLY |
O_NONBLOCK` with no reader is `ENXIO`; then read, write, `poll`, `select`,
`epoll` (edge-triggered too), `FIONREAD` and `fcntl` as on any pipe, a reader's
hang-up only once a writer came, the bytes gone with the last end. An app is
one process here, so no other process meets its pipe. Not on the shared
storage or in a folder of the phone's own (`EPERM`, as Android's sdcardfs).
Realm makes one beside each database for each of its interprocess condition
variables and one for its notifier, and threw "Failed to create fifo" from
`Realm.getDefaultInstance` while `mkfifo` was `EPERM`: Friendly For Twitter
and every app on Realm ended at its first screen (0.1.0.825). *Proven:*
`mg_tests`' guest library, `t_fifo` (Realm's calls in its order, then the rest
of Linux's rules; under qemu and on the PC's x64 build).

## The network

An app's sockets are the phone's own: Winsock 2, which an app container may
use (the package declares `internetClient`, `internetClientServer` and
`privateNetworkClientServer`, which together are what Android's INTERNET
permission allows). Three layers:

- **The host** (`host/mg_host.h`, "sockets"; Winsock in `mg_host_win32.c`,
  BSD sockets in `mg_host_posix.c`) has sockets, the system's resolver and the
  list of interfaces in neutral terms of its own: its own families, options,
  flags and errors, an address structure of its own. A host socket never
  blocks.
- **bionic** (`bionic/mg_net.c`: sockets; `bionic/mg_netdb.c`: names,
  addresses, interfaces) is what an app links against. It turns Linux's ABI
  into the host's and back: the numbers (`AF_INET6` is 10 on Linux and 23 on
  Windows, `SOL_SOCKET` 1 and 0xFFFF, the `SO_*`, `IPPROTO_*`, `TCP_*` and
  `MSG_*` options and flags), the structures (`sockaddr_in6`, `msghdr`,
  `linger`, a `timeval` where Windows takes milliseconds, `ip_mreqn`,
  `group_req`, `ifreq`), and the errors as Linux's errno. `struct addrinfo`
  is bionic's, whose order is BSD's -- `ai_canonname` before `ai_addr`, the
  same as Windows', the other way round from glibc's. An option with no
  meaning on the host succeeds and is logged once.
- **The descriptor table** (`bionic/mg_libc_io.c`): a socket is a descriptor
  like a file, so `read`, `write`, `close`, `dup`, `fcntl` (`O_NONBLOCK`,
  `FD_CLOEXEC`), `ioctl` (`FIONREAD`, `FIONBIO`, the `SIOCGIF*` questions)
  and `fstat` (`S_IFSOCK`) work on it.

Windows is made to answer as Linux does where Android code depends on it.
libcore makes every socket an IPv6 one and reaches IPv4 addresses through it
as `::ffff:a.b.c.d`, which works because the host turns `IPV6_V6ONLY` off
(Linux's default, not Windows'). A UDP socket is not told of an earlier
datagram's ICMP refusal, as Windows otherwise would on the next receive. A
refused connection to the machine's own address is refused at once (Windows
retransmits the opening segment twice first, a second or more). Linux's
`SO_REUSEADDR` is kept and not given its Windows meaning (which lets a second
socket take a port another listens on). On Aurora the guest's `SO_REUSEPORT`
is read and written on the Linux socket; opted-in UDP sockets can share a
port without admitting an exclusive bind. A failed connection's error is said
once. A datagram larger than the buffer is cut short and said so with
`MSG_TRUNC`, where Windows calls it an error.

**Names.** `getaddrinfo` and `android_getaddrinfofornet` (libcore's
`InetAddress` goes through the latter) ask the host's resolver (`GetAddrInfoW`)
for names. Numbers, and `localhost` -- 127.0.0.1, as Android's hosts file has
it -- need no network. With no type asked for, every address comes once as a
datagram entry and once as a stream entry, as bionic gives them.
`getnameinfo`, the `gethostby*` calls, `inet_pton`/`inet_ntop` (IPv6 written
as bionic writes it), services and protocols by name are there too.

On Aurora, the native multinetwork calls validate handles against the
published default bearer; zero selects the system default.
`android_setsocknetwork` checks the open Internet socket, and the process
and DNS setters retain separate selections. Neither changes the host routing
table or pins an interface. Resolver traffic still uses the host resolver.

libandroid's DNS queries (`<android/multinetwork.h>`, API 29), which Chrome
asks its names through: `android_res_nquery` and `android_res_nsend` return a
descriptor at once (on Android a socket to netd's `dnsproxyd`), readable once
the answer is there; `android_res_nresult` reads the rcode and the raw answer
from it and closes it; `android_res_cancel` closes it. The question is put to
the same host resolver on a thread of the core's (eight at most), and its
answer written as a DNS server's: the query's id and question, A or AAAA
records of the addresses it gave (TTL 60 s: the host does not say the
records' own), NXDOMAIN for a name it says does not exist, and for one that
exists NOERROR with no records for every other type (HTTPS, SVCB, TXT: the
host answers addresses only), SERVFAIL when it could not tell. A network is
named by Android's handle (the published default netId shifted up 32 bits
over `0xcafed00d`, as `Network.getNetworkHandle` gives) or 0;
`android_getaddrinfofornetwork`,
`android_setsocknetwork` and `android_set/getprocnetwork` take the same.

**Interfaces** are the host's (`GetAdaptersAddresses`) under the names an
Android phone gives them: `lo`, `wlan0`, `eth0`, `rmnet0`, each with a link
entry (`AF_PACKET`) and its addresses, as Linux's `getifaddrs` lists them;
`java.net.NetworkInterface` reads them through `getifaddrs`,
`if_nametoindex` and `SIOCGIFFLAGS`. Interfaces that are down and the host's
own tunnels are left out.

Code with no `getifaddrs` to call -- Android's C library has it from API 24
on only -- asks Linux's kernel for the same lists on a socket of
`AF_NETLINK`, `NETLINK_ROUTE`: Dart's `NetworkInterface.list` in every
Flutter app, Go's `net.Interfaces`, Chromium. That socket is one of the
app's own (below) and what is sent on it is answered at once
(`mg_net_rtnetlink` in `mg_netdb.c`): the dumps of `RTM_GETLINK` and
`RTM_GETADDR` as `RTM_NEWLINK` and `RTM_NEWADDR` messages made of that same
list, in datagrams of 2048 bytes at the most (Dart's buffer), ended by
`NLMSG_DONE`. `RTM_GETROUTE` is answered as far as those interfaces tell:
the route to one address (`ip route get`) -- the machine's own by the
loopback, one on an interface's network by that interface, any other by the
default interface (Ethernet, Wi-Fi, the cellular network, then any other, of
those with an address of the family that reaches beyond its link), else
`ENETUNREACH` -- and the dump, each interface's networks and a default route;
no gateway is said, the host's routing table not being read. Firefox's Gecko
(`NetlinkService`) takes the link to be up only when the route to 8.8.8.8 or
2001:4860:4860::8888 is answered, and with `EOPNOTSUPP` it was offline: no site
opened (report #155). Neighbours and one link asked for by its index are not
answered (`EOPNOTSUPP`, noted in the log once), a request that would change
anything is `EPERM`, nothing is announced to the groups a socket binds (an
app waiting there for a change of address hears none), and a netlink
protocol other than `NETLINK_ROUTE` is `EACCES`, as an app is told on
Android.

**The app's own sockets.** `AF_UNIX` is implemented in the process, in
`mg_net.c`: `socketpair` of stream, datagram and seqpacket sockets, and names
(paths or abstract) bound, listened on and connected to. Nothing outside the
app could be reached on a phone anyway. Libraries make such a pair as a
wake-up channel, and libcore makes one to stand in for a socket it closes
under a blocked thread. The `AF_NETLINK` socket above is kept there too: its
port is the process's id for the first one and a number of its own for each
other, as Linux gives them, since code compares an answer's port with
`getpid()` or with `getsockname`.

### Waiting on sockets with everything else

poll, select and epoll are given a mix: a socket and the pipe an engine's
loop is woken by, a socket and an eventfd, sockets and files. On Windows
`WSAPoll` takes sockets only -- and on the Windows these phones have, before
Windows 10 2004, it never reports a connection attempt that failed -- and
nothing of Windows' waits on the layer's pipes and eventfds, which are not
handles. So the wait is not the host's at all. Every descriptor of the layer
already waited one way: under the descriptor table's lock, each thread on a
condition of its own, woken by the changes of what it looked at. Sockets
were made to fit that:

- Each host socket has an event that Winsock sets on each of its network
  events (`WSAEventSelect`), and a thread-pool wait watches the event. When it
  fires, the events are taken (`WSAEnumNetworkEvents`), what they say that
  cannot be asked later is kept (how a connection attempt ended, that the
  other side closed), and the change is announced (`mg_fd_notify`). On Linux
  one thread waits on all host sockets at once, edge-triggered (`epoll` with
  `EPOLLET`), and announces likewise.
- A waiter looks at what holds under the lock -- for a host socket, `select()`
  with no wait on Windows, `poll()` on Linux -- noting each object it looks at,
  and then waits on its condition. A pipe's or an eventfd's change wakes the
  waiters that looked at that pipe (either end) or eventfd; an announcement,
  which does not say which socket changed, wakes those that looked at any
  socket. The announcement takes the same lock, so a change that comes after
  the look wakes the waiter and none is missed; a wait that looks at a socket
  also looks again every 200 ms at the latest.
- Winsock's events are edges, and room to send (`FD_WRITE`) is announced only
  after a send that found none. So a send that took part of what it was given
  is asked again with the rest until Winsock has taken all of it or refused
  some: then the edge is armed.

This costs one more thread hop per change than a native wait, and needs no
thread of the layer's own on Windows. Every change once woke every waiter of
the process, which each looked again at all of its own, in turn, under the one
lock: 2000 bytes passed back and forth between two threads over pipes took
87 ms with no other waiter and 1.76 s while 32 other threads waited in
`epoll_wait` each on an eventfd of its own, as an app's Loopers do, and Play
Store downloaded apps at 270 KB/s, each QUIC packet of its 1.3 KB waking all of
its threads and Google Play services' (package 575). Now 110 ms and 119 ms
(`t_wait_herd`, `core/tests/guest/t_basic.c`). Blocking calls -- `accept`,
`connect`, `recv`, `send` on a socket without `O_NONBLOCK` -- wait the same
way, so `SO_RCVTIMEO` and `SO_SNDTIMEO` are the limits of that wait, and a
signal sent to the thread ends it. That last matters for Java: libcore
closes a socket that another thread is blocked on by putting a dead pair in
its place (`dup2`) and sending that thread signal 34
(`AsynchronousCloseMonitor`), whose handler does not ask for `SA_RESTART`; the
blocked call must end with `EINTR`, and `ServerSocket.close()` then ends
`accept()` with "Socket closed". Signals above 32 are kept in a word of their
own for that. poll, select and epoll end with `EINTR` when any handler ran,
as Linux's do; the looper's own waits go on.

*Proven:* on this PC (the Win32 host) and under qemu (Linux), by
`core/tests/mg_net_tests.c` over loopback, through the C library as an app
calls it -- TCP over IPv4 and over IPv6 reached as `::ffff:127.0.0.1`,
blocking and not, refusal, accept with a timeout, 6 MB with a blocked and with
a polling writer, shutdown and the end of a stream, UDP, options, AF_UNIX,
poll, select and epoll each woken by a socket, a pipe and an eventfd alone,
`getaddrinfo`'s results word by word as guest code reads them, and (under
qemu) signal 34 ending a blocked accept and a blocked read; and from Java
under qemu by the test app `data` (`InetAddress`, `HttpURLConnection` against
a `ServerSocket` of the app's own, `DatagramSocket`, a `ServerSocket` closed
under its accepting thread, a `java.nio` selector woken from another thread
and then serving two channels without blocking, `NetworkInterface`). The check a phone runs
(`megler_net_check`) reaches the internet from both. *Expected:* that a phone's
Winsock in an app container does what the PC's does, loopback within the
process included (Microsoft's documents allow it within a process).
`tools/build-appx.sh arm --auto net` asks. No TLS: an https connection fails
with an `SSLException`, as it did before there were sockets.

*Seen on the phone* (the Self-test of 0.1.0.138): a connection to a closed
port on 127.0.0.1 is not refused. The SYN goes unanswered: a non-blocking
connect is still `EINPROGRESS` after 5 s, and a blocking one ended with
`ECONNREFUSED` only after about two minutes (127 s). The PC and Linux refuse
it at once. In a later Transit run, the same delay in a DroidGuard loopback
probe exceeded Google Play services' 60-second deadline for a device-key
token (see [MICROG.md](MICROG.md)).

In the ARM32 app container, Megler sets Winsock's `TCP_MAXRT` to two
seconds for a loopback TCP connection attempt, restores the socket's old
setting when the attempt ends, and reports `ECONNREFUSED` if it expired.
This covers IPv4, IPv6 and IPv4-mapped loopback addresses. The network test
requires a refusal for both blocking and non-blocking connects, and the
on-device `--auto net` check tries both modes through an IPv4-mapped IPv6
socket.

## The Java side

No Java runs. `jni/mg_jni.c` is a `JNIEnv` over classes, methods and fields that are
looked up by name; a method is either implemented in C by a driver or logs once and
returns zero. `jni/mg_jni_android.c` has what every app asks of an activity: the
package name, the data directories, the display, `Build`.

A **driver** (`drivers/`) plays the part of one kind of app's Java shell. There is
one so far: `NativeActivity`, which is what Android itself provides for apps with no
Java (`android:hasCode="false"`, or Android's own `android.app.NativeActivity` as
the activity). Its activity object is a stand-in with a name, and no Java runs. An
activity of the app's own that names its library with `android.app.lib_name` is the
app's Java code, and the Java driver runs it whether it is NativeActivity's subclass
or not (issue #23): KOReader's launcher, a NativeActivity of its own, asks its
activity for `extractAssets()` and some eighty more through JNI on
`ANativeActivity.clazz`, and under the NativeActivity driver every answer was zero
and it ended at its start. Under the Java driver the framework's
`android.app.NativeActivity` (the overlay's, Android 9's) loads the library through
the app's class loader and calls its entry with an ANativeActivity whose clazz is the
app's activity (`drivers/mg_java_ndk.c`, "NativeActivity"); the window's surface is
taken (`Window.takeSurface`: a SurfaceView under the content, the whole of the
decor) and so is its input (`Window.takeInputQueue`: the decor's touches and keys go
into the core's AInputQueue, and a key native code leaves unhandled goes on to the
activity, as on Android). An activity that starts its library through JNI itself, as
Qt's QtActivity does (2GIS, `libv4android.so`, 277 MB, taken for a NativeActivity
until package 576), is a Java app likewise. Whether the library exports
NativeActivity's entry (`ANativeActivity_onCreate`, or `android.app.func_name`) is
still looked for among its dynamic symbols (`native_entry`, `apk/mg_apk.c`), for the
report's note: the look reads the library where it lies in whichever APK has it
(`mg_zip_cursor`, `zip/mg_zip.c`): its headers, its dynamic section, and through
its GNU or SysV hash table the bucket, chain, symbol and name the dynamic linker
would read -- a stored library a few small reads, a deflated one inflated as far as
its dynamic section, its first 32 MB kept for the tables before it. The bundle tests
make the natives app with a library of 40 MB whose dynamic section is at 40 MB,
stored (a hole in the file) and deflated. The NativeActivity driver loads the
library, calls `ANativeActivity_onCreate`, and makes the activity's callbacks in the
framework's order on a thread that stands for Android's main thread. Apps built on
`android_native_app_glue` run on top of either.

Engines whose Java shell does more (Unity, Unreal, Godot) each need
their own driver; cocos2d-x's Cocos2dxActivity, like libGDX's activity, is an
Activity with a GLSurfaceView that loads the engine through JNI, and an app with
it runs as the Java app it is (Zalo carries it for its mini-games). So does an
SDL app: SDLActivity loads libSDL2.so and the game's libmain.so, runs its
SDL_main through JNI on a thread of its own and draws with EGL on its
SurfaceView (Minecraft: Story Mode was refused as an engine with no driver). Apps written in Java need a Java
runtime: `core/src/dvm`, a Dalvik interpreter. Until it is started nothing above
changes -- the classes are C, and an app with a native engine pays nothing for
it. Once started there is one Java world: every class the JNI layer knows has a
runtime class (one a DEX file defines, or a stand-in for a class that exists
only in C), every object is the runtime's, and there is one pending exception.
It starts either on a small java.lang of its own (the tests') or on Android 9's
libcore, whose native libraries are guest libraries like an app's, loaded by the
same linker. [JAVA.md](JAVA.md) is its design, what is proven, and the plan.

**JNI functions an app may hook.** On Android the JNIEnv and JavaVM functions are
libart.so's code, and an app may hook them as any code: make the page writable
with `mprotect`, write a jump to its own function over the first instructions,
and call the original on through a trampoline that runs the instructions it
overwrote and jumps back past them. AppGuard (Ark ReCode's protection) hooks
`FatalError` so as it starts. Here the functions are the core's, in Megler.exe,
whose pages are no app's: `mprotect` refused the page, AppGuard wrote its hook
there all the same, and the app ended. So each slot of the two tables points to a
stub of its own in memory of the app's: the system's `libart.so`'s, once the
loader has it ("The system's libart.so", below: its stubs jump through the core's
table of the functions, and its tables are in its RELRO), and until then (or with
no such file) an anonymous mapping made with the tables, listed in
`/proc/self/maps` as `libart.so`'s `r-xp` code, whose stubs put the
core's function's address in the intra-procedure scratch register and jump there
(`jni/mg_jni.c`, `stub_write`): on 32-bit ARM `movw ip; movt ip; bx ip` (Thumb,
16 bytes), on ARM64 `movz`/`movk x16` four times and `br x16` (32 bytes), on
x86_64 `movabs r11; jmp r11`, on x86 `mov eax; jmp eax`, padded with `nop`. Its
first instructions use no pc-relative operand, so a hook that copies them into its
trampoline without looking at them runs them there as they are. The stubs share
pages, as libart.so's functions do, in the middle of a read-execute mapping of
192 KB: a hook asks `mprotect` for a window round the function lined up as it
takes pages to be -- AppGuard for the 16 KB from the 16 KB boundary below
`FatalError` -- and with the stubs on a page of their own that window began on
memory of no one's, which `mprotect` refuses whole (as Linux refuses a range with
a hole), and AppGuard wrote into the stubs all the same. Any window lined up on up
to 64 KB round a stub, and the block before it, is the mapping's. `mprotect` gives
it what it is asked as it does any mapping of the app's, writable and executable
at once where the phone allows it. A JNI call costs one jump more; the flag
`jni-direct` puts the core's functions in the tables, as before. The guest test
`t_jni_hook` hooks `GetVersion` so on each processor (8, 16, 14 and 5 bytes
overwritten, copied as they are; AppGuard's 16 KB window), calls it through the
table and the original through the trampoline, and puts it back; `t_jni_calls`
times a call through the stub and through the core's function.

**ART's own objects an app reads: DexFile.mCookie.** On Android 6 and later
`dalvik.system.DexFile`'s cookie (`mCookie`, the same array in
`mInternalCookie`) is a `long[]` of native pointers that ART makes
(`dalvik_system_DexFile.cc`, `ConvertDexFilesToJavaArray`): `[0]` the
`OatFile` the DEX files were opened from, `[1..n]` each DEX file's
`art::DexFile`. libcore hands it only to the runtime's natives; protection
code reads it: AppGuard (Ark ReCode's) walks the app's class loader's
`pathList.dexElements` to the element whose `path` ends with `base.apk`,
reads that `DexFile`'s `mCookie` through JNI, takes `[1]` and the object's
`begin_`, and parses the DEX there (an "fdex" trailer inside the header's
`file_size`, a table of payloads it names). Here (`dvm/mg_dvm_artdex.c`) the
cookie is `long[1 + n]`: `[0]` is 0 -- no oat file: Megler serves no `.odex`
or `.oat` of the app's, and ART 9 leaves the slot null when it opened the DEX
files from the APK itself -- and `[1..n]` hold the runtime's indices of the
file's DEX files (negative, `-(index + 1)`) until an app's code reads the
cookie: JNI's `GetObjectField` or `Field.get` of `mCookie` or
`mInternalCookie` (`mg_dvm_cookie_seen`; two pointer compares on that path).
Then each becomes an `art::DexFile` in Android 9's layout
(`art/libdexfile/dex/dex_file.h`), made once per DEX file and kept, as ART
keeps a DEX file open. In words W of the guest's pointer size:

| at | field | what it holds here |
|---|---|---|
| 0 | vtable | 0: no virtual method of ART's runs here |
| W | `begin_` | the DEX file's bytes as the runtime has them: its view, or a view of the whole file where the runtime's leaves its code out ("The code left out of a DEX file's view") |
| 2W | `size_` | its size (the header's `file_size`) |
| 3W, 4W | `data_begin_`, `data_size_` | `begin_` and `size_`: a standard DEX file's data is the file |
| 5W..8W | `location_` | libc++'s `std::string`, its long form (capacity \| 1, size, data): the file's path, `<apk>!classes<N>.dex` for an APK's later DEX files, `Anonymous-DexFile@<begin>-<end>` for one from memory |
| 8W | `location_checksum_` | the CRC-32 of its bytes: for a DEX file of an APK, its zip entry's CRC; for one the app opened while it ran, what `OpenCommon` was given ("The system's libart.so", below): a `.dex` file's header checksum, 0 for one from memory |
| 9W..15W | `header_`, `string_ids_`, `type_ids_`, `field_ids_`, `method_ids_`, `proto_ids_`, `class_defs_` | where the header puts them in `begin_`'s bytes |
| 16W..19W | `method_handles_`, `num_method_handles_`, `call_site_ids_`, `num_call_site_ids_` | from the file's map list, 0 where it has none |
| 20W | `oat_dex_file_` | null: no oat file |
| 21W | `container_` | null: the view is the runtime's own |
| 22W | `is_compact_dex_`, `is_platform_dex_` | false, false |

The DEX files of a cookie are those its open added, else those registered
under its file's name; `defineClassNative` finds an in-memory DEX file by the
cookie's slot as before. The natives test app's step `art-dexfile` reads it
as AppGuard does, from native code and by reflection.

**The system's linker.** Android's `/system/bin/linker` (`linker64`) is a file
mapped from itself, whose `.symtab` names its own functions with the prefix
`__dl_`. Protection code finds them there: AppGuard looks in maps for an
executable line of `/linker`, reads the file, and hooks
`__dl__Z9do_dlopenPKciPK17android_dlextinfoPKv` (it looks for
`__dl__Z10dlsym_implPvPKcS1_PKv`, do_dlopen's failure guard and the linker's
`__openat`, `read` and `__mmap2` too). Megler's linker is such a file
(`tools/libc-so.py`'s linker mode, `tools/linker-calls.c`, built beside
libc.so by `tools/build-libc.sh`): those functions under their names, local
and hidden, each with the pad of `nop`s a hook copies as it is; `__openat`,
`read` and `__mmap2` (`mmap64` on the 64-bit ABIs) go on to the core's,
`do_dlopen` and `dlsym_impl` to the core's `__loader_android_dlopen_ext` and
`__loader_dlsym`/`__loader_dlvsym`, the failure guard runs where a dlopen
fails; its exports `__loader_dlopen`, `__loader_android_dlopen_ext`,
`__loader_dlsym` and `__loader_dlvsym` go through `do_dlopen` and
`dlsym_impl` as bionic's `dlfcn.cpp` does, the other `__loader_*` straight to
the core's. The loader maps it beside libc.so (`system_libc`), under the
linker's path in maps and as a file; its pages asked writable and executable
are so at once, as libc.so's. libdl.so's `dlopen` and `dlsym` (the core's) do
not go through it yet, nor does `System.loadLibrary`: a hook on `do_dlopen`
sees the linker's own exports' calls only. `t_linker_real` finds it as
AppGuard does and hooks `do_dlopen`.

**The system's libart.so.** Android's runtime is a library, `/system/lib/libart.so`
(`lib64`), mapped from its file where maps says: the JNI functions are its code
and their tables its data, and protection code looks ART's own C++ entry points
up in it. AppGuard (Ark ReCode's) takes the library's first line in maps for its
ELF header, walks the program headers to its dynamic section and that to its
`.dynsym` and `.dynstr`, reads each symbol's name with `process_vm_readv` on its
own process (by number: 376 on 32-bit ARM, which Megler now answers, copying what
can be read and saying EFAULT where nothing could; a library's text not yet filled
is filled first), and calls `abort()` where a name it needs is not there. Which
names it asks for follow the API level (the greater of `ro.build.version.sdk`
and the ART module's version): on Android 9 `art::ArtDexFileLoader::Open` and
`art::OatFileManager::OpenDexFilesFromOat` in libart.so (it hooks the latter,
ART's open of an APK's DEX files), `art::DexFileLoader::OpenCommon` in
`libdexfile.so`, `art::Runtime::instance_` and
`art::Runtime::IsVerificationEnabled` (whose code it reads for the offset of
`verify_`); on Android 10 and later `ArtDexFileLoader::Open` is libdexfile.so's
too, and OpenCommon that version's -- Android 14's at the level Megler's
framework says, 34 (docs/STATUS.md, Ark ReCode). Megler's `libart.so` is such a file (`tools/libc-so.py`'s art mode and
`tools/libart-calls.cpp`, linked by `tools/build-libc.sh` beside libc.so; the
Android root's `lib/libart.so` and the guest tests' `system/libart.so`), which the
loader maps beside libc.so and the linker (`system_libc`), its pages asked
writable and executable so at once, as theirs:

- the JNIEnv's 240 stubs and the JavaVM's 8, each the pad of `nop`s a hook copies
  as it is and a jump through the core's table of the functions (one GOT entry,
  `__megler_jni_env_core` or `__megler_jni_vm_core`, and the slot's word in it), in
  the middle of 192 KB of the library's code; and the two tables in its RELRO,
  each slot its stub's. The core reads where the tables are from the file's
  `.symtab` (local symbols, no export), nulls the slots of functions it has not,
  and points every JNIEnv and the JavaVM at them (`mg_jni_runtime_tables`); the
  anonymous mapping and the core's page leave maps then. A JNI call costs the
  same jump it did;
- `art::DexFileLoader::OpenCommon` and `art::ArtDexFileLoader::Open` under
  Android 9's names (OpenCommon here, where Android 9 has it in libdexfile.so,
  which Megler has not yet), each a hookable entry (the pad, then a jump) into C++ with
  ART's signatures: libc++'s `std::string const&`, the `std::unique_ptr` result
  returned through the hidden pointer (r0 on 32-bit ARM, x8 on ARM64, rdi on
  x86_64, the stack on x86), `error_msg` a `std::string*`, the container a
  `unique_ptr` passed by its address. OpenCommon's work is the core's: the
  `art::DexFile` of the bytes it is given, in Android 9's layout ("ART's own
  objects an app reads", above), named and checksummed as asked;
  `ArtDexFileLoader::Open` goes through OpenCommon as ART 9's does (no data
  section of its own, no container);
- `art::Runtime::instance_`, pointing at a Runtime object of 2 KB in the
  library's data, and `Runtime::IsVerificationEnabled`, written as ART's compiler
  writes it (`ldrb.w r0, [r0, #0x2f8]` first on 32-bit ARM): `verify_` is a byte
  at 0x2f8, `verifier::kNone`, which is what Megler's runtime does -- it verifies
  no bytecode --, and the function answers false.

The runtime opens the DEX files an app opens while it runs as ART 9 opens them,
through OpenCommon (`dvm/mg_dvm_artdex.c`, `mg_dvm_art_open`, which calls the
library's own `megler_art_open_dex`, a local symbol the core finds in the
`.symtab`): a buffer handed to `InMemoryDexClassLoader` (its location
`Anonymous-DexFile@<begin>-<end>`, checksum 0, as `CreateDexFile` names it) and a
`.dex` file by its path (the path, the header's checksum). The bytes of the
`art::DexFile` it hands back are what the runtime loads -- a hook that opened
bytes of its own through the original in place of the ones it was given has
those loaded -- and that object is the cookie's. No lock of the runtime's is
held meanwhile: the hook is the app's code. The APK's DEX files the runtime
opens at the app's start (before any code of the app's runs), and APKs and JARs
an app's class loader opens later, are not opened through it yet. A DEX file
opened before the library is loaded is made by the core as before. `t_art.cpp`
(the guest test) finds the four entry points as AppGuard finds them, checks
IsVerificationEnabled's offset and answer, hooks OpenCommon inline, and the
libcore tests (`test_dex_opens_hooked`) hand an enciphered DEX file to
`InMemoryDexClassLoader`: the hook sees it, deciphers it into a buffer of its
own and opens that through the original, and the class loads from it; a `.dex`
file through a `DexClassLoader`, and `ArtDexFileLoader::Open` called from guest
code, reach the hook too. An open through libart.so costs 0.94 µs against
0.76 µs for the core's own making of the object (under qemu, 32-bit ARM).

*Proven:* `native-test.apk`, a NativeActivity app written like the glue, goes
through `megler_run` under qemu: manifest, library from the APK, JNI questions,
asset, EGL, frames, touches with two fingers, focus and pause, Back, teardown.

## What the device probe is for

Several things above cannot be known from a PC. **Device checks** in the app runs
`megler_probe` and writes one line per fact:

| Line | What it decides |
|---|---|
| `can-run-guest-code`, `exec-memory` | whether `codeGeneration` is granted, and what a protection flip costs |
| `tpidruro`, `tpidrurw`, `guest-thread-pointer` | whether thread-pointer reads can be redirected |
| `arm-one-instruction`, `plt-rescue` | whether rewritten PLT entries work, and what a rescue costs |
| `arm-state` | whether ARM-mode libraries can run as they are |
| `angle`, `d3d-feature-level`, `gles*` | which OpenGL ES the phone gives, and which texture formats |
| `tpm:`, `tpm-winrt:` | whether the TPM makes a key for the app and attests it without asking the user (below) |

**Self-test** runs the core's tests on the phone itself, with the same guest
libraries the qemu run uses.

### The TPM's lines

Compatibility reports sent from Megler itself, anonymous, would want each install to sign them with a key that only that
device's TPM holds, and the TPM's word for that key, so that a verifier can count and ban by device. Whether Windows gives
an app such a key is what the Probe's `tpm:` lines find out (`host/mg_tpm_probe.c`, called by `megler_probe`), asking
nobody and showing nothing, each step with the code Windows answered and how long it took:

1. TPM Base Services (`tbs.dll`): `Tbsi_GetDeviceInfo`'s version and interface (firmware in TrustZone, a chip, an
   emulator), and through a TBS context `TPM2_GetCapability`'s maker, vendor string, firmware and specification revision.
2. The Platform Crypto Provider (`ncrypt.dll`, `MS_PLATFORM_CRYPTO_PROVIDER`): its platform type; the RSA and ECC
   endorsement keys' kind and size (never the keys); their certificates (`PCP_EKCERT`, `PCP_ECC_EKCERT`, the NV ones),
   each one's issuer, subject and where its issuer's certificate is said to be (scheme and host only), and the chain
   Windows builds for it with nothing fetched (`CERT_CHAIN_DISABLE_AIA`, no root update): complete to a self-signed root,
   or not; Windows' `TrustedTpm_RootCA` and `TrustedTpm_IntermediateCA` stores are used where they were installed.
3. An attestation identity key (RSA 2048, `NCRYPT_PCP_IDENTITY_KEY`), its identity binding, and a credential for it made
   on the device with an endorsement key's public half -- `TPM2_MakeCredential`'s steps, RSA-OAEP or ECDH, KDFa, AES-CFB,
   the HMAC -- given to the TPM to open (`PCP_TPM12_IDACTIVATION`). The secret coming back ties the AIK to that
   endorsement key, as a verifier's own challenge would. Windows 11 on an AMD firmware TPM opened neither key's
   credential (0x80280084), as go-attestation found on some STM and Nuvoton chips (its issue 479).
4. A key of the app's, RSA 2048 and then P-256, a digest signed with it, and its claim by the AIK (`NCryptCreateClaim`,
   `NCRYPT_CLAIM_AUTHORITY_AND_SUBJECT`, with a nonce): a key attestation statement 'KAST' (a binding, the key's 'KADS'
   attestation -- `TPM2_Certify`'s statement, its signature, the key's blob -- and an opaque blob), and who signed its
   statements, told apart by qualified names under the storage root key 0x81000001 that TBS reads: on the PC a key the
   claim carries in its binding, not the AIK given.
5. Windows' own AIK (the machine key "Windows AIK", whose certificate Microsoft issues), if the app may open it.
6. Every key made deleted and looked for again; the last line counts them ("3 keys made, 3 deleted and gone"). Keys a
   probe that did not end left are deleted first; where Windows' own folder for keys is closed to the app (a file's
   error), the keys go to `LocalState\tpm-probe` (`PCP_ALTERNATE_KEY_STORAGE_LOCATION`).

Of a certificate of the device's own only its issuer and its subject are written, with any run of 12 hex digits or of 16
base64 characters left out; no serial number, public key, thumbprint or id. Nothing is sent anywhere.

Then the shell's `tpm-winrt:` lines (`shell/TpmHello.cpp`): where the system's id for the publisher comes from
(`SystemIdentification`: the TPM, UEFI, the registry; never the id), whether Windows Hello is set up
(`UserConsentVerifier`) and whether `KeyCredentialManager` keeps keys. A Windows Hello key is the one key Windows itself
attests for an app, through its broker (`KeyCredential.GetAttestationAsync`: the attestation, and a certificate chain
up to Microsoft's AIK root where Windows' AIK certificate has been issued), but making one shows Windows Hello's
dialog: the Probe does not, and says so. The flag `probe-tpm-hello` (`LocalState\flags`) makes one
(`RequestCreateAsync`, the dialog on the UI thread, five minutes at the most), writes the attestation's status, kind
and size and its chain's issuer and subject names and whether it reaches a self-signed root, and deletes the key
(`KeyCredentialManager.DeleteAsync`), for the owner to try by hand.

On the PC, in an app container with Megler's capabilities (`host/mg_tpm_probe.c` in a program of its own), TBS still
answered and RSA and P-256 keys were made, used and deleted in the TPM, but the endorsement certificates were refused
(0x80090010), the AIK and every claim blocked by TBS (`TPM_E_COMMAND_BLOCKED`, 0x80280400) and Windows' AIK not
permitted. A phone's lines are still to be read.
