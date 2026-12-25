# Plan: Android's own runtime (ART) under Megler

This is a plan, written before the code, for a branch of this fork (`art-runtime`). Nothing in it is built yet. It
follows the house style of the other documents: **proven** means a test that ran shows it, **expected** means not yet.

## Why

Megler runs an app's native code on the phone's own processor, and that part is fast. An app that is mostly Java runs
on Megler's own Dalvik runtime (`core/src/dvm`): its interpreter, its JIT, and a conservative collector that never moves
objects. Measured on a Lumia 950 with TikTok (logs of 2026-12-15, 0.1.0.903):

- **Objects are two to three times Android's size.** Every field takes 8 bytes and the header is larger; strings are
  always UTF-16. A `HashMap` entry is 77 bytes against Android's 24; TikTok's settings alone came to about 156 MB in
  788,000 strings and 460,000 tree nodes.
- **The collector stops the app often.** TikTok Lite collected about every 1.5 seconds, each time with a short pause and a
  50-70 ms one (some 170-225 ms), on two of the six cores.
- **The 32-bit address space runs out.** Full TikTok reached its feed with 62 MB of about 1.5 GB left; TikTok Lite ran
  short after three minutes of videos.

Android's runtime was built for exactly these phones: compact objects, a moving collector with short pauses, code
compiled ahead of time. Megler already runs **Android 9's real libcore** (`docs/JAVA.md`), built from AOSP's sources
for 32-bit ARM by `tools/android9-natives.sh`, and libcore and ART are made to go together. So the plan is to run
**Android 9's ART** in place of `core/src/dvm`, keeping everything else Megler is.

## What stays and what changes

| | today | with ART |
|---|---|---|
| the app's native code, the linker, bionic, the NDK, ANGLE, audio, the shell | Megler's | **unchanged** |
| libcore (`core-oj`, `core-libart`, its natives) | Android 9's | **unchanged** |
| the framework an app runs on (`core/framework`, Husk-based) | Megler's | **unchanged** at first (milestone 5 asks about Android's own) |
| the Java runtime: interpreter, JIT, collector, objects, JNI | `core/src/dvm`, `core/src/jni` | **Android 9's ART** (`libart.so`), loaded as a guest library |
| how an app's Java is chosen | always the dvm | ART, always, since 2026-12-17; the flag `dvm` (in LocalState\flags) puts an app back on Megler's VM to compare |

ART is ordinary Android native code, so it becomes **a guest**: built with the NDK for `armeabi-v7a` like libcore's
natives, loaded by Megler's linker (`core/src/ld`), calling Megler's bionic for its C library. Megler's host natives
(`megler.Native`, `megler.Gfx`, the camera, SQLite, GLES...) are registered with ART through `RegisterNatives` as they
are today with the dvm.

## The work, by part

### 1. Building ART 9 for armeabi-v7a (`tools/android9-art.sh`, expected)

From the same AOSP tag `tools/android9-sources.sh` fetches, add `art/` and what it needs, built with the NDK as the
natives script builds libcore:

- `art/runtime` (libart.so), `art/libdexfile`, `art/libartbase` (in 9 still inside runtime), `art/sigchainlib`
  (libsigchain), `art/compiler` + `external/vixl` (for the JIT, libart-compiler.so; can come later), `art/dex2oat`
  (later, see 3).
