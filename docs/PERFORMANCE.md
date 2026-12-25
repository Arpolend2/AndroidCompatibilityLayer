# Where an app's processor time goes

The first of four steps the owner chose for the Java side's speed: measure where the CPU goes; then keep compiled code
between runs, improve the JIT, and give the heap a compacting collector. This file is the first step: how Megler measures
an app's processor time (`core/src/run/mg_cpu.c`), what the numbers are for the apps that run here, and a ranked list of
what would pay most, for the JIT's and the collector's work. No comparison with a real Android device: Megler alone.

## How it is measured

**The processor's profile** runs in every app (`mg_cpu_start`, from `mg_run.c`), every thread of the process the layer
started (`mg_thread_each`: the app's Java threads, its native threads, the runtime's and the core's own). Every 25 ms each
thread is looked at:

- A thread in one of the layer's waits -- `mg_futex_wait`, `mg_cond_wait`, `mg_sleep_ns`, `mg_thread_join`, a lock
  another thread holds -- is waiting (`mg_thread_waiting`: the host keeps the depth of the waits a thread is in, a store at
  each). Every wait of the core's and of an app's (bionic's futexes, conditions, sleeps, the descriptors' waits, Object.wait,
  the main loop's) goes through those.
- A thread that has not run at all since it was last looked at (`mg_thread_cycles`: QueryThreadCycleTime on Windows, the
  thread's clock on POSIX) is stalled somewhere else -- a wait inside Windows' or a driver's code, a page read in -- and not
  counted either.
- A thread of the runtime's says what it does itself, in a byte of its own (`mg_dvm_thread.doing`), which it writes at each
  change and the profile reads without stopping it: bytecode interpreted (`interpret`) or compiled (`mg_dvm_jit_run`), and
  then which method (`mg_dvm_thread.running`, read before and after the byte, again until the two agree: a thread calling
  small methods changes both all the time); a call compiled code makes the general way (`mg_dvm_jit_invoke`); class
  loading (finding, loading, linking, resolving, initialising: the C of it -- a static initialiser's bytecode is bytecode);
  DEX files opened and viewed; allocating; JNI (a native method's call made); the collector; the JIT compiling; the shell's
  drawing (every call of `megler_gfx_host`).
- Any other thread -- a Java thread in a native method or outside Java, a native thread -- is stopped on Windows for as long
  as reading its pc takes (`mg_thread_suspend`, no lock taken meanwhile) and put to the code that pc is in: compiled code
  (the JIT's pages, `mg_dvm_jit_holds`); a library of the app's, of the platform's (libcore's, the WebView's Chromium) or of a
  service (Google Play services'); Megler's own code (the core, bionic, the host layer -- on the phone also the shell, all
  of them `Megler.exe`); graphics (ANGLE, Mesa, Direct3D, DXGI, Direct2D, DirectWrite, the GPU drivers' user-mode parts);
  Windows' other DLLs; no module (code a library makes, V8's); or, where Windows says the thread was stopped in a system
  call (x64 and ARM64; not asked on ARM32), the kernel. On the POSIX test hosts (qemu) a thread is stopped by a signal it may
  hold back, so none is: a native method is put to its binding (the core's C or a library's), any other native code is
  "not seen here".

Every 20 s each thread's times are read (`mg_thread_cpu_parts`: GetThreadTimes' user and kernel): its user time is shared
among what its samples found, in their proportions; its kernel time is Windows'; a thread whose time no sample caught is
"not sampled"; a thread that ended says its last time as it goes (the host's leave hook); the process's time beyond the
threads followed is "other threads" -- the shell's UI thread and compositor, the graphics driver's and the system pool's
threads, and the few threads the layer did not start. Everything is said as a share of the process's time.

**The JIT's coverage.** For the bytecode sampled most, interpreted and compiled, the line says why the JIT leaves the
first interpreted methods (`mg_dvm_jit_explain`): not compiled yet (its jumps back and calls so far, of 1000); refused
(too large, or no loop compiled whole and its start handing back within four instructions); compiled but entered at none
of the loops it runs, or not at its start; and the instructions it hands back, by opcode, from a walk of its bytecode as
the JIT would compile it now. The JIT also counts its compiles and their time.

**The start.** At the first frame drawn, the steps of the start and when each came: the runtime started on libcore, the
framework's and the app's DEX files registered, the framework's natives registered, `AppRunner.run`, the Application's
making, its `onCreate` and its return, the first activity launched, the first frame's layout and draw
(`megler.Native.startStep`, the frame meter); the main thread's processor time from `AppRunner.run`; the same split of the
process's time to the first frame; and class loading, DEX files, the collector and the JIT timed exactly on the runtime's
threads (`mg_dvm_doing_totals`: two readings of the clock at each change into or out of those).

### The lines

Each well under the log's 1024 bytes a line. From Temple Run 2 under qemu-arm with the flag cpu-profile (its threads are not
stopped there, so it has no line of the code they were stopped in; that one is from desktop x64):

```
cpu: 10.0 s, the process 1.74 of 16 cores (11%): bytecode 12.4% (interpreted 5.9, compiled 6.5), runtime 8.6% (general
calls 0.5, classes 3.5, DEX 2.7, allocating 1.4, JNI 0.5), collector 1.7%, JIT 0.4%, libraries 57.1% (app 32.3, platform
24.8, services 0.0), Megler 10.7%, drawing 0.0%, graphics 0.0%, Windows 0.0% (user 0.0, kernel 0.0), no module 0.0%, not
seen 8.2%, not sampled 0.4%, other threads 0.2%, profile 0.4%; 3704 samples, 0 in the kernel, 77759 waiting, 173 stalled;
the profile's thread 0.76% of a core, threads stopped 0.000% of the time (0 stops)
cpu: bytecode, 517 samples: interpreted 46% (15 with the method's code there), compiled 54%; the JIT 327 methods compiled, 0
refused, compiling 76 ms (the longest 3.1); instructions watched 0% of the time (nothing compiled runs then); interpreted
most: 3.3% java/util/jar/Attributes.read, 2.1% java/util/jar/Manifest.parseName, ...
cpu: interpreted 3.3% java/util/jar/Attributes.read, 94% of it with its code there: compiled, entered at 2 of its 2 loops and
at its start; 14 instructions handed back: const-string x8, throw x5, move-exception x1
cpu: interpreted 2.1% java/util/jar/Manifest.parseName, 9% of it with its code there: not compiled yet: 836 of 1000 jumps
back and calls
cpu: compiled most: 1.4% java/util/HashMap.putVal, 1.4% java/io/ByteArrayOutputStream.write, ...
cpu: code the threads were stopped in, 38 samples: megler-core.so 74%, ntdll.dll 21%, mg_tests.exe 5%  (Settings, desktop x64)
cpu: startup: the first frame 6.12 s after the session began, the steps at (s) the runtime 0.28, DEX files 0.74, natives
1.27, AppRunner.run 1.27, the Application 1.71, onCreate 3.92, onCreate returned 3.92, the first activity 3.92, layout 6.09,
draw 6.10; the main thread busy 4.55 s from AppRunner.run; timed on the runtime's threads: class loading 1.40 s, DEX files
0.50 s, the collector 0.17 s, the JIT 0.08 s; 4052 classes linked, 3166 initialised, 325 methods compiled
cpu: startup's time, the process 11.47 s of processor time to the first frame: <the same split as a window's>
cpu: the whole run, 157.4 s, the process 1.21 of 16 cores (8%): <the same split>; ...
```

What each part is. **bytecode**: a thread of the runtime's in the interpreter or in compiled code. **runtime**: the
runtime's own C -- **general calls** (calls compiled code makes through `mg_dvm_jit_invoke`), **classes** (finding, loading,
linking, resolving, initialising), **DEX** (DEX files read, viewed, checked), **allocating**, **JNI** (a native method's call
made, around the method itself). **collector**: a thread of the runtime's collecting, and the collector's own threads.
**JIT**: compiling. **libraries**: guest code -- the **app**'s own, the **platform**'s (libcore's natives, the WebView's
Chromium), **services**' (Google Play services', a service's scope). **Megler**: the core, bionic and the host layer (on the
phone also the shell, all one `Megler.exe`; the test program `mg_tests.exe`). **drawing**: the shell's drawing called by a
Java thread. **graphics**: ANGLE, Mesa, Direct3D, DXGI, Direct2D, DirectWrite and the GPU drivers' own code. **Windows**:
its other DLLs' **user** code, and the followed threads' **kernel** time. **no module**: code in no module and not compiled
by Megler's JIT (V8's). **not seen**: native code outside Java where no thread is stopped (the POSIX test hosts). **not
sampled**: a thread's time no sample caught. **other threads**: the process's time beyond the threads followed. **profile**:
the sampler's own thread. "waiting" and "stalled" count the looks that found a thread in a wait of the layer's and one that
had not run since the last look.

`tools/cpu-report.py` turns logs (a `megler.log`, a folder of them, a Save All Logs ZIP, a test suite's output) into a
table per app: the shares, the startup, the methods interpreted most with why, the native modules; `--json` for the
numbers. A log from before the profile gets what its older lines say (the collector's pauses, the JIT's count, `hot:`, the
frame meter).

Beside it, the main thread's own profile (`mg_java.c`, `hot_main`: its method every 5 ms) says every 10 s the methods it
was found in most (`hot: the main thread, N samples in 10 s: ...`, a native method with its caller), and what its waits
were on: `hot: the main thread's waits, N samples in 10 s: 63% waiting on a android/os/MessageQueue in wait() from
android/os/MessageQueue.next (its looper's wait for a message) (of the waits seen to end, 1 by a notify, the last of thread
4233 "SharedPreferencesWriter", 14 by their time), 2% waiting to enter the monitor of a X/Y from X/Z.m (held by thread 89
"Foo" as the last wait began)`. The class of the object and the method that waits are written by the waiting thread as it
begins (`mg_dvm_thread.waiting_cls`, `waiting_caller`, `waiting_holder`: the first frame that is not Object.wait, Thread's
parking, Unsafe or java.util.concurrent, so that a future's get is its caller's), whose notify ended a wait() as it wakes
(`woken_by`); a wait that begins and ends between two samples is not seen to end. The data app's run checks the looper's
and its 8 s `stuckMain`. Facebook's main thread was 21% in `Object.wait` while
its feed was flung (0.1.0.877) and the line before said no more.

With them, the threads Java started in those 10 s (`mg_dvm_art.c`, `mg_dvm_thread_starts_say`): `threads: 4 started by Java
in 10 s, from start() to run() 76.0 ms on average (2 over 10 ms, 1 over 100); the slowest, "Foo", 290.1 ms: 0.4 to its
first instruction, 1.2 its runtime's record, 288.0 its guest's (its id 287.5, the threads' lock held by place_observer),
0.5 to run(); from its first instruction on it waited 287.9 ms in the layer's waits (0.0 for a collection to end) and was
stopped 1 times by other threads, 25.0 ms; 4 HandlerThreads from run() to their looper's notify (what getLooper() waits
for) ...`. The steps: to
its first instruction is the host's thread made and given a core; its runtime's record its frame stack and the runtime's
lock; its guest's its TLS, its id under the guest threads' lock (and who held that lock, by where it took it) and its
priority. What held it up comes from the host (`mg_thread_held_up`): its time in the layer's waits, and the stops other
threads made of it (the collector, the processor's profile, the cores' observer); of the waits, those for a collection
alongside the app to end, which a thread that allocates waits for once the app has made two budgets since the last
(`mg_dvm_gc_alongside_wait`). The rest of a step is the thread's own
running and its waits for a core. Facebook's main thread waited 300 ms in `HandlerThread.getLooper` for each of four
threads (0.1.0.878); on Android a thread runs a millisecond after `start()`. The cores' observer and `trace-profile` used
to hold the guest threads' lock over their stops of a thread -- each lasting until the thread got a core -- and a thread
starting waited for it; they now hold the thread itself (`mg_thread_hold`) and let the lock go.

On Windows the slowest start's line goes on with its priority and what had the cores meanwhile: `...; it runs at below
normal priority (nice 0), lifted 1 times; meanwhile the cores 4% idle, the process 81% of them; the layer's threads'
cycles lifted 1% above normal 52% normal 38% below normal 9%`. Its priority is the level it asked for last
(`mg_thread_priority`), its lifts the watch of starved threads' (below); the cores' idle time and the process's share
are the machine's (`GetSystemTimes`) and the process's times from `start()` on; the cycles are those of every thread the
layer started, by the level each ran at, as the watch reads them every 25 ms (`mg_thread_ran_by_priority`), shares of 0.5%
and more. Facebook's new threads on the HP Elite x3 (0.1.0.879) took 0.95 to 2.2 s, nearly all of it right where they
lower their own priority below normal (the step "its guest's", `mg_thread_runs_app_code`), with no wait and no stop, or a
stop lasting as long: Windows runs the ready threads of the highest priority and no other, and lifts one starved below
them only after about four seconds, where Linux gives a thread of a higher nice value a share and never nothing. An app's
threads run below normal, its display threads (nice -4 and below: Facebook's main, layout and feed threads) above
normal -- the UI thread at normal at least (`mg_gthread_set_ui`): Facebook puts it back to nice 0 after each lift to -10,
and below normal it lost its core at once, inside Process.setThreadPriority, 2 to 17% of its native samples (0.1.0.881),
where Linux only lowers its weight --, the render thread above normal, the collector's four markers at normal while a collection is behind (2 to 3 s at
a time in that log). On the PC with four cores (a test program: a thread made at normal lowers itself below normal and
works 1 ms), four busy threads above normal kept it 4.5 s on average and 6.2 at most; four busy threads below normal
beside it, 1.1 ms. So the watch of starved threads (`host/mg_host_win32.c`, `mg_thread_watch_starved`; the flag
`no-starved-watch` keeps it off): every 25 ms the threads the layer started that are in none of its waits have their
cycles read; an app's thread (`mg_thread_runs_app_code`, or marked by Java's `start()` and `pthread_create` as they make
it: `mg_thread_set_app`) at normal or below that has not run for 100 ms is lifted above normal, to take turns with the app's display threads and
go before the collector's markers and the app's other threads, and put back to its level the first time it is seen to
have run or in a wait -- a round or so for each 100 ms it starves, about Linux's share for a nice-0 thread beside nice -10
ones; no more threads at once than there are cores (lifted to highest, a crowd of them would have kept the main thread
from the cores in turn). A thread's priority is kept as asked and applied with no lock held
(`prio_apply`): a thread that lowers its own priority loses its core there, and a lock held then would keep the watch
from lifting it. The win suite's test (`test_starved_watch`): two more busy threads above normal than the PC has cores, and an app's
thread lowering itself below normal: its 1 ms of work done 123 ms after, lifted once (without a lift, 2.2 s).

A thread kept from the cores so while it holds one of the layer's locks keeps everyone who wants the lock waiting as long:
Facebook's main thread waited for the Java heap's lock and the runtime's lock that its pool threads at the lowest held
("lowpool[1]", "actvpool[0]", "CombinedTP5": 0.2 to 0.3 s in some ten seconds of its feed, 0.1.0.881), and the collector
waited 108 ms for the locks it takes before a stop, holding the runtime's meanwhile. So the layer's locks inherit
priorities (`mg_lock_acquire`, `lock_holder_lift`): a waiter that finds a lock held -- after a short spin, which a holder
that runs lets it go within -- lifts the holder (`mg_lock.owner`) to its own level, highest at most, and the holder's own
holder where the holder itself waits for a lock; the holder goes back to its own level as it lets go of the last lock it
holds (`lock_held_end`, with no lock held), or after a second at most (the watch). Linux needs none of it: a holder of a
higher nice value still gets its share. `hot: the main thread's waits in native methods` ends with how many such lifts all
threads made in the 10 s. The win suite's test (`test_lock_holder_lifted`): a holder at the lowest with 1 ms of work left,
two more busy threads above normal than the PC has cores, its waiter above them.

And its native methods' time, told apart (`hot_native`): `hot: the main thread in native methods, 612 of 915 samples
(Object.wait's left out): their own code 55% (libraries' 50, the layer's natives 5), JNI's functions 25% (new objects 12%
20000 calls 3.1 us each, calls 6% ..., method and field IDs 3% ...; making objects 9%, waiting 1%), malloc and free 8% (0.21
us a call), waiting in the layer's waits 12%; made in 10 s: 250000 JNI calls, 400000 mallocs, 390000 frees`. A thread says
itself which kind of JNI function its native code is in (`mg_dvm_thread.jni_kind`, set and put back by each function of the
table: `mg_jni.c`, `jni_in`; a native method called back from inside one starts with none) and whether it is in the app's
malloc, calloc, realloc or free (`in_malloc`, `bionic/mg_libc_mem.c`), and counts the calls of each as it makes them; a
sample in neither that finds the thread in one of the layer's waits (`mg_thread_waiting`: a lock, a futex) is a wait, the
rest is the method's own code -- an app's library's, or one of the layer's natives. A kind's time a call is its samples'
share of the 10 s over its calls. What it costs: a store or two and the thread's own slot read per JNI call and per malloc,
no clock. Facebook's main thread spent 4.6 s of 7.5 in native methods at the end of a scroll (0.1.0.878, 15000 calls a
frame, `TreeJNI.reinterpret` the most) and nothing said whether that was the app's C++, JNI's or malloc's.

Two lines after it say which. `hot: the main thread's native methods by their own code, as shares of the 303 native
samples: libraries' 63%: 40% com/facebook/graphservice/tree/TreeJNI.reinterpret, ...; the layer's natives 17%: 6%
megler/Native.pollInput, ...` names the methods whose own code the samples found. `hot: the main thread's waits in native
methods, as shares of the 257 native samples: in the layer's waits 63%, in JNI's functions 0%: 51% the render thread's
drawing of the frame before in megler/Gfx.frameWaitDrawn, 6% the app's pthread mutex in X.reinterpret, 3% the Java heap's
lock, held by thread 31 "CombinedTP3" in ...` names what each wait waits on, from the host's record of the thread's wait
(`mg_thread_wait_of`): its kind (a lock, a condition, a futex, a sleep, a thread's end), the lock's name (`MG_LOCK_NAMED`;
for a condition the lock it waits under), or what the waiter said of it just before (`mg_thread_wait_say`: bionic's
`mg_gwait_as` says the app's pthread mutex, condition, rwlock, semaphore, `pthread_once`, `pthread_join`, futex, a C++
static's guard, a wait for descriptors; the render thread's frame; the layer's ALooper), a lock's holder -- the thread that
took it last, `mg_lock.owner`, written at each taking -- by its Java or native name, and for a lock with neither a name nor
a word said, where it was waited for (`Megler.exe+0x...`, which `build/maps/Megler_<version>_<ARCH>.map` names). A
futex, condition or mutex of the app's own is the app's wait (Android's would be the same); a lock of the layer's or its
render thread's frame is Megler's. What it costs: a store of the taker per lock taken, and five stores as a wait begins.
The first line's counts end with the thread's `sched_yield` calls and the process's (`mg_g_sched_yield`): a lock of the
app's that spins and yields between its looks is its own code to the samples, and on Windows a yield gives the core only
to a thread ready on the same processor. `sched_getcpu` and `getcpu(2)` say the processor the thread runs on
(`mg_cpu_current`), as Android's; they said 0 for every thread before.

And the processor's profile (`run/mg_cpu.c`) says where the main thread's native code ran when it stopped it there:
`cpu: the main thread's native code, 410 samples (stopped in native methods): libcoldstart.so 61%, Megler.exe 22%,
ntdll.dll 9%, in the kernel 3%; the places sampled most (128 bytes each): libcoldstart.so+0x13d4b80 4%, Megler.exe+0xc4580
3%, ...` -- the app's library itself, Megler's code under it (its C library, its locks, its fault handlers) or Windows'.
A Megler.exe place is named by the build's map; a library's by its symbols (`llvm-readelf -s`, or `tools/profile-names.py`).

The dvm tests time each JNI function as native code calls it (`mg_dvm_tests_jni.c`, `bench_jni`, through the guest library's
`Guest.bench`), ns a call less the loop's own; on this PC (desktop x64): GetObjectClass+DeleteLocalRef 28, FindClass 65,
GetMethodID 79, GetFieldID 53, CallIntMethod 40, NewObject+DeleteLocalRef 172, AllocObject 112, Get+SetIntField 16,
NewIntArray+DeleteLocalRef 299, NewGlobalRef+DeleteGlobalRef 107, NewStringUTF 165, ExceptionCheck 12, malloc(48)+free 32;
a static native method called from bytecode 52, a static method of bytecode 11.

What of it waited for the runtime's lock (`mg_dvm_lock`, which a thread loading a class holds the whole time it loads it)
no longer does once it was asked for before: a method or field ID found again among the class's own by name and signature
(`mg_jni.c`, `known_method`, `known_field`; the runtime's lookup interned both names under that lock), a class found again
by FindClass (`known_class`), an array of a primitive type (`g_prim_arrays`) or of a class (`mg_dvm_class.array_of`, as
Array.newInstance keeps it) made again -- each found by name under the lock every time before. TikTok Lite's main thread
waited there 5 to 8% of its time from Array.newInstance (0.1.0.677); Facebook's `TreeJNI.reinterpret` makes an int[] a
call. The dvm tests hold the lock on another thread for 600 ms while the test thread makes 100 rounds of the five
(`test_lookups_beside_runtime_lock`: 0.05 ms). On this PC GetMethodID went from 79 ns to about 45, NewIntArray from 299 to
about 200 (the run was noisier: the other kinds came out 1.3 to 1.6 times their first numbers).

The runtime's own lookups by name did the same, under the lock every time: `mg_dvm_find_class` and `mg_dvm_find_class_desc`
(the layer's natives make their arrays by name -- pollInput's int[], String.toCharArray's char[], CharsetUtils.toUtf8Bytes's
byte[]), `mg_dvm_class_exists`, and `mg_dvm_intern`, which every lookup of a field or method by its name goes through
(Reference.clearReferent sets "referent" by name). Facebook's main thread waited for the lock there while its pool threads
linked classes: pollInput 130 of its 2769 native samples over 3.5 minutes of its feed, findClassNative 33, clearReferent 26,
toCharArray 12, toUtf8Bytes 5 (0.1.0.881, `fb-waits.py`). Now a class linked before and a name interned before are found
without the lock (`mg_dvm_class.c`, `known_class`, `intern_known`): both tables only grow, and an entry is whole before it is
put at the head of its bucket with a full barrier. A service scope's loader (ServiceClassLoader.findClassNative) keeps what
it found by name, as ART's class loaders keep what they loaded (`g_found`; not a child scope's, whose answer can change while
its files are added). The dvm tests hold the lock on another thread while the test thread makes 100 rounds of the lookups
(`test_runtime_lookups_beside_lock`).

pollInput makes its int[] with the main loop's lock let go (`mg_java.c`): making it may wait for the Java heap's lock or a
collection, and the shell's input thread, queueing the next touch, waited for the main loop's lock behind it.

**The flag `cpu-profile`** (or `MEGLER_CPU=dense` in a test's environment) samples every 5 ms, says every 10 s the 16
methods sampled most with why, and writes `LocalState\cpu-profile.txt`: every method sampled ("method <interpreted>
<interpreted with its code there> <compiled> <class.name> <signature>") and every native address ("run <module> 0x<offset>
<count>"), which `tools/profile-names.py` names by function. **The flag `no-cpu`** (`MEGLER_CPU=off`) leaves the profile off.

## Numbers under qemu-arm (relative only)

qemu-arm runs the phone's own Thumb-2 build of the core and the JIT's Thumb-2 code, but at its own speed (some ten to
twenty times slower than an Elite x3, and unevenly: guest native code, the interpreter and compiled code are not slowed
alike), and no thread is stopped there, so native code is put to its JNI binding's library and code outside Java to "not
seen". The shares are what to read, not the seconds. The dense profile (`MEGLER_CPU=dense`), `mg_tests --java app`, 720 x
1280 at 320 dpi, Megler's own stand-in for the shell's drawing:

| | AOSP Settings 9, start | TikTok Lite 47.8.2, start (4.5 s, then a fault of its own) | Temple Run 2 1.99.0, 157 s |
|---|---|---|---|
| the process | 1.62 s to the first frame | 1.41 cores | 1.21 cores |
| bytecode | 29.9% (interpreted 14.3, compiled 15.6) | 15.8% (7.1, 8.7) | 7.2% (1.4, 5.8) |
| the runtime | 29.1% (classes 15.4, DEX 5.8, general calls 4.2, allocating 3.1, JNI 0.6) | 30.6% (DEX 17.5, classes 8.7, general calls 1.8, allocating 1.8, JNI 0.8) | 2.7% |
| the collector | 3.6% | 1.2% | 0.4% |
| the JIT compiling | 0.6% | 0.6% | 0.1% |
| libraries | 6.4% (the platform's) | 36.6% (the app's 22.3, the platform's 14.3) | 82.9% (the app's 80.3: Unity, IL2CPP, FMOD) |
| Megler's own | 7.1% | 3.2% | 3.9% |
| not seen (native code outside Java) | 20.8% | 10.4% | 1.7% |

Settings' start: the first frame 1.89 s after the session began; the runtime on libcore at 0.32 s, the DEX files
registered at 0.75, `AppRunner.run` at 0.82, the Application at 1.53, the first activity at 1.56, its first layout at 1.83;
class loading 0.28 s and DEX files 0.30 s as timed, 1481 classes linked, 1048 initialised. Temple Run 2's: the first frame
at 6.12 s, its Application's making 1.71 to 3.92 (Firebase's providers among it), 4052 classes linked, class loading
1.40 s; libcore's own libraries are 37.7% of its 11.5 s of processor time to the first frame, and its bytecode then is
`java.util.jar`'s -- `Attributes.read`, `Manifest.parseName`, `ManifestDigester.<init>`, `SignatureFileVerifier` -- the
APK's signature files parsed and its entries digested as a `JarFile` that verifies reads them (who opens the 116 MB APK so,
and whether Android's runtime would, is not looked at here). Once it plays, its Java is mostly compiled: `StringBuilder.
append`, `Character.isWhitespace` and `Base64.decode` are 40% of the bytecode's samples, all compiled.

Of the bytecode sampled interpreted, a third ran with its method's compiled code there (Settings 10 of the 49% interpreted,
TikTok Lite 15 of 45, Temple Run 15 of 46 in its first window and 8 of 19 over its 157 s): the rest is warming up -- methods
short of their 1000 jumps back and calls (`Manifest.parseName` 836, `Hashtable.containsKey` 926, `MessageQueue.next` 955),
and static initialisers, run once (`BufferedInputStream.read()` stayed at 478 of its 1000 for all of Temple Run's 157 s
while sampled interpreted, and at 485 in a second run: see "What would pay most"). What runs interpreted beside its code, and why the JIT says it does:

| method | interpreted, % of the app's bytecode | with its code there | why |
|---|---|---|---|
| `android/view/Choreographer.doFrame` | 1.0% over the run, 6.8 to 10.5% of the windows while Temple Run plays | 100% | has handlers (throw x5, move-exception x5): no call enters it at its start, though all 6 loops are |
| `java/nio/DirectByteBuffer.get([BII)` | 5.3 to 11.1% of those windows | 100% | no loops, entered at its start: called from native code |
| `org/fmod/FMODAudioDevice.run` (Temple Run's audio thread) | 0.9%, 4.5 to 14.3% of the windows | 75-100% | entered at 0 of its 1 loops: const-string x2 handed back |
| `android/os/MessageQueue.next` | 0.6% | 100% | entered at 2 of its 3 loops: move-exception x3, const-string x2, throw x2 |
| `java/util/jar/Attributes.read` | 0.6% | 94% | handlers; const-string x8, throw x5, move-exception x1 |
| `android/content/res/ResTable$StringPool.get` (TikTok Lite) | 5.2% | 91% | entered at its start and both loops, nothing handed back by the walk: its `new String` |
| `java/util/concurrent/ConcurrentHashMap.get`, `java/lang/CaseMapper.toLowerCase`, `java/util/HashMap.hash` | 1-2% each | 75-100% | likewise |

These runs were before abdde45f, when the sampler read a thread's method and what it was doing at two moments: a short
method called many times a millisecond could be counted as compiled, or as interpreted beside code, when the thread had
just left it (`BufferedInputStream.read`: 13 samples interpreted "with its code there" and 9 compiled, though it never had
any). Temple Run again with abdde45f (156.5 s; the game went its own way, its Java a smaller part: bytecode 6.0% of the
process, the app's libraries 83.2%): `BufferedInputStream.read()` 63 samples interpreted, none beside code, none compiled;
`Choreographer.doFrame` 20 interpreted, all 20 beside its code, 35 compiled; `FMODAudioDevice.run` 21 interpreted, 15
beside its code; `MessageQueue.next` 5 to 7% of the windows while it played, all beside its code; `MessageQueue.enqueue` 5
to 12.5%, likewise. Over the whole run 114 of the 395 interpreted samples were beside code (231 of 570 before).

## Numbers on desktop x64 (this PC's own processor)

The core's ELF and Windows' host as the desktop package has them (`tools/build-desktop.sh x64 tests`), Android's libcore
with its x86_64 natives, on a 16-thread Ryzen. The test apps and Settings are light here: their whole runs used 0.01 to
0.11 of a core, and the first frames came 0.12 to 0.20 s after the session began. AOSP Settings, started and three of its
pages opened and closed by taps, 92 s, the flag cpu-profile:

- **The start**, 0.20 s to the first frame: the runtime on libcore at 0.05 s, the DEX files at 0.08, `AppRunner.run` at
  0.09, the Application at 0.15, the first activity at 0.16, its layout at 0.19; 1578 classes linked, 1109 initialised,
  146 methods compiled; class loading 0.04 s as timed. Of the process's 0.20 s of processor time to it, the kernel was
  54% (files mapped and read, pages touched), bytecode 19% (half interpreted), class loading 8%, DEX files 3%.
- **The whole run**: bytecode 13.4% (interpreted 4.5, compiled 8.9), general calls 7.3%, JNI 5.7%, Megler's own code 32.9%,
  Windows 18.5% (the kernel 17.4), the profile's own thread 10.5% -- of a process that used 1% of one core. Once it is up,
  Settings' Java is its main loop: `MessageQueue.next` 51% of the bytecode's samples compiled and 16.5% interpreted (2 of
  its 3 loops entered: const-string x2, throw x2, move-exception x3 handed back), `Looper.deliverInput`, `Object.wait`.
- The data app (684 checks, 42 s): the platform's libraries 17.4% (conscrypt's and libcore's), the collector 6.1%, the
  kernel 29.1%.

The hello and demos tests turn the runtime's count of instructions on while they measure a press or a scroll
(`mg_dvm_count_instructions`): every thread then runs in the watched loop, nothing compiled, and those windows' bytecode is
interpreted whatever the JIT made. The bytecode line says it ("instructions watched 41% of the time" for hello).

## What the profile costs

| | its thread | threads stopped |
|---|---|---|
| qemu-arm, every 25 ms | 0.11 to 0.25% of a core (emulated, so above a phone's) | none: no thread is stopped there |
| qemu-arm, every 5 ms (cpu-profile) | 0.44 to 0.83% of a core | none |
| desktop x64, every 25 ms | 0.00 to 0.11% of a core (GetThreadTimes counts by the clock's tick) | 0.010 to 0.035% of the time: 74 to 229 stops in 28 to 92 s, some 40 us each |
| desktop x64, every 5 ms | 0.15% of a core | 0.094% (1936 stops in 92 s, 45 us each) |

And the demos app on desktop x64 three times with the profile off and three with it on, alternating: the frames' work 9.2,
8.8 and 9.6 ms off against 8.8, 10.2 and 10.0 on; the first dialog up 472, 453 and 489 ms after the finger off against 463,
489 and 478 on -- the difference inside the spread of either. Beside the sampler, what every thread pays all the time is a
byte stored where the runtime's thread changes what it does (into and out of the interpreter, compiled code, a native
method, an allocation: two stores), two readings of the clock only where class loading, a DEX file, the collector or the
JIT begin or end, and the host's count of the waits a thread is in (an increment and a decrement around each wait, and a
lock tried before it is waited for). None of it was measured against the code before it with the benchmark (its own spread
is 5 to 10%, docs/JIT.md). A phone's figures come with its logs: the window lines say the sampler's share of a core and
the stops each time.

On a busy phone the stops were not short: the HP Elite x3 flinging Facebook's feed (0.1.0.877) had them add up to 50 to
87% of the time, 12 to 37 ms a stop, the render thread and the main thread (in the app's native methods) among the threads
stopped. A stopped thread stays stopped until the sampler runs again to let it go, and the sampler ran at normal priority
under the app's threads above normal on all four cores. It runs time-critical since (`mg_thread_set_priority` 3), as does
the fast cores' observer, which stops the busiest threads a moment every two seconds; the next phone log's stops say what
is left (a stop of a thread in a system call still lasts until the call returns, which the thread does not feel).

## What would pay most

For **the JIT** (`jit`'s step 3), the most first. Each is from the bytecode lines above; the phone's logs will say how much
each is there.

1. **A method with handlers never enters its compiled code at its start.** The interpreter's call tries the start entry
   only for a method without handlers (mg_dvm_interp.c, `if (!target->ntries)`), so does the general way, and compiled
   code calls such a method the general way always (`compile_insn`'s `known && ... ref->ntries`): it runs interpreted from
   its start to its first loop's jump back, and all of it when it has no loop or returns before one. `Choreographer.doFrame`
   -- every frame of every app -- was 7 to 10% of Temple Run's bytecode while it played, all interpreted though compiled
   with all 6 of its loops entered; `MessageQueue.enqueue` (a `synchronized` block's handler), `Hashtable.put`,
   `Attributes.read`, `ManifestDigester.<init>` likewise. Enter at the start and hand the frame back where an exception
   is to be caught (the interpreter's loop decides about the handler from that pc).
2. **const-string is an exit when the string was not resolved by the time the method was compiled** (`compile_insn`:
   `d->scache[idx]` NULL), and a loop holding one is never compiled whole, so never entered. Temple Run's audio thread
   (`org/fmod/FMODAudioDevice.run`: entered at 0 of its 1 loops) runs interpreted for as long as the game runs, 5 to 14%
   of the bytecode in its windows; `java.util.jar.Attributes.read` hands back 8, `megler.Manifest.parse` 7. Resolve the
   string at compile time, or make it a call of the runtime's, not an exit.
3. **An exit on a cold path keeps a loop from being entered at all.** `whole_loops` wants no hand-back between a loop's head
   and its jump back; a throw or a catch's move-exception inside it is enough: `MessageQueue.next` -- every app's main loop
   -- enters 2 of its 3 loops (move-exception x3, const-string x2, throw x2), `ManifestDigester.<init>` 2 of 3. Enter such
   loops; the exit is taken only when the cold path is.
4. **A call from C never enters compiled code at the callee's start.** `mg_dvm_invoke` -> `interpret` begins at pc 0 in the
   interpreter's loop, which enters code only at the next jump back. JNI's Call*Method from an app's native code,
   reflection, the framework's natives calling back and `new String` all go so: `java/nio/DirectByteBuffer.get([BII)`, no
   loops, compiled and entered at its start, was 5 to 11% of Temple Run's bytecode while it played and all of it
   interpreted; `StringFactory.newStringFromBytes`, `Arrays.copyOf` likewise. Try the start entry for a fresh frame, as
   the interpreter's own call does.
5. **`new String(...)` costs a format, a lookup by name and a call from C each time** (`mg_dvm_string_init`, mg_dvm.c:
   `mg_sprintf` of the factory's signature, `mg_dvm_find_method` on StringFactory, `mg_dvm_invoke`), and compiled code hands
   the frame back at `String.<init>` (`mg_dvm_jit_invoke` returns 2), so its caller ends interpreted:
   `ResTable$StringPool.get`, 5.2% of TikTok Lite's bytecode at its start, was 91% interpreted beside its own code. Keep
   the factory method per signature, and let compiled code call it.
6. **Warming up**: two thirds of the bytecode sampled interpreted in these runs had no code yet -- methods short of their
   1000 jumps back and calls (`Manifest.parseName` 836 and `Hashtable.containsKey` 926 in Temple Run's start,
   `MessageQueue.next` 955 in Settings'), and static initialisers, run once. Code kept between runs (step 2) and a lower
   threshold for the framework's methods without loops answer it. One not understood: `BufferedInputStream.read()`
   (synchronized, a few instructions) stayed at 478 and 485 counted calls of its 1000 for all of two Temple Run runs, yet
   was sampled interpreted 63 times at 5 ms with abdde45f (24% of the bytecode of one window) -- more time than 485 calls
   of it can take. Either its calls go uncounted somewhere (the interpreter's own call counts each, `JIT_BACK(0)`;
   the general way counts one without handlers), or time is spent in its frame where neither `running` nor `doing` is
   changed. Worth a look with the flag `trace-calls-java.io.BufferedInputStream` (docs/STATUS.md).
7. **Calls the general way**: 1 to 7% of the process's time in these runs (Settings on x64 7.3%), and on the users' phones a
   quarter of all the calls compiled code made (above). Inline caches for virtual and interface calls, and the general way's
   own cost.

For **the collector** (`gc`): its share of the process's time was 0.4 to 6% in these runs (6.1% in the data app on x64,
3.6% of Settings' start under qemu), allocating 0.1 to 3%; the phones' logs have the stops that hurt -- Play Store's 660 ms,
Viber's 588 -- and a stop's clock that counts a suspension of the app's by Windows (X's 303 s). The heap's size and its
arenas given back are the "gc:" lines', not this profile's.

For **the start**: class loading and DEX files are the runtime's largest parts of the time to the first frame (Settings
under qemu 15% and 6%, TikTok Lite's DEX files 17.5%), larger than the JIT (0.1 to 0.6%) and the collector there; on
desktop x64 the kernel's part of the start (files mapped and read) is the largest. And Temple Run 2 spends a third of its
start's processor time in libcore's libraries while `java.util.jar` parses and digests its 116 MB APK's signature files
through a verifying `JarFile` -- worth finding who opens it so.

## What the users' logs of 0.1.0.758 already say

Before the profile, a phone's log had the JIT's count of the calls compiled code makes, the collector's stops and the main
thread's busiest methods (`tools/cpu-report.py` reads them too). Fifteen apps' logs of 0.1.0.758 from users' phones (a Lumia
930's Save All Logs among them; `Husk/build/logs-758-1129`):

- **A quarter of compiled code's calls go the general way.** Of the calls compiled code made, 26 to 31% went through
  `mg_dvm_jit_invoke` (Play Store 26.6 M of 107 M, Reddit 13.0 of 52.7, X 24.6 of 86.9, Google Play services 12.4 of 54.4,
  Viber 19.1 of 66.7, MyBible 18.3 of 81.0), a third of them first tried the quick way and declined (a null object, a
  callee not compiled at its start, an interface call the class's cache did not have). Settings and Apple Music, lighter,
  8 to 13%.
- **The collector's stops.** Play Store 69 collections and 5.7 s stopped in all, the longest 660 ms (a Lumia 930); Viber
  52 and 2.5 s, the longest 588 ms; Google Play services' process 2.0 s, 200 ms; TikTok Lite 0.9 s, 327 ms; Reddit 2.0 s in
  58, never over 63 ms; MyBible 137 ms in 20. One of X's second stops says 303.7 s: the app was suspended by Windows
  in the middle of it (17:27:16 to 17:32:19, "app: resuming"), and the stop's clock counts that time -- worth telling
  apart in the "gc:" line.
- **The main thread** waits most of the time once an app is up (Object.wait 50 to 92% of its samples); what it does
  besides is spread thin (ResTable$StringPool.get, Class.forName, DexFile.openDexFileNative, the shell's drawing at 1 to
  5% each). At a start it is the libraries' loading (Apple Music's `Runtime.nativeLoad` 22%, the WebView's
  `nativeLoadWithRelroFile` 11 to 18%).

## The same table on a phone

The profile is in every package from this one on, nothing to turn on: an app's `megler.log` (and Save All Logs) has its
lines. For each phone -- the Lumia 950 XL (ARM64, Windows 10 Mobile 15254) now, the HP Elite x3 and the Lumia 650 later:

1. Install the package. For the denser profile set the flag in the app's own package (`python tools/phone-flags.py --app
   <android package> set cpu-profile`, or over USB a file `cpu-profile` in `Pictures\Megler\diag\<android package>\flags`).
   Leave it off for a first pass: the normal lines are the cheap ones, and their overhead is what users run with.
2. Each app from a cold start (Megler's process ended), then used as a user would for **three minutes**: the startup line
   comes at the first frame, a `cpu:` line every 20 s (every 10 s with the flag), the whole run's when it ends -- end it
   with Back or the task switcher, not by killing it, so that the last line is said.
3. The apps, one of each kind: a list-and-text app (Reddit, or Settings for a light one), one built with Compose (X, or
   Spotify), Play Store (Google Play services' threads beside the app's), a WebView app (Viber's or Apple Music's sign-in
   screens), and a game (Temple Run 2 in the Java driver, Asphalt 9 or Hollow Knight in the native ones).
4. Save All Logs, and `python tools/cpu-report.py <the ZIP or its folder>`: the table, the startup table, the methods the
   JIT leaves interpreted with why, the native modules.
5. With the flag, `LocalState\cpu-profile.txt` (`tools/phone-get.py`) and `python tools/profile-names.py cpu-profile.txt
   --lib <the app's library.so>` name the native addresses by function.
6. For the overhead on that phone, one app twice with the same steps: once with the flag `no-cpu`, once without, and the
   frame meter's lines (`java: frames`) and the time to the first frame compared; the profile's own lines say its thread's
   share of a core and how long threads were stopped.

On ARM32 Windows is not asked whether a stopped thread was in the kernel (mg_host_win32.c, ASK_WHERE_STOPPED): a thread
stopped in a system call there counts as Windows' user time, and the kernel's own share is GetThreadTimes' kernel time.

## The HP Elite x3: why Megler's apps load a Snapdragon 820 (2026-12-13/14)

The owner: the HP Elite x3 (Snapdragon 820: two fast Kryo cores and two slower ones, Windows 10 Mobile 15254.603) lags
and stalls in Megler's apps whatever the battery's charge. Its logs of 0.1.0.886 and 0.1.0.889 (`cpu:` lines, the
screen saver's lines, the collector's) say where the processor goes; the Device Portal's per-process CPUUsage does not
(it reads 0 or several hundred percent of the machine from one call to the next, and the portal's own WebManagement.exe
takes 5 to 25% of the machine at each call), so only its CpuLoad and Megler's own lines are used here.

**What the apps take, doing nothing.** Each app opened on the phone and left untouched, its own lines (processes of
four cores):

| app (package) | moment | the process | Windows' part (user, kernel) |
|---|---|---|---|
| Spotify 9.2.6 (886) | start, first 100 s | 2.1 to 2.6 cores | 45 to 62% (13 to 25, 27 to 38) |
| Spotify (886) | Wrapped's popup on the screen, nothing touched | 1.5 cores | 37 to 42% (16 to 19, 21 to 23) |
| Spotify (886) | hidden, In the Background: Keeps Running | 0.25 to 0.31 cores | 45 to 50% (6 to 7, 38 to 44) |
| Spotify (889, with iam's cpu-profile and trace-waits) | under the screen saver, 1 to 2.5 min after its start | 1.0 to 1.2 cores | 34 to 54% (9 to 21, 17 to 35) |
| Telegram (889) | under the screen saver for 8 minutes | 1.14 to 1.21 cores | 34 to 43% (20 to 29, 12 to 14) |
| Telegram (889) | on the screen, untouched, 20 to 100 s after its start (8 to 16 frames a second, 35 to 115 ms of Java work each) | 0.75 to 1.19 cores | 35 to 51% (11 to 18, 21 to 36) |
| WhatsApp (889) | on the screen, untouched, 20 to 100 s after its start | 1.07 to 1.57 cores | 46 to 62% (16 to 32, 30 to 38) |
| Via 7 (889) | its start page, untouched, 1 to 3 min after its start | 0.66 to 1.38 cores | 34 to 62% (15 to 23, 19 to 39) |
| Subway Surfers (886) | playing | 1.7 to 1.8 cores | 32 to 36% (13 to 16, 17 to 21) |

And the screen saver's own lines: "Megler's process took ... 114 to 119% of one core" over Telegram for 8 minutes,
108 to 139% over Spotify. The phone with only Megler's saver up and no app: CpuLoad 12 to 20% (the VPN client, dwm and
the portal among it).

**Where it went.**

1. *Apps drew for nobody under the screen saver.* Telegram under it drew 37 frames a second (7 ms drawing the lists and
   19 ms presenting each) for 8 minutes; on Android the screen would have gone off at its timeout, the app paused and
   stopped. Fixed: the saver over an app's window is the screen off to the app (54c3aa21).
2. *Windows' share: 35 to 60% of every Megler process's time*, the kernel 12 to 44 points of it, and the threads the
   profile stops found in ntdll at 63 to 83% of the stops (ntdll's system-call stubs: 2663 of Spotify's 4633 ntdll samples
   at one stub, ntdll+0x21276). The 0.1.0.889 lines could not say which threads nor which calls; since 0.1.0.890 the
   profile names the busiest threads (their share of a core, the kernel's part, their wakes a second), the threads that
   wake most and what they wait on, the places in Windows' code by the DLL's exports (`ntdll.dll!NtX`), and the exceptions
   raised a second by kind (c6626a46, 1091008a, 50733e1b).
3. *The collector's stops waited for threads to get a core.* "To stop" was 21 to 46 ms of Spotify's 26 to 51 ms pauses
   with 215 threads (886), and 80 ms for 12 threads, 456 ms for 79 (889): each thread is stopped with SuspendThread, which
   the thread does itself when it next runs, and an app's threads below normal wait for a core on a busy phone; the idle
   ones in wait() were stopped (and woken by Windows to stop) at both stops of every collection. Fixed: a thread parked in
   wait() is held there, not stopped, as ART leaves a suspended thread alone (3e6c8000); a thread asked to stop is lifted
   to the highest level until it has (62bd7ed5).
4. *The phone's timer at 1 ms for as long as any Megler app lived.* Windows 10 Mobile ticks the whole machine at the
   finest resolution any process asks for, a suspended process's request included; each app asked for 1 ms at its first
   sleep and held it in the background. Now held only while the app is seen or heard (a90bcec8).
5. *An app's threads ran below normal.* Windows runs the ready threads of the highest priority and no other (Linux gives
   a thread of a higher nice value a share and never nothing), and Megler ran an app's nice-0 threads below normal, to give
   way to the shell's: Telegram's Java threads took 512 and 258 ms on average from `start()` to `run()` over two cold starts
   (207 and 226 starts in their first 100 s), 63 ms with the flag normal-priority (227 starts), the same build and phone;
   the slow starts' lines said "the cores 50% idle" meanwhile. Now nice 0 is normal, the shell's UI thread above normal
   (input first, as Android's), the WebView's render thread at the display's level (88aca9a3). And the fast-cores observer
   took the WebView's Chromium for a service's library (it is loaded in the WebView's own scope) and put its renderer --
   Via's, at 23 to 38% of a core -- at the lowest priority (74f59a1c).
6. *Google Play services' DroidGuard runs in every app's process* (Megler runs the services in the app's process):
   `libd85F80CD267BE.so` took 64% of a core in WhatsApp's, 27 to 47% in Spotify's and Via's, at their starts. On Android
   it runs once in the services' own process. Not changed here: it is let run at the lowest priority.
7. *Megler's own watchers woke an idle process*: the main thread's sampler 200 times a second, the processor's profile and
   the watch of starved threads 40 each, on screen or not. Now 50, 10 and 4 while there is nothing to see
   (01b63028, 1b59e27b, 25b8fdd4).

**The lines that say it from 0.1.0.891 on** (each window, beside the old ones; their form, the numbers made up):

```
cpu: the busiest threads of 212, by their time in 20.0 s: "Chrome_InProcRendererThread" 31.0% of a core (kernel 4.0), 120 wakes/s; platform's libraries 80% (libwebviewchromium.so) | ...
cpu: wakes, 5200 a second on all threads; the threads that woke most: "Foo" 900/s (2.1% of a core), now in a futex (the app's pthread condition) from Megler.exe+0x... | ...
cpu: the places in the host's code the stops found most, of 900 stops there (16 bytes each, by the module's exports): ntdll.dll!NtWaitForAlertByThreadId 40%, ...
cpu: exceptions, 12.0 a second: access violations 3.0 (pages flipped between writable and executable 2.5), illegal instructions 0.0, breakpoints 9.0 (svc made traps 9.0, ...), ...
cpu: the cores' clocks, measured on each (Windows' own now/limit/highest beside): core 0 1593 MHz (Windows: 1036/1593/1593, idle 1), ...
gc: alongside the app: ... 215 threads stopped (180 of them held where they wait, not woken) ...
```

What to look at next, from them: which threads keep an idle app at one core (Via's renderer, WhatsApp's and Spotify's
threads besides DroidGuard), which system calls the kernel's 20 to 40% are (the places' line), whether exceptions are
many (W^X flips of a JIT's pages, svc traps), whether the cores are held back (the clocks' line), and how many threads
a collection still has to stop.

The clocks' line measures each core (since 0.1.0.912): the sampling thread moved onto each in turn times a chain of
one-cycle operations there, 100 ms of it on the first core of each cluster (5 ms on the rest) and then the fastest of 8 short runs, so a core is said at the clock a running
thread gets. Windows' own figures stand beside it, and they are not the clock everywhere: on the Lumia 950 XL's arm64
port "960/959/1958" for the Cortex-A57s is the balanced scheme's lowest allowed (49% of 1958), while its own tracing
(Kernel-Pep frequency changes) shows them at up to 1958 MHz under load.

## A game on ANGLE: Minecraft's GL thread (2026-12-16)

Minecraft 1.14.60 on the Lumia 950 XL (ARM64, ANGLE over Qualcomm's desktop Direct3D 11 driver) made 12 frames a second
in a world with its GL thread at 94% of a core: Minecraft's own code a third of it, ANGLE a quarter, the driver a fifth
and more, the kernel 15 to 20% (0.1.0.909's `cpu:` lines). Where ANGLE's and the driver's time goes is the same work on
any processor, so it was measured on a PC.

**How, on desktop x64.** The desktop tests' Java runner runs the APK's x86_64 libraries with ANGLE itself
(`MG_JAVA_ANGLE=build/angle/x64/dist mg_tests.exe --java app <apk> <data> android9/root-x86_64 <pictures> 1 2560x1440@480
<script>`), taking the window's frames by their shared handles as a shell does (read back every two seconds for the
pictures). The script taps through the account dialog, Play and the world (`tap:x,y`, `wait:ms`), then waits 30 s and
measures 60 s. A Creative world is made once and copied back before each run: the time of day and what is loaded then
match from run to run (a Survival world was night, and the player dead, a few runs later). Flags in `<data>/flags`:

- `gl-unpaced`: no pacing of the swaps (`mg_java_gl.c`): the frames a second are what the GL thread makes.
- `gl-census`: what the app asks a frame (`ndk/mg_egl.c`, the turns' thunks count every call by name; wrappers of the
  draws, `glVertexAttribPointer`, `glBufferData`, `glBufferSubData`, `glMapBufferRange` say index types, indices in the
  app's memory, modes, vertex formats, uploads), every ten seconds, three lines `gl census:`.
- `trace-profile` with `trace-profile-stacks`: each sample of the busiest threads with its callers, unwound by Windows on
  x64 and ARM64 from a copy of the stack (`mg_host_unwind`), into `LocalState\profile-stacks.txt`; `python
  tools/profile-names.py --stacks FILE --map libGLESv2.dll=build/angle/<arch>/maps/libGLESv2_gn/libGLESv2.map --skip 0.5`
  puts the time to ANGLE's entry points and functions with everything below them (Direct3D's and the driver's).

**What Minecraft asks a frame** in that world: 2 990 `glDrawElements` (16-bit indices in buffers, triangles; 9.6 M
indices), 11 800 `glVertexAttribPointer` (four a draw, naming the next mesh's buffers), 5 900 `glBindBuffer`, 3 000
`glUniform4fv`, 760 `glTexParameteri`: 25 000 calls. No vertex format ANGLE converts (half x4, ushort x2 and ubyte x4
normalized, offsets aligned), nothing uploaded while it plays, no client arrays to speak of (45 a frame).

**Where the GL thread went** (x64, 0.1.0.909's core and ANGLE): ANGLE with all below it 54% -- `glDrawElements` 41%, of
it the vertex buffers and input layout 14% (all sixteen slots set again, the attributes sorted, the input layout hashed and
looked up), the program synced 5% (its cached input layout's signature computed again), the vertex array 9%, the index
buffer 3% and the uniforms 3% --, `glVertexAttribPointer` 5%, `glBindBuffer` 3%; Minecraft's own code 29%; Megler's own
10%: the turns' thunks around every call, four reads of a thread-local variable of the core's each, every one a call of
`FlsGetValue` into kernel32 and ntdll.

**What changed, frames a second in that world** (two runs each, the medians; the GL thread at 97 to 99% of a core
throughout):

| | frames a second | ms a frame |
|---|---|---|
| 0.1.0.909's core and ANGLE (0002-0009) | 99.5 | 10.05 |
| the core's thread-local variables from the executable's own storage (3e5f8196), the thunks' one lookup (22e4d0bc) | 103.1 | 9.70 |
| and `angle/0010` (vertex buffers alone keep the input layout and shaders) | 127.8 | 7.82 |
| `angle/0011`'s flag `angle-uniforms-mapped` on (not the default) | 124.4 | 8.04 |
| and `angle/0012` (the context's lock a slim reader/writer lock; 127.6 without it in the same hour) | 129.6 | 7.72 |

After them (x64, the stacks' profile): ANGLE with all below it 50%, `glDrawElements` 35% -- the vertex buffers applied
9% (each attribute's buffer asked for its Direct3D buffer, `Buffer11::getBuffer`, 5%), the attributes' storage classified
again 4%, the uniforms 5%, the index buffer 4% with its index range 2% --, `glVertexAttribPointer` 7%, the context's lock
5% before 0012 (a `std::mutex` taken and let go of around every call). What is left is spread thin: ANGLE's front end and back end for each of 25 000 calls.

**On the phone** the driver is a bigger part than NVIDIA's here (a fifth of the GL thread against 7%), and 0010 also sets
four vertex buffer slots a draw where it set sixteen. What a phone's log must show: `java: OpenGL frames` a second in a
world, the `cpu:` lines' GL thread (its graphics and kernel shares), and with `gl-census` (it costs a query of two
bindings a draw) what that world asks a frame. The flags to compare with: `angle-no-buffers-alone` (0010 off),
`angle-uniforms-mapped` (0011 on). On the 950 XL Minecraft's display had its calls take turns from its loading on (0.1.0.908, 909: a second
thread had a context of it current at once: `egl: two threads have contexts ... take turns`), a lock taken and let go of
around each of the 25 000 calls; whose that thread is, and whether its context is let go of, is for the phone to say.

**The uniforms on Qualcomm's driver (angle/0013).** On the 950 XL (0.1.0.913, ETW of DxgKrnl in a world) the GL thread
spent some 10 ms a frame in the kernel on about 505 lock and unlock pairs, one a draw, each of a new allocation: the
driver renamed ANGLE's default uniform buffer of the program at each `UpdateSubresource` (Minecraft sets a uniform for
each chunk). With `angle-uniforms-mapped` (0011: dynamic buffers, `Map(WRITE_DISCARD)`) the locks fell to 13-64 a frame
and the world went from ~11.7 frames a second to ~15 (20 in its last minute; the GL thread's kernel share 20-27% to 8-15%,
1280x720, the A57s at 863 MHz), though the driver still took fresh memory for 2-62 writes a frame. angle/0013 writes the
vertex and pixel shaders' default uniforms into one dynamic buffer of 4 MB used as a ring, `WRITE_NO_OVERWRITE` at the
next 256 bytes and `WRITE_DISCARD` only when it is full, bound at their offsets with `*SSetConstantBuffers1` -- on a
Qualcomm driver of feature level 10_0 or above that reports `ConstantBufferOffsetting` and
`MapNoOverwriteOnDynamicConstantBuffer`; elsewhere a Qualcomm driver's buffers are mapped as 0011's flag made them.
On this PC's NVIDIA driver the ring cost more than it saved: the uniforms were 9.7% of the GL thread with it and 3.8%
with `UpdateSubresource` (the stacks' profile; half of the ring's in `Unmap`, the runtime's lock let go of), and so it is
not used there unless the flag `angle-uniform-ring` asks for it. Minecraft's world on x64, frames a second, each run's
median (the order of the runs turned each round; runs of the same build differ by up to 5% tonight):

| | runs | mean |
|---|---|---|
| ANGLE 0002-0012 | 131.6, 147.2, 141.4, 143.2, 152.4, 147.2 | 143.8 |
| 0013 as it is on this PC (`UpdateSubresource`) | 148.0, 147.6 | 147.8 |
| 0013 with the ring asked for (`angle-uniform-ring`) | 135.0, 137.0, 146.4, 140.0, 142.0, 143.0 | 140.6 |
| 0013 with `angle-no-uniform-ring` | 137.4, 140.8, 140.0, 147.8 | 141.5 |

(The first four rounds had the ring on by default on any driver, so "with the ring asked for" there is the default,
and `angle-no-uniform-ring` is `UpdateSubresource`.) The pictures are the same: the last frame of each run against the
first base run's, 129 to 254 of 3.7 M pixels differ by more than 32, as two runs of the same ANGLE do (clouds move).

What the phone must show (an ARM64 package with these commits and `build/angle/arm64/dist` of 0002-0013): the log's
`egl: ANGLE's uniforms: a ring of 4096 KB, WRITE_NO_OVERWRITE; ConstantBufferOffsetting 1,
MapNoOverwriteOnDynamicConstantBuffer 1, feature level 11_1, vendor 0x4d4f4351` (qcdx's level and Qualcomm's id, as they are) -- if it
says `a buffer for each program, Map(WRITE_DISCARD) (no ring on this device)` the driver lacks a capability and the
phone runs 0011's way; then `java: OpenGL frames` a second in a world and the `cpu:` lines' GL thread (its kernel share)
against the same with the flag `angle-no-uniform-ring` (0011's way, the one to beat: ~15 frames a second, kernel
8-15%), and ETW's DxgKrnl lock/unlock and allocation counts a frame where the chimera session can take them.