- System libraries ART links: `system/core` libbase, liblog (Megler's stands in), libcutils, libziparchive,
  libunwindstack/libbacktrace (stack traces only; can be stubbed first), `external/lz4`, zlib (Megler's), libnativehelper
  (already built).
- The generated sources Soong would make: `asm_support_gen.h`, the `operator_out.cc` files, the mterp interpreter
  (`art/runtime/interpreter/mterp/out/mterp_arm.S` is checked in for 9), `cpp-define-generator`. Each is a small script.

Risk: ART's build is the largest of anything built here so far. Android 9 is the right version only because libcore
already is; a later ART would need a later libcore too.

### 2. What ART asks of the platform (bionic and host, expected)

Already answered by Megler (docs/ARCHITECTURE.md): pthreads and futex-based locks, `mmap`/`mprotect`/`madvise`,
`/proc/self/maps` (synthesised), `dlopen`/`dlsym`, signal masks, `prctl` names, `clock_gettime`.

New or to check:

- **Faults as signals.** ART 9 on ARM uses **implicit checks**: a null dereference, a stack overflow and some suspend
  checks are faults its `SIGSEGV` handler turns into exceptions. Megler takes `sigaction` for fault signals but never
  calls the handler ("a fault is this layer's"). Two steps:
  1. First, run with implicit checks off (ART and dex2oat both have options for explicit checks), so ART needs no
     fault delivered. Slower, but no new platform work.
  2. Then, deliver faults: the vectored handler Megler already has builds a `ucontext_t` from Windows' `CONTEXT`, calls
     the guest's handler (libsigchain's), and resumes from the context it changed. Megler already resumes faulting
     threads (`mg_fault_resume_at`), so the new part is the context translation. (Done 2026-12-20: "Faults handed to
     ART" below.)
- **Thread suspension.** ART 9 suspends threads cooperatively (checkpoints and suspend flags), not by signals, so no
  `SIGUSR` delivery is needed. `SIGQUIT` (stack dumps) can be ignored.
- **Memory layout.** ART reserves large ranges up front (the image near 0x70000000, the heap's region space, the JIT's
  code cache). In a 32-bit app container these must be sized down (`-Xmx`, `-Xms`, `-XX:NonMovingSpaceCapacity`,
  the JIT cache size) and the image relocated when its address is taken. `MAP_FIXED` near-address requests must work or
  fail cleanly.
- **Executable memory** for the JIT: the package already has `rescap:codeGeneration` (docs/JIT.md).
- **No fork, no zygote.** The runtime is started directly in the app's process, as `dalvikvm` does: `JNI_CreateJavaVM`
  with the boot class path and options. Nothing in an app needs a zygote.

### 3. Compiled code: the boot image and the app (expected)

ART starts far faster from a **boot image** (`boot.art`, `boot.oat`): libcore and the framework compiled ahead of
time. `dex2oat` makes it. Two ways, both run off the phone at build time:

- `dex2oat` built for the PC from the same tag (Soong's host build), or
- the ARM `dex2oat` from step 1 run under `qemu-arm` with Megler's loader, as the tests already run guest code.

The image goes in the package's Android root, next to the DEX files `tools/dvm-android-root.sh` puts there today. An
app's own DEX can start interpreted with the JIT (no compile step), and later be compiled once on the phone by the same
`dex2oat` at install, as Android does.

### 4. The join with Megler's JNI and host natives (expected)

Today `core/src/jni` is both the JNI that native libraries see and the dvm's own. With ART, **ART's JNIEnv is the
one**: native app libraries get it from `JNI_OnLoad` as on Android, unchanged.

Megler's host natives are host code (Windows' hard-float ABI) called from guest code (softfp). The rule already used
everywhere applies: **nothing that crosses has a float in its signature**, so every host native with a `float` or
`double` parameter or result gets a softfp wrapper. The other direction is new: host natives that call back into Java
call ART's JNIEnv functions, which are guest code. `CallFloatMethod`, `GetFloatField` and the like return in `r0`, so
the host side needs a small table of wrappers for the JNIEnv functions that pass floats. Everything else is an ordinary
call.

Apps whose Java side Megler plays in C (NativeActivity games, `docs/ARCHITECTURE.md`, "The Java side") stay on the
existing JNI and are not touched.

### 5. Android's own framework (a question, not a step yet)

With ART in place, Megler's framework could in time give way to Android 9's own. That is a different size of job:
Android's framework talks to system services over Binder (`ActivityManager`, `PackageManager`, `WindowManager`...), and
each would need to exist in the process. Husk's framework avoids that by being written without them. Decide after ART
runs apps on the phone.

## Milestones

1. **ART builds.** `libart.so` and its libraries for armeabi-v7a; a boot image of libcore.
2. **Hello under qemu.** A one-class DEX prints through `System.out` on ART, loaded by Megler's linker, under
   `qemu-arm`, with implicit checks off.
3. **Megler's Java tests on ART.** The test apps (`core/tests/app`, `mg_java_tests.c`) run on ART with Megler's
   framework, under qemu.
4. **On the phone.** The same on the Lumia 950 behind the `art` flag; then real apps.
5. **Measure.** TikTok Lite against the dvm on the same phone: memory at the feed, collection pauses, frames dropped,
   time to first frame. ART is worth keeping where it wins.
6. **Faults delivered and the JIT on**, then implicit checks back on.

## Where it stands

**2026-12-16, milestone 1, the libraries: done.** `tools/android9-art.sh` (after `tools/android9-sources.sh`,
`tools/android9-art-sources.sh` and `tools/android9-natives.sh`, all with `MEGLER_NDK` at an NDK r21e) builds, into
`build/android9/lib-art`:

| library | size | needs |
|---|---|---|
| `libart.so` | 4.9 MB | libdexfile.so, libnativehelper.so, liblog, libz, libc, libm, libdl |
| `libdexfile.so` | 305 KB | liblog, libz, libc, libm, libdl |
| `libopenjdkjvm.so` | 189 KB | libart.so, libnativehelper.so, liblog, libz, libc, libm, libdl |

Both are ARMv7, VFPv3-D16, no NEON, and have only the relocations Megler's loader applies (RELATIVE, ABS32, GLOB_DAT,
JUMP_SLOT). Of the 305 names they import from the system, Megler's layer had 303; the other two, `fgets_unlocked` and
`unshare`, it has now (milestone 2).

How it is built, where it is not as Soong builds it:

- **libdexfile is its own library**, as on Android: linked into libart.so, its `art::Split` and libartbase's collide.
- **Signal chaining for a library** (`tools/android9-art/sigchain.cc`, not `libsigchain_dummy`, whose functions abort):
  Android's libsigchain interposes `sigaction` in the main executable, which a library Megler loads cannot. Here ART's
  special handlers are kept and one handler of the file's calls them, then the one before. ART 9 refuses to start
  without signal chaining (`Runtime::Start`: "A started runtime should have sig chain enabled"), so `-Xno-sig-chain`
  is not a way round it.
- **Stand-ins** (`tools/android9-art/`): `stubs.cc` for libnativeloader (a library is dlopen'ed by its path),
  libnativebridge (none), libmetricslogger and libtombstoned_client (nothing to report to); `backtrace.cc` with
  libbacktrace's own `BacktraceMap.cpp` (maps from `/proc/self/maps`, which Megler writes; no unwinding, so a stack
  dump says "Attempt to use an unsupported feature"); headers for Valgrind (off, as with NVALGRIND), bionic's TLS slots
  (`bionic_tls.h`: ART's `Thread::Current()` is slot 7 of Megler's 16) and Android 9's `android/dlext.h` (two platform
  flags `oat_file.cc` uses).
- **Platform-only names** of liblog and libdl are linked against stubs (`*-platform.syms`, as the natives script does
  for libc and libdl). Megler's liblog got the ones it lacked (`core/src/bionic/mg_liblog.c`):
  `__android_log_error_write`, the event list (`create_android_logger` and the writes ART logs lock contention with),
  `__android_log_is_debuggable`.
- **ART's ARM assembly goes through GNU as** (`-no-integrated-as`), as Android 9 has it (libart's `arch.arm`).
- Flags are art.go's for a device, with `-O2` and without `-ggdb3`; read barriers on (Baker), boot image at 0x70000000.

Left of milestone 1: the boot image (part 3). It need not come first: ART 9 starts without one, from the boot class
path's DEX alone (`-Xnoimage-dex2oat`; `Runtime::Init` then calls `ClassLinker::InitWithoutImage`), slower to start
but enough for milestone 2. So next is milestone 2 with no image, and dex2oat after.

**2026-12-16, milestone 2, hello under qemu: done.** `tools/android9-art-run.sh` (after the four scripts above,
`tools/android9-boot.sh` and `tools/build-tests.sh arm --no-run`) compiles `tools/android9-art/hello/Hello.java`,
puts ART's `/system` together in `build/android9/root-art` and runs `mg_tests --art` (`core/tests/mg_art_mode.c`)
under `qemu-arm -cpu cortex-a7`. ART starts from the boot class path's DEX with no image, runs `Hello.main`
(String.format, a HashMap, a thread joined, a NullPointerException caught, the time) and shuts down, in about 7
seconds under qemu.

What it took, beyond the libraries:

- **The boot class path as jars**, as a device has it: each image jar with its `classes.dex` put back, stored and on a
  4-byte boundary (zipaligned), so ART maps it from the jar. ART skips a path ending in `.dex` that is not a DEX it
  can open by that name.
- **`libopenjdkjvm.so`** is ART's here, not Megler's: `mg_bionic_set_art_runtime(true)` takes it off the list of the
  system's libraries Megler answers itself (its `JVM_*` are the dvm's otherwise).
- **`/data/dalvik-cache/arm`** made, where ART looks for compiled code.
- **Megler's layer** (each a fix for any app, not only ART):
  - `futex` FUTEX_REQUEUE and FUTEX_CMP_REQUEUE (ART's condition variables broadcast so): every waiter is woken
    rather than moved, which a futex's users allow for.
  - `sigwait` (ART's signal catcher): it answered EINVAL. A signal sent to a thread that blocks it now wakes the
    thread where it parks, so a `sigwait` sees it.
  - A new thread starts with its creator's signal mask, as on Linux. ART blocks SIGQUIT in the main thread and leaves
    the catcher to inherit it; unblocked, the SIGQUIT that stops the catcher at shutdown was dropped and the runtime
    waited for ever.
  - `fgets_unlocked` (fgets), `unshare` (EPERM, as for an app), and `android_get_LD_LIBRARY_PATH` in libdl's table
    (it was the dvm's alone, and ART leaves libcore's natives to ask libdl).

**Milestone 3, Megler's Java tests on ART: what it takes.** The framework's natives (1088 declared, implemented in C
as `mg_jhle` functions over `mg_jobj` objects) and the driver (`drivers/mg_java.c`, the test harness) all go through
`dvm/mg_dvm.h` and, in places, the dvm's internals: 126 of its functions are called from outside `core/src/dvm`, and
the natives read `mg_jobj` directly (`u.arr`, `u.oarr`, `->native`). So ART goes in under that API, not beside it:

1. **The bridge (done, 2026-12-16).** `core/src/artvm/mg_artvm.c`: a handle (`mg_jobj`) for each ART object that
   reaches C, holding a global reference and found again by identity (so `->native` stays with its object); strings
   read into it, arrays copied in when given to C and written back when the native returns or C calls Java (as JNI's
   Get/Release<Type>ArrayElements do). Each `mg_jhle` native is registered with ART (`RegisterNatives`) through one of
   2048 trampolines, which reads ART's call as softfp words (registers, then the stack, 64-bit values in even pairs)
   into an `mg_jcall`. Calls, fields (found by name, as `mg_dvm_get_field` takes them), strings, arrays and exceptions
   over JNI. Tested by `tools/android9-art-run.sh Bridge` (`tools/android9-art/hello/Bridge.java`, natives in
   `core/tests/mg_art_mode.c`): every kind of argument, an array changed by C, a field, an exception, a call back into
   Java, state kept with an object, float and double results.
   Known gap: handles are never freed (each a global reference; ART allows 51200).
2. **`mg_dvm.h` over the bridge.** Each of the 126 functions, when ART runs, done by mg_artvm (or, for the dvm's own
   bookkeeping -- the JIT cache, its collector's settings and counts, thread census -- answered as having none).
3. **Starting.** `mg_dvm_start_android` with the `art` flag: ART started with Megler's libcore overlay and framework
   on the boot class path (ART cannot add to it after it starts, where the dvm adds the framework then), the app's
   DEX in a class loader of its own, natives bound as classes come.
4. **The driver's use of the dvm's internals** (`mg_java.c` and four other drivers include `mg_dvm_internal.h`):
   each looked at, and done through the API or the bridge.
5. **Processes.** Megler runs an app's several processes (`:remote` services, isolated ones) as scopes of one dvm;
   ART is one runtime per process. Left until a test needs it.

Then the test apps (`tools/build-tests.sh arm`), one by one.

**Steps 2 and 3 done, 2026-12-16: the hello test app passes all 88 of its checks on ART.** Run with
`tools/android9-art-app.sh <app>` (the flag `art` in the app's data folder, ART's libraries in the root's `lib-art`,
libcore's jars in `framework/art`). What it took:

- **Starting, put off** (`mg_artvm_prepare`, from `mg_dvm_start_android` with the flag): the DEX files and APKs the
  driver adds are collected, each mounted at `/system/megler-art/<n>`, and ART is made at the first call that needs it,
  libcore on the boot class path (Megler's overlay first), the framework on the system class loader's class path.
- **The app's APK in the app's own loader**: under the dvm the app's classes were in its one namespace and only
  *said* they came from AppRunner's PathClassLoader; under ART the APK is left off the class path and that loader loads
  it, as on Android, so `App.class.getClassLoader() == getClassLoader()`. C code that asks for a class by name finds
  the app's through that loader when FindClass (the system's loaders) has not got it.
- **Every public `mg_dvm_*` function** checks `mg_artvm_routed()` first (`MG_ART_ROUTE` in `artvm/mg_artvm.h`), and so do
  the `mg_jni_*` helpers the natives use to make objects, strings, arrays, direct buffers and to set fields
  (`jni/mg_jni.c`): an object made by Megler's own JNI layer handed to ART was a stale reference.
- **The natives registered before the first Java runs** (`register_natives` in `mg_java.c`): ART binds a native when
  first called and a class whose static initialiser fails is failed for good, where the dvm looked again. They are
  bound a class at a time, the class's native methods found by reflection (which, unlike JNI's lookups, does not
  initialise it); a table entry with no method name answers every native of its class (an absent feature's).
- **Megler's stand-in libart.so** (the JNI tables and entry points some apps look up in maps) is not loaded with the
  flag: the real one is.
- **The collector is CMS, not concurrent copying**: ART is built with no read barrier (`tools/android9-art.sh`) and
  started with `-Xgc:CMS -XX:BackgroundGC=CMS`. With copying, `Object.identityHashCode` aborted on an object's
  forwarding address, reached by a handle's reference; CMS does not move objects and saves the barrier on every load.
- **Handles freed** (`sweep` in `mg_artvm.c`): a handle keeps a strong reference while used; past 4096 strong ones a
  sweep lets go of those not used for two sweeps (each keeps a weak reference, strong again when used) and frees those
  whose object ART collected. A slot C keeps an object in (`mg_dvm_add_root`) is never let go of.
- **The app's native code and Megler's NDK** (`AAssetManager_fromJava`, `AndroidBitmap_*`, `ANativeWindow_fromSurface`,
  `AHardwareBuffer_*`, NativeActivity's `clazz`): its jobjects are ART's references, turned into handles at the
  boundary (`mg_artvm_in`, `mg_artvm_out`).
- **madvise on a private mapping of shared memory** (Megler's layer, any app): ART maps its heap over a new ashmem
  region, MAP_PRIVATE, and counts on MADV_DONTNEED leaving zeros; the layer gave back only plain anonymous memory, and
  the collector's freed runs kept old objects (the gc test's PhantomReference step broke ART's heap).
- **The dvm's patches to libcore and Conscrypt as their classes load** (`before_init` in `dvm/mg_dvm_art.c`): the time
  zone is set after ART starts (`TimeZone.setDefault`); finalization needs nothing (ART's own); **ALPN through
  `SSLParameters` is not done** (the dvm replaces Conscrypt's `Platform.set/getSSLParameters`; under ART that needs a
  patched `Platform` class ahead of conscrypt on the boot class path, made from the system image's bytecode with smali).
  Apps that do TLS in their own native code (Cronet, BoringSSL) do not use it.

**Later the same day, what the next test apps (gc, crash, natives, data) needed:**

- **Handles pinned for a native call** (`pin`/`unpin_all` in `mg_artvm.c`): a handle made or used while a native runs is
  held strong until the outermost native returns, then let go of (weak) unless C keeps it (a root) or its array is
  waiting to be written back. Before, every handle stayed strong until a sweep, and an object C had seen once was
  never collected (the natives test's "still alive after collections").
- **Fields by name, their IDs kept** (`field_of`): found once per class and name by reflection, then plain JNI calls.
  The drivers read some at every frame (a SurfaceView's size, a buffer's position).
- **The drivers' own reads of the dvm's objects** (step 4): the NDK window code read a SurfaceView's or SurfaceTexture's
  fields from the dvm's slots, and the GL code a java.nio.Buffer's; under ART they go by name, and a buffer's memory
  is `GetDirectBufferAddress`, or its array's elements (`GetPrimitiveArrayCritical`: CMS moves nothing). A render
  thread attaches and detaches through JNI (`mg_artvm_attach`/`detach`); `mg_dvm_throw_object`, the collector's counts
  (`VMDebug.getRuntimeStat`) and a Thread's host thread (`nativePeer` is ART's `art::Thread`, whose fifth word is the
  tid) are answered by ART. `MG_RUNTIME_OBJ` replaces the drivers' `o->dvm` checks.
- **ART's sources patched** (`tools/android9-art/patch-art.py`, run by `tools/android9-art.sh`, each change marked
  `MEGLER:`), for what Megler's runtime does when it resolves a member:
  - **java.nio's covariant returns** (`ByteBuffer.position(I)Ljava/nio/ByteBuffer;` is Buffer's): codecs and DRM in
    the data test;
  - **megler.members** (core/framework-overlay/megler/members): a *static* method or static field a boot class lacks
    is that class's, for app code (ICU's `ListFormatter.getInstance(Locale, Type, Width)`, `MeasureUnit.PERCENT`);
  - **Class.forName from the framework finds the app's classes** (`MeglerSetAppLoader`, told the app's loader by
    `mg_artvm_set_app_loader`): Megler's framework names app classes by name alone (ResInflate's drawables,
    Fragment.instantiate, AppRunner's components).
- **core-libart's android.icu.number renamed** (`own_icu_number` in `tools/android9-art-run.sh`): Android 9's ICU 60
  package becomes `android.icu.numbeR` inside core-libart (same length, so the DEX's string table stays sorted; SHA-1
  and checksum made again), so apps get the framework's Android 11 one, as `k_own` does in the dvm.
- **Megler's `UNIXProcess.forkAndExec`** registered under ART too (`k_art_on_art`): no child process, ENOENT, as the dvm.
- **The app's shared libraries** (org.apache.http.legacy, android.test.base) go on the app's own class loader ahead of
  its APK (`Native.appLibraryPaths`, read by `AppRunner.installClassLoader`), as Android's package manager puts them.

**And then:**

- **Boot classes changed in their bytecode** (`tools/android9-art-boot.sh`, `tools/android9-art/boot-classes.py`):
  ART cannot change a class as it loads, so the system image's own class is copied out of its DEX file (dexasm's
  listing turned back into smali and checked to assemble to the same code; the listing now keeps static values and
  whole payloads), changed, and put in `megler-art-boot.jar`, ahead of its file on the boot class path:
  - Conscrypt's **`Platform`**, whose SSLParameters transfers carry the application protocols: **ALPN** through
    javax.net.ssl (the network app negotiates h2 on ART);
  - ICU's **`MeasureUnit`** with **`getIdentifier()`**, an instance method of megler.members, calling the framework's
    static one by reflection (the boot class path does not see the framework).
- **Class.forName's fallback to the app's loader** leaves out libcore's `BootClassLoader`, which asks forName for every
  class any loader delegates to it: the boot class loader is not to find the app's classes (the dvm leaves it out too).
- **The collector's totals** from ART's heap directly (`MeglerGcTotals`): no Java runs for them, so a report may ask
  from any thread and as the process ends (asking through Java there faulted after ART was gone).
- **ART's libraries are the runtime's** (`lib-art`, then the root's `lib`, as runtime folders; `libart.so` loaded as
  one): `/proc/self/maps` names them `/system/lib/<name>`, and what one of them opens by name is the runtime's
  (`open_from` in `bionic/mg_libdl.c`, by the caller's address), as Android's linker keeps the system namespace.
- **A method that verified without failure skips the access checks** though its class had soft failures elsewhere,
  as later ARTs mark each method: Android 9 sent every method of such a class to the switch interpreter (slower, some
  900 bytes of native stack a call), and the data app's deep recursion overflowed. On ART here a call takes some 445
  bytes in mterp (`tools/android9-art/hello/Deep.java`: 2180 calls on a default thread, 37725 on 16 MB).
- **SurfaceView's hole changes on the view's own thread** (`meglerSetGL` posts it): set from EGL's thread, a frame drawn
  in part between the flag and its invalidation drew a hole its dirty region did not have (the natives test's "frame
  drawn in part missed", which ART's slower main thread made likely).

**The app's other processes (step 5), as far as done:** Megler runs a component of another process
(`android:process`) in a class scope of the app's own APK (`megler.ServiceClassLoader`, `megler.Processes`). Under ART
the scope loader is an ordinary PathClassLoader over the APK, its classes (and statics) its own without help: the
platform's classes from its parent, the APK's from its path list. What stays the runtime's: the scope's number and its
native libraries, the linker's copies for that scope (`mg_ld_add_service_apk`): `openApk` under ART registers the loader
and puts the legacy Apache library on its path; ART's opening of a loader's library (`OpenNativeLibrary` in
`tools/android9-art/stubs.cc`) asks Megler the loader's scope (`MeglerLibraryScopeEnter`, the loader or one of its
parents) and opens the library in it. Around *every* native method call the linker's scope is the declaring class's
loader's, as Megler's runtime sets it (`mg_dvm_interp.c`: getpid, exit and faults then say which process): ART's JNI entry
(`JniMethodStart`, `JniMethodFastStart`; `PopLocalReferences` on the way out) calls `MeglerNativeScopeEnter/Leave`, and
Megler finds the scope by the loader's object (noted at `openApk`). A library that another scope's loader already opened
is kept by ART under a name of its own for this loader (`MeglerLibraryKey`, `java_vm_ext.cc`): Android loads one copy per
process, here each scope has its own. Which process the *code* asking is (libcore's file-lock table, the security
providers: `code_scope`) is the scope of ART's closest user class loader on the stack, or of a loader it is under.

**Instance methods Megler gives as statics.** Some methods of a boot class that apps call are Megler's statics of a
`megler.members.*` class, the object first (Android 9's hidden `BluetoothDevice.setAlias(String)` returning boolean,
beside Android 12's public one returning int). The fallback lookup takes such a static for an `invoke-virtual` of the
signature without the object, and ART calls it with the same registers, the receiver its first argument: no
incompatible-class-change error for it (`MeglerMembersStatic`, `art_method-inl.h`), no virtual dispatch
(`FindMethodFromCode`), and the verifier checks the call as the call site has it.

**A mistake found and fixed.** Marking a method that verified cleanly to skip access checks must leave out native
methods: on them the same flag bit is `kAccFastNative`, ART's "no thread-state change around the call". With it every
native ran Runnable, and a native that blocks (the natives app's loose-words test) held up every checkpoint and the
collector for good. A light per-thread listing helped find it: the flag `trace-stacks` under ART logs each thread's state
and top frame every 10 seconds (`MeglerStartThreadDumper`; it takes only the thread list's lock, as `ThreadList::Dump`
blocks on a thread that never checks in). `tools/android9-art-app.sh` takes such flags in `MEGLER_ART_FLAGS`.

**Milestone 3, 2026-12-17: every test app runs on ART** (`tools/android9-art-app.sh <app>`, under qemu): natives 154 checks,
gc 24, hello 89, procs 60, isoproc 53, bluetooth 57, nfc 33, wifi 33, camera 45, gl 93, crossapp 58 and plugin 27 (run as
the harness pairs them), phoenix's four runs (23, 22, 21, 22) and webview 85 (AOSP's Chromium 128 WebView,
`tools/webview-fetch.sh`), all without a failure. What fails is of Megler's own runtime, not of an app: data's 13 of 756
(its thread-start timings, its shared DEX files and the DEX files it inflates, its stuck-thread reports, its API-stub
lines, and its one namespace in which a `DexFile.loadDex` file's classes are any loader's, which on Android and on ART
they are not) and demos' 2 of 169 (its interpreter's share in the processor profile). gmem is no app of the harness's.

What it took, beyond the steps above:
- **Megler's framework is the system class loader's under ART**, not the boot class path's: what Megler keyed on "the boot
  loader" takes the system loader as the platform's too: the `megler.members` fallbacks (`MeglerIsPlatform`), and ART's
  `VMStack.getClosestUserClassLoader` (the process of the code asking, `megler.Processes.current`, `code_scope`).
- **`System.exit` in one of the app's other processes ends that process alone** (`Runtime.nativeExit` under ART,
  `megler.Processes.exiting`), and **an uncaught exception ends the process of the code it came from**, read from ART's
  backtrace (`MeglerThrowableLoader`, `Native.thrownInService`).
- **A native ART cannot find is asked of Megler** (`MeglerFindNative` in `FindCodeForNativeMethod`): natives of a class in
  a loader of its own, which no table could bind by name ahead of time (the WebView provider's `DrawFunctor`).
- **Chromium's software draw table** takes Chromium's own JNI reference to the canvas, an ART reference to make a handle.
- **`tools/android9-art.sh` now rebuilds what a patched header reaches** (`-MMD`, `tools/android9-art/stale.py`): before,
  only a changed `.cc` was compiled again, and patches to `art_method-inl.h` and `entrypoint_utils-inl.h` never took.

**The test apps on ART** (`tools/android9-art-app.sh <app>`), 2026-12-16: hello, screen, scroll, pickers, crash and
natives pass every step; gc every step (its collection count fixed since); network every step, ALPN h2 included; data
467 of 481 steps before the class-loader, shared-library, ALPN, MeasureUnit and stack fixes.

**Part 3, the boot image (2026-12-17).** `tools/android9-art-image.sh` builds dex2oat into `libdex2oat.so` (run by
`mg_tests --dex2oat` under qemu-arm, about 33 s) and makes `framework/arm/boot.{art,oat,vdex}` from libcore's DEX files at
0x50000000 (not Android's 0x70000000: on the phone, Windows had put the app's own DLLs there; 0x40000000 is qemu's
guest), then compiles Megler's framework against it into `framework/oat/arm/<name>.{odex,vdex}`. The runtime starts
with `-Ximage:/system/framework/boot.art -Xnorelocate` where the root has one (flag `art-no-image` to run without it;
`art-int` to interpret). What it took:
- explicit null and stack-overflow checks in the compiled code (Megler does not hand faults to ART yet);
- dex2oat's XZ mini debug info cut out, and SHA-1 of its own (`tools/android9-art/sha1.cc`);
- the image's oat file at the next 64 KB after the image (patch `oat64k`), and Megler's mmap following the addresses
  libart and libdex2oat ask for (`hint_followed`), since the image is mapped where it was laid out;
- the overlay's `DexFile$OptimizationInfo` given the accessor constructor libcore's DexFile calls (its absence made the
  verifier fail DexFile, and dex2oat could not initialize it);
- the framework mounted under its own name (`/system/megler-art/megler-framework.dex`) for its odex to match.
Hello's first frame under qemu: 5.6 s without the image, 4.6 s with it, 3.5 s with the framework compiled too. 89/89 checks
each way.
- the image's 128 MB held from the core's start (`mg_mmap_hold_for_art`, 128 pieces of 1 MB, each given back as ART maps
  over it), so nothing else lands there first; ART without its image no longer takes the framework's odex either
  (patches `noimageodex`, `noimagegrudge`: an odex without its image crashed in compiled code).

**Milestone 5, TikTok Lite on the 950 (2026-12-17).** What it took past the boot image:
- Megler's framework had methods and classes `final` where Android's are open; ART refuses an app that overrides them
  (LinkageError). `tools/framework-finals.py` checks the public ones against the SDK at build time and fails the build;
  ART is patched (`frameworkfinal`, `finalmethodopen`, `finalclassopen`) to let an app override a final of the
  framework's (the system class loader's) with a warning, as hidden classes are not in the SDK to check against.
  Libcore's finals are still enforced. Handler's post* go through sendMessageAtTime, as Android's do.
- `Bitmap.Config.nativeInt`, a field native libraries read.
- The bridge asks ART for the thread's JNIEnv each time (`live_env`): native thread pools detach and attach again, and
  a cached env outlived its local reference table (a write into freed memory in `IndirectReferenceTable::Add`).
- A phone's heap settings (`-XX:HeapTargetUtilization=0.75 -XX:HeapMinFree=2m -XX:HeapMaxFree=16m`): with ART's own,
  at most 2 MB free after a collection, TikTok collected about once a second.

Result, TikTok Lite scrolling (logs in `build/tiktok-lite-*.log`, local): Megler's VM about 66 frames in 5 s at 80 ms
of Java a frame, its worst pause 188 ms; ART, interpreting all the app's code, about 139 frames at 39 ms, pauses 8 ms
on average and 29 at most, and 16 minutes without a crash. ART's first frame is later (22.7 s against 15.8 s) and the
process larger (0.9 to 1.15 GB of the 1.5 GB Windows allows, against about 0.9): the JIT (milestone 6) is next.

**Milestone 6, the JIT, and apps compiled ahead of time (0.1.0.248 to 0.1.0.250).** ART is the default where the Android root has it
(`lib-art/libart.so`, on Windows: `mg_artvm_set_root`); the flag `dvm` puts an app back on Megler's VM, the flag `art`
puts one on ART elsewhere (the qemu test runs, Android, BB10, iOS).
- The JIT is on (`-Xusejit:true`, a 32 MB cache; the flag `art-nojit` turns it off). Its compiler is the one in
  `libdex2oat.so` (patch `jitlibrary`). ART 9's ARM code generator knew implicit stack-overflow checks alone, a probe that
  needs a fault delivered to ART, which Megler does not do yet: compiled code checks the stack explicitly
  (`explicitsetter`, `jitexplicit`, `explicitso`, `nosodcheck`), the boot image's too. The test app `jit` checks compiled
  code against the interpreter (13 steps; its hot loop 36x faster compiled, under qemu).
- On TikTok Lite the JIT alone changed little: startup is code run once, never hot, and scrolling is mostly the framework's
  (compiled in the boot image) and native code. So an app is compiled ahead of time, as Android does at install: at the first
  start after an update `compile_app` (mg_artvm.c) runs dex2oat in the process (`MeglerDex2oatInProcess`, patches
  `orderlyflag`, `orderlydtor`, `inprocess`) into `/data/dalvik-cache/arm` (the package's `dalvik-cache` folder), filter
  `speed`, the DEX kept standard (`--compact-dex-level=none`: native code reads an app's DEX in memory). A stamp file beside
  the oat keeps it from running again until the APK or the boot image changes; the flag `art-noaot` turns it off. On the 950
  Reddit took 4 min to compile once, then came to its first frame in 10.9 s instead of 27.8 s.
- Fixed on the way: Megler's `/dev/random` took any pointer to write from (TikTok's `libart_sym.so` probes pointers so,
  expecting EFAULT); native code is told API 28 under ART, ART 9's own; the WebP decoder had never been built in
  (`tools/webp-fetch.sh`: Messenger and Reddit ended on their pictures); Google Play services' libraries, deflated in its
  APK, were not found by libcore (`isEntryStored`, overlay `libcore/io/ClassPathURLStreamHandler.java`) and then not in the
  right linker scope (`mg_libdl.c`, a service APK's path): Authenticator saw no network.
- Left then: faults delivered to ART, then implicit checks back on (done 2026-12-20, below); full TikTok's window is
  hidden about 5 s after its `libmetasec_ov.so` loads.

**In Megler's own tree (0.1.0.929 on).** Measured on the HP Elite x3 with TikTok Lite (929): the compile at the first start
took 30.7 s before the first frame; the next starts 5.5-5.7 s (Megler's VM 3.95 s), ART's own start 3 s of it.
- The compile is Megler's at install, as Android's installd does it: after each install and each of Update All's, the
  app's package is started out of sight with the request `megler.Aot` (player/PlayService.h, ui/SeparateApps.cpp), whose
  process only compiles (`megler_compile_ahead_only`) and ends. An app's own start never compiles: without compiled code
  it runs by the JIT and leaves `<shared>/aot/<package>.wanted`, which Megler compiles once it has listed its apps. A
  compile out of sight that Windows ended is counted and tried again, light after two (below, "The compile's memory"). The
  flag `art-aot-at-start` compiles at the start as before;
  `art-compile-only` runs the compile alone (the qemu test runs).
- The splits on the app's class loader are compiled with the base (context `PCL[base.apk:...]`, relative, with
  `--classpath-dir`), and ART runs no dex2oat of its own (`-Xnodex2oat`): it forked and exec'd a dex2oat that is not there
  for each of TikTok Lite's feature splits.
- The stamp is by content: `framework/arm/boot.id` (tools/android9-art-image.sh: the boot image's and the framework's
  SHA-256s) and the APK's and splits' DEX CRC-32s, so an update of Megler's that changed neither compiles no app again; the
  boot image and the framework's odex are made again only from other files (`image/arm/.inputs`, `image/oat/arm/.inputs`).
  The framework's DEX changes with most builds, and then every app is compiled again.
- The JIT's code cache stays writable and executable (patch `jitrwxcreate`, `jitrwxscope`): Android 9 turned the whole
  16 MB of it for each method committed, which under Megler committed, walked and flushed all of it each time.

**Faults handed to ART, implicit checks on (2026-12-20).** ART's compiled code -- the boot image, the framework's odex, the
apps' code and the JIT's -- checks null and the stack's end ART's own way, as on Android: a null object's first access
faults, and so does a load below sp at a frame's entry when the stack is nearly used up; ART's fault manager turns the
fault into NullPointerException or StackOverflowError. ART 9's runtime on ARM had always been set so (implicit null and
stack checks, its fault manager made, a page protected at each thread's stack bottom); only the compiled code was explicit,
by five patches (`explicitchecks`, `explicitsetter`, `jitexplicit`, `nosodcheck`, `explicitso`), now gone. Suspend checks
stay explicit, as ART 9 has them on ARM.
- A fault none of the layer's own repairs was for (pages flipped, given back, filled, healed; those come first, and ART
  never sees them) is handed to ART: `mg_signal_runtime_fault` (bionic/mg_libc_misc.c) makes bionic's siginfo and
  ucontext from the fault's registers and calls `MeglerHandleFault` (tools/android9-art/sigchain.cc, which artvm/mg_artvm.c
  finds in libart.so), which runs libsigchain's special handlers for the signal -- ART's fault manager. When ART takes the
  fault the thread goes on with the registers the ucontext holds (ART moves pc to its throw and, for a null, puts the
  return place at sp - 4 and the address in lr). The app's own SIGSEGV handlers (crash reporters) never see these faults,
  as libsigchain keeps ART's first on Android (the natives app's step `crash-handler`).
- The page ART protects at the bottom of each thread's stack is real now: mprotect of the calling thread's own stack, in
  its lowest 64 KB (mg_libc_mem.c); it was left alone before. Under Linux (qemu) no access; on Windows a guard page, as the
  stack's own guard already is there (`mg_mem_stack_end`): its first touch is STATUS_STACK_OVERFLOW with the address
  (checked on x64 Windows with a stack laid out as `mg_thread_whole_stack` lays it), which the layer hands on as an access
  fault when 16 KB or more of the stack lie below sp -- ART's probe -- and otherwise reports as a thread out of stack from
  a stack of its own, as before. A no-access page would have left Windows no room for the exception's frame of a thread
  out of stack in native code, and the process would have ended with no word.
- On Windows the fault is handled on the faulting thread's own stack, below its sp, so the gap ART keeps below a probe is
  16 KB here (`ART_STACK_OVERFLOW_GAP_arm`, Android's is 8): at least 12 KB lie between the probe's sp and the protected
  page, for KiUserExceptionDispatcher's frame, the layer's handler (its report's 4 KB moved out of `on_fault`) and ART's.
  ART's word at sp - 4 lands in the 8 bytes the exception's frame leaves free at its top.
- The exceptions line (`cpu: exceptions`) says how many access violations a second were ART's own checks, null references
  and stack overflows; the first of each is said in the log ("art: the first null reference ART's fault handler took").
- Checked under qemu: the jit app's null of each kind (call, field read and written, array length) with ART's message and
  first frame, stack overflows twice and on a 256 KB thread, ART's run-tests 122-npe and 018-stack-overflow, compiled by the
  JIT and ahead of time.
- Smaller code: boot.oat 22.0 to 20.6 MB (-6.3%), the framework's two odex 10.1 to 9.4 MB, TikTok Lite 37.8.4's oat
  (filter speed) 60.4 to 56.2 MB (-6.9%). Under qemu (the jit app's step bench, best of 12 rounds, 3 runs each): a loop of
  field accesses through an array's objects 10-12% faster, compiled ahead of time and by the JIT; calls (fib) 3% faster
  compiled ahead of time. By the JIT the calls measured 34% slower, which is qemu's: with its chaining of translated blocks
  off (`-d nochain`) the same code is 9% faster than before (fields 32%), so the JIT's code lies differently in pages, not
  more of it runs. The phone says what it is on a processor.

**Memory and addresses on the HP Elite x3, 2026-12-20 (0.1.0.936 to 941).** Facebook under ART ran out of its 2 GB of
addresses; how long it lasted on the same six-minute feed script: 937 2.5 min (bitmaps never collected), 938 3.5 (address
space), 939 6 (a 9 MB bitmap found no room), 940 3.5 (a crash in libxaac), 941 the whole run. Done:

- **Collections for Megler** (`mg_artvm_gc`): Megler's own asks for a collection (a bitmap that found no room, memory
  short) go to ART's `Runtime.gc` and `VMRuntime.runFinalization`, and the bitmaps' pixels count toward ART's next
  collection (`registerNativeAllocation`, in 1 MB steps).
- **Handles let go of** (`sweep` in `mg_artvm.c`): strings and arrays unused for 4 sweeps are freed, sweeps from 16384 weak
  global references on; Spotify no longer fills ART's table of 51200.
- **Censuses** once a minute: the app's mappings by file and library (`mg_mmap_census`) and the threads' stacks by the
  most each used (`mg_stacks_census`); the address map (`mg_host_address_map`) where a big allocation found no room.
- **Java threads' stacks**: ART's extra 1 MB on what a thread asks for is 768 KB (`MeglerSetNativeStackExtra`; flags
  `art-stack-kb-<N>`, `art-stack-1m`); a thread that asked for a size, GL threads and render threads keep 1 MB. The
  natives app's 150 levels of native and Java calls take 451 KB.
- **Copy-on-write views** for the runtime's private mappings of files (the DEX files in APKs): no commit charge until
  written; Facebook's commit 300 MB less.
- **Apps with 32 MB of DEX or more and a baseline profile** (Play Store, Spotify, Facebook) compiled by it (speed-profile).
- **CompactDex, by flag only** (2026-12-20, branch dexaddr-1220): `art-compact-dex` has dex2oat copy the app's DEX into
  its vdex as CompactDex (`--compact-dex-level=fast --copy-dex-files=always`), so ART maps the vdex and not the APK's DEX
  files; `art-no-compact-dex` refuses it. The stamp says " cdex", so a change either way compiles the app again. Android 9's
  CompactDex dedupes only code items within a file and debug information: Facebook 583's 22 DEX files (156.2 MB) are 141.8
  MB in the vdex, 9% less, and with a profile the vdex takes the quickening information as well (9.4 MB, none while the
  DEX stays in the APK), some 3% less in all, at the price of a second copy on the disk; no app takes it by default. (A
  DEX that dex2oat copies anyway -- packed in the APK -- and a compile by a profile is CompactDex already: OatWriter
  raises "none".)
- **libxaac**: a decoder that cannot be made again at a flush is dead and MediaCodec goes to its error state; a flush makes
  it again in its own memory; room for 2 channels where the stream has no more (12.8 MB a decoder, was 20.6); the DRC
  decoder's 17.9 MB only where the stream has DRC.
- **The bitmaps' region** (mg_base.c): 64 MB for pixels of 1 MB or more, reserved once 16 MB of them are live
  (`bitmap-region-<MB>`, `bitmap-region-from-<MB>`). 941, region on: six minutes, no OOM; region off: OutOfMemoryError
  on a 1152x2048 bitmap after 6.9 minutes.
- **Threads' stacks: a cap, not a region** (2026-12-20, branch stackregion-1220). First tried: a region of their own
  (mg_base.c "the threads' stacks' region"; bionic/mg_pthread.c `region_main`): a guest thread run from its start on a
  stack of 16 MB pieces, its host thread a stack of 64 KB of its own, the host told the stack (`mg_thread_stack_tell`:
  the TEB's StackBase, StackLimit, DeallocationStack) and the thread back on its own before it ends. It works on the
  phone (943: the jit app's StackOverflowError at a fault inside a piece, natives' deep-callbacks), but Facebook's
  addresses came out worse: with it its largest free stretch fell from 389 MB to 5 and it died at 3.4 minutes (malloc
  found no room), without it the largest stayed 16-30 MB and it lived 4.75 -- pieces taken at the top of the largest
  stretch carve the stretches large allocations want, where Windows' first fit puts a stack into a small hole. Off
  (`stack-region` turns it on), in the qemu tests too: there it went with the natives app's attached-decodes keeping a
  decoded int[] by a word of the main thread's own stack, 2 runs in 8 against none in 8 without it. The address maps of both
  runs replayed offline (Husk/build/w10m64-tools/stackregion/replay.py, 3000 thread ends and starts on each map): any
  placement of the stacks as asked left at most one stretch of 8 MB at the end, a stack of the core's own placed best
  fit gained less than its thread's 64 KB cost; smaller stacks left two of 8 MB or more and 110-150 MB free, not 60. So
  a native thread's stack is at most 384 KB where it asked for up to 1 MB (bionic/mg_pthread.c `stack_capped`; 32-bit;
  `stack-cap-kb-<N>`, `no-stack-cap`): the most any of Facebook's, TikTok Lite's and Spotify's threads used was 104 KB,
  and 384 KB holds Unity's 300 KB frame on its graphics thread. ART's own threads are ART's to size (`art-stack-kb-<N>`),
  more than 1 MB asked is kept, and so are the threads of the engines that make them of bionic's 1 MB and may go deep
  (Chromium/WebView, Unity, Mono, Flutter, Go). The log says each library's first capped thread, the stacks' census how
  many and whose, and a fault report of a capped thread out of stack what it asked for. A capped thread that needs more
  runs out of stack: the phone's sweep of apps says whether any does.

- **The heap's tail** (2026-12-20, branch fbmap-1220). ART reserves its heap's capacity (-Xmx256m) whole; Facebook's
  heap never took more than 138-155 MB of it, while on 950 its largest free stretch fell to 7 MB. The heap now starts with
  Android's growth limit (-XX:HeapGrowthLimit=192m, `art-heap-limit-<MB>`, 0 for none) on a main space of 1 MB pieces
  (bionic/mg_libc_mem.c `heap_pieces_wanted`), so that what ART unmaps of it goes back to the system. An app without
  largeHeap is clamped as it is bound (VMRuntime.clampGrowthLimit), as Android clamps it; one with largeHeap (Facebook,
  Spotify; `art-heap-large` makes any app so) keeps the tail as a reserve: cleared once its footprint comes within 48 MB
  of the limit, clamped -- 64 MB in one stretch -- once the addresses run short first (a reserve of addresses given back,
  a mapping, malloc block or picture that found no room, the largest stretch under 24 MB; 950's Facebook reached 22 MB at
  3 minutes). Checked on the main thread every 5 s of frames and by a picture that found no room. getMemoryClass says the
  limit. Under qemu: hello clamped at its bind and 64 MB given back; gc as largeHeap clamped by its pressure step's
  picture, which was then made; hello as largeHeap with a 60 MB limit cleared at its first check. Risk: a burst of more
  than 48 MB of Java objects within 5 s once the heap is past 144 MB is an OutOfMemoryError where 256 MB would have held
  it (an ART patch can make the limit soft: Heap::IsOutOfMemoryOnAllocation clearing it under a Megler hook).
- **The graphics processor's keeps cut while addresses run short** (shell, GfxHost.cpp `gpuTrimForAddresses`):
  Qualcomm's driver maps the GPU's memory in 32 MB write-combined blocks that never go back (Facebook 950: 7, 238 MB).
  With the largest stretch under 32 MB, Direct2D's texture cache goes to 8 MB, the kept bitmaps to 16, no spare canvas
  bitmaps; back at 128 MB (`no-gpu-trim`). The swap chain of two buffers is the flag `swap-chain-2` (14.5 MB at 1440x2560).

Where Facebook's addresses go (940's map at its OOM, against Megler's own runtime on 938): ART's anonymous mappings 499 MB
(the region space one 256 MB piece), the DEX files' views 442 MB (base.apk's 186 MB, GmsCore.apk's 119 MB), threads'
stacks 206 MB for some 290 threads (Facebook's pool threads ask 640 KB) -- about 250 MB more than Megler's runtime, the
rest cut up at the bottom between stacks and the host heap's blocks. ART's own small mappings are packed and are not what
cuts the addresses up. Open, for the owner to choose:

- **Google Play services in a process of their own**: Megler hosts their services in each client's process
  (megler/MicroG.java), so Facebook maps GmsCore's whole DEX (119 MB) for some 20 services it binds. A design change.
- **libxaac's DRC decoder** (done on branch xaacdrc-1220, not yet on a phone): 17.9 MB for each xHE-AAC decoder with DRC
  was mostly not channels -- libxaac reserves 12.6 MB for what the stream's DRC sets might need (interpolation buffers
  for three sets of 15 gain elements, an EQ set) and xhe.mgau uses 66 KB of it. Now 4.8 MB on ARM: the DRC decoder built
  for 2 channels (DRC comes with USAC alone, which libxaac decodes with 2 channels at most), its stream memory fitted to
  what the stream uses (libxaac's carving checked against the memory's end and told the size; Megler's changes marked
  and listed in core/third_party/libxaac/README.md), and none made for a stream without DRC. A new decoder tries first
  what the newest one was fitted to, so an app's decoders of one encoder's streams each have one block of 4.7 MB -- on
  942 three DRC blocks of 17.6 MB found no room and took the host's address reserve. An xHE-AAC decoder with DRC:
  30.7 MB before, 17.6 MB now; the same PCM to the bit (`mg_tests --xaac`).

**The compile's memory (2026-12-21, branch aotmem-1221).** Spotify's compile out of sight on the HP Elite x3 (0.1.0.952)
was 574 MB in Windows' count, in a process Windows gives 70 MB (a package activated for the shell's request, never in
front: its limit stays 70 MB on the HP whether Megler is shown or not; the shell's own process has 2 GB). dex2oat itself
said 90 MB. The 574 MB lived 0.1 s: ART's main space (-Xmx512m) is an ashmem region, whose section Megler made at
ASHMEM_SET_SIZE (charged whole) and whose private mapping it committed whole, until RosAlloc's constructor madvised the
capacity away. What a compile holds, by Megler's count under qemu (the census lines below; the same Spotify 9.1.94 APK):

| | Spotify (88 MB DEX, profile: speed-profile) | Telegram 13.0.1 (26 MB DEX: speed) |
|---|---|---|
| before (flags `mmap-zero-committed mmap-shared-copies art-aot-no-swap`) | 301 MB at its end: anonymous 94, copies of files 110 (the vdex's DEX 88), malloc 97 | 276 MB: anonymous 79, copies 57, malloc 138 |
| after, 4 threads | 272 at 20 s (malloc 229: the profile's layout of its 17 DEX files), 162 from 27 s to the end | 159 (malloc 71), 115-134 most of it |
| after, 2 threads (a weak phone) | layout as above; the rest ~160 | 141, in 95 s against 57 |
| light (quicken, no profile) | 136 MB, 37 s | -- |

Cut, the compiled code the same: shared memory's section made only when needed; ART's spaces (private mappings of
zero ashmem) committed as touched; the runtime's writable shared mappings of files views of the files (the vdex's DEX
dex2oat maps for the whole compile, its swap file); a file's views to its last page (megler-framework.dex was a 7.7 MB
copy in every compile, the vdex's DEX would have been); a swap file for apps of 20 MB of DEX or more (dex2oat's own check
refused Spotify's once its profile had laid them out); the boot image's oat and vdex stay copies (MAP_FIXED, 31 MB). What
is left of a profiled app's peak is dex2oat's own DexLayout (its IR of each DEX, one at a time, ~1 s for the largest).

- **The plan** (`artvm/mg_aot.c`, `mg_aot_plan_for`): 4 threads at most, 2 on a phone of 1.5 GB or less (Windows' figure:
  the Lumia 650's 1 GB is 927 MB); -Xms64m -Xmx512m always (the start changed nothing for Komi, Via, Telegram or Spotify;
  the most is addresses alone now); the swap file always. Flags: `art-aot-memory-<MB>` (another phone's plan),
  `art-aot-threads-<n>`, `art-aot-no-swap`, `art-aot-swap-always`.
- **Cut-off compiles** (`compile_app`, `.megler-cuts` beside the app's code): a compile that finds the last one's stamp
  begun and never ended counts it, but not where the shell says Megler's suspension or its going out of sight cut it off
  (`<shared>/aot/<package>.suspended`, player/PlayService.cpp). After two the app is compiled light (quicken, no profile;
  the stamp says `filter quicken`, so a change either way compiles again), after two light ones not at all (an update of
  the app's tries light ones again). Flags: `art-aot-full`, `art-aot-light`.
- **The census** (`mg_aot_watch_begin`/`_end`): "art: the compile's memory of <package> at its start / at its peak / at its
  end, N s in: committed X MB of the process's own and Y MB of the sections it made (at most Z MB of its own so far), of
  the W MB Windows allows the app now; the app's mappings ... anonymous and ... copies of files, malloc ...; ART's spaces
  mapped as zero so far ..., ... of them touched; views, not committed: ...; the largest mappings: ...". The peak is
  sampled every 100 ms (the largest mappings at each new most); Windows' own most (PeakPagefileUsage) is in every line.
  The flag `trace-aot-memory` says it every 5 s as well. The flags `mmap-zero-committed` and `mmap-shared-copies` undo the
  two layer cuts, to compare.

## How to tell it worked

The numbers in "Why", taken again with the `art` flag: TikTok Lite's Java heap and address space at the feed, the pause
lengths and how often they come, and whether the feed still plays after ten minutes.
