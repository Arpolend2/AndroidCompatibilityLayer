# Java: running an app's own bytecode

An ordinary Android app is DEX bytecode; its native libraries, if it has any, are
called from that. Everything else in Megler runs apps whose code is native and
plays their Java side in C (see [ARCHITECTURE.md](ARCHITECTURE.md), "The Java
side"). This document is about the other kind: a runtime that executes the
bytecode itself.

Three milestones of it are written and tested. The first was a DEX reader and a
Dalvik interpreter with a small `java.lang` of its own. The second joined it to
the JNI layer and put **Android 9's real libcore** under it, with libcore's own
native libraries (32-bit ARM, loaded by Megler's linker) doing the native
work. The third put an Android framework on top -- the one in `core/framework`,
built here from its sources -- and a driver that starts an app with it: **an APK that
is Java alone starts through `megler_run`, its `Application` and `Activity` run,
its layout is inflated from its resources, measured, laid out and drawn, the
picture reaches the window host, a touch runs a listener, and Back sends it
to the back as Android 12 does.** That is *proven* under qemu-arm, with a
stand-in for the shell's drawing.

**Nothing of it has run on a phone**, and the shell has not yet got its half:
the drawing (`megler_gfx_host`: Direct2D, DirectWrite and WIC behind a C
interface) and the showing of a picture that is memory, not a texture. The
phone's package builds with all of it.

As in the other documents, **proven** means a test that was run shows it, and
where; **expected** and **not verified** mean what they say.

## What is there

Compose popup menus and menu-like dialogs use the native menu bridge only when
their accessibility semantics can be represented completely. Unsupported
interactive content, incomplete trees, excessive item counts or oversized
messages keep the whole Android menu instead of dropping actions. If an open
native menu becomes unsupported, it is closed and the Android window restored.
A dialog with only one action and no message also remains Android: its semantics
cannot establish that it is a complete menu rather than a partial composition.

| | |
|---|---|
| `core/src/dvm/mg_dvm.h` | the interface: start (two ways), add DEX files, register native methods, call, exceptions, tracing |
| `core/src/dvm/mg_dvm_internal.h` | the structures (class, method, field, object, frame, thread) and how registers hold values |
| `core/src/dvm/mg_dvm_dex.c` | reading a DEX file: header, checksum, tables, strings, line numbers, instruction lengths, a method's annotations |
| `core/src/dvm/mg_dvm_class.c` | which file defines which class, linking, vtables, lookups, resolution, static initialisation, binding native methods |
| `core/src/dvm/mg_dvm_object.c` | objects, arrays, strings, Class objects, monitors, a thread's state, exceptions |
| `core/src/dvm/mg_dvm_interp.c` | the interpreter: frames, calls, every instruction, exception delivery |
| `core/src/dvm/mg_dvm.c` | the interface's functions; the two ways to start |
| `core/src/dvm/mg_dvm_apk.c` | `classesN.dex` out of an APK |
| `core/src/dvm/mg_dvm_boot.c`, `boot/*.smali`, `mg_dvm_boot_dex.h` | the first way to start: a `java.lang` of 66 classes, in smali and C, built in |
| `core/src/dvm/mg_dvm_art.c` | the second way: what Android's runtime implements of libcore inside itself (`art/runtime/native/*.cc`), in C: `Object`, `Class`, `String`, `StringFactory`, `Thread`, `Throwable`, `System.arraycopy`, `VMRuntime`, `VMStack`, `Unsafe`, references, arrays |
| `core/src/dvm/mg_dvm_art_reflect.c` | `java.lang.reflect`: `Field`, `Method`, `Constructor` and the `Class` methods that make them |
| `core/src/dvm/mg_dvm_art_host.c` | what stands in for libcore's native libraries where they cannot run (a PC): a few dozen methods, enough to start and to run what needs no ICU |
| `core/src/dvm/mg_dvm_jvm.c` | loading libcore's native libraries, and `libopenjdkjvm.so`'s `JVM_*` functions for them |
| `core/src/dvm/mg_dvm_art_annot.c` | annotations as reflection reads them, and what a DEX file keeps as annotations of its own (nesting, generic signatures, declared exceptions) |
| `core/src/jni/mg_jni.c` | the JNI layer, which is now also the runtime's JNI: see "One Java world" below |
| `core/src/drivers/mg_java.c` | the driver for an app that is Java: starts the runtime, the framework and the app; `megler.Native` (the log, the APK's files, the screen, input, the end) |
| `core/src/drivers/mg_java_gfx.c` | `megler.Gfx`: bitmaps as memory, and `android.graphics` handed to the shell through `megler_gfx_host` |
| `core/src/drivers/mg_java_ndk.c` | the NDK's functions that are about the framework's objects: libjnigraphics on its `Bitmap`; `ANativeWindow_fromSurface` on a `SurfaceView`'s or a `SurfaceTexture`'s `Surface`, and that window's EGL surfaces and software buffers ("A SurfaceView drawn by native code") |
| `core/src/drivers/mg_java_sqlite.c` | `megler.Sqlite`: an app's databases |
| `core/src/drivers/mg_java_camera.c` | `megler.CameraNative`: the phone's cameras behind the overlay's `android.hardware.Camera`, over the shell's (`megler_camera_host`): pictures copied as NV21, drawn for a view mirrored and turned, the news a preview thread waits for ("The cameras") |
| `core/src/drivers/mg_java_webview.c` | what Android's platform gives the WebView besides Java: `WebViewLibraryLoader`'s natives (address space reserved, the library loaded into it from the WebView APK) and `libwebviewchromium_plat_support.so`'s tables, which are none ("The WebView") |
| `core/src/drivers/mg_java_gl.c`, `mg_java_gles.c` | OpenGL ES and EGL from Java: the natives of `android.opengl.GLES10` to `GLES32` (`mg_java_gles.c` generated by `tools/gles-natives.py`, the rest by hand), `megler.EGLNative`, a `GLSurfaceView`'s GL thread, and the window composed of the views and the frames of GL surfaces under them (docs/ARCHITECTURE.md, "OpenGL ES from an app's Java") |
| `core/src/sqlite/mg_sqlite3.c`, `mg_sqlite.c` | SQLite's amalgamation compiled in where it is there, and its files, locks (in the process and on the file, for other processes) and mutexes on the host layer |
| `core/src/webp/` | WebP pictures decoded in the core: `mg_webp.c`, and libwebp's decoder compiled in where it is there, file by file |
| `core/include/megler.h` | `megler_gfx_host`, the contract for the shell's drawing; `megler_window_host.present_pixels`; `megler_run_config.android_root` |
| `core/framework-overlay/` | what differs here from the Java framework as it came (`core/framework`): files that replace its files and members added to its classes, each saying at its top what differs and why |
| `core/src/dvm/art/*.smali`, `mg_dvm_art_dex.h` | seven classes the runtime adds to libcore's: a security provider that stands in for conscrypt's where conscrypt's library is not in the Android root, with SSLContexts whose connections fail politely and a trust manager factory that trusts nothing, and the getter libcore asks for the phone's time zone |
| `tools/build-framework.sh` | builds the framework's DEX from its sources in `core/framework` and the overlay |
| `core/shared-libraries/`, `tools/build-shared-libraries.sh` | the platform's shared libraries that are Megler's own (`android.test.base`: JUnit 3's `junit.framework`, `android.test`), each a DEX file in the Android root that an app gets on its class path as Android gives it ("The platform's libraries an app asks for") |
| `core/tests/app/`, `tools/build-test-app.sh` | the test apps, ordinary Android apps (aapt2, javac, d8), and their build |
| `core/tests/mg_java_tests.c` | the test of the driver: the apps started through `megler_run`, their log and their pictures checked |
| `core/tests/mg_gfx_standin.c`, `mg_gfx_tests.c`, `mg_gfx_natives_tests.c` | a stand-in for the shell's drawing (no anti-aliasing, text as boxes, PNG), and the tests of it and of `megler.Gfx` |
| `core/tests/mg_camera_standin.c` | a stand-in for the shell's cameras: a back and a front camera whose pictures' every byte is known, made on a thread of their own |
| `core/tests/mg_gl_standin.c`, `mg_gl_tests.c` | a stand-in for EGL and OpenGL ES that draws (into memory: clears, triangles of one colour, read-back), and the tests of OpenGL ES from Java on it |
| `core/tests/mg_dvm_tests*.c`, `core/tests/dvm/` | the tests, part of the core's own (`mg_tests_run`, so the phone's Self-test too); 39 `.smali` fixtures that make four DEX files; two programs compiled by javac and d8, kept with the JVM's answers beside them |
| `core/tests/guest/t_jni.c` | a guest library with native methods, for the tests of the join |
| `tools/dexasm.py` | a DEX assembler for a subset of smali, a structural checker, a lister |
| `tools/dvm-ops.py`, `tools/dvm-boot.py` | generate the arithmetic tests and their answers; the built-in `java.lang` as a C array |
| `tools/build-dvm-fixtures.sh` | regenerates the generated sources and puts the tests' DEX files in `build/guest/armeabi-v7a/dvm` (`tools/build-tests.sh` and `tools/build-appx.sh` run it) |
| `tools/dvm-d8-fixture.sh` | rebuilds the two javac-and-d8 programs and the JVM's answers for them |
| `tools/dvm-android-root.sh` | puts together the folder libcore is started from, out of `build/android9` |
| `tools/dvm-report.sh`, `tools/dvm-natives.py` | the measurements this document quotes |

The runtime is compiled into the core like any other module. An app with a
native engine does not pay for it: nothing of it runs until `mg_dvm_start` or
`mg_dvm_start_android` is called, and only the Java driver calls either.

## What is proven

Two commands. Each runs the whole of the core's tests twice, in two processes
(a process has one runtime and one boot class path): once with the runtime on
its built-in `java.lang`, and once on Android 9's libcore from
`build/android9/root`. Under qemu-arm the second command then starts each of the
nine Java test apps through `megler_run`, a process each (five of them twice).
These numbers are with SQLite and the WebP decoder compiled in
(`build/sqlite/sqlite3.c` and `build/webp/src` there); without SQLite each of
the first two pairs is 38 checks fewer and the app `data` is not run, without
the decoder 40 fewer, and the script says which is missing.

```
bash tools/build-tests.sh win      (MSVC x64, run on the PC; libcore's native libraries cannot run there)
    4575 checks, 0 failed          on the built-in java.lang (OpenGL ES from Java's 117 among them)
    4628 checks, 0 failed          on libcore, its bytecode alone (OpenGL ES from Java's 136 among them)
    (then the shell's own drawing and the storage on Windows' own folders, which are not this document's: 296, 266, 266, 296, 296, 451, 110, 12, 8, 8, 8, 6 and 6 checks;
     and the shell's cameras on this PC's one, DroidCam's virtual camera: 9 checks)

bash tools/build-tests.sh arm      (gcc for arm-linux-gnueabihf, Thumb-2, hard-float, under qemu-arm)
    4817 checks, 0 failed          on the built-in java.lang
    4915 checks, 0 failed          on libcore with its native libraries
      50 checks, 0 failed          the Java test app hello, through megler_run
     121 checks, 0 failed          the Java test app demos, the keyboard's 25 and the frame meter's 3 among them
      85 checks, 0 failed          the Java test app natives: a library of its own, built by the NDK; native code drawing on SurfaceViews and a TextureView
      18 checks, 0 failed          the Java test app crash: an exception nothing catches, launcher aliases, an app written for Android 6
      19 checks, 0 failed          the Java test app gc: references, finalizers, threads allocating, a heap that stays small
      49 checks, 0 failed          the Java test app gl: a GLSurfaceView, EGL14 on a pbuffer, EGL10 on a SurfaceView, on a stand-in for OpenGL ES that draws
     106 checks, 0 failed          the Java test app data: a database, the storage, the battery, the time zone, TLS (conscrypt's, on loopback), key pairs, codecs, the network and RenderNodes, the first run
     111 checks, 0 failed          data again, on what the first run left, with another battery and a time zone that is none
      29 checks, 0 failed          the Java test app webview: Android's System WebView from the Android root, on pages of the app's own server
      38 checks, 0 failed          the Java test app camera: the old android.hardware.Camera on a stand-in for the shell's cameras, the previews' pictures in the window
      13 checks, 0 failed          camera again, every camera refused
      50 checks, 0 failed          gl again, the window composed by the core
      85 checks, 0 failed          natives again, the window composed by the core
      50 checks, 0 failed          hello again, on an upright surface (720 x 1280 at 320 dpi)
    (then each app once more, its drawing recorded for the PC's run to draw again)
```

(Those are the numbers of 2026-10-18, in a worktree of this repository.
On 2026-10-14, in a worktree whose path was longer, the storage's run on
Windows' own folders failed 4 of its 441 checks, the names Windows refuses in
a scratch folder of 112 characters; the same program passes all 441 with a
scratch folder of 93 characters or fewer. It is that test's folder running
into Windows' 260 characters, not anything of the Java side.)

82 and 242 of the first were the core's own before the runtime joined them, and
740 are the drawing's (below). The script fails if any run does. The Java apps
need a JDK and the Android SDK's build tools to build the framework and the
apps, and `natives` an NDK as well; where those are not there the script says
so and leaves them out (`--no-java` does too, `--no-libcore` the libcore run
as well).

Each of these runs is a job of the script's (`--list` lists them): the two runs
of the core, the bundles, the Unity game, and an app's runs -- those that must
find what the one before left run in turn in one job, the data app's two, Play
Feature Delivery's thirteen. The jobs run several at once (`-j`, MEGLER_JOBS),
each with data folders of its own, and each one's lines are printed together
when it ends, under `=== <job>: <seconds>s`. `--only data,play` runs some of
them, `--quick` the core's first run alone, `--groups dvm,guest` only those
groups of the core's tests (`MG_TESTS_ONLY`, mg_tests.c's `mg_tests_run`). A
change is tested with the jobs it touches; the whole suite is run on merges.

`bash tools/build-appx.sh arm` compiles all of it with the phone's compiler
(MSVC for ARM, `/W3`) without a warning and packs `Megler_<version>_ARM.appx`
(3078 KB); with `--libcore` the package also carries everything Java runs on
(37,745 KB). **Neither package has been installed or run.**

### The interpreter (both runs, both hosts)

- **Every arithmetic instruction** (1991 checks): `tools/dvm-ops.py` writes one
  method for each binary operation in its three-register, two-register and
  literal forms, each conversion, comparison and conditional branch, and works out
  in Python, from the Java language's rules, what each returns for operands
  chosen at the edges (the most negative number over -1, shifts by 32 and more,
  NaN, infinities, the smallest denormal, values that round). The interpreter
  must agree. Division by zero must throw.
- **The fixtures** (`core/tests/dvm/fixtures`, assembled by `tools/dexasm.py`):
  values of two registers in every form of move and at every argument offset;
  packed and sparse switches; arrays of all eight primitive types and of
  references, `fill-array-data` at each width, `filled-new-array`, the checks
  Java makes on them; exceptions caught by class, superclass and catch-all,
  through several frames with `finally` blocks on the way, thrown by the
  interpreter, by a native method and inside a handler, with stack traces that
  name the right lines; virtual, super, direct, static and interface calls,
  default methods, methods an abstract class only inherits from an interface, a
  class in one DEX file under classes of another; the order of static
  initialisation, classes whose initialisers need each other, the values a file
  gives static fields; string constants and their identity across files, what
  d8 turns concatenation into, text outside ASCII; monitors; an enum; a DEX
  file of version 038 with a call site.
- **Two threads at once**: a class whose initialiser takes a while, asked for
  by both (it runs once); the same classes linked and the same strings interned
  by both in opposite orders (one object each); a counter both add to 50,000
  times under its monitor (100,000).
- **Limits and refusals**: 10,000 calls each inside the last; recursion without
  end, which is a `StackOverflowError` the code can catch; native code calling
  bytecode calling native code 50 deep, and a million deep (an error, after
  which everything still works); `invoke-polymorphic`, `invoke-custom` and
  `const-method-type`, each an `UnsupportedOperationException` naming the
  instruction; classes that are their own superclass, extend an interface, or
  lack an ancestor; files that are not DEX, are cut short, have one bit changed
  or a table pointing outside the file.
- **A real app's DEX**: `classes.dex` of the Hollow Knight APK (Unity's Java
  side), read out of the APK. Every class, method and instruction is read: 106
  classes, 358 fields, 614 methods, 554 with code, 7232 instructions, the same
  counts `tools/dexasm.py check` gives, which shares no code with the C reader.
  On libcore 78 of the 106 link (71 on the built-in `java.lang`); the 28 that
  do not each name an `android.*` class that is not there, and none fails for
  another reason. 77 static initialisers run; the one that cannot wants
  `android/os/Build$VERSION`.

The same fixtures give the same answers on libcore as on the built-in
`java.lang`, but for three messages that libcore words its own way and the
tests expect each way where it applies (an enum constant that is not there,
a `substring` out of range, an `ExceptionInInitializerError`'s text).

### The join with the JNI layer (both runs; the guest library under qemu-arm)

- **The JNIEnv on the runtime's classes**, called through the function table
  as native code calls it, on every host: `FindClass` (a class a DEX file
  defines is the runtime's; one that cannot be linked is an exception and no
  class), `GetSuperclass`, `IsAssignableFrom`, method and field ids with
  `NoSuchMethodError` and `NoSuchFieldError` for what is not there, virtual,
  non-virtual, static and interface calls with long arguments, `NewObject`,
  instance and static fields (an int, a reference, a long), strings both ways
  in UTF-16 and UTF-8, int and object arrays both ways, `RegisterNatives`,
  `Throw`, `ThrowNew`, `ExceptionOccurred` and `ExceptionClear` with
  an exception thrown by bytecode and caught by native code and the reverse,
  monitors; and a class no DEX file defines, which stays the layer's own and
  whose objects bytecode can hold.
- **A guest library** (`core/tests/guest/t_jni.c`, `libt_jni.so`), under
  qemu-arm: its native methods, eleven registered by its `JNI_OnLoad` (with a
  twelfth the class does not have, which is said and not fatal) and one found
  by its `Java_` name, are called from bytecode; they call a static and a
  virtual method back, take and return strings and arrays, throw to bytecode
  and catch what bytecode throws.

### On Android 9's libcore

The six files of the boot class path the test starts from are Android 9's own
(`core-oj`, `core-libart`, `conscrypt`, `okhttp`, `bouncycastle`, `apache-xml`:
7617 classes, 11.4 MB of DEX), and after them seven classes of the runtime's
own ("The security providers" below, and the getter of "The time zone"): 7624.

**Without libcore's native libraries** (the PC, and the same code as ARM):

- All six files are read and **every one of the 7624 classes links** (in both
  runs: `7624 linked, 0 not`).
- The program that uses `java.lang` alone (`d8t/Main.java`) gives the JVM's
  answers for 9 of its 10 tests, and the one that uses `java.util`, `java.io`
  and `java.text` (`d8t/Lib.java`) for the 7 of its 20 that need no native
  library: `ArrayList`, `LinkedList`, `ArrayDeque`, `PriorityQueue`, sorting
  with comparators, `HashMap`, `TreeMap`, `LinkedHashMap`, `HashSet`, `BitSet`,
  iterators, `StringBuilder`, `String`'s own methods, boxes, `Optional`,
  `Objects`, `java.util.stream` with lambdas and collectors, byte-array
  streams, `DataInput`/`DataOutput`, `ByteBuffer` in both byte orders; and
  what a framework does to an app's classes -- reflection on fields, methods
  and constructors with boxing and widening, `Proxy`, annotations of every
  kind of element with their defaults, on classes, fields, methods and
  parameters, nested and anonymous classes' names and enclosers, generic
  signatures, declared exceptions, `ThreadLocal`, `WeakReference`,
  `SoftReference` and `WeakHashMap`. The others are left out there and counted
  as left out.
- **Which static initialisers fail without the libraries** (`bash
  tools/dvm-report.sh init`): of 7619, 7240 run and 379 do not. 21 fail
  themselves, each for a native method that is in `libjavacore.so` or
  `libopenjdk.so` and nowhere else: `libcore.io.Linux` (twice),
  `java.io.UnixFileSystem`, `java.lang.Character` (ICU's tables),
  `ProcessEnvironment`, `UNIXProcess`, `java.math.NativeBN`,
  `java.util.regex.Pattern` and `Matcher`, `libcore.icu.ICU` and
  `NativeConverter`, the Expat parser, eight classes of `sun.nio.ch` and two of
  `sun.nio.fs`. The other 358 need one of those. So without the libraries
  there is no charset but what `String` does itself, no regular expression,
  no `BigInteger`, no file and nothing that prints: a string cannot be turned
  into bytes.

**With them** (qemu-arm; `build/android9/lib`, built by the other half of this
work: `libjavacore`, `libopenjdk`, `libicuuc`, `libicui18n`, `libnativehelper`,
`libexpat`, `libcrypto`):

- The libraries load through `ld/mg_ld.c` with **no import left unprovided**
  (a check), `libnativehelper`'s `JniConstants::init` and the `JNI_OnLoad` of
  `libjavacore` and `libopenjdk` run, and they register **569 native methods,
  every one of which the boot class path declares** (two checks: 569, and 0
  table entries that named nothing).
- `System.out.println("hello from libcore")` comes out: through libcore's
  `PrintStream`, ICU's converter and `libjavacore`'s `write` on the layer's
  file descriptors, into the layer's log. The test also turns `System.out`'s
  descriptor to a file for one line and reads back exactly those 19 bytes.
  (The descriptor is not 1: libcore's `FileDescriptor.out` is a duplicate of 1
  it makes when the class starts.)
- **Both programs match the JVM**: all 10 tests of `Main` and all 20 of `Lib`,
  which add regular expressions, `String.format`, `DecimalFormat`,
  `SimpleDateFormat` in UTC and in `Europe/Moscow`, `BigInteger` and
  `BigDecimal`, case conversion and character classes outside ASCII, charsets
  (UTF-8, UTF-16LE, ISO-8859-1, US-ASCII, windows-1251), `CRC32`, `Deflater`
  and `Inflater`, files through `java.io`
  (`File`, streams, readers and writers, `RandomAccessFile`) and through
  `java.nio.file` and a `FileChannel`, a second thread with `join`, `wait` and
  `notify`, exceptions the interpreter throws, and `System.currentTimeMillis`,
  `nanoTime`, `getProperty`, `arraycopy`, `identityHashCode`; and through
  conscrypt over BoringSSL, digests, HMAC, AES-CBC, AES-GCM (a known answer,
  and a changed bit refused), RSA (`lib_rsa`: a key of 2048 bits from two
  fixed primes whose PKCS#1 signature is the same bytes on every processor,
  `modPow` through the key and back, a pair made there signing and encrypting
  with PKCS#1 and OAEP padding; GitHub issue #56) and a TLS 1.2 handshake with a server of the
  test's own on loopback, ECDHE_ECDSA with AES-128-GCM and a line each way
  (`lib_tls`). The JVM's answers were made by JDK 1.8.0_202 from the same
  class files.
- **Two tests' answers are Android's and not the JVM's**, and
  `core/tests/dvm/d8/lib-android.txt` says which and why: three messages of
  exceptions the runtime itself throws, which Java does not specify and
  Android words its own way -- `divide by zero` (the JVM: `/ by zero`), a
  negative array size as `Dimension 2: -1` (the JVM 8: no message), and an
  index out of bounds as `length=5; index=5` (the JVM: `5`); and the ECDHE
  group of the TLS handshake, which a relay of the test's own reads off the
  server's ServerKeyExchange: `x25519`, BoringSSL's first, where Java 8's
  SunJSSE, which has no X25519, takes `secp256r1`. A difference that is not in
  that file fails the test. There is no other.
- `java.nio.file`'s native half is in no table: `libopenjdk.so` exports it as
  `Java_sun_nio_fs_UnixNativeDispatcher_...`, and those are found by name (a
  check that some were; 15 by the end of the two programs).
- **Who answers each native method** (`bash tools/dvm-report.sh natives arm`):
  the boot class path declares 1239 in 97 classes. The runtime answers 304 in
  C, the libraries 923 (846 they registered, 77 found by their JNI names), and
  12 have no answer (`sun.misc.Version` 4, `NativeStart` 2, `TimeZone` 2,
  `sun.nio.ch.Net` 2, and one each of `MethodHandleImpl` and a test class).
  Calling one is an `UnsatisfiedLinkError`. conscrypt's `NativeCrypto` has
  280, all registered by `libjavacrypto.so` when `NativeCrypto` starts (the
  report starts it; 2026-10-15); before that library was built they were
  nobody's.
- **Which static initialisers fail with the libraries** (`bash
  tools/dvm-report.sh init arm`): of 7624, 7620 run, conscrypt's
  `NativeCrypto` and the ten that follow from it among them (2026-10-15;
  before its library was built they could not). The four that did not each
  used up the 50 million instructions they are given there, all in
  `android.icu.text.UnicodeSet.applyFilter` (ICU's transliterators), which is
  *not* shown to be a failure or not to be one.
- **What apps use of `java.security`** (two more tests of `Lib`, against the
  JVM): `MessageDigest` MD5, SHA-1, SHA-256 and SHA-512, in one piece and in
  several; `SecureRandom` (bytes, ints, seeds); `UUID.randomUUID()` and the
  name-based kind; `CRC32` and `Adler32`; and one step further, `Mac`
  HmacSHA256, `Cipher` AES/CBC/PKCS5Padding there and back, PBKDF2 key
  derivation, `Base64`. All give the JVM's answers. Under qemu, with
  conscrypt's library in the root, it is conscrypt's; on the PC's build the
  runtime's stand-in's: see "The security providers".
- **java.nio's covariant returns.** Java 9 gave `ByteBuffer`, `CharBuffer`
  and the other buffers their own `position(int)`, `limit(int)`, `mark()`,
  `reset()`, `clear()`, `flip()` and `rewind()`, each returning the buffer's
  own type, and Android's libcore has them from a later release than 9 (the
  framework says it is API 34). Code compiled against such an `android.jar`
  names them: `java/nio/ByteBuffer.position(I)Ljava/nio/ByteBuffer;`, which
  Android 9's libcore does not have, and every such call was a
  `NoSuchMethodError` (Brave 1.97's Mojo bindings, on its first IPC message).
  Each of them returns the buffer it was called on, so `Buffer`'s method is
  the same call: the runtime resolves a reference to one of these seven, in a
  class of `java.nio` and returning that class, to `Buffer`'s
  (`nio_covariant` in `core/src/dvm/mg_dvm_class.c`) when the class has no
  method of that exact signature. Nothing else is looked up that way.
  Fixture `t/Nio`, on libcore only: a `ByteBuffer` through all seven and a
  `CharBuffer`'s `position`, through their own types; a name that is not one
  of them (`capacity()Ljava/nio/ByteBuffer;`) is still a `NoSuchMethodError`.

### A Java app with an Activity (qemu-arm)

`core/tests/app/hello` is an ordinary small app, built the ordinary way
(`tools/build-test-app.sh`: aapt2, javac against the SDK's `android.jar`, d8;
not signed): a manifest, an `Application` subclass, one `Activity`, a layout in
its resources (a `LinearLayout` with a `TextView`, a `Button`, a view of its own
that draws with `Canvas`, and an `ImageView` of a PNG), strings and colours. It
has no native library. `mg_tests --java hello ...` starts it through
`megler_run`, on a 480 x 800 screen at 160 dpi so that a dp is a pixel, with a
stand-in for the shell's drawing, and checks (47 checks):

- **What the shell reads first**, `megler_apk_report`: the engine is `java`, the
  APK is runnable, and how its launcher activity asks to be held
  (`"orientation"`: `unspecified` for this app, `portrait` for the other,
  which says so in its manifest).
- **What it logs, in Android's order**: `Application.onCreate`; its class
  loader, which is a real `dalvik.system.PathClassLoader` over the APK, the same
  for all its classes, finds the APK's other files
  (`getResourceAsStream("AndroidManifest.xml")`), loads its classes by name and
  throws `ClassNotFoundException` for one that is not there; then the
  activity's `onCreate`, the views found by id with the texts the resources
  give them, `onStart`, `onResume`.
- **A message copied and the copy sent** (`Message.obtain(Message)`,
  `sendToTarget`): the copy is another message for the same handler, and
  arrives there saying what the first said. A dialog of the support library
  sends its buttons' messages this way.
- **A row with no limit on its width** whose two children have no width and a
  weight each and ask for 40 and for 100: they are given 70 each, Android's
  rule for an app written for Android 7 or later, which this app is. (The
  crash app says it is written for Android 6, and there they keep 40 and
  100.) With an exact 200 they have 100 each in both.
- **A launcher's questions**: `AppWidgetHostView.getDefaultPaddingForWidget`
  is Android 9's 8 dp each way (framework-res, found by its name: the
  numbers of the framework's own `megler.IR` are a later Android's); and
  `LauncherApps.getActivityList` lists the app's one launcher activity with
  its label and icon, and `resolveActivity` finds it.
- **A switch measured by itself**: two thumbs and the track's padding wide, as
  Android's `Switch.onMeasure` has it, wider than it is high and wider than
  the picture of its track (38 x 27 with a thumb of 19 at 160 dpi; the track
  is a nine-patch 7 pixels wide).
- **The layout**, as the app reads it back: every view the full 480 wide, the
  button 64 high, the drawn view 100, the picture 64 square, one under the
  other.
- **The first picture**, on pixels: the drawn view's blue field, its red
  rectangle at (10,10)-(50,30) and nothing just outside it, its green one moved
  by `translate`; a `GradientDrawable` with rounded corners and no colour but
  a tint, filled with the tint and its corner left to the field; two letters
  made twice the paint's size by a `RelativeSizeSpan` beside the same two
  drawn by a paint of twice the size, pixel for pixel as many; the PNG
  stretched from 16 to 64 pixels with its orange and
  green halves and the layout's grey showing through its transparent border;
  black boxes where the text is. And in the bottom right corner two
  `SurfaceView`s over two views: one that nothing draws, through which the
  green view behind it must be seen, and one that draws magenta in its
  `surfaceCreated`, whose frame must be seen.
- **A touch on the button** (down and up through `megler_touch`): the
  `OnClickListener` runs, the text becomes `pressed 1`, the drawn view is
  invalidated, and the next picture shows both -- the green rectangle twice as
  wide, and exactly eight letters' worth of black where there were ten. A
  touch beside the button is no press.
- **Pause and resume** from the shell (`megler_set_paused`): `onPause`,
  `onResume`.
- **Back** on the first screen (`megler_back`, since 670): as on Android 12
  and later the task goes to the back and nothing finishes, which
  `megler_back` answers MEGLER_BACK_LEAVE (the shell then leaves the Back to
  the system, which takes the window away). The test app hands its Back on,
  as React Native's and Flutter's activities do, and goes to the back 900 ms
  later the first time -- past the 400 ms `megler_back` waits for an app
  that showed nothing new, so that Back is the app's and the next, a moment
  later, the system's at once -- and after 150 ms the second, within the
  wait. Hidden then, the activity has `onPause` and `onStop`; shown again,
  `onRestart`, `onStart`, `onResume`. A third Back the app takes as
  CoolReader does, finishing its activity 100 ms later: `megler_back`
  answers MEGLER_BACK_ENDED (the shell closes as the app goes), and
  `onDestroy`, the main loop ends, and the app is reported ended with
  status 0.

Each picture is written as a BMP into `build/java-pictures`
(`hello-1-started.bmp`, `hello-2-pressed.bmp`, `hello-3-pressed-twice.bmp`,
and `demos-*.bmp`). They are what the stand-in draws: no anti-aliasing, and
**text as a row of boxes**, one for each letter. With the platform's resources
in the Android root the app has Android 9's dark action bar with its title and
a grey button with its text in the middle; without them it is the bare views.

The same app on **an upright surface**, 720 x 1280 at 320 dpi, passes the same
checks with the layout's numbers doubled (`build/java-pictures-upright`): the
driver takes whatever width, height and density `megler_run_config` gives it,
and the framework lays out for them.

`core/tests/app/demos` is the less tame one (47 checks). It is a `ListView`
with an `ArrayAdapter` over forty strings and the platform's own row layout
(`android.R.layout.simple_list_item_1`); the first row touched starts a run
down the list, and after that a row touched does its own thing alone. What the
test does to it, and sees:

- A drag of the list by half the screen and back to where it began: the list
  scrolls (rows leave at one end and are bound again at the other), at least
  four pictures come of it, no row is clicked, and afterwards every pixel is
  where it was. What it costs is printed (below, "What an AlertDialog cost").

- A finger on the first row: an `AlertDialog`, which must be up within a
  budget (thirty million bytecode instructions; it takes three, and took
  seven hundred). Its picture is checked (a panel where the app says its
  window is, the list dimmed around it), and it waits for a finger on its
  "Yes", which is a touch on another window than the list's.
- `SharedPreferences` written with `apply` and `commit` and read back through
  a second instance, with text outside ASCII; `Handler.postDelayed` in the
  right order, with one callback removed; an `AsyncTask` whose work runs on
  another thread and whose progress and result are delivered on the main one.
- A second `Activity` started for a result with extras in the `Intent`. While
  it is on top, a finger where a row of the list was is *its* touch and no
  click on the list; a finger on its button gives the result back, and the
  list's activity resumes.
- A `Toast`: looked for in the picture itself, since an app cannot ask where
  one is. While it is shown, a patch at the bottom of the screen, across its
  middle (91 x 39 pixels here), is not the list's; two and a half seconds
  later every pixel is the list's first picture again.
- **Then the list is touched again**, after an activity has come and gone
  over it: the dialog's row (its picture and its button once more), the
  toast's row, and a finger that moves down the list and comes up elsewhere,
  which is no click. This is the part that failed on the phone the first time
  an app was tried there; "What differs from the framework as it came" below
  says why.
- A row held down shows that it is pressed inside its own rectangle and
  nowhere else (it was a grey disc as wide as the screen, over the rows above
  and below; the same section says why).

It needs the platform's resources: without `framework-res.apk` in the root it
stops at the row layout's id (`Resources$NotFoundException`).

**On the PC**, where libcore's native libraries cannot run (and `megler_run`
refuses every app, since guest code cannot run; the test starts the driver
itself there: `mg_tests.exe --java hello <apk> <data dir> build\android9\root`),
`hello` gets as far as `Application.onCreate` and into launching its activity,
and stops at the first string out of its resources:
`ResTable$StringPool.get` wants a charset, which is ICU's converter in
`libjavacore.so`. It is not part of `tools/build-tests.sh win`.

**The drawing's own tests** run in both suites on both hosts (740 checks):
the stand-in through the `megler_gfx_host` struct and nothing else (fills,
blending arithmetic on exact values, clips, matrices, save and restore, round
rectangles, blits, text boxes and their measures, PNG read and written, a
scene whose every pixel is hashed and is the same on both machines), and all 54
native methods of `megler.Gfx` called as the runtime calls them.

### A Java app with native libraries (qemu-arm)

`core/tests/app/natives` is the third test app: one Activity and a library of
its own, `libnatives.so`, which needs a second one of the APK's,
`libnatives_dep.so`, and a third that nothing loads by its name,
`libnatives_alt.so` (the step `own-file-same-name` loads the app's own build of
it). They are built by the NDK (r21e) against its real headers
and libraries, as an app's are -- armeabi-v7a, Thumb-2, softfp --
by `tools/build-test-app.sh`; where there is no NDK the app is not built and
`tools/build-tests.sh` says that it is not run. `mg_tests --java natives ...`
starts it through `megler_run`; the app goes through JNI and the NDK in 28 named
steps and says of each in the log, and on its screen, whether it held. 42
checks:

| Step | What holds |
|---|---|
| `load` | `System.loadLibrary("natives")` in a static initialiser; `JNI_OnLoad` ran once, and its `FindClass` of a class of the app's gave that class |
| `registered` | natives bound by `RegisterNatives`, static and instance |
| `primitives` | natives bound by their `Java_` names; every primitive type in and out, at its limits |
| `stack-mix` | ten arguments of all widths, `int`, `long`, `double` and `float` mixed, most of them on the stack (softfp: a 64-bit value at an even word); an instance method with eight |
| `overloads` | two natives of one name, exported with their parameters in the name (`__I`, `__Ljava_lang_String_2`) |
| `arrays` | `Get/ReleaseIntArrayElements` written back, regions of every other primitive type, `GetPrimitiveArrayCritical`, a `long[]` and a `String[]` made in C, a `String[]` read |
| `bounds` | a region outside an array or a string, an element outside an array: nothing copied, `ArrayIndexOutOfBoundsException` or `StringIndexOutOfBoundsException` pending; the last region inside is none |
| `strings` | UTF-8 both ways with Cyrillic, UTF-16 through `GetStringCritical` and `NewString`, `GetStringRegion` and `GetStringUTFRegion` |
| `callback` | Java called from C on the calling thread: an interface method (a lambda's), a static method with a `float`, a static `long` field read and written, an object made with `NewObject` and a field set |
| `throw-native` | `ThrowNew` of a runtime's exception and `Throw` of an object of the app's own exception class, each caught in Java |
| `throw-java` | Java throws inside a call made from C: `ExceptionCheck`, `ExceptionOccurred`, `ExceptionDescribe` (the log shows it with its stack), `ExceptionClear`, its message read |
| `find-class` | `FindClass` of a class that is not there is `ClassNotFoundException` and makes no class (`Class.forName` still fails after); arrays; a framework class |
| `references` | global, weak global and local references, `IsSameObject`, `EnsureLocalCapacity`, `PushLocalFrame`/`PopLocalFrame`, `IsInstanceOf`, `IsAssignableFrom`, `GetSuperclass`, `GetVersion`, `GetJavaVM` |
| `reflection` | `FromReflectedMethod` and `FromReflectedField` on libcore's real `Method` and `Field`, and a call through the identifier; `ToReflectedMethod` and `ToReflectedField` give objects Java can use (`Method.invoke`) |
| `monitor` | `MonitorEnter`: `Thread.holdsLock` says so in between, and no longer after `MonitorExit` |
| `thread` | a thread the library starts with `pthread_create`: `GetEnv` is `JNI_EDETACHED` before `AttachCurrentThread` and after `DetachCurrentThread`, `JNI_OK` between; attached with a name, `Thread.currentThread()` on it has that name and the main group; `FindClass` there finds `java.lang.String` and not the app's class, as on Android, and the class kept from `JNI_OnLoad` serves |
| `thread-daemon` | `AttachCurrentThreadAsDaemon`: `Thread.isDaemon()` |
| `needed-library` | a function of `libnatives_dep.so`, whose constructor has run |
| `asset` | `AAssetManager_fromJava`, `AAssetManager_open`, `AAsset_read` on an asset of the APK; one that is not there is NULL |
| `bitmap` | `AndroidBitmap_getInfo` (64 x 64, stride 256, `RGBA_8888`), `lockPixels`, the pixels written as R, G, B, A, `unlockPixels`; `Bitmap.getPixel` then reads each colour back, a half-transparent premultiplied white as `0x80FFFFFF` |
| `direct-buffer` | `GetDirectBufferAddress` and `Capacity` of `ByteBuffer.allocateDirect`, written in C and read in Java; `NewDirectByteBuffer` over the library's memory, read and written in Java and seen in C |
| `configuration` | `AConfiguration`: the surface's density and size in dp, and the API level the framework's `Build.VERSION.SDK_INT` says |
| `library-folder` | `ApplicationInfo.nativeLibraryDir` holds the APK's libraries as real ELF files and nothing else, each of the APK entry's size and CRC-32 (summed as ByteDance's librarian sums them), though the test put an older version's there before the start -- a library this one has not, and `libnatives_dep.so` of the entry's size and other bytes; `BaseDexClassLoader.findLibrary` gives the path there |
| `loaded-once` | `System.loadLibrary` and `System.load` of the library again: `JNI_OnLoad` is not run again |
| `own-file` | a library the app copied into its files folder under a name the APK does not have -- and the older version's folder had (TikTok Lite's `libnpth.so`) -- loaded by its path |
| `own-file-same-name` | the APK's `libnatives_alt.so` copied by the app with its text's "version 1" made "version 2", of the same size, and loaded by its path before anything loaded the APK's: the copy answers, "version 2" |
| `dlopen-own-file` | a copy of `libnatives_dep.so` the app wrote into a folder no library came from, `dlopen`ed by native code by its path: its constructor ran, its function answers |
| `missing-library` | `UnsatisfiedLinkError` in Android's words: `...PathClassLoader[...] couldn't find "libnothere.so"` (libcore's own), and `dlopen failed: library "<path>" not found` for `System.load` |
| `missing-method` | `No implementation found for void megler.test.natives.Lib.notThere() (tried Java_megler_test_natives_Lib_notThere and Java_megler_test_natives_Lib_notThere__)` |
| `looper-watched`, `looper` | `ALooper_forThread()` on the main thread, a pipe added with `ALooper_addFd` and written: the callback runs on the main thread with a later turn of the Java message loop |
| `system-icu` | `dlopen("libicuuc.so")` and `dlopen("libicui18n.so")` by name, `u_strlen` and `ucsdet_open` found by trying their versioned names as MX Player does, `u_strlen` called: version 60, the Android root's ICU |

and, from outside: the library's own `__android_log_print` line, and the bitmap
it painted on the picture, pixel for pixel where the app drew it. The picture
is `build/java-pictures/natives-1.bmp`.

Then native code on two `SurfaceView`s and a `TextureView` side by side, under
the picture (`WindowTest`, and a second library of the app's, `libwindows.so`
from `jni/windows.c`, which needs EGL and OpenGL ES): the left one drawn with
EGL from a render thread of the library's own, Asphalt 9's way ("A SurfaceView
drawn by native code" below), the middle one in software, the `TextureView`'s
texture in software and then once with EGL. Each frame is a colour with its top
left quarter drawn in another, so the four quarters of the view say where the
frame went and which way up; the test looks at the window after each phase the
app says and taps for the next. 31 checks more (78 in all), twice:
with the test's shell composing the window and with the core composing it
(`readback`):

- The window: `surfaceChanged` gets a window of the view's size, format 2
  (`RGBX_8888`); the renderer chooses its configuration out of
  `eglGetConfigs`, makes an OpenGL ES 3 context, gives the window its own
  format back with the geometry, makes a window surface on it of the view's
  size, current for drawing and reading (`eglGetCurrentSurface` gives its
  handle back), and a lock of the window is refused (-22) while EGL draws on
  it. Thirty frames are in the view's place in the window, seen through the
  hole the right way up: the top left quarter yellow, the rest magenta.
- The right view, `ANativeWindow_setBuffersGeometry(32, 16, RGB_565)` and
  `ANativeWindow_lock`: a 32 x 16 buffer of stride 32 in format 4, written at
  its stride and posted; its four colours in the view's quarters, scaled.
- The `TextureView`'s texture through a `Surface` made on it: a window of the
  texture's size, `setBuffersGeometry` to `RGBX_8888`, the buffer of that
  format and stride, its four colours in the view's quarters; after the first
  tap one frame drawn with EGL on the main thread, read back and given to the
  texture the right way up (its top left quarter red, the rest green), and
  still so, scaled, when the `TextureView` is wider later.
- A fixed size of half the view's (`setFixedSize`): `surfaceChanged` gets the
  same window, whose size is now that; the renderer's surface asked from the
  main thread in `surfaceChanged` already says that size, it is that size from
  its next swap (`eglQuerySurface`), and the picture the same, scaled.
- The view taken out of its layout while the renderer swaps: `surfaceDestroyed`
  lets go of the window without waiting; the window is no longer valid; the
  next swap is refused with `EGL_BAD_NATIVE_WINDOW` and the window's width is
  -19; the renderer destroys its surface. The right view, now the whole row,
  drawn again at its new size.
- The view put back: a new window, the renderer's new surface 64 x 32 as the
  geometry it asked for says, and that in the view's place, scaled (a blue
  quarter, the rest cyan).
- Back: the renderer, swapping when the activity went, ends with it, and nothing
  threw. Pictures `natives-2.bmp` to `natives-5.bmp`.

The linker's part has a test of its own in the core's tests (`test_guest_kinds`
in `core/tests/mg_tests.c`, 15 checks, both ARM runs): two libraries named
`libt_same.so`, one in the folder that stands for the app's and one in a folder
that stands for the Android root's, and a library of each kind that needs
"libt_same.so". The runtime's are loaded first. Each gets the one of its own
kind; a weak import of a name that only the other kind exports stays unbound on
both sides; `dlsym(RTLD_DEFAULT)` sees the app's only; neither kind can be
loaded from the other's place.

On the phone (0.1.0.138's Self-test) two of its checks failed, and only there.
The linker was not at fault: whether a library is the app's or the runtime's
is a flag set by whoever asked for it, and libraries are found by file name,
never by comparing paths. The package left the runtime's two out:
`tools/build-appx.sh` copied `build/guest/armeabi-v7a/*.so` into `selftest`
but not the folder `runtime` beside them. It now copies that folder too and
stops if any library `tools/build-guest.sh` made is missing from the package.
The test checks first that the runtime's folder has its library and says so
when it does not. A dlopen of the system's ICU (MX Player) does not depend
on this. It finds the copies libcore's start loaded from the package's
`android/lib`, as `libjavacore.so` needs them, and that folder was in the
package. The same Self-test shows libcore's native libraries loaded on the
phone.

### An app in several APKs (both hosts; the app under qemu-arm)

`core/tests/app/splits` is built as Google Play has an app built from an
Android App Bundle: a base APK with none of the app's native code, none of
its pictures for one density and none of its strings for one language, and
eleven splits -- for three processors (only `armeabi_v7a` with the real
library; `arm64_v8a` and `x86` carry the same file under their names), three
densities (`xxhdpi`, `mdpi`, `ldpi`, made by aapt2's `--split`, which puts
every density's pictures into each, as bundletool does), three languages
(`en`, `ru`, `de`), a feature split `extra` with a class of its own and an
asset pack `pack` with a file under `assets/pack/`. `tools/build-split-app.py`
(called by `tools/build-test-app.sh` for an app folder with a file named
`splits`, which lists them) bundles them as `splits.apks` in bundletool's
layout (`splits/base-master.apk`, `splits/base-xxhdpi.apk`..., a standalone
APK and a `toc.pb`) and `splits.xapk` in APKPure's (`megler.test.splits.apk`,
`config.xxhdpi.apk`..., `icon.png`, `manifest.json` with the splits and an
expansion file, `Android/obb/megler.test.splits/main.7.megler.test.splits.obb`).

`mg_tests --bundles` (`core/tests/mg_bundle_tests.c`, on both hosts, 125
checks) unpacks both as the shell does, for 320 dpi in English and Russian:
the same seven splits kept from each (`config.armeabi_v7a`, `config.en`,
`config.mdpi`, `config.ru`, `config.xxhdpi`, `extra`, `pack`) and the others
left out with their reasons (another processor, by its ABI; another density;
another language; the standalone APK), the record, no work files left, the
progress counted to its end, the expansion file in the app's own
`Android/obb` after the .xapk and nowhere after the .apks, the icon found in
the density split (the base has no picture of it) and the bundle's own
`icon.png` kept; the report of the app as one (`armeabi-v7a` used, the three
ABIs listed, the library of the split listed, Java, runnable); a second
unpacking with Russian no longer wanted, which leaves neither that split nor
a stale file of the folder's; a damaged bundle and one with no base, which
leave nothing; and a bundle made by the test from the app's APKs with SAI's
names and only the arm64 split, whose report says it cannot run because
"the bundle it came in has native code for arm64-v8a only". Then the three
real bundles the phone's owner has, where they are copied into
`build/bundles` (not in the repository; the PC takes half a second for BiP,
qemu two):

| Bundle | Kept | Left out | Report |
|---|---|---|---|
| BiP 4.2.42-HEAD (.apks, 144 MB) | base (185 MB), `config.armeabi_v7a`, `config.xxhdpi`, `config.xxxhdpi` | three processors' splits, four densities' | `com.turkcell.bip`, 4450, `armeabi-v7a`, Java, upright, runnable |
| MangaDex 1.0.0.0 (.xapk) | base, `config.en`, `config.ru`, `config.xxhdpi` | fifteen languages | `org.mangadex.mangadex`, Java with no native code, runnable; the icon a PNG of the density split |
| Magnit 8.107.1 (.apks with manifest.json) | base, `config.en`, `config.xhdpi` | `config.arm64_v8a` | `ru.tander.magnit`, not runnable: "This app has no 32-bit ARM code: the bundle it came in has native code for arm64-v8a only..." |

`mg_tests --java splits <bundle>` (qemu-arm, twice: from the .apks and from
the .xapk, 32 checks each) unpacks the bundle into its data folder as the
shell does, for the screen's density, and starts the app from the base and
the folder through `megler_run`. The app says in thirteen steps what it found:
`ApplicationInfo.splitNames` sorted as Android sorts them, each of
`splitSourceDirs` beside the base as `/data/app/megler.test.splits-1/split_<name>.apk`
and an APK a `ZipFile` opens; `PackageInfo.splitNames` the same;
`getPackageCodePath()` the base; `System.loadLibrary` of the library that only
`config.armeabi_v7a` has, and its answer; a picture only the density splits
have, at the size its density gives it here (16 px for 24 at 480 dpi on a
320 dpi screen) and of its colour, and one of the mdpi split; the string of
`config.en` for this English phone, that of `config.ru` through a
`Resources` made for Russian, and the base's for German, whose split was left
out; an asset of the base and one of the asset pack, both listed in the
assets' root; the feature split's class through the app's class loader; and
the expansion file in `getObbDir()` after the .xapk. From outside: the core's
line that the app is in eight APKs, the library placed and loaded from the
split, and the density split's picture in the window, magenta in its middle
(`build/java-pictures/splits-apks.bmp`, `splits-xapk.bmp`).

And one real app from its bundle, by hand: BiP through `mg_tests --java app`
with its .apks (not run by default; "Real apps" below), unpacked for 320 dpi
(base, `config.armeabi_v7a`, `config.hdpi`, `config.xhdpi`). It starts as an
app in four APKs, its base's thirty DEX files on the class path, and loads
its native libraries out of the split as it asks for them -- Crashlytics',
React Native's and Hermes' (`libc++_shared`, `libfbjni`, `libjsi`,
`libreactnative`, `libhermes`) through SoLoader -- connects to its servers, and
ends in its first activity's `onStart` on its own theme engine's lookup of an
attribute ("color com.turkcell.bip:attr/themeHeaderBackground not found in
theme: Day"). That attribute and the styles that give it are in the base's
own table, not in a split, so this is a matter of themes for another day,
not of splits.

### OpenGL ES from Java (both hosts; the app under qemu-arm)

There is no OpenGL ES under qemu or on this PC: no ANGLE for either (the
package's is gecko-w10m's ARM32 build, which loads only on the phone, and
nothing on the PC offers an x64 one). So the tests give the core a stand-in
that draws (`core/tests/mg_gl_standin.c`, through `mg_egl_set_provider`, as the
native app's test does with its recording stand-in): EGL with contexts of
OpenGL ES 2 and 3 and pbuffers in memory, `glClear`, triangles of one colour
(the program's `vec4` uniform with "olor" in its name, positions from the
attribute with "osition" in it), shaders whose attributes and uniforms are read
out of their source, `glReadPixels` as R, G, B, A or B, G, R, A; a context of
version 1 made as ANGLE makes it, with a configuration alone (refused without
one with `EGL_BAD_MATCH`), and in the runs whose shell refuses the frames
("readback") refused, as an EGL without OpenGL ES 1 refuses it; and every
surface with a keyed mutex, as gecko-w10m's ANGLE gives every pbuffer, what is
done with one that is not held dropped, and so is a draw into one whose mutex
was let go of since its context was made current on it or a framebuffer bound,
as Direct3D unbinds it then and ANGLE does not know (docs/ARCHITECTURE.md,
"Keyed mutexes"). Every Java app of the tests runs with it.

**The natives, called as the runtime calls them** (`core/tests/mg_gl_tests.c`,
in both suites on both hosts; 86 checks on libcore, 67 on the built-in
java.lang, which has no `java.nio`):

- **All 832 natives** the framework's `GLES10`, `GLES10Ext`, `GLES11`,
  `GLES11Ext`, `GLES20`, `GLES30`, `GLES31` and `GLES32` declare are bound:
  793 generated by `tools/gles-natives.py`, 39 by hand (seven
  `_nativeClassInit`, sixteen that return or take strings or buffers, nine
  that Android's own glue leaves "not yet implemented" or "deprecated" and that
  throw what Android throws, and the rest). The generator says which and why
  when it runs.
- Values, and floats reaching the function as floats; an array and its offset
  (the element at the offset is the first written, the one before it is
  untouched); Android's `IllegalArgumentException` for a null array, a
  negative offset, an offset past the end, a null buffer where C would write;
  strings in (`glShaderSource`, `glGetAttribLocation`) and out
  (`glGetString`, the logs, the shader's source, an active attribute's name
  with its size and type into arrays at their offsets, and the generated form
  with a `byte[]`).
- `java.nio`: a direct `FloatBuffer` from `ByteBuffer.allocateDirect` in the
  native order (its address), its position counted in its own elements, a
  `FloatBuffer.wrap` and an `IntBuffer.wrap` with a position (the array's own
  memory), a view of a heap `ByteBuffer` (Android's "Must use a native order
  direct Buffer"), `glReadPixels` into a direct `ByteBuffer`.
- **The window**: a views' picture with a hole, a row of black at half alpha
  in it; a frame swapped before the views have shown the hole is not shown;
  then the frame under the hole, the half-black row the views' black plus
  127/255 of the frame, OpenGL's rows bottom up (a triangle drawn at the top
  left in OpenGL's terms is at the view's top left); a new frame shown as the
  view's rectangle alone; the views changed in part over the hole; the app's
  framebuffer object and (OpenGL ES 3) pixel pack buffer bound at the swap,
  read past and bound again after; the same read back as R, G, B, A; a
  surface of half the view's size scaled into it; the view moved; the view's
  surface gone. And a thread swapping forty frames while the views change a
  hundred times on another.
- **What a swap costs** at 720 x 1280 with a `GLSurfaceView` of 720 x 1182
  under the views (AIDA64's main screen), on this PC: 1.45 ms of the swap's
  own work, of which 1.27 is the stand-in's read-back (a copy of 3.4 MB of
  memory with its bytes swapped), 0.12 composing (the hole's rows are copied
  as they are), 0.06 the test's shell copying the rectangle; a picture of the
  views composed over the frame 0.9 ms. The phone's read-back is ANGLE's,
  which waits for the GPU to finish the frame: the log line
  `java: OpenGL frames ...` (every five seconds while frames are shown) says
  it there.

**The test app `gl`** (`core/tests/app/gl`, 49 checks under qemu-arm, 480 x
800 at 160 dpi): a `GLSurfaceView` over the top half with a magenta label
over its bottom right corner, a `SurfaceView` over the bottom half, and an
EGL14 pbuffer on a thread of the app's own.

- `ActivityManager.getDeviceConfigurationInfo` says OpenGL ES 3.0, what a
  context can be made of (the stand-in has 3).
- EGL14 on a 16 x 8 pbuffer: display, configuration, a version-2 context,
  `glGetString` of the vendor, renderer, version and extensions,
  `glGetIntegerv` into an array at an offset, a clear read back into a direct
  `ByteBuffer` (255, 0, 128), `eglQuerySurface`, `eglQueryContext`, the
  current context the one made and none after release.
- The renderer on `GLThread 1` with its context current: `onSurfaceCreated`
  (a configuration of 8 bits and depth 16, the default chooser's exact match),
  the GPU's strings through `GLES20` and through the `GL10` it is handed, two
  shaders compiled and linked, `onSurfaceChanged` with the view's size,
  `onDrawFrame` clearing to blue and drawing a yellow triangle from a direct
  `FloatBuffer`.
- `RENDERMODE_CONTINUOUSLY`: thirty frames in 505 ms (paced at sixty a
  second). Then `RENDERMODE_WHEN_DIRTY`: no frame in a second, exactly one for
  one `requestRender`; an event queued with `queueEvent` runs on `GLThread 1`
  with the context current.
- A thread of the app's on the `SurfaceView`, as older apps do: `EGL10`, six
  configurations for "565 with depth 16", one of them exactly 565, a context
  with no attributes (version 1, made with the configuration of the surface,
  as ANGLE makes it: "OpenGL ES-CM 1.1 (stand-in)"; in the readback run, where
  the stand-in has no version 1, 2, and the log says so once), a window
  surface on the `SurfaceHolder` the view's size, `GL10` clearing to green,
  five swaps.
- The picture: the frame under the hole, the triangle the right way up, the
  label over the frame, the bottom view green (`build/java-pictures/gl-1.bmp`).
- `getHolder().setFixedSize` to half the view's size: a new surface,
  `onSurfaceChanged` with that size, the frame scaled into the view
  (`gl-2.bmp`).
- Paused by the shell: no swap in half a second; resumed: a new context
  (the app did not ask to keep it), `onSurfaceCreated` and `onSurfaceChanged`
  again, frames again.
- Back: the GL thread ends with the view, the app's thread with its surface.
  No exception anywhere; of 35 pictures 34 were handed over as a part, and no
  pixel changed outside the part said.

### A database (both hosts; the app under qemu-arm)

SQLite is compiled into the core where its amalgamation is
(`build/sqlite/sqlite3.c`, SQLite 3.54.0, which `tools/sqlite-fetch.sh` puts
there; it is not part of the repository). See "Databases" below for how.

**The core's own test** (`test_sqlite` in `core/tests/mg_tests.c`, 39 checks,
in every run of the core's tests on both hosts, and so in the phone's
self-test) uses SQLite's C API on a file in the scratch folder: the file is
made only when asked; it is a file of the host's with SQLite's header and no
journal left beside it; a statement with an argument; a transaction rolled
back, whose journal is there while it is open and gone after; a second
connection to the same file, which reads beside a writer that has not written
yet, is refused (`SQLITE_BUSY`) while that one holds its lock, and writes
after; a reader in the middle of its rows keeps a writer from committing;
`PRAGMA journal_mode=WAL` answers `delete`; closed and opened again read-only,
what was committed is there and a write is `SQLITE_READONLY`; a database in
memory with a full-text table (FTS4); the clock.

**The app** `core/tests/app/data` goes through `android.database.sqlite` as an
app does, 16 steps, each a line in the log; what each expects is what
Android's SQLite gives. `open`: a `SQLiteOpenHelper` whose `onCreate` runs on
the first start and not again, the file in `/data/data/<package>/databases`.
`insert` with `ContentValues` (text, a null, an integer, a real, a blob), row
ids from `AUTOINCREMENT`. `query` with a selection and arguments, ordered,
read through a `Cursor`. `types`: `Cursor.getType` for each of the five, a
blob byte for byte, an integer read as a string and a real as an int.
`update` and `delete` with their counts. `rollback`: a transaction ended
without `setTransactionSuccessful` leaves nothing. `commit`.
`deferred-transaction`: the hidden `getThreadSession` found among
`SQLiteDatabase`'s declared methods and the session's `beginTransaction`
with the mode 0, as androidx.sqlite and Google Play services reach a
deferred transaction; while it has only read, a second connection to the
file takes the write lock; what it then writes is committed by the
database's `endTransaction`. `constraint`:
`insertOrThrow` of a duplicate is `SQLiteConstraintException`, `insert`
answers -1. `statement`: `compileStatement`, `simpleQueryForLong`,
`executeUpdateDelete`. `text`: Cyrillic, a euro sign and an emoji go in and
come out, `length()` counts characters, `COLLATE LOCALIZED` exists. `bad-sql`:
`SQLiteException` with SQLite's "syntax error". `memory`:
`SQLiteDatabase.create(null)`. `upgrade`: a second database made at version 1
and opened at version 2, `onUpgrade` once, the column it adds there. `left`
and `kept`: the app leaves three rows and counts its runs; `tools/build-tests.sh`
runs it twice, the second time on the data folder of the first, and the
second run must find the rows of the first and say that it is run 2.

The hidden `SQLiteDatabase.getThreadSession()` API shares the
database's single connection and reports transactions for the calling
thread. Its deferred mode and `beginTransactionReadOnly()` use plain
SQLite `BEGIN`, so a reader does not reserve the write lock. Exclusive
and immediate transactions retain their existing locking behavior;
yielding a contended transaction preserves its mode. This is a
transaction-mode distinction, not a separate read-only connection.
With the storage's, the battery's and the time zone's steps (below), one
for a popup list, three for TLS, one for the key store's key pairs ("On
libcore"), one for the list of decoders (empty every way it is asked for,
`createDecoderByType` an `IOException`, and no line that a class is missing)
and seven for the network (docs/ARCHITECTURE.md, "The network": names,
`HttpURLConnection` against a `ServerSocket` of the app's own,
`DatagramSocket`, a `ServerSocket` closed under the thread in its `accept`, a
`java.nio` selector, `NetworkInterface`, `ConnectivityManager`), 55 checks in
the first run and 56 in the second. The popup:
a `ListPopupWindow` of three rows that wraps its
content, shown under a strip at the top of the window, has all three rows
inside its list and clear of the list's padding (160 high: three rows of 48
and 8 above and below).

On the phone the proof is QuickShortcutMaker, which opens its database when
its Favourites or History tab is first shown; under qemu the database opens
and the tabs show their empty state (`build/java-pictures/qsm/app-4.bmp`).

### The storage as an app sees it (the app under qemu-arm)

The same app, `core/tests/app/data`, then asks about the phone's storage the
ways an app does, seven steps more. Paths are checked as Android names them,
never by where they are on the host. Where the storage is and what is in it
from the start is the core's (`mg_run_files`, the mount table in
`bionic/mg_libc_io.c`; docs/ARCHITECTURE.md); what is tested here is that
Java's calls arrive there.

- `environment`: `Environment.getExternalStorageDirectory()` is
  `/storage/emulated/0`, the public Download folder is under it, the state is
  `mounted` (asked plainly and of a path), emulated and not removable;
  `getDataDirectory()` is `/data`, `getRootDirectory()` `/system`,
  `getDownloadCacheDirectory()` `/data/cache`.
- `own-folders`: `getExternalFilesDir(null)` and `(DIRECTORY_PICTURES)`,
  `getExternalCacheDir()`, `getObbDir()`, `getExternalMediaDirs()` are
  `Android/data/<package>/files`, `.../files/Pictures`, `.../cache`,
  `Android/obb/<package>` and `Android/media/<package>` under the shared
  storage, each there once asked for, and the Activity and the application
  context agree.
- `cache-cleared`: the app's cache cleared between the runs, as Megler's app
  page (Clear Cache) and Android's app info screen (Clear cache) ask for it:
  the test's C side asks the core before the second run
  (`megler_ask_clear_cache`), and the core clears it as the app starts
  (`mg_run_clear_cache_if_asked`, said in the log). What the first run left in
  `getCacheDir()`, `getCodeCacheDir()` and `getExternalCacheDir()` is gone in
  the second, the folders there; what it left in `getFilesDir()` and
  `getExternalFilesDir(null)` stays.
- `volumes`: `StorageManager.getStorageVolumes()` is one volume, the primary:
  "Internal storage", emulated, not removable, mounted, with no UUID. The
  hidden `getVolumeList`, `getVolumePaths` and `getVolumeState`, called by
  reflection as an old file manager calls them, give the same volume, its
  path, and `unknown` for a path that is none. `UUID_DEFAULT` is Android's.
- `volume-infos`: the storage daemon's volumes, read the way Files by Google
  looks for an SD card and a USB drive: the hidden `getVolumes` among
  `StorageManager`'s declared methods, `android.os.storage.VolumeInfo` and
  `DiskInfo` by name, a volume's `path`, `fsUuid`, `disk` and `state` as
  fields. Two volumes, mounted and on no disk: the private one at
  `Environment.getDataDirectory()` and the emulated one, with the primary
  `StorageVolume`'s id, whose folder of the user (`getPathForUser`) is the
  shared storage. `getDisks` is empty; `findVolumeById` finds "private" and
  nothing for an id that is none.
- `space`: `StatFs` on the shared storage and on `/data`: a total of at least
  a gigabyte, free space within it, and the same answer whichever way it is
  asked -- the long calls, the old int ones multiplied as longs,
  `java.io.File`. `StorageStatsManager.getTotalBytes(UUID_DEFAULT)` is not
  less than what is there and less than twice it; `getFreeBytes` within it.
- The phone's media through MediaStore ("The media provider: MediaStore", in
  Design), nine steps before `permissions`, so that the first run has no
  storage permission yet and sees only what it saved itself, and the second
  everything. The files are made byte by byte: a PNG whose eXIf chunk turns it
  a quarter and says when it was taken in no zone, a JPEG of headers alone
  (the tests' decoder reads PNG only) turned half round with its zone, an MP4
  of boxes alone (2.5 s, 320 x 240, a quarter turn), a WAV of 1.5 s, a PDF.
  `media-save`: each saved as Android 10's way has it (insert pending, write,
  `IS_PENDING=0`) where `RELATIVE_PATH` says, `(1)` after its name in the
  second run, the extension of its type added; the app's pending item seen by
  it, not where pending ones are excluded, alone where only they are; a folder
  images may not go in and a type that is no image refused; the first run's
  portrait in the second by its id, the app its owner still (the cache cleared
  in between); `insertImage`; a new `DISPLAY_NAME` moving the file.
  `media-gated`: a photo in `DCIM/Camera` the app did not save (written as a
  file) not seen in the first run and seen in the second with its bucket (the
  folder's path in small letters, hashed), relative path and no owner; hidden
  files and a `.nomedia` folder never. `media-query`: a selection with
  arguments, `IN`, `OR` over `file`'s media types, `LIMIT` in the sort order,
  `external_primary` as `external`, `internal` empty, an item's URI, GROUP BY in
  a Bundle and inside a selection, and what the headers said: sizes, turns,
  `datetaken` with EXIF's zone and with the zone guessed, a video's length,
  size and turn, a sound's length, album and artist, a PDF in `Download` a
  document. `media-bundle`: AndroidX paging's query (sort columns, direction,
  `LIMIT`, `OFFSET`) and `EXTRA_HONORED_ARGS`. `media-read`: the same bytes by
  the item's stream, descriptor and typed descriptor as by its `_data` path;
  `video/*` refused, `getType`. `media-thumbnails`: `loadThumbnail` upright
  (its red left half on top), `getThumbnail` 30 x 40, `queryMiniThumbnail`'s
  JPEG in the app's cache, the MICRO kind 96 x 96, `EXTRA_SIZE`,
  `ThumbnailUtils.extractThumbnail`; the video's thumbnail Windows' picture
  of it -- the data app runs with `/sdcard/Movies` a link of a stand-in for
  the shell's storage (`mg_java_tests.c`, `data_storage`), whose pictures
  come a moment later on a thread of its own, green, 48 x 36 -- turned
  upright by the clip's quarter turn (36 x 48); a clip in `DCIM`, no link
  here, an `IOException`.
  `media-observer`: an observer of the images' collection hears an insert, an
  update and a delete, one of `file` alone hears its collection, a cursor
  hears them. `media-scanner`: `MediaScannerConnection.scanFile` answers a
  file's URI and null for one under `.nomedia`; the broadcast indexes one;
  a photo no one tells of is found by the next query (seen in the second
  run). `media-delete`: the app's own item deleted with its file, another's
  not. The C side checks the scan's line in the log.
- `permissions`: Android's runtime permissions ("Permissions", in Design),
  asked five ways (`checkSelfPermission`, `checkCallingOrSelfPermission`,
  `checkPermission` with the app's own pid and uid,
  `PackageManager.checkPermission`, `getPackageInfo`'s
  `requestedPermissionsFlags`) and `shouldShowRequestPermissionRationale`.
  Before the request: `VIBRATE`, normal, granted with the install;
  `READ_CALENDAR`, not in the manifest, denied; `WRITE_EXTERNAL_STORAGE`,
  asked for only up to Android 9 (`maxSdkVersion` 28), denied and not among
  `requestedPermissions`; `READ_CONTACTS` denied with no rationale, a group the
  shell has nothing behind and would grant with no one asked, which the user
  refused in the app's App Permissions; the dangerous ones not yet in the
  first run, and in the second as the first left them; `getPermissionInfo`
  says `CAMERA` is dangerous, of the group `CAMERA`, and `VIBRATE` normal.
  Then one request of ten (`READ_CONTACTS` told no, nobody asked), and a
  second while it is answered, told at once it was cancelled
  (empty arrays). The C side answers for the user (`system_permission`, the
  shell's `megler_system_host.permission`, its answers kept in a file of the
  data folder): every group allowed but the camera. The answer comes later,
  on the main thread: in the first run, the user asked about the storage, the
  messages, the phone, the calls and the camera, one after another, the
  activity paused around the answer and resumed after it, as Android's
  permission dialog does; with the rationale shown the camera is asked for
  again and refused for good, and a third request asks no one and is answered
  unpaused. In the second run no one is asked. Then a platform `Fragment`'s
  request, answered to the fragment. The report the shell reads of the app
  names its permissions, the last Android each is asked on and its receiver of
  Google Play services' SMS Retriever (the test's `start`); the microG test
  app's report finds the SMS Retriever in its code, which registers the receiver
  at run time, and the other test apps' name it nowhere.
- `download`: a file written to the public Download folder is there, reads
  back, is listed in its folder, has the same length by the path's other
  name (`/sdcard/Download/...`), and the second run finds what the first
  wrote.
- `list-root`: `File.listFiles()` of `/storage/emulated/0` has the folders a
  phone's storage has before any app runs -- Alarms, Android, DCIM,
  Documents, Download, Movies, Music, Notifications, Pictures, Podcasts,
  Ringtones -- each a directory, the root readable and writable, and the
  app's own `Android/data/<package>` under it. This list is what a file
  manager's first screen is made of (Apktool M's drawer, in "Real apps").

**A shared writable file mapping is written back.** `mmap` with
`MAP_SHARED` and `PROT_WRITE` gives the app the layer's own copy of the
file's pages, and nothing wrote them back: MMKV and MX Player's mx-kv keep
their stores in such a mapping, and every setting they wrote was lost at the
next start. Now the pages the app still has are written to the file at
`msync`, at `munmap` (of the part unmapped) and when the app ends
(`mg_mem_write_back`, from `mg_run_ended`), through the file the mapping was
made of, held apart from the descriptor the app closes. Not as each byte is
written, as Linux would: another process does not exist to see it, and a
second mapping of the same file in this one does not see the first's writes
until one of those, and then it does. Over memory already mapped (`MAP_FIXED`)
it is still a private copy, and the log says so. The storage tests map a file
shared and writable, close its descriptor, write into the mapping, and read
the file back after `msync` and after `munmap`.

The file is read and written with the mappings' lock let go (`write_back_out`):
a chunk of the mapping's pages is copied under it, and compared with the file
and written where it differs past it, one write-back at a time under a lock of
their own, which nothing else waits for. It was all done under the mappings'
lock, which every `mmap`, `munmap`, `mprotect` and `madvise` of the app's and
the fault handler's mending of a page wait for -- every 5 s for each such
mapping, as long as the phone's flash took, which is far longer while another
thread puts a file on the disk (Viber's hang report, 0.1.0.669, named the
write-back thread as the lock's holder). `mg_tests`' "a shared file mapping is
written back with the mappings' lock let go" maps memory on another thread while
`msync`, the 5-second pass, the suspension's and `munmap` each read and write
their file, and finds the lock free.

Nothing is waited for under the mappings' lock, the descriptors' lock among
them. A thread that holds the descriptors' lock -- a pipe's read copying its
bytes into the app's buffer, `epoll_wait` writing its events, `select` reading
its sets -- and meets a page the app gave back with `madvise` is mended by the
fault handler, which takes the mappings' lock. The write-back took its own hold of its file under the mappings'
lock, and `mmap` of a shared file its hold of the descriptor's, and each hold
took the descriptors' lock: such a thread and the fault's would each wait for
the other for good, and every `mmap`, `munmap`, `mprotect`, `madvise` and
descriptor of the app's after them -- an app standing still with the mappings'
lock held by its write-back. The write-back's hold is a count now, taken
without the descriptors' lock (the mapping's own hold keeps the file while the
mapping is there), and `mmap` holds the descriptor's file before it takes the
mappings' lock. Should the descriptors' lock be taken by a thread that holds the
mappings' lock again, the log says where at once ("io: the descriptors' lock is
taken in ... by a thread that holds the mappings' lock"). `mg_tests`' "the
mappings' lock is never held waiting for the descriptors' lock" reads a pipe
into a page given back, then holds the descriptors' lock while `msync` writes
back on another thread: the write-back lets the mappings' lock go before it
waits, another thread's `mmap` goes through, and a page given back, touched with
the descriptors' lock held, is mended; and `mmap` of a shared file, `msync`,
the 5-second pass, the suspension's and `munmap` take the descriptors' lock
under the mappings' lock no time. Before, the test found the mappings' lock
held by the write-back for as long as the descriptors' lock was.

**A file mapped shared shows what is written to it.** A shared mapping of a
file that is the layer's copy (any but a read-only view from a read-only
descriptor) holds the file, and what is written to the file through any
descriptor of it -- `write`, `pwrite`, by number or not -- is copied into the
mapping as it is written (`mg_mem_file_written`), its pages made writable
for the copy where they are not and given their access back; what a
writable mapping writes back reaches the file's other mappings the same way.
Before, the copy stayed as it was at `mmap`. Bolt, the database of Psiphon's
tunnel core in WhatsApp's `libgojni.so`, maps its file shared and read-only,
from a descriptor open for writing and past the file's end, writes it with
`pwrite`, and reads its new meta page through the mapping: each transaction
would have seen the one before it. LMDB writes its meta page through a second
descriptor, and SQLite with `mmap_size` reads through a mapping so too. Two
descriptors are of one file when they are of the same guest path. While no
such mapping exists a write looks for none. `test_mmap_file_written` maps a
file as Bolt does and writes it at an offset, across a page's edge, at the
descriptor's position, grown through another descriptor, with a page
unmapped, and through a writable mapping's `msync`; with the copies not kept
in step six of its checks fail.

**Names Windows refuses.** Android allows any character in a file's name but
'/', and apps use that: MX Player's Amazon SDK names a database after an ARN,
`arn:aws:remote-config:us-west-2:...:apiz0o87_ConfigurationCache.db`, and on
the phone SQLite could not open it, over and over, and each time a thread of
the app died of it. Windows refuses `< > : " \ | ? *`, the characters 1 to
31, a name ending in a dot or a space, and its device names (CON, NUL, AUX,
COM1 ...). Such names are now given to Windows with each of those characters
as the character U+F000 above it -- as Cygwin and WSL do -- and read back as
they were (`mg_name_to_host`, `mg_name_from_host`, `core/src/host/mg_host.h`):
by the Win32 host layer for every path it hands Windows and every name it
lists, where a guest's path is joined to a host folder on Windows (so that a
backslash stays part of a name), and for the phone's folders by the core
before the shell's storage host is asked, so that the shell gets names
Windows.Storage takes and maps nothing itself. A name that needed nothing
is as it was. The storage tests make fourteen such names, the ARN among
them, in the app's own folder and in a link: written, read back, listed
exactly as named, stat'ed, renamed (to the name with a dot more) and
removed, on both hosts and through the shell's own Windows.Storage host
(`mg_tests --storage-windows`).

Paths can be longer than Win32 takes as they are: 259 characters for a
file, 247 for a folder. Instagram's Superpack unpacks 344 libraries into
`lib-compressed` in the app's data folder, and on the phone one of them,
`libxplat_js_react-native-github_packages_react-native_ReactCommon_react_nativemodule_intersectionobserver_intersectionobserverAndroid.so`,
is 262 characters with that folder's path in front; Superpack stopped there
with "could not open file to write" and the app ended. The Win32 host layer
now hands Windows such a path, when it is a drive's absolute one, as `\\?\`
and the whole path, its `.` and `..` parts resolved, which Win32 takes up to
32767 characters (`long_path` in `mg_host_win32.c`); shorter paths go as
they were. The core's host test makes a folder, a file of more than 300
characters, reads it through a path with `.` and `..` in it, lists, renames
and removes them.

### The SIM

An app is told it runs on a phone: `TelephonyManager.getPhoneType()` is GSM,
it is voice and SMS capable with one modem, and `hasSystemFeature` has
`android.hardware.telephony` (and `.gsm`). Apps that saw no phone type and no
SIM took the phone for a tablet. The SIM is the shell's to say
(`megler_set_cellular`, megler.h; `player/PhoneState.cpp`), from the cellular
connection profile Windows keeps for it: the home operator's MCC and MNC
(`HomeProviderId`), the profile's name for the operator's, the data class for
the network's type (LTE, HSPA, UMTS, EDGE, GPRS), the registration for
roaming. It is said before each app and whenever the network changes. With a
SIM, `getSimState` is ready, `getSimOperator` and `getNetworkOperator` the MCC
and MNC, the operator names the profile's, the countries the MCC's (for the
countries the phone is likely in, else the phone's region), `getNetworkType`
the data class's. With none, the SIM is absent and the countries are the
region's, as before. `megler.Native.cellular` hands it to Java as one line.
The data app's step `telephony` reads it back from the harness's SIM, one of
the US in the first run and of Russia in the second.

### The battery (both hosts; the app under qemu-arm)

The core answers for the battery in one place, `mg_battery_read`
(`core/src/run/mg_run.h`): level and scale, status, what it is plugged into,
health, millivolts, tenths of a degree, whether there is one, and its kind --
the numbers of Android's `ACTION_BATTERY_CHANGED`. Until `mg_battery_set` is
called it is a full, healthy Li-ion battery on mains power (100 of 100, 4200
mV, 25.0 degrees). The shell sets the real one whenever it changes, from any
thread, with `megler_set_battery` (megler.h), whose `megler_battery` has what a
phone with Windows can say -- level, status, plug, whether there is one --
and two that it may leave unsaid: a voltage of 0 becomes one plausible for
the level (3.4 V empty to 4.2 V full), a temperature of `INT_MIN` 25.0
degrees. The scale is 100, the health good, the technology "Li-ion". The
core's own test (`test_battery`, 11 checks, both hosts) reads the default,
sets another, reads it back made safe (a scale of 0 is 100, the text ends),
sets none again; then the shell's battery with what is filled in, a level and
a status that cannot be brought to ones that can, and the count of changes
below.

An app reads it two ways, and the `battery` step of the data app reads both:
the sticky intent (`registerReceiver(null, filter)`) with its nine extras, and
`BatteryManager.getIntProperty` (the capacity is the level as a percentage,
the status the intent's) with `isCharging()`. A receiver registered for the
intent is called with it once, afterwards, on the main thread, as Android
delivers a sticky broadcast; apps that show the battery from their receiver,
which is the usual way, heard nothing before. The harness leaves the first
run on the default and sets another battery before the second (37 of 100,
discharging, unplugged, 3712 mV, 30.1 degrees, "Li-poly"), and checks the
line the app logs in each: what the app reads is what the core has.

**A change is broadcast.** The core counts the times the battery was set to
another level, status or plug (`mg_battery_changes`; set to what it is
already, or to another voltage alone, is not counted). The Java driver looks
at the count where it already looks for a stop asked from outside, in
`Native.pollInput`, which the main loop calls between messages: so it is on
the app's main thread, and no thread of the shell's runs Java. When what is
there differs from what the app was last told, it calls
`megler.Broadcasts.batteryChanged` (the overlay's), which sends Android's
broadcasts in Android's order: `ACTION_POWER_CONNECTED` or
`ACTION_POWER_DISCONNECTED` if the phone went on or off a charger, then
`ACTION_BATTERY_CHANGED` to the receivers registered for it while the app
runs (not to one in the manifest, as on Android). A battery that changed and
changed back between two looks is no news. Not sent: `ACTION_BATTERY_LOW`
and `ACTION_BATTERY_OKAY`; a change of voltage or temperature alone, which
Android does send and an app here has when it next asks.

The data app keeps a second receiver registered for the three actions, and
after its steps the harness does what a shell does: sets a battery on a USB
charger at 80, the same again, one off the charger at 79, one that is only
warmer, one at 78. The receiver must have heard the battery four times in
all -- once when it registered, then 80, 79 and 78, each with the voltage
and the temperature of its own setting -- the charger's going once, its
coming once in the run that started on the battery and not at all in the one
that started on mains, each before the battery's own news, and all of it on
the main thread (5 checks).

**The network's sticky broadcast.** Android keeps `CONNECTIVITY_ACTION` as
it keeps the battery's and gives it to whoever registers for it, the same
two ways; `megler.Broadcasts` does too now (`Broadcasts.connectivity`). The
intent says what `ConnectivityManager` says -- the phone's network, or with
none the one that went ("The phone's network", below) -- with Android's extras: `networkInfo`, `networkType`, `inetCondition`, and
`noConnectivity` when there is no connection. Asphalt 9 registers a receiver
for it in its activity's `onResume` and tells its native code the type of
connection (`JNIBridge.SetConnectionType`) from that receiver and from
nowhere else. Never told, the native code took the phone to have no network,
opened no socket, and said "no network" over a loading screen that stood
still (package 275), while the game's Java side reached its server. The data
app's step "connectivity" reads the sticky intent and has a receiver called
with it once, afterwards, on the main thread. A change of network is
broadcast since 2026-11-23 (below).

**The phone's network.** `ConnectivityManager` said the phone was connected
over Wi-Fi, always. Play Store on the HP Elite x3 with no network (package
778) went on to fetch: Google Play services' token came back `NETWORK_ERROR`,
`AccountManager` said `NetworkError` as it should, Finsky's Volley took that
for an `AuthFailureError` and its gRPC call for `UNAUTHENTICATED`, and it
asked its owner to sign in again where Android shows "You're offline". Now
the shell watches Windows' network (`app/Megler/player/NetworkState.cpp`:
the Internet connection profile, its `NetworkConnectivityLevel`, WLAN or
WWAN, its `ConnectionCost`; again at each `NetworkStatusChanged`; a Wi-Fi or
cellular profile that reaches the local network alone where there is no
Internet profile) and tells the core (`megler_set_network`), which keeps it
with Android's netId (`mg_network`: 100 for the first network, one more for
each that comes after none or over another transport) and counts its
changes; the Java driver tells the framework at the main loop's next poll
(`megler.Connectivity.changed`), as it tells the battery. `ConnectivityManager`
answers as Android 9 and 14 do: with no network `getActiveNetwork` and
`getActiveNetworkInfo` are null, `getAllNetworks` empty and
`isActiveNetworkMetered` true; a network has `INTERNET`, `VALIDATED` only
where Windows says it reaches the Internet (`CAPTIVE_PORTAL` behind a
portal), `NOT_METERED` and `NOT_ROAMING` where it is not, and its transport;
a network that went has no capabilities, `NetworkInfo` or link properties;
`getNetworkInfo(TYPE_WIFI)` and `(TYPE_MOBILE)` are a phone's, connected or
not. Callbacks are told as Android tells them, on their handler or the
connectivity thread: `onAvailable` (then `onCapabilitiesChanged`,
`onLinkPropertiesChanged`, `onBlockedStatusChanged`) when a network that
satisfies their request comes, `onCapabilitiesChanged` when it changes,
`onLost` when it goes; a callback of every network hears the old one lost
when another takes its place, the default network's and a request's only
that the new one is available. `requestNetwork` waits for a network while
there is none (unavailable at its timeout), and is unavailable at once where
the network there does not satisfy it, as before: Megler brings up no other.
`CONNECTIVITY_ACTION` goes to the receivers registered while the app runs,
and to the manifest's only for an app that targets Android 6 or older; the
Wi-Fi's `NETWORK_STATE_CHANGED_ACTION` when the phone came onto Wi-Fi or
left it. `WifiManager.getConnectionInfo` is Android's for no Wi-Fi network
while the phone is on another or none, and `TelephonyManager.getDataState`
connected on the cellular network. `NetworkCapabilities`, `NetworkInfo` and
`Network` keep what they are given now (each answered a connected Wi-Fi
network before, whatever it was made with). So do `LinkProperties`,
`LinkAddress`, `RouteInfo` and `IpPrefix` (all empty before, issue #86), and
the network's own link properties are filled
(`megler.Connectivity.State.linkProperties`): the host's interface for the
network's kind by the names `NetworkInterface` and the netlink answer give
(`wlan0`, `eth0`, `rmnet0`), else the first other one up with an IPv4
address; its addresses with their prefixes, a route to each subnet and the
default routes, its MTU and the phone's name servers. WebRTC binds only those
addresses and gathered no ICE candidate before; Nearby Sharing found no
address for its listener (issue #74). With no shell to say it -- the
tests under qemu, a host that cannot tell -- the network is the Internet over
Wi-Fi, not metered, as always.

What changes on a phone on cellular data: its network is metered (Windows'
cost is a plan's, or unknown, which Android takes a cellular network to be),
so an app that downloads on Wi-Fi alone -- by `isActiveNetworkMetered`, a
`NOT_METERED` request, WorkManager's `UNMETERED` work, a job of
`NETWORK_TYPE_UNMETERED` -- waits for Wi-Fi as on Android, where before it went
ahead. And where Windows says a network reaches only the local network or a
captive portal (its own probe, msftconnecttest.com), the network is not
validated: WorkManager's work that needs a network, and jobs, wait as they do
on Android for a network whose validation failed.

The data app's steps "network-state" and "network-request-unsatisfied" ask
in the tests' network; after its steps the harness takes the network away,
gives a metered cellular one, a Wi-Fi network behind a captive portal and
then the same reaching the Internet, and checks what each callback, receiver
and job heard (`network_changes` in core/tests/mg_java_tests.c); the core's
`test_network` checks the netIds and the count of changes, and
mg_shell_tests the shell's reading of Windows' profiles and this PC's own
network. The log says each change ("phone: a Wi-Fi network (netId 102) that
reaches the Internet, not metered" from the core, "MeglerNet" lines from the
framework with who was told, and the shell's "network: ...").

**Ordered broadcasts.** `sendOrderedBroadcast` with a result receiver (each of
its overloads, and `sendOrderedBroadcastAsUser`, from a context or a wrapper)
goes to the receivers one after another, with matching manifest and registered
receivers ordered by filter priority, each on its thread with the result the one before left
(`getResultCode`, `getResultData`, `getResultExtras`), which it may change or
end (`abortBroadcast`); one that goes asynchronous (`goAsync`) holds the next
back until its `PendingResult.finish()`. Then the result receiver, on its
handler's thread, gets the result as it ended (`megler.Broadcasts.sendOrdered`;
the result itself is kept in the overlay's `BroadcastReceiver`). Before, the
original's context did nothing with a result receiver and its receivers kept no
result: Play Store sends its own receivers one when it takes an install up. The
data app's step "ordered-broadcast" checks the order, the result passed on and
added to from another thread, and the result receiver's thread.

**Who sent a broadcast.** Android 14 tells a receiver who sent the broadcast
(`BroadcastReceiver.getSentFromUid` and `getSentFromPackage`, and its
`PendingResult`'s) when the sender shared it:
`BroadcastOptions.makeBasic().setShareIdentityEnabled(true)`, whose
`toBundle()` goes with the broadcast (`sendBroadcast(intent, permission,
options)`, the ordered ones' overloads with options). The options' bundle
came back empty here and both methods said no one, ever: Messenger sends its
own receivers its broadcasts with its identity shared, and refused each one
that came from no one ("InternalIntentScope: Access denied. ...
StellaContactBroadcastReceiver cannot receive broadcasts from null", 21 times
in a user's run of 673). The options now go into their bundle and come back
out of it (the overlay's `BroadcastOptions`), and every receiver hears a
broadcast with a `PendingResult` of its own (`megler.Broadcasts`), which has
the sender -- the sending context's uid and package (`sharedSender`) --
where the options share it, and no one (`Process.INVALID_UID`, null) where
they do not, as on Android. The data app's step "broadcast-identity" sends
with the identity shared, with options that do not share it, and with none.

### The time zone (the runtime on libcore and the app, under qemu-arm)

The shell names the phone's time zone before it starts an app
(`megler_set_timezone("Europe/Moscow")`, megler.h; `mg_timezone_set` in
`core/src/bionic`), and a Java app's default zone is that zone.

libcore asks for the name in three places (`TimeZone.getDefaultRef`): a
`TimezoneGetter` if the runtime has given it one, the file `/etc/timezone`,
and failing both it says GMT -- which is what every app had here. Android
gives it the getter: the framework's start installs one that reads the
property `persist.sys.timezone` (`RuntimeInit.commonInit`). The same is done
here, by the runtime and not by the framework, so that it holds for anything
that runs on libcore: the getter is a class of the runtime's own
(`megler.runtime.PhoneTimeZone`, `core/src/dvm/art/PhoneTimeZone.smali`),
given to libcore just before `java.util.TimeZone`'s static initialiser runs
(the hook the security providers use), and its one method, a native, answers
the name the shell gave. With none given it answers null and libcore goes on
to GMT as before. Nothing is written to `/etc/timezone` and nothing calls
`TimeZone.setDefault`: an app that sets a zone of its own and then sets
`null` gets the phone's back, as on Android. The property says the same name
(it was fixed at "UTC", and is "UTC" while no zone is named): that is where
ICU's own code and an app's `__system_property_get` look. The framework's
`android.os.SystemProperties` is a table of its own and still has nothing
under that name. Native code's `localtime` is not touched; it has the host's
offset already.

A name tzdata does not have is GMT too, since `TimeZone.getTimeZone` never
fails, and nothing would say so; so the first time the name is asked for the
runtime tries it, and the log has a line: `java: the time zone is
Europe/Moscow`, or a warning that the name is not in the Android root's
tzdata and the app's times are GMT.

Tested twice. In the core's tests on libcore (`test_timezone`, 10 checks,
where libcore's native libraries run: the zones are a file read through
them): none named is GMT; "Asia/Kolkata" is that zone, five and a half hours
on, and the property says it; a name that is no zone's is GMT with nothing
thrown; none again is GMT and "UTC". And in the data app, the `timezone`
step: two fixed instants, a winter's noon and a summer's by Greenwich,
formatted in the default zone, and `TimeZone`, the date format, a `Calendar`
and `java.time` must agree on the zone and the hour. The harness starts the
first run in `Europe/Berlin` and reads `13:00 +0100` and `14:00 +0200` off
the app's line -- the zone's rules, not an offset -- and the second run in
`Nowhere/At_All`, which must start all the same, say `12:00 +0000` twice,
and leave the warning in the log.

### The language and region (the runtime on libcore and the app, under qemu-arm)

The shell names the phone's language and region before it starts an app, as
a BCP 47 tag (`megler_set_locale("ru-RU")`, megler.h; `mg_locale_set` in
`core/src/bionic`): the first language in Windows' settings, with its script
if it names one, and the phone's home region (`player/PhoneState.cpp`), or
the tag chosen in Settings. With none named, and in place of a tag that does
not begin with a language, it is "en-US", which is what every app had before.

A Java app's `Locale.getDefault()` is that tag. libcore makes its default
locale first of the property `user.locale` (`Locale.initDefault`), and on
Android that property comes from the runtime's command line; here
`VMRuntime.properties()` gives it, and libcore applies it after its own
properties. (Not `System.specialProperties`: where libopenjdk.so runs, that
native is the library's and the runtime's fallback is never called -- the
first attempt put it there, and the apps still had en-US.) The framework's
`LocaleList` and the resources' configuration follow from the default
locale, and so do `TelephonyManager`'s network and SIM country when there is
no SIM: an app that takes the SIM's country as the default for a phone number
gets the phone's region (urent does, and had "us"). With a SIM they are its
country, from its MCC (below, "The SIM"). The properties `persist.sys.locale` and `ro.product.locale`
say the tag, a native app's `AConfiguration` has its language and region,
and the JNI world's `Locale` and Unity's tag are the same.

Tested twice. In the core's tests (`test_locale`): a tag's language and
region apart ("zh_Hant_tw" is "zh" and "TW", "es-419" has a region of three
digits, "de" none), and a tag that is not a language's, or an empty one,
leaves "en-US". And in the data app, the `locale` step: `Locale`,
`LocaleList`, the configuration and `TelephonyManager` must agree. The
harness starts the first run in "en-US" and the second in "ru-RU", and reads
the tag and the country off the app's line.

**Dates in the locale's words.** `android.text.format.DateFormat` and
`DateUtils` are Android's (10 and later), on the ICU of Android 9's
core-libart: a pattern for a skeleton is ICU's `DateTimePatternGenerator`'s
best, the hour as long as the skeleton asks (`MATCH_HOUR_FIELD_LENGTH`), which
is what Android 9 found through `libcore.icu.ICU`; 12 or 24 hours are the
setting `TIME_12_24` where it is set (Megler's settings say 24) and the
locale's own where it is not; `format()` is Android's own letters (`a`, `c`,
`E`, `d`, `h`, `k`, `L`, `M`, `y`, `z`...) with ICU's names, standalone and
narrow forms among them; `formatDateTime` is `formatDateRange` of the instant
(libcore's `DateIntervalFormat`), and the relative times are libcore's
`RelativeDateTimeFormatter`'s ("5 минут назад"), both by reflection, the
plain English of before only where libcore's cannot be had. The pattern had
been the skeleton itself: Messenger's chat list, which gives a medium date
format the pattern for "MMMd, yyyy", read "мая20, 2023" in Russian. The data
app's steps `date-patterns`, `date-format-letters` and `date-utils-locale`
check the patterns for en-US and ru-RU against ICU 60's data (CLDR 32) in
both runs ("d MMM y 'г'." for yMMMd in Russian), and the formats of the
run's own locale.

### The screen resized and turned (the app under qemu-arm)

`core/tests/app/screen`, run with the other test apps by `tools/build-tests.sh
arm` (`mg_tests --java screen`). The test calls `megler_set_surface` as the shell
does when a PC's window is resized or a phone turned, and reads what the app
says. `Main` takes no configuration change itself; `Handled` takes every change
of the screen (its manifest's `android:configChanges`), asks for the screen held
upright (`android:screenOrientation="sensorPortrait"`) and is exported;
`values-w700dp` is a size the app's resources are made for.

1. 480 x 800 at 160 dpi, upright: `Main` types into its field, its halves red
   and blue side by side in the picture; the shell heard -1 (nothing asked).
2. Turned to 800 x 480, 90 degrees: the Application, its `ComponentCallbacks`
   and a display listener hear it; `Main` is relaunched -- paused and stopped
   with `isChangingConfigurations`, its state saved with the field's text, its
   retained object kept, destroyed with `getChangingConfigurations` 0x480
   (orientation and screen size) -- and the one made again has the count, the
   retained object and the field's text back, with a configuration, metrics,
   `Display.getRotation` and the `w700dp` string of the new size; the picture
   is 800 x 480 with its halves where they belong.
3. Narrowed to 750 x 480: the screen's size alone changed and crosses no size
   of the app's resources, so `Main` is neither relaunched nor told (it takes
   no change itself); its views hear the new configuration and are laid out
   at the new size.
4. Narrowed to 600 x 480, across 700 dp: `Main` is relaunched (0x400) and
   says `narrow`.
5. `Handled`, started as another app would start it (`megler_start_activity`),
   covers `Main`; the shell heard 7. Turned upright, 480 x 800: `Handled` hears
   `onConfigurationChanged` and is not relaunched; `Main`, stopped, is left as
   it is.
6. A tap: `Handled` asks for landscape (`setRequestedOrientation`); the shell
   heard 0.
7. Back: `Handled` finishes and `Main` comes back to an upright screen it was
   not made for: it is relaunched now, from stopped (no pause, no stop), with
   its state; the shell heard -1 again.

63 checks. The pictures go to `build/java-pictures` (`screen-1-upright` to
`screen-4-back`).

### Real apps (qemu-arm; nothing here is run by default)

`mg_tests --java app <apk> <data dir> <android root> <picture dir> <verbose>
<WxH@DPI> [tap:X,Y | drag:X,Y,X2,Y2 | wait:MS | back | key:CODE]...` starts
any APK through `megler_run` with the stand-in for the shell's drawing (text is
boxes, PNG is the only picture format), writes a picture when the app is
still and one more after each step of the script, and checks nothing. Verbose
2 adds the framework's touch log, 3 its view dump. Three apps of the user's
(`build/apps`, not in the repository) were run this way at 720 x 1280 and 280
dpi; each starts in under half a minute. Given a bundle of split APKs (a name
that ends in `.apks`, `.xapk` or `.apkm`), it unpacks it first as the shell does, for
the screen's density, and starts the base with its splits ("An app in several
APKs" above says what came of BiP).

Two things for an app that does nothing where it should do something, which
is what a swallowed exception or a call that never happens looks like.
`MG_JAVA_TRACE=1` turns the runtime's trace on: every class as it is linked,
every static initialiser, and a line for every exception thrown, by bytecode
(`dvm: throw <class> in <class>.<method>`) or by the runtime, caught or not.
`MG_JAVA_PROFILE=start` profiles the whole run of `--java app`, from the
app's start to the end of the script, and `MG_JAVA_PROFILE_TOP=<n>` prints
that many methods instead of twenty: with a large number it is the list of
every method that ran and how often, in which a listener that should have
run is there or is not. `MG_JAVA_TIMEZONE=<name>` starts the app in that time
zone, as the shell does on a phone.

**QuickShortcutMaker 2.5.0** (no native code; ActionBarSherlock, Flurry).
Starts to its tabbed main screen; the overflow menu, Settings (a
`PreferenceActivity`, which scrolls) and About open; its database opens when
the Favourites tab is shown; a second start on the same data folder works.
Fixed on the way: `getActionBar()` before `setContentView` (the overlay's
`Activity`), and `Constructor.newInstanceFromSerialization`, which ended its
second start (Flurry reads back with `ObjectInputStream` what it saved).
The overflow menu's popup, which showed a row and a half of its two, shows
both (the overlay's `ListPopupWindow`). Its lists of other apps' activities
are empty because the framework's `PackageManager` knows no other app. Its
four tabs (ViewPagerIndicator's `TabPageIndicator`, a `HorizontalScrollView`
over a `LinearLayout` of tabs with no width and a weight each) are all the
same width, a quarter of what the four labels need together, and
"APPLICATIONS", the longest, is cut at both ends: that is Android's rule for
an app written for Android 7 or later, which this build of the app says it
is (targetSdkVersion 29), and it is left so. See the overlay's
`LinearLayout`.

**Apktool M 2.4.0** (AndroidX appcompat views, jadx and apktool inside;
`libpngquantandroid.so`, `librmdir.so`). Starts through its launcher alias,
shows its licence dialog with its three buttons (Translation, Do not accept,
Accept), and after Accept its main screen: a toolbar and, open over it, the
drawer that is its file manager -- two panes and a third tab, the path
`/storage/emulated/0` with a line about it underneath, the folders there, each
with its date and what it holds ("2026/10/14 01:10, dirs 0, files 0"; the
time is Greenwich's unless the run names a zone, and with
`MG_JAVA_TIMEZONE=Europe/Moscow` it is three hours on), and a
row of five tools at the bottom. Two more dialogs follow the licence (a
choice with a spinner; whether to exempt the app from the battery optimiser).
Settings opens: seven headers, each with its screen of preferences. Fixed on
the way: the launcher `<activity-alias>`, the height of a dialog's content
(the overlay's `LinearLayout`), the content and the headers of a
`PreferenceActivity`, and `Message.obtain(Message)`: until that one, no
button of the licence dialog did anything but close it, the licence was never
accepted, and the drawer, which the app fills on acceptance, stayed empty
(the overlay's `Message`). Both libraries load with nothing unresolved (the APK
report's "2 imports not in the system" are weak references of libgcc's
unwinder to the C++ runtime, null here as on Android without libc++); neither
is called until the app compresses a PNG or deletes a folder, which the test
did not reach. The grey strip 144 pixels wide down the right edge of the main
screen is the app's own: the drawer is 576 wide and open, and the strip is
`DrawerLayout`'s shade over what the drawer leaves uncovered.

**Super S22 Launcher 1.8** (minSdk 21, targetSdk 30; a Launcher3; ironSource,
umeng, the UC crash SDK's `libcrashsdk.so`). It ended on its first screen on
the phone with a `NullPointerException` on `Rect.left` in its device profile:
`AppWidgetHostView.getDefaultPaddingForWidget` answered null (the overlay's).
Under qemu it now shows its welcome screen, and after its button the home
screen: a clock, a weather icon, the search bar, Camera, Launcher setting and
Theme on the page, Phone, Message, Apps, Camera and Browser in the dock, under
a first-run tip whose OK closes it. Fixed on the way: `LauncherApps` and
`LauncherActivityInfo` (the app's own activity had no title, and the thread
that loads the home screen ended), and three things of libc's that the crash
SDK imports (`__page_size`, which it read as a null pointer, `setpgrp`,
`ptrace`). What it lists is what the framework's `PackageManager` knows: the
app itself, and since build 0.1.0.373 the apps of Megler's library ("Installing,
and the phone's other apps"). Its umeng library asks for one HTTPS address
over and over, about 150 times a second, when the name does not resolve.

**Nova Launcher 8.9.4** (armeabi-v7a; Kotlin, Jetpack Compose for its first
run, Firebase, Facebook's and Google's ad SDKs). On the phone (package 373, as
an app's own package) it ended at its start: its `LauncherProvider` stopped on
a `NullPointerException`, the rest of its start was never done, and its
launcher activity then failed on a `lateinit` property that start sets. Run
under qemu at the phone's 1440 x 2560 and 560 dpi, three things of the
framework's were behind it, one after another: an activity with no icon had
none (`PackageItemInfo.loadIcon` answered null; Android falls back to the
application's icon, then the platform's default), a bitmap's bytes were four a
pixel in every config (Nova copies an `ALPHA_8` icon into an array of one byte
a pixel), and `AdaptiveIconDrawable` was an empty stub whose mask was null.
With those fixed it starts under qemu to its welcome screen (Welcome to Nova
Launcher, Get started). Not yet tried on the phone again.

**AIDA64 2.22** (minSdk 19; a `GLSurfaceView` to ask the GPU, a night mode
of its own). On the phone it ran and its detail pages opened from taps on
the main list, but the list itself could not be seen. It was the
`GLSurfaceView`'s hole over it (the overlay's `SurfaceView`); under qemu the
main list shows, fourteen pages on its dark theme, as soon as it starts.
With OpenGL from Java (2026-10-14, on the stand-in that draws): its two
`GLSurfaceView`s (the main activity's and the page list's) get their renderers
started on `GLThread 1` and `2`, the main one reads the GPU's strings
(`OGLES_Vendor = Megler`, `OGLES_Renderer = stand-in for OpenGL ES`, its own
log says), the app recreates its activity as it does once it knows them, and
the list shows as before. Its Display page (tapped at 200,296) lists "GPU
Vendor: Megler", "GPU Renderer: stand-in for OpenGL ES", "GPU Version: OpenGL
ES 2.0 (stand-in)", the extensions one to a line, and "OpenGL ES Version 3.0"
(the device's, which said 3.2 before: the overlay's `ConfigurationInfo`).
On a phone those are ANGLE's.

**Device Info 3.4.3.4** (minSdk 24, targetSdk 37; views, not Compose: no
`androidx.compose` anywhere in its DEX; AndroidX appcompat, fragment,
recyclerview, viewpager2, constraintlayout, preference, work, datastore,
room, biometric, browser; Material 3; Kotlin and coroutines; Google's Mobile
Ads SDK, Play billing and in-app update, Firebase data transport, Facebook,
okhttp, Chromium classes; all of it renamed by R8 into the default package).
Its libraries, `libandroidx.graphics.path.so` and
`libdatastore_shared_counter.so`, are placed and not loaded before it ends.
Its splash screen and the creation of its main activity work; it ends when
the first tab is inflated. In the order met:

1. `megler.Sqlite` -- now there. (WorkManager had ended a worker thread with
   "The file system on the device is in a bad state".)
2. Resources chosen for API 34 against Android 9's platform resources: 6095
   frames of recursion. Fixed (the overlay's `Resources`).
3. **WebP**: `cannot decode res/drawable/android17.webp`, an
   `InflateException` nothing catches: the stand-in decodes PNG only, and
   Windows 10 Mobile's WIC has no WebP codec either. Now decoded in the core
   ("WebP pictures"); the app shows its Dashboard.
4. `Runtime.exec("getenforce")`: `IOException: error=38` (there are no
   processes to start). The app catches it. Now `error=2, No such file or
   directory`, what Android says of a program that is not on the phone.
5. `Class.forName("com.android.internal.os.PowerProfile")`: not there (the
   battery's capacity by reflection). The app catches it.

   Shown wrong on the phone and put right since: the selected tab's label
   all but invisible (the overlay's `GradientDrawable`); "Internal Storage
   -2147483648%, Total: 0.0 GB" (the overlay's `StorageStatsManager`).

6. `NoSuchMethodError: android/view/View.getDrawingTime()J` when the second
   tab was touched (a chart's animation), which ended the app. Added, with the
   other members the app names and the framework lacked ("members added",
   below). The five tabs open now.

and, not blockers: `megler.Sensors` answers nothing, billing, in-app update
and the ads SDK find no Play services, which they are written to survive.
Its GPU (2026-10-14, on the stand-in that draws): the CPU tab (tapped at
528,150) shows "GPU Renderer: stand-in for OpenGL ES", "GPU Vendor: Megler",
"GPU Version: OpenGL ES 2.0 (stand-in)", asked through EGL14 and GLES20 on a
pbuffer of its own (no GL thread is started); its System tab says "OpenGL ES
3.0". It also says "Vulkan: Supported (1.3)", which nothing here offers and
the framework should not let it think (not looked into).

**What stands between these and working, most apps first:**

| What | Blocks | Size |
|---|---|---|
| The app's shared storage as Android lays it out, and `Environment`, `StorageManager`, runtime permissions to match | Apktool M's lists; every file manager | the layer's mounts and the framework's Java: days |
| `PackageManager` knowing more than the app itself (installed APKs in the library) | QuickShortcutMaker's whole purpose | small in Java, a decision for the shell |
| EGL and OpenGL ES from Java (`megler.EGLNative`, `GLES20` over ANGLE) | Device Info's GPU page; any `GLSurfaceView` | done (2026-10-14): "OpenGL ES from Java" above; on a phone not yet tried |
| `android.webkit.WebView` | ads, licence and help pages in all three | Aurora's native WebView provider in every UI mode ("The WebView") |
| Processes (`Runtime.exec`) | root checkers and file managers probing `su`, `getprop`, `sh` | answered: "no such program" (`error=2`), for every program, `sh` included. An app that wants `getprop`'s output gets the exception, not an empty answer. `UNIXProcess.initIDs` is the runtime's too and does nothing: libcore's set SIGCHLD with `sigaction`, which through Facebook's sigmux hook failed, and the `InternalError` it threw ended Facebook at its first exec (package 487; the data app's "exec" step) |
| TLS (conscrypt's `libjavacrypto.so`) | anything that talks HTTPS | done (2026-10-14): the library is built like the other seven, over Android 9's own `libssl.so` ("The security providers"); TLS 1.2 on loopback and https through Android's HTTP client under qemu; on a phone not yet tried |
| `invoke-custom`, method handles | not met in these three (d8 desugared them) | large |

### The phone's package

`bash tools/build-appx.sh arm --libcore` puts the Android root
(`build/android9/root`) in the package as the folder `android`: 20 files,
58,892 KB, of which ICU's data is 24 MB, the platform's resources 12 (cut down;
Android's own file would be 44), the six DEX files of libcore 11, the
framework's 7.6, the libraries 4.5. `megler_run` finds the folder there for a
Java app, and the Self-test finds it and runs the runtime's tests on libcore
exactly as the second run under qemu does. (The package was 37,745 KB with the
whole resource file; it has not been built here since the file was cut.)
`--java` (2026-10-14: 0.1.0.141, 37,331 KB, built without a warning and not
handed out) also carries the test app `gl` beside `hello` and `demos`, and
"Add the Java Test Apps" adds all three: a `GLSurfaceView`, EGL14 and EGL10
to look at on a phone, where its log says what a swap costs with ANGLE.

**On the phone** none of it was run by whoever wrote this; what the project's
other documents say was seen there (the Self-test on libcore, both test apps
drawn by the shell's Direct2D host and answering touches) is theirs to say.
The Self-test: `bash
tools/build-appx.sh arm --libcore --auto selftest`, then `python tools/phone.py
auto`; its log should show `libcore (Android's boot class path in ...; its
native libraries loaded)`, the line `System.out.println wrote 19 bytes`, and end
in `0 failed`. A Java app: it starts and runs unseen until the shell implements
`present_pixels` and `megler_gfx_host` -- its log (`I/HelloTest: ...` in
`megler.log`) is what would show it alive. What could differ there from qemu: the
Win32 host layer under all of it (files mapped out of the package folder,
64-bit compare-and-swap, thread starts), and memory (below).

### What an AlertDialog cost

The first dialog an app showed took fourteen seconds to appear on the phone and
thirty under qemu, in an app that starts in one. The runtime has a profile for
such a thing (`mg_dvm_profile`: for every method, the instructions executed in
it and under it, its calls, the objects made in it, and for a native method
the time), and the test of `demos` puts a step under it when asked:

```
MG_JAVA_PROFILE=dialog qemu-arm ... mg_tests --java demos <apk> <data dir> <android root> -      (or start, or scroll)
```

What it showed, from the finger on the row to the dialog on the screen:

| | instructions | objects made | where |
|---|---|---|---|
| as it was | 709.9 million | 1,649,768 (141 MB) | 99.5 % under one call: `Resources.getIdentifier` -> `ResTable.indexNames` |
| names indexed a type at a time, each entry once | 5.5 million | 14,065 (1.2 MB) | 39 % in `Resources$Bag.put` |
| and a style's items found by hashing | 2.9 million | 14,103 (1.2 MB) | nothing above 11 % |

and in time under qemu, 30.6 s before and a quarter to two thirds of a second
after (the figure the test prints is larger by 300 ms, which the app waits
before it reports, and by what the test's own counting of instructions costs).

**What was wasteful, in the framework's own Java** (both are fixed in the
overlay, and the framework's files in `core/framework` still have both):

- `AlertDialog.build` asks for the id of one resource by name
  (`getIdentifier("alertTitle", "id", "android")`). `ResTable.identifier`
  answered the first such question about a package by indexing the names of
  the *whole package*: every entry of every configuration of every type, each
  put into one map twice. A name does not depend on the configuration, but
  the platform's table has a configuration for every language and density:
  161,000 entries for some 13,000 resources, 4.3 million reads of an entry's
  offset through a `ByteBuffer`, 322,000 strings built and hashed. Now the
  names are indexed for one type when a name of that type is first asked for,
  and each entry is read once, in the first configuration that has it.
- `Resources$Bag`, a style's items, was two parallel arrays searched from the
  start by `put` and `indexOf`; a style is built by putting its parent's items
  in one by one and then its own, and a theme has nine hundred items and half
  a dozen ancestors. That was 2.4 of the 6.3 million instructions of an app's
  start and 2.1 of the 5.5 million of its first dialog. Now a key's place is
  found by hashing; the arrays and their order are as they were.

Neither was the size of the platform's table as such, and cutting the table
down (above, "What a run costs") changes this step by nothing; it gives back
memory and a third of an app's start.

**An app's start** under the same profile (`demos`, to its first pictures):

| | instructions | objects made |
|---|---|---|
| as it was | 11.95 million | 35,048 (32.6 MB) |
| the platform's resources cut down | 6.35 million | 27,906 (4.6 MB) |
| and a style's items found by hashing | 4.00 million | 27,968 (4.7 MB) |

Before, 40 % of it was reading the headers of the platform table's 3865
configurations and 20 % was `Bag.put`. After, nothing stands out: the most any
method takes is 7 % (`String.hashCode`; then matching resource configurations,
and `ByteBuffer`'s accessors, through which the tables are read a byte at a
time).

**A scroll**: one drag of the list by half the screen and back is some 4300 to
4900 objects (330 to 380 KB) and 0.6 to 0.8 million instructions, in 11 to 20
pictures according to how many of the finger's moves fall into one: 250 to 390
objects, 19 to 31 KB and 39 to 53 thousand instructions a picture. A quarter of
the objects are copies of the touch event on its way down the views, a fifth
are clones of small arrays. No method stands out; under qemu the time of a
picture is the stand-in erasing the screen, which is not the phone's concern.
At sixty pictures a second that is 1.2 to 1.9 MB of garbage a second: **500 MB
in four to seven minutes of scrolling**, which is the number that makes the
collector urgent.

### What a run costs

**How long a start takes, on the phone** (Yandex Maps, package 490): the shell
1.4 s to "session: starting", then nothing in the log for 9.8 s, then 0.4 s for
libcore, 2 s for the app's sixteen DEX files, and from the app's `Application`
on its own code. The same 9 to 10 s were in every app's log (Facebook,
WhatsApp, Play Store, packages 484 to 491). They were the shell asking the
Device Portal, over the loopback, for the phone's whole list of packages, to see
whether Google Play services' own package was still installed
(`appPackage::serviceApk`), before any app could start. That is asked on a
thread of its own now, once a run, and a package found gone is forgotten for the
next start (Megler's own uninstall forgets it at once). And:
- The table of which DEX file defines each class had 16384 buckets; Yandex
  Maps defines 210000 classes and Google Play services 60000 more, so every
  lookup (each class of each DEX file as it was read, each class loaded) went
  through fifteen entries with `strncmp`. It grows now, two entries a bucket at
  most (`cdef_grow`), and a class's name is no longer copied to be looked up.
  The tables of loaded classes and of interned names have 65536 buckets (they
  had 4096 and 8192).
- Google Play services' resource table cut down (see Memory) is kept beside its
  APK in the services' shared folder, named for the table's CRC-32 and the
  languages, and read from there by every app after the first: its 84 MB were
  read and cut at each start, 0.7 s.

What is left is the interpreter running the app's own start, and Google Play
services starting in the same process beside it.

Measured by the runtime's own counts, in the 32-bit build under qemu
(`mg_mem_usage` gives nothing in a test program, so what the *process* takes was
not measured):

| | classes linked | initialised | objects | tables and classes |
|---|---|---|---|---|
| started, libraries loaded, their `JNI_OnLoad` run | 256 | 94 | 660 (81 KB) | 2046 KB |
| after `System.out.println` | 313 | 147 | 978 (131 KB) | 2162 KB |
| after both test programs | 966 | 695 | 63,240 (4751 KB) | 3474 KB |
| every class of the boot class path linked | 7869 | | | 14,578 KB |

A Java app, the same way (`hello`, when its first pictures have been shown
and it has been pressed twelve times):

| the platform's resources in the Android root | classes linked | objects | tables and classes | bitmaps |
|---|---|---|---|---|
| none | 788 | 12,663 (1230 KB) | 6324 KB | 2 (1501 KB) |
| Android 9's own file, whole | 822 | 26,745 (31,799 KB) | 6423 KB | 2 (1501 KB) |
| cut to two languages and two densities (what the root has now) | 903 | 29,180 (4764 KB) | 7376 KB | 2 (1501 KB) |

Android 9's `resources.arsc` is 29 MB, every language the platform speaks, and
the framework's `Resources` reads it whole into a `byte[]`: that one object was
the difference. `tools/dvm-android-root.sh` now has the SDK's `aapt2 optimize`
cut the file to English and Russian and to the densities round a phone's
(`xhdpi`, `xxhdpi`; both lists are the script's to change): the file goes from
43.5 MB to 11.7, its table from 29.1 MB to 1.8, the root from 89.9 MB to 58.9,
and an app holds 27 MB less from its first moment. (The last row also has the
two test apps' later selves, which link a few more classes.)

**Resources read where they lie.** Since package 665 `Resources` does not read
a `resources.arsc` that its APK stores (rather than deflates) into a `byte[]`
at all: `megler.Native.mapApkFile` maps the file's bytes where they lie in the
APK, read only, and gives them as a direct `ByteBuffer`, which `ResTable` reads
as it read the array (`ResTable(ByteBuffer, dynamicId)`; the buffer's reads are
intrinsics, "Calls done in place: intrinsics"). An app built for Android 11 or
later must store the file, and most do; one that deflates it is read into the
heap as before. Spotify's is 49.8 MB: in a `byte[]` it was a fifth of its heap
on a Lumia 650, memory the phone did not have, and the collector ran every
second or two to keep the rest within what was free (package 664). The log
says `java: resources.arsc of <apk> viewed where it is in the APK, <size> MB,
not read into the heap` for each table so read.

Linking is lazy and has to stay so: a class is linked when something first
needs it, and a start links 256 of 7617. Linking them all costs 12.5 MB more on
the phone's word size (21.8 MB on a 64-bit PC) and buys nothing. The 2 MB at the
start is mostly the resolution tables: a pointer for every string, type, method,
field and prototype index of the six files, which could be made on demand. Start-up takes 160 ms under qemu
and 9 ms on the PC (without the libraries). Beside these: the six DEX files are
mapped, not read (11.4 MB of address space, shared with the file cache); the
libraries are 4.5 MB; and **ICU's data, 23.5 MB, is in memory twice**, because
the layer's `mmap` of a file is a private copy and both `libicuuc` and ICU4J
(`android.icu`, on first use of `java.text`) map `icudt60l.dat`. That was
measured (the two mappings were logged) and is the first thing to fix before a
phone with 1 GB runs this: one shared read-only mapping in
`bionic/mg_libc_mem.c`.

### The frame meter (always on; the check under qemu-arm)

Where the main thread's time goes while a Java app draws, in the log, from the
core's side: a line every five seconds while the app draws (at the end of the
first frame after five seconds have passed; nothing while it draws nothing),
and when the app ends the window not said yet and one line for the whole run.
On the phone it is in the same log as everything else. One of `demos` under
qemu, the window with the app's start, the drag of its list by half the screen
and back, and the first dialog:

```
java: frames 6.6 s: 35 drawn, 79.9 ms of work each on average (the longest frame 184.2 without input and messages): Java
79.8 (input and messages 10.1, measure and layout 3.5, draw traversal 66.2), of it in the shell's drawing 64.0, in other
native methods 4.8 (2354 calls), allocating 0.4 (1063 objects), waiting for monitors 0.0, interpreting 10.6 at 20.2 M
instructions/s; 7.6 M instructions on all threads; present 0.1; idle 57%; heap 8 MB (objects 7, nothing collected, 3 more
in these 6.6 s; bitmaps 1); redrawn 100% of the screen a frame
```

How it is had. The overlay's `megler/ViewRoot.java` calls
`megler.Native.frameMark` three times in `doFrame` (a native added by
`megler/Native.java.members`): as a frame begins with its measure and layout,
as its draw traversal begins, and as it ends, with the pixels it drew. At each
mark the driver (`mg_java.c`, "the frame meter") reads the main thread's clock
and the sums the thread keeps all the time: its time in the shell's drawing
(every call of `megler_gfx_host` in `mg_java_gfx.c` is timed, two readings of the
clock a call, `mg_java_gfx_host_ns`), its time in `present`, its time waiting in
`Object.wait` (and so `Thread.sleep`, and the main loop's wait for the next
message), and from `mg_dvm_thread_costs`: its time in native methods and how
many (the outermost of nested ones, timed in `invoke_native`), its time
allocating for bytecode's own instructions and the objects it made
(`alloc_raw`), its time waiting to enter a monitor another thread held (timed
only when `mg_lock_try` fails), and its instructions executed (the
interpreter counts in a local and hands the count to the thread at each call
of a native method and each return to C). What passed since the mark before
is added to the part of the frame it was spent in. Nothing is logged per call
or fast frame; slow traversals have the bounded trace described below. The cost is:
- an addition per instruction;
- two readings of the clock per call of the shell's drawing;
- three native calls a frame;
- for native methods and allocations, almost nothing (see below).

**Slow-frame trace (always on).** In addition to the aggregate meter,
`slow frame:` identifies a traversal taking at least 50 ms by `run_ns` and
`id`, with monotonic nanosecond boundaries for layout, draw and completion.
It reports wall time and actual main-thread CPU time for each phase;
`cpu_available=0` means the host could not read that clock. Wait, monitor,
host-drawing and present deltas are overlapping counters, not extra phases
to add to wall/CPU time. Native and allocation cost estimates in the older
aggregate meter remain estimates.

The existing hot sampler retains at most eight Java stack snapshots for a
slow traversal, no more often than every 50 ms after its first 50 ms.
Only the sampled thread is briefly suspended, under a nonblocking attempt
at the VM lock; nothing is allocated or logged while it is suspended.
`slow frame stack:` carries the same frame identity, the sampled phase and
monotonic capture/resume times. Each snapshot holds at most 12 Java frames,
split into groups of four (`from`) to fit the core logger's line limit;
overlong class/method names have an explicit `...` suffix.
`probe_ms` is the sum of those suspension
windows and exposes the diagnostic perturbation; failed captures count as
`missed`. These are sampled Java stacks, not a continuous call trace or
native/GPU backtraces. A frame completing before a sample may have none.
At most two detailed slow-frame reports are queued per five seconds, with
a four-entry queue; later reports count omitted traversals in `suppressed`.
Formatting and logging run on the sampler, not the UI thread. The test
overlay displays only the numeric frame summary, never raw stack names.
`text_calls` counts the text-measurement bridge calls (`txMeasure`, `txMetrics`,
`txBounds`, `txBreak` and `txWidths`) made on the app thread during that
traversal. It is a call count, not time spent measuring text.
`slow frame sched:` follows with the same `run_ns`/`id` where the host counts
them per thread (Linux `getrusage(RUSAGE_THREAD)`): the app thread's voluntary
context switches (it blocked on I/O, a lock or a sleep), involuntary ones (it
was preempted), and its minor and major page faults during the traversal. They
explain wall time that is not CPU time, but are counts, not durations. The test
overlay appends them to the frame's line as `waits`, `preempted` and
`faults minor/major`.

`gfx: frame-probe v=1` breaks down a native `Gfx.frame` submission into
exclusive setup, end-record, preparation, snapshot, renderer-lock acquisition,
previous-renderer wait, validation, publication and inline-render phases.
Their sum is `total_ns=end_ns-start_ns`; `cpu_ok=0` marks an unavailable
thread CPU clock. `seq` is a native submission sequence, not the Java traversal
`id`. Correlate the monotonic `start_ns..end_ns` interval with `slow frame:`
rather than equating those counters. `prev_seq` identifies the preceding
renderer observed by this submission. Queued `end_ns` is the logical handoff
boundary immediately before releasing the renderer lock, not a timestamp
after returning to Java.

Optional `snapshot_lock_ns`, `snapshot_writer_ns` and `snapshot_settle_ns`
break down time nested within snapshot: acquiring its pool/node/bitmap locks,
waiting for bitmap writers, and `bm_settle` including its own synchronization
and readback. They are wall times, not GPU execution times. The three do not
cover all snapshot work and must not be added to the producer's total.
Older v1 records omit these fields. Measuring individual lock acquisitions
adds clock-read overhead proportional to visited nodes and bitmaps.

Associated `gfx: frame-render v=1` records identify the current or previous
renderer by `parent_seq`, `role` and its own `seq`. Replay and presentation
sum to renderer execution time; queued dispatch is the separate interval from
producer handoff to renderer start. A synchronous renderer has
`producer_end_ns=0` and is nested in the producer's `inline_ns`: do not add it
again. Presentation here is the
host callback, not proof of a physical display swap or GPU completion.
The last drain's logger interval and its intersection with dispatch are
reported separately, not as a cumulative history of logger delays.

A producer, renderer execution or dispatch interval of at least 50 ms
qualifies for the fixed 16-sample queue. `dropped` counts lost samples.
There is no per-frame formatted UI log. The overlay shows the producer's
largest exclusive phase, missing CPU-clock state, lost samples and associated
renderer timings; complete numeric records remain in the safe report.
The consumer emits at most one sample, up to three lines, per drain, after
clearing renderer busy state and releasing its lock. Producer output follows
associated renderer lines so it remains at the bottom of the clipped overlay.
A blocking sink can still delay the next renderer's dispatch; `log_overlap_ns`
exposes that intersection. Without a RenderThread, buffered probes require
the raw drain API to be called by an external background consumer; they are
never automatically logged by the UI.
`bitmap_bytes` measures unique pinned source storage, not bytes copied;
`outline_bytes` and `root_bytes` describe copied outline/root command data.
These probes do not time QML control updates, Qt scene-graph rendering or
the GPU directly. The graphics-native and ErrorLog host targets exercise
accounting and reporting; identifying device spikes still requires a new
device run with the instrumented runtime.

`gc interval:` uses the same monotonic clock for STW and both stops of an
alongside collection: request, beginning to suspend threads, completion of
suspension, completion of resume, and heap unlock. `request_ns` includes
lock/preparation time; threads stop and resume at different instants within
the reported boundaries. `stopped_ns..resumed_ns` is not the whole pause of
each individual thread. `resumed_ns..heap_unlocked_ns` can block allocation
but is not a world stop. Failed stops have `ok=0` and are still reported.
The intervals are logged after resuming, including a sweep still in progress
at a frame's end; correlate by timestamps, not log-line order or summed
five-second totals.

On a successful concurrent cycle without page write-watch, `gc barrier:` gives
the first stop's `request_ns`, both stop windows (suspend begin through resume),
the time from the second resume to heap unlock, the changed objects followed at
the second stop (`pending_objects`, of which `fresh_objects` were made while it
marked), and the alongside work: `precleaned_objects` changed objects followed
in `preclean_rounds` rounds taking `preclean_ms` before the second stop, and
`classes_alongside_ms`, the classes' statics and interned strings read and
followed while the app runs rather than at the first stop, and `dirty_classes`,
the classes the statics' barrier noted and the second stop read again, and
`marked_alongside_ms`, the time from the first stop's end to the second stop's
request (everything marked while the app runs). The last interval
is not a UI stop. When the sweep runs alongside the app, the line also carries
`sweep_alongside_ms` (the collector's threads sweeping while the app runs and
allocates), `sweep_end_locked_ms` (the heap locked again to publish the last
free lists and report) and `decommitted_blocks` (spare blocks returned to the
system after the heap lock was let go); the time to heap unlock is then only
the sweep's start. All three are 0 when the sweep ran under the heap lock.
`gc interval:` is retained in the numeric report only; the
overlay shows a one-line `GC stops` summary of `gc barrier:` (with `dirty
classes N`, `marked alongside N ms` and the heap locked after resume, swept
alongside and end locked times when the line carries them, `to stop N/N ms,
resume N/N ms`, `held without a signal N of N threads` and
`unchanged DVM stacks skipped N`).

Stopping the threads: `first_to_stop_ms`/`second_to_stop_ms` are each stop's
time from asking to the last thread stopped, `first_resume_ms`/`second_resume_ms`
from the first thread let go to the last one running, and
`threads_stopped`/`threads_held` the second stop's threads and how many of them
were held where they waited, with no signal. The collector asks every
thread first and then waits for each (a pipeline, not one thread's signal
round trip after another). A thread blocked on a contended monitor or in
`Object.wait` is in a safe region (`mg_dvm_gc_blocking`): it touches no heap
there, its registers are saved on its own stack above the region's mark, so the
collector takes it where it waits with one atomic exchange, no signal and no
wake-up, and scans its stack up to that mark. Such a thread that leaves its
wait while held waits on a futex until it is let go; a mark outside the
thread's current stack (an alternate stack) falls back to the signal. The
monitor waits use `mg_dvm_gc_blocking_frames_stable`: when the same wait region
is held at both stops, its DVM frame stack has not changed since the first
stop marked it, so the second stop skips that frame-stack scan. The C stack
and exact roots are still scanned. A new wait or a different region has a
different epoch and is scanned normally; bionic safe regions never use this
optimization. `dvm_stacks_skipped` in `gc barrier:` counts the second stop's
DVM frame stacks omitted this way. The
waits of the bionic layer are safe regions too (`mg_gblocking`) for a thread
the runtime knows (a Java thread, or a native one attached through JNI):
`mg_gwait` (pthread mutexes, conditions, semaphores, joins, `futex`, the
ALooper's wait), `mg_gsleep` (`nanosleep`, `usleep`), `sigsuspend` and the
descriptor waits (`poll`, `epoll_wait`, `select`, blocking sockets, pipes and
`eventfd`). A guest signal handler still runs outside the region. A descriptor
wait lets go of the I/O lock inside the region, so a thread held as it comes
out keeps no other thread from I/O. The logs'
`N threads stopped (M held where they waited)` counts them.
`gc-watch-test stops` (200 threads, 160 waiting on a monitor, 40 on a host
condition) went from 3.5 ms to stop, 7.4 ms paused and 3.3 ms to resume
(median, signals only) to 0.8, 2.0 and 0.8 ms; `gc-watch-test safe` checks
objects held only by the frames of threads waiting in `Object.wait`, in
`mg_gwait` and in a descriptor wait through 400 collections, including DVM
frame roots retained while the same monitor wait spans both stops.
When a stop takes over 10 ms, `gc: slow to stop:` names the last thread once
the world runs again (the overlay shows its times, not its name).

Sweep alongside the app: after the second stop nothing marks any more (the
barrier is off, nothing is made black), so the dead are fixed. The collector
takes the dead large objects off their list, notes the arenas and lets the
heap lock go. Each sweeping thread takes a block under the heap lock, clears
its dead from `inuse` and its marks, and outside the lock calls the dying
hooks, poisons the cells and chains them; the chain is put on the block's free
list the next time the lock is held, so the allocator, which gives out only
the free list and fresh cells, never sees a dead cell before then. A cell
given out from a block not swept yet is marked, so the sweep keeps it; blocks
made meanwhile are taken as swept. Threads that went over the allocation
budget still wait for the cycle's end. `tools\gc-watch-test.ps1` runs
`gc-watch-test sweep` (threads replacing and checking objects through 120
collections, poisoned on alternate rounds); without that mark it faults.

Preclean: a store's barrier notes its object after the store, behind a full
fence; preclean takes each note (atomic exchange, then a fence) before reading
the object, so a store racing it is noted again. A thread stopped between its
store and the note has the slot in `gc_slot`, read at the second stop. Objects
made while marking are filled by the runtime without the barrier and are only
followed at the second stop; strings, primitive arrays and objects of classes
with no reference fields are not noted (`fresh_objects` counts the others),
there being nothing in them to follow. Large objects (over 2 KB, outside the
blocks) are noted by the barrier like small ones, so the second stop follows
only the noted ones rather than every marked large object again.
The second stop's noted objects are shared by the collector's threads (the
large objects one part, then an arena each), each marking on from what it
followed; the `changed objects` time of `gc: alongside the app` then includes
what they reach (its `what they reach` is about 0), as with written pages.
`MEGLER_GC_VERIFY_LARGE=1` (tests) reads every marked large object after that
second mark and says `gc: large verified: N missed`; `tools\gc-watch-test.ps1`
moves an old object into a large array once the collector has followed it and
clears its old slot, and without the array's note it is freed. The first stop no longer reads the classes or
interned strings: they are read in small parts under the runtime lock while the
app runs. A reference stored into a class's statics while the barrier is on
(sput-object in the interpreter and compiled code, the runtime's, JNI's and
reflection's stores, class initialisation, a class linked or its `Class` object
made) notes the class once; the second stop reads only the noted classes
again, and the class a stopped thread was storing into (`gc_class`), instead
of every class's statics. `MEGLER_GC_VERIFY_STATICS=1` (tests) reads all of
them after that second mark and says `gc: statics verified: N missed`.
`tools\gc-watch-test.ps1` moves an old object into a static after its class
was read and before the collector reaches it otherwise, by the runtime's store
and by compiled and interpreted sput-object; without the class's note it is
freed. A
string interned meanwhile is marked as it is put in, and
when the strings' table grew meanwhile the second stop reads it again.

On successful STW collections, `gc breakdown:` carries that same
`request_ns`, the runtime's numeric collector thread ID (local to that run)
and whether it was designated as the main thread. `main=0` can also mean
that main-thread registration has not yet happened. `root_wall_sum_ms` and `root_cpu_sum_ms` sum
worker time scanning class and interned-string roots; `graph_wall_sum_ms` and
`graph_cpu_sum_ms` sum worker time in shared graph-follow rounds and
single-threaded drains. The segment counts count intervals, not distinct
workers. Graph CPU includes coordination work inside those rounds. Workers
may start following while others still scan roots: these
worker sums overlap each other, may exceed elapsed pause time, and are not
additive pause phases. Graph wall time includes idle/scheduling time and
coordination; `wait_available=0` means actual worker wait time is not measured,
and wall minus CPU is not a precise wait counter. `cpu_available=0` means at
least one worker clock failed or could not be distinguished from zero; CPU
sums then are partial and must not be interpreted as totals. `other_roots_ms`
is elapsed time on the remaining exact roots, and `stacks_ms` elapsed time
scanning conservative stacks, not the graphs reached from them. Overflow
heap rescans, reference processing, stop/resume and sweep are not covered by
the graph worker sums. The clocks are read at worker-round boundaries, not
per object, and the line is formatted after the world resumes. Alongside
collections have no breakdown; unavailable data is not reported as zero.
The test overlay shows numeric worker sums only.

Neither this trace nor QSG swap counts measure GPU
execution or input-to-display latency. Between-frame input/messages and
idle periods are excluded from the slow-traversal trigger.
The host regression fixture is `tools/slow-frame-trace-test.ps1 -Output <new-directory>`;
it exercises real suspended Java/native stacks, GC boundaries and bounded reporting
without building or installing an application package.

**Native methods and allocations are not timed on every call.** At first they
were, each with two readings of `mg_time_monotonic_ns`, and that made the meter
expensive:
- On the PC two readings were over half of a call of `String.charAt` (64 ns,
  of which QueryPerformanceCounter took 57% by the benchmark's sampling
  profile).
- On the phone each reading also does three 64-bit divisions, which 32-bit
  ARM does in a library routine.

Now:
- The times are kept in the host's raw ticks (`mg_time_ticks`, no arithmetic;
  `mg_ticks_ns` converts when `mg_dvm_thread_costs` is read).
- Each native method's first 64 calls are timed, and every 64th after that.
  A method whose average stays under 4 µs has its other calls counted at that
  average. A longer one (drawing, files, the network) is timed every time.
- One allocation in 32 is timed and counts for 32. A collection that runs
  inside an allocation is timed whole.

Benchmark, x64 and then qemu, ns a turn: `String.charAt` 64.2 to 25.8 and
712 to 411; `String.equals` 2888 to 1114 and 28195 to 14966; a small object
97.8 to 68.8 and 1277 to 1236; `System.arraycopy` 62.9 to 30.3 and 726 to
467.

What each figure is, all in milliseconds per frame except where said:

- **frames**: the time the line covers; frames drawn (that presented
  something), and of how many when some drew nothing.
- **of work each on average**: the main thread's busy time per frame (not
  waiting), input and messages between frames included; **the longest
  frame**: from its layout to its end, the time between frames not included
  (so in a line of one frame with much input before it the average can be
  the larger).
- **Java**: that busy time less `present`, in its three parts: **input and
  messages** (between frames: the main loop, input, the app's messages and
  timers), **measure and layout**, **draw traversal**; and **of it in the
  shell's drawing**, the calls of `megler_gfx_host` made in any of the three;
  **in other native methods** (libcore's, the framework's own, an app's JNI:
  the natives' time less the shell's drawing, `present` and the waits, all of
  which happen inside natives) with how many native calls a frame;
  **allocating** (bytecode's own `new-instance`, `new-array` and the like;
  allocation inside a native is the native's) with how many objects a frame,
  made anywhere; **waiting for monitors** another thread held; and
  **interpreting**, the rest: bytecode, calls and returns, resolution, the
  interpreter's own work.
- **present**: handing the picture to the shell (`present_pixels`).
- **idle**: the share of the line's time the main thread spent waiting.
- **at N M instructions/s**: the main thread's instructions over its
  interpreting time, the interpreter's own pace; and then the instructions
  every thread executed in the time.
- **heap**: the runtime's objects -- every object made, since nothing is
  collected (and how much of it was made in the time the line covers) -- and
  the bitmaps' memory now; and the process's own use where the host knows it
  (the phone does, a test program does not).
- **redrawn**: the share of the screen drawn per frame drawn. Each window
  draws only its dirty region (below, "Drawing only what changed"); a frame
  that adds, removes, moves or resizes a window draws the whole screen.

What the demos run says. Under qemu the shell's drawing is the test program's
stand-in, in C, emulated: 62 of 78 ms, which says nothing about Direct2D on the
phone; the phone's own lines will. The interpreter's 14 to 17 million
instructions a second under qemu is qemu's figure. Once a list is on the
screen measure and layout costs almost nothing (0.1 ms a frame in the windows
after the first), and the draw traversal's own Java is 1 to 2 ms. The figures
are exact for the main thread at the marks; a thread in a long stretch of
bytecode without a native call is behind in "on all threads" until it
makes one. A read that blocks inside a native counts as that native's time.

What the phone said first (0.1.0.136, Apktool M, three and a half minutes):
measure and layout 30 to 150 ms a frame, the shell's drawing only 10 to 17,
present 2, never idle, and an interpreter pace of 5 to 8 M instructions/s
against 52 at the start -- so most of the main thread's time was not
bytecode, and the line then could not say what it was. The layout was a loop
in the framework's lists (`AbsListView`, in the overlay's list). The
breakdown into other natives, allocation, monitors and interpreting was added
after it so that the next log says where the rest goes. Under qemu with the
old lists, profiled (`MG_JAVA_PROFILE=after:3`): native methods other than
drawing and waiting were small (`String.charAt` 2.4 million calls, half a
second in all; listing directories 0.3 s); a fifth of all instructions were
`String.format` for each row's size text, which the loop asked for again in
every frame.

`mg_tests --java demos` checks that the meter's lines are there with the whole
run's last, that the run drew at least ten frames, and that the share is
under 100%. (The test apps' frames are checked against the screen drawn
whole, which draws every partial frame twice; the demos run's times are
inflated by that.)

### Drawing only what changed (the test apps under qemu-arm)

Each window keeps the rectangle its views asked to have drawn again, and a
frame draws only the union of the windows' rectangles, as Android's software
rendering does.
- `View.invalidate()`, `invalidate(Rect)`, `invalidate(l, t, r, b)`,
  `invalidateDrawable` and the moves and transforms that invalidate the
  parent pass a rectangle up (`View.meglerDirty`, in the overlay's `View`).
  It goes through each view's transform, position and its parent's
  scrolling, and is clipped where a parent clips its children. A rectangle
  clipped away asks for nothing, and so does a view that is not visible. A
  view with an `Animation` on the way asks for the whole window.
- `megler.ViewRoot` (overlaid) keeps it per window (`mDirty`). `drawAll` clips
  the screen's canvas to the union, clears it there and draws every window
  through the clip. `View.drawFromParent` skips a child that lies wholly
  outside it.
- It tells the shell the rectangle (`Native.presentRect`, then
  `megler_window_host.present_pixels_part`, an optional call added to
  `megler.h`; a shell without it is handed the picture by `present_pixels` as
  before).
- A frame in which nothing visible changed draws and presents nothing.
- The whole screen is drawn when a window is added, removed, moved or
  resized, when a window is invalidated without a rectangle, and at the
  first frame.

The test apps check it two ways:
- The test program's `present_pixels_part` copies only the rectangle, as a
  shell that keeps its last picture would, and counts pixels that changed
  outside it. That must be none: the clip held.
- `mg_java_check_partial` has every partial frame drawn again whole into a
  second bitmap (`ViewRoot.checkPart`), and compared outside the part
  (`Gfx.bmDiffer`, a native added by `megler/Gfx.java.members`). A difference
  is a line, "a frame drawn in part missed N pixels", and there must be
  none: the dirty region missed nothing.
- The focused text field is left out of that comparison. It blinks its
  cursor by the clock on a timer of its own, so drawn again a moment later
  it can be in the other phase. Inside the part both are drawn, and they
  differ only where drawing depends on the time (an overscroll glow).

The check's first runs found exactly those time-dependent differences, and
nothing else. demos: 85 pictures, 72 of them partial, redrawn 53% of the
screen a frame over the run. hello: 37 pictures, 36 partial, 16%.

Apktool M under qemu after its licence, with the old lists fixed: before,
16 frames every 5 s at 306 ms each and idle 12%, the whole screen each time.
That was a running `AnimationDrawable` in its closed drawer, off the screen.
After: 8 frames every 5.6 s at 16 ms each, idle 97%, redrawn 3% of the
screen a frame.

### What the nodes changed (package 663)

The views' rectangles are not enough for Compose. Its view
(`AndroidComposeView`) invalidates itself whole for a change of any of its
graphics layers, and Spotify drew a third of the screen again in every frame
for its progress bar. Android's renderer finds its damage node by node
(HWUI's `DamageAccumulator`). The frame walk does the same
(`core/src/drivers/mg_java_gfx.c`, `G_damage`; `megler.Gfx.damage`):
- `drawAll` records every window whole, by reference to the views' lists.
  Once the nodes have the frame's properties, it walks what the frame draws,
  with the matrix and clip each node is drawn with.
- Each node keeps where the walk last found it. A node moved, changed in its
  properties (`rnSet` counts real changes in `ver`) or new damages where it
  was and where it is. A View's node does too: a ListView's rows are moved
  by `offsetTopAndBottom`, which says only where a row now is.
- A node whose list is another is compared call by call. Each side keeps its
  own matrices and clips. A call that differs, or is drawn elsewhere, damages
  where it drew and where it draws. A list of another shape, or with more
  than 24 calls changed, damages the whole node. `rnEnd` keeps the old list
  when the new one is the same, bytes and all (a bitmap's call carries the
  bitmap's version).
- What changed in a View's own list is the View's to say, by its rectangles.
  But a View invalidated whole (`invalidate()`, a rectangle round all of it,
  `invalidateDrawable`) leaves that to the walk (`View.meglerDefer`,
  `Gfx.rnDefer`).
- The render thread clips the frame to the part and clears it there. It
  leaves out a node drawn once in the frame whose box, as the walk found it,
  is nowhere in the part.

A scene screen (`Bitmap.meglerIsSceneOnly`, the GPU scene host) is drawn whole
in every frame and its render pass does not cull by the walk's boxes, so
`drawAll` skips the walk there: it measured text bounds on the main thread
for nothing, and Bandcamp lost 60-85 ms of a frame in it (`Gfx.damage` in the
slow-frame stacks).

The flag `no-node-damage` draws the views' rectangles alone, as before. The
log says every 5 s what the walk found (`gfx: the frame walk`) and how many
nodes the render thread left out. The natives' test `test_walk` checks the
rectangles of each kind of change, and that every frame drawn in part by
them equals the frame drawn whole. The hello app's `Layers` is a view drawn
as Compose's is: its frames drawn in part must miss nothing and must not
reach its own unchanged drawing.

### Frame-path allocation reductions (Aurora, host checks)

The framework removes avoidable Java garbage without changing GC thresholds:
`Choreographer` reuses up to 64 typed callback records (cleared on dispatch,
cancellation and failure), rather than allocating `Object[]` and boxing the
deadline on every post. Vsync snapshots retain independent objects but use
primitive fields instead of maps. `ViewGroup.dispatchDraw` reuses per-group
child snapshots and primitive order buffers, with stable Z ordering, a separate
snapshot for reentrant drawing and cleared view references after each pass.
`MotionEvent.addBatch` saves history directly without temporary coordinate
arrays; `split` no longer clones every pointer before selecting a subset.
`StaticLayout` passes a plain String's start/end range to the existing text
break JNI method instead of copying the remaining paragraph for each line.
Styled text measurement and tab handling remain on their existing paths.
`SpannableStringInternal.getSpans` counts matches and fills its typed result
directly, retaining priority and insertion ordering without temporary lists.
An empty query allocates only its empty result array. `StaticLayout.breakLine`
does not separately query replacement spans: they are metric-affecting spans.
In an isolated OpenJDK 21 check with escape analysis disabled, an empty span
query allocated 64 B before and 16 B after; shaped-layout timing varied between
runs. This is not a measurement of device layout latency.

The Qt text host reuses one `QFontMetricsF` for the prefix measurements within
each `text_break` or `text_widths` call. Prefix shaping and rounding remain
unchanged; word breaking reuses matching prefix widths already measured for
grapheme boundaries during the same call, and measures other prefixes normally.
No metrics or widths are cached across calls. A Qt 5.15 host check
with a substitute theme measured the same text-break fixture at about
1.06 ms before and 0.83 ms after the prefix reuse. This is not a device measurement.

Isolated checks on OpenJDK 21, with escape analysis disabled, compare the current
sources against `HEAD`. These are host allocation measurements, not device
frame-rate or GC-pause measurements:

| Operation, after warm-up | Before | After |
|---|---:|---:|
| Frame callback post + dispatch | 56 B | 0 B |
| Vsync callback post + dispatch | 656 B | 96 B |
| Each of the three one-pointer batch overloads | 48 B | 0 B |
| Split two pointers to one | 360 B | 240 B |
| Draw a group with 80 children, no Z | 672 B/frame | 0 B/frame |
| Draw a group with 80 children, mixed Z | 1328 B/frame | 0 B/frame |
| Break a line from a 4096-character plain paragraph, starting at 64 | 4072 B/line | <1 B/line |

`SpannableStringInternal.toString` retains one lazily created text snapshot per
instance, rather than copying the whole character array on every styled-prefix
measurement. `SpannableStringBuilder.replace` invalidates it before and after
writing, including reentrant conversion and failed edits. Span and paint changes
still affect measurement directly; no widths or layouts are cached. This retains
one String until the next edit or the containing object's release. Live
`ReplacementTransformationMethod` wrappers are not cached by this change.
`tools\text-snapshot-test.ps1 -Jdk <JDK> -FrameworkClasses <classes>
-Output <new-directory>` checks edits, watchers, spans and shaped layouts;
`-Baseline` measures the corresponding sources from `HEAD`. Its host AWT shaping
fixture is not the Aurora device font. Reduced allocations do not establish a
stable layout-time or device frame-rate improvement.

`Layout.drawText` does not premeasure an unspanned line when its original
alignment is normal or left: `lineX` does not use that width. Drawing still
shapes the text normally; other alignments and original Spanned text retain
their measurement path. No widths or rendered text are cached.
`tools\text-draw-measurement-test.ps1 -Jdk <JDK> -FrameworkClasses <classes>
-Output <new-directory>` checks drawing positions, live text edits, clipping,
ellipsis and styled text with host AWT shaping. Pass
`-BaselineLayout <preserved-Layout.java>` for a before comparison. The fixture
removes one extra shaping measurement per plain left-aligned line, not the
shaping required to draw it. This does not establish a device frame-rate gain.

`ResTable.StringPool` decodes UTF-8 directly from an array-backed buffer, respecting
its slice offset and limit. Direct and read-only buffers retain their previous
path, including memory-mapped APK resources. Keep decoding in its separate
helper: putting both paths directly in `get` caused a direct-buffer regression
in the host A/B fixture, which disappeared after extraction. This does not
establish a DVM timing result. The isolated check
`tools\resource-string-pool-test.ps1 -Jdk <JDK> -FrameworkClasses <classes>
-Output <new-directory>` covers heap, sliced, direct and read-only inputs,
malformed UTF-8, cache reuse and truncated buffers. Pass `-Baseline <ResTable.java>`
to compare a preserved source snapshot.

`ResTable.find` reuses the matching configurations for each resource type and
device configuration, preserving their order and selecting an entry normally.
Weak configuration keys avoid retaining discarded configurations; a split merge
rebuilds the matching list. It also keeps the entry chosen for each entry
number under the same type, device configuration, configuration count and type
name, including the absence of one, and returns a copy so callers cannot alter
the kept entry. A split merge or a renamed type discards those choices. The
choices are read and written under the type's lock: the DVM gives volatile and
final fields no memory barriers, while its monitors use the host mutex, so
another thread never sees a kept entry before its fields. A type with a single
configuration is chosen directly without the lock.
`ResourcesImpl` keeps its configuration object when an update leaves the
configuration unchanged, so these choices survive repeated identical updates.
The first reuse logs `ACL resources: entry choice cache hit`, shown in the test
overlay. The same host test compares resource selection with
the previous scan across configurations, offset encodings and split merges; its
optional `-Apk <paths>` also compares first and repeated selections from real
resource tables.
Host timings of configuration selection do not establish device frame-time gains.

`BitmapFactory.decodeStream` uses `InputStream.available()` only after reading
a full initial 16 KiB block, as an advisory initial buffer capacity capped at
64 KiB. Reads, not the hint, still determine EOF. Zero or negative hints retain
the previous growth path; unsupported or failed size estimates are logged and
do not abort decoding. An overestimate can reserve unnecessary space within
that cap. `tools\bitmap-stream-test.ps1 -Jdk <JDK> -FrameworkClasses <classes>
-Output <new-directory>` checks partial reads, size boundaries, misleading or
failed hints, read failures, decoded bytes and stream ownership. Pass
`-Baseline <BitmapFactory.java>` for a preserved source comparison. The host
decoder is a stub: allocation reductions with a useful hint do not establish
that real Glide streams provide one, or that device decoding or frames improve.

Run `tools\frame-allocations-test.ps1 -Jdk <JDK> -Output <new-directory>`.
`tools\viewgroup-allocations-test.ps1` and `tools\text-allocations-test.ps1`
also require `-FrameworkClasses <compiled-framework-classes>`. All three accept
`-Baseline` to measure sources from `HEAD` without enforcing the new budgets.
The fixtures cover callback ordering, cancellation, exceptions and retained
vsync data; motion coordinates/history and split ownership; drawing order,
tree mutation, reentrant drawing and cleared snapshots; and bounded text ranges.
Native painting and real Handler message allocation are intentionally excluded.
The one-time `frame allocations:` log line identifies these active paths.
No APK-specific logic, feature switches, RPM build or deployment is involved.
Reaching 48 fps and shortening the observed device GC pauses remain unverified.
Merely increasing the allocation budget postpones collection; it does not fix
the long mark/sweep pause.

### Bitmap canvas submission (Aurora, host checks)

`bm_flush` and sibling-canvas submission in `cv_changes` clear pending canvas
work after calling the host's flush, even when an older scene pins the bitmap.
Opening another canvas without drawing must not submit the same work again.
This does not mark the bitmap's CPU pixels current: `gpu_dirty`, readback and
copy-on-write snapshot ownership remain separate, and a new draw marks work
pending again. The core target `android_compatibility_layer_gfx_native_test`
checks the pinned snapshot, repeated canvas creation and subsequent writes.
Host flush counts establish redundant submissions, not their cost on the device.

Typed native scenes apply `SRC_IN` and `SRC_ATOP` bitmap color filters to GPU
snapshots in the Qt Quick texture shader, retaining premultiplied alpha and
scene clipping. Other bitmap filter modes and filtered snapshots in the legacy
scene path are omitted with diagnostics rather than read back for filtering.
The scene wire protocol is version 4; sender and receiver must match. Host GLES
checks do not establish correctness or performance on an Aurora device.

Full CPU replacement in `bmEraseMemory` and the CPU fallback of `bmErase`
reserves the writer and preserves pending scene snapshots before flushing prior
drawing. It then replaces the pixels without reading the discarded GPU image
back to the CPU, and notifies the host of the CPU change. Partial writes and
pixel reads still materialize the GPU image. The same native target checks
clear and premultiplied fills, clipped canvases, failing readback, pending
snapshots and legacy hosts that write pixels during flush. The required flush
remains; this does not establish that GPU synchronization or the observed
`Gfx.frame` device spike has been eliminated.

### Concurrent collection without page write-watch

The protection-based POSIX write-watch experiment has been removed. POSIX
`mg_mem_alloc_watched` reports unsupported, and `mg_mem_written_pages` returns
`-1` without changing page protections. Aurora uses the existing conservative
GC path rather than protecting Java heap pages or recovering their write faults.
Where page write-watch is unavailable, concurrent marking uses a software
reference barrier: reference stores and allocations record the changed objects
for the second stop. It does not make heap pages read-only. Windows retains its
kernel write watch and original reset ordering.

The related fault probes, test application, watch registry, native-buffer
pinning and stopped-reset workaround are no longer part of the checkout.
Read-only crash diagnostics and the independent Java allocation optimizations
remain; neither installs a write-fault recovery path.

`tools\posix-gc-fallback-test.c` checks the unsupported-watch contract and
ordinary cross-page writes without deliberate faults. Link the POSIX host
with `-Wl,--wrap=mprotect` for this test: watch queries must not change protection.
The existing `tools\gc-watch-test.ps1 -Output <new-directory>` remains a generic
collector regression suite for references, finalization, JNI roots, native
reference mutation and allocator reuse. Its explicitly requested concurrent
collections exercise the software reference barrier on POSIX, not a page write
watch. No device probes or deployment are needed for these host checks.

### Measured, not tests

- **`invoke-polymorphic` is not needed yet.** `python tools/dexasm.py dump
  --code <file> | grep -c invoke-polymorphic` gives 25 for `core-oj.dex` and 0
  for the other five; all 25 are in `java.lang.invoke.Transformers$*` and
  `MethodHandle`, and there is no `invoke-custom`, `const-method-handle` or
  `const-method-type` in any of the six. Android 9's `java.util.concurrent`
  uses `sun.misc.Unsafe`, not `VarHandle`. So the instruction is still
  refused, and only code that uses method handles itself would meet that.
- **The DEX files the assembler writes are accepted by Android's own tool**:
  `dexdump -d` of build-tools 29.0.3 reads the fixture files and the built-in
  `java.lang` without complaint (tried by hand).
- The interpreter's speed: see "The interpreter's benchmark" below.

### The interpreter's benchmark

`core/tests/mg_dvm_bench.c` times the methods of `bench.Bench`
(`core/tests/dvm/bench/src/bench/Bench.java`, compiled by javac and d8 into
`bench.dex` by `tools/dvm-bench-fixture.sh` and kept in the repository like
`d8t.dex`). Each method does one kind of work `n` times: arithmetic, fields,
the four kinds of invoke, arrays, the hot methods of `String`, `StringBuilder`,
`HashMap`, `ArrayList`'s iterator, allocation, monitors, exceptions, `Math`,
`System.arraycopy`, boxing, `getClass` and casts. Each item gets an `n` that
makes it last about as long as asked. For each, the table gives nanoseconds a
turn, instructions a turn (`mg_dvm_thread_costs`), and millions of
instructions a second over all its time, native methods and allocation
included. It needs libcore. It is printed, never checked:

- `tools/dvm-bench.sh [win|arm|both] [ms]`: the test program built for x64
  with `/O2`, as the app is built (the interpreter's own speed, and the
  steadiest number), and the ARM test program under qemu-arm. 300 ms an item.
- The libcore tests run it too, 40 ms an item. The phone's Self-test prints
  the phone's own table, with the collector set as an app has it.
- Each item is timed as the best of three runs: other work on the machine
  only ever adds time.
- **Where the interpreter's loop falls in the program moves its speed by
  half.** With nothing in the interpreter changed, a change elsewhere took
  the arithmetic item from 8.4 to 14 ns on x64. Other code before the loop
  had shifted its alignment, so that its dispatch now straddled a 64-byte
  fetch window. The benchmark's build therefore puts the interpreter
  (`mg_dvm_interpret`, not static for this reason) first in the program's
  code with link `/ORDER` (`MEGLER_TESTS_ORDER`). Every build then
  measures it at the same place, and a change is measured, not where the
  loop happened to fall. That place happens to be a slow one (13.7 ns). The
  phone's package does not do this yet, so its speed can move from one build
  to the next for no reason in the code.
- `tools/dvm-bench.sh profile <item> [function]` shows where one item's time
  goes. A second thread samples where the running one is, about every 20 µs
  (`MG_BENCH_PROFILE`). `tools/dvm-profile.py` names the functions from the
  linker map and shows the hottest instructions of one of them.
- The real workload is an app's start under the Java test harness. After the
  first settle, `mg_tests --java` says "the start: N M instructions on all
  threads, S s to the last picture before the app rested".

Before the round that speeds the interpreter up (x64 `/O2` on a Ryzen 7
7800X3D; qemu-arm with gcc `-O1`), in ns a turn:

| item | insns | x64 | qemu |
| --- | ---: | ---: | ---: |
| int arithmetic | 7 | 8.6 | 136 |
| long and double arithmetic | 13 | 17.2 | 312 |
| iget and iput | 10 | 15.7 | 236 |
| sget and sput | 6 | 7.8 | 122 |
| invoke-static | 7 | 17.1 | 268 |
| invoke-virtual | 8 | 18.6 | 293 |
| invoke-virtual, final | 10 | 22.8 | 339 |
| invoke-interface | 9 | 21.4 | 316 |
| invoke-interface, two classes | 11.5 | 25.3 | 373 |
| aget and aput | 11 | 14.3 | 229 |
| String.charAt and length | 8 | 64.2 | 712 |
| String.equals, 23 characters | 262 | 2888 | 28195 |
| String.hashCode, kept | 16 | 41.0 | 605 |
| String.indexOf | 4 | 4.9 | 80 |
| StringBuilder, 3 appends | 276 | 1131 | 15130 |
| HashMap.get | 89 | 322 | 4495 |
| ArrayList iterator | 34 | 88.9 | 1165 |
| a small object made | 13 | 97.8 | 1277 |
| an int[16] made | 7 | 68.5 | 893 |
| synchronized block | 7 | 15.5 | 1118 |
| synchronized method | 10 | 29.2 | 1380 |
| exception made, thrown, caught | 38 | 435 | 7254 |
| exception thrown and caught | 6 | 16.1 | 243 |
| Math.min, max, abs | 23 | 51.5 | 862 |
| System.arraycopy, 16 ints | 6 | 62.9 | 726 |
| Integer.valueOf, intValue | 23 | 127 | 1772 |
| getClass, instance-of, check-cast | 20 | 53.9 | 814 |
| in all, M instructions a second | | 399 | 25.1 |

Starts under qemu: hello 4.7 M instructions in 0.64 s, demos 5.4 M in 0.74 s,
Apktool M 501 M in 26.2 s (to its splash screen at rest, its own threads
working on).

## Design

### Classes

A DEX file is used where it lies in memory; nothing is copied out of it but
what linking makes. Adding a file only notes which classes it defines (first
definition wins, as on Android's class path). A class is **linked** the first
time something needs it: its superclass and interfaces first, its instance fields
given slots after the superclass's, its methods read, its vtable made from the
superclass's with overrides in place (a package-private method only overrides
within its package). Names and signatures are interned, so that comparing two is
comparing two pointers.

What an index in bytecode names -- a type, a method, a field, a string -- is
resolved when an instruction first uses it and remembered per DEX file, so the
second execution of an instruction costs one array read. Fields are found by name
*and type*: obfuscators give fields of different types the same name.

There is one name space and one class path: two classes of one name cannot be,
and no class is loaded *through* a loader. Class loaders exist all the same, as
libcore's own objects, because apps hold and ask them:

- The system's classes (libcore, the framework) have a null `classLoader`
  field, which libcore reads as its `BootClassLoader`.
- An app's classes name the app's loader: the framework makes a real
  `PathClassLoader` over the APK and hands it to the runtime
  (`mg_dvm_set_app_loader`), which writes it into the `Class` object of every
  class of the DEX files added after `mg_dvm_app_follows`.
- `dalvik.system.DexFile`, through which a loader reaches the runtime, is
  answered: opening a file the app was started with reads nothing again;
  opening any other (a second DEX file an app unpacked) adds its classes to
  the one path; a class asked of a file by name is the class of that name
  wherever it came from, and null when there is none, so that the loader
  throws its own `ClassNotFoundException`.
- The loader finds the APK's other files itself (`getResourceAsStream`),
  since the APK is readable at the path the app knows it by,
  `/data/app/<package>-1/<file>`.

### Objects

An object is one allocation: the JNI layer's `mg_jobj`, then three words of the
interpreter's (its class, its monitor, its size), then its contents -- instance
fields as 8-byte slots, or an array's elements, or a string's fields and then
its UTF-16.

So **a pointer to an object is an `mg_jobj *` as native code and the JNI layer
already know it**: `kind` says what it is, `u.arr.data`/`u.arr.len` are an
array's elements (pointing into the same allocation), `u.oarr.v` an object
array's, `u.str.u16`/`len16` a string's text, and for a Class object `kind` is
`MG_J_CLASS`. `permanent` is set, so the JNI layer's reference counts leave these
objects alone, and `dvm` says the runtime made it. A string's `u.str.utf8` is
NULL until someone asks for it, since Java works in UTF-16.

The choice was between this and an object of the interpreter's own that the JNI
layer would wrap. Being the same object means no table between the two worlds, no
second identity for anything, and that everything already written against
`mg_jobj` -- `GetArrayLength`, `GetStringUTFChars`, the drivers' own reads --
goes on working on objects bytecode made. Its cost is the header: 48 bytes on the
phone (36 of them `mg_jobj`), 88 on a 64-bit PC, where Android's own is 8.

Slots are 8 bytes whatever the field's type. An `int` field wastes four; in
return a long or a double needs nothing special, and a field's place is the
header plus its slot number times eight for every type, which is what
`Unsafe.objectFieldOffset` hands libcore.

### Registers and frames

A register is one machine word (`mg_dvm_reg`, a `uintptr_t`): 32 bits on the
phone, 64 on a PC. An int, a float's bits and the small types sit in the low 32
bits with the rest zero; a reference is the pointer; **a long or a double is in
two registers, low half first, on both hosts**. On the phone that is Dalvik's own
frame layout and costs nothing. On a 64-bit host each half sits in a word twice
its size, which wastes room and means the PC's tests take the same path through
every wide instruction as the phone will. (A 64-bit word per register, with a
whole long in the first of its pair, would double every frame on a 32-bit
host.) The comment at `mg_dvm_reg` in `mg_dvm_internal.h` is
the authority.

Frames are not C frames. Each thread has a stack of its own (196,608 registers:
768 KB on the phone), and a call from bytecode to bytecode pushes a frame there
and carries on in the same C function; a return pops it. So Java recursion costs
words of that stack and none of the host's, a `StackOverflowError` is an ordinary
bounds check, and a thread that runs Java needs no more host stack than any
other. An interpreter that recurses in C needs thread stacks of 32, 64 or
256 MB for it, which a 2 GB address space could not afford.

C stands between two pieces of bytecode only where it must: a native method that
calls back, a static initialiser, the constructor of an exception the interpreter
throws. That is real recursion; it is bounded at 200 deep and by the host
stack's low end. A native method has a frame of its own on the thread's stack
(it is what a stack trace shows of it, and what `VMStack.getStackClass2` counts
from).

### Calls

`invoke-virtual` goes through the vtable of the object's class.
`invoke-interface`, and a virtual call of a method the named class only inherits
from an interface, look the method up by name on the object's class and remember
the answer in a small table on that class (one word an entry, checked by name
and signature when read, so it needs no lock). `invoke-super` takes the vtable of
the class above the caller's, or the interface's own method for
`Interface.super.m()`. `invoke-static` initialises the class first.

Arguments are copied register to register: the callee's last `ins` registers get
the caller's argument registers as they are, which is how the format means it.
Values become `mg_jvalue` only at the boundary with C.

`new String(...)` is done as ART does it: a string's length is fixed when it is
made, so the constructor's result replaces the object `new-instance` made in
every register that holds it. On libcore the constructor called is not
`String.<init>` (which only throws there) but the `StringFactory.newStringFrom...`
method of the same parameters.

### The loop, and the watched loop

The interpreter's loop is compiled twice from one source
(`mg_dvm_interp_loop.h`, included twice by `mg_dvm_interp.c`):

- `mg_dvm_interpret` runs code.
- `mg_dvm_interpret_watched` also does, for every instruction, what is asked
  while anything watches them (`slow_step`: the trace at level 3, the step
  limit, the profile).

The plain loop does not look at `g_dvm.slow` for each instruction. It looks
only where code can go on forever: at a jump back and at a call
(`SAFEPOINT`). When what it finds there differs from what it runs as, it
hands the frame on top to the other loop. `interpret` then runs the other loop
from that frame's pc until the frame entered from C returns or throws. Nothing
is in flight at those places: no call's result is waiting for its
`move-result`, and no exception for its `move-exception`. So a profile switched
on while the app runs (`MG_JAVA_PROFILE=after:N`) starts at the main loop's
next jump back.

`slow_step` itself is out of line, so the loop's head is only the fetch, the
count of instructions executed (for the meter) and the switch:
- MSVC for ARM (`tools/dvm-arm-disasm.sh`) makes it six instructions: add,
  ldrh, adds, str, uxtb, tbh.
- Before, it was eleven: it also had movw and movt of `g_dvm`, the load of
  `slow`, cbz, and a second store.

Benchmark on x64, interpreter at the same place, ns a turn:

| item | before both | `slow_step` out of line | then the two loops |
| --- | ---: | ---: | ---: |
| int arithmetic | 13.1 | 10.3 | 7.7 |
| iget and iput | 22.7 | 18.0 | 14.5 |
| aget and aput | 23.3 | 19.5 | 13.9 |
| `HashMap.get` | 307 | 256 | 242 |

### Calls done in place: intrinsics

On libcore, some of the library's methods are done by the interpreter itself
where an invoke names them, with no frame and no native call. Android's own
runtime does the same with these methods (its intrinsics).
`mg_dvm_intrinsics_start` marks them (`mg_dvm_method.intrinsic`) once libcore's
classes are there:

- `String.charAt`, a native call each time;
- `String.length` and `isEmpty`: a call that reads a field the runtime owns
  (`count`);
- `String.equals`: a loop of `charAt` calls in libcore;
- `String.hashCode`: the same loop, once; the result is kept in the string's
  `hash` field, as libcore keeps it;
- `System.arraycopy`;
- `Math.min`, `max` and `abs` of `int` and `long`, and `Math.sqrt`;
- `Object.getClass`;
- `Thread.currentThread`;
- `libcore.io.Memory`'s reads and writes of memory by its address (`peekByte`,
  `peekShortNative`, `peekIntNative`, `peekLongNative`, `peekByteArray` and the
  `poke` methods that match them): native calls of libjavacore's, each through
  the JNI layer, and what a direct `ByteBuffer`'s `get` and `put` come down to.
  `Resources` reads an app's `resources.arsc` through one ("Resources read
  where they lie", in "What a run costs");
- `Float.floatToRawIntBits` and `intBitsToFloat`, `Double.doubleToRawLongBits`
  and `longBitsToDouble`: native calls too, and `Math.round` calls the first
  for every float it rounds.

**An intrinsic only does the ordinary case.** For anything else it declines,
and the method is called as before:
- an index out of range;
- a null;
- arrays of two kinds, or references whose element types might not fit;
- a class whose `Class` object or a thread whose `Thread` is not made yet.

So every exception is still the method's own, thrown from its own frame. While
every instruction is watched (the trace at level 3, a step limit, the profile),
nothing is done in place.

`bench.Edges` (beside the benchmark) is the test. It runs each intrinsic at its
edges twice: once as the interpreter runs it, and once with every instruction
watched. The two reports must be the same text, and must match the JVM's
answers where those do not depend on the runtime's messages (`test_in_place`
in `mg_dvm_tests_libcore.c`).

Benchmark on x64 in ns a turn, before and after:
- `String.charAt` with `length`: 24.2 to 13.5;
- `String.equals` of 23 characters: 1045 to 15.2;
- `String.hashCode`: 36.8 to 11.6;
- `Math.min`, `max` and `abs`: 48.8 to 25.3;
- `System.arraycopy`: 28.6 to 14.8;
- `getClass` with a cast: 49.1 to 40.2;
- `StringBuilder`: 873 to 811.

### Calls done in place: trivial methods

A method whose whole body has one of a few trivial shapes is done by the call
itself, with no frame. Dalvik's dexopt did this for the same code, and ART's
compiler inlines it. The shapes:
- an empty body: `Object.<init>`, which every constructor ends in, and the
  empty methods listeners leave;
- a constant returned (`const/4`, `return`);
- a field of `this` returned (a getter);
- a field of `this` set from the one argument, not a long or a double (a
  setter);
- a static field returned.

`classify` finds the shape at a method's first call and writes it to the
method as one word: the shape, the instruction that does the work, and a
constant. It writes the field before that word, with a barrier between,
because other threads read both without a lock. A reader that sees the word
but not the field yet calls the method instead.

When the call cannot be done in place, the method runs as before:
- the static field's class is not initialised yet;
- the object's class has no such slot.
Synchronized methods, native ones and ones with try blocks are never done in
place. Neither is anything while every instruction is watched. A call done in
place counts the instructions the method would have executed (1 or 2), so
instruction counts stay comparable.

`bench.Edges` covers it too: getters and setters of each kind, constants,
empty methods, a static getter of another class that must be initialised
first, and a getter called on null.

Benchmark on x64 in ns a turn: a small object made (its constructor ends in
`Object.<init>`) 61.5 to 53.6; `ArrayList`'s iterator 88.8 to 76.4;
`Integer.valueOf` 91.8 to 77.6; `HashMap.get` 272 to 262.

### Methods an app hooks: Xposed's XposedBridge

Aliucord (Discord patched by Aliucord Manager) carries Aliuhook
(github.com/Aliucord/hook): Xposed's API in Java -- `XposedBridge.hookMethod`,
`XC_MethodHook`'s callbacks before and after a method,
`invokeOriginalMethod` -- over LSPlant, which hooks a method on ART by
rewriting ART's own structures (libart.so's symbols, the method's
`ArtMethod`) and a class it makes at run time. There is no ART here: on
0.1.0.669 Aliucord ended at its start, the library's `JNI_OnLoad` having
returned JNI_ERR ("failed to open /system/lib/libart.so") under
XposedBridge's static initialiser. The runtime hooks methods itself
(`mg_dvm_hook.c`), as the first Xposed did on Dalvik, and XposedBridge's nine
natives are its own: registered for the class by name, which comes before any
library's function, while the library -- known by the native it exports,
`Java_de_robv_android_xposed_XposedBridge_hook0` -- is loaded without its
`JNI_OnLoad` (`mg_dvm_jvm.c`).

The contract is LSPlant's, which Aliuhook's Java builds on.
`hook0(context, original, callback)` makes every call of `original` (a
`Method` or a `Constructor`) a call of `context.callback(Object[] args)`: the
arguments boxed, the object first for an instance method. What the callback
returns is the call's value -- unboxed for a primitive (null throws a
`NullPointerException`, an object that is no such box a
`ClassCastException`), checked against the class the method returns for an
object -- and what it throws, the call throws. `hook0` hands back the
backup: a `Method` whose `invoke` runs the original body on the object it is
given, past the hook; a `Method` even for a constructor, whose body it runs
on the object. Null when the method cannot be hooked (abstract, hooked
already), and XposedBridge says "Failed to hook method". `unhook0`,
`isHooked0`, `allocateInstance0` (JNI's `AllocObject`), `invokeConstructor0`
(a constructor run on an object there already) and `makeClassInheritable0`
(no `final` on the class, its constructors protected) do what Aliuhook's do;
`deoptimize0`, `disableProfileSaver` and `disableHiddenApiRestrictions` are
about ART, and say true.

A hooked method keeps its bytecode, so that a frame already running it runs
on, and is marked (`mg_dvm_method.hooked`). Every way into a method looks at
the mark before anything else and calls the hook (`mg_dvm_hook_call`): the
interpreter's invoke, before an intrinsic or a trivial body is done in place;
compiled code's calls (`mg_dvm_jit_invoke`; the quick way declines a hooked
method); the calls from C (`mg_dvm_invoke`: reflection, JNI, the runtime's
own). A static method's class is initialised first, as for any call. The
backup is a copy of the method -- a struct of its own, private so that
nothing dispatches it again, in no class's tables, never hooked -- with the
same body, made at the method's first hook and kept for good, as calls of it
may be running. In compiled code a call done in place looks at the mark once
the app has hooked anything; the code compiled before that, which does not,
is forgotten then, and a method hooked when a call of it is compiled is not
done in place ([JIT.md](JIT.md)). A frame inside such code at that moment
goes on in it until it hands the frame back or returns; in Aliucord the
first hook comes in `Application.onCreate`, before much is hot. The hooks'
contexts and their backups' `Method` objects are roots of the collector.

Where nothing is hooked it costs a byte read by each call, the interpreter's,
compiled code's (the quick way and the general one) and those from C, and
nothing in compiled code itself. A hooked call boxes its arguments, makes an
array, calls the callback, and Aliuhook's callback calls the backup through
`Method.invoke`, which unboxes them again: as on ART, a hook is for code that
is not hot.

`test_hooks` (`core/tests/mg_dvm_tests_hooks.c`, on libcore) runs `hooks.dex`
(`core/tests/dvm/hooks`, compiled by `tools/dvm-hooks-fixture.sh` and kept
in the repository): an instance method, static ones with an argument of each
kind, a constructor (called by `new`, `Constructor.newInstance`, a
subclass's constructor and `invokeConstructor0`), an interface's default
method, a native method; called from bytecode with every instruction watched
and not, through reflection and through JNI, by a subclass and by an
override's super call, from loops the JIT compiled before the first hook and
after it; arguments and results changed, exceptions each way, unhooked, on
two threads at once; and a hook that nothing but the runtime keeps, across
collections. Where guest code runs, `libt_xposed.so` (`t_xposed.c`), which
stands in for libaliuhook.so, is loaded and none of its functions is called.
It passes under qemu-arm and on the PC; no phone has run it, nor Aliucord.

### Exceptions

One exception can be pending on a thread, for bytecode and native code alike.
Throwing looks for a handler in the current method by the try table (the first
range that covers the instruction, its typed handlers in order, then its
catch-all), and failing that pops the frame and looks in the caller at the
instruction that called. A catch of a class that cannot be found catches
nothing. Where C stands in between, the C function returns false and the caller
goes on unwinding.

An exception the interpreter raises itself is made the way bytecode makes one:
the object, then its `<init>(String)`. `Throwable`'s constructors record where
they were called from (`nativeFillInStackTrace`): each frame's method and the
instruction it was at, which with the DEX file's line table gives
`mg_dvm_pending_stack` and libcore's `StackTraceElement`s.

### A DEX file in memory

`dalvik.system.InMemoryDexClassLoader` (Android 8 and later) hands the runtime
a DEX file's bytes in a `ByteBuffer` (`DexFile.createCookieWithArray`, and
`createCookieWithDirectBuffer` for a direct one, whose memory is at its
address). The bytes are copied -- the runtime keeps a DEX file's bytes for
good, and the buffer is the app's -- and its classes join the one class path
as an opened file's do. This is how a library carrying Java code inside its
native one puts it on the path: JUCE does, and comScore in MX Player is built
with it (`com.rmsl.juce.JuceInvocationHandler`; without it comScore went on
with a null and ended MX Player's main thread); Facebook's Audience Network
loads its own DEX so. The runtime's tests on libcore hand over `m.dex`, which
nothing puts on the path, and run its class (where libcore's native
libraries are: the loader goes through `java.io`).

### Static initialisation

A class is initialised at the first `new-instance`, static field access or static
call: the superclass first, then the values the file gives static fields, then
`<clinit>`. A second thread asking meanwhile waits; the same thread asking again
(an initialiser that reaches back to its own class) carries on with the class
half-made, as Java specifies. An initialiser that throws leaves the class
unusable: `ExceptionInInitializerError` the first time, `NoClassDefFoundError`
after. Apps catch the first and go on (kotlinx.coroutines does, for the
services it looks up), so the error that ends them names only the class: MX
Player ended on "Could not initialize class xc4" and nothing said why. So, as
Java 17 and ART do, each later `NoClassDefFoundError` has the first failure
for its cause, and the first failure is said in the log when it happens,
once for each class, with its causes and where it was thrown
(`dvm: the initialisation of X failed, and the class cannot be used from now
on: ...`). libcore's `ExceptionInInitializerError` keeps what the initialiser
threw in a field of its own, not as its cause, so the log says that one, and
where it was thrown. The runtime's tests check the cause on both runs,
through bytecode and through JNI.

### One Java world with the JNI layer

Before the runtime is started the JNI layer is what it was: classes, methods and
fields looked up by name, each method implemented in C by a driver or logged
once. The Unity and NativeActivity drivers and `mg_jni_android.c`,
`mg_jni_loop.c`, `mg_jni_prefs.c`, `mg_media.c` run that way and are untouched;
the core's 242 checks of them pass before the runtime starts in the same
process.

Once it is started (`mg_jni.c` asks `g_dvm.running`):

- **Every class the layer knows has a class of the runtime's.** One a DEX file
  defines is the runtime's own, and its methods and fields are the bytecode's.
  One no DEX file defines stays the layer's, implemented in C as before, and
  gets a stand-in in the runtime (a "foreign" class under `Object`) so that its
  objects can be locked, stored in arrays and held by bytecode. Bytecode cannot
  call such a class's C methods; nothing needs that yet.
- **Every object is the runtime's**: `NewObject`, `NewString`, `New<Type>Array`
  and the layer's own `mg_jni_new_*` make runtime objects, and a class's
  `jclass` is its `java.lang.Class` object.
- **One pending exception**, the runtime's; `Throw`, `ExceptionOccurred` and
  the rest work on it.
- `FindClass` links a class and does not initialise it, as Android's does
  (the specification says it initialises; libcore's libraries rely on Android's
  way, looking classes up before their natives are registered). Asking for a
  method or field id initialises.
- `Call...Method` on a method of a DEX class runs the bytecode, virtually or
  exactly as asked; fields are slots. A method called through JNI takes as many
  parameters as Java allows (`JARGS`, 256; it was 64, and WhatsApp's native
  code calls `JniBridge.jnidispatch` back with 78: the last 14 were whatever
  the stack held, and the interpreter ended on an int taken for an object). A
  native method takes 120 argument words (it was 22).
- `MonitorEnter`/`MonitorExit` are the runtime's monitors;
  `NewDirectByteBuffer`, `GetDirectBufferAddress` and `-Capacity` work on
  libcore's own `java.nio.DirectByteBuffer` when it is there.

**A native method is bound** when it is first called, in this order: a C function
registered with the runtime for its class (`mg_dvm_register`, the JNI layer's
own `mg_jhle` table shape: what the runtime implements itself); then a library's
function, registered with `RegisterNatives` or exported under its JNI name
(`Java_pkg_Class_method`, then with `__` and the mangled parameters for an
overloaded one; `_1`, `_2`, `_3` and `_0xxxx` as the specification has them);
then a stand-in (`mg_dvm_register_fallback`), used only where no library
answers. A `RegisterNatives` entry for a method the class does not declare is
said in the log and left out, where Android refuses the whole table. A method
annotated `@CriticalNative` in its DEX file is called with its arguments alone,
no `JNIEnv` and no class, as Android calls it (`java.lang.Math`'s are such).

### On libcore

What libcore expects of the runtime and how it is given (`mg_dvm_art.c`, each
function written against its counterpart in `art/runtime/native`):

- **`Object`'s two fields** (`shadow$_klass_`, `shadow$_monitor_`) and
  **`String.count`** are declared by libcore and owned by the runtime: they
  have no slot. A read of one (which libcore's own bytecode does: `length()` is
  `count >>> 1`) is answered from the object's header. `count` is the length
  shifted left once with the low bit set, ART's form for a string that is not
  compressed; **no string is compressed here** (ART keeps Latin-1 strings in
  bytes; libcore never looks, since every access to the characters is a native
  method). `hash` is a real slot, and the text follows it.
- **`Class`**: a class's mirror is a real `java.lang.Class` object with the
  fields libcore's bytecode reads filled in when it is made: `accessFlags`,
  `primitiveType`, `dexClassDefIndex`, `objectSize`, `superClass`,
  `componentType`, and `ifTable` as the flat list of interfaces
  `isAssignableFrom` walks. The rest stay zero (`dexCache`, the method and
  field arrays, `vtable`): what reads those on Android is the runtime itself.
- **Long and double fields, and `Unsafe`**: a field's offset is its distance in
  bytes from the object's address, an array's base offset is the header's size
  and its scale the element's size, so `Unsafe`'s native methods are reads,
  writes and compare-and-swaps at an address. The 64-bit compare-and-swap is
  new in the host layer (`mg_atomic_cas64`).
- **Threads**: `Thread.currentThread()` makes the calling thread's `Thread`
  object the first time it is asked (in `ThreadGroup.mainThreadGroup`, by the
  constructor libcore keeps for the runtime). `Thread.start` is
  `nativeCreate`: a host thread that is a guest thread from the start (native
  methods run on it), running `Thread.run`. `join`, `sleep`, `yield`,
  `holdsLock`, the name and the priority work; `interrupt` sets a flag that
  `interrupted` reads and does not wake a thread that waits. **The daemons are
  not started** (`java.lang.Daemons`: finalizers, reference queues, the heap
  task): nothing is collected, so there is nothing for them to do.
- **Reflection** (`mg_dvm_art_reflect.c`): `getDeclaredField(s)`,
  `getDeclaredMethod(s)`, `getDeclaredConstructor(s)`, their public
  counterparts through libcore's own Java code, `Field.get`/`set` in every
  width with widening and boxing, `Method.invoke` and
  `Constructor.newInstance` with boxing, unboxing and
  `InvocationTargetException`, `Class.forName`, `newInstance`,
  `Array.newInstance`. There are **no access checks**.
- **Proxies**: `Proxy.generateProxy` makes a class at run time, under `Proxy`
  and implementing the interfaces, with one native method for each `Method`
  libcore hands it; a call boxes its arguments and goes to the
  `InvocationHandler`, and the result is unboxed or widened to what the method
  returns. Up to 256 such classes.
- **Annotations** (`mg_dvm_art_annot.c`): an app's own with run-time
  visibility become objects the way Android's runtime makes them -- libcore's
  `AnnotationFactory` with a member for each element, which is itself a proxy
  -- on classes, fields, methods, constructors and parameters, with defaults.
  And the ones a DEX file keeps for itself answer what a class file has in
  attributes: `getSimpleName`, `getDeclaringClass`, `getEnclosingClass` and
  `-Method`, `isAnonymousClass`, `getDeclaredClasses`, generic signatures
  (`getGenericSuperclass` and the like), `getExceptionTypes`. Nothing is
  cached: each question reads the file again.
- **Who is calling**: `VMStack.getStackClass2` is the class three frames up
  from the native method's own, as ART counts. It matters:
  `BufferedInputStream` makes an atomic updater for a protected field of its
  own, and the updater refuses anyone but the class that made it.
- `VMRuntime`, `VMDebug`, `ZygoteHooks` and the debugger's classes are answered
  by tables that do nothing, and return zero, for any method not written out
  (so `is64Bit` is false); the ones written out name the instruction set, the
  boot class path and the system properties the runtime owes, and make the
  arrays libcore asks it for.

**The security providers.** Android's list is conscrypt first (its provider
is called "AndroidOpenSSL": digests, random numbers, ciphers, over BoringSSL in
its native library), then libcore's own for certificate paths, then
BouncyCastle, then conscrypt's for TLS. libcore makes all four when the first
thing asks for any, and takes one that cannot be made for a broken system: an
`AssertionError` in the static initialiser of `sun.security.jca.Providers`,
after which there is no `MessageDigest`, no `SecureRandom` and no
`UUID.randomUUID()` for the life of the process. That is what happened here
at every app's start (the framework adds a provider of its own first thing)
while conscrypt's library was not built.

It is built now (2026-10-14). `tools/android9-sources.sh` fetches
`external/conscrypt`'s `common/src/jni` and its `Android.bp`, and `libssl.so`
for ARMv7 from the same VNDK snapshot as `libcrypto.so`;
`tools/android9-natives.sh` compiles `libjavacrypto.so` from them as Soong
would for the platform (`JNI_JARJAR_PREFIX=com/android/`, so it answers
`com.android.org.conscrypt.*`), Thumb-2 and VFPv3-D16 like the others, and
links it against Android's own `libcrypto.so` and `libssl.so` (which alone are
NEON code; every Windows phone's processor has NEON). It needs what Android's
own does less `libc++.so`, and Megler's linker finds every import of it and of
`libssl.so` (`tools/android9-natives/loadtest.sh`). `tools/dvm-android-root.sh`
puts both in `lib/`, and the certificate authorities apps trust in
`etc/security/cacerts`, where conscrypt's `TrustedCertificateStore` reads them:
`core/cacerts`, Mozilla's root store laid out as Android's (one file a root,
named by `X509_NAME_hash_old`), made by `tools/make-cacerts.py` from curl's
extraction of it (`core/cacerts/README.md` says which and of when). Android 9's
137 of 2018 lacked the authorities of many sites' chains today (GTS Root R1 to
R4, ISRG Root X2); roots the tool's `DISTRUSTED` names are left out whatever
the bundle says (eMudhra's emSign ECC Root CA - G3, whose intermediates' keys
were compromised in October 2026).
With `lib/libjavacrypto.so` in the root, on a host that runs ARM code and
where libcore's libraries loaded (`mg_dvm.c`), the list is Android's own:
`System.loadLibrary("javacrypto")` loads it from the root when conscrypt's
`NativeCrypto` first starts, its `JNI_OnLoad` registers conscrypt's natives,
and digests, ciphers, key factories, certificates and TLS are conscrypt's over
BoringSSL. The data app's `tls`, `tls-loopback` and `tls-https` steps show it
under qemu: the platform's trust manager holds the 137 authorities and refuses
a self-signed certificate; a TLS server and client of the app's own on
127.0.0.1 shake hands (TLSv1.2, `TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256`
-- ChaCha20 because BoringSSL sees no AES instructions), a line goes each way,
and a client with the platform's trust is refused by the same server; and an
https URL by name ("localhost", which the test certificate names) through
Android's own HTTP client (`com.android.okhttp`, behind `URL.openConnection`)
gets 200 and the body.

An app's own network security configuration (its manifest's
`android:networkSecurityConfig`) is trusted as Android 9 trusts it, by
Android's package `android.security.net.config`
(`core/framework-overlay/android/security/net/config`;
`NetworkSecurityConfigProvider.java` says how). Before the app's code runs,
`megler.AppRunner` makes the app's configuration the default and puts the
provider `AndroidNSSP` first; its `TrustManagerFactory` gives a
`RootTrustManager` that checks each server by the configuration of its host:
conscrypt's `TrustManagerImpl` over that configuration's anchors (the root's
cacerts, the app's certificates in `res/raw`, and the authorities the user
installed where it names `src="user"`, or by default for an app targeting API
23 or lower), then its pins. The user's authorities (issue #103) are kept as Android keeps them, a
DER file each named by the subject's `X509_NAME_hash_old` in the user's
`cacerts-added` folder -- here `misc/user/0/cacerts-added` of the folder every
app of Megler's shares (`megler.UserCerts`) -- and installed through Android's
certificate installer, whose screen Megler shows (`KeyChain.createInstallIntent`,
Android's Settings' Install from storage: `megler.SystemScreens.InstallCertificate`,
certificate authorities' certificates only, after the user says so); conscrypt's
`TrustedCertificateStore` is given that folder at the start, so the
`AndroidCAStore` KeyStore lists them as `user:` aliases, and Settings' Trusted
credentials lists and removes them through the KeyChain service
(`megler.PlatformInterfaces.KeyChains`). One installed in an app is every app's
from its next start (the installing process takes it at once). The data app's
step "network-trust-user" installs its test authority there, is trusted by it
for a host whose configuration names the user's, and refused once it is gone.
Russian apps need it: Ozon and VTB's bank trust the Russian
Trusted Root CA, which Android 9 does not have, from their own `res/raw`. The
data app's steps "network-trust", "network-trust-domains" and
"network-trust-pins" show it with a test authority of the app's own: trusted
for localhost and the names its configuration gives it, 127.0.0.1 refused,
pins matched, missed, expired and overridden. A server's certificates the
`RootTrustManager` refuses are said once a host, with why and with the issuer
of the last of them ("W/Megler: TLS: <host>'s certificates refused (N of them,
the last issued by ...): ..."): the system's authorities are Android 9's 137
of 2018, and a server whose chain reaches only a newer authority is refused
here where Android 14 takes it. Chromium's own line ("cr_X509Util: Failed to
validate the certificate chain", the WebView's; Google Play services' Cronet
says "cn_X509Util") names no server: Transit's WebView was refused eight at
every start (0.1.0.675), whose they were not known.

What follows is what stands in where conscrypt's library is not in the root
(an Android root made before the library was built, or the PC's own build of
the tests, which cannot load ARM libraries).

So while `lib/libjavacrypto.so` is not in the root, the list is changed just
before that initialiser runs (a hook on class initialisation,
`g_dvm.before_init`): in conscrypt's place a provider of the runtime's own,
`megler.security.RuntimeProvider`, then libcore's, then BouncyCastle;
conscrypt's TLS provider and the two properties that name its socket
factories are taken out. The runtime's provider is two classes in smali
(`core/src/dvm/art`, assembled into `mg_dvm_art_dex.h` and put on the boot
class path after libcore's files). It goes by conscrypt's name, because the
name is asked for: BouncyCastle's own key derivation takes its digests from
"AndroidOpenSSL" and refuses to start on Android without it. Under that name
it offers the six digests -- which are BouncyCastle's own classes, in Java --
and `SHA1PRNG`, which is the system's random source (`mg_random`). MACs,
ciphers and key derivation are BouncyCastle's. There is no TLS, but there are
SSLContexts by every name Android 9's provider has (TLS, Default, SSL, TLSv1,
TLSv1.1, TLSv1.2; `NoTlsContext.smali`): `init` takes anything, and the
socket factory they give -- which is also `SSLSocketFactory.getDefault()`'s
and `HttpsURLConnection`'s -- answers every socket with an `SSLException`, "no
TLS on this phone yet", from the call that would connect. Without them
Android's own HTTP client, behind `URL.openConnection` for an https URL,
threw `AssertionError` ("the system has no TLS") and ended the thread that
asked; Firebase's threads in MX Player and an ad SDK's in Super S22 Launcher
died that way. Now the app sees a failed connection, as for a name that does
not resolve. And a `TrustManagerFactory` "PKIX" (also "X509") whose one trust
manager trusts no certificate (`NoTlsTrustManagerFactory.smali`): an app's
own HTTP client asks for the platform's trust managers first, and Amazon's
MAP library in MX Player failed its static initialiser on "PKIX
TrustManagerFactory not available". (An `SSLEngine` or a server socket
factory is `UnsupportedOperationException`; `KeyManagerFactory` is not
there.) The data app's `tls` step asks for the contexts and the defaults, has
the factory refuse a socket with that message, opens an https URL whose
connection must fail as an `IOException`, and has the trust manager refuse a
certificate; it logs "tls-is none" (with conscrypt, "tls-is conscrypt"), and
the test holds that against the root. A cipher asked of "AndroidOpenSSL"
by name is not there.

Key pairs are BouncyCastle's too, and that needed one thing more. Android 9
refuses the system's BouncyCastle to an app that names it for an RSA or EC key
pair, a key factory, an HMAC and the rest of a list
(`Providers.checkBouncyCastleDeprecation`, when the app's target SDK is above
27; `VMRuntime`'s is above that here, since nothing sets it), and only when it
is named: `KeyPairGenerator.getInstance("RSA")` without a provider gets
BouncyCastle's. The framework's `AndroidKeyStore` named every provider in turn,
so every key pair made in it ended in "no RSA key pair generator" -- Amazon's
sign-in storage in MX Player, three times a start. The overlay's
`megler/KeyStoreProvider.java` takes the generator from the provider's service
instead. The data app's `keystore` step makes an RSA pair of 2048 bits and an
EC pair on P-256 in `AndroidKeyStore` under aliases, wraps sixteen bytes with
`RSA/ECB/PKCS1Padding` and unwraps them, signs with `SHA256withECDSA` and
verifies, both keys found again through `KeyStore.getInstance
("AndroidKeyStore")`; the second run finds the RSA pair of the first before it
makes it again. The keys are ordinary ones in the app's data
(`.megler_keystore`), as the framework keeps them: nothing here is hardware-backed.

A key pair's certificate is X.509, as Android's: self-signed with the pair's
key, with the `KeyGenParameterSpec`'s subject, serial number and dates, or
Android's own (`CN=fake`, 1, from 1970 to 2048), and kept with the keys
(`.megler_keystore2.certs`, a file of its own, so a Megler of before it still
reads the keys); a key set with a chain keeps that chain. It was an object of
Megler's own class that carried only the public key, and Google Play services'
device registration casts the certificate to `X509Certificate`: on 573, with the
SIM list answered, the check-in ended there in a `ClassCastException` every
time, and Play Store had no Android ID ("Server error"). A pair asked for with
an attestation challenge is refused with a `ProviderException`, nothing kept
under its alias, as on a device whose key store cannot attest
(`AndroidKeyStoreKeyPairGeneratorSpi`): there is no keymaster to sign the chain
up to Google's root, and the check-in goes on without attestation ("Failed to
generate key attestation"), as it does on such a device. Each refusal is said
in the log once an alias, with the class and method that asked ("keystore: an
RSA key pair with an attestation challenge ... asked for by ..."): an app
wraps it in an error of its own and logs nothing -- Sberbank Online's SberPay
SDK makes its key with a challenge from Sber's server and sends the
certificate back, and the refusal ends the phone's enrolment as the SDK's
`KEYSTORE_ERROR`. The data app's `keystore-certificates` step checks both kinds
of certificate, a chain set with a key, the refusal and its line, and, on the
second run, the first run's certificate.

What the store says of its keys is asked through its `KeyFactory` ("RSA",
"EC") and `SecretKeyFactory` (AES, DESede, the HMACs), as on Android:
`getKeySpec(key, KeyInfo.class)` -- most often to learn whether the key is
inside secure hardware (Microsoft's sign-in library in Outlook, Home
Assistant). There were no such factories, and the question ended in "no such
algorithm: RSA for provider AndroidKeyStore" (GitHub issues #46 and #56). The
answer is a device's that keeps its keys in software: not inside secure
hardware, security level `SOFTWARE`, the key's alias and size, every purpose,
digest, padding and block mode of its algorithm, since nothing here holds a key
to fewer. A public key gives its X.509 encoding and its RSA or EC parameters;
no private or secret key gives its material, no key is made or imported
through a factory, and a key in no entry of the store is refused, as Android's
`AndroidKeyStoreKeyFactorySpi` and `AndroidKeyStoreSecretKeyFactorySpi` do.
The data app's `keystore-key-info` step makes an RSA pair without an
attestation challenge, signs and verifies (PKCS#1 and PSS, SHA-256 and
SHA-512), encrypts and decrypts (PKCS#1 and OAEP) with it, and asks the
KeyInfo of it, of the EC pair and of the AES key.

Google Play services' keys are one store, whichever process runs them: the file
`.megler_keystore2` of their data folder, which every process that hosts them
has (`/data/megler-services/com.google.android.gms`; the Google Play services
app's own data folder is that same folder). They were the keys of the app
whose process asked, in that app's own data, while the data they protect is
shared: Tink's key set in the services' preferences is encrypted with the AES
key `mobstore_encrypt` of this store, so the process that happened to make the
key set could read it and every other one failed with "Keystore cannot load the
key with ID: mobstore_encrypt" and "Failed to initialize encryption" (the Play
Store, the services' own app and others, in eighteen users' logs of 681 to 699
and on the Lumia 650 with 701). `KeyStoreProvider.view` tells whose call it is
(`MicroG.calledByHosted`: the closest class loader of an app on the stack is
GmsCore's; or the process is the Google Play services app's) and gives it the
shared store. Other processes write that file too, so it is read again when its
time or length is another, and changed -- read, changed, written to a file
beside it that takes its place -- with `.megler_keystore2.lock` held, a file
made with `createNewFile` (`CREATE_NEW` on the host) and deleted after; one a
process left behind is taken away after ten seconds.

The keys their earlier data left in the apps' own stores are wanted until that
data is cleared, and nothing says which app's is the one that fits. So
`mg_run_services_key_store` (`run/mg_run.c`, at every app's start) leaves the
mark `.megler-keystore-shared` beside the services' data folder where there is
no such folder yet: a first start, or Clear Data on Google Play services. With
the mark the shared store is the only one. Without it a call of theirs that
finds nothing in the shared store looks in the hosting app's own store and in
the imports (`.megler_keystore2.hosts`, in the shared folder), where a key
found in an app's own store and taken is copied for the other processes; of an
alias in both, the newer key is the one. So a key set made in the Google Play
services app's own process is readable everywhere at once, and one made in
another app's process once that app has run again. Their code never changes
an app's own store: what it makes goes to the shared one, and what it deletes
of the app's is hidden from it while the process runs. The data app's
`keystore-hosted` step makes its own thread's calls theirs
(`KeyStoreProvider.hostedForTests`, a folder of the app in the place of
`/data/megler-services`) and checks the import, the two stores kept apart, the
delete, a file another process wrote read again, a lock left behind, and the
mark; `mg_storage_tests.c` checks when the mark is written.

A key set whose key is in none of those stores stays unreadable for as long
as the app whose store has the key does not run (it is gone, its data was
cleared, or its package is of a Megler before 734, which copies nothing): every
app failed at each use of the services' storage (issue #21, and a Lumia 650
with 734 where none of five apps had the key). So when their code takes a key
(`getKey`) that no store they read has, and their preferences keep a key set
under that alias as mobstore keeps its (`shared_prefs/<alias>.xml`), that file
is removed (`KeyStoreProvider.lost`, once a process, said in the log): that use
fails still, Tink having read the key set before it asked for the key, and the
next one makes the key and the key set again. The data app's
`keystore-tink-hosted` step checks it beside Tink's own sequence over the
services' store across two runs; `keystore-tink` runs that sequence over the
app's own store.

`android.util.Base64OutputStream` and `Base64InputStream` encode and decode
as they go, with `Base64`'s flags as `Base64.encode` and `decode` take them
(`MeglerBase64Coder`, in the overlay): lines of 76 and a line end, the last
too, unless `NO_WRAP`; `CRLF`, `NO_PADDING`, `URL_SAFE`, and `NO_CLOSE` for
the stream underneath. Both were the framework's stubs, which wrote and read
nothing: Sberbank compressed a request's body through a
`DeflaterOutputStream` over one, and the body went out empty (576). The data
app's `base64-streams` step checks the output stream against
`Base64.encode`, written a piece and a byte at a time, with the default flags
and with `URL_SAFE | NO_WRAP | NO_PADDING`, and a `DeflaterOutputStream` over
one read back through an `InflaterInputStream` over the other.

**The built-in `java.lang` stays** as the first way to start
(`mg_dvm_start(NULL, 0)`). It could be dropped now that every fixture passes on
libcore too; it is kept because libcore is 40 MB that the ordinary package does
not carry, and because the PC's tests must run where `build/android9` has not
been unpacked.

**Newer libcore classes** are in `megler-libcore.dex`, which is on the boot
path before `core-oj.dex` (`tools/build-libcore-overlay.sh` builds it from
`core/libcore-overlay`): a class there is added, or replaces Android 9's of the
same name, and a `.java.members` file adds members to Android 9's source.
Besides `DelegateLastClassLoader` and TLS's newer methods there is
`java.util.zip.CRC32C` (Android 14's; Yandex Maps ended with
`NoClassDefFoundError` when it saved a route, package 489), and `Checksum`'s
two default methods of Java 9 (`update(byte[])`, `update(ByteBuffer)`). The
data app's "crc32c" step checks the standard check value, the defaults, a
direct buffer and `Adler32` through the interface.

**File locks between an app's processes** are the overlay's too
(`sun/nio/ch/FileLockTable.java`, Megler's own in place of Android 9's). A
`FileChannel`'s lock is the process's, held against other processes: while one
holds it, another's `tryLock()` answers null and its `lock()` waits; within
one process the library keeps one table of its locks, and an overlapping one
is `OverlappingFileLockException`, an unchecked exception. What Android runs
as several processes is one virtual machine here (an app's other processes
and hosted Google Play services are class scopes, `megler.Processes`), so the
second process got the exception where it expected null or a wait: the Play
Store's value store, which its main and `:background` processes both write
("VS: Failed to update class", 0.1.0.699), and Google Play services'
`.config.lock`, taken by its own process and its `.unstable` one. The table
now knows whose each lock is, the class scope of the code that takes it
(`SharedFileLockTable.scope()`, a native of `dvm/mg_dvm_art.c`: the innermost
frame of an app's or a service's code, else the thread's owner). Within a
scope the rule is Android's for one process; between scopes it is the
system's for two: null from `tryLock()`, a wait in `lock()` until the other
lock is released or its channel closed, shared locks held together. Since
`FileChannelImpl` adds a lock to the table before it asks the system, `add()`
only notes it for the asking thread, and `FileDispatcherImpl.lock()` (a
`.java.replace` of one line) asks `SharedFileLockTable.contend()` before its
native call, which grants every lock here (`fcntl` in `bionic/mg_libc_io.c`).
A lock lasts while its channel is open, even with its `FileLock` collected
(AndroidX's `ProcessLock` keeps only the channel). An asynchronous channel
asks the system from another thread: its locks are granted at once. Not
modelled: locks between two apps' processes, which are Windows processes with
a table each; deadlock detection; fairness. `FileDispatcherImpl`'s source
uses `dalvik.system.BlockGuard`, which the SDK's `android.jar` lacks: a
`.java.stubs` file names AOSP sources that are compiled for javac's class
path only and are not put in the overlay. The data app says the checks in one
line, "file-locks-across-scopes", after its "process-scope" step.

**The list of security providers of each of an app's processes** is the
overlay's as well (`sun/security/jca/Providers.java.members` and `.replace`;
why and how in "Jobs", at `megler.Processes`): Android 9's `Providers` with its
system-wide list answered by the process of the code that asks, which the same
native as the file locks' says (`Providers.meglerScope`). The source compiles
against javac's own `sun.security.jca.ProviderList` (JDK 8's, of the same
members as Android 9's); what it uses that `android.jar` lacks,
`VMRuntime.getTargetSdkVersion()` and `System.logE` (the warning for Bouncy
Castle's deprecated algorithms), it reaches by reflection.

**Java 9 and 10's collection factories** are added that way to Android 9's
`List`, `Set` and `Map` (Android's `Map.java` says it took them out):
`List.of` and `Set.of` of 0 to 10 elements and of an array, `Map.of` of 0 to 10
pairs, `Map.ofEntries`, `Map.entry`, and the three `copyOf`. Android has them
from Android 11, and Megler says it is Android 14: Amazon Shopping ended at its
start with `NoSuchMethodError: java/util/Map.of(Object, Object)` (and
`Set.of(Object)`), Shazam with `Map.of()` and Firebase's `Map.entry`. What they
make is `java.util.ImmutableCollections`, Megler's own, as Java documents the
collections: nulls refused with `NullPointerException`, by the factories and by
`contains`, `indexOf`, `containsKey`, `containsValue` and `get` asked for null,
as OpenJDK's are; an element of `Set.of` or a key given twice refused with
`IllegalArgumentException` (`Set.copyOf` keeps one); every mutator refused with
`UnsupportedOperationException`, an empty collection's, the iterators', a map's
views' and entries' too; a list is `RandomAccess`; a set and a map go in the
order they were given; the lists, sets and maps are `Serializable`, through a
proxy that makes them again with the same checks (`Map.entry`'s entry is not,
as documented); `copyOf` of one of them is that one. Java 10's
`Collectors.toUnmodifiableList`, `toUnmodifiableSet` and `toUnmodifiableMap`
(Android 13) collect into them (a key mapped twice is an
`IllegalStateException`, unless a merge function is given), and Java 16's
`Stream.toList()` (Android 14), a default method as Java's is, gives an
unmodifiable list that keeps nulls.

Every class the overlay replaces keeps every member Android 9's has: the
runtime names none of them (nothing in `core/src/dvm` asks for `java.util`'s
collections or streams), and dexdump's lists of `core-oj.dex` and of the
overlay agree, but for five of `Collectors`' lambdas, which javac 8 names
otherwise and only `Collectors` calls. The overlay is compiled with JDK 8's own
classes for the platform (`javac -cp android.jar`), so what an overlaid class
calls of its package's hidden classes (`Stream`'s static methods, of `Streams`
and `StreamSpliterators`) is JDK 8's when it is compiled and core-oj's when it
runs, of the same names and types; every such reference was found in Android
9's boot class path. The data app's steps "collection-factories" and
"unmodifiable-collectors" call each of them by reflection (the app is built
against Android 10's `android.jar`): each arity, the nulls and duplicates
refused, every mutator, the copies, a round trip through `ObjectOutputStream`,
a collector's parts combined as a parallel stream combines them, a merge in the
stream's order.

**Methods core-libart's classes lack** cannot be added that way: core-libart
(ICU4J among it) is a file of DEX code here, without its sources. A reference
to such a method that a class does not have is looked for in the framework's
`megler.members.<the class's name>` (`core/framework-overlay/megler/members`;
`boot_member` in `mg_dvm_class.c`): a static method of the same name and
signature is the class's static method, and a static method that takes the
object first is the object's method -- a copy of it, not static and not
virtual, which the interpreter calls as it is, the registers of the call being
the same. The class's superclasses are asked in turn. There is
`MeasureUnit.getIdentifier()` and `MeasureUnit.forIdentifier(String)`
(Android 12's), ICU 60's names spelled as ICU 68 spells them
(`inch-ofhg`, `liter-per-100-kilometer`). The framework's own classes are
asked the same way, for a method Android 9 had that a later Android changed
and Megler's class has as the later one: Android's own Settings (AOSP 9)
renames a Bluetooth device with `BluetoothDevice.setAlias(String)` returning
boolean, which Android 12 made return int.

**`android.icu.number`** is two packages. Android 9's core-libart has ICU 60's,
which Android had not published, whose classes are other (`Rounder`, not
`Precision`) and fewer, and which its `android.icu.text.DecimalFormat` is made
of; apps of now call the one Android 11 published, with what Android 12 and 13
added (`usage()`, `FormattedNumber.getOutputUnit()`). The framework's is that
one (`core/framework-overlay/android/icu/number`), and the runtime keeps
core-libart's to core-libart: its classes in the package are registered under
`megler/libart/` names, and what core-libart names in it resolves to them
(`mg_dvm_own_desc`), so that `DecimalFormat` keeps the classes it was built
with and an app sees the framework's alone. (Until package 496 the framework's
few classes took the place of core-libart's of the same names: Yandex Maps
ended with `NoSuchMethodError: UnlocalizedNumberFormatter.usage`, Facebook's
compact counts had no `notation()`, and `android.icu.text.DecimalFormat` had
lost the classes it uses.) The framework's formats with ICU 60's
`android.icu.text` -- `DecimalFormat`, `CompactDecimalFormat`, `MeasureFormat`
given that `DecimalFormat` -- and has the settings: notation (simple,
scientific, engineering, compact), unit and per-unit, every precision
(fraction, significant, both with either priority, increment, currency), the
rounding mode, grouping, integer width, symbols and numbering systems, unit
width, every sign display, the decimal separator, scale, usage, and trailing
zeros. A usage's unit comes from CLDR's preferences of a few kinds of quantity
(`Units.java`: temperature, length, mass, speed, volume, area, fuel,
pressure), with the locale's `mu`, `ms` and `rg`; CLDR's mixed units are the
larger unit alone. Not there: skeletons and number ranges. The data app's step
"icu-number", compiled against the newer classes as an app is
(`core/tests/app/data/stubs`, which `tools/build-test-app.sh` compiles
against and leaves out of the DEX file), asks for AndroidX's unit of the
weather in the US, in Russia and with `-u-mu-celsius`, a road's unit,
Facebook's compact counts, Play Store's fixed digits, a currency, a unit's full
name, the sign, fraction rounding that keeps two significant digits, the value
as shown; and formats with ICU 60's `DecimalFormat` and `CompactDecimalFormat`,
and finds no `Rounder`.

### Starting on Android's libcore

`mg_dvm_start_android(root)`, with `root` a folder laid out like Android's
`/system` (`tools/dvm-android-root.sh` makes `build/android9/root`):

```
framework/core-oj.dex, core-libart.dex, conscrypt.dex, okhttp.dex, bouncycastle.dex, apache-xml.dex
framework/core-oj.jar, core-libart.jar, apache-xml.jar   the jars as the device has them (no bytecode in them)
framework/megler-framework.dex                  the Java framework (tools/build-framework.sh); for an app, not for libcore
framework/megler-framework-classes2.dex ...     the rest of it, where it has outgrown one DEX file (65536 methods, fields or types)
framework/framework-res.apk                   the platform's own resources, Android 9's; for an app
lib/*.so                                      libcore's native libraries, 32-bit ARM, conscrypt's among them
lib/libc.so, libz.so ...                      the names of the system's libraries the core answers, files that say so
etc/security/cacerts/*                        the certificate authorities apps trust (core/cacerts), for conscrypt
usr/icu/icudt60l.dat                          ICU's data
usr/share/zoneinfo/tzdata, tzlookup.xml       the time zones
```

1. The six DEX files are mapped and their classes noted. Nothing is linked but
   what the runtime itself needs (`Object`, `Class`, `String`, the exceptions
   it throws).
2. The runtime's own natives are registered, and the stand-ins after them.
3. Where guest code can run and `lib/libjavacore.so` is there: the folder is
   mounted as `/system` in the layer's file system (the layer's environment
   already says `ANDROID_ROOT=/system`, `ANDROID_DATA=/data`);
   `libopenjdkjvm.so` becomes a system library answered by `mg_dvm_jvm.c` (the
   24 `JVM_*` and `jio_*` functions `libopenjdk.so` imports, written against
   `art/openjdkjvm/OpenjdkJvm.cc`); `libnativehelper.so` is loaded and its
   `JniConstants::init` called, which Android's runtime does before either
   library; then `libjavacore.so` and `libopenjdk.so`, each with its
   `JNI_OnLoad`.
4. Nothing more. `java.lang.System` initialises when something first touches
   it (in practice during step 3), and sets its properties and streams itself.

The jars are there because ICU4J reads its configuration out of
`core-libart.jar` by the name `VMClassLoader.getBootClassPathEntries` gives it;
without them `android.icu.impl.ICUConfig` fails to initialise. Xalan's
serializer reads its output properties (`output_xml.properties` and the rest)
out of `apache-xml.jar` likewise: without it every `Transformer` failed
("Could not load the property file 'output_xml.properties' for output method
'xml' (check CLASSPATH)"), which ended Office's apps on their FCM registration
(issue #67).

`System.loadLibrary` comes to `JVM_NativeLoad` (`Runtime.nativeLoad`): the
layer's linker, then the library's `JNI_OnLoad`. See "An app's native
libraries" below.

### The Java driver

`core/src/drivers/mg_java.c`. `mg_apk.c` names the engine `java` for an APK
with `classes.dex` and a launcher activity that no other engine was recognised
in, with native libraries or without, and such an APK is runnable when it has
no native code or has it for 32-bit ARM.

- **Where the files are**: `megler_run_config.android_root`, or the folder
  `android` in the package (`megler_config.package_dir`) when that is NULL. The
  folder is only read. A Java app started without it is refused with a
  sentence that says what is missing.
- **The start**, on a thread that stands for Android's main thread (4 MB of
  host stack; bytecode's frames are not on it): `mg_dvm_start_android`, the
  framework's DEX, the APK's (`mg_dvm_app_follows` between the two), the
  natives of `megler.Native` and `megler.Gfx`, and then one call:
  `megler.AppRunner.run(activity, application)`. From there it is the
  framework's own Java: it reads the manifest itself,
  prepares the main `Looper`, makes the app's class loader, the `Application`
  and its `Context`, starts the content providers, calls
  `Application.onCreate`, makes the launcher `Activity` and calls `onCreate`,
  `onStart`, `onResume`, and loops.
- **The platform's libraries an app asks for.** Android's legacy Apache HTTP
  client, `org.apache.http.legacy`, is not on Android 9's boot class path. An
  app gets it on its own class path, ahead of its APK, when its manifest asks
  for it (`<uses-library>`, required or not) or when it targets an Android
  before 9, as Android 9's package manager gives it. Here the Java driver adds
  `framework/org.apache.http.legacy.dex` from the Android root right after
  `mg_dvm_app_follows` (`add_shared_libraries`), so its classes are the app's
  class loader's. `mg_apk.c` reads the manifest's `<uses-library>` names into
  `uses_libraries`, and the APK report lists them as `usesLibraries`. The DEX
  file is the emulator image's `oat/arm64/org.apache.http.legacy.boot.vdex`,
  taken out by `tools/android9-unpack.sh` and turned into DEX by
  `tools/android9-boot.sh` like the boot jars. Instagram 333 asks for it: its
  network library `liger` finds `org.apache.http.Header` in its `JNI_OnLoad`,
  and without it the app ended with "Failed to call JNI_OnLoad from 'liger'".
  The data app asks for it too, and its step "apache-http-legacy" makes and
  reads a `BasicHeader` through it and finds the classes are its own loader's.
  Its client, `AndroidHttpClient.newInstance`, registers https with the
  platform's `SSLCertificateSocketFactory.getHttpSocketFactory`, which the SDK
  dropped at 23 and the platform kept for it: Megler's framework had it not,
  and Google's GSF, which makes its `GoogleHttpClient` so, could not start
  its `SubscribedFeedsProvider` (Gmail asks it at every start: a
  `NoSuchMethodError`, 576). The step "apache-http-client" makes the client
  as GSF does, with the app's context, and finds https on 443 through
  Apache's `SSLSocketFactory`.
- **android.test.base**: JUnit 3's `junit.framework` and Android's
  `android.test` base classes (`AndroidTestCase`, `InstrumentationTestCase`,
  the test annotations) and `com.android.internal.util.Predicate`. Every app
  had them on Android's boot class path up to Android 9; since Android 10 they
  are a shared library, which the package manager of Android 14 -- the
  Android Megler says it is -- adds to an app that targets Android 10 or
  before (`AndroidTestBaseUpdater`) or whose manifest asks for
  `android.test.base` or `android.test.runner`. The Java driver does the same
  (`test_base_wanted`), the DEX file `framework/android.test.base.dex` before
  the APK as the Apache client's is. The app's other process scopes inherit
  that same library before their APK classes; foreign service scopes do not
  inherit their client's copy. Facebook's SDK of 2017 to 2019 asserts
  with `junit.framework.Assert` that its activity callbacks are on the main
  thread (`AppEventUtility.assertIsMainThread`): Zombie Road Trip 3.30, which
  targets Android 8, ended at its first activity's `onCreate` on
  "NoClassDefFoundError: junit/framework/Assert" (a Lumia 950, 0.1.0.681).
  The classes are Megler's own (`core/shared-libraries/android.test.base`,
  built by `tools/build-shared-libraries.sh`, which `dvm-android-root.sh`
  calls), not the image's: Android's are JUnit 3.8's code, under the Common
  Public License 1.0, which does not mix with the GPL. They are written to
  the API Android documents -- the same classes, members and access as
  Android 9's file, checked against it -- and fail as Android's do, in the
  same words ("expected:<hello wor[l]d> but was:<hello wor[]d>", twenty
  characters of context and "..." around a difference). The data app (made
  for Android 9) calls them directly, as Facebook's SDK does: its steps
  "junit-assert", "junit-messages" and "junit-test-case" (a `TestSuite` of a
  `TestCase`'s class run into a `TestResult`); the Bluetooth app, made for
  Android 14, finds no `junit.framework.Assert` (its step "no-test-base").
  `PackageManager.getSystemSharedLibraryNames` names it beside the Apache
  client.
- **Input is asked for, not delivered.** The framework's main loop calls
  `Native.pollInput` between messages, every 8 ms at most. `megler_touch`,
  `megler_key` and `megler_set_paused` only queue (256 events; a move may be
  dropped when the queue is full, what ends a gesture is not), so everything
  that happens to the app happens on its main thread. Back is one event, when
  the key comes up; other keys pass as they are. `megler_back` sends it
  numbered and waits for what the app did with it: `AppRunner.back`
  answers once the key has been through the app (it went to the back,
  ended its last activity, asked for a frame -- a page or a dialog went --
  or none of these), and `moveTaskToBack` (Android 12's Back on a task's
  root activity among its callers) says the app went to the back. `megler_set_focused` has no
  counterpart in the framework and is not passed on.
- **Moves are batched, as Android batches them** (since 667). A finger's
  move is kept, not dispatched (`AppRunner.moveBatched`). The moves after it
  join it as its history (`MotionEvent.getHistorySize`, `getHistoricalX`
  and the rest; `addBatch`), and the one event goes out at the next frame,
  first in it (`Choreographer.CALLBACK_INPUT`). Anything else that comes (a
  finger down or up, a key, the host's pause) has the kept moves go out
  first, so the order holds. `VelocityTracker` reads every sample of the
  history, so a fling is as fast as the finger was. Before, every move went
  out on its own: `pollInput` hands over all that came while the main thread
  was busy. Spotify on a Lumia 650 took 50 to 200 ms a move in its scroll
  listeners and worked through hundreds of them, one stretch of 25.6 s
  without a frame, and its list answered a finger seconds late.
- **A mouse and a keyboard, as Android has them** (issues #84, #94). Everything
  a mouse does comes through `megler_mouse`: moving with no button down
  (`MEGLER_MOUSE_HOVER`), leaving the app (`_LEAVE`), its wheel (`_WHEEL`,
  `_HWHEEL`, in notches), and its buttons as they are now (`_BUTTONS`, the
  `MEGLER_BUTTON_*` bits, Android's `MotionEvent.BUTTON_*`). `AppRunner.mouse`
  makes Android's events of them, as its CursorInputMapper and InputDispatcher
  do, all of `SOURCE_MOUSE` and `TOOL_TYPE_MOUSE` with the buttons held and the
  keyboard's meta state: `ACTION_HOVER_ENTER`, `_MOVE` and `_EXIT`;
  `ACTION_SCROLL` (`AXIS_VSCROLL`, `AXIS_HSCROLL`); for a press `ACTION_DOWN`
  then `ACTION_BUTTON_PRESS`, a drag `ACTION_MOVE` (batched as a finger's), each
  button released `ACTION_BUTTON_RELEASE`, the last `ACTION_UP` and hovering
  again. The right button opens a view's context menu and is no click
  (`performButtonActionOnTouchDown`), and a context-clickable view has its
  context click at `ACTION_BUTTON_PRESS`. The Back and Forward buttons are also
  the app's Back and `KEYCODE_FORWARD`. So a drag in a Compose list or a page is
  what Android makes of a mouse there (Compose scrolls by the wheel, Chromium
  selects text); the flag `mouse-as-touch` makes the primary button a finger
  again, as it was until 0.1.0.884. Hovering and the wheel go to the window under the
  pointer that takes touches (a toast's does not), then to `dispatchHoverEvent`,
  a group's to the children under the pointer, the top one first; a view that
  can be clicked is hovered (`state_hovered`). `ScrollView`,
  `HorizontalScrollView` and `AbsListView` scroll a notch by their scroll factor
  (64 dp); RecyclerView, Compose and Chromium have their own. Chromium's
  WebView takes every `ACTION_SCROLL` over it (its `ContentUiEventHandler`
  answers true), as on Android: a list round a WebView as tall as its page
  does not scroll by the wheel over the page (issue #97), and a page taller
  than its WebView scrolls by Chromium's notch (the theme's
  `listPreferredItemHeight`). A left click over a page is pointerdown,
  mousedown, pointerup, mouseup and click of a mouse (`ACTION_BUTTON_PRESS`
  and `_RELEASE`, through `onGenericMotionEvent`); the WebView test app's
  mouse steps check both, and a right-click on a selection (issue #98). A keyboard's keys
  come through `megler_key_meta` (the keyboard's device, 2) or
  `megler_device_key`, with Android's meta state, each side's modifier its own
  (`META_SHIFT_RIGHT_ON`...). `AppRunner.key` counts the keys held: a down while
  the key is down is its repeat (`getRepeatCount`, `FLAG_LONG_PRESS` at the
  first, the first down's time its down time), and every key has
  `FLAG_FROM_SYSTEM`. The PC's player sends every key down and up, but while a
  text field has the text service, whose text the typing keys are, only the
  others (arrows, Home, End, the page keys, Delete, Insert, Tab, F1 to F12, any
  key with Ctrl); Escape stays its menu. Pointer capture is not there.
- **Input devices** (issues #84, #91). The shell says the devices it has with
  `megler_input_device` -- the keyboard (id 2) and the mouse (3) while Windows
  says they are there or as soon as one is used, game controllers from id 16
  (`player/InputDevices.cpp`: Windows.Gaming.Input's Gamepad, and
  RawGameController for the rest) -- and the core keeps the list across runs
  (`mg_run_input_devices`). `InputDevice.getDeviceIds` lists the virtual keyboard
  (-1) and the touch screen (1) always, and those; a change is the event
  `EV_DEVICES`, and `InputManager`'s listeners hear what was added, removed or
  changed. A controller is `SOURCE_KEYBOARD | SOURCE_GAMEPAD | SOURCE_JOYSTICK`,
  numbered (`getControllerNumber`), with its axes' ranges and its buttons
  (`hasKeys`). Its buttons come through `megler_device_key` as keys of its
  device and of `SOURCE_GAMEPAD | SOURCE_KEYBOARD`; one the app leaves unhandled
  falls back as Android's Generic.kcm has it (A, C, X, Z and Start the D-pad's
  centre, B and Y the app's Back, Select and Mode Menu) with `FLAG_FALLBACK`.
  Its sticks, triggers and hat come through `megler_gamepad_axes` (the core keeps
  the last, and one `EV_JOY` a device waits at most): `ACTION_MOVE` of
  `SOURCE_JOYSTICK` to the focused window and view, `AXIS_X`/`_Y` and
  `AXIS_Z`/`_RZ` the sticks, each trigger as `AXIS_LTRIGGER` and `_BRAKE`,
  `_RTRIGGER` and `_GAS`, the D-pad as `AXIS_HAT_X`/`_Y`; one left unhandled moves
  as the D-pad's keys (the hat first, then the left stick past half way), as
  ViewRootImpl's SyntheticJoystickHandler does. A raw controller's buttons are
  read as Linux's HID driver numbers a gamepad's (A, B, C, X, Y, Z, L1, R1, L2,
  R2, Select, Start, Mode, the sticks' presses), which Android's layout for the
  MOGA Pro 2 in HID mode also says; Sony's (054c) as Android's DualShock 4
  layout; the first hat switch is the hat; the first few button changes of each
  raw controller are said in the shell's log (`input: game controller 16:
  button 3 down`), for a layout of no one's knowing.
- **A NativeActivity's input queue has every event whole** (`InputQueue.meglerSend`,
  `mg_input_queue_event`): a key's device, source, meta state, repeat count and
  flags, a pointer event's source, device, buttons and each pointer's tool and
  first 32 axes, which `AInputEvent_getSource`, `AMotionEvent_getAxisValue`,
  `AMotionEvent_getButtonState`, `AMotionEvent_getToolType` and the rest answer.
  The native-activity driver takes `megler_device_key` and `megler_gamepad_axes`
  the same way. Its pointers are the window's pixels, as the views' are: what
  the shell gave (`megler_touch`, the surface's pixels with y down) less the
  window's place, never turned or scaled for the display's rotation -- the
  surface is already the turned screen's. The flag `trace-input` follows a touch
  through: the shell's finger as the driver got it (`input: from the shell,
  finger 0 down at 1874.0,212.0 on a surface 2560x1440 turned 90 degrees`), the
  window ViewRoot gave it to and where in it (`D/Touch: ACTION_DOWN ... -> window
  ...`), and the event as native code took it from its queue with what
  `AMotionEvent_getX`/`_getY` answer and how long it waited there (`input: the
  app took DOWN of pointer index 0 (source 0x1002, device ...), 3 ms in its
  queue: id 0 at 1874.0,212.0`), moves at most every 100 ms; and a
  NativeActivity's content and its window's root as they are laid out
  (`I/Megler: NativeActivity ...: its content at 0,0 2560x1440 in its window,
  the window's root 2560x1440`) -- Minecraft's MainActivity tells its native code
  its touches' frame from that root's layout listener (`nativeResize`). A tap in
  each corner of the screen reads near 0,0 and the surface's size less one in
  the first. The natives app's NativeActivity is tapped in its middle and off
  it (a tap in the middle hides a swapped or mirrored axis) with the flag on, and
  the test checks the coordinates its library read and the flag's lines.
- **Frames are the framework's business**: its `Choreographer` and `ViewRoot`
  draw when something was invalidated, into a bitmap the size of the screen,
  and call `Gfx.present`. That is `megler_window_host.present_pixels`: the
  picture as memory (B, G, R, A premultiplied, top row first), which the shell
  must copy before it returns. A picture comes
  when something changed, not at a steady rate. Once the app draws with
  OpenGL ES on a view, the picture is composed with the GL frames first
  (`mg_java_gl.c`) and a GL frame comes through the same call from the
  thread that swapped it (docs/ARCHITECTURE.md, "OpenGL ES from an app's
  Java"). A picture of which only part
  was drawn again is handed with its rectangle through `present_pixels_part`
  when the shell has that call ("Drawing only what changed", above). Where a
  frame's time goes is said in the log every five seconds while the app draws
  ("The frame meter", above).
- **The end**: when its last activity is gone the framework calls
  `Native.exit`, which has the main `Looper` quit; `AppRunner.run` returns and
  the app is reported ended with status 0. `megler_stop` sets a flag the next
  poll sees, which finishes every activity on the main thread, and the same
  follows. An exception that reaches the top of the main thread ends the app,
  as on Android (whose default handler logs "FATAL EXCEPTION: main" and kills
  the process), with status -1. The reason, in `on_exit` and in
  `megler_last_error`, is one sentence a dialog can show: "the app stopped
  because nothing caught <the exception>, caused by <its innermost cause> (in
  <the innermost method of the app's own on its stack>), which ends an app on
  Android too". The exception and the cause are cut to 150 bytes each, causes
  in between are left out; the whole of it, with the stack, is in the log.
- **Other apps on Aurora**: Megler's `Flat` codec keeps the complete launch
  Intent and result in files under the company shared storage. Only the
  original `<activity>~<token>` request goes through the existing standalone
  launch path; a requested activity is the cold-start activity, not a second
  activity after the launcher. An activity alias remains the Intent's component
  while its target class runs and returns the result. Intent copies preserve
  the selector instead of dropping it during alias wrapping. A host acknowledgement
  accepts the request, not proof that the activity was created.
  `HostedApps` runs another package's service in the caller process with its
  own Application, class scope, resources and `hosted/<package>` data. The
  manager publishes shared APKs and component descriptions in `phone-apps`;
  `source.txt` supplies the read-only `/data/app/<package>-1/base.apk` mount.
  Megler's limits remain: base APKs up to 16 MiB, four hosted packages, no
  Google packages, providers or split-code hosting.
  Activities of a package already hosted for its services run on the caller's
  activity stack with that package's Application, class scope, resources and
  shared preferences. Exported, enabled activities whose permissions the caller
  requests are available to it; the hosted package can open its own private
  activities. Launcher requests still open the standalone app, and activities
  alone never create a host. Hosted activities do not apply launch modes.
  Exported service descriptions include inherited application permissions
  and disabled state. BIND_ permissions and permissions the caller does not
  request are refused; signer-level permission grants are not implemented.
  Hosted bindings and started services participate in Aurora background
  lifetime accounting and service cleanup.
- **The APK's files**: `Native.readApkFile` and the asset calls read the
  app's APK (0), the platform's resources (1: `framework/framework-res.apk` of
  the root, when it is there) and the app's split APKs (2 onward:
  `megler_run_config.splits_dir` and `split_apks`; "Split APKs and bundles"
  below) through `zip/mg_zip.c`; a stored file can also be had as a
  descriptor and an offset. An asset is looked for in the base and then in
  the splits, and a folder of assets is listed from all of them.
- **What is not answered yet** answers "no" in a way the framework's Java
  already handles, said once in the log for each class, with the methods that
  first asked (so that it can be told whether the app wants it or the
  framework's own start-up touched it): `megler.Web` (an empty rectangle).
  (The sensors, `megler.Sensors`, are answered now: "Sensors", below.) Also not asked of the
  shell yet: the keyboard, the clipboard (it is the app's own), sharing,
  opening a URL, insets (zero), dark mode (no), vibration.
- **Which way up.** The surface is whatever `megler_run_config` says as the
  app starts, upright or on its side, and whatever `megler_set_surface` says
  after that (its size, density and rotation: "The screen resized and turned",
  below); nothing in the driver assumes either shape. What the app *asks* for
  is known twice: before it runs, from the manifest (`megler_apk_report`'s
  `"orientation"`: the launcher activity's `android:screenOrientation` as
  `landscape`, `portrait` or `unspecified`, an alias taking its target's), and
  while it runs: the activity in front's `android:screenOrientation` or
  `setRequestedOrientation`, which `megler.AppRunner.updateOrientation` works
  out as the activities come and go and `Native.setOrientation` hands to the
  shell (`megler_display_host.orientation`) when it changes.

### An app's native libraries

An APK with `classes.dex`, a launcher activity and native libraries is the
engine `java` like one without (`mg_apk.c`), provided the libraries include
32-bit ARM ones (`armeabi-v7a`, else `armeabi`); one with only `arm64-v8a` or
x86 libraries is refused with a sentence that says so. In an app in several
APKs the libraries are in its split for the processor
(`config.armeabi_v7a.apk`): the report looks for them in every APK of the
app, and the linker takes them from whichever has them ("Split APKs and
bundles" below). The engines that are
recognised by their libraries (Unity, a NativeActivity and the rest) are looked
for first and keep their drivers -- but for a Unity game that carries Firebase's
C++ SDK (`libFirebaseCppApp-<version>.so`) with its bytecode and an activity of
its own: Firebase's C++ asks Firebase's own Java for everything, so the Java
driver runs it, the game's own UnityPlayer starting the engine (docs/STATUS.md,
"Unity": Temple Run 2).

**Two kinds of library** (`ld/mg_ld.h`, "The runtime's libraries"). The
runtime's own -- Android's `libjavacore.so`, `libopenjdk.so` and what they
need, from the Android root -- and the app's, from its APK, are loaded by the
same linker and never see each other: a `DT_NEEDED` is looked for where the
library that needs it came from and nowhere else, an import that is neither in
the importing library's own scope nor the system's is looked for among
libraries of the same kind only, and `dlopen` and `dlsym(RTLD_DEFAULT)` are the
app's. So an app may carry a `libcrypto.so` or `libicuuc.so` of its own, as
many do; it gets its own and the runtime keeps Android's. This is what
Android's linker namespaces do. The system's libraries (`libc.so`,
`liblog.so`, `libandroid.so`, `libjnigraphics.so`: the shims) are one for both.
And one exception, Android's own: Android 7 to 9 list ICU's two libraries among
the public ones (`public.libraries.android.txt`), so an app that does not carry
them may `dlopen("libicuuc.so")` and `"libicui18n.so"` and find their
functions by ICU's versioned names (`ucnv_open_60`). `dlopen` gives such an app
the runtime's copies, which libcore's start has loaded
(`bionic/mg_libdl.c`, `root_public_lib`); without the root they are not found.
MX Player's player library (`libmxvp.so`) opens both for subtitles' character
sets, and its `native_init` threw an `UnsatisfiedLinkError` when it could not:
the app's "Component files are corrupted or Android internal modules are not
compatible" message (`error_load_components`, `ActivityMessenger`). Under qemu
it now starts to its main screen. Only `dlopen`: a library that names ICU in
its `DT_NEEDED` still looks only in its own APK.

**`System.loadLibrary`** is libcore's own Java all the way to
`Runtime.nativeLoad`. `VMStack.getCallingClassLoader` gives the loader of the
class that called -- the app's `PathClassLoader` for a class of the app's --
whose `findLibrary` looks in `ApplicationInfo.nativeLibraryDir`
(`/data/data/<package>/lib`) and opens the file to see that it is there. The
Java driver has put each of the APK's libraries there as a real file when the
app starts (`place_libraries` in `mg_java.c`, `ld/mg_ld_place.c`): the class
loader needs them to exist, and so do apps -- loaders that read a library's
ELF header to load what it needs first (Facebook's SoLoader, which every React
Native app has), loaders that sum the files against the APK's entries
(ByteDance's librarian), and code that lists the folder. Real files are simpler
than empty stand-ins there with the APK's entry served when one is opened, and
cost the libraries' size on the phone's storage once.

The folder holds this version's libraries and nothing else, as Android's
installer leaves it at each install and update. A file is written when it is
not the APK entry's bytes: absent, of another size, or of another CRC-32 than
an index in Megler's data folder (`lib-index/<package>`, a line a library:
CRC-32, size, name) says the last start wrote -- the APK's central directory
has each entry's, so a start that changes nothing reads no library and writes
nothing. A file of the entry's size that the index does not name (placed by a
Megler of before the index, or the index lost) is summed once and written only
when it differs. A library that no APK of the app has any more is removed. Up
to 0.1.0.685 a file was written only when it was absent or of another size,
and nothing was removed: an update whose library kept its size (page-aligned
builds often do) kept the old one, and a library an update dropped stayed in
the folder for good -- where the linker, looking for a library by its name in
the APKs and then in that folder, found it. TikTok Lite 47.7.4 moved
`libnpth.so` and nineteen other libraries out of its APK into an archive it
unpacks itself (Zoin's `tt_lib`, in its `config.armeabi_v7a` split as
`libtt_lib.so`, 2 MB that come to 6) into `files/esolib/<version>`, and loads
them from there with `System.load` through its librarian; the older version's
`libnpth.so` in the folder was loaded instead, it registered the natives of its
own `NativeBridge` -- `nStartNativeCrashMonitor` with three strings where the
new Java's has five -- and the app ended in `Npth.init`, in its Application's
`attachBaseContext`, with an `UnsatisfiedLinkError` (0.1.0.685 on a Lumia 650,
after an update from the version with `df_bytenn` and `df_fusing`). The log's
line says what a start did -- the files written, those summed for want of the
index, those of an older version removed, by name: "java: the app's 10 native
libraries (armeabi-v7a) are in /data/data/<package>/lib (N summed against the
APK's; N of an older version's, which this one has not, removed: libnpth.so,
...)".

`JVM_NativeLoad` (`mg_dvm_jvm.c`) then loads: with no class loader (one of
the runtime's classes asked) a library of the Android root's, otherwise the
APK's of that file name -- unless the path names a file of the app's own in
its data folder, not the copy in its library folder (`mg_dl_own_library`,
`bionic/mg_libdl.c`). That file is loaded, as Android's `System.load` loads
the file it is given: a library the app unpacked or downloaded itself, under a
name no APK has or under one an APK has too (a build of the app's own, a
patch). It is not read first to see whether it is the APK's library after all:
loading it reads it once, as loading the APK's would, and loaders that unpack
an app's libraries themselves and load them by path (SoLoader's
`ApkSoSource`, ReLinker) would have every library read twice at every start.
Only where the APK stores a library of 16 MB or more as it is -- read where it
lies, it never needs its size of addresses again beside its image, as a file
read whole does -- is a copy of the entry's size summed against it, and the
APK's taken when the two are the same. Where the file is known to be another
library than the APK's of its name, the log says so ("dvm: <path> is a build
of the app's own, not the APK's <name>"). A path outside the app's folder that
names a file with something in it is loaded from that file when no APK has the
name. Native code's `dlopen` of a path takes the same file
(`g_dlopen`); up to 0.1.0.685 it looked for the name alone, and a library the
app wrote into a folder no library had come from was "not found". A library
is loaded once, by its name: a second request finds it and does not run
`JNI_OnLoad` again, even for another file of that name, of which Android would
load a second copy. The `JNI_OnLoad` that is run is the one `dlsym` of the
library's handle finds, which is how ART looks for it: the library's own, or
else that of a library it needs, breadth-first over what each needs
(`mg_ld_sym_deep`), and run then even when it has run before for another
library. Microsoft OneDrive's `libcore.so` has none, and the `libQt.so` it
needs has the one that keeps the JavaVM for both; up to 0.1.0.729 only a
library's own was run, and OneDrive ended at every start with "JavaVM can't be
null for XpJniEnv" (`libt_onload.so` and `libt_onload_dep.so`, `t_onload.c`).
Unrelated libraries are not consulted; the Java load and `FindClass` context
still belong to the requested library. What comes back when it fails is ART's sentence
(`dlopen failed: library "..." not found`, `JNI_ERR returned from JNI_OnLoad in
"..."`, `Bad JNI version returned from JNI_OnLoad in "...": N`); a library the
APK does not have at all never gets that far, and is libcore's own
`UnsatisfiedLinkError` with the class loader in it.

**The system's libraries as files.** The core answers `libc.so`, `libz.so`,
`libandroid.so` and the rest of `mg_bionic_is_system_lib`'s list itself, by
name, so on Android's they are files in `/system/lib` and here they were not.
Facebook's SoLoader looks for each system library an app library needs in
`/system/lib` (a `DirectorySoSource` on the library path) before loading the
app's, and Instagram 333 ended in `attachBaseContext` with "couldn't find DSO
to load: libz.so", a dependency of its `libdextricksmerged.so`.
`tools/dvm-android-root.sh` now puts a file of each name of that list in the
root's `lib` (read from `mg_bionic.c`, so the list is kept in one place), a
line of text that says what it is; `/system/lib` is that folder. Nothing reads
them as libraries: the linker, `dlopen` and `JVM_NativeLoad` take a system
library by its name before they look for a file, as they did. The data app's
step "system-libs" finds `libz.so`, `libandroid.so` and `liblog.so` there, no
file of a name that is not one, and `System.loadLibrary("z")`, which finds the
file through the class loader, loads.

**The linker's own entry points.** Android 8 and later's `libdl.so` is a thin
layer over the linker's `__loader_dlopen`, `__loader_dlsym` and the rest
(`bionic/linker/dlfcn.cpp`), each with the caller's address added, by which
the linker picks the caller's namespace. Facebook's `libforce_dlopen.so`
looks up `dl_iterate_phdr` and `__loader_dlopen` in `libdl.so` to open a
library as a library already loaded would; Instagram's app state logger
(`AppStateLoggerNative.registerSelfSigkillHandlers`) threw "Could not find
__loader_dlopen from libdl.so" and the app ended. `mg_libdl.c` now has them,
each the plain function with the caller's address ignored, since there are
no namespaces here. The guest test `t_loader_dl` looks them up in `libdl.so`,
opens `libc.so` and finds `strlen` through them, and is refused a library that
is not there, with an error to read.

**Binding.** A native method is looked for in this order: the C tables of the
runtime and the drivers (`mg_dvm_register`); what a library registered with
`RegisterNatives`; a function a library exports as `Java_<class>_<method>`,
then with `__<parameters>`; the fallback tables. Among libraries, a method of
a class of the app's is looked for in the app's libraries first and a method of
the runtime's classes in the runtime's; the other kind is a last resort that
ART does not have (ART looks only in the libraries of the class's own loader;
here "the app's classes" are only known where the Java driver has said so).
When two libraries of one kind export the same `Java_` name, the one loaded
first has it (ART 9: the one whose path sorts first; either way it is an
accident of the app's). A method nothing has is ART's
`UnsatisfiedLinkError: No implementation found for <method> (tried <name> and
<name>)`.

**`FindClass`** does what ART does (`GetClassLoader` in
`art/runtime/jni_internal.cc`). Inside `JNI_OnLoad` it is asked of the class
loader the library is being loaded for; inside a native method, of the loader
of that method's class; on a thread with no Java method under it -- one the
library made and attached -- of the system class loader, which knows Android's
classes and none of the app's. The last rule is a trap apps are written around
(they look their classes up in `JNI_OnLoad` and keep global references), and
keeping it is cheaper than explaining an app that works here and not on
Android. A class that is not there is `ClassNotFoundException` (through a
class loader) or `NoClassDefFoundError` (for a caller that is one of the
runtime's classes), and no class is made for the name; in every other engine a
name nothing defines is a class of the layer's own, made by being asked for,
as it always was.

**Threads.** A thread Java started, and every thread the layer runs the app
on, is attached from its first moment. A thread the app's native code made
with `pthread_create` is not: `GetEnv` answers `JNI_EDETACHED` for it until it
calls `AttachCurrentThread` (or `AsDaemon`), which gives it its
`java.lang.Thread` at once -- the name and group of its `JavaVMAttachArgs`,
or `Thread-N` in the main group -- by the constructor ART uses, and tells the
group. `DetachCurrentThread` ends that Thread as Java ends one (an exception
still pending goes to `dispatchUncaughtException`, the group forgets it,
`join()` returns). `GetEnv` and `AttachCurrentThread` take JNI versions 1.2,
1.4 and 1.6 and no other, as ART does. This holds for every engine, not only
for Java apps: it is what a library is written against.

**The NDK.** `AAssetManager_fromJava` (`drivers/mg_java_ndk.c`) gives the
assets of the `AssetManager` it is given. The app's own, the platform's and a
driver's stand-in are the app's manager, the `assets/` folders of the app's
APKs. Another package's -- what `createPackageContext` gives for the Google
Play services or microG an app hosts -- is a manager of that package's APK
and then its splits, the ones its `open()` reads from Java
(`mg_asset_manager_of` in `ndk/mg_ndk.c`, the same manager for the same APKs
each time). It was the app's assets whatever object it was given: the map of
microG's Google Maps is MapLibre's, whose native library opens the style's
sprites and glyphs with the `AssetManager` of microG's context, and
Citymapper's map (0.1.0.690) had no icons and no labels ("Failed to load
sprite: Could not read asset", "Failed to load glyph range 0-255 for font
stack Roboto Medium: Could not read asset"). The gms-host app's library reads
the stand-in Google Play services' assets so, one of a split of assets alone
among them, and finds none of the app's there.
`AndroidBitmap_getInfo`, `_lockPixels` and `_unlockPixels`
(`drivers/mg_java_ndk.c`) work on the framework's `Bitmap`: the memory is the
core's, B, G, R, A, and is turned to Android's R, G, B, A where it lies while
it is locked; every bitmap is 32 bits a pixel here and `RGBA_8888` is what is
reported, whatever its `Config` says. `ALooper_forThread` on a thread that
runs a Java `Looper` gives a looper made at that moment, and the Java message
loop runs its descriptors' callbacks between messages (`Native.
nativeLooperPoll`); a message loop nobody's native code asked about has none
and costs nothing. `AConfiguration` describes the surface the app was started
on -- density, size in dp, orientation -- and says "en", "US" for the locale
whatever Java's says. The API level is one number for the app's Java and its
native code: the framework's `Build.VERSION.SDK_INT` (34) is put into
`ro.build.version.sdk` when a Java app starts, and
`android_get_device_api_level` and `AConfiguration_getSdkVersion` read that.
`ANativeWindow_fromSurface` gives the window a `Surface` of the engine drivers'
carries, and for the framework's `Surface` of a `SurfaceView` a window of the
view's surface (of a `SurfaceTexture`, a window of the texture), which native
code draws on with EGL or in software: "A SurfaceView drawn by native code"
below.

**The JNI functions on the runtime's objects**, down the table. "app": a step
of the `natives` test app calls it from a library built by the NDK; "core":
the core's own JNI test does (`mg_dvm_tests_jni.c`); "libcore": Android's own
libraries call it all the time on the way to a running app, which is evidence
and not a test.

| Function | On the runtime's objects | Tried by |
|---|---|---|
| `GetVersion` | 1.6 | app |
| `DefineClass` | NULL and a line in the log, as on Android | nothing |
| `FindClass` | ART's rule for who asks (above); links, does not initialise | app, core, libcore |
| `FromReflectedMethod`, `FromReflectedField` | libcore's real `Method`, `Constructor`, `Field` | app |
| `ToReflectedMethod`, `ToReflectedField` | the same objects reflection gives | app |
| `GetSuperclass`, `IsAssignableFrom` | right; an interface has no superclass | app, core |
| `Throw`, `ThrowNew` | right; `ThrowNew` runs the `(String)` constructor | app, core, libcore |
| `ExceptionOccurred`, `ExceptionCheck`, `ExceptionClear` | right; one pending exception a thread, the runtime's | app, core, libcore |
| `ExceptionDescribe` | the exception and its stack as one entry of the log, left pending (Android prints through `Throwable.printStackTrace`) | app |
| `FatalError` | ends the process with the message | nothing |
| `PushLocalFrame`, `PopLocalFrame`, `EnsureLocalCapacity` | nothing to do: a reference is the object and nothing is collected; `PopLocalFrame` hands back what it is given | app |
| `NewGlobalRef`, `NewLocalRef`, `NewWeakGlobalRef` and their `Delete`s | the object itself. A weak reference never goes null, since nothing is collected | app, libcore |
| `GetObjectRefType` | global when native code holds a global reference to the object, weak when only a weak one, local otherwise, invalid for NULL. A count for each object, since a reference is the object's address; exact unless a library asks about a local reference to an object it also holds globally | app |
| `IsSameObject` | right | app |
| `AllocObject` | the object with no constructor run; for `java.lang.String` an empty string of its own, as ART gives, which a `String` constructor called on it through `Call(Nonvirtual)VoidMethod` then fills, as StringFactory's method with the same parameters (ART turns the call into that and the reference into the new string; here the object takes its contents) | app ("string-alloc") |
| `NewObject`, `V`, `A` | right; a `String` is made whole from the arguments | app (`...`), core (`A`), libcore (`V`) |
| `GetObjectClass`, `IsInstanceOf` | right | app, core |
| `GetMethodID`, `GetStaticMethodID` | initialises the class; `NoSuchMethodError` | app, core, libcore |
| `Call<Type>Method`, `V`, `A` (ten types) | virtual dispatch on the object's class; a `float` among `...` arrives as the `double` C makes of it | app: Int, Object, Void; core: Object, Int (`A`); the other types by libcore |
| `CallNonvirtual<Type>Method`, `V`, `A` | the method itself | core: Int (`A`) |
| `CallStatic<Type>Method`, `V`, `A` | right | app: Object, Int, Boolean; core: Object, Int, Long (`A`) |
| `GetFieldID`, `GetStaticFieldID` | by name and type, superclasses included; `NoSuchFieldError` | app, core, libcore |
| `Get/Set<Type>Field` (nine types) | the object's slot | app: Int, Object; core: Object, Int; libcore |
| `GetStatic/SetStatic<Type>Field` | the class's slot, the class initialised first | app: Long, Int, Object; core: Long |
| `NewString`, `GetStringLength`, `GetStringChars`, `ReleaseStringChars` | UTF-16 as the runtime keeps it; never a copy | app, core |
| `NewStringUTF`, `GetStringUTFLength`, `GetStringUTFChars`, `ReleaseStringUTFChars` | modified UTF-8, made once a string and kept | app, core, libcore |
| `GetStringRegion`, `GetStringUTFRegion` | right; a region outside the string copies nothing and is `StringIndexOutOfBoundsException` | app |
| `GetStringCritical`, `ReleaseStringCritical` | the same memory as `GetStringChars` | app |
| `GetArrayLength` | right | app, core |
| `NewObjectArray`, `Get/SetObjectArrayElement` | right; `ArrayIndexOutOfBoundsException` outside the array, `ArrayStoreException` for an element of the wrong class | app, core |
| `New<Type>Array` (eight) | right | app: Long; core: Int |
| `Get/Release<Type>ArrayElements` | the array's own memory, never a copy, so `JNI_ABORT` cannot undo | app: Int; core: Int |
| `Get/Set<Type>ArrayRegion` | right; a region outside the array copies nothing and is `ArrayIndexOutOfBoundsException` | app: all but Double; core: Int |
| `GetPrimitiveArrayCritical`, `Release` | the array's own memory | app |
| `RegisterNatives` | a name the class does not declare native is said in the log and the rest taken (Android refuses the table with `NoSuchMethodError`) | app, core, libcore (569 methods) |
| `UnregisterNatives` | does nothing | nothing |
| `MonitorEnter`, `MonitorExit` | the object's monitor, the one `synchronized` uses; `IllegalMonitorStateException` | app, core |
| `GetJavaVM` | the one VM | app |
| `NewDirectByteBuffer`, `GetDirectBufferAddress`, `GetDirectBufferCapacity` | libcore's real `DirectByteBuffer`, through the constructor it keeps for this | app, libcore |
| `JavaVM`: `GetEnv`, `AttachCurrentThread`, `AttachCurrentThreadAsDaemon`, `DetachCurrentThread` | above, "Threads" | app |
| `JavaVM`: `DestroyJavaVM` | does nothing | nothing |

`GetObjectRefType` answered "local" for everything until the table of
counts it now reads (`ref_counted` in `mg_jni.c`); the table forgets an
object once nothing references it globally, so it grows with what is
referenced, not with what ever was.

### A Flutter app

A Flutter app is a Java app: its activity (`FlutterActivity`, or the app's
own on top of it) loads Flutter's engine, `libflutter.so`, and the engine
runs the app's Dart code, compiled ahead of time into `libapp.so`, and draws
into the activity's `SurfaceView`. The APK's report took the engine's
library for an engine of its own with no driver ("there is no driver for that
engine yet"), so no Flutter app could be started. It is a Java app now, with
a note that it is built with Flutter (`classify` in `mg_apk.c`; the bundle
tests make one of the natives test app with the two libraries beside its own).

What the engine asks of the system was checked against what is here, on its
dynamic imports (a release engine of May 2026, Dart 3.12, 481 of them): an ARM library that
imports the same names, loaded with `mg_tests --load` under qemu, left eight
unresolved besides OpenGL ES and EGL (which are ANGLE's on the phone, and all
there): `readlinkat`, `symlinkat`, `utimensat`, `inotify_init1` and
`close_range` of dart:io, now there as the other `*at` calls are (the
directory descriptor not looked at), and BoringSSL's three weak
`OPENSSL_memory_*` hooks, which are meant to be absent. What it looks up at
run time: `libvulkan.so` is not there, and the engine draws with Impeller's
OpenGL ES backend instead; `AChoreographer_*` (API 29) are not, and it waits
for the display's frames through Java's `Choreographer`; `ASurfaceControl_*`
answer none. Each lookup in the system's libraries that finds nothing now
says so in the log, once (`dl: dlsym(NAME) found nothing`). The Dart VM
reads `/proc/cpuinfo` for ARMv7 and its features (vfp, neon, idiva), which
says so, as `getauxval(AT_HWCAP)` does.

The first Flutter app run here is LocalSend 1.18.2 (Dart 3.11), under qemu
over the test host's stand-in for a driver of OpenGL ES 2.0. Two answers of
the system ended it on the way. Dart's `Platform.resolvedExecutable` asks
`lstat` of `/proc/self/exe` before it reads the link, and copies as many
bytes as it was told: `lstat` said "no such file" of the link `readlink`
read, and the engine ended in `memcpy` with a length of -1; `lstat` says a
link of it now. Dart's `NetworkInterface.list` asks Linux's kernel on a
socket of `AF_NETLINK`, which was refused ("SocketException: Failed listing
interfaces", thrown at the app's start); it is answered now (see "The
network" in ARCHITECTURE.md). With both the engine says "Using the Impeller
rendering backend (OpenGLES)", takes a configuration of OpenGL ES 2 where
EGL has none of 3, starts the app's isolates and draws about eight frames a
second there; LocalSend lists the host's addresses, starts its HTTPS server
on port 53317, joins its multicast group and hears its own announcement.
The stand-in runs no shaders, so a picture taken there is the frame's clear
colour alone: what a Flutter app draws is still a phone's to show.

### A SurfaceView drawn by native code

A game whose activity is Java and whose engine is native hands the engine the
`Surface` of a `SurfaceView` and lets it draw there from a thread of its own.
Asphalt 9 does, and stayed black after its splash while
`ANativeWindow_fromSurface` gave NULL. What its `libAsphalt9.so` calls, in
order (its dynamic imports, and the code that calls them, disassembled):

1. On the main thread, in its `MainActivity.surfaceChanged`:
   `JNIBridge.NativeSurfaceChanged(surface, width, height)` calls
   `ANativeWindow_fromSurface(env, surface)` and hands the window and the size
   to the engine. Nothing in `surfaceCreated`; `surfaceRedrawNeeded` only
   signals the engine.
2. On the engine's render thread: `eglGetDisplay(0)`, `eglInitialize`,
   `eglGetConfigs` twice and `eglGetConfigAttrib` on each (a window bit in
   `EGL_SURFACE_TYPE`, OpenGL ES 2 or 3 renderable, 8888 or 565, then depth,
   stencil and samples), `eglCreateContext` with `EGL_CONTEXT_CLIENT_VERSION`
   and `EGL_CONTEXT_MINOR_VERSION`, a 1 x 1 pbuffer and a shared context for
   its loading thread; then for the window `ANativeWindow_getFormat`,
   `ANativeWindow_setBuffersGeometry(window, width, height, that format)` with
   the size it renders at, `eglCreateWindowSurface(display, config, window,
   NULL)`, `eglMakeCurrent`, and `eglSwapBuffers` each frame. When its
   resolution changes it sets the geometry again on the window it has.
3. In `surfaceDestroyed`: `NativeSurfaceDestroyed` tells the engine,
   `ANativeWindow_release` at once, and the window set to none.

It never asks the window's width or height, never locks it, and loads only
OpenGL ES functions with `eglGetProcAddress`.

`SurfaceView.getSurfaceControl()` returns a stable control. A `Surface` made
on it or a child control follows the view's existing producer. Reparenting
is deferred until `Transaction.apply()` and propagated to descendants;
already acquired native windows do not migrate. These controls do not yet
provide independent layer composition or transaction geometry.

**The window** (`core/src/drivers/mg_java_ndk.c`). For a `Surface` whose
`meglerView` is a `SurfaceView`, `ANativeWindow_fromSurface` gives a window of
the view's surface while it has one (NULL before `surfaceCreated` and after
`surfaceDestroyed`, as Android's `Surface` is not valid then), the same one
for every call while the surface lasts, each call a reference of the
caller's. Its size is the surface's (the view's `mSurfaceW` and `mSurfaceH`,
which the view sets before calling `surfaceChanged`, a fixed size included)
unless `ANativeWindow_setBuffersGeometry` asked for another, and follows it;
its format is the holder's -- `OPAQUE`, the overlay's default, is
`RGBX_8888` as Android's compositor makes it, the translucent ones
`RGBA_8888` -- until the geometry names one. When the surface is destroyed --
`EGLNative.forget`, which the view now says for every surface after its
`surfaceDestroyed` callbacks -- the window is no longer valid, for good, as
an abandoned one is on Android: its width, height, format and geometry answer
`NO_INIT` (-19), a swap of an EGL surface on it fails with
`EGL_BAD_NATIVE_WINDOW` (what Android's own `GLSurfaceView` expects when
"the window manager has closed it"), a lock is refused. It is freed when
native code lets go of its last reference, whenever that is; a surface that
comes back is a new window. The view stays reachable for the collector while
a window of it is held. Sixteen windows at once at most.

A `Surface` made on the view's `SurfaceControl` (`getSurfaceControl`, one per
view) or on a child of it (`SurfaceControl.Builder.setParent`; `Surface
(SurfaceControl)`, `copyFrom`) is the view's surface too: its `meglerView` is
that view, and so are its window, canvas and validity. GeckoView draws so,
into a child control "GeckoSurface" of its `SurfaceView`'s
(`SurfaceControlManager.getChildSurface`), and with that `Surface` of nothing
Fennec's compositor got no window, could make no EGL surface and ran out of
WebRender's fallbacks (`MOZ_CRASH(Fallback configurations exhausted)`, issue
#71). The natives app's lock view checks it (`child-window`).

**EGL on it** (`ndk/mg_egl.c`, `drivers/mg_java_gl.c`). An EGL window surface
on such a window is the window's own, and it is what a window surface made
from Java on the view is (`EGLNative.createWindowSurface`): a pbuffer of the
window's buffer size on the view's layer, made with an 8888 configuration
nearest the app's (its own first, as for the app's whole window), the view
told it is drawn with EGL (`meglerSetGL`: its hole, and where it is said with
every picture of the views), and each swap through the same `swap()` -- the
frame handed to the shell by its texture's shared handle and composed under
the views on the graphics processor, or read back and composed by the core
where the shell takes no frames, and paced at sixty a second. The context is
the app's own, made by its `eglCreateContext` in whatever version and current
on its thread; the swap asks for its version at each change of context, for
what a read-back must restore. The size: on Android a window's next buffer
has the window's size, so an EGL surface follows a `surfaceChanged` or a new
geometry at its next swap. ANGLE's pbuffers have one size each, so what the
app is given as its `EGLSurface` is an entry of the layer's, which stands for
whichever pbuffer the window has; a swap that finds the window's buffer size
changed makes a new pbuffer of it, makes it current in the old one's place
and destroys the old. `eglMakeCurrent`, `eglQuerySurface`,
`eglSurfaceAttrib`, `eglSwapBuffers` and `eglDestroySurface` are given the
pbuffer for the app's surface, and `eglGetCurrentSurface` gives the app's
back -- but `eglQuerySurface`'s `EGL_WIDTH` and `EGL_HEIGHT` are the window's
size as it is now (the size the next pbuffer will have), as Android's EGL asks
the window at each query (Mesa's `droid_query_surface`): an app that sizes
its viewport by it as `surfaceChanged` tells of a new size gets the new one,
where the pbuffer's old size kept DevilutionX's picture at 1600x1200 in the
corner of a window grown to 2560x1600 (issue #65). A swap of a surface that is not current on the calling thread is
`EGL_BAD_SURFACE`, as EGL has it. Where EGL shares the pbuffers' textures
without a keyed mutex (Mesa's), the frames go to the shell from three
pbuffers in turn (`mg_java_gl.c`, the ring, from the second swap on), and each
swap makes the next pbuffer current with the app's context: the layer's own
make-current of the pbuffer the app's surface stands for, which keeps the
app's surface current on the thread (`mg_egl.c`, `stood_for`). Up to package
841 it let the app's surface go from the thread's books instead, and an engine
that makes its surface current once and swaps on and on -- DAVA's, World of
Tanks Blitz's render thread -- had its third swap and every one after
refused as not current there: one frame of the game shown on Mesa, then a
frozen screen while it went on loading. Android's EGL loader checks no such
thing at a swap (it asks only that the surface is one); the driver's EGL does,
as Mesa's and ANGLE's do, and the app's surface is current there.
A surface destroyed while it is current on
some thread ends only when the last thread that has it current lets it go, as
EGL defers it: the layer counts the threads each surface is current on. HERE
WeGo's UI thread destroys its map's surface and makes a new one while its
render thread is still drawing a frame in the old; ended at once, the
pbuffer and the shell's texture went from under that frame and ANGLE faulted
(`Framebuffer11::markAttachmentsDirty`, packages 498 and 499). The natives
app's `texture-egl-elsewhere` destroys a surface another thread has current,
which then queries, draws on and swaps it before it lets it go. A window with
an EGL surface on it cannot be locked, and a locked one gets no EGL surface,
as on Android.

**In software.** `ANativeWindow_lock` gives a buffer of the window's own
memory, `RGBA_8888`, `RGBX_8888` or `RGB_565` as the window's format says, the
stride its width -- or `YV12` (`HAL_PIXEL_FORMAT_YV12`, which a software video
decoder asks `ANativeWindow_setBuffersGeometry` for: VLC's), laid out as
gralloc lays it out, the luma's stride the width rounded up to 16 and each
chroma plane's half that rounded up to 16, V before U, its pictures turned into
colour (BT.601, video range) as they are posted -- kept from one frame to the next (Android copies the last
frame back into the new buffer, so an app may draw only its dirty rectangle;
on a new buffer the rectangle given back is all of it). `unlockAndPost` turns
it into one of two `Bitmap`s in turn, B, G, R, A and opaque, and hands that to
the view as a whole frame (`SurfaceView.meglerPostBitmap`, which the camera's
preview uses as well), which the view draws in its place scaled to its size;
the other one is written next, so the view never draws one being written.
Posts are paced at sixty a second, as a swap is.

The threads: `ANativeWindow_fromSurface` is called on the app's main thread
(Asphalt's case) or any other; EGL and the swaps on the app's render thread,
which need not be attached to Java (the layer calls the view's `meglerSetGL`
from it, which only posts an invalidation); `surfaceDestroyed`, and the
window's end with it, on the main thread while the render thread may be in
the middle of a swap. A swap reads whether the window is still valid before
it hands the frame over, and the composition shows nothing of a layer whose
view has said its surface is gone, so a frame swapped in that moment is not
shown and the next swap is refused; the render thread then destroys its
surface when it likes. Nothing of this waits for the main thread.

**A `SurfaceTexture`'s `Surface`** (a `TextureView`'s, or one an app made on a
texture of its own) has a window of the texture: its size the texture's default
buffer size (a `TextureView` sets it to its own), `RGBA_8888`, valid until the
texture is released. Its frames go to the texture through the framework's way
in for a native producer's frame (`SurfaceTexture.meglerPostRgba`), as `MeglerEGL`'s
read-back for a `TextureView` goes in through the texture's canvas: an EGL
surface on it is a pbuffer on no view, whose frame is read back at each swap as
R, G, B, A and handed over the right way up; a software buffer is handed over as R, G, B, A (565 and RGBX
turned to it, opaque). The `TextureView` draws the texture's front buffer
scaled to its size. Read back from the graphics processor at each frame and
drawn again by the shell, this is the slow way, as it is for Java's EGL on a
`TextureView`.

**A `SurfaceTexture` consumed with OpenGL ES** (made with a texture's name, or
`attachToGLContext`: WebRTC's `SurfaceTextureHelper`, Flutter's `Texture`
widgets, a player's own shader) gets its newest frame on its external texture
at `updateTexImage`, on the consumer's thread with its context current:
whatever the producer was -- a canvas through the `Surface`, `MediaCodec`
(its picture read back into a bitmap: such a texture has no id of the
shell's), a native producer's buffer, the camera -- the frame is the
texture's front bitmap, which is turned from B, G, R, A to R, G, B, A
(premultiplied, as Android's buffers are) and put on a texture of the
layer's that the app's external texture is an EGL image of
(`mg_egl_external_upload`, as Unity's films have it: the image made at the
first frame and when the size changes, the pixels alone after that), then
flushed for the other contexts of the share group. `getTransformMatrix` is
Android's for a whole buffer whose rows are top first (t turned upside
down); `detachFromGLContext` deletes the layer's texture and image with the
context current. A frame is put there once (`updateTexImage` with no new
frame keeps the last). `updateTexImage` did nothing before: WebRTC's decoded
pictures were drawn from an empty texture, opaque black (XStreaming, issue
#88), and Flutter drew KMPlayer's subtitles' texture -- cleared to nothing by
the app, over the whole video -- opaque black over its picture (issue #77).

On the phone (package 270) Asphalt 9 had its window and swapped 28 frames a
second, every one handed to the shell, and showed nothing: ANGLE's pbuffers
are shared with keyed mutexes nobody held, so Direct3D dropped the game's
drawing and the shell's copies (docs/ARCHITECTURE.md, "Keyed mutexes"); ANGLE's
device now holds each pbuffer's mutex but while the shell copies.

What tells such cases apart on the phone without guessing: the flag
`trace-surfaces` (docs/STATUS.md, where the flags are), which every three
seconds reads back a window surface's frame just before it is handed over
and says its centre and a 4 x 4 grid of pixels, where its view last said it
is and who composes it, and what alpha the views' picture has at the same
grid over it (`00`: the hole); and `gl-compose-here`, which has the core
compose the window from frames read back instead of the shell. Without them
the log says each view's place as it is said (`java: OpenGL layer 0
(android/view/SurfaceView) is at ...`), the EGL calls for these surfaces EGL
refused (`egl: ... was refused (EGL error 0x...)`, and the swaps refused for a
surface gone or not current), and the OpenGL frames' minute lines end with who
composes and where each layer is.

Pausing the app here (the shell's `megler_set_paused`) is `onPause` alone and
destroys no surface; the surface goes when the view leaves its window (the
activity stopped, finished, or the view taken out of its layout), which is
when Android destroys it too.

Not there: attributes set with `eglSurfaceAttrib` are lost when a resize
makes the next pbuffer;
`ANativeWindow_setBuffersTransform` and `_setFrameRate` change nothing. (A
surface above the window, `setZOrderOnTop`, was composed nowhere up to package
681; it is over the views now, translucent where its format has alpha:
docs/ARCHITECTURE.md, "Surfaces over the window".)

*Tested* by the app `natives` under qemu, the window steps, twice (the shell
composing, and the core), with `trace-surfaces` on and its lines checked (the
frames' grids the quarters drawn, the views' alpha `00` over the hole): "A Java
app with native libraries" above. And by `mg_gl_tests.c`'s `test_dava_window`,
under qemu, on PC and on the desktop's x64: DAVA's render loop
(`core/tests/guest/t_eglswap.c`, from guest code where the build runs it) on
a SurfaceView's window shown by a shell that takes the frames, its surface
made current once on a render thread that swaps twelve frames, a loader
thread's shared context beside it, the window made smaller halfway; with the
stand-in's surfaces shared as Mesa's are (no keyed mutex: the ring) and as
ANGLE's (a keyed mutex). Every swap goes through, the app's surface is still
the thread's current one after, the shell has the frames in order.

### Split APKs and bundles

An app built as an Android App Bundle is installed by Google Play as a base
APK and splits: config splits for what depends on the phone -- the processor
(`config.armeabi_v7a`: the native libraries), the screen's density
(`config.xxhdpi`: the pictures) and the languages (`config.ru`: the strings)
-- and feature splits and asset packs with more code, resources and assets.
Outside Google Play they come as one file: an `.apks` (SAI's, bundletool's),
an `.xapk` (APKPure's, which may carry expansion files) or an `.apkm`
(APKMirror's: `base.apk` and `split_*.apk` with an `info.json`). Here such an app
is kept as its base and a folder of its splits, and runs as one app, as
Android runs an installed app with its splits.

App-owned split manifests contribute activities, services, receivers and
providers after the base. Own-package component queries retain the declaring
split's name. By default all split DEX files are on the app's class path.
With `android:isolatedSplits`, the base loader no longer opens them. Each
feature has one installed class loader, with the base or its `<uses-split>`
dependency as parent. A configuration split uses its owner's loader.
The native APK reader rejects invalid split graphs before startup.

App activities, aliases and main-process services, receivers and providers
use their feature's loader and context. Split JNI code uses the app's ELF
namespace; its `JNI_OnLoad` resolves classes through the feature loader.
Resources remain shared, as in the pinned Megler implementation. This
does not implement named-process feature instances or `bindIsolatedService`.
The isolated native regression is
`bash core/tests/isolated-splits/run-native.sh <Android root> <DEX fixtures>`
on a Linux host with the matching Android 9 libcore.

On Aurora, hiding the whole hosted window stops its started activities,
then sends `TRIM_MEMORY_UI_HIDDEN` to local components so they can free UI
caches. An activity that finishes the last guest window can post a replacement
during a one-second grace period. A finish requested during host Back and
explicit host shutdown keep their immediate exit path.

**Unpacking** (`megler_bundle_unpack`, `core/src/apk/mg_bundle.c`). The shell
copies the picked bundle into its library and has the core unpack it into the
base's path and a folder beside it, then removes the copy. What is kept is
what an installer for this phone would install: the split for 32-bit ARM
(never another processor's: Windows 10 Mobile runs no other), the density
splits nearest the density a Java app is told the screen has (one at or
above it, one below), the splits of the languages the shell names (English
and the phone's own), and every split of another kind. The APKs are told
apart by their manifests (the base names no split; a split names itself),
and the unwanted are left out by their file names, which keep bundletool's
`config.<qualifier>` in all three layouts, so they are never unpacked. The
splits are written as `split_<name>.apk`, Android's names for installed
splits; at most 32, which is what the framework reads. An .xapk's expansion
files are written into the app's own `Android/obb/<package>/` (or
`Android/data`), where the app finds them when it first runs; anything that
would go elsewhere is left out. The folder's `bundle.json` records what was
kept, what was left out and why; the report reads it for the ABIs of the
splits left out. The answer to the shell is the same JSON.

**The report** (`megler_apk_report_splits`) is the base's manifest with the
native libraries of every APK, the engine decided on all of them, the label
and icon looked up in every APK's resources, and the record's left-out ABIs
among `abis`: a bundle whose only native code was for arm64 is refused with
the sentence that says so, as a plain APK with only 64-bit code is. A base
added alone whose manifest says it needs splits (`isSplitRequired`,
Google Play's `com.android.vending.splits.required`) gets a note; one whose
`requiredSplitTypes` names the ABI and has no native code is refused; a
split added alone is refused as no app.

**Running** (`megler_run_config.splits_dir`, gathered with `split_apks` into
one list in `run/mg_run.c`; a split of another app is dropped). The linker
takes native libraries out of whichever APK has them, so `place_libraries`
writes the split's into `nativeLibraryDir` as it does the base's. The Java
driver opens up to 96 splits as APKs 2 onward, mounts each file beside the base as
`/data/app/<package>-1/split_<name>.apk` and answers those paths to
`Native.splitPaths`; the framework makes `ApplicationInfo.splitNames` (sorted)
and `splitSourceDirs` of them, and the app's `PathClassLoader` path. A
feature split's DEX files are added to the class path after the base's, and
the class loader finds them under the split's path (`DexFile`); a split
without code throws the `IOException` a resource-only APK throws on Android,
which `DexPathList` keeps aside. `PackageInfo.splitNames` is
`ApplicationInfo`'s. The resources are the framework's: `Resources` reads the
base's `resources.arsc` and merges every split's into the same package
(`ResTable.merge`: each configuration of a type joins the type's list,
reading its own table's bytes and strings), as Android's `ResTable` makes one
package group; a file is read from the base, else from the splits. Assets
are found in the base and then the splits, and listed from all
(`app_apk_with` in `mg_java.c`); native code's `AAssetManager` already looked
in every APK the linker has.

The components a feature split declares in its own manifest are the app's
too (`megler.Manifest`, `activities.json`), each with its split's name
(`ComponentInfo.splitName`).

**Isolated splits.** An app whose base manifest says `android:isolatedSplits`
(Chrome 158: its browser is in the feature split "chrome") has its feature
splits loaded as Android's `LoadedApk` loads them: the base's class loader has
`base.apk` alone, and each feature split a `PathClassLoader` of its own over
its APK (`megler.Splits`, made once), whose parent is the loader of the split it
uses (`<uses-split>`) or the base's. The Java driver keeps such a split off the
app's class path and tells the runtime its path (`mg_dvm_isolated_split`); the
loader that opens it gets a class scope of its own, its parent's classes first
(`child_scope_for` in `dvm/mg_dvm_art.c`), whose classes say that loader and
whose native code is the app's to the linker (`mg_dvm_library_scope`).
`Context.createContextForSplit` gives a context with the split's loader
(`NameNotFoundException` for a split the app has not), and a component of the
split is made by that loader on that context (activities, providers, services,
receivers); `ApplicationInfo.requestsIsolatedSplitLoading` says so. The
resources stay the app's one table of every split. The Java test app
`isolated` checks it. Every other app has all its splits on one loader.

Not done: `ApplicationInfo.splitDependencies`; `PackageInfo` of splits'
revision codes (zeros); a split's own resources apart from the others'.

### Drawing: `megler.Gfx` and the shell

`android.graphics` in the framework is Java over the native methods of
`megler.Gfx`: the framework's own 54, and 11 more for display lists (below). Here they are `core/src/drivers/mg_java_gfx.c`, and the drawing
itself is the shell's, behind `megler_gfx_host` in `core/include/megler.h`, whose
comment is the contract: every encoding that crosses it, and what is expected
where the framework's code, written for iOS, leaned on CoreGraphics without saying.

- **A bitmap's pixels are the core's memory**: 32 bits a pixel, premultiplied,
  bytes B, G, R, A, top row first, at an address that does not change. An
  Android `Bitmap` is plain memory that Java reads in loops and native code
  holds the address of, and B, G, R, A premultiplied is what Direct2D and WIC
  draw into and what the phone's swap chain takes. Where Android's own order
  (R, G, B, A) shows -- `copyPixelsToBuffer`, texture uploads, a native lock
  on the bitmap -- the core converts.
- **The shell draws into memory it is given** (`canvas_new(pixels, ...)`), and
  may batch or draw on a surface of its own: the core calls `flush` before
  anyone reads the pixels and `touched` after it wrote them itself.
- **The core does what needs no drawing**: making, erasing, single pixels,
  copies and plain scaling of bitmaps; save counts and the matrix (the shell is
  always handed the whole matrix); the clip's bounding box; a paint unpacked
  into a struct; a path turned from the framework's fifteen operations into
  move, line, quad, cubic and close; arcs and round corners as cubics;
  underlines; path bounds, containment and length.
- **Text as outlines.** `Paint.getTextPath` asks the shell for the outlines
  of the run's glyphs where `drawText` would draw them, alignment, scale,
  skew and letter spacing included (`megler.Gfx.txPath`, the host's
  `text_path`: DirectWrite's own outlines, `IDWriteFontFace::GetGlyphRunOutline`,
  in `player/GfxHost.cpp`), and the path holds them alone afterwards, as
  Android's does. Google Maps' legacy renderer draws every name of its map
  that way into a bitmap -- one path for label after label, stroked in the
  halo's colour, then filled -- and draws the bitmap with OpenGL ES 1. Up to
  0.1.0.684 the framework added the run's box to the path at each call,
  which no graphics processor draws as letters: the names on Transit's map
  were grey boxes (a Lumia 650).
- **A RuntimeShader's program, run on the processor.** A `RuntimeShader` is
  an AGSL program, which Direct2D cannot take. The core runs it itself
  (`core/src/drivers/mg_agsl.c`, `megler.Gfx.rs*`): the program is parsed
  when the shader is made, every uniform and input is passed on as the app
  sets it, and a paint with it is drawn by running the program over the
  bounds of what is drawn (`Paint.meglerShader(Canvas, l, t, r, b)`: the
  shape's box, a path's, the clip for text and `drawPaint`), clipped, at the
  canvas's scale, into a bitmap the packet is then filled with as a bitmap
  shader at the paint's alpha, as Skia multiplies a shader's colours by it.
  The render is kept while its uniforms, its inputs, the bounds and the
  scale stay (a list redrawn each frame does not run it again). The
  interpreter takes the AGSL of Android 13 on: uniforms (float, half, int,
  bool, vectors, matrices, arrays, `layout(color)`), `uniform shader`
  inputs and their `eval` (a `BitmapShader` with its tile modes, local
  matrix and filter mode, or another `RuntimeShader`), functions with in,
  out and inout parameters, loops, swizzles, constructors and GLSL ES's
  built-ins with SkSL's `saturate`, `unpremul`, `toLinearSrgb` and
  `fromLinearSrgb`. It runs 32 pixels at a time, each node of the parsed
  tree once for all of them, with masks where they part ways, and a picture
  of 64K pixels or more is shared among up to four threads by rows: Spotify's
  Wrapped plate, 1170x420 pixels, takes about 30 ms on one core of a PC, 9 on
  four.
  Spotify 9.1's Wrapped story cards put their text on a plate drawn with
  one: a rounded rectangle feathered at its edges, a dark fill colour (a
  plain `float4`) overlaid with a grain bitmap given as an input. Up to
  0.1.0.899 nothing ran programs here, and such a paint was filled with what
  it held that could be drawn -- here the grain itself: a box of grey TV
  noise behind the text "Ta-dam! ...". The log says the first 24 shaders
  rendered (`RuntimeShader: its AGSL program run here: WxH pixels in N ms`).
  A program the interpreter does not take (a struct, a colour filter or
  blender input, `discard`, a `main` of another form) is said once with why
  (`gfx: a RuntimeShader's AGSL program is not run here (...)`), and drawn
  as before 0.1.0.900: its first `layout(color)` uniform as a solid colour
  (issue #107, Cobo's dialog scrims and cards), else its first input shader
  if that can be drawn, else nothing (`PF_UNDRAWABLE`: issue #24, YouTube's
  buttons under a video were black pills, the paint's own colour); a
  program that runs away (a loop of 65536 turns in one run of 32 pixels)
  the same from then on. A bitmap drawn with such a paint is drawn as it is,
  as the shader does not come into that on Android either.
- **Two MULTIPLYs.** `PorterDuff.Mode.MULTIPLY` is S*D, its alpha Sa*Da
  (megler.h's MODULATE, 13); `BlendMode.MULTIPLY` (and Compose's
  `BlendMode.Multiply`) is S*(1-Da) + D*(1-Sa) + S*D, which keeps what is
  under a translucent colour (megler.h's MULTIPLY, 18, Direct2D's Blend
  effect's). Up to 0.1.0.734 the second was given the first's number: a 5%
  black drawn with it over white left a 5% black, which an opaque window
  shows black. The other blend modes Android 10 added (COLOR_DODGE to
  LUMINOSITY) are still drawn as SRC_OVER.
- **A paint's blur.** A `BlurMaskFilter` blurs what its paint fills, as
  Skia's mask filter: by a standard deviation of 0.57735 * radius + 0.5 in
  the drawing's coordinates, the shape in its own colours. The paint's packet
  carries the radius and the style (`P_BLUR`, `P_BLURSTYLE`), and the core
  draws each shape and run of text of such a paint sharp into a layer that
  the shell blurs as it puts it onto the picture (`save_layer_blur`, the
  RenderEffect's layer), as large as the shape and three deviations round it
  (`shape_call` in `mg_java_gfx.c`): directly and into a list alike, the list
  holding the layer and the sharp shape. `OUTER` and `SOLID` cut the blur
  with the shape (`DST_OUT`, and for `SOLID` the shape added by `PLUS`) and
  `INNER` puts it on the shape by a layer of `SRC_IN`, each in a layer of
  its own. The filter kept nothing up to 0.1.0.739 and its shapes were drawn
  sharp. The Google app (17.6.63) draws its Gemini glows with it: the Gemini
  screen's glowing rings and borders (drawables of a `SweepGradient` blurred),
  the waves of its voice search, AI Mode and Lens (one shape filled three
  times, blurred by eight, four and one times a radius), Lottie's blur
  effect. Data step `blur-mask-filter`. Bitmaps are drawn without the
  filter, as before; `EmbossMaskFilter` and `ShaderMaskFilter` draw as no
  filter. (Gemini's first screen on an HP Elite x3 had solid purple ovals
  beside its first suggestions and a solid pill after its headline; the
  filter did not change them. Both are the app's own colour
  `assistant_gem_sys_color_primary_container_emphasis_1`, #4d34cf at night,
  the pill's arrow its `on_primary_container_emphasis_1`: the pill is as the
  app's tokens make it, and the ovals look like capsules drawn as ellipses,
  under "Rounded rectangles" below.)
- **Rounded rectangles' radii** are scaled as Android's Skia scales them
  (`SkRRect::setRectXY`, `setRectRadii`): where the radii along a side add up
  to more than its length, all of them are scaled down by the one factor that
  makes the tightest side fit, so a tall, narrow rectangle with a radius larger
  than its width is a capsule (`rrect_fit` in `mg_java_gfx.c`, for
  `drawRoundRect`, a path's round rectangles -- `GradientDrawable`'s and
  `RoundRectShape`'s radii, `PaintDrawable` -- and a node's outline). Each
  radius was cut to half its own side, which makes an ellipse of it. The
  ovals beside the Gemini screen's suggestions (63 x some 180 pixels, an
  "arch" where its row cuts one) have elliptical ends of a vertical radius
  near 90, as such a cut radius gives; that they are rounded rectangles, and
  capsules on Android, is read from their shape and not seen: an oval drawn
  as one looks the same, and no picture of that screen from an Android phone
  was at hand. Data step `round-rect-radii`.
- **The stand-in** (`core/tests/mg_gfx_standin.c`) is for tests and is not a
  renderer to look at: a pixel is in when its centre is, curves are straight
  pieces, strokes have no joins, a gradient is its first colour, text is a box
  for each letter with fixed metrics (advance 0.6 of the size, ascent 0.8,
  descent 0.2), images are PNG only, a layer is a save with an alpha but a
  blurred layer is memory of its own, blurred in two passes at its restore.
  It is deterministic on every machine, which is what the tests want of it.
- **Display lists.** A `RenderNode`'s canvas and a `Picture`'s record what
  they are given instead of drawing it, as Android's do, and the list is
  drawn again on whatever canvas draws the node or the picture. The core
  does the recording, at the level of these natives: a recording canvas is
  a canvas of `mg_java_gfx.c` with no bitmap (`cvRecord`), which keeps its
  save count, matrix and clip as any canvas does and writes every call that
  would reach the shell into its list, with the paint unpacked, the path
  built, the matrix and the text copied. What a call refers to is referred
  to: a bitmap is drawn with the pixels it has when the list is drawn, a
  shader with the local matrix it had when it was recorded, a node drawn
  into another's list is that node (`cvDrawNode`), drawn with its list and
  properties as they are when the outer list is drawn. Each is kept alive
  by the lists that refer to it. A node's properties (place, matrix, alpha,
  clips, outline, layer) are the Java's, handed over whole (`rnSet`) before
  anything is drawn that may draw the node. The framework as it came drew
  each node into a bitmap of its size, and kept the bitmap: Compose has a node for
  every graphics layer, dozens, many as large as the screen, and Spotify
  ended with `OutOfMemoryError: Bitmap 1650x2560` (`megler/Gfx.java.members`
  declares the natives; `android/graphics/RenderNode.java` below).
  Recorded in the core and not in Java because a Java recorder would copy a
  `Paint` for every call into a heap whose collector is the slow part on
  the phone, and drawing a node would run the interpreter over every call
  of every list at every frame; here drawing a node is one native call.
  Compose records a node for each graphics layer here too, where no
  window's canvas is hardware-accelerated, but draws a layer's content
  straight onto such a canvas (its `GraphicsLayer`'s software path): under
  qemu no node or list of Spotify's reached the window, and what the
  bitmaps had cost was the recordings'. `mg_gfx_natives_tests.c` draws
  every part of a `Paint`, and Spotify's play button (a white disc and a
  glyph of a face from a file's bytes, 224 px high under a scale of 0.46),
  directly, through a list and in a node, on the stand-in and, in the
  Windows build, on the shell: the same pixels every way.

### Sberbank Online's PIN pad: the digits not drawn (0.1.0.782 to 788)

On the owner's HP Elite x3, Sberbank Online 17.15.0's sign-in screen showed
its 3x4 PIN pad with each key's small letters and none of the big digits but
the 1's; a digit showed once its key had been pressed. The pad is Compose
(`c22.o0.k`, its keys `c22.o0.i`): each key a `Box` in a graphics layer that
scales when pressed and a layer that clips it to a 20 dp rounded rectangle;
the digit a `Text` of 30 sp in SB Sans Display SemiBold (`ds_sbsans_display_
semibold.otf`, CFF outlines; line height 36 sp, letter spacing
`Float.MIN_VALUE` em) with `TextOverflow.Ellipsis`, 13 dp of padding above
and 21 dp below; the letters a `Text` at the key's bottom. At 560 dpi a key
is about 240 px high, so the digit's 126 px line gets 121 px: Compose lays it
out again with one line (its paragraph's ellipsis by height) and draws it
under a clip of the 121 px (`TextStringSimpleNode`); the letters are under
no clip of their own.

What was found not to be it, under qemu with Sber's own dex: a harness APK
(Sber's APK, its dex moved up by one and a `classes.dex` of an activity built
on Sber's `ComponentActivity` that sets a `ComposeView` with `c22.o0.k` inside
the PIN screen's keyboard theme, `t12.o.a`) draws every digit -- on the
stand-in, on the stand-in with SB Sans's own advances and vertical metrics,
with the keyboard made smaller after its first frames (the one-line layout
and the clip then happen), and drawn again from its record by Direct2D and
DirectWrite on a PC (`--gfx-replay`); DirectWrite's measures, bounds and
breaks of the font's digits through the shell's own functions are sane. The
paragraphs, the clips (`getClipBounds` is never false for them) and the
lists are as on Android. Where Megler differs from Android on this path, and
was not found to matter here: `BoringLayout.isBoring` and `make` of API 33
are signatures alone (Compose then lays every text out as a `StaticLayout`),
and `isFallbackLineSpacingEnabled` is false (Compose then pads a line by its
glyphs' ink where it reaches beyond the font's ascent or descent).

The flag `trace-text` says on the phone where a short run of text goes: the
framework who is told by `getClipBounds` that nothing is left of the clip
(`MeglerText`; Compose draws a paragraph only where there is a clip), the
core each run the first time it is drawn at a size or whenever it is left out
for an empty clip, with its place and the clip's box in pixels (`gfx: text`),
and the shell how DirectWrite laid it out, where its ink lands, the clip's box
and whether a layer clips it.

What it was (0.1.0.787 and 788 on the HP Elite x3): Direct2D on the phone's
Adreno 530. On a fresh start, nothing pressed, the 1 alone showed; with
`gfx-software` every digit did, and `no-node-damage`, `no-canvas-copy` and
`no-render-thread` changed nothing. `trace-text` found every digit handed to
Direct2D in the first frame, ink inside the clip. The flag `trace-text-gpu`
(GfxHost.cpp) reads back, for each run of 60 px or more drawn on the
processor, the light pixels of its box before and after the call: every digit
was on the processor's picture after its call and still at the present -- and
with the flag on, every digit showed on the screen, for each read-back ends
Direct2D's batch. Drawn among the frame's other drawings in one batch, a
105 px glyph run was left out; a pressed key, scaled down, drew its own. The
flag `gfx-text-outline` (glyphs filled as their outlines) showed them all too.
Glyphs of 64 px or more on the processor are filled as their outlines now
(`drawGlyphs`, kept with the run laid out); `gfx-text-glyph-runs` draws them
as glyph runs again.

### The screen resized and turned

The app's screen changes under it: a phone turned, a PC's window resized or
maximized. Android makes that a configuration change, and so does the
framework here. The contract is in `megler.h` (`megler_display_host`,
`megler_set_surface`).

- **The core.** `megler_set_surface(width, height, density_dpi, rotation)`
  keeps the surface as it now is (`mg_run_surface`, `run/mg_run.c`: the run
  config's until then); every driver reads its size, density and rotation
  there. The Java driver's `screenWidth`, `screenHeight`, `density` and
  `displayRotation` say it as it is now, and its main loop finds a change at
  its next poll, as it finds the battery's (`surface_news`): the NDK's
  `AConfiguration` is made the new size's and the framework is handed an
  event (`EV_SURFACE`, 11).
- **The configuration.** `megler.Screen` (new) does with the event what
  `ActivityThread` does with a new configuration. Every `Resources` of the
  app's (the app's, the system's, those of configuration contexts and of the
  packages it hosts: each implementation of them once, `ResourcesImpl.sAll`,
  as Android's `ResourcesManager` updates every `ResourcesImpl`) takes the screen's orientation,
  `screenWidthDp`, `screenHeightDp`, `smallestScreenWidthDp`, `screenLayout`
  and `densityDpi`, and `DisplayMetrics` the new size; the rest of their
  configuration stays, an app's own locale with it. The Application, the
  callbacks registered with it or with a context, the running services and
  the content providers hear `onConfigurationChanged`.
- **The activities.** Each activity on the screen meets the change now, a
  stopped one when it comes back (`AppRunner.ensureConfiguration`, as
  `ActivityRecord.ensureActivityConfiguration`): Back to it, a `CLEAR_TOP`
  that brings it back, the host's window shown again. One whose
  `android:configChanges` takes all that changed (and, for an app made for
  Android 3.1 or before, the screen's sizes always) hears
  `onConfigurationChanged`, which goes on to its fragments, its window and its
  action bar. Any other is relaunched (`AppRunner.relaunch`, as
  `handleRelaunchActivity`): paused, stopped, its state saved -- its views'
  too, each with an id (`Activity.onSaveInstanceState` puts the window's
  hierarchy in, as Android's does, and its framework fragments under
  `android:fragments`, each made again in the new activity's `onCreate` with
  its class, arguments, container, tag and saved state, as Android's
  `restoreAllState`; Android's own Settings came back empty after Font size
  changed, its fragment never made again) -- its retained object kept
  (`onRetainNonConfigurationInstance`: androidx keeps its ViewModels in it),
  destroyed with `isChangingConfigurations` and `getChangingConfigurations`
  saying why; then the same component made again at its place in the stack,
  with the state in `onCreate` and `onRestoreInstanceState`, the retained
  object in `getLastNonConfigurationInstance` until it resumes, and its
  lifecycle state back (resumed; paused when it was under a translucent one;
  started for a result to come). Activities it had asked for results have the
  new one as their caller. `Activity.recreate` goes the same way; it had made
  the new activity on top of the stack, resumed, whatever the old one had
  been, and dropped what it retained.
- **Sizes the resources are made for.** As Android's
  `SizeConfigurationBuckets`, a change of the screen's size, smallest size or
  layout relaunches an activity only when it crosses a size the app's
  resources are made for (`w600dp`, `h480dp`, `sw720dp`, a screen layout's
  size or length: `ResTable.meglerSizeBuckets`; `getSizeConfigurations` says
  them too). Otherwise the activity is not relaunched and, unless it takes
  the change, not told: its views are laid out again. So dragging a PC's
  window does not restart an app that has no such resources. A change of
  orientation or density always counts.
- **The windows.** Every window is laid out again at the new size with its
  insets worked out again, the views of the windows that were there before
  the change hear it (`View.dispatchConfigurationChanged`), and the whole
  screen is drawn again into a bitmap of the new size
  (`ViewRoot.screenChanged`). The pictures that follow are of the new size; the
  window of views and OpenGL frames composed in the core follows them
  (`mg_java_gl.c`, `window_resized`). An activity's window added under one
  above it in the stack goes under that one's windows.
- **The display.** `Display.getRotation` says the rotation (`Display`,
  overlaid), and `DisplayManager`'s listeners, which were dropped, hear
  `onDisplayChanged` on their handlers. A screen turned upside down changes
  no configuration: only these say it.
  `getDisplays(null)`, `ALL_INCLUDING_DISABLED` and `BUILT_IN_DISPLAYS` include
  the main screen, whose `Display.getType()` is `TYPE_INTERNAL`. Presentation,
  rear and unknown categories return no screens, as in Megler.
- **Which way up the app wants it.** The activity in front's
  `android:screenOrientation` or `setRequestedOrientation`, "behind" and an
  activity that does not fill the screen and asks nothing (translucent or
  floating) leaving it to the one below (`AppRunner.updateOrientation`), goes
  to the shell when it changes (`Native.setOrientation`,
  `megler_display_host.orientation`). It was only logged, from the window's
  first `getWindow`.

The shell's side (`ui/PlayerScreen.cpp`, `player/DisplayHost.cpp`): the wish
becomes Windows' `DisplayOrientations` for `AutoRotationPreferences` -- an app
that asks for nothing turns with the phone; a game, whose engine says nothing,
lies down as before -- and the surface follows the window once its size has
held for a poll (at once when the display turned), with the start's density
for a Java app, as Android keeps a window's density when it is resized. A
window that does not turn by itself (a PC's) and is not of the shape the app
asks for is turned, and otherwise (an Xbox's television) the app gets a
surface of its shape in its middle, letterboxed. The core's NDK drivers
follow it too (docs/ARCHITECTURE.md, "Graphics"). Tested by the screen app
("The screen resized and turned", above).

### The phone's bars

A Java app's status bar and navigation bar are the phone's own, as on
Android, where they are a window's insets. The app's surface stays the whole
screen, and the bars lie over it. The contract is in `megler.h`
(`megler_system_bars_host` and `megler_set_insets`).

- **The app asks.** At every frame `megler.ViewRoot` (overlaid, `updateBars`)
  works out which bars the top activity window wants hidden and tells the
  shell when that changes (`Native.systemBars` →
  `bars.wanted(bars)`, on the app's main thread):
  - the status bar for the window's `FLAG_FULLSCREEN` (the theme's
    `windowFullscreen` included), `SYSTEM_UI_FLAG_FULLSCREEN`, or
    `WindowInsetsController.hide(statusBars())`;
  - the navigation bar for `SYSTEM_UI_FLAG_HIDE_NAVIGATION` or
    `hide(navigationBars())`;
  - and whether the status bar is light (`SYSTEM_UI_FLAG_LIGHT_STATUS_BAR`,
    `APPEARANCE_LIGHT_STATUS_BARS`), so that its icons are to be dark.

  What the controller hides is kept by the window's decor (`megler.DecorView`,
  overlaid), which also answers before the window is attached, as Android's
  `PendingInsetsController` does. So what an app asks in `onCreate` counts.
- **The shell does it.** The player hides the phone's bars only when the app
  asks: full-screen mode (`TryEnterFullScreenMode`) for the navigation bar,
  which takes the status bar with it, or the status bar alone. A game, whose
  engine is not Java, has the whole screen as before. Over an app the status
  bar is see-through, so what the app's decor paints there (its status bar's
  colour) shows, with light or dark icons as the app's bar is
  (`ui/AppShell.cpp`, `applyFullScreen`). The player lies under the bars
  (`UseCoreWindow`). While the keyboard is up, the navigation bar comes back
  for its Back key, as before.
- **The shell tells.** `megler_set_insets(l, t, r, b)` says how many pixels
  of each edge of the surface the bars cover now. The player says it whenever
  the window's visible part changes: the bars hidden or shown at the app's
  word, the user's swipe that hides or brings back the navigation bar, a turn
  (`PlayerScreen.cpp`, `tellInsets`). The core keeps it, also for an app
  that has not started yet. `Native.insets()` gives it to the framework,
  whose decor keeps the content off the bars, and the app lays itself out
  again. Until then nothing was said, and the shell kept every app in full
  screen whatever it asked.

- **What the decor keeps off.** As Android decides a window's
  `fitInsetsTypes`, each bar by itself (`Window.meglerFitsStatusBar` and
  `meglerFitsNavigationBar`, overlaid members). The decor does not keep the
  content off a bar the app lays out under:
  - `setDecorFitsSystemWindows(false)` or `FLAG_LAYOUT_NO_LIMITS`, for both
    bars;
  - `SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN` or `FLAG_TRANSLUCENT_STATUS` for the
    status bar;
  - `_LAYOUT_HIDE_NAVIGATION` or `FLAG_TRANSLUCENT_NAVIGATION` for the
    navigation bar.

  A flag counts whether it is set on the decor, in the window's attributes,
  or on any view of the window. The other bar's inset is passed on to the
  app's views. The log says what the decor decided and why ("decor of ...:
  keeps the content off the status bar ..."). The phone has no display
  cutout: the framework was written for an iPhone, with a notch at the top,
  and the top inset reached apps as a cutout that outlived the decor's
  consuming the insets. An
  app that keeps off a cutout itself, as Instagram does, then kept off the
  status bar twice.

  A view marked by `makeOptionalFitsSystemWindows` (ViewGroup's marks its
  children too) that fits system windows applies no insets while its window
  is laid out under the bars (`SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN`,
  `_LAYOUT_HIDE_NAVIGATION`, or the decor not fitting), as Android's default
  content insets applier decides. AppCompat marks its own content root so
  (`FitWindowsLinearLayout`); it was padded by both bars inside Instagram's
  window, which keeps off them itself, and the feed had an empty band at the
  top and the bottom. The flag `trace-views` shows such padding.

Tested in the data app (both runs). Told that the bars cover 60 pixels at the
top and 90 at the bottom, its content moves down by 60 and shrinks by 150.
Then it hides the status bar by its window's `WindowInsetsController` (by
reflection: it is built against API 29), shows it, hides both bars by its
decor's system UI flags, and clears them. The test hears 0 at the first
frame, then 1, 0, 3, 0.

### The screen's brightness

The screen's brightness is as Android's window manager makes it: the
`screenBrightness` of the topmost window that sets one
(`WindowManager.LayoutParams`: a video player's, a QR code's, a boarding
pass's), else the level Android's own Settings set for every app. The
contract is in `megler.h` (`megler_display_host.brightness`).

- **The app asks.** At every frame `megler.ViewRoot` (`updateBrightness`)
  works out the level, 0 to 1 or -1 for the phone's own, and tells the shell
  when it changes (`Native.setBrightness`).
- **The level for every app** (`megler.Brightness`) is kept in the apps
  folder's `defaults.ini`, as the look is: `brightness=` (0 to 255,
  `Settings.System.SCREEN_BRIGHTNESS`) and `brightness_mode=manual` while it
  holds; without it Adaptive brightness is on, and the phone's own brightness
  stands. Only an app of the platform's own writes them through
  `Settings.System`, as Android lets only the system and `WRITE_SETTINGS`.
  An app reads them again as its window comes back to the screen.
- **Android's Settings** opens SystemUI's brightness dialog at Display >
  Brightness level (`SHOW_BRIGHTNESS_DIALOG`). Megler had none, and Settings
  ended on the `ActivityNotFoundException`. `megler.AppRunner` now shows
  Megler's own: a slider at the screen's top, from Android's dimmest (10) to
  255. The screen follows it as it is dragged, and the level is kept when it
  is let go. `PowerManager`'s range of the setting is Android's (10 to 255,
  102 by default). It was 0 to 0, and Settings' percentage divided by it.
- **The shell does it.** The player holds the level with Windows'
  `BrightnessOverride` of the app's view (`player/DisplayHost.cpp`). Windows
  applies it only while that view is active, as Android holds a window's
  brightness only while it is in front. Where the screen has no such control
  (a PC's monitor), the shell's log says so and nothing changes.

Tested in the data app (`screen-brightness`): the setting's default and
range, an app's own write refused, the store's level read through
`Settings.System`, and a window's own `screenBrightness` of 0.25 then none.
The test's stand-in for the shell hears 25 and then -1.

### The phone's settings

A phone's settings are the phone's, not an app's. On Android one store holds
them, which every process reads and only the system and Android's own Settings
write. Megler keeps them in one store too: `defaults.ini` of the apps folder
every package of Megler's shares (`megler.Defaults`), each under Android's own
name, beside the look, the brightness, the location switch and the default
apps (`android/provider/Settings.java`, "the phone's own settings").

- **What it keeps.** USB debugging and Developer options (`adb_enabled`,
  `development_settings_enabled`: the adb daemon of every app's process reads
  this file itself, docs/ADB.md), airplane mode, Sleep (`screen_off_timeout`),
  Stay awake (`stay_on_while_plugged_in`), auto-rotate
  (`accelerometer_rotation`), the clock's switches (`auto_time`,
  `auto_time_zone`, `time_12_24`), Show taps, Pointer location, Don't keep
  activities, Display size (`display_density_forced`), the streams' volumes
  but the media streams' (`volume_ring`...: the media volume is Windows', see
  "Windows' volume" below), Show layout bounds (the system property
  `debug.layout`). Until one is set, it is Android's default, but Sleep, which
  is 30 minutes (before, the screen stayed on while an app ran), and the
  24-hour format, Megler's as before. Date & time's "Use locale default" is
  kept as none (an empty value), and the locale's format is had.
- **Who writes it.** Only an app of the platform's own (Android's Settings).
  Any other app's write gets Android's SecurityException
  (WRITE_SECURE_SETTINGS, or WRITE_SETTINGS for System's). The volumes are
  `AudioManager`'s, which any app may set, as on Android.
- **Who is told.** A write tells this process's observers, and what acts on
  the setting here (`megler.PhoneSettings`), at once. One watcher of the store
  tells the observers of the other processes within half a second. The first
  observer of one of these settings starts it, and so does the first sound an
  app makes. An app that comes to the front looks again too.
- **What acts on it, in every app.**
  - Auto-rotate off holds an activity that leaves its orientation to the user
    in the phone's natural one (`AppRunner.updateOrientation`). One that asks
    for the sensor still turns, as on Android.
  - The 24-hour format is `DateFormat.is24HourFormat`'s.
  - The streams' volumes are gains of the mixer for every voice of each stream
    (`megler.Audio.streamGain`, `ndk/mg_audio.c`). `AudioTrack`, `MediaPlayer`
    and `SoundPool` say their stream (their stream type, or their attributes'
    usage). Native code's sound is music's. Windows' own volume stays over it.
    The media streams' gain is 1: their volume is Windows' own.
  - Sleep, Stay awake while charging, and the windows that keep the screen on
    (`FLAG_KEEP_SCREEN_ON`, `View.setKeepScreenOn`) decide whether the screen
    stays on while an app runs (`megler_display_host.keep_awake`). The shell
    holds its DisplayRequest until told false. Then the phone's own timeout
    turns the screen off.
  - Display size gives every app the density chosen
    (`Native.setDensityDpi`: `DisplayMetrics`, `Configuration.densityDpi`, the
    sizes in dp, native code's AConfiguration). A running app meets the change
    as it meets the screen's own changes. `IWindowManager`'s
    `getInitialDisplayDensity` is the screen's own, so Settings offers
    Android's sizes for it.
  - Show taps draws the fingers over every window (`megler.ViewRoot`).
    Pointer location draws their paths, the lines through them and the bar of
    numbers at the top, as Android's PointerLocationView. Show layout bounds
    draws every view's bounds (`ViewGroup.dispatchDraw`).
  - Don't keep activities makes a stopped activity again from its saved state
    as it comes back (`AppRunner.ensureConfiguration`). Android destroys it as
    it stops.
- **What Windows keeps to itself.** Airplane mode, as Settings writes it (or
  `ConnectivityManager.setAirplaneMode`), turns the Wi-Fi and Bluetooth
  radios off in the process that wrote it (and back on after, those that
  were on), and tells the user that Windows lets no app turn off the mobile
  network. A date, time or zone set by hand
  (`AlarmManager.setTime`, `setTimeZone`) is said to be Windows' own, and
  nothing changes. The saved Wi-Fi networks are Windows' profiles
  (`megler_wifi_host.known`): Settings lists them, and Forget is refused with
  the reason. A paired device's rename is Megler's alias for every app
  (`BluetoothDevice.setAlias`), as Windows lets no app rename it.
- **The screen lock** Settings sets is kept as its lock settings service
  keeps it (`PlatformInterfaces.LockSettings`): the credential's kind and a
  salted PBKDF2 hash of it, never the credential, and Settings asks for it
  before it is changed. It locks nothing. Windows locks the phone with its own
  PIN, and the user is told so as a lock is set.
- **The keystore** (`PlatformInterfaces.Keystore`, Android 9's keystore
  daemon as `android.security.KeyStore` reaches it) is unlocked, as Android's
  is once the phone's user has unlocked it. What it keeps is in Settings' own
  folder, which Windows guards with the phone's lock. The VPN profiles Settings
  saves and the lockdown VPN's name are kept there by uid and name, and
  answered as keystore answers. Before, every call answered nothing, and the
  VPN dialog ended at its `isUnlocked` ("AssertionError: 1", 0.1.0.799). A
  profile is kept and listed, and Connect does nothing: Megler has no VPN of
  its own (`startLegacyVpn` answers nothing).
- **Data usage** has a statistics service with nothing counted
  (`PlatformInterfaces.NetStats`). Settings' Data usage, started by its
  intent, ended on the missing session before.

The data app's `phone-settings-store`, `stream-volumes`, `lock-settings`,
`keystore-platform` and `density-stable`, the Bluetooth app's `alias-set` and the Wi-Fi app's `saved`
check them, beside `global-switches` (docs/ADB.md).

### The keyboard

A Java app's text fields are edited with the shell's touch keyboard. The
contract is in `megler.h` (`megler_keyboard_host` and the four `megler_text_*` /
`megler_keyboard_*` functions); the core's half is in `mg_java.c`, onto the
framework's own input-method glue (`megler.InputMethods`, which talks to the
focused view's `InputConnection`).

- **The app asks.** `megler.Native.showKeyboard(show, inputType, imeOptions)`
  becomes `keyboard.show(kind, flags, enter)` or `keyboard.hide()`. Android's
  two words about the field are turned into three the shell can use: what is
  typed (text, number, phone, e-mail, URL, password, numeric password, date),
  flags (several lines, no suggestions, capitals, signed, decimal), and what
  Enter does (a new line, Done, Go, Search, Send, Next, Previous). **Both are
  called on the app's main thread**, from inside the framework, and must
  return at once. `show` comes again for the same field -- the field that
  has the focus touched (at the touch and at its click), an app's own
  `showSoftInput` -- and since 0.1.0.699 it says so: when the keyboard is up
  for that very input connection and kind, and the field's selection and
  length are as the keyboard left them, it is
  `megler.Native.showKeyboardAgain` and the shell hears
  `MEGLER_KEYBOARD_F_AGAIN`, at which it leaves its keyboard alone with what
  it is composing. Any other `show` begins afresh: another field, a restart
  (`setText`, `setInputType`, `restartInput`: a new connection), a cursor
  moved by a touch or by the app, a view that is no `TextView`, the keyboard
  closed since (`megler.InputMethods.ask`, in the overlay). Before, the shell
  could not tell the two and began afresh at every one, which ended whatever
  a Chinese or Japanese keyboard was composing (issue #7). The test touches
  the field that has the keyboard where its cursor is, types, touches it
  again (once more each time) and then at its beginning (afresh).
- **The shell tells**, from any thread: `megler_text_commit` (typed text),
  `megler_text_key` (Backspace, Enter, Delete, the arrows, Home, End),
  `megler_keyboard_closed`, `megler_keyboard_height`. Each is queued and reaches
  the app on its main thread with the next turn of its message loop
  (`Native.pollInput`, 8 ms at most), in the order of the calls. Text,
  Backspace and Enter go to the framework as the strings its
  `InputMethods.deliverPending` reads (`t<text>`, `d`, `e`, `h` for "put
  away"), one for each "text is waiting" event, so that they stay in order
  with the keys that go as key events (Delete, arrows, Home, End: Android's
  `FORWARD_DEL`, `DPAD_*`, `MOVE_HOME`, `MOVE_END`, which the framework's
  `ArrowKeyMovementMethod` and key listener handle). The height is the fifth
  number of `Native.insets()`, the framework's keyboard inset.
- **Enter** is decided as Android's own keyboard decides it (LatinIME's
  `CODE_ENTER`), not by whether the field has lines. Where the field set
  `IME_FLAG_NO_ENTER_ACTION` ("Enter is no action here", which a `TextView` of
  several lines sets, as Android's does) the core sends the text "\n". Anywhere
  else it sends `e`, and `InputMethods.enterAction` makes it the field's
  action: the id of its own label for the key, or its `IME_MASK_ACTION`
  (unnamed: Done), and a new line only for `IME_ACTION_NONE` (a web page's
  text area). A field of several lines may keep an action: Google Play's search
  box (54.3) has lines and Search, and until 0.1.0.794 `e` typed a new line
  there, because `InputMethods` made one in any field of several lines without
  the flag. The Enter key a `TextView` sends for its action carries
  `FLAG_EDITOR_ACTION`, as Android's does, and `TextView.onKeyDown` never types
  such a key into the text (nor takes it as a click, unless the view has a
  click listener).
- **Typed text goes where the field's own code leaves the cursor.** The
  framework's `BaseInputConnection` puts the cursor at the end of what is
  replaced before the text goes in, as Android's `replaceText` does, so that
  it moves with the edit and a `TextWatcher` that rewrites the text and puts
  the cursor itself has the last word. It used to put the cursor after the
  edit, at the replaced range's start plus the text's length: WhatsApp's phone
  number and code fields, which put dashes in as one types, had the cursor
  put back before the dash just added, and the next digit went in there, the
  digits out of order (package 481). The data app's "input-format" step types
  seven digits into a field that puts in two dashes, and a Backspace.

Tested in the demos app (`Typing`: four fields; 28 checks): a touch of a field
asks for the keyboard with the right kind, flags and Enter for each of the
four, on the app's main thread; "Hello" arrives; Backspace takes one letter
from the text and a fifth of the text-coloured pixels from the field (585 to
468: the stand-in draws a box a letter); two arrows left, then "X": "HeXll"
with the cursor at 3; Home and two Cyrillic letters; End, Delete (nothing),
"!"; Home, Delete; Enter is the field's action 6 (`IME_ACTION_DONE`); "4" and
"2.5" in the number field; a password; "one", Enter, "two" in the note is
"one\ntwo"; the keyboard's height and "put away" leave the app running and a
touch asks again; Back takes the screen away and `hide` is called.

The test also covers the order a phone's shell uses: the keyboard's height
comes in before anything is typed, and 0 after Done has put the keyboard
away.

**Where typed text went, in the log.** On the phone typed text has not yet
been seen to reach a field. The shell's log says whether its hidden box took
the focus and whether typing reached the box and was sent on. The core
(`push_text` in `mg_java.c`) says once that the first thing the keyboard sent
reached it and was queued for the app's main thread, or that it was dropped
because no Java app runs or the queue is full. The overlay's
`megler/InputMethods.java` says what happened to it next, without the text
itself. Once per run, the first thing the keyboard sends gets a line that
names the view with the focus (or none), says whether that view gave an input
connection, and for a `TextView` gives its text's length before and after. If
the window's focused view (the one keys go to, `ViewRoot.keyFocus`) is a
different view, the line names it too. After that a line is written only
when something changes: text arriving while no view has the focus, or while
the focused view has no input connection, and text reaching a field again.
For example:

    java: the first thing the keyboard sent (text) reached the core and waits for the app's main thread
    I/Megler: keyboard: the first thing the keyboard sent, typed text (1 character), finds no view with the focus: it goes nowhere
    I/Megler: keyboard: typed text (5 characters) now goes to android.widget.EditText, which has the focus and an input connection; its text was 0 characters long and is 5 now

The demos test checks all three lines. The app runner's script (`mg_tests
--java app`) can type too: `type:TEXT`, `textkey:N` and `kbd:PIXELS`. In
QuickShortcutMaker 2.5.0 under qemu, a tap on its search field, the
keyboard's height, "abc", Backspace and "Z" leave "abZ" in the field, and the
log says the text went to `android.widget.EditText` (0 characters, then 3).
No reason was found in the core or the framework why the phone would lose
typed text that this path delivers under qemu. The next phone log will show
at which of the three steps it goes missing.

**What a password field got, in numbers.** Facebook said a password was
wrong that the user had typed right (package 484), and its field shows dots.
Two lines say, without a character of it, whether the field got what was
typed. The shell, when a field is left or the keyboard put away, counts what
the keyboard did there: `player: in that field (kind 5) the keyboard typed N
characters and took back K by Backspace keys and T by changes to its text`,
and how often a key and a change came within 0.2 s of each other (one
Backspace told twice would take back two characters). And
`InputMethods` keeps, for a password field, what the keyboard's text and
Backspaces make of the field's text, typed at its end, and when the field is
left or its Enter pressed says whether the field holds that: `keyboard: the
password field ... holds what the keyboard typed (N characters)`, or holds a
different number and not what was typed. The demos test types "pw", a
Backspace and "w" into its password field and checks the first.

**The shell's text service, and a keyboard that composes (0.1.0.699, issue
#7).** The shell (`app/Megler/ui/PlayerScreen.cpp`) is a text field to
Windows: a `CoreTextEditContext` whose text is what the keyboard typed since
the field was asked for, after a fixed beginning. The contract carries no
composing text: what a Chinese, Japanese or Korean keyboard composes reaches
the app as it is typed, and is taken back by Backspaces and typed again as
the keyboard changes it, a candidate chosen at last the same way. That needs
the composition to live until the user ends it, and until 0.1.0.699 the shell
ended it at every `show`: the text service's focus was left and taken again,
whatever was asked. Now:

- `show` with `MEGLER_KEYBOARD_F_AGAIN`, while the text service has the
  field: the keyboard is shown and nothing else.
- `show` for a field of the same scope while the text service has the focus
  (another field, or the same with its text or cursor changed): the text is
  begun afresh (`NotifyTextChanged`), the focus kept, so the keyboard no
  longer goes and comes between two fields of a kind.
- Otherwise as before: the focus left, the scope set, the focus taken.
- The text is not begun afresh (grown past 200 characters, or deleted into
  its beginning) under a composition, but when it is over.
- `LayoutRequested` answers as Microsoft's custom edit control sample does:
  screen coordinates in raw pixels, the control the app's picture, the text a
  line high where the app was last touched (it was the window's top row, one
  DIP high, unscaled). `SelectionRequested` gives both ends of the selection
  as the keyboard set them.

None of it could be tried where the fault is: there is no Windows 10 Mobile
and no keyboard that composes at this PC, and which of these ended the
reporter's compositions, if any, is not known. So the log says it. Each field's
counts end with `it composed N times (K canceled)` and `the app asked for the
field once more M times`; `player: the keyboard's language is ja` is said when
it changes; and a trace, `player: composing: ...`, at most 200 lines a run and
in numbers only (positions and lengths, never a character), is opened by a
keyboard language of zh, ja or ko, by a character of such a script typed, or
by the flag `trace-keyboard`. It tells every change of the text with what the
app got for it, the selection, where a composition begins and ends (and
whether canceled), every asking of the app's and what the shell did for it,
the pane coming and going with its height, the focus taken by Windows, the
Backspace and Enter keys, and the text begun afresh. The flag
`keyboard-refocus` is the old way, the focus left and taken again at every
asking, to tell the two apart on a phone.

What was tried is the plain typing, at a PC with the x64 package and its
hardware keyboard, in the WebView test app's field: the letters arrive through
the text service, Backspace takes them back, and a second tap in the field is
answered `the app asks for a field of the same kind ...: its text afresh, the
focus kept`, the typing going on after it. (The arrow keys of a hardware
keyboard do not reach an app, now as before: the shell's key handler knows
Enter, Backspace and Escape.)

**What the keyboard does to a window is Android's.** The window's
`softInputMode` decides (`adjustMode` in the overlay's `megler/ViewRoot.java`):

- **adjustResize.** An activity's window gets the keyboard in its insets, and
  the decor keeps the content above it. A dialog is measured to fit the
  screen above the keyboard and placed there by its gravity (centred, as a
  rule). Its views get no keyboard inset, because none of the dialog is under
  the keyboard.
- **adjustPan.** The window keeps its size and place and is moved up (`mPan`).
  It moves only as far as brings the focused view's bottom edge to the
  keyboard's top, and no further than brings that view's top edge to the
  screen's top. The pan is worked out at every frame, since the focus can
  move without a layout.
- **adjustUnspecified.** Resize when a view of the window is a scroll
  container (a `ScrollView`, a list, or a view set so with
  `setScrollContainer`, which the overlay's `View` now keeps); pan when none
  is.
- **adjustNothing.** Nothing.

A dialog's theme (`Theme.Material.Dialog`) says adjustPan. An activity's
window now takes the manifest's `android:windowSoftInputMode` (the overlay's
`Activity.getWindow`, as `Activity.attach` does on Android).

What was wrong before, on the phone: Apktool M's search dialog had its field
above the screen's top edge while the user typed into it (0.1.0.145, a
keyboard over 513 of 1280 rows).
- Every dialog was laid out against the whole screen and then placed by
  gravity in the part above the keyboard. A dialog taller than that part
  went off the top.
- A dialog (`TYPE_APPLICATION`) also got the keyboard as an inset. A view
  that fits system windows turned it into padding, and that made the dialog
  taller still.
- Every activity was resized, whatever it asked.

Tested in demos ("dialogs and the keyboard", `KeyboardDialogs`; 39 checks),
with a keyboard over 500 of the 800 rows:

| dialog | mode | before | after |
| --- | --- | --- | --- |
| field at the top | resize | window 24 to 276, centred in 300 | the same |
| field at the bottom, 492 rows high | pan | centred anyway: window -96 to 396, field 320 to 380, under the keyboard | moved up 330: field 240 to 300, window -176 to 316 |
| field in a ScrollView | unspecified | resized | resized: window 24 to 276 |
| the theme's own mode | pan | resized | moved up 50: field 240 to 300 |

Once the keyboard is put away, each dialog is back where it was.

**From one field to the next.** An app that moves the focus to another field
often puts the keyboard away for the one it leaves and asks for it again for
the next at once (React Native's text inputs do), or the next field is of
another kind, for which the shell leaves the text service's focus and takes
it again. Windows tells of the keyboard's going only after the asking, and
the shell took that for the user's putting it away: the app was told the
keyboard was gone, and the keyboard's coming back was put away again "though
the app had not asked for it" -- Discord's password field, after its e-mail
field, never had a keyboard (0.1.0.573). A going Windows tells of within 0.7 s
of the shell's own (`ownHide_`, `ui/PlayerScreen.cpp`), while the app wants
the keyboard, is now taken for that: the keyboard is shown again for the field
that asked, and the log says so once ("player: the keyboard went as the app
moved from one field to another, and comes back for the field that asked for
it"). Not tried on a phone yet.

**A field the app sets back, and the cursor it is told of (Gemini, 0.1.0.739).**
On an HP Elite x3 the letters typed into the Google app's Gemini field came out
in reverse, each before the ones typed. That field is a view, not Compose: the
Google app's `RobinTextInputEditText` (17.6.63), a Material `TextInputEditText`
whose `onSelectionChanged` keeps the cursor for its input controller, and whose
controller applies its state to the field after every character: `setText` of
the very text and `setSelection` (its `aucl.a`), and `setText` restarts the
input. Two things here were not as on Android:

- An edit told the span watchers nothing of the spans it moved
  (`SpannableStringBuilder.replace`), so a TextView's `onSelectionChanged` did
  not follow the cursor as text was typed: an app that keeps the cursor as
  `onSelectionChanged` says (Gemini's field does) kept it where the field had
  been touched. Now they are told, after the text watchers, as Android's
  `sendToSpanWatchers` tells them. Data step `selection-follows-typing`: three
  characters through an EditText's input connection are told as 1,1 2,2 3,3,
  and a field set back after each with the cursor it was told gets "abc"
  (it got "cba").
- Each restart asked the shell for the keyboard afresh, and the shell began
  its text anew (`startKeyboardText`): after every letter the phone's keyboard
  was told that what it had typed was gone. A restart of the field the keyboard
  is up for is now asked a turn of the message loop later (once the app has
  put its cursor back), and once more as it is (`MEGLER_KEYBOARD_F_AGAIN`) when
  the field's text and cursor are as the keyboard left them, the text compared
  whole (`megler.InputMethods`). The demos test types "a", "b", "c" into a
  field that is set back so a turn later: the text comes in order and the
  keyboard is asked for it once more three times and never afresh.

Which of the two reversed Gemini's text on the phone is not known: Gemini needs
a signed-in account, which no test here has, and no Windows 10 Mobile keyboard
can be tried at this PC. Neither was seen on a phone yet. The shell's flag
`trace-keyboard` says, in numbers only, every change the keyboard makes and
every asking of the app's.

Neither was it: with both, 0.1.0.741 still typed "cba". The phone's
`trace-calls` of `android.text.Selection`, `ArrowKeyMovementMethod` and the
field's class showed the text set again some 0.6 s after each letter, a new
text without a cursor that `ArrowKeyMovementMethod.initialize` put at 0, and no
`setSelection` after it. The controller (`arlw.u`) sets the field's text back
(`aucl.a`, `setText` and `setSelection`) only when the field is off screen
(`getGlobalVisibleRect`) or its text is not the controller's, which on the
phone it never was; but it sets the field's text appearance after every change
(`aroe.d`), and `setTextAppearance` with a `textAllCaps="false"` (the app's
`TextAppearance.Assistant_Gem...BodyL`; AppCompat's text helper calls
`setAllCaps(false)` for its own `textAllCaps` as well) called `setAllCaps`,
which set the text again whatever it was. Android's `setAllCaps` goes through
`setTransformationMethod`, which sets the text again only for another
transformation, and its `applyTextAppearance` turns all caps on, never off:
now Megler's too. And a text set or set again tells `onSelectionChanged` where
its cursor was put, as Android's `spanChange` tells of the selection's spans
put on a text (Gemini's field keeps the cursor it is told). Data step
`text-appearance-keeps-cursor`: "a", "b", "c" typed with the appearance set
after each give "abc" with the cursor at 3 (they gave "cba").

**The keyboard's coming and going is an inset animation** of
`WindowInsets.Type.ime()`, run through the views' callbacks
(`View.setWindowInsetsAnimationCallback`) as Android 11's `InsetsController`
runs it (`megler.ViewRoot`, `ImeAnimation`): `onPrepare` with the insets as
they were; the window's new insets (`onApplyWindowInsets`) and its layout;
`onStart`, at the end of that frame, with the bounds -- none and the
keyboard's height; `onProgress` at each frame of its 250 ms with the insets at
that point (decelerating); `onEnd`. A `ViewGroup` hands each call on to its
children unless its own callback's dispatch mode is `DISPATCH_MODE_STOP`, and
a new change ends the one running. `WindowInsetsAnimation` and its `Bounds`
were stubs that kept nothing (an overlay now), and the callback was never
kept: AndroidX's `WindowInsetsAnimationCompat` uses these on Android 11 and
later (Megler says 14), and React Native's keyboard controller
(`react-native-keyboard-controller`, which Discord's login and registration
screens are built on) moves what is above the keyboard only as such an
animation tells it. The log says the first one: "MeglerViews: the keyboard
comes as an inset animation of 250 ms to the views' callbacks". The demos
app's typing screen has a callback that says each call, and the test checks
them when the keyboard comes up.

**Not there:** composing text (a keyboard that composes sends each piece when
it is final), the selection handles and the copy and paste bar (the
framework's), and telling the shell where the cursor is on the screen.

### Permissions

An app's permissions are Android's runtime permissions, as a phone of Android 6
and later has them (`megler.Permissions`; before, every permission was granted
whatever its name and nothing was asked of anyone). For one permission:

- not in the manifest, or asked for only up to an Android before the one Megler
  says it is (`android:maxSdkVersion` below 34: `megler.Manifest` leaves it out,
  as Android's package parser does): denied;
- not dangerous -- normal, signature, the app's own, the special ones
  (`SYSTEM_ALERT_WINDOW`, `REQUEST_INSTALL_PACKAGES`), whose Settings screens are
  Megler's to answer: granted with the install;
- dangerous, of an app that targets Android 5.1 or older (or has no
  `<uses-sdk>`), or of Google's own packages (Play Store, Google Play services,
  its services framework), which a phone has as system apps: granted with the
  install -- unless the shell says the group is denied for good, the user's
  Don't allow in the app's App Permissions, as Android's settings revoke an old
  app's permission;
- any other dangerous one: its group's (Android 14's groups), as the shell keeps
  it (`megler_system_host.permission`, `Native.permission`): granted, denied
  (`shouldShowRequestPermissionRationale` true, the app may ask again), denied
  for good (Windows' own no, a second no, or the user's Don't allow in the
  app's App Permissions), or undecided (never asked, or asked every time and
  not yet in this run).

`requestPermissions` (an activity's or a platform `Fragment`'s) settles what
those rules settle and asks the shell, on a thread of its own, for each group
that is undecided or denied once, one after another; the answers come to
`onRequestPermissionsResult` on the main thread, the activity paused around
them and resumed after where an answer changed (Android's permission dialog
is an activity over the app's), not where none did, so that an app that asks
again in `onResume` when it is told no does not ask for ever. A second request
while one is answered is told at once that it was cancelled, as on Android.
`checkPermission` and its kind (`ContextImpl`), `PackageManager.checkPermission`,
`getPackageInfo`'s `requestedPermissionsFlags` and `getPermissionInfo`'s
protection level say the same. What the shell said of a group is kept until the
app comes back to the front (`AppRunner.hostPause`), where the user may have
changed Windows' settings meanwhile.

Google Play services' and its services framework's own contexts (`MicroG`,
`Gsf`) hold every permission, as their system apps do on a phone: their checks
of themselves are theirs, not the app's. `megler.Phone` gives the phone's
messages and calls to the app as it holds them. The location (`LocationService`)
has Windows ask the user only for an app that holds a location permission:
`isProviderEnabled` asked Windows in the background, and Google Play services in
an app that never wanted the location asks it of every provider, so Windows
asked such an app's user for the location. Nothing else is refused where an app
did not request a permission it was not given: the camera, the microphone and
the files are Windows' to refuse, as before (an app that opens the camera
without requesting it has Windows ask, the first time).

The shell (`player/PermissionHost.h`) decides a group three ways: the camera,
the microphone and the location by Windows' privacy settings of the app's own
package, and Windows' own question when the app requests one; the storage, the
media, the text messages, the phone and the call history by Megler's own
question (Allow, Don't Allow), kept in the app's settings, a second no for
good; and the contacts, the calendar, the body sensors, notifications and
physical activity granted with no one asked, since Megler gives an app none of
those of the phone's, and nearby devices likewise, which are Bluetooth LE's
("Bluetooth LE" below), Windows asking nothing for them. One group is no
permission of Android's: Google Location Accuracy (`location_accuracy`),
Megler's question, put once an app that holds the location binds Google Play
services' location API, its answer written into Google's settings for every
app ("Wi-Fi, and Google's network location" below). The location refused by the
system -- the phone's location switched off, which Windows' consent says as
`DeniedBySystem` -- is no refusal of the app's: Android grants or refuses an
app's location permission whether the location is on or off, and the app,
told the permission is its own and the location off (`LocationService`:
`isLocationEnabled` and `isProviderEnabled` false, its listeners' providers
disabled), asks the user to switch it on -- Android's location settings
(`ACTION_LOCATION_SOURCE_SETTINGS`) open Windows' page of them
(`ms-settings:privacy-location`, `AppRunner`), a caller that asked for a
result hearing `RESULT_CANCELED` once it is in front again. Taken for a
refusal for good, it left an app nothing to ask: VTB's request was "denied;
no one asked", and VTB said that the geolocation was not available
(0.1.0.671). What Windows says of
the location (allowed, the user's no for this app, the system's no, not
decided) is said in the log as it is first read and as it changes, by the
permissions and by the location (`player/LocationHost.h`, which follows the
consent while the app runs), and so is why no fix is handed while an app has
requests (`LocationService`: the location off, Windows' no, no location
device, no permission held and so nothing asked, Windows not answering yet,
nothing found in 30 s of following). And Android's own location switch, as
Android's Settings turns it (Location's "Use location":
`LocationManager.setLocationEnabledForUser`, `Settings.Secure.LOCATION_MODE`),
is every app's: kept in the apps folder's `defaults.ini` (`location=off`), off
it takes the location from every app of Megler's whatever Windows' switch says
(`LocationService.switchedOn`); only an app of the platform's own turns it.

The user's own say over every group is the app's **App Permissions**
(`ui/PermissionsScreen.cpp`), as Android 11 and later's App info > Permissions
has them: reached from the app's page in Megler (Permissions), from its App
Settings, and in the app's own package from its Settings (the player's menu),
where it opens in their place and Back goes back to them. Each group the
manifest asks for is in the list of what the app may have -- Allowed, Ask
every time where there is any, Not allowed -- and a tap gives its choices,
kept in the app's settings as `megler.permission.<group>`: **Allow** (Megler's
yes; for a group Windows decides, Windows' own answer, which is said where it
is known -- in the app's own package, Megler's process being another package
-- with the way to its privacy settings), **Ask every time** (`ask`: Megler's
question at the app's first request of the group in each run, its answer that
run's alone, held in the process; for a group Windows decides, Windows' own
question after Megler's yes) and **Don't allow** (`denied-fixed`: the app is
told no and not asked -- over Windows' yes for the location, the camera and the
microphone, and for the groups Megler has nothing behind, which it grants with
no one asked otherwise). An app that has its permissions with its install is
offered Allow and Don't allow, with Android's warning that refusing one may
make it misbehave. What the shell decides of a group from what the user said,
what Windows says and this run's answer (`permissionHost::decide`) is tested
on a PC (`mg_shell_tests`), and the data app is refused its contacts so. What
Megler says is the app's to hear: what an app does without asking (opening the
camera Windows lets it have) is as it was. Below, read only, every other
permission the manifest asks for, as Android names them ("Have full network
access", "Display over other apps (special app access)"), granted with the
install. Clearing an app's data (Clear Data on its page in Megler, or Clear
storage on Android's app info screen in the app) forgets Megler's answers too,
as Android's Clear storage resets an app's permissions: the shell does it as
the clear is asked and as the app next starts with one waiting
(`megler_clear_data_asked`). Clearing its cache (Clear Cache, Clear cache:
`megler_ask_clear_cache`, the app's cache, code_cache and
Android/data/<package>/cache emptied as it next starts) keeps them. Windows'
own answers stay; they are changed in its privacy settings.

**Google Play services' own use of the location.** Their features in the app's
process (location accuracy, personal safety, semantic location: PersonalSafety
and the like in the log) ask for the location as Google Play services itself,
and GmsCore refuses such a request when the attribution tag of the identity it
is made with is null or its location module's own ("internal location usage
has a forbidden attribution tag", `gerz.h`); the identity is made of the
context's tag (`ClientIdentity.c(Context)`), and on a phone such a request in
an app's process would be the app's, another uid. Google Play services'
package context (`MicroG.PackageContext.getAttributionTag`) answers
`megler.app` only where the user has allowed it, and null otherwise, as before:
one answer for every app (`megler.gmsLocation` in Megler's settings, read as the
file has it now: `megler_system_host.permission`'s `gms_location`). The user is
asked once, over the app, the first time such an identity is made with no
answer (the context's caller has `ClientIdentity` on its stack): on a thread
of the framework's (`Permissions.askGmsLocation`), the thread that wanted the
tag told null meanwhile; later calls get the tag once allowed. Megler's
Settings (Google Play Services' Location) and every Java app's App Permissions
change it. The test app `gms-host` checks it with a stand-in of
`ClientIdentity` in its Google Play services: no tag asked for plainly and no
one asked, none at once for an identity and the user asked, then the tag once
allowed -- or none, the user refusing, and nobody asked again.

### The phone's text messages and calls

What comes to the phone while an app runs is the app's as Android gives it,
nothing older (`megler_sms_received`, `megler_call_logged` in `megler.h`; the
framework's `megler.Phone`; the shell's `player/PhoneEvents.cpp`). WhatsApp
confirms a number by a message, which Google Play services' SMS Retriever
reads through `SMS_RECEIVED`, or by a flash call, a missed call whose number
is the code, which its `FlashCallReceiver` hears as `PHONE_STATE` RINGING with
the caller's number. Under Megler neither came (package 482).

- **The shell** watches Windows' chat message store (the `chat` capability),
  for an app whose manifest asks for `RECEIVE_SMS` or `READ_SMS`, or that uses
  Google Play services' SMS Retriever -- a receiver of it in its manifest, or
  its names in its code (a bank's app registers that receiver at run time and
  asks for no SMS permission: the report reads the DEX files of an app that
  carries Google Play services' client, the meta-data
  `com.google.android.gms.version`, for the SMS Retriever's action, its sender
  permission and its class) -- and the call
  history for one that asks for `READ_PHONE_STATE` or `READ_CALL_LOG`: the store of what an
  app does not ask for is never opened, and its own package does not declare
  the capability (docs/PER-APP-PACKAGES.md, "What a package declares").
  A message the store says was made, incoming and after the app's start, is
  told with its sender, text and time. Windows says when a call's state changes
  but not who calls, so when one is over the call history is read
  (`phoneCallHistoryPublic`), a moment later and once more, and the calls that
  began since the app started are told, oldest first. Both are read again when
  Megler resumes, since a call takes the screen and Megler may be suspended
  under it.
- **The core** queues them for the main thread (`EV_PHONE`, `Native.pollPhone`)
  and writes in the log only that there was one, never a number or a text.
- **A message** becomes SMS-DELIVER PDUs (3GPP TS 23.040: the sender as a
  number or GSM 7-bit letters, the time, the text in UCS-2, in parts of 67
  characters with a concatenation header past 70) in `SMS_RECEIVED` with
  "format" 3gpp, to the receivers that hold `RECEIVE_SMS`; an app-specific SMS
  token of `SmsManager` (`createAppSpecificSmsToken`) in its text sends that
  token's PendingIntent, once; and it is in `content://sms/inbox` for an app
  that holds `READ_SMS`. `SmsMessage.createFromPdu` reads such a PDU (the
  overlay's: the stub's was empty), and `Telephony.Sms.Intents.
  getMessagesFromIntent` the intent's.
- **A call** is in `content://call_log/calls` for an app that holds
  `READ_CALL_LOG`; one that came in rings: `PHONE_STATE` RINGING, OFFHOOK when
  it was answered, then IDLE, with the number to the receivers that hold
  `READ_CALL_LOG` and without it to the others that hold `READ_PHONE_STATE`, as
  Android 9 sends it, and `TelephonyManager`'s listeners (`listen`,
  `registerTelephonyCallback` with a `CallStateListener`) hear the same.
  `TelephonyManager.EXTRA_STATE_*` were null in the framework and are Android's
  strings now.
- Permissions are the app's manifest's (by `uses-permission` and by
  `uses-permission-sdk-23`, which Android 6 and later honour: WhatsApp asks for
  `READ_CALL_LOG` so, and was given `PHONE_STATE` without the number until
  `megler.Manifest` read that tag too, package 483), as the user let the app
  have them: all four are dangerous ("Permissions", in Design), and an app of
  Android 6 and later hears nothing until it has requested them and been let
  have them. Google Play services, which the app hosts, holds them as on a
  phone. The store is
  an SQLite database in memory with Android's columns, so an app's projection,
  selection and order work as they would.

The data app's `phoneEvents` registers for all of it (its step `permissions`
has had the four permissions requested and allowed by then) and the test's C side
gives it a message from a number, a longer one from a sender with a name in
Russian that holds the token, and a missed call: the sender, time and text read
back from the PDUs, the inbox row, the token's PendingIntent, RINGING with the
number to the receiver and the listener, IDLE, and the call log's row.

### The phone's accent and theme

The phone's accent colour (Windows' `UISettings` Accent) and a light or dark
theme are told to the core before an app starts (`megler_set_theme`;
`player/PhoneState.cpp`, `tellTheme`). The theme is Windows' own, or what
Megler's Settings choose (Theme: As Windows, Light, Dark). It is also
Megler's own look.

- Android colours come from the platform's and application's resource tables,
  including DeviceDefault, Material and AppCompat `colorAccent`. The resource
  resolver does not replace them with the host's accent or a generated palette.
- Material You's Android 12+ `android:color/system_*` resources use a dedicated
  native Aurora bridge (`MaterialYouColors`). `previewInstallThemeIcons` captures
  two `Silica::Palette` instances, `DarkOnLight` and `LightOnDark`, and forwards
  their actual background, text, highlight, selection and error colours through
  `megler_set_material_you_colors` and `Native.materialYouColors`.
  Semantic roles use the native colours; Android 12/13's intermediate tonal
  slots interpolate between native anchors, without an HCT seed or fixed blue
  fallback. Native palette changes update the snapshot and invalidate inflated
  colour-state-list caches on their next lookup.
- Only an explicit Material You system-colour request (including an app's
  resource, style or XML reference to one) uses this bridge. Android 9's private
  resources sometimes share those numbers: framework-origin references retain
  their original table values. Resource/style/XML provenance, not a stack-trace
  heuristic, selects the namespace. Application literals, selectors and tint
  remain theirs. An unavailable native palette raises `Resources.NotFoundException`
  with a diagnostic rather than inventing colours. Upstream's HCT palette
  implementation remains in `core/src/run/mg_palette.c`; Aurora's
  `MaterialYouColors` resources use the native palette bridge described above.
- The night bit of `Configuration.uiMode` is the theme. An app's DayNight
  theme follows it.
- Unless Android's own night mode says otherwise, as Android's Settings sets it
  for every app (Developer options > Night mode: `UiModeManager.setNightMode`,
  which only an app of the platform's own may change, as Android 9 locks it to
  the system): Always on or Always off; Automatic is the phone's theme. And
  the font size likewise (Display > Font size: `Settings.System.FONT_SCALE`,
  `Configuration.fontScale`, the sp of every app's text). Both are kept in the
  apps folder's `defaults.ini` (`night=`, `font_scale=`; `megler.Look`), which
  every app reads as it starts, and a running app meets a change as it comes
  to the front (at once in the app that made it): its resources take it and
  its activities are made again, as Android's configuration change makes them,
  unless they take `uiMode` or `fontScale` themselves. The data app's
  `look-shared` checks the store, `UiModeManager`, `Settings.System` and an
  app's configuration and sp. The activities made again have the night's
  look at once: styles' bags are chosen again when the night, the languages
  or the density change (`ResourcesImpl.updateConfiguration`), as Android's
  AssetManager2 lets its bags go; they had been kept from their first lookup,
  and a DayNight theme stayed light until the app started again. And the
  platform's `Theme.DeviceDefault.Settings` is dark by night, as Android 10
  and later define it (Theme.DeviceDefault with the Settings' dark colours;
  `Resources.nightSettings`), where Android 9's resources have it light
  alone: Android's own Settings is of that theme, and stayed light while
  every other app turned dark. The data app's `night-styles` checks both.
- And the languages too, once Android's Settings sets them (Languages & input >
  Languages: `IActivityManager.updatePersistentConfiguration`, again only by an
  app of the platform's own): `locales=` in `defaults.ini` takes the place of
  the language the shell gives (Megler's own or the phone's), as every app's
  default locale from its start (`Look.started`, before its code) and a
  running app's configuration change (`CONFIG_LOCALE`). Until then the shell's
  language stays. The data app's `locales-shared` checks it.
- And Developer options' animation scales (Window animation scale, Transition
  animation scale, Animator duration scale), which Android's window manager
  keeps for the phone: `IWindowManager.getAnimationScale` and
  `setAnimationScale` (`megler.PlatformInterfaces.Windows`) and
  `Settings.Global`'s three names read and write them, kept under those names
  (none for 1x). The animator duration scale is every app's
  `ValueAnimator.setDurationScale` from its start and as it comes to the front.
  The window manager's interface answered 0 for each before, and Developer
  options said "Animation off" while every app animated at 1x. The data app's
  `animation-scales` checks it.

The host test `core/tests/system-colors/AndroidColorResourcesTest.java` checks
native light/dark roles, tonal anchors, named lookup, palette changes, preservation
of application colours and selectors, and Android 9 ID collisions.
`preview_theme_icon_test --colors-only` checks the real Silica palette slots
and change notifications without requiring icon assets.
The core's palette tests still cover the shell's Material rendering; they do
not supply Android resource colours.

### Sound in the background

A Java app is heard while Megler is minimised, as on Android, where a music
app plays on in the background. A game's engine is silenced when hidden, as
before. Windows allows this to a UWP app only under three conditions:

- the package has the capability `backgroundMediaPlayback`
  (`Package.appxmanifest`);
- the sound is in the Media category (`player/AudioHost.cpp`, `setMedia`);
- play and pause are on in the system media controls and their presses are
  answered (`player/MediaControls.cpp`).

Which controls: the window's (`GetForCurrentView`) while the app's sound goes
through XAudio2, and Windows.Media's player's own
(`MediaPlayer.SystemMediaTransportControls`) once a media app's sound goes
through the player, the window's then turned off (`mediaControls::
usePlayerControls`, from the sound host as it makes and lets go of a player).
The player's automatic integration is off (its `CommandManager`), and
Microsoft's documents then have its own controls driven by hand: those are what
Windows ties to the sound the player plays. Until 0.1.0.895 the window's were
driven beside the player's, untouched, and on an HP Elite x3 Spotify, playing,
was suspended five seconds after the screen was locked, the lock screen showing
no track. Each switch tells the controls taken everything again (buttons,
state, title, artist, the picture); the log says `media controls: the player's
own (MediaPlayer.SystemMediaTransportControls), the window's off` or `media
controls: the window's (GetForCurrentView)`. The flag `smtc-view` keeps the
window's throughout, to compare. Not yet run on a phone.

So the controls are on while a Java app runs. They show what the app's media
session says (`megler_media_session_host`: its state, title, artist, album,
art; the overlay of `android.media.session.MediaSession`). An app that has no
session is shown playing while it is heard. The controls' buttons come to the
app as Android's media keys, which go to its active session's
`Callback.onMediaButtonEvent` as Android 9 sends them, and to the window when
there is no session. The test app `data` (`media-session`) checks both ways.

To Windows a sound output is an app playing, whether it is given sound or
silence, and such an app is not suspended: Twitter, Telegram and Facebook
Lite, silent in the background, ran on there for hours, until the batteries of
an Elite x3 and a Lumia 950 were at 4% (0.1.0.695, 0.1.0.696). It is also the
one way a minimized app runs on at all on a phone: a messenger suspended gets
no message, a download stops. So which it is to be is the user's choice,
**In the Background** in Megler's Settings and in each app's own (the setting
`megler.background`, `shell/Settings.h`; an app's own over Megler's, "As in
Megler" at the top):

- **Keeps Running** (`run`, and what an app goes by when nothing is chosen):
  the app keeps its output, heard or not, until it ends, as in the releases up
  to 0.1.0.699. Minimized, it runs on and uses the battery until it is closed;
- **Rests** (`rest`): an app that plays nothing is not to pass for one that
  plays, as below.

The sound host asks the setting each time its thread comes round, so an app's
own, changed in the app's own package from the player's menu, counts at once;
changed in Megler, it counts at the app's next start. The log says which it is
at the start and at each change: `audio: minimized, the app runs on: its sound
output is kept, heard or not, until the app ends (Settings, In the Background:
Keeps Running)`, or `audio: minimized and unheard, the app rests: ... (Settings,
In the Background: Rests)`. A game with an engine of its own has no such
output and is suspended with either.

An output alone keeps only an app Windows takes for a player running: one whose
media session has played, with the system media controls its own. Any other,
Telegram among them, Windows suspends 0.3 s after it is minimized, its output
XAudio2's or Windows.Media's player's alike (an HP Elite x3, 0.1.0.696, 731 and
732). So under Keeps Running a Java app also holds an extended execution
session (`player/Session.cpp`, keepRunning: `ExtendedExecutionReason::
Unspecified`), asked for at its start and each time it is shown again: minimized,
it runs on for as long as Windows lets it, some ten minutes on a phone, then is
suspended until it is shown. The log says `background: an extended execution
session is held ...`, Windows' denial, or its taking the session back.

Of an app that rests, the shell's sound host
(`player/AudioHost.h`) lets go of the output -- Windows.Media's
player, or the XAudio2 engine -- once the application is in Windows'
background (`EnteredBackground`, `session::setBackground`) with nothing of the
app heard for ten seconds and its media session not saying it plays, and makes
it again at the app's first sound (that block waits for it, two seconds at the
most), when its session says it plays, for a call, and when the application
leaves the background. The ten seconds are the sound host's own thread's, a
second at the most for each time it comes round, so the time the app was
suspended is none of them. An app that is heard, or whose session says it
plays, keeps its output as before: music goes on with the screen off. An app
whose session says it is paused (`STATE_PAUSED`) keeps it for five minutes
rather than ten seconds: Play on the lock screen, or on a headset, is pressed
a moment after a pause, and an app Windows has suspended hears nothing of it
-- Spotify, paused with the screen off, would have played again only once it
was opened. The log says each turn:

- `audio: nothing audible for 10 s in the background: the output is paused so
  that Windows can suspend the app` (`for 300 s` after a session's pause);
- `audio: the output is resumed at the first sound` (or `as the app's media
  session says it plays`, `for a call`, `as the app comes back from the
  background`);
- `audio: nothing audible for 10 s in the background, but the app's media
  session says it plays: the output is kept`, or `... but the app's media
  session is paused: the output is kept for five minutes, so that Play finds
  the app running`.

An app that has ended has no output from then on, whichever is chosen
(`AudioHost::end`, from the run's `on_exit`: `audio: the app has ended: its
sound output is closed`): YouTube, ended, had its player given silence for
five hours. The flag `keep-sound-output` keeps the output of an app that
rests, as Keeps Running does, to compare the two on a phone without changing
the setting (`flag: keep-sound-output is on: ...`); an ended
app's output is closed with it too. None of this has a test here: it is the
shell's, and whether Windows suspends the app is seen on a phone alone.

An app that is neither seen nor heard is left alone by the core too. The Java
driver's sampler (`hot_main`, `drivers/mg_java.c`) woke every 5 ms and said
its lines every ten seconds for hours under a Twitter, a Telegram and a
Facebook Lite silent in the background, until the batteries of an Elite x3
and a Lumia 950 were at 4% (0.1.0.695, 0.1.0.696). While the app is not on
the screen (`megler_set_paused`) and nothing of it has been heard for ten
seconds (`mg_audio_heard_within`, `ndk/mg_audio.c`: the mixer says of each
chunk whether a sample of it is not zero in the output's 16 bits), the main
thread is not sampled, the sampler looks once a second whether that still
holds, and the memory's lines come once a minute: `hot: the app is not on the
screen and nothing of it is heard: ...` from the next ten seconds' lines on,
and `hot: the main thread is sampled again, after N s` within a second of the
app's being shown or heard. An app that has ended (`mg_run_over`) has no
sampler, and the mixer hands the shell's output nothing more of it: YouTube,
ended, had a hundred blocks of silence a second played for five hours, to
Windows an app playing, and an Elite x3's battery went from 90% to 1%
(0.1.0.695). `mg_tests` checks the measure (a voice's silence, a tone, its
end), and the hello app's test the sampler's rest and its return.

What plays the sound and which controls are the app's are said as the app goes
to the background and as it is suspended (`audio: as the app goes to the
background: Windows.Media's player is playing at 48.06 s, having taken ...; the
media controls: the player's own, playing`), and as Windows takes the extended
execution session back while the app's media plays: whether Windows suspends a
player that plays is then in the log.

### Where the sound goes: headphones, Bluetooth

The sound goes where Windows' default output is (MediaDevice's default render
endpoint), and an app is told what that is as Android's audio service tells it.
The shell's sound host (`player/AudioHost.cpp`) hears Windows say the default
output changed (`DefaultAudioRenderDeviceChanged`) and looks every two seconds
besides. Each time it:

- says it in the log: `audio: the default output is now, as Windows says,
  "Headphones" (form factor headphones, under ...): Android's device type 4`,
  and at the start every output Windows has (`audio: Windows' outputs: ...`);
- tells the core in Android's words (`megler_set_audio_output`): the endpoint's
  form factor and the bus under it (its devnode's parent) make wired
  headphones, a wired headset, Bluetooth A2DP or SCO, USB, HDMI, a line output
  or the loudspeaker. The core says `audio: the sound goes to wired headphones
  (Android's device type 4, id 100)`;
- makes Windows.Media's player or the XAudio2 engine again on it. Neither moves
  by itself: the engine stays on the device it was made on, and the player,
  its output gone, took the mixer's blocks as fast as they came while its
  position stood still (an HP Elite x3, 894 and 895: Spotify silent once the
  headphones were pulled out, a core of the processor spent on nothing). The
  sound host also watches the player's pace: one that takes more than three
  times the time passed and plays less than 0.2 s of it, two spans of two
  seconds in a row, is made again (`audio: Windows.Media's player took ... and
  played ... of it, its output lost under it ...: it is made again`), and after
  the third time in a minute the app's sound goes through XAudio2.

The framework's `megler.AudioOutput` tells the app, from the Java driver's poll
(`mg_audio_output_changes`, as the battery's): `AudioManager.getDevices` lists
the earpiece, the loudspeaker, the microphone and what is plugged in or
connected (a headset's microphone too); `isWiredHeadsetOn` and
`isBluetoothA2dpOn` say it; AudioTrack's, MediaPlayer's and AAudio's routed
device is it (`AAudioStream_getDeviceId`, the same id); the sticky
`ACTION_HEADSET_PLUG` says whether the jack has something in it. When it
changes, in Android's order: `ACTION_AUDIO_BECOMING_NOISY` when an output of
the listener's own goes (Spotify pauses on it), `ACTION_HEADSET_PLUG` where the
jack's state changed, then each `AudioDeviceCallback`'s removed and added
devices, on its Handler's thread (a new callback is told every device at once).
The test app `data` (`audioOutputs`) and `audio_output_changes` in
`mg_java_tests.c` check it. Not yet run on a phone: whether a phone's jack
changes Windows' default endpoint, and what form factor it says, its log will
tell.

### Windows' volume

Android's media volume -- `STREAM_MUSIC` and the streams Android keeps with it
on a phone, the speech's (`STREAM_TTS`) and accessibility's -- is Windows'
volume, the one the phone's volume keys and Windows' own slider move. Before,
it was a volume of Megler's own, kept for every app in the shared store and
applied by the mixer under Windows': an app or Android's Settings that left
`volume_music` low left every app quiet, and the phone's keys, which are
Windows', could not raise it (a user's apps were quiet until he raised it in
Android's Settings).

The shell (`player/WindowsVolume.cpp`, from the sound host's start) finds out
what Windows allows, says it in the log (`volume:` lines), and follows:

- on a PC, the default output's `IAudioEndpointVolume`, activated through
  `ActivateAudioInterfaceAsync` on `MediaDevice`'s default render endpoint (an
  activation Windows' documentation calls explicitly safe for a UWP app): its
  master volume scalar, which is Windows' slider, read, set
  (`SetMasterVolumeLevelScalar`, `SetMute`) and heard
  (`RegisterControlChangeNotify`); again on a new default output;
- on Windows 10 Mobile, the phone's Media + apps volume, which its audio
  policy service publishes as a Windows Notification Facility state (WNF state
  41821B2C A3BFE075: the ringer's and notifications', the call's and Media +
  apps' volumes, 0 to 1), read with `RtlQueryWnfStateData` and heard with
  `RtlSubscribeWnfStateChangeNotification`. Not the endpoint's volume: there
  `ActivateAudioInterfaceAsync` gives `PhoneAudioSes.dll`'s stand-in (through
  `AudiocorePalWp.dll`), whose setters all return `E_ACCESSDENIED` and whose
  level is the call's (the Lumia 650's 10586 image, disassembled). Setting the
  phone's volume goes over RPC to the policy service (PhoneAudio.dll's
  `PhoneAudioSetContextualVolume`, AudioSrvPolicyMgrRpc procedure 14), whose
  stub asks for `ID_CAP_AUDIO_INTERNAL`, which the SecurityManager's
  capability classes give no app -- not a developer-unlocked one's, nor an
  interop-unlocked one's. It is tried all the same at the start (Media +
  apps set to the level it has, the state read back): the token's capability
  and the answer are in the log, and where the phone takes it, an app sets
  the phone's volume. `tools/build-appx.sh --capability id_CAP_AUDIO_INTERNAL`
  makes a test package that asks for it (the schema's camel-case pattern
  takes the name with a lower-case first letter, which names the same SID).

It tells the core (`megler_set_media_volume`: the level, 0 to 1, muted,
settable; a level below 0, not followed), and `android.media.AudioManager`
answers from it, from the Java driver's poll (`mg_media_volume_changes`):

- `getStreamVolume` of the media streams is Windows' level in Android's 15
  steps, 0 while it is muted (Android's convention, also for an app's own mute);
  `isStreamMute` says Windows' mute too;
- each move is told as Android tells it: `VOLUME_CHANGED_ACTION` for each of
  the three streams whose volume moved, with `EXTRA_VOLUME_STREAM_TYPE_ALIAS`
  music, `STREAM_MUTE_CHANGED_ACTION` for a mute, the `volume_music` setting's
  observers, and `onAudioInfoChanged` for the controllers of every local media
  session on that volume;
- an app's `setStreamVolume` and `adjustStreamVolume` (a video player's swipe,
  Android's Settings' slider, a local session's controller's `setVolumeTo`) set
  Windows' volume where Windows lets an app (`megler_audio_host.volume`), above
  silence unmuting Windows too; where it does not (a phone), the app's own
  volume below Windows', in the app's own mixer, kept by no other app and only
  until Windows' volume next moves, so that the phone's keys always have the
  last word; where Windows' volume is not followed at all, the app's own, at its
  highest as the app starts. `ADJUST_MUTE` is the app's own mute, as before;
- the mixer plays the media streams as loud as Windows has them, gain 1 (no
  volume taken off twice), less only for an app's own lowering. A
  `volume_music` an older Megler kept for every app is taken out of the store
  as a process first reads the media volume (`stream 3 (volume_music) was kept
  at 5 of 15 for every app by an older Megler: not used any more`).

The test app `data` (`streamVolumes`, `mediaVolumes`) with
`media_volume_changes` in `mg_java_tests.c`, and `testWindowsVolume` in
`mg_shell_windows.cpp`, check it. Not yet run on a phone: whether the phone
lets an app container read and watch its volumes' state, and how the phone's
keys move it, its log will tell (`volume: the phone's volumes ...`).

### A media session's controllers

An app may drive its own player through its media session: its screens hold a
`MediaController` (the support library's `MediaControllerCompat`) made from
the session's token, press play on its `TransportControls`, and learn of the
state and the track from a `MediaController.Callback`, while the playback
service only answers the session's `Callback`. Deezer is built so. The
session's token was null, a controller's `getTransportControls()` was null
and `registerCallback` did nothing, so play never reached such an app's
service and nothing was heard.

- **The token.** `MediaSession.getSessionToken()` is the session's
  `MediaSession.Token`, one object for its life, and equal to itself through
  a `Parcel`. `new MediaController(context, token)` and `MediaSession.
  getController()` are controllers of that session.
- **To the session.** `TransportControls`' play, pause, stop, seek, skips,
  fast forward and rewind, `playFromMediaId`/`Search`/`Uri` and their
  `prepare` forms, `skipToQueueItem`, `setRating`, `setPlaybackSpeed` and
  `sendCustomAction`, the controller's `sendCommand` (its `ResultReceiver`
  handed on) and `dispatchMediaButtonEvent` are the session's `Callback`'s
  methods, each posted to the handler the callback was set with (the
  session's maker's looper, or the main one), as Android posts them. During
  one, `getCurrentControllerInfo()` names the app itself, with its pid and
  uid. Nothing is delivered after `setCallback(null)` or `release()`.
- **From the session.** `setPlaybackState`, `setMetadata`, `setQueue`,
  `setQueueTitle`, `setExtras`, `sendSessionEvent`, `setPlaybackToLocal`/
  `Remote` and `release` reach every registered `MediaController.Callback` on
  its handler (`onSessionDestroyed` last). The getters answer what the
  session was last given; a playing state's position is carried forward by
  the clock at its speed, as Android's is, and no further than the track's
  duration.
- **Volume.** `getPlaybackInfo()` is the music stream's volume, or the
  session's `VolumeProvider`'s; `setVolumeTo` and `adjustVolume` go to the
  provider (`onSetVolumeTo`, `onAdjustVolume`) or the stream, and
  `VolumeProvider.setCurrentVolume` tells the controllers
  (`onAudioInfoChanged`). `VolumeProvider` and `Rating` were generated
  signatures and are written now.
- **`RemoteCallbackList`**, which the support library keeps a session's
  controllers' callbacks in, was signatures alone: it registered nothing
  and a broadcast reached nobody. It is Android's now, by
  binder, with cookies, `beginBroadcast`/`getBroadcastItem`/`finishBroadcast`
  (one broadcast at a time), `broadcast(Consumer)` and `kill`.

What Megler does not have: a session of another app (each app runs alone, and
`MediaSessionManager.getActiveSessions` is empty), and
`MediaBrowser`/`MediaBrowserService`, which are still signatures.

The test app `data`: "remote-callback-list"; "session-token" (the token
through a `Parcel`, a queue item likewise); "session-controller" (every
transport control heard by the session's callback on its handler's thread,
with the caller named, none after the callback is taken away);
"session-controller-callback" (metadata, state, queue, title, extras, an
event and the session's end heard by a controller's callback; the position
carried forward and stopped at the duration); "session-controller-command"
(a command answered through its `ResultReceiver`, a media button);
"session-remote-volume" (a `VolumeProvider` set and adjusted through the
controller, then the stream again); "rating".

### Installing, and the phone's other apps

What a Java app asks of the phone beyond its window goes to the shell through
`megler_system_host` (`megler.h`; `player/SystemHost.cpp`):

- **Links and sharing.** A link, an address or a file of a type is resolved
  as Android resolves it (next section): an activity of the app's own or of
  another app's, the default browser, or "Open with". One that no app takes
  opens in Windows (`Launcher.LaunchUriAsync`). Shared text goes to Windows'
  share sheet.
- **Installing.** An intent to install an APK goes to Megler's installer, as
  Android hands it to its package installer, before AppRunner looks for an
  activity of the app's own (`megler.Installs`). Such an intent is
  `ACTION_INSTALL_PACKAGE`, or `ACTION_VIEW` of an APK (by its type or by a
  name ending .apk, .apks or .xapk) with no activity named; a file manager, a
  browser's download or an app store sends one.
  - A file:// APK is handed over as it is. A content:// one, such as an
    androidx `FileProvider`'s, is first copied into the app's cache.
  - A `PackageInstaller` session is real as far as the app sees it. The files
    written into it are kept in `.megler-sessions` under the app's private
    data directory, not in its cache. This lets a later run reopen an
    unfinished download by the same ID. The runtime excludes concurrent
    access by another process, expires open sessions after three days on
    restart, and never retries a session already committed. Committed, it
    hands over its one APK under the app's package name (`<package>.apk`; the
    names Google Play writes, `stream..<package>`, are refused by Megler's
    link for their `..`). Then it waits for the outcome and sends it to the
    `IntentSender` it was given (a `PendingIntent`'s sends through it), as
    Android does once the install is over:
    - `STATUS_SUCCESS` once the phone's apps (`phone-apps\apps.txt`) have the
      app at the APK's version, then `ACTION_PACKAGE_ADDED` (and
      `ACTION_PACKAGE_REPLACED` for an update). Google Play checks that version
      as soon as it hears of success; told at once, while Megler still asked
      the user, it reported a failed install.
    - What Megler wrote of the name in `phone-apps\installs\<name>.txt`
      (`Native.appInstall`): the user's no (`STATUS_FAILURE_ABORTED`), an app
      that cannot run here (`STATUS_FAILURE_INCOMPATIBLE`, with Megler's
      reason), or a failed install (`STATUS_FAILURE`).
    - `STATUS_FAILURE` after 30 minutes with neither.

    The session is then gone, with its files.
    Aurora does not provide pre-download approval: `requestUserPreapproval`
    reports `STATUS_FAILURE_BLOCKED` with `EXTRA_PRE_APPROVAL` and leaves the
    regular, user-confirmed commit available.
  - Uninstalling is handled the same way: `PackageInstaller.uninstall` (Google
    Play's Uninstall), or `ACTION_DELETE` / `ACTION_UNINSTALL_PACKAGE` of
    `package:<name>`, asks Megler (`megler_system_host.uninstall_app`). An
    app's own package opens Megler with `megler:uninstall?package=`. Megler
    asks the user. On a yes, the app's own package is uninstalled and
    Megler's copy of it leaves the library, so the phone's apps no longer
    have it. The app hears `ACTION_PACKAGE_REMOVED`, then `STATUS_SUCCESS`.
    On a no, `installs\<package>.uninstall.txt` says so, and the app hears
    `STATUS_FAILURE_ABORTED`. Before 0.1.0.463 the call did nothing, and
    Google Play showed "Uninstalling..." for ever.
  - Megler asks the user, then installs the APK as one picked in the Library.
    In an app's own package, the APK is copied into the shared folder's
    `incoming\`, and Megler is opened with `megler:install?name=` (its package
    family name as the target). The scheme of these links is the protocol the
    package declares (`appPackage::linkScheme`, read from its manifest; an
    app's package has its Megler's, `megler` for the release's), and Megler's
    family name is the one the app's package was made by (`megler=` in its
    `MeglerApp.ini`; the release's, `Megler_<publisher id>`, for a package
    made before Megler wrote it there): every app's package declares the
    protocol too, and a test
    identity's Play Store (MeglerTest, `meglertest:`) that sent `megler:` to
    `Megler_<publisher id>`, which was not there, had Windows ask which of the
    release Megler and its apps should open it.
  - A session of several APKs (a base and its splits, as Google Play installs
    an app built as a bundle) is handed over as one `.apks` of them, a ZIP of
    the APKs stored as they are, which Megler's installer unpacks as it does a
    bundle from the file manager.
- **Play Store's own updates.** Play Store asks Google's server for its own
  binary, downloads it, and installs it through a session of its own package,
  but only once none of its activities has been resumed for ten seconds while
  its process runs ("Self-update ready to be installed, waiting for market to
  close"; it checks every ten seconds). An app of the phone's own is suspended
  within a second of being left, Back on its first screen included, so such an update never
  goes in, and Play Store starts over at its next start. At the same version
  it compares the variants by their derived APK id
  (`com.android.vending.derived.apk.id`, which Google's bundletool writes into
  each APK it makes of a bundle): Megler brings the standalone APK (id 1), and
  the server named the split APKs for a Lumia 650 (id 5). So every start
  downloaded them again, about 70 MB, and the tries left 291 MB of files
  there (package 662). Play Store's own `ApplicationInfo.metaData` now has its
  derived APK id as the newest there is (`megler.GooglePackages.ownMetaData`),
  and it skips the variant ("Local Derived Apk Id ... > Server Derived Apk
  Id"). With that id the server offers it no binary at all, a newer version
  neither. Tried on a Lumia 650 with package 669: Play Store told it was
  52.9.21 (the flag `older-self` of its own package, which
  `megler.GooglePackages.ownVersionCode` reads) got "Server Version
  [version=-1...]"; with the flag `real-derived-id` as well (its APK's own id,
  1), the same Play Store was offered 53.7.23, whole, with no patch from the
  53.7.23 it has, so the server had read the 52.9.21 of its user agent. So
  Play Store does not update itself under Megler, and no newer version brings
  the downloads back: it gets newer through Megler's package (the Phonesky.apk
  it brings) or an APK added to the library. Installing its own updates would
  need its process kept running in the background for the ten seconds and
  more, and the install handed to Megler from there, where an app of the
  phone's own cannot open Megler; Play Store had 450 MB of private memory
  committed a minute after its start on that 1 GB phone.
  On the Lumia 650 every patch was refused besides ("bad base file hash"):
  Play Store's own APK there had two bits of its own, which Megler mends since
  0.1.0.668 (docs/PER-APP-PACKAGES.md, "The Google APKs Megler brings").
- **Other apps: launchers.** The shell lists the apps of Megler's library that
  can run in the shared folder (`library/PhoneAppsList.cpp`):
  `phone-apps\apps.txt` has each app's package, launcher activity, label and
  version, and `<package>.png` is its icon. Every package of Megler's gives
  that folder to the app it runs (`megler_run_config.apps_dir`), and
  `megler.PhoneApps` reads it. So `PackageManager` knows those apps:
  `queryIntentActivities` of the launcher's intent, `getLaunchIntentForPackage`,
  `getPackageInfo`, `getApplicationInfo`, `getActivityInfo`,
  `getInstalledPackages`. `LauncherApps` lists them, and `loadIcon` gives
  their icons. An activity of theirs that is started goes to the shell
  (`launch_app`). The shell opens that app's own package with
  `megler:run?package=`. An app with no package of its own is opened in
  Megler, which plays it if it has not run an app yet. A launcher therefore
  works best as an app's own package: from Megler, Megler is busy running the
  launcher.
- **Backup flag.** The running app's `ApplicationInfo` and
  `getPackageArchiveInfo` report `FLAG_ALLOW_BACKUP` from the application
  manifest, including boolean resources; it defaults to true when absent.
  `core/tests/manifest-backup/run.ps1` exercises both paths with compiled
  manifests, and the data app checks the default alongside `installLocation`.
- **Other apps: their activities.** Beside the list Megler describes each
  app's activities from its APK and splits, in `phone-apps\<package>\`
  (`megler_apk_describe_activities`): `activities.json`, every activity and
  alias with its label in the phone's language, its icon, whether it is
  enabled and exported, and its intent filters; and a picture of each icon
  they name, `<id>.png`. `source.txt` there says which APK they are of, so
  that they are made again only for another. `megler.PhoneApps` reads them
  (`Native.appActivities`, `Native.appResIcon`): `getPackageInfo` with
  `GET_ACTIVITIES` and `getActivityInfo` have every activity, the launcher's
  intent every entry (an alias's too), an intent that names the package or
  asks for `ACTION_CREATE_SHORTCUT` the activities whose filters take it, and
  an activity's own icon is its picture. An intent with no package that any
  app could take (a link) is not given them and goes to Windows, as before.
  An alias started is the activity it stands for. An app with no description
  has its launcher activity alone, as before. The phone's other packages'
  install folders cannot be read by an app container on Windows 10 Mobile
  (Megler's own check fails after each install), which is why Megler, which
  has the APKs, writes this for them.
- **Other apps: the whole Intent.** An activity of another app is started
  with the Intent the app made, not with its class alone. `megler.PhoneApps`
  writes the Intent (`megler.Flat`: the action, the data and its type, the
  categories, the flags and the extras) into a file of the folder every app
  shares, `/data/megler-services/intents/<the other package>/<token>`, and
  asks the shell for `<class>~<token>`; the shell hands that name on as it is
  (`megler_start_activity`), so its code is unchanged. The app asked reads
  the file and deletes it (`megler.AppRunner`). Started for it, the app's
  first activity is the one asked for (`Native.requestedActivity`), not its
  launcher activity and then it. Before, Total Commander's Wi-Fi plug-in,
  asked to send files (`WifiSendActivity`: an action, a type and the list of
  the files in the extras), opened with nothing to send, behind its main
  screen. The request names the activity; the Intent names the component
  it reached, an `<activity-alias>` of that activity where it went through
  one, and that alias stays its component in the app asked, as Android's
  resolution leaves it (`PhoneApps.asked`; the alias's `android:exported` is
  the one looked at). Gemini's link reaches the Google app's
  `MainAssistantDeeplink`, an alias of its `GatewayActivity`, which finds the
  handler for the link by the name of the alias: named as the activity, it
  found none and finished.
  - An intent that names the package and an action, with no class, goes to
    the first exported activity of that app whose filter takes it.
  - Megler's `Parcel` keeps objects beside its bytes and is of one process,
    so `megler.Flat` writes the values itself: strings, numbers, their
    arrays and lists, `Bundle`, `Uri`, `Intent`, `ComponentName`, a
    `Serializable`, and any other `Parcelable` by its class's name and what
    it writes, read by the class of that name the other app has. A
    `Parcelable` of a class the other app has not is left out, and the log
    says so (Android fails the whole `Bundle` there). A Binder and a file
    descriptor do not go, and the log of the asking app says which extra
    stayed. `FLAG_GRANT_READ_URI_PERMISSION` goes as a flag; nothing is
    granted by it.
  - The result of `startActivityForResult` comes back the same way
    (`megler.AppResults`, `/data/megler-services/results/`): its Intent is
    whole too, a list of Uris among its extras included.
  - An app on microG and an app on Google's own Play services have different
    services' folders (`services\data-microg`, `services\data`), and neither
    the Intent nor the result passes between such two: the activity is
    started by its class alone, as before.
  - The test apps `crossapp` and `plugin`, in two runs on one data folder
    (`MG_JAVA_OTHER_APKS`, `MG_JAVA_START_ACTIVITY=@<file>`).
- **Other apps: their services.** Each app is a Windows package and a
  process of its own, and no Binder call passes from one to another:
  `bindService` for another app's service answered false, and
  `queryIntentServices` found none. Total Commander lists its plug-ins by
  their service's action (`com.android.tcplugins.IPluginFunctions`, no
  package) and binds `PluginService` in the plug-in's package, so every
  plug-in was "not installed", and then "failed to connect".
  `megler.HostedApps` runs the other app's service inside the app that asks,
  as `megler.MicroG` runs Google Play services: the other app's APK
  (`/data/app/<package>-1/base.apk`) in a class scope of its own
  (`megler.ServiceClassLoader`), its Application made once, with a Context
  that answers for that package (its name, resources, class loader,
  `ApplicationInfo`, folders), the service made and bound, and its Binder
  handed to the caller's `ServiceConnection` on the main thread. The caller's
  proxy and the service's stub are classes of two scopes, so each call is a
  transaction with a `Parcel`, as between processes.
  - Which services: beside `activities.json` Megler writes `services.json`,
    the app's exported services with their labels, icons, permissions and
    intent filters (`Native.appServices`, `megler.PhoneApps.services`).
    `queryIntentServices` and `resolveService` find those an intent reaches
    by its component, by its action within a package, or by its action
    alone; `getServiceInfo` and `getPackageInfo` with `GET_SERVICES` tell of
    them. A service is bound by its component or by its action within the
    package the intent names.
  - What is refused, with a line of the log saying why (`hosted apps: ... is
    not bound here: ...`), and not listed either: Google's packages (they
    have their own ways); a service whose permission is
    `android.permission.BIND_...` or one the asking app does not request; an
    app whose base APK is over 16 MB (`MAX_APK_BYTES`: its code and heap are
    the asking app's, on phones with 1 GB); a fifth package in one process
    (`MAX_HOSTS`).
  - The hosted package's data is `/data/megler-services/hosted/<package>`,
    in the folder every app shares, not the folder of that app run on its
    own, which another Windows package cannot open. What a plug-in saves when
    its service runs inside another app is not what it has when started from
    its own tile, and the other way round; two apps that host one package
    share that folder. Its code runs with the asking app's permissions; its
    content providers are not made; only its base APK is read.
  - The hosted code's own `bindService`, `startService` and `stopService` for
    its own services are resolved in its own manifest, exported or not, in
    the same scope (Total Commander's LAN plug-in binds its
    `ForegroundService` and casts the Binder to its class).
  - Its activities, once its service runs here: a plug-in's service and its
    screens are one app. Total Commander's LAN plug-in asks its host to start
    its `ConnectActivity` ("New server"), which begins with the service's
    own instance (a static field), saves the server in the plug-in's
    preferences and tells the service by a broadcast within the package; in
    the plug-in's own process there is no such service and the preferences
    are another folder's. So an activity of a package that is hosted here
    opens here (`megler.HostedApps.activity`, asked by
    `AppRunner.startActivity` before the phone's apps): made by the
    package's class loader with a Context of that package, its theme and
    label the manifest's (the application's where it names none), on the
    asking app's activity stack, its result handed back as within one app.
    The asking app is given the exported ones (one with an intent filter is
    exported unless it says not, as before Android 12) whose permission, if
    any, it requests; the hosted code is given all of its own, by a class or
    by an action with no package (the host app's own activities first).
    `Context.startActivity` of a hosted service goes the same way. The
    launcher's intent is not taken: it opens the app itself. No package is
    hosted for an activity alone: without its service bound, the other app's
    activity opens in that app's own process, as above. Launch modes are not
    applied to hosted activities.
  - `megler.HostedApps.binder(context, intent)` is the same for Megler's own
    classes: the Binder of a package's service by an Intent, in this process,
    or null. `megler.HostedApps.handle(package, handler)` sets Megler's own
    answer for a package's services, asked before the phone's apps are looked
    at.
  - The test apps `crossapp` and `plugin` (`services`, `bind`, `call`,
    `callback`, `bind-action`, `unbind`, `refused`, `entry`, `handler`,
    `activity`, `activity-own`, `activity-refused`).
- **Other apps: their signatures, uids, comings and goings.**
  - `activities.json` also has the certificates the APK is signed with
    (`"certificates"`, each DER in hex): the APK Signing Block's v3 signer's,
    else its v2 one's, else those of the v1 PKCS#7 file under `META-INF`.
    `getPackageInfo` gives them as the app's `signatures` with
    `GET_SIGNATURES` and as its `signingInfo` with `GET_SIGNING_CERTIFICATES`,
    and neither otherwise, as on Android. Before 0.1.0.460 another app's
    `PackageInfo` carried the running app's own signatures. Google Play
    compares an app's with its record, so every app it had installed was
    "installed but certificate mismatch" to it: not from Google Play.
  - Each app has a uid of its own, made from its package name (10200 and up),
    and `getNameForUid` and `getPackagesForUid` name it. Before, the first app
    listed had the running app's uid, 10100.
  - The running app's uid, 10100, is the uid of the Google packages it hosts as
    well (GmsCore and Google Services Framework run in its process, and their
    `ApplicationInfo` says so), and `getPackagesForUid` names them with the app,
    as Android names the packages of a shared user id. Google Play services
    checks that a package a caller names is one of the calling uid's: its sign-in
    refused its own backup module a token ("Package not matching uid 10100
    com.google.android.gms"), and WhatsApp's search for its Google Drive backup
    failed until it said it took too long (package 485); Play Store warned of
    the same.
  - Who called a provider (`megler/Callers.java`). Everything runs in the app's
    process, so a provider is told the app calls it: `getCallingPackage` is
    the app's package and `Binder.getCallingUid` its uid. Except a provider of
    the app's own that Google Play services' hosted code calls
    (`MicroG.calledByHosted`, asked in `ContentResolver`): for the length of
    that call, on that thread, it is told their package and their uid (10014,
    whose packages are theirs), as on Android, where the call comes from
    their process; `Binder.clearCallingIdentity` makes the uid the app's and
    `ContentProvider.clearCallingIdentity` the package too, until restored. A
    provider that the app's asks from inside the call is told the app, and so
    is their code asked for the uid there. Files by Google hands Quick Share a
    folder as a `content://` URI of its `FolderSharingContentProvider`, which
    answers no caller but `com.google.android.gms`: told its own package it
    threw `UnsupportedOperationException` on their thread, and no folder was
    shared (0.1.0.699). The gms-host app's provider `WhoAsks` says what it is
    told when the stand-in's code asks it, and when the app does. Which code
    is theirs is told by its class loader (GmsCore's, or one under it): code
    of theirs that an app's client library runs in the app through that
    loader -- on Android inside the app's process, the app's call -- counts
    as theirs here too.
  - Once the app has asked for the list, it is read again every three seconds.
    What changes is told as Android tells it: `ACTION_PACKAGE_ADDED`; for a new
    version `ACTION_PACKAGE_REMOVED` and `ACTION_PACKAGE_ADDED` (both
    replacing) and `ACTION_PACKAGE_REPLACED`; for an app gone
    `ACTION_PACKAGE_REMOVED` with `EXTRA_DATA_REMOVED` and
    `ACTION_PACKAGE_FULLY_REMOVED`. Each has the package as its data and its
    `EXTRA_UID`. Before, Google Play went on showing an app removed in Megler
    as installed.
- **A package the phone does not have.** `getPackageInfo`,
  `getApplicationInfo` and the like are `NameNotFoundException` for it, and
  the enabled state of one of its components or of the application
  (`getComponentEnabledSetting`, `getApplicationEnabledSetting`) is
  `IllegalArgumentException` ("Unknown component: ComponentInfo{...}",
  "Unknown package: ..."), as Android's package manager answers; the log says
  so once a package ("the enabled state of a component of ..., which the phone
  does not have"). The app, the platform (`android`), the Google packages and
  the phone's other apps are the packages it has. Before, every name had
  `COMPONENT_ENABLED_STATE_DEFAULT`. Facebook asks so whether Meta's App
  Manager (`com.facebook.appmanager`, the updater of phones that came with
  Meta's apps) is there: told the default, it took it to be there, found none
  of its receivers, went on to the SIM (a European or Canadian one, or none),
  and opened the terms of such phones ("Meta uses a preinstalled service to
  update apps automatically", the screen `oxygen_preloads_terms_of_service`)
  each time its sign-in began: at every start signed out on the HP Elite x3
  (0.1.0.671), and on an Italian user's phone, which went from the sign-in
  back to that screen again and again. The data app's step `component-state`.
  And `checkSignatures` of such a package (or of a uid with none) is
  `SIGNATURE_UNKNOWN_PACKAGE`, as Android answers; two packages the phone has
  are said to match, their certificates not compared. Every pair matched
  before: Google Play services 26.41 takes a match of
  `com.google.android.pixelsystemservice` with `android` for a Pixel's system
  service on the phone, asks for its `ApplicationInfo` next, and logged
  "E/BusinessScope: Unhandled exception in #1 block ...
  NameNotFoundException: com.google.android.pixelsystemservice" in the apps
  that host it (Transit, 0.1.0.675). The data app's step `check-signatures`.

APKs, .apks and .xapk files also open in Megler from the phone's file
manager (a file type association of Megler's package, taken out of an app's
own package by `core/src/appx/mg_appx_manifest.c`). Megler asks the user,
then installs the file.

The test app `data` checks the core's side. Its apps folder has one other app
(`phone-apps`): the launcher's intent lists it with its label and icon,
`LauncherApps` has it, and starting its launch intent reaches `launch_app`.
It opens an APK by `ACTION_VIEW` (`install-intent`) and commits a session of
one file (`install-session`) and one of a base and a split (`install-splits`).
The harness hears them on `install_apk`, by their apps' names. It says no to
the first in `installs\`, and the app hears `STATUS_FAILURE_ABORTED`. It adds
the second to `apps.txt`; the app hears `ACTION_PACKAGE_ADDED`, then
`STATUS_SUCCESS`. Then the app uninstalls it through `PackageInstaller.uninstall`; the
harness takes it out of `apps.txt`, and the app hears
`ACTION_PACKAGE_REMOVED`, `ACTION_PACKAGE_FULLY_REMOVED` and
`STATUS_SUCCESS`. The other app's uninstall the harness says no to, and the
app hears `STATUS_FAILURE_ABORTED`. The other app's
signatures are the fixture's certificate, given only when asked for, and its
uid names it (`phone-apps-signatures`).

### Links, addresses and default apps

An implicit intent with data and no package or class (`ACTION_VIEW` of a
link, `geo:`, `market:`, `mailto:`, a file of a type) is resolved by
`megler.Resolver`, for `startActivity` and for `PackageManager`'s
`queryIntentActivities` and `resolveActivity`:

- Who can take it: the app's own activities and the other apps' as the shell
  described them (`activities.json`, description form 4), whose filters
  match it as `IntentFilter.match` does (`megler.IntentMatch`): the action,
  the scheme, a scheme-specific part, else the host with its port and then
  the path (literal, prefix, suffix, `pathPattern`'s simple glob, whose `.*`
  takes the least it can, and the advanced glob), the MIME type, and every
  category the intent names. `startActivity` asks with `MATCH_DEFAULT_ONLY`:
  the filter must have `CATEGORY_DEFAULT`. (Only the scheme and the host were
  looked at before 735, and the other apps never: an app's filter for a site
  took every link of it.)
- A web link (`isDomainVerificationIntent`) goes, as on Android 12 and later,
  to the apps approved for its domain, and else to the default browser. An
  app is approved when a filter of its with `android:autoVerify` names the
  host and the site's `https://<host>/.well-known/assetlinks.json`, read
  without redirects, names its package and the SHA-256 of one of its
  certificates (`megler.AssetLinks`; kept in `links-verified.ini`, a yes a
  week, a no a day; asked off the main thread, the start decided after), or
  when the user allowed it every link of its sites (`links.<package>=all`).
  An app's filter alone is no approval: Komi Store's for
  `github.com/<owner>/<repo>` took its own sign-in page,
  `github.com/login/device`, which never opened (issue #12).
- The default browser is Windows' own unless the user chose a browser app
  (`browser=<package>/<activity>`).
- Several left: the one the user said "Always" to for that kind of intent
  (`always.<action>|<scheme>|<type>[|<host>]`), else "Open with"
  (`megler.Chooser`: a tap picks, Just Once, Always; Back opens nothing). One:
  it. None: Windows, as before.
- Another app's activity is started by the shell with the intent
  (`PhoneApps.startWith`), the app's own by `AppRunner.startOwn`, Windows'
  browser by `Native.openUrl`. The log says each with the link's scheme and
  host only (`links: https://github.com -> Windows' browser: ...`).
- Not resolved so: `ACTION_SEND` and `ACTION_SEND_MULTIPLE` (Windows' share),
  `ACTION_CHOOSER` (what it holds is), Android's Settings screens, an intent
  without action, and the launcher's.

The choices live in `defaults.ini` of the apps folder (`<shared>\phone-apps`),
which every package reads (`Native.appsFile`, `Native.writeAppsFile`):
`megler.Defaults` in the apps, `library/DefaultApps.cpp` in the shell.
Megler's Settings have Default Browser and Opened with "Always" (each
forgotten with a tap); an app's own settings have Opening Links (Verified
Links, All Supported Links, Don't Open Links), its sites, and Clear Defaults.
An app reaches the same through Android's screens:
`APP_OPEN_BY_DEFAULT_SETTINGS` for its package ("Open by default", also a
button of App info) and `MANAGE_DEFAULT_APPS_SETTINGS` ("Default apps"),
`megler.SystemScreens`.

The test app `data` checks it (`intent-filter-data`, `link-...`): its
activity `Main$Linked` has a filter like Komi Store's (`https`,
`github.example`, `/.*/.*`), a scheme of its own with a path prefix, `geo:`,
a port and one without `CATEGORY_DEFAULT`; its apps folder has a browser and
a maps app whose site filter asks to be verified. Its sign-in page goes to
Windows' browser, and to itself once allowed; a link goes to the browser
chosen; `geo:` to the app said "Always" to, else "Open with" with both; the
maps app's place, its site asked and silent, to Windows' browser.

### Android's own Settings: an app of the platform's own

The package brings Android's Settings app as Android 9 has it -- AOSP's, the APK of
Google's emulator image unchanged (`tools/android9-unpack.sh settings`,
`platform-apps/AndroidSettings.apk`, 45 MB) -- and Megler installs it once as an app of
its own (`app/Megler/ui/AndroidSettings.cpp`; `megler.androidSettings` = "installed"
after that, so a user who removes it is not given it again). Android 9's, not 14's:
Megler's `framework-res.apk` and the platform's framework it falls back on are Android
9's, so the private resources and hidden classes it was built against are there as it
expects them.

Its manifest's `sharedUserId` is `android.uid.system`, which makes it an app of the
platform's own (`J.platform_app`, `megler.Native.platformApp()`):

- **Android 9's framework after Megler's** (`add_platform_framework`:
  `platform-framework*.dex`, `platform-telephony-common.dex`,
  `platform-ims-common.dex`): a class Megler's has is Megler's, one it lacks is the
  platform's. But an interface Megler's has only as a generated stand-in with no method
  (`core/framework/gen-src`: `INotificationManager`, `IBackupManager`,
  `IConnectivityManager`...) gives its place to the platform's
  (`mg_dvm_fill_empty_interfaces`, 102 of them), or the platform's own Stub and Proxy
  were called through the empty one. And a hidden class Megler's has only as such a
  stand-in -- abstract, with no instance field, which nothing can make -- gives its place
  to the platform's where that is a class that is not abstract (`PasswordMetrics`,
  `RecurrenceRule`, `RemoteCallback`, `NetworkTemplate`, `Fingerprint`...: ten of those
  Settings names): its password screen read the fields of a `PasswordMetrics` that
  `computeForPassword` answered null for.
- **The system's services in its own process.** The service manager gives it a binder
  for every name (`megler.PlatformInterfaces.binder`), whose local interface is made for
  whatever interface the platform's code asks it for: a `java.lang.reflect.Proxy` whose
  calls go to what answers for that interface here -- `IPackageManager` (Megler's
  `PackageManager`, which knows the phone's apps), `IActivityManager` (the one user,
  running), `INotificationManager` (allowed, one channel), `IBatteryStats` (a parcel of
  Android 9's `BatteryStatsImpl` made now, its timers made and nothing counted),
  `IProcessStats` (a parcel of Android 9's `ProcessStats` made now, nothing counted, as a
  descriptor: Developer options' Memory reads it without looking for null) -- and
  every other method answering as a service with nothing would: false, 0, null, an empty
  list or array. `AppGlobals.getPackageManager()`, `ActivityThread.getPackageManager()`
  and `ActivityManager.getService()` give those interfaces (declared to the framework's
  compiler only, `core/framework/stubs`). `megler.ContextImpl` makes the platform's
  managers Megler has none of (`NetworkPolicyManager`, `NetworkScoreManager`) on them.
- **Android 9's hidden members.** A hidden method of Android 9's that Megler's class lacks
  was a `NoSuchMethodError` where Settings called it.
  `tools/compat/platform-members.py <apk> --write` finds each the APK names (as the
  runtime looks a method up) and adds it, as Android 9 declares it, answering as a phone
  without that thing would, between the markers `tools/list-stubs.py` knows, so the
  runtime says its first call (`api: ... is a stub here`): 120 methods of 44 classes for
  Settings 9. Those that matter are written by hand: the one user (`UserManager`,
  `UserInfo.owner()`), the methods with a user (`...AsUser`: the methods without one),
  `ApplicationInfo.isSystemApp` (the platform's app has `FLAG_SYSTEM`; Settings fills
  in only a system app's tiles), `queryIntentActivities` listing every activity of the
  app's own an intent reaches (its main screen is its own activities that take
  `com.android.settings.action.SETTINGS`), `LogMaker`, `PersistableBundle`'s XML,
  `NetworkStats`, `IntentFilter`'s hosts and paths, `Formatter.formatBytes`, Do Not
  Disturb's policy, `UsbManager.getPorts` and `BluetoothAdapter.setScanMode` as
  Android 9 declared them.
- **Screens of the phone's own process.** Settings' Access Point Names, SIM card
  lock, radio information and band mode run in `com.android.phone`
  (`android:process`), beside the telephony stack they reach there (`UiccController`,
  `PhoneFactory`). Megler has no such process; the phone's cellular connection is
  Windows'. `megler.AppRunner` starts none of them and says why in the log; a caller
  that asked for a result hears `RESULT_CANCELED`. Settings shows the way to none of
  them here (no Mobile network, no SIM card lock), as on a phone without mobile data.
  Access Point Names, started by its intent, ended Settings before ("UiccController.
  getInstance can't be called before make()").
- **What it changes is Megler's.** Its Default apps' browser
  (`getDefaultBrowserPackageNameAsUser`, `setDefaultBrowserPackageNameAsUser`; Windows'
  browser is `com.android.browser`), an app's Open by default
  (`getIntentVerificationStatusAsUser`: ALWAYS all its links, NEVER none, anything
  else those of its verified domains), its "Clear defaults"
  (`clearPackagePreferredActivities`, the "Always" answers) are kept in `defaults.ini`
  through `megler.Resolver`, where Megler's own resolution and its Settings read them
  (see "Links, addresses and default apps").

Checked under qemu-arm (`mg_tests --java app` on the APK, a tap a section): its main
screen, each of its twelve sections, Apps & notifications, an app's App info, Default
apps and its Browser app (choosing a browser writes `browser=` in the apps folder's
`defaults.ini`). Many deeper screens are not tried yet; a section that ends the app is
a hidden member answering what Settings does not expect, found the same way.

Location ended Settings on 758 ("Resources$NotFoundException: Resource ID #0x7f1900c6"):
it lists the location settings other packages inject (`SettingInjectorService`) and reads
each one's XML through `PackageItemInfo.loadXmlMetaData`, which looked the number up in
Settings' own resources; it was Google Play services'
`LocationAccuracyNonwearableInjectorService`'s. An item's label, icon, logo, banner and
XML meta-data are its package's now, read through the PackageManager as Android reads
them (`getText`, `getDrawable`, `getXml` of that package; `getResourcesForApplication`
gives another app's from its APK too). Under qemu with Google's GmsCore 26.41
(`MG_JAVA_GMS_APK`, the activity asked for with `MG_JAVA_START_ACTIVITY=@<file>`, as the
name has a `$`), Settings > Location opens with Google's Location Accuracy and Google
Location Sharing under Advanced; their summaries, which Settings asks each injector
service for, time out (the services do not answer here).

What 737 to 748 showed on the HP Elite x3, and the walk after it (each section and back,
Wi-Fi, Storage, System, About, Build number seven times, Developer options), was the
framework's, not Settings': a fragment added in `onCreate` had its view at once, before
`SettingsActivity` had found its switch bar (Wi-Fi ended; Android makes the view after
`onCreate`); `Activity.setActionBar` did not make the toolbar the action bar (every screen
titled "Settings", no back arrow; `megler.SimpleActionBar`'s toolbar mode); a colour of
Android 9's asked for by its number came out as one of Android 12's system colours
(the bars' titles white: `Toolbar` reads the theme's value); disabled activities were
tiles (two About, Developer options before they were on, Tips & support); and services and
hidden members answering null where Android answers something (`IProcessStats`,
`IWebViewUpdateService`, `queryExternalStatsForUser`, `loadItemIcon`, the ringer mode,
the Wi-Fi state's sticky broadcast, `ScanResult`'s and `WifiInfo`'s hidden fields).
`mg_tests --java app` with `MG_GFX_RECORD` records what an app draws, for
`--gfx-replay` to draw it again with the shell's Direct2D at the phone's density.

One fix there was Megler's for every app: an array resource's items are read in their
order whatever their keys. aapt2, as the platform's build runs it, keys each item of an
array 0, and the items, kept by key, were one (`Resources.meglerBag`).

What 778 showed on the HP Elite x3 (2026-11-23), and what came of it:

- **Dark.** Settings is of `Theme.DeviceDefault.Settings` and has no night resources of
  its own; Android 9's resources have that theme light alone, so the night mode chosen
  in Settings turned every app dark but Settings. The platform's theme is dark by night
  now, as Android 10 and later define it (`Resources.nightSettings`), and an activity
  made again for the night mode has it at once (styles' bags chosen again:
  `ResourcesImpl.updateConfiguration`). Display > Advanced > Device theme, Android 9's
  SystemUI theme (`Settings.Secure` `theme_mode`), which nothing read here, is the same
  night mode (`android.provider.Settings`, `THEME_MODE`): Automatic, Light, Dark, as
  Developer options' Night mode says it.
- **Search.** Settings 9 starts `com.android.settings.action.SETTINGS_SEARCH`, which
  Settings Intelligence answers on Android 9, with no check of its own (its search bar,
  each bar's magnifier), and ended on `ActivityNotFoundException`. `megler.SettingsSearch`
  answers it for Settings, over the app (`megler.SystemScreens`): Settings' own
  `SearchIndexablesProvider` gives its screens' XML, its entries written in code and the
  keys of what is not here, as Settings Intelligence reads them; a result opens its
  screen as Settings' `SearchResultTrampoline` does (`SubSettings`, the fragment, the
  preference's key to highlight). The main screen's search bar is a toolbar whose click
  starts it: Megler's `Toolbar` ate every touch and now lets a clickable one hear its
  click, as Android's does.
- **Android 9's members.** A scan of every method and field Settings' DEX names,
  resolved as the runtime resolves them for this app (boot class path, Megler's
  framework, Android 9's in place of Megler's empty stand-ins, `megler.members`,
  inherited constructors), found ten missing; those on screens one opens are there now:
  the Wi-Fi network selection status's `getHasEverConnected`, `isNotRecommended` and
  `getNetworkDisableReasonString` (the Wi-Fi list ended), `ActivityManager.
  getGrantedUriPermissions` (App info > Storage), `TextUtils.CHAR_SEQUENCE_CREATOR`.
  The other five are on nothing one reaches here (`AppOpsManager.OpEntry`'s constructor
  and `getDuration`, `BluetoothCodecStatus`' array of codecs, a task description's
  icon, view hierarchy dumps). And what Android makes and Megler had null: `WifiConfiguration.recentFailure` (the
  Wi-Fi list, next), `WifiManager.getWifiApConfiguration` (About phone > Device name).
  And the connection's network id is its saved configuration's (it was 0, which none
  has, and the network the phone is on showed as "Saved"), each network Windows keeps a
  profile of has connected before (a tap joins it instead of asking its password),
  `MathUtils` is Android's (Brightness level said 0%).
- **A fragment's results.** A framework fragment's request
  (`Fragment.startActivityForResult`, Android 9's `startActivityForResultAsUser`) is
  answered to the fragment, as Android's `dispatchActivityResult` gives it; it went to
  the activity, which Settings gives on to no fragment, and Sound's ringtones opened
  nothing.

Checked under qemu-arm (`mg_tests --java app`): Device theme > Dark turns Display dark at
once and the main screen as it comes back; the search bar and a screen's magnifier open
the search, "display" finds its screens and a result opens with its preference
highlighted; the Wi-Fi list keeps the network the phone is on connected and opens its
details; Sound's Phone ringtone opens the sound picker.

### Jobs, and an app's other processes

`android.app.job` (overlaid): the app's jobs are run, once for the app whichever
instance of `JobScheduler` is asked. A job runs on the main thread once its
minimum latency has passed and its content and network constraints are met,
or when its override deadline expires. The standard network types require
internet reachability and, where requested, known metering or roaming status.
An explicit `NetworkRequest` is matched as supplied against the Aurora default
route. `JobParameters.getNetwork` returns the qualifying route selected at
dispatch, or `null` if none qualified; losing that route does not stop a
running job. Its service is made as the app's
other services are (`megler.Services.service`), and `onStartJob` is called;
the job ends when that answers false, at `jobFinished`, or when `dequeueWork`
has no more work; then again after its backoff when it asks to be
rescheduled, after its interval when it repeats, at once when work was
enqueued meanwhile. Scheduling it again or cancelling it stops it if it runs
(`onStopJob`). `JobInfo` keeps what its Builder is told (its service,
transient extras, network type, latency, period, backoff, ...), where it kept
the id and extras only. A job with content triggers
(`JobInfo.Builder.addTriggerContentUri`) waits for a change of one of its
URIs told to `ContentResolver.notifyChange` (those below it too with
`FLAG_NOTIFY_FOR_DESCENDANTS`), as Android's ContentObserverController holds
it: it runs once no further change has come for its update delay (10 s unless
it says), at the latest its maximum delay after the first (2 minutes), with
`JobParameters.getTriggeredContentUris` and `getTriggeredContentAuthorities`
filled (the first 50 URIs, null beyond); scheduled again from its own run,
it takes over the changes told meanwhile and runs at once for them; one with
an override deadline runs at it, changed or not. It is watched by observers
registered while it waits, so an app without such jobs pays nothing. WorkManager's
content-URI work is such a job: run at once, as it was, it was scheduled again by
each of its runs (Files by Google: job ids 30 to 1246 in a session). Network
constraints are also checked, including an explicit `NetworkRequest`; an
override deadline can run a job without its required network. Retries retain
the trigger payload, and cancellation, replacement or completion removes the
observers. Jobs are not persisted across runs; charging and idle constraints
are not enforced, and a running job is not stopped when its network is lost.

`megler.Processes`: a component the manifest puts in another process
(`android:process`) runs in a class scope of the app's own APK
(`megler.ServiceClassLoader`; its DEX files are the bytes already read for
the app's own scope, shared, not read again: `dvm/mg_dvm_apk.c`), with an
Application of its own made from the manifest's class, whose context is the app's but for its class loader, its
Application and its `ActivityManager`, which names that process for this pid.
The code there has statics of its own. Play Store's Application builds an
object graph for each of its processes by the name of the process it runs
in, and its download service (`:download_service`) asked for its own part of
it and had the main process's; the services of such a process are made
there now (`megler.Services`). Their binders reach the rest of the app
through `transact`, as AIDL's `asInterface` takes another scope's object for
a remote one.

The app's own scope is the process of the activity it is started for
(`Processes.own`, named by `megler.AppRunner.run` before any of the app's code
runs): its launcher activity's, or the one another app asked for
(`Native.requestedActivity`), as Android starts the process an activity's
manifest names for it; an `<activity-alias>` is its target's
(`Manifest.processOf`). For most apps that is the package's own. The Google
app (17.6) has its launcher's `GoogleAppActivity` in `:googleapp`, Gemini's
link opens its `GatewayActivity` in `:search`, and only three services are in
the package's own process; its Application builds the object graph (Hilt's
component) of the process it is told it runs in, and told the package's
own, `GoogleAppActivity` ended its start with "Missing entry point ... Cannot
cast tdd to bkxw". Every
place that names the process says the own scope's: `Application.getProcessName`,
`ActivityThread.currentProcessName`, `Process.myProcessName`,
`ActivityManager.getRunningAppProcesses` and `getMyMemoryState`
(`Processes.current`: a scope's code is told its scope's), and the core's
`/proc/self/cmdline` and the `Name` of `/proc/self/status`
(`Native.setProcessName`, `mg_fs_set_process`); and hosted Google Play
services' application, which takes the process its code is told for its main
one (`megler.MicroG`). The package's own process is then a scope like any
other, for its services and activities. An activity of another process than
the own scope's is made in that process's scope, with its Application and on a
base context of its own with that process's class loader, Application and
`ActivityManager` (`AppRunner.make`, `Processes.Scope.activityBase`), its
intent's objects made again by that scope's classes; the app's Instrumentation
is not asked for it. The test app `procs` runs both ways (its launcher in the
package's process; started for its activity in `:far`), each component saying
the process it is told and the Application it has. Not done:
the providers of every process are made in the own scope as the app starts (on
Android a process installs its own, and another's starts that process when
asked), and a receiver of the manifest in another process than the own
scope's is not run (`megler.Broadcasts`); `/proc/self` says the own scope's
process to a scope's code too, there being one native process, and
`ActivityThread.currentApplication` is the own scope's Application. Google
Play services' own package run as an app keeps its processes one, as in every
app that hosts them.

The scope is over the app's base APK, and its native libraries are the app's
library folder's (`ApplicationInfo.nativeLibraryDir`, where the Java driver
puts the libraries of every APK of the app): `ServiceClassLoader.findLibrary`
names the file there when there is one, else the base's own
(`<apk>!/lib/armeabi-v7a/...`). Play Store from a bundle has its libraries in
its split for 32-bit ARM, which the scope is not over: its background process,
which installs apps, could not load `libmappedcountercacheversionjni.so`, and
every install from Play Store ended in "Can't install the app" (its error 1000,
package 574). The test app `splits` has a service in a process of its own
(`.Other`, `:other`) that loads the library of its split and calls it.

The scope's loader is a `PathClassLoader`, as Android's loader of a process
is: `megler.ServiceClassLoader` extends it, its path list holds the APK's
`DexFile` (which, opening the APK for that loader, is what makes the scope:
`DexFile_openDexFileNative`, `dvm/mg_dvm_art.c`) and the library folders
`findLibrary` looks in, and its parent is the boot class path's loader, as
the app's own loader's is (a hosted service's has none, as before). Facebook
Lite's shell reads `BaseDexClassLoader.pathList`'s `dexElements` in every one
of its processes and puts a loader of its own in the loader's `parent` field;
in its push process `:fbns` that was "Expected receiver of type
dalvik/system/BaseDexClassLoader, but got megler/ServiceClassLoader"
(packages 696, 699). A class is looked for in the scope first (all of a
scope's classes are there at once), and a parent the app has put there is
asked for what the scope has not.

A file the code of such a process opens for no loader (`DexFile.loadDex`), or
one opened for the scope's loader, joins that scope, once, as one the app's
own process opens joins the app's path; a loose DEX file whose bytes were
read before (same size, checksum and SHA-1) shares them. Facebook Lite keeps
all but its shell in DEX files it unpacks into its data folder and opens so
in each process: `:fbns` found them on the app's path already, got none of
their classes, and neither its Application's delegate
(`com.facebook.lite.LeanClientApplication`) nor its service
(`com.facebook.rti.push.service.FbnsService`) was found. A hosted service's
code (Google Play services, the WebView) opening a file for no loader does
what it did. The data test app's `:elsewhere` process reads its loader as
Facebook Lite does and opens a DEX file of its own ("process-loader"). Not
done: the scope is over the base APK alone (code in a split is not in it),
and a class a DEX reference does not find never asks the loader (a loader of
the app's that opens a file only when a class is missing is asked by
`loadClass` and `Class.forName` alone).

An uncaught exception of a thread of such a process ends that thread alone,
as one of Google Play services' does, and the log says whose it was
("process com.facebook.lite:fbns's thread ..."; `megler.Processes.threadsOf`):
it said "Google Play services' thread" for every scope.

`System.exit`, `Runtime.exit` and `Runtime.halt` (so `Process.killProcess` of
its own pid) called by the code of such a process end that process alone, as
Android ends only the process that calls them: the core's `JVM_Exit`
(`dvm/mg_dvm_jvm.c`) asks `Processes.exiting`, which ends the process
(`Processes.end`: dead, so that the next component of it makes a fresh scope
with an Application of its own; its services gone, without their
`onDestroy`, their clients in other processes told `onServiceDisconnected`)
and throws `Processes.Exited`, which unwinds the calling thread -- the main
thread, every process's here, goes on past it in its `Looper` -- instead of
ending the app. Fennec's Gecko child processes (`GeckoServiceChildProcess`)
call `System.exit(0)` in their service's `onDestroy`, and the whole app ended
with them (issue #32). The test app `procs` has such a service (`Exiting`, in
`:exiting`). The threads the process started go on, as above.

An app that restarts its own process does it Android's way: it starts an
activity and ends the process, and Android starts a process anew for the
activities its task still has. Jake Wharton's ProcessPhoenix 1.x
(`triggerRebirth`) starts its activity `ProcessPhoenix`, declared in
`:phoenix`, with the intents to start again among its extras, and calls
`Runtime.exit(0)` before that activity is made; Android starts `:phoenix` for
it, whose `onCreate` starts those intents, finishes and exits too, and Android
starts a fresh main process for them. Here the own scope's exit ended the
whole app: Viber did that about twenty seconds after every start and closed
on the user each time (0.1.0.758, a Lumia 950 XL).
Now the activity starts posted to the main thread and not made yet are
remembered (`AppRunner.startOwn`, `megler.Restarts.posted`), and when the
app's own process ends -- the core's `JVM_Exit`: `Runtime.exit`,
`System.exit`, `Runtime.halt` and so `Process.killProcess` of the app's pid --
with any of them still to come, or with an activity of another of its
processes on the stack, whose process Android keeps, their intents are
written out whole (`megler.Flat`) into the services' shared folder,
`intents/<package>/restart`, the core is told (`Native.restartAsked`), and
the shell asks for the app to be started again (`megler_restart_asked`,
player/Session.cpp: Windows' own restart of the package on a PC,
`CoreApplication.RequestRestartAsync`; on Windows 10 Mobile, whose API has
none, Megler's own package, `megler:relaunch`, which starts the app's package
again once the ending process has let go of a file of the shared folder it
holds, shell/Relaunch.h). The new process takes the record
(`Restarts.take`, in `AppRunner.run` before any of the app's code), runs as
the process of its first activity (`Processes.started`) and starts those
intents, in order, in place of its launcher activity; another app's request
that came meanwhile comes after them. ProcessPhoenix's two steps are two such
starts: the main process ends with `ProcessPhoenix` to come, the app runs as
`:phoenix` for it, and `:phoenix` ends with the main intent to come, which
the next start runs as the main process. An exit with nothing to come ends
the app as before. A record older than a minute is not taken (the user's
next start is then the launcher's), and an app that has asked so ten times
in a row, each within a minute of its start, ends the eleventh time. The test
app `phoenix` does what ProcessPhoenix 1.x does, three runs over one data
folder (`mg_java_tests.c`, `run_phoenix`; the core stays past the app's exit
there, `mg_guest_exit_stays`). Not done: ProcessPhoenix 2 and later, whose
`:phoenix` calls `Process.killProcess` of the main process's pid before it
starts the intents. Each process has a pid of its own since issue #93
(`megler.Processes.make`), but the app's own process, 4242, is ended by
`Runtime.halt` here, which ends the process of the code that asks, `:phoenix`
itself, so its intents are never started; that needs the own scope's end
without the caller's.

Why Viber restarts. Its databases (`viber_messages`, `viber_data`,
`viber_prefs`, `viber_app_prefs`) are opened through its own SQLite
(`libsqliteX.so`, SQLite's Android bindings `org.sqlite.database`) with an
error handler of its own: told of a corruption (`onCorruption`), it counts
it in a preference (`db_corruption_messages_count`,
`db_corruption_contacts_count`), runs an integrity check, closes the database
and, two seconds later, restarts the app through ProcessPhoenix
(`ViberApplication.exit(null, true)`); the fourth time in a row it lets the
platform's handler delete the database file, and restarts. In each of the
three logs the app's SQLite said "database disk image is malformed (code
11)" ten to fifteen seconds into the start, and the restart came three to
nine seconds later. Which database, and whether its file is malformed on the
disk or Megler gave SQLite something else than the file holds, the logs do
not say: the bindings tell of a corruption through the event log
(`EventLog.writeEvent(75004, path)`, `sqlite_db_corrupt`), which now says it
in the log ("I/EventLog: sqlite_db_corrupt: <path>"), and the core's lines of
what goes wrong with a database's file -- a write cut short, a flush refused,
two libraries' locks on it -- now come for a file SQLite locks whatever its
name, where they came only for names that end in `.db`, `.sqlite` or
`.sqlite3` (`sqlite_lock_at`, bionic/mg_libc_io.c).

Each such process has a list of security providers of its own, as on Android,
where `java.security.Security`'s list is the process's: what `insertProviderAt`,
`addProvider` and `removeProvider` change, and what `getProviders`,
`getProvider` and every JCA lookup (`Cipher`, `MessageDigest`, `SSLContext`...
`getInstance`, with a provider's name or without) read. The Google app's
Application puts Google's SslGuard first in the list of every process it runs
in and throws "Failed to install SslGuard with top priority." when
`insertProviderAt` answers other than 1; with the one list of the virtual
machine, its `:search` (Gemini's screens) ended so whenever `:googleapp`, its
launcher's, was the app's own process and had put SslGuard there before
(0.1.0.739, the Elite x3), and the same in `:interactor`. Libcore's
`sun.security.jca.Providers` (the libcore overlay: `Providers.java.members`
and `.replace`) answers its system-wide list (`getSystemProviderList`,
`setSystemProviderList`, which `Security` and `GetInstance` go through) with
the list of the process of the code that asks, where that is one of these
scopes: the class scope the runtime names for the code, as for the locks of
files (`meglerScope`, `code_scope` in `dvm/mg_dvm_art.c`: the innermost frame
of an app's code or of a scope's, else the scope whose code started the
thread -- so the platform's code calling on such a process's behalf, and a pool
thread it started, count as its). A scope's list is made before its
Application (`Processes.ownProviders`) as a fresh process's: the platform's
providers as `megler.AppRunner.run` had put them in just before the app's code
ran (`Processes.providersReady`: AndroidKeyStore, the network security
configuration's). The app's own process, Google Play services and the other
packages hosted here, and the platform's threads have the system-wide list as
before, and an app with one process never has another list. The test app
`procs` has the Application of each process put a provider of one name first
(both at 1), each activity find its own process's by `getProviders`,
`getProvider` and `MessageDigest.getInstance` with and without the provider's
name, and the other process's removing its own leave the first's. Not done:
what libcore keeps once for the virtual machine beside the list -- the
security properties (`Security.setProperty`: SslGuard names its socket
factories there), `SSLContext.setDefault`/`getDefault`, the defaults of
`HttpsURLConnection` and `SSLSocketFactory.getDefault` -- stays one for all
the processes, the last to set it winning; and Google Play services' code
called from such a process (`ProviderInstaller`) changes the system-wide list,
its code being its own scope's, as before.

A process whose Application throws as it is made ends, as on Android, where
`handleBindApplication` throws "Unable to create application" and the process
crashes before the component it was started for is made, the app's other
processes going on. The log says so as Android's does (`FATAL EXCEPTION`, the
process's name, "Unable to create application ...") and in a line of
Megler's, and from then on its components are not made (`Processes.of` throws
`Processes.Ended`): an activity's start fails with a line in the log and the
caller that asked for a result hears `RESULT_CANCELED`, a service is neither
started nor bound, a job whose service it is is not run (and is forgotten,
as a job that cannot start is), and the app goes on. Such a process's activities were
made in its scope with the Application it had half made (or, where none was
made, in the app's own scope with the own process's): the Google app's Gemini
screen was made so in `:search`, whose Application had not put its SslGuard in,
and its failure ended the whole app (0.1.0.739). The test app `procs` starts
`Broken` in `:broken`, whose Application throws. Not
done: Android's dialog that the app has stopped, a later start making the
process again (here it stays ended until the app is started again), and the
threads its Application started, which run on.

A context made from one of such a process's -- `createConfigurationContext`,
`createPackageContext` of the package itself, `createAttributionContext`,
`createContext`, `createContextForSplit`, the storage contexts -- is that
process's too (`Processes.ProcessContext.ours`): its Application, class loader
and `ActivityManager` are the process's, where the base's made one of the app's
own scope. The Google app's Gemini screen (`robin.main.MainActivity`, in
`:search`) asks the Application of such a context for its object graph and
had `:googleapp`'s, of another class scope: "Given component holder class
VelvetMultiprocessRoot_Application does not implement interface fhmq or
interface fhmr", which ended the app (0.1.0.739; under qemu still once
`:search` had its SslGuard). The test app `procs` checks a configuration
context and the package's own of each activity.

### Isolated processes, and Chrome's renderer

Chrome 158 has its renderers, and could have its GPU and utility processes,
in Android services of processes of their own: `SandboxedProcessService0`
(`android:isolatedProcess`, `:sandboxed_process0`), bound by
`Context.bindIsolatedService` with an instance name for each renderer, and
`PrivilegedProcessService0..N`. The browser hands each, through its binder's
`IChildProcessService.setupConnection`, a `Bundle` with the command line
(`--type=renderer ...`) and descriptors -- Mojo's channel, a socket pair's
end, the field trials' shared memory, the APK's paks and V8 snapshot by their
offsets -- and the child loads its own libchrome.so, registers the
descriptors and runs `ContentMain`; it `_exit`s when its channel closes. The
two talk Mojo over the socket pair and pass every shared memory region and
every other channel over it as descriptors (SCM_RIGHTS). Megler wrote
`--single-process` into `/data/local/chrome-command-line`, which Chrome 158
does not support: its renderer, on a thread of the browser's, ended at the
CHECK that begins the function registering its URL schemes
(`CommandLine::HasSwitch("type")`, libchrome+0x3325fa8; packages 755-757).

A Windows phone's app cannot start a second Windows process, so a child
process is a scope inside the app's (`megler.Processes`), and the pieces were:

1. The linker can already hold a second copy of a library: a class scope of
   the app's other processes (`megler.ServiceClassLoader`) is a scope of the
   linker's of its own (`mg_ld_set_scope`), whose libraries are its own
   copies -- their own data, relocations, TLS blocks and JNI_OnLoad -- and a
   native method of its classes is bound to its copy. Chrome's linker
   (`android_dlopen_ext` into a reserved range) finds and places the copy of
   the caller's scope. What was missing: a thread made by such a copy ran in
   the app's scope (its `dlsym`, `dlopen` and `FindClass` found the browser's
   copy); now a thread is its start's library's scope (`mg_pthread.c`), and a
   native thread's `FindClass` looks in its process's classes (`mg_jni.c`).
2. Descriptors over AF_UNIX (SCM_RIGHTS, `mg_net.c`): none passed; now
   sendmsg holds each one's open file and the reader gets a descriptor of its
   own, as Linux gives it (test: `mg_net_tests.c`, "descriptors passed").
3. The process itself (`megler.Processes.instance`, `Services.bindIsolated`):
   an isolated service bound with an instance name is made in a process of its
   own for that name, as Android starts one -- its own class scope, linker
   scope and Application -- told on the binding's executor; its code is told a
   pid of its own (`Process.myPid`, and `getpid` in its native code), that it
   is isolated (`Process.isIsolated`); `exit` and `_exit` in its native code
   end it alone (`mg_bionic_set_process`: the calling thread waits for good,
   its death is reported), as do its last binding going (Android kills an
   isolated process with no service left; Chrome's service would
   `System.exit` in its `onDestroy`, which here would be the app's) and
   `Process.killProcess` of its pid; its connections hear
   `onServiceDisconnected`. `bindIsolatedService` said false before ("Failed
   to establish the service connection"), and `bindServiceAsUser`, which
   Chrome calls by reflection on the base context for its other services,
   too. The test app `isoproc` binds an isolated service as two instances
   with a native library each (`run_isoproc`).
4. Chrome's command line (`mg_libc_io.c`): Chrome itself (and its beta, dev
   and canary) without `--single-process`, the GPU in the browser
   (`--in-process-gpu`) and one renderer process (`--renderer-process-limit=1`):
   each copy of libchrome.so takes 100 MB of the 2 GB of addresses, and the
   browser leaves room for one more. Since 0.1.0.795 also no partial site
   isolation (`--disable-site-isolation-trials`, below). Other Chromium-based
   apps keep a single process on a 32-bit Megler. On a 64-bit one (ARM64,
   x64), whose addresses are no limit, every Chromium-based app gets the
   same processes, without Chrome's low-end mode: in a single process
   Microsoft Edge's renderer added an observer to a registry of the
   browser's at its first navigation's commit and ended at Chromium's check
   that it was the registry's own sequence (Lumia 950 XL, 0.1.0.817). The
   flag `chromium-single-process` keeps such an app in one process.

On the phone (0.1.0.759, the Elite x3): Chrome binds its renderer as
`SandboxedProcessService0` instance "0", which is made in
`com.android.chrome:sandboxed_process0:org.chromium.content.app.SandboxedProcessService0:0`
(pid 30001, its `SplitChromeApplication` told `isIsolatedProcess=true`), its
`ChildProcessService` created and set up, and its own libchrome.so loaded by
Chrome's linker into a range of 192 MB of its own (the browser's address,
which it asks for first, being taken: "ReserveAddressWithHint ... was not
free to use"). The browser then ended at Mojo's question whether the kernel
has `memfd_create` and `eventfd`, which it asks with every flag set and
CHECKs that the answer is EINVAL (`mojo/core/channel_linux.cc:947`, "Check
failed: . : Success (0)"; the same CHECK ended 757 after its renderer's):
both made a descriptor whatever the flags. They refuse unknown flags now, as
Linux does (`mg_libc_io.c`). On 0.1.0.760 that CHECK is passed, and the
browser ended next at its compositor's surface, before the renderer had
done more than load its library: Chromium asks `libandroid.so` by `dlsym`
for every `ASurfaceControl` and `ASurfaceTransaction` function of the
Android the platform says it is, and Megler, which says Android 14, had
those of Android 10 only ("Unable to load ASurfaceControl_fromJava on sdk
34"). The ones of 12 to 14 are there now, as the others are: no layer, no
effect (`mg_ndk.c`).

Chrome told Android 10 or later gives every frame to a layer under its
SurfaceView's window (`features::IsAndroidSurfaceControlEnabled`,
`gpu::ImageTransportSurface::CreatePresenter`), which Android's
SurfaceFlinger shows; with no layer it had nothing to show and no
transaction acknowledged. The layers of a window are composed into it now
(`mg_ndk.c`, surface control): a layer made from a window is its root, each
transaction applied draws the window again from its visible layers'
hardware buffers by their geometry, siblings by z, clipped, and calls the
transaction's callbacks with stats. On a SurfaceView's window, where the
shell keeps pictures on the graphics processor, the buffers' textures are
drawn into a pbuffer of the window's (`mg_egl.c`, `mg_egl_ahb_compose`, in
the hardware buffers' context) and handed to the shell as the view's picture
by its id, which the view draws in its place as it draws MediaCodec's
(`mg_java_ndk.c`, `vw_compose`): nothing read back, as SurfaceFlinger
composes them. Elsewhere, or where that cannot be, each buffer is read back
and copied into the window's software buffer, which goes to the view as a
Bitmap. That copy was Chrome's only way up to 0.1.0.779: for each frame a
read-back of its 1440x2308 buffer, a copy, a conversion into a Bitmap and the
Bitmap's upload, and 13 MB of memory for the CPU kept for every buffer of its
queue besides the window's own and the two Bitmaps -- on the HP Elite x3
(778) Chrome's window showed 17 pictures in 5.5 s while a page was scrolled,
and then, its process's addresses short (three copies of libchrome.so at
once, the largest free stretch 9 MB), Direct3D refused a texture, ANGLE lost
Chrome's GPU context on that GL_OUT_OF_MEMORY and every new one as it was
made, and the page stood still for the rest of the run. Not done:
transforms, blending of translucent layers, other formats than 32-bit RGBA,
a TextureView's window composed on the graphics processor, Mesa's.

On 0.1.0.765 Chrome's browser ran with its renderers apart and drew its New
Tab Page; a page it opened (m.youtube.com) stayed white, and Chrome ended a
minute in. Every process Chrome starts -- its renderer, a spare one, a
utility process, each a `SandboxedProcessService0` instance -- loads a
libchrome.so of its own, 101 MB (and its linker's 192 MB reservation where it
gets one), and Chrome ends the spare and utility ones as it goes. An ended
process kept all of it: its threads waited for good, its copy and what the
copy had mapped stayed. Four copies in, there was no room for a fifth ("ld:
libchrome.so: no address space for 101 MB"), Chrome started one renderer
after another and each failed so, and with the largest free stretch of the
2 GB 26 MB Direct3D could not allocate (an Adreno's driver takes addresses
32 MB at a time): ANGLE loses a robust context on any GL_OUT_OF_MEMORY
(its frontend feature `loseContextOnOutOfMemory`, on by default), so Chrome's
GPU contexts were lost (`GL_UNKNOWN_CONTEXT_RESET`, 0x8255) and every new one
was lost as it was made; then the renderer that drew the page, and at last the
browser, ended in Chrome's own crash for a 2 MB super page PartitionAlloc
could not reserve (`libchrome.so+0x2831788`, `r4` 0x200000).

An ended isolated process gives back what it held now, as the kernel does
(`mg_libc_misc.c`, `mg_bionic_end_process`, which `megler.Processes.end`
calls through `Native.processEnded`). Its threads stop for good where they
look next: the end of a wait (`mg_gwait`, `mg_gsleep`, a wait for
descriptors), or in the middle of its code, where the signals' pump
interrupts them; a thread its native code made stops so, and one of its Java
threads while it runs its code. Another thread of the app's in a call of its
classes' native methods (Megler makes an isolated service's binder calls on
the caller's thread) is waited out, not stopped, and such a call made after
the end throws instead of running (`mg_dvm_interp.c`). Once none of them can
run its code, a thread of the core's takes its own copies of the libraries
out of the linker's lists (`mg_ld_unload_scope`: lookups, `dlsym`,
`dl_iterate_phdr`, unwinding, `r_debug`, the guest code's ranges), unmaps
every mapping they made (`mg_mem_unmap_made_by`, by the mapping's maker: the
linker's reservation with the image in it, the heaps' super pages, V8's),
gives back their own reservations, and forgets their exit functions, signal
handlers and thread keys. A process whose threads have not all stopped in 30
seconds keeps it all, with a line naming them. The test app `isoproc` checks
it: each of two renderers maps 4 MB, registers an exit function and a thread
key, and starts four threads -- waiting for good, sleeping, in timed waits,
spinning -- and each end stops them and gives it all back, and the app's own
exit runs none of it; then twenty more processes are bound, asked and let go
one after another, each a fresh one.

On 0.1.0.769 Chrome ran its New Tab Page for the whole two and a half minutes
it was given, where 765 ended in one: seven of its processes ended and gave
back what they held (101 MB of library and 6 MB of mappings each that had
loaded it), the next copy went where the last had been (77CF0000 three times),
and no GPU context was lost. A third copy at once still found no room now and
then ("no address space for 101 MB" four times; 351 MB free, its largest
stretch 67 MB, 1347 MB committed): Chrome starts a spare renderer and utility
processes beside its renderer, each with a libchrome.so of 101 MB, and the rest
of the app -- Google Play services in it, the graphics -- leaves room for two.

On 0.1.0.782 (the HP Elite x3) Chrome froze a few seconds into a heavy page
(4pda.to): ANGLE lost its GPU contexts on GL_OUT_OF_MEMORY with 134 MB of the
2 GB free and the largest stretch 3 MB, and a renderer started later found no
101 MB for its libchrome.so. Only two copies were loaded then, the browser's
and its renderer's (the memory line's "native libraries 422 MB" also counted
two that had ended: what an ended process's copies held is no longer in it).
Both had been loaded by Chrome's linker into a range of 192 MB of its own, the
image at its start, and the linker unmapped the rest of each, some 90 MB, which
stayed taken: the host gives a reservation back only whole ("186 MB of it
unmapped by the app and kept until the rest goes"). A big reservation is made
of pieces of a megabyte now (`mg_libc_mem.c`, "pieces"), and what the app
unmaps of one goes back to the system at once, but for the megabyte that holds
the library's end: each copy of libchrome.so costs its 101 MB and no more.
Sharing a copy's read-only pages with the others' (95 MB of libchrome.so's 101)
saves memory and not addresses: each copy's code reaches its own data at
fixed distances from itself, so every copy needs its own 101 MB of addresses
wherever its pages come from. A library the loader maps itself does share them
now, and is filled as touched (docs/ARCHITECTURE.md, "Code shared between
copies, and filled as it is touched"): Microsoft Edge's 222 MB libchrome.so on
a 64-bit Megler, loaded by System.loadLibrary in each of its processes, is one
text for the browser and its renderers. Chrome's own linker on 32-bit Android
places its copies in reservations of its own (`android_dlopen_ext`), which keep
their private pages. The core test "one library in two of the app's
processes" loads libt_dep.so into two scopes' ranges as Chrome's linker does,
and checks each copy's data its own and what is left of each range.
Under qemu (Chrome 158 with this change, five minutes from its start) the
browser's range and each child's gave back 90 MB as Chrome's linker unmapped
them ("mmap: 90 MB of a reservation (libchromium_android_linker.so's
mappings) that the app unmapped are the system's again"), and a child that
ended gave back 108 MB of mappings (what was left of its range, and its own)
where it would have given back 198. Chrome started eight sandboxed children
there, six at once at the most, with `--renderer-process-limit=1`: its
renderer, and utility processes or spare renderers beside it, which Chrome
asks for (`bindIsolatedService`) and Megler does not add to. Which is which
is not in the log: the child's command line (`--type`) reaches it in a
Bundle Megler does not see.

On 0.1.0.792 (the HP Elite x3) Chrome showed a 4pda.to page it had open
before, and a Google search typed into its address bar never came: the page
stood still, the rest of Chrome went on, and a minute later Chrome ended.
Two processes Chrome started 19 s in (utility ones, by how they ended: their
code called exit) found no 192 MB for its linker ("ReserveAddressWithHint:
mmap: Out of memory"), loaded their copies through System.loadLibrary (101 MB
each) and ended 3 s later, giving them back; 30 s on, the process had 358 MB
of addresses free in no stretch of more than 17 MB.
Windows hands out addresses from the bottom up, the lowest free range that
holds an allocation, and what comes and goes there -- threads' stacks, the
heaps' segments, the Java heap's arenas, the Adreno driver's 32 MB at a time
-- had taken the two ranges given back for the lowest holes they were. As
the keyboard came up Chrome's surface became 1440x2476 and Direct3D found
no room for its buffer's texture (a C++ exception in d3d11.dll under
`TextureStorage11_2D::ensureTextureExists`, the largest stretch 29 MB at the
last count, short of the driver's 32): ANGLE lost the context on that
GL_OUT_OF_MEMORY, and Chrome's GPU never came back ("Failed to make current
since context is marked as lost" 86 s later): on Android Chrome ends its GPU
process after a lost context and starts another, and in the browser's process
(`--in-process-gpu`) it cannot, and "just hope[s] for recovery"
(`GpuServiceImpl::MaybeExitOnContextLost`). The renderer Chrome started for
the search 10 s later found no 101 MB ("ld: libchrome.so: no address space
for 101 MB"), and neither did the next.
A library's image and a big reservation of the app's -- Chrome's linker's,
of pieces -- are reserved at the top of what is free now (`mg_libc_mem.c`,
"where what is big and lasts goes"): what comes and goes stays at the bottom
and reaches them only once nothing below has room, and a process's copies
that end leave their range at the top for the next one's. The core test
"mmap: a big reservation lasts" checks it on this PC's Windows (forced on
there, a 64-bit host; qemu places mappings its own way, and there it checks
only that they are made).

That search needed a process of its own because Chrome isolates sites on a
phone with more than 1900 MB of memory (this one has 3.2 GB): sites where a
password was typed or an OAuth login made, and those that send
Cross-Origin-Opener-Policy, as Google's search does
(`site_isolation_policy.cc`, the partial site isolation of
crbug.com/849815). `--renderer-process-limit=1` says when a new page is to
share a renderer, and shares it only with a renderer that suits the site: one
locked to another site does not, and Chrome starts another past the limit.
Android's Chrome does the same on such a phone; Megler starts no process
Chrome does not ask for.

So since 0.1.0.795 Chrome's command line has `--disable-site-isolation-trials`:
no site is locked to a process of its own, as Android's Chrome isolates none
on a phone under 1900 MB, and every page shares the one renderer. Every
process of an app shares one 2 GB of addresses here, less than such a
phone's Chrome counts on: on 0.1.0.794 browserbench.org, opened from
DuckDuckGo's results (DuckDuckGo sends Cross-Origin-Opener-Policy), had a
renderer started for it past the limit, whose libchrome.so found no 101 MB in
one piece ("no address space for 101 MB": 395 MB free, the largest stretch
40 MB), and the page never showed. The price is Android's on a small phone:
a site's pages may share a renderer with another site's.

And Chrome is told it runs on a low-end phone (`--enable-low-end-device-mode`,
which base's `SysInfo::IsLowEndDevice` and the Java `SysUtils.isLowEndDevice`
read): it keeps less memory, its GPU's included. Its GPU context was lost on
0.1.0.793-794 when a texture found no room at about 1 GB in use. Only Chrome
is told so; other apps hear what the phone is.

What cut the addresses up was Chrome's short processes. At times (on
0.1.0.798, a minute after it started; not in every run) Chrome 158 starts a
sandboxed process every few seconds, which loads its copy of libchrome.so
and is let go a second later -- thirteen in fifty seconds -- and each ended
process left some of its own behind. Its views of shared memory
and of files were nobody's (`mg_libc_mem.c`: only anonymous mappings knew the
library whose code made them), so the end of the process, which unmaps what
its copies of the libraries mapped (`mg_mem_unmap_made_by`), left them: the
views grew from 393 to 527 MB in that minute. A view now knows its maker as
any mapping does, and goes with its process (test: `mg_tests.c`,
`test_process_copies`, a view the first process's copy of `libt_dep.so`
maps).

And its threads stayed: a thread of an ended process stopped for good by
waiting forever (`mg_libc_misc.c`, `process_park`), and its stack with it --
four to six threads a process, stacks of 1 to 4 MB, the core's threads from
143 to 199 in that minute. A thread the process made itself (by its native
code, or a Java thread its classes started) now ends where it stops, or where
it called `exit`: the runtime's end hook forgets it, and Windows gives its
stack back. Its record, its guest thread block and its Java `Thread` stay;
any other thread waits as before, and so does every one on a POSIX host (the
tests' under qemu), where the stop may be in a signal's handler over guest
code. The flag `park-ended-threads` keeps them all waiting, to compare.

With room enough (0.1.0.798, a run without the short processes) Speedometer
3.1 opened and ran to its 36th step of 380, and its renderer ended there: a
fault on a page another thread had repaired runs again, and the fourth at one
address on a thread was taken for the app's own (`mg_libc_mem.c`,
`now_accessible`). The count never started again, and PartitionAlloc writes
the same word of a slot span each time its pages are given back and taken
again, about once a second: four such races, seconds apart, ended the
renderer. Only faults within 50 ms of each other count together now (test:
`test_fault_races_apart`, Windows' host). And the page stayed as it was,
Chrome never told: the renderer's main thread had ended with the fault's
exception, and its process ran on without it. A process with a pid of its own
(an isolated one) now ends when a thread of it ends with an uncaught
exception, as Android's runtime ends it, and those who bound its services are
told (`Processes.endForUncaught`; test: `isoproc`'s thrower). Since issue #93
every process of the app's has a pid of its own, isolated or not -- Fennec 161's
GPU process checks that a content process's pid is not its own
(`CompositorManagerParent::Create`), and with the app's in both it ended Gecko
-- and ends so too: Fennec's GPU process went on with no Gecko after its Gecko
thread faulted, and the browser, never told, showed a white page (test: `procs`,
its other process's thread that throws, and each process's pid).

Chrome ended in `eglDestroyImageKHR` (egl::Image::onDestroy reading
0xe5e5e5e5) on the thread whose context had been lost: an EGL image whose
source was freed while it lived. ANGLE copies an image's source for it as the
source goes, the copy as big as the source, and frees the source even when
the copy fails -- for want of room, or of a source Direct3D never had room
for, as the buffer of 1440x2476 was (`mg_egl.c`, "images of textures ANGLE
cannot copy"). The source goes no more while an image of it
lives: a hardware buffer's texture stays while an image of the buffer lives,
which holds the buffer as Android's EGL holds a GraphicBuffer ("hardware
buffers"); a texture the app deletes is kept for its images, of any format
now; and the last context of a share group, destroyed while an image of its
textures lives (Chrome destroys the contexts it has lost), is kept and
destroyed with the last such image.

On 0.1.0.793 (the HP Elite x3) Chrome's GPU context was lost the same way
0.6 s into a search on duckduckgo.com (962 MB in use, 504 MB of addresses
free, the largest stretch 31 MB), and from then on every SharedContextState
Chrome made said `GL_UNKNOWN_CONTEXT_RESET` at once ("InitializeGL failure
driver error : 33365"), about thirty a second, 31000 times in 22 minutes,
with the Direct3D device there all along. No context of ours was born lost:
Chrome draws on an ANGLE of its own over this EGL (its OpenGL ES back end,
`DisplayEGL`), which runs its contexts on one context of ours: its display's
renderer, made to be lost on a reset as the display is initialized and kept
as long as the display, for every context of Chrome's default virtualization
group (`kDefault`, -1, which is `EGL_DONT_CARE`: `GLContextEGL::InitializeImpl`,
`DisplayEGL::createContext`; another group has a renderer of its own, kept
while a context of the group lives); a context of Chrome's asks ours for its
reset status (`ContextGL::getResetStatus`). Our ANGLE had lost that one for
good on the `GL_OUT_OF_MEMORY` -- its front end's `loseContextOnOutOfMemory`
marks a context made to be lost on a reset lost at its first such error and
keeps it so (`ErrorSet::handleError`, `mContextLostForced`) -- and Chrome's
display lives as long as its GPU, here the browser's process, so each context
Chrome made after was run on the lost one. Android's drivers lose no context
for `GL_OUT_OF_MEMORY`: the call fails, the error is told, and the contexts
Chrome makes after work on the same context of the driver's (in its own GPU
process Chrome would end the process on a loss and start another, with a
display of its own). The app's display is made without that feature
now (`mg_egl.c`, `k_app_features_off`), as Android's drivers have it: a
`GL_OUT_OF_MEMORY` the app is told is said in the log, with the memory, the
addresses and the context ("gl: the app is told GL_OUT_OF_MEMORY"), and a
device removed or reset is still a reset to every context. And the app's swap
of a window surface on a view -- the layer's, which hands the frame to the
shell and never calls ANGLE's eglSwapBuffers -- says EGL_CONTEXT_LOST once
the device is removed, as Android's EGL after a GPU reset (`mg_egl_angle_lost`,
`test_angle_device_removed`): Subway Surfers' Unity, its device hung at its
main menu (HP Elite x3, 0.1.0.888), was told every frame was shown. A context that
says it was reset is named in the log (the app's how-manieth, how long ago it
was made, how many were made after it), which tells one asked again from one
made anew. The win suite's ANGLE test (`gl1_out_of_memory`) has a context
made to be lost on a reset find no room for a draw on this PC's ANGLE: on a
display made as ANGLE makes it, the context says 0x8255 from then on and
draws nothing while a new one made after says no reset and draws; on the
app's display the context is told `GL_OUT_OF_MEMORY` once, says no reset and
draws, and a new context sharing it draws. Not seen on the phone yet; and the
room Direct3D lacked is still lacking there: with the largest free stretch
under the driver's 32 MB, Chrome's surface of 1440x2476 is refused again,
and Chrome can only draw again once there is room.

A fatal fault in its code on a thread of its own -- one its native code made,
or a Java thread its classes started -- ends that process alone, as the
kernel's signal ends it on Android (`mg_core.c`, `resume_at_call`;
`mg_bionic_fault_process`, `mg_bionic_fault_exit`): after the fault's report
the thread is sent on, out of the fault's handler, to the process's exit,
which tells `megler.Processes.exited` that signal N ended it; its clients hear
`onServiceDisconnected` and what it held goes back as for an exit. `abort()`
from its code does the same with SIGABRT. Up to 0.1.0.888 any such fault ended
the whole app. A fault in the layer's own code, or on a thread of the app's
own process, ends the app as before. The test app `isoproc` has a process whose
own thread runs an undefined instruction (as Chromium's `IMMEDIATE_CRASH`
does) and one whose thread calls `abort()`: each ends alone, and the app goes
on.

Size, as planned: about 250 lines of the core (descriptors over sockets 200,
threads' scope and process exit 50), 250 of the framework, 200 of the test
app and its checks. Not done: Chrome's renderer seen to draw a page on the
phone; an ended process's descriptors closed, its class scope given back for
another (each process has one for good: 31 in all, 15 before, where Chrome
started ten in its first two and a half minutes on 0.1.0.769), and the memory
its code took from the core's allocator (malloc) or that Java objects of its
classes hold; a fault in its code on a thread of the app's own (one that called into it) ends the app, as before; its own copy's read-only pages are not shared with the browser's
(Android shares them through the file and the RELRO: here it would save memory, not addresses, above); `/proc/<its pid>`,
`kill` of its pid; the GPU and utility processes out of the browser
(`PrivilegedProcessService`), which would be processes as well but not
isolated ones; the app zygote (`useAppZygote`, `ZygotePreload`), which only
saves the child's start.

### Downloads

`megler.Downloads` is the system's download provider
(`content://downloads/my_downloads`), into which `DownloadManager` and Play
Store's old downloader (its self-update) insert a row. Each download runs on a
thread of its own over HTTP, with the row's headers, cookies, user agent and
referer, redirects followed, into the file the row's hint names or one of the
app's cache. A query gives the rows' status and bytes, a change is told to the
row's and the provider's URI, and at the end the receiver the row names is told
`DOWNLOAD_COMPLETE` with the download's id; `openFile` gives the file. The rows
are the app's while it runs. A cursor's content observers hear of a change of
its notification URI (`AbstractCursor.setNotificationUri` registers with the
resolver, `ContentObservable.registerObserver` registers at all: both were
stubs that did nothing, and unregistering an observer threw).

Local content notifications match authority and path segments. An ancestor
change can notify observers of its children; notifying several URIs delivers
each observer one deduplicated batch with the original flags. The shared
microG transport still supports its existing single-URI path only. Descriptor
overloads accepting a `CancellationSignal` reject cancellation before
opening; they do not interrupt a provider that is already opening a file.

### Guest contacts

`content://com.android.contacts` uses `.megler_contacts.db` inside the app's
private data directory. It does not import Aurora contacts or expose another
app's contacts. The owner app must have `READ_CONTACTS` for queries and photo
reads and `WRITE_CONTACTS` for changes. Shared microG workers cannot use the
store. It keeps raw contacts, their data and derived names, groups, sync state
and deleted rows. The resolver delivers one notification after a batch
commits, none on rollback. Unsupported schema versions and corruption leave
the existing files intact. Existing photos are read through private,
unlinked snapshots; neither writing display photos nor combining separate raw
contacts is implemented.

### The media provider: MediaStore

`megler.MediaProvider` is Android's media provider (`content://media`, the
system's MediaProvider) as an app sees it: the photos, videos, sounds,
downloads and other files of the shared storage -- with the phone's own folders
linked into it, the Camera Roll as `DCIM`, the libraries as `Pictures`, `Movies`
and `Music` (docs/ARCHITECTURE.md, "Files and the shared storage") -- indexed,
queried, read, saved to, thumbnailed and watched. Before it, `ContentResolver`
answered every query of `media` with an empty cursor, and every app's own
gallery was empty: Avito's photo picker, Telegram X's attach panel, WhatsApp's
gallery, Instagram's and VK's (0.1.0.690, on two phones).

- **The index** is one SQLite database of the app's own,
  `<data dir>/.megler_media.db` (the app's data, not its cache: a Clear Cache
  keeps the ids and what the app owns), a table `files` with Android 14's
  columns. Ids are numbered as the files were found, oldest first, so that
  `_id DESC` is newest first as on a phone. They are the app's own: another
  app's index numbers the same files its own way.
- **Queries** run the app's SQL against it, inside Android's filters: the
  collection (`images/media`, `video/media`, `audio/media`, `file`,
  `downloads`, an item by its id; `audio/albums` and `artists` made of the
  sounds' rows; `genres` and `playlists` empty), what the app may see, pending,
  trashed and favourite items (`QUERY_ARG_MATCH_*`, the URI's
  `includePending`). The selection and its arguments, the sort order (with a
  `LIMIT` in it, as apps wrote it), the URI's `limit`, a Bundle's
  `QUERY_ARG_SQL_*`, `QUERY_ARG_LIMIT` and `OFFSET`, `QUERY_ARG_SORT_COLUMNS`
  and `DIRECTION` and `QUERY_ARG_SQL_GROUP_BY` and `HAVING` all as SQLite takes
  them; the selection in parentheses, so the old `1) GROUP BY (bucket_id` gives
  albums as it did on Android 9. The cursor says which Bundle arguments it
  honoured (`EXTRA_HONORED_ARGS`) and is told of changes. The volumes
  `external` and `external_primary` are the shared storage, `internal` is empty.
- **The scan.** A query looks at the storage when the last look is more than
  1.5 s old; no thread watches it. Each folder is listed in one call that gives
  every entry's size and time, `Native.listFolder` over the core's
  `mg_path_list_stat` (`host/mg_host.h`): in a link, `File.length()` and
  `lastModified()` are a call to Windows' broker each, and a Camera Roll of
  thousands of photos was minutes of them. A folder whose time is what it was
  and which has no folders in it is not listed again, unless that was 30 s ago
  or more (a memory card's file system may leave a folder's time as it was).
  Hidden files and folders, a folder with `.nomedia` and what is under it,
  `Android/data` and `Android/obb` are left out, as Android's scanner leaves
  them; `Android/media` is in. A folder reached by two paths is indexed once,
  by the first in the order of their names: on a phone the Camera Roll is the
  shell's `DCIM` and the pictures library's `Camera Roll`, under `Pictures`, at
  once (the listing gives the folder's own id first; where the host has none,
  its files' names, sizes and times tell it), and the log says which. Times
  are kept in whole seconds, as libcore's `File.lastModified` has them. A scan that finds something, takes long, or is
  the process's first is a line of the log ("media: the shared storage
  indexed: ... files, ... new, ... changed, ... gone; ... folders listed, ...
  unchanged, in ... ms"), and what it found is told to the collections.
- **Metadata** that only a file's headers have -- width, height, orientation,
  the time it was taken, a duration -- is read from them (`megler.MediaFiles`),
  never by decoding pixels: JPEG's EXIF and frame header, PNG's IHDR and eXIf,
  WebP's chunks, GIF, BMP, HEIF's `ispe`; MP4, 3GP, MOV and M4A's `mvhd`,
  `tkhd` (its matrix the turn) and `hdlr`; MP3 (Xing, Info, VBRI, else its bit
  rate), WAV, FLAC, Ogg. `datetaken` is EXIF's `DateTimeOriginal` as Android's
  scanner reads it: at `OffsetTimeOriginal`, else moved to the zone the file's
  own time is in, to the quarter of an hour, when that is less than a day off;
  a video's creation time; else the file's time. A query that asks for those
  columns has its rows read first, for up to 1.2 s; the rest are read on the
  provider's thread, newest first, and the collections told when that is done.
  `BitmapFactory`'s bounds would have read each whole file.
- **What an app may see**, as Android 14 decides it (`megler.Permissions`):
  images and videos with `READ_MEDIA_IMAGES` and `READ_MEDIA_VIDEO`, sounds with
  `READ_MEDIA_AUDIO`; for an app whose target is Android 12L or older,
  `READ_EXTERNAL_STORAGE` (or a `WRITE_EXTERNAL_STORAGE` it holds), which shows
  the other files too; `MANAGE_EXTERNAL_STORAGE` everything.
  `READ_MEDIA_VISUAL_USER_SELECTED` alone (Android 14's limited access) is all
  the images and videos: there is no picker here for the user to choose the
  few, and Megler's question is a yes or a no. What the app inserted itself it
  always sees, writes and deletes; another's file it changes only with
  `WRITE_EXTERNAL_STORAGE` or `MANAGE_EXTERNAL_STORAGE`.
- **Saving.** `insert` makes the file at once, empty, under the collection's
  folders as Android allows them (images in `DCIM` or `Pictures`, videos also
  `Movies`, sounds in `Music`, `Ringtones` and their kind, downloads in
  `Download`; another `RELATIVE_PATH`, or a MIME type of another kind, is
  Android's `IllegalArgumentException`), its name made unique as Android makes
  it (`name (1).jpg`) and given its type's extension where it has none;
  `IS_PENDING` hides it from others until `update(IS_PENDING=0)`. `openFile` in
  `"w"` gives the file, and when what was written is closed the row is read
  again from it (`ContentResolver.openOutputStream` closes the descriptor with
  the stream, as Android's does). An insert of `_data` indexes that file, the
  app its owner. `update` renames and moves (`DISPLAY_NAME`, `RELATIVE_PATH`)
  and sets the descriptive columns; `delete` deletes the file.
  `MediaStore.Images.Media.insertImage` is an insert, a JPEG written and the
  item made visible. A file the app wrote itself is indexed by
  `MediaScannerConnection.scanFile` (its listener told the URI on the
  provider's thread), `MediaStore.scanFile` and the old broadcast
  `ACTION_MEDIA_SCANNER_SCAN_FILE` (`megler.Broadcasts`), or by the next query
  once its folder's time has changed.
- **Reading**: `openFile`, `openAssetFile`, `openTypedAssetFile` of an item
  (a type it is not is `FileNotFoundException`), `openInputStream` of its URI
  and of its `_data` path.
- **Thumbnails**: `openTypedAssetFile` with `ContentResolver.EXTRA_SIZE` (what
  `ContentResolver.loadThumbnail` asks, now as Android's, decoded subsampled to
  about the size asked: it decoded the whole file), the thumbnails tables
  (`MediaStore.Images.Thumbnails`, `Video.Thumbnails`: `queryMiniThumbnail`
  makes the few it is asked for) and their items give a JPEG of the picture,
  kept in the app's cache (`cache/megler-media`) under the item's id and time,
  one made at a time: a Lumia 650 has 1 GB. For a file in one of the phone's
  folders -- a video always, a photo of more than 256 KB -- the picture is
  Windows' own: the shell's `megler_storage_host.thumbnail` (megler.h), asked
  for without waiting and answered from a thread of the shell's
  (`StorageFile.GetThumbnailAsync`, `ThumbnailMode.SingleItem`, the whole
  picture with its proportions; Windows' galleries' and list's views cut it),
  out of Windows' thumbnail cache, which the Photos app fills, and a video's
  frame, which nothing else here gives; the core waits up to eight seconds
  (`mg_run_storage_thumbnail`). Windows gives it upright by the photo's EXIF
  orientation or the video's matrix (seen on Windows 11); one as wide as the
  file's own frame where the file is to be turned a quarter is turned here all
  the same. Of the rest, and where Windows has none: the picture decoded
  subsampled and turned upright by its EXIF orientation
  (`android.media.ThumbnailUtils`, no longer signatures alone, which asks
  Windows for a video's frame too). The log says the first picture Windows
  gave and the first time it gave none.
  `MediaStore.Images.Thumbnails.getThumbnail` is `loadThumbnail` of its kind's
  size, as Android 10's.
- **Change notifications**: an insert, update or delete tells the item's URI
  under both names of the volume, in its collection and in `file`, and the
  collections themselves (which an observer that takes no descendants hears,
  as Android 9's provider told them), on the provider's thread.

Not here: thumbnails of videos outside the phone's folders, and album art
(`MediaMetadataRetriever` has no frames or pictures yet: an `IOException`, as
Android's when it finds none),
tags of sounds (the title is the file's name, the artist `<unknown>`, the album
its folder, as Android has them for a file without tags), folders as rows of
`file`, a trash that renames the file (`IS_TRASHED` is a flag),
`createWriteRequest` and `createDeleteRequest`'s dialog, a memory card's own
volume (a folder of one linked into `/sdcard` is part of it), the system's
photo picker (`PICK_IMAGES`, another provider's: the system intents, branch
`system-pickers`).

### The contacts provider: ContactsContract

`megler.ContactsProvider` is Android's contacts provider (`content://com.android.contacts`,
ContactsProvider2) as it is for an app on a phone with no account of its own:
empty at first, and real. Each app has its own (`<data dir>/.megler_contacts.db`):
here each app is a phone. The tables and views are Android's -- raw contacts,
their data, the contacts made of them, groups, settings, the sync adapters'
state, deleted contacts, aggregation exceptions -- with Android's columns; a
column of Android's not kept is answered as null. A raw contact gets a contact
of its own (no aggregation of two into one), whose name, alternative name and
its source, sort keys, phonebook label, `has_phone_number` and `photo_id` follow
its data. A change not of the sync adapter (`caller_is_syncadapter`) marks the
raw contact dirty and raises its version; the app's delete marks it deleted for
the adapter, the adapter's takes it. A batch is one transaction. Phone lookups
compare the last seven digits. `READ_CONTACTS` and `WRITE_CONTACTS` are asked
for (a SecurityException without). ContactsContract's URIs the stub had null,
its lookup URIs, labels, entity iterators and SyncState are Android's. Not done:
the profile, remote directories, stream items, writing a display photo.
Without it every contacts sync adapter ended at once (Viber, WhatsApp: "with
errors: databaseError"). The hello app's line "contacts client=true ..." checks
a sync adapter's round (under qemu).

### Notification channels

`NotificationChannel` and `NotificationChannelGroup` are Android's (11 to 14):
a channel keeps what the app sets on it and has Android's defaults where it
sets nothing -- the default notification sound
(`Settings.System.DEFAULT_NOTIFICATION_URI`) played as
`Notification.AUDIO_ATTRIBUTES_DEFAULT`, no lights, no vibration, a badge,
`VISIBILITY_NO_OVERRIDE` -- with Android's `copy()`, `equals`, Parcel layout
and elements of the notification policy file (`writeXml`, `populateFromXml`);
`AudioAttributes` are equal by what they hold. The channel was a stub whose
setters kept nothing: Messenger copies a channel of its own through the
getters and asserts that its audio attributes are there, and ended fifteen
seconds after each start on a Lumia 650 (0.1.0.685, "INVOKE_RETURN must not be
null").

`NotificationManager` keeps the app's channels and groups as Android's system
keeps them for an app: one set for the process, whichever `NotificationManager`
is asked; each handed out as a copy (through a Parcel); a channel made again
changes only what Android lets an app change (its name, description, its group
where it had none, whether it may be blocked, its importance downwards), and a
new one has the system's own fields as an app's new channel has them (no Do Not
Disturb, no lock screen visibility of its own, bubbles as the user has them);
a deleted channel is gone and comes back as it was when it is made again
(forgotten after 30 days); deleting a group deletes its channels; a
conversation's channel answers `getNotificationChannel(id, conversationId)`;
a group is handed out with its channels. They are kept across the app's runs
in its data folder, `.megler_notification_channels.xml` (Android's elements,
written on a thread of their own after each change; "notification channels:
N kept from the app's last run" in the log when they are read): Messenger
looks its channels up by id and found them missing at each start ("Channel
messenger_orca_800_live_location was missing, will reinitialize channels").
Clearing the app's data clears them, as on Android. Not there: the
exceptions Android's system throws for a channel it refuses (an empty name, a
group that is not there), the default channel ("miscellaneous") of an app made
for Android 7.1 or earlier; and Google Play services in the app's process
share the app's channels, where on Android they have channels of their own.

The data app checks them: `notification-channel` (the defaults, what is set
kept, Messenger's copy through the getters), `notification-channel-copy`
(`copy()`, `equals`, a Parcel, XML), `notification-channel-group`,
`notification-channels-shared` (a channel made through one
`NotificationManager` found through another), `notification-channels-rules`,
and `notification-channels-kept`: what the first run made, the second finds,
a silent channel's sound and attributes still null, a deleted one deleted.

### WebP pictures

An app's pictures are WebP as often as PNG (Android's build tools convert
them), and the phone's picture decoder, WIC on Windows 10 Mobile, has no WebP
in it. So a WebP file never reaches the shell's `image_size` and
`image_decode`: `megler.Gfx.bmDecode` (`mg_java_gfx.c`) sees "RIFF....WEBP" and
the core decodes it itself (`core/src/webp/mg_webp.c`) into the memory the
shell would have filled, B, G, R, A premultiplied.

The decoder is libwebp 1.6.0's (`build/webp/src`, fetched by
`tools/webp-fetch.sh`; not part of the repository). It has no amalgamation and
its files do not bear being compiled as one, so `core/src/webp/mg_webp_*.c`
are 28 files of four lines, each compiling one of libwebp's: nine of `dec`
(not the incremental decoder), nine of `dsp`, ten of `utils`. The build
scripts define `MG_HAVE_WEBP=1` and add `build/webp` to the include path when
the sources are there, as for SQLite; nothing else is needed, also for the
phone's package.

- **Plain C everywhere.** libwebp switches its NEON or SSE code on by itself
  (for MSVC on ARM without being asked), which would need those files compiled
  too, with options of their own for each compiler, and a question to the
  processor at run time. `mg_webp_config.h`, included first by every wrapper,
  reads libwebp's `src/dsp/cpu.h` and takes its `WEBP_USE_*` and `WEBP_HAVE_*`
  switches back, and sets `WEBP_NEON_OMIT_C_CODE` to 0 so that the C code NEON
  would have replaced is compiled. No threads (`WEBP_USE_THREAD` is not
  defined).
- **What is decoded:** lossy (VP8), lossless (VP8L), either with alpha; and
  the first frame of an animated file. libwebp's decoder does not read
  animations (that is its demux library, which is not here), but a frame is an
  ordinary picture's chunks inside an `ANMF` chunk: they are copied out behind
  a header of their own and decoded as a still, onto a transparent canvas when
  the frame does not fill it.
- **Reduced size:** `BitmapFactory`'s `inSampleSize` arrives as the size
  wanted; libwebp scales while it decodes (`use_scaling`).
- In a build without the decoder a WebP file goes to the shell like any other
  picture and the log says once why it will not decode.

Tested through `bmDecode` on both hosts with five files of 32 x 32 kept in the
repository as bytes (`core/tests/mg_webp_fixtures.inc`, written by
`tools/webp-fixtures.py` with ffmpeg's encoder), 40 checks: lossless with
alpha exactly, also at half and a quarter of the size; lossy within 12 of each
colour; lossy with an alpha plane; an animation's first frame; a first frame
of 16 x 16 at (8, 8) on a 32 x 32 canvas, whole and at half size; and three
files that only begin like WebP. The MSVC ARM build of the 29 files is clean
at `/W3`. *Not measured:* how long a large lossy picture takes without NEON on
the phone.

### A decode into a bitmap of the app's (inBitmap), and reconfigure

`BitmapFactory` decodes into the bitmap an app gives it in `Options.inBitmap`
and hands that same bitmap back, as Android's does: the decoded picture takes
the place of the bitmap's own (`Bitmap.meglerTakeOver`, its native picture
replaced; a display list that drew the old one keeps its reference), with the
picture's size and config, while what the bitmap was made with
(`getAllocationByteCount`) stays. A picture that needs more than that, or
that cannot be decoded, is `IllegalArgumentException("Problem decoding into
existing bitmap")`; a recycled bitmap is refused; an immutable one is passed
over, said once, for a new bitmap. `Bitmap.reconfigure` gives a mutable bitmap
another size and config within what it was made with (a new, empty picture of
that size: Android leaves the old bytes, of no use in the new shape), and
`setWidth`, `setHeight` and `setConfig` go through it. A JPEG asked for as
`RGB_565` is `RGB_565` (two bytes a pixel in what an app reads of it), as
Android's decoder gives it; everything else decodes to `ARGB_8888`.

Both were missing (inBitmap ignored, reconfigure doing nothing), and every
still picture of Fresco's failed: its decoder (`DefaultDecoder`) decodes into a
bitmap of its pool and throws an `IllegalStateException` when the bitmap that
comes back is another one -- Facebook's log on 0.1.0.671 had
`onProducerFinishWithFailure ... stage: DecodeProducer ... IllegalStateException`
for each picture, and Aliucord (Discord's old app, Fresco 2) showed no avatars.
Fresco's pools make their bitmaps 1 x N in `RGB_565` and reconfigure them to a
picture's or an animation frame's size (`ArtBitmapFactory`), so its animated
pictures were drawn into a buffer one pixel wide. Glide reconfigures what its
pool gives too, and retries without inBitmap on the `IllegalArgumentException`.
The data app's step `bitmap-reuse` decodes a PNG into a pool's bitmap made as
Fresco makes one, reconfigures it within and past what it was made with, and
gives a bitmap too small and an immutable one.

### Databases: `megler.Sqlite` and the SQLite in the core

The framework's `android.database.sqlite` is Java over 29 native methods of
`megler.Sqlite` that are SQLite's C API almost one for one: a database is its
`sqlite3 *`, a statement its `sqlite3_stmt *`, held by Java as longs.
`core/src/drivers/mg_java_sqlite.c` is those methods, as the framework's
code, written for iOS and the SQLite that iOS carries, expects them: `sqlite3_open_v2`
with Android's two open flags, `sqlite3_extended_result_codes`, a busy timeout
of 2.5 s, the collations `LOCALIZED` (ASCII case ignored) and `UNICODE` (byte
order) that Android registers on every connection, strings bound and read as
the UTF-16 Java keeps them in. An app's path
(`/data/data/<package>/databases/x.db`) is turned into the host's.

**Transactions and the session.** `beginTransaction` is SQLite's `BEGIN
EXCLUSIVE` and `beginTransactionNonExclusive` its `BEGIN IMMEDIATE`, as on
Android. A deferred one -- plain `BEGIN`, which takes no write lock until
something is written, so that a transaction that only reads keeps no other
connection or process out -- is Android 15's `beginTransactionReadOnly`, and
before it is reached only by reflection: the hidden
`SQLiteDatabase.getThreadSession()` and the session's
`beginTransaction(0, listener, 0, null)`. Google Play services' databases do
that (26.41.31; where the method is not found, "Unable to reflect
getThreadSession" in the log and an exclusive transaction for each read, which
is what every app that hosts them had here), and androidx.sqlite looks the two
up the same way for its `beginTransactionReadOnly` (Files by Google).
`SQLiteDatabase.getThreadSession` (not public, as on Android) gives a
`SQLiteSession` (`core/framework-overlay`) with Android's transaction calls --
the three modes, `hasTransaction`, `hasNestedTransaction`, `hasConnection`,
`beginTransaction`, `setTransactionSuccessful`, `endTransaction`,
`yieldTransaction` -- and none of the statements Android's session runs as
well. The database here is one connection, which a transaction keeps for its
thread: there is one session, it answers for the thread that asks, and its
transaction is the database's own, ended through either. A transaction keeps
its mode, with which a yield begins it again, and the framework's own
`beginTransactionReadOnly` is deferred too (it began an immediate one).

**Which SQLite.** These natives, as written for the framework on iOS, take
whatever SQLite the system has, and use 35 functions of its API, none of them new: `open_v2`,
`close`, `close_v2`, `errmsg`, `errstr` (the newest: SQLite 3.7.15, of 2012),
`extended_errcode`, `extended_result_codes`, `exec`, `changes`,
`last_insert_rowid`, `get_autocommit`, `busy_timeout`, `create_collation`,
`prepare_v2`, `finalize`, `reset`, `clear_bindings`, `bind_parameter_count`,
`stmt_readonly`, five `bind_*`, nine `column_*`, `step`, `libversion`. Any
SQLite of the last ten years has them, so Windows' own `winsqlite3.dll`
would do as far as the API goes (*its exports were not looked at*). It is
still not used: whether an app container on Windows 10 Mobile may load it was
never verified, its version is whatever the phone's Windows has, and it would
open files by itself, past the host layer. The amalgamation is compiled in
instead, by `core/src/sqlite/mg_sqlite3.c`, which is nothing but its build
options and `#include "sqlite3.c"`:

- `SQLITE_OS_OTHER=1`: no operating system layer of SQLite's own, neither
  Unix's nor Windows' -- so no `windows.h`, no `LoadLibrary`, nothing an app
  container forbids. What SQLite then asks for is in
  `core/src/sqlite/mg_sqlite.c`: **a VFS over the host layer's files**
  (`mg_file`: positioned reads and writes, truncate, sync, size, delete,
  exists), the same code on the phone, on the PC and under qemu; **its locks
  in the process and on the file**, SQLite's own protocol (SHARED, RESERVED,
  PENDING, EXCLUSIVE) kept in a table by path for the process's connections,
  and taken by each connection as byte-range locks where SQLite's own layers
  take them (PENDING's byte at 1 GB, RESERVED's after it, 510 bytes for the
  readers), through `mg_file_lock`: Windows' `LockFileEx` on the phone and the
  PC, Linux's open-file locks (`F_OFD_SETLK`) under qemu, each handle's own
  and binding every other. Other processes are bound by them: every app here
  runs Google Play services, whose databases are every app's
  (`/data/megler-services`), open in several apps at once, and an app
  suspended in the middle of a transaction keeps its locks, so that another
  waits (Android's 2.5 s of `busy_timeout`, then "database is locked")
  instead of taking its journal for one left behind and rolling it back, or
  writing beside it. With the table alone it did, and Phenotype's database had
  no table Packages in several apps' logs (576). As Windows suspends the app,
  the shell has its locks let go (`megler_settle_databases`), since Windows
  freezes it as it is and a lock it kept would hold the other apps up until
  it came back: YouTube, suspended 16 s after its start with one, had every
  other app told "database is locked" for three hours (a user's Lumia 950,
  696), a wait for the count of locks to come down being of no use while the
  app's other threads took new ones. From that call until the app resumes
  (`megler_resume_databases`) the locks only come down: a thread that would
  begin to read waits, holding nothing (one that holds a lock on another
  database is let through, since waiting it would keep that); a read or a
  transaction under way goes on to its end; and a writer waiting for readers
  to leave does not keep PENDING's byte while it waits, which would keep every
  new reader of every app out, though it keeps RESERVED, which SQLite counts
  on. The shell gives that what Windows leaves it (`SuspendingOperation`'s
  deadline less three seconds for the files and the logs, between one second
  and two), and the log says what Windows gave, and for a lock kept all the
  same its file, its level and its thread. Should the app run ten seconds
  without being told it is back, its threads go on by themselves. The core
  tests lock the file
  through a handle of their own as another process would (its writer, its
  writer waiting, its reader), suspend and resume (a reader of another thread
  waits and then reads, a writer turned away gives PENDING up and commits
  once the reader has left), and on the PC start a second process
  (`mg_tests --sqlite-hold`) that holds a write with its journal while the
  first reads beside it and cannot write; **its mutexes on
  the host layer's locks** (`SQLITE_THREADSAFE=1`, serialized, named to SQLite
  with `SQLITE_CONFIG_MUTEX` before its first use); the clock and random
  numbers from the host layer.
- `SQLITE_OMIT_LOAD_EXTENSION`, `SQLITE_TEMP_STORE=3` (temporary tables in
  memory), and what Android's own build has where a schema or a query would
  notice: `SQLITE_ENABLE_FTS3`, `_FTS3_PARENTHESIS`, `_FTS4`, `_FTS5`,
  `SQLITE_DEFAULT_AUTOVACUUM=1`.
- No write-ahead log. It needs memory shared between connections
  (`xShmMap`), which the VFS does not give; a database asked for WAL
  (`enableWriteAheadLogging`) keeps its rollback journal, which is what SQLite
  does on any file system without shared memory. A file already in the log's
  format (another SQLite's: Android's in a backup, or the app's own native
  SQLite's) is made a rollback journal's when it is opened to be written
  (`unwal`, the log written into it), and read as it is when it is opened
  only to be read (`OPEN_READONLY`, `mg_sqlite_read_wal`): exclusive locking
  mode, where SQLite keeps the log's index in the connection's own memory,
  built from the `-wal` file as it first reads, so what was committed there
  is read too; no lock taken, since exclusive mode would keep every other
  connection out, readers too, for as long as it is open; and no checkpoint
  at its close, the file and its log left as they were for their writer. It
  sees the file as it was when it first read, where Android's connection,
  sharing the index, sees each commit after. Apple Music 4.0.0 moves its
  account, cookie and device stores out of the databases its native SQLite
  keeps in that format (`mpl_db/accounts.sqlitedb`, `cookies.sqlitedb`,
  `kvs.sqlitedb`), each opened `OPEN_READONLY`: every first statement failed
  with `SQLITE_CANTOPEN`, the app took it for a failed migration and kept its
  old stores for good, whose account has no status, and it ended at its main
  screen on `AccountStatusNative.supportsITunesMatch()` (0.1.0.826). The data
  app's step "wal-read-only" reads such a file through two read-only
  connections while its writer keeps it open.
- Not `SQLITE_DEFAULT_MEMSTATUS=0`, common as it is: with it, this version's
  full-text search corrupted the heap on 32-bit ARM the second time a
  connection used it (glibc: "double free or corruption"; x64 with the address
  sanitizer was clean). Found by building SQLite with one option at a time.

The build scripts define `MG_HAVE_SQLITE=1` and add `build/sqlite` to the
include path when `build/sqlite/sqlite3.c` is there; without that everything
compiles to nothing, `megler.Sqlite.open` answers 0 with
`SQLiteCantOpenDatabaseException` in the app, and the log says once, in a
sentence, that this build has no SQLite and what would give it one. The same
two flags are all `tools/build-appx.sh` needs; the three files compile with
MSVC for ARM at `/W3` without a warning (SQLite's own are silenced inside
`mg_sqlite3.c`), an object of 3.4 MB before linking.

### The WebView

`android.webkit.WebView` uses the AOSP API in the overlay and delegates to
Aurora's native WebView provider in every UI mode. Android's System WebView
APK and its Chromium renderer are no longer used or shipped. The historical
implementation notes below describe the removed Android Chromium provider,
not the current Aurora provider.

Before initialization, each guest process scope can set
its own startup suffix; the scope that first initializes the provider supplies
the suffix exposed to it. Later calls from another scope leave the existing
provider and its suffix intact. `disableWebView` remains advisory because the
provider is shared. These guards do not implement per-scope profile isolation
or change the host CEF profile.

**The default User-Agent without Chromium.** `WebSettings.getDefaultUserAgent`
asked the WebView's provider, which is all of Chromium loaded: its library and
heaps, some 200 MB of a 32-bit process's 2 GB of addresses. Apps and their SDKs
ask for the string at their start, for an ad's or a statistics' request, and
Yandex Maps ran out of addresses as the WebView was loading (package 490).
Until the WebView is loaded the string is made as Chromium makes a WebView's,
of the same `Build` fields and the WebView package's version
(`WebViewFactory.meglerDefaultUserAgent`); once it is loaded it is asked. The
WebView test app asks for it before it makes a WebView, and the test checks that
it came before Chromium was loaded and that the WebView's own string is the
same. And the log's "Loading com.android.webview ..." says, after "for", which
of the app's methods wanted the WebView.

**Which WebView.** Two could be had from Google's own servers:

- The Android 9 image's own, `/system/app/webview/webview.apk`: Chromium
  66.0.3359.158, of 2018, with a library for 64-bit ARM alone (the image is
  arm64's), and its bytecode taken out of the APK into the image's quickened
  `.vdex`. Nothing of it runs on a 32-bit phone, and its JavaScript is older
  than what login pages are written in now.
- AOSP's prebuilt, `platform/external/chromium-webview`, whose newest is
  **128.0.6613.88** (August 2024; it is what android-15.0.0_r36, Android 15's
  release of March 2025, builds into its image). It has `armeabi-v7a`; its
  `minSdkVersion` is 26, so what it uses of Java's library is Android 8's,
  which Android 9's libcore has; and its glue still asks
  `WebViewDelegate.isMultiProcessEnabled()` whether to sandbox its renderer.
  This one. `tools/webview-fetch.sh` fetches it (86,760,206 bytes, its SHA-1
  checked) and the `android.webkit` sources it was taken with;
  `tools/dvm-android-root.sh` puts it where Android's image has it:
  `app/webview/webview.apk` in the root, `/system/app/webview/webview.apk` to
  the app. 85 MB more in the root and in the phone's package.

**How it is loaded** (the overlay's `WebViewFactory`,
`WebViewLibraryLoader`, `WebViewDelegate`; their tops say what differs from
AOSP's). There is no update service to name the package and no package
manager that has it installed: the package is the root's APK, and its
`PackageInfo` is read from its manifest (name, version, target SDK, the
meta-data `com.android.webview.WebViewLibrary`). Its resources and files are
added to the app's `AssetManager` as a shared library (below). Its class
loader is a `PathClassLoader` over the APK with the APK's `lib/armeabi-v7a`
as its native path, as Android's is for a package whose libraries are not
extracted. `WebViewLibraryLoader` asks for 130 MB of address space to be
reserved, as the zygote does for a 32-bit process so that every app can load
the library at one address with one RELRO; here there is one process and
nothing to share, so its two natives (`core/src/drivers/mg_java_webview.c`)
reserve nothing and load `libwebviewchromium.so` wherever its own size fits,
reading it out of the APK: 72 MB of address space with the code the patcher
adds, its constructors run (the test checks the size). It went into the 130
MB at first, as `android_dlopen_ext` with
`ANDROID_DLEXT_RESERVED_ADDRESS_HINT` does, and the other 58 MB stayed
reserved for nothing. Its `JNI_OnLoad` runs when Chromium's own `LibraryLoader`
calls `System.loadLibrary("webviewchromium")`, as on Android: the runtime now
runs a library's `JNI_OnLoad` the first time Java loads it even when native
code or the framework loaded it before (`dvm/mg_dvm_jvm.c`). Then
`com.android.webview.chromium.WebViewChromiumFactoryProviderForT.create` is
given a `WebViewDelegate`, and every `WebView` is that provider's
`WebViewProvider`, as on Android.

**One process, or the renderer apart.** Chromium's glue asks
`WebViewDelegate.isMultiProcessEnabled()` whether to run its renderer in a
process of its own. Android 9 says yes on every 64-bit phone and on a 32-bit
one that is not "low RAM" (`SystemImpl.isMultiProcessDefaultEnabled`); the
glue then adds `--webview-sandboxed-renderer` and binds the WebView package's
`SandboxedProcessService0` (isolated and external: `android:isolatedProcess`,
`android:externalService`) with `BIND_EXTERNAL_SERVICE`, which Android runs in
an isolated process of the calling app, with the WebView's code. Here
(`megler.WebViewFlags.multiProcess`) the answer is no unless the app's flag
`webview-multiprocess` is set, on every processor, until it has been seen on
a phone. Chromium's `AwMainDelegate`
then adds `--single-process`: the renderer is threads of the app's process,
as WebView's was before Android 8, and the log says `multiprocess=false`.

Why the renderer apart is wanted: a crash or an out-of-memory end of the
renderer -- Chromium's `IMMEDIATE_CRASH` after "Chromium ran out of memory",
which ended South Park, Subway Surfers and T-Bank on 836-888 -- would end the
renderer alone, give back what it held, and tell the app's WebViews
`onRenderProcessGone`; an app whose client does not take that is ended by
Chromium itself, as on Android. What it does not buy on a phone: Windows 10
Mobile lets an app start no Windows process of its own, so an app's processes
are scopes of one (below, "Isolated processes"); a renderer apart shares the
app's 2 GB of addresses and brings its own copy of `libwebviewchromium.so` (72
MB of them; its code's pages are shared with the browser's copy, its
addresses are not).

**What it took (2026-12-13/14, under qemu).** Three things stood between
the glue's bind and a page drawn by the renderer apart:

- `PackageManager.getServiceInfo` did not know the WebView package's
  services, and Chromium's launcher asks for `SandboxedProcessService0`
  before it binds (NameNotFoundException);
- a binding counted only once made on the main thread: Chromium binds its
  renderer anew at each change of its importance and lets the old binding go
  at once, and the process ended under the new one (`megler.Services`: a
  binding counts from bindService, as Android's activity manager records it);
- the renderer's end of the Mojo channel was the browser's own descriptor.
  A Bundle went through a Parcel as the same objects, so the
  `FileDescriptorInfo` of `setupConnection` held the browser's
  `ParcelFileDescriptor`; the renderer answers (`IParentProcess`) within that
  call here, the browser closed its copy, its end of the channel heard the
  other closed, and it stopped the renderer as crashed ("Renderer process
  crash detected (code -1)") before its `ContentMain`. A Bundle written into a
  Parcel now has its descriptors duplicated, the copy owning them, as the
  binder delivers them (`android/os/Parcel.java`, `withOwnDescriptors`).

And for its end: an ended process kept its descriptors, so the browser never
heard the renderer gone and waited for good on its synchronous compositor's
call. Each descriptor now knows the process whose code made it or detached it
(`ParcelFileDescriptor.detachFd`, `megler.Processes.claimDescriptor`), and the
end of a process shuts its own sockets that no live descriptor of another
process shares, as the last close of them is on Linux (`mg_fd_close_process`):
the app's WebViews are told `onRenderProcessGone`. The numbers stay taken:
whose a descriptor is goes by the thread that made it, and the browser's code
runs on the renderer's threads here (a binder's call back is made on the
caller's thread), so one of the browser's may be counted the renderer's;
closing them made the browser's own later close fail (EBADF), and Chromium's
`ScopedFD` ends the app on that.
Its renderer's process also sets the default uncaught-exception handler,
which here is the whole app's (`Thread` is the platform's, one for every
scope), and that handler kills its own pid: the app's own handler is kept
now, and the isolated process's is said in the log and dropped
(`megler.Processes.keepDefaultHandler`; a thread of the isolated process that
throws to its end still ends that process). And its
`onCreate` loads its library on the app's main thread (Android runs it on the
renderer's own), which blocks the app's frames while it loads.

On the combined tree of 2026-12-14 (codex 3925e270) the app then ended at
Chromium's `ScopedFD` CHECK (close: EBADF) on its GPU thread after the
renderer's end: the WebView's file input had handed a picked file's number to
Chromium (`ContentUriUtils`, `ParcelFileDescriptor.detachFd`), and the stream
`ParcelFileDescriptor.open` had opened it with was finalized later and closed
the number, by then a shared memory region's the GPU thread held. `detachFd`
now takes the number from that stream's `FileDescriptor` too (the data app's
step `pfd-detach-stream`), and a close of a number that is not open says who
made it and who closed it last (`mg_libc_io.c`), as it found this one.

The test app `webview` runs a second time with the flag (the script's
`multiprocess`, in `tools/build-tests.sh`): every step of the first run, its
pages drawn by the renderer apart, then `WebViewRenderProcess.terminate`: the
process ends (some 150 MB of its mappings and its 72 MB library given back,
its sockets shut), the WebView is told `onRenderProcessGone` (not a
crash), and a new WebView's page comes from a new renderer process (78
checks). Not seen on a phone yet; the flag stays the only way in until it is
(and on a 32-bit phone the renderer's library costs 72 MB more of the app's
2 GB).

The WebView's `PackageInfo` lists its services from its manifest
(`WebViewFactory.readPackageInfo`), and `megler.Services` binds a renderer
service of them (`WebViewFactory.meglerRendererService`), with an instance name
(`bindIsolatedService`, Chromium's way on Android 10 and later) or without, in
a process made over the WebView's APK (`megler.Processes.webView`): a class
scope and a copy of the library of its own, its Application the WebView's
`WebViewApkApplication`, named as Android names it
(`com.android.webview:sandboxed_process1:org.chromium.content.app.SandboxedProcessService1:0`).
Its last binding going (`WebViewRenderProcess.terminate`), its exit, or a fatal
fault on one of its own threads ends it alone (below). The GPU work stays in
the app's process in either case: WebView's GPU is in its browser, drawn
through the draw functor.

**One class path.** This runtime has one name space for classes, not one per
class loader (`dvm/mg_dvm_art.c`, `DexFile`). The WebView's 3478 classes join
it after the app's, and say they come from the app's loader; so
`WebViewFactory` gives the app's loader the WebView's native path too
(`BaseDexClassLoader.addNativePath`, which Android 9's libcore has), and
Chromium's `System.loadLibrary` finds the library. Most of the WebView's
classes are renamed by R8 (`WV.*`), but some keep their names: `org.chromium.*`
for JNI, `androidx.*`, `J.N`. An app that bundles classes of those names --
Cronet's `org.chromium.net`, a Chromium-based app's own, other versions of
androidx -- would have its own taken by the WebView's code, and the WebView's
by its own where the app's come first. No app tried has done that yet.

**Drawing on the graphics processor.** Where the shell keeps pictures on the
graphics processor (`megler_gfx_host.texture_frame` and `draw_texture`, and
EGL shares pbuffers' textures) and the flag `no-webview-gpu` is not set (the
flag `trace-webview` says what each of a functor's first draws left in its
pbuffer and whether Chromium had a frame), a
WebView's canvas in a view list says it is hardware-accelerated
(`View.drawFromParent`, `megler.WebFunctors.on`), and Chromium draws its page
as on Android: through the platform's draw functor, AwDrawFn
(`android_webview/public/browser/draw_fn.h`, version 4), whose table
`DrawFunctor.nativeGetFunctionTable` hands it (`mg_java_webview.c`). Chromium
makes a functor for each WebView (`create_functor_v3`) and, in `onDraw`, asks
the platform to draw it (`WebViewDelegate.drawWebViewFunctor`). The overlay's
`WebView.meglerDrawFunctor` has it drawn at once on the WebView's render
thread, the UI thread waiting as HWUI's does for a frame it cannot let go of:
`on_sync`, then `draw_gl`, with an OpenGL ES 3 context current (2 on a display
of feature level 9_3) on a pbuffer of the part of the view the window shows
(rounded up to 64 pixels, kept while the part changes a little; of a
configuration whose texture the display shares, `wv_pick`), of the WebView's
own display (the one Chromium's own `eglGetDisplay` is given: `ndk/mg_egl.c`,
`webview_display`). The pbuffer is
cleared and set up as HWUI leaves its surface for a functor: the framebuffer
0, the viewport the surface, the scissor the part, no stencil test (with one
Chromium draws into a texture of its own and that through the stencil). The
parameters are HWUI's: the clip the part from the surface's top left, the
transform a translation by the part's corner, sRGB. Chromium draws with
whatever context is current (its `GLNonOwnedContext` never makes one current)
into the framebuffer bound, the right way up for OpenGL; it restores none of
the state it drew with. Its first draw sets up its GL first, which leaves a
context of its own current: the frame is then drawn again in the render
thread's. The pbuffer's texture is then the shell's picture of the functor
(`mg_java_gl_share_frame`, its keyed mutex let go for the copy), which the
view's list draws where the part is (`Canvas.meglerDrawTexture`, a
`DL_TEXTURE`, turned as a TextureView's frame is), nothing read back. A
released functor (`release_functor`) has `on_context_destroyed` (with the
context current) and `on_destroyed` on the render thread; its pbuffer and
picture go with it. The log says "webview: pages are drawn on the graphics
processor" and "draw functor N drawn" with the time a draw takes. A draw that
fails three times in a row has the pages drawn in software from then on, as
below. One that takes long does not. The UI thread's wait for a draw
(`wv_ask`) is HWUI's for a frame, and once the render thread has taken the
request it lasts until Chromium has drawn: after four seconds (fifteen on a
display of OpenGL ES 2, below) the log says "draw functor N has been drawing
for 4000 ms on the render thread: waited for to its end", and then "draw
functor N's draw ended after M ms". Before, such a draw was left behind after
four seconds and the pages were drawn in software from then on, on the UI
thread, while the render thread was still in the functor: Candy Crush Saga,
whose pages' first frames took Chromium 4.9 and 5.6 s on an Adreno 430 while
the game's own thread drew on the same display, ended during those software
frames, in Chromium's compositor (`libwebviewchromium.so+0x3879a08`: a page
that starts a view transition while it is drawn in software ends there, in
the software frame sink's manager, which has no shared images to save the
transition in -- the webview test app's page did so under qemu when it was
given `document.startViewTransition` and a `WebView.draw` into a bitmap;
Chromium 128's own, and still so wherever a page is drawn in software). Only a
request the render thread has not taken in that time -- it is in a released
functor's last callbacks, say -- is withdrawn, under the lock the render
thread takes it under, so that it is never begun ("the render thread did not
take draw functor N's draw in 4000 ms: withdrawn"); none is made until the
render thread is back at its wait ("the render thread answers again, M ms
after a draw was withdrawn"), and meanwhile the WebView records the functor's
last picture again where it was and asks to be drawn again a tenth of a second
later (`WebFunctors.BUSY`, `WebView.meglerDrawFunctor`): no frame of it is
drawn in software. `mg_gl_tests.c`'s draw functor tests check the table, the
threads, the order of the callbacks, the parameters, the picture handed over
and the release with the tests' stand-in, and the hand-over: a draw three
times as long as the wait answered with its picture, a request made while the
render thread is kept in another functor's last callback answered -1 and
never drawn, the next answered -1 at once, and the functor drawn again once
the render thread is back (`mg_tests --gl-only <scratch dir> <android root |
->` runs those tests alone).

**Drawing in software.** A canvas that is not hardware-accelerated -- a
`Bitmap`'s, the window's with `no-view-lists`, or any canvas where the draw
functor is not there -- has the WebView draw in software, as it does on Android
into a `Bitmap`'s canvas: `AwContents.onDraw` with `isHardwareAccelerated()`
false.

Only there, as on Android. A WebView put straight into the root view of a
window of the app's own -- King's popups in Candy Crush Saga: a panel window
whose `PopupDialog$PopupDecorView` holds the WebView -- drew on the window's
frame, which said it was not hardware-accelerated, so its pages were drawn in
software while every other WebView's were on the graphics processor. Chromium's
software draw cannot take a page's view transition (`startViewTransition`, a
CSS `@view-transition`): it composes on a frame sink manager of its own
(`SynchronousLayerTreeFrameSink`, Blink's
`widget/compositing/android_webview`), made with no shared image interface
provider, and the transition's save directive asks for one
(`CompositorFrameSinkSupport::ProcessCompositorFrameTransitionDirective`,
`BlitRequestsForViewTransition` on by default, then
`FrameSinkManagerImpl::GetSharedImageInterface`, which only DCHECKs its
provider: libwebviewchromium.so+0x3879a04 reads the provider's vtable through
null, called from +0x3874010). The popup's page made one, and the app ended
(package 673). A window's frame (`megler.ViewRoot.ScreenCanvas`) now says it is
hardware-accelerated while the views draw through lists of their own, as a
window's canvas does on Android, and not while a view without a list that is
not drawn on the graphics processor draws into it, as a view list's does: the
data app's `panel-root` checks both. A WebView drawn in software on Android
(into a `Bitmap`) would end the same way on such a page. The overlay's `WebView.onDraw` draws every frame through one bitmap of
what the window shows of the view, as the functor draws on Android, and puts
that bitmap in the canvas it was given: a WebView sized to its page is many
screens tall (a check: a WebView 20000 rows tall is drawn through 744), and a
view out of the window gets at most a screen's worth from its scroll position.
Two such bitmaps are kept and drawn through in turn, each cleared in its
memory, and let go while the pages are drawn on the graphics processor. A
frame's list draws the bitmap itself, as its pixels are when the render thread
draws the frame, while the main thread records the next one, which erases the
page and draws it again; through one bitmap a frame that drew it then showed
it half written, and now the bitmap the last frame was drawn through is left
alone until the frame after. The render thread's line in the log counts the
bitmaps a frame drew whose pixels had been written after the frame was
recorded (and says the first at once): on this PC a page whose animation had
Chromium draw again every frame, 52 frames a second with the main thread
waiting 4.6 s of every 5 for the render thread, counted one in 9865 frames
(the WebView's 720x1168 bitmap) through one bitmap, and none in 9749
through two.

Chromium draws into that bitmap directly. The platform's
`libwebviewchromium_plat_support.so` gives a WebView tables of functions;
here the software one (`GraphicsUtils.nativeGetDrawSWFunctionTable`,
`mg_java_webview.c`) is there and the GL functor's are null (the library is a
system library's name to the linker, `bionic/mg_bionic.c`, and a file that
says so in the root's `lib`). The table is Chromium's
`AwDrawSWFunctionTable` (`android_webview/public/browser/draw_sw.h`): its
version (1) first, then `access_pixels` and `release_pixels`. Without the
version Chromium called `release_pixels` for `access_pixels` and had it free
the `JNIEnv`, which corrupted the heap of Play Store's process at the first
frame of Google's sign-in page (0xc0000374, no report of the core's: Windows
ended the process). Its `access_pixels` hands Chromium the pixels
under a canvas of a core `Bitmap` as Skia's `SkCanvasState` (version 1, a
stable ABI of Skia's), in an `AwPixelInfo` of version 3: one raster layer,
the bitmap locked in Android's order (R, G, B, A), the canvas's matrix and its
clip's box (`mg_java_gfx_canvas_raster`); `release_pixels` unlocks it. The log
says "webview: Chromium draws straight into a canvas's pixels" the first
time. Chromium asks for a canvas's pixels only where its GPU can share
textures across threads (`can_support_threaded_texture_mailbox`: EGL's
`EGL_KHR_fence_sync`, which the layer gives, `EGL_KHR_image_base`,
`EGL_KHR_gl_texture_2D_image` and `GL_OES_EGL_image`, which ANGLE over
Direct3D 11 has, and the tests' stand-in names too); where they are missing
`AwContents` forces its own bitmap, as below. The data's side of it is checked
in `mg_gfx_natives_tests.c` (a canvas's pixels lent out), Chromium's in
`mg_java_tests.c`'s `webview`. Before, with no table, Chromium drew each frame into a new `Bitmap` of
the WebView's whole size of its own (its `JavaBrowserViewRendererHelper`'s
"auxiliary bitmap", 12 to 15 MB at 1440 pixels wide, ten a second), which only
the collector took back: Google's sign-in page in Play Store filled the
process's two gigabytes with them, Bitmaps could no longer be made ("Error
allocating bitmap"), frames went undrawn and the app ended. A canvas whose
pixels are not the core's (a recording one) still gets that, as before.

All the same, Chromium makes its GPU service at the first WebView and ends the
process if it cannot (`GpuServiceWebView`, "gpu::InitializeGLThreadSafe()
failed"): its ANGLE runs its OpenGL ES back end over the system's `libEGL.so`
and `libGLESv2.so`, which are the layer's EGL here -- on a phone ANGLE's
Direct3D 11, under qemu the tests' stand-in, which for this has a complete
mode (`core/tests/mg_gl_standin.c`: every function of EGL 1.4 and OpenGL ES
2.0 there, those it does not draw with doing nothing, an OpenGL ES 2.0
device's limits). Chromium's raster of tiles goes there too; under qemu that
draws nothing (its log says "Error: 1 for Command Noop"), and the page is
drawn in software regardless.

**At Direct3D feature level 9_3 too, pages are drawn on the graphics
processor.** They were drawn in software there: ANGLE as gecko-w10m builds it
gives a surface's texture no shared handle on a device of feature level 9_3
or below (`Renderer11::getShareHandleSupport`: such a device "doesn't support
share handles on RGBA8 textures/swapchains"), so its EGL did not name
`EGL_ANGLE_surface_d3d_texture_2d_share_handle`, no frame of OpenGL ES could
be a picture the shell keeps (`mg_java_gl_shares_frames`), and Chromium was
given no draw functor -- a Lumia 650's logs said "webview: pages are drawn in
software: no draw functor" in every app -- while its GPU service rastered its
layers' tiles for draws on the graphics processor that never came (its "tile
memory limits exceeded", which this PC's software runs at 9_3 say too).
Direct3D 11 does share textures at 9_3, in one format: on this PC a device of
9_3 makes a `B8G8R8A8_UNORM` texture shared, plainly and with a keyed mutex,
and a second device of 9_3 or 11_1 opens it by its handle and reads what the
first drew; `R8G8B8A8_UNORM` and the typeless formats it refuses
(`E_INVALIDARG`). Megler's ANGLE shares such a pbuffer's texture at 9_3
(`angle/0005-share-handles-feature-level-9.patch`); the render thread's
pbuffers are of the first configuration whose pbuffer has a shared handle
(`wv_pick`, EGL putting B8G8R8A8 first; where none has one, pages are drawn in
software as before); and the shell takes each picture as on an HP Elite x3: by
its handle, under its keyed mutex, into a copy of its own drawn where the view
is, nothing read back. The win suite holds both sides to it: the shell's
drawing takes a 9_3 device's shared picture (`mg_gfx_windows.cpp`,
`check_texture_9_3`), and this PC's own ANGLE at 9_3 shares a pbuffer and gives
back through its handle what was drawn into it (`mg_angle_windows.c`,
`gl1_shared`). Chromium's contexts there are of OpenGL ES 2.0.

Chromium's own ANGLE (its OpenGL ES back end over this layer's EGL) is not told
of instanced arrays on a display of OpenGL ES 2 at most (`ndk/mg_egl.c`,
`w_get_string`, for the WebView's code alone, told by the library the call
comes from). It takes `GL_EXT_instanced_arrays`, which ANGLE over Direct3D 11
names at 9_3, for instanced draws, but loads the functions that draw so only
with OpenGL ES 3 or `GL_EXT_draw_instanced` (`DispatchTableGL`), neither of
which such a display has: Skia's first instanced draw went through a null
pointer (this PC at 9_3, the WebView test app's first page). And what Skia
draws with instances does not fit 9_3: its tessellating path renderers' vertex
shaders take some 466 instruction slots where `vs_4_0_level_9_3` has 256, which
D3DCompile takes seconds on a Lumia 650's processor to refuse (venetium-w10m,
the owner's Chromium for these phones, turns them off there). Without them
Skia draws paths and round rectangles as on any OpenGL ES 2 phone. Megler's
ANGLE also has two of venetium-w10m's fixes for 9_3: no dual-source blending
below feature level 10_0, whose blend states Direct3D refuses there
(`angle/0006`), and an EGL image's texture sampled at 9_3 (`angle/0007`):
without the second, the WebView test app's page drawn through a `RenderNode`
lost its yellow bar on this PC at 9_3, ANGLE refusing each draw from one of
Chromium's images. venetium-w10m's third, that a shader over the target's
limits is not compiled again with ANGLE's other configurations, is not taken:
here the eight lights of OpenGL ES 1 (`mg_angle_windows.c`) compile at 9_3
only with a later configuration than the first, and without it they were
refused and ANGLE ended the test at the next draw.

On this PC at 9_3 (the desktop build's test program on the x86_64 WebView with
Megler's ANGLE for this PC instead of the tests' stand-in, the shell's pictures
taken through their handles: `MG_JAVA_ANGLE=build/angle/x64/dist mg_tests.exe
--java webview ... root-x86_64 ...` with the flag `egl-level-9_3` in the data
folder's flags) the WebView test app passes every step through the draw
functor -- the page's bar and body their exact colours, the layers' page whole
-- as it does at this PC's own level. A page of text (9 to 30 pixels, bold,
italic, Cyrillic, shadowed, turned) and paths (SVG curves, dashes, joins,
even-odd, arcs, a 60-pointed star, canvas arcs and curves) comes out as
Chromium's software drawing of it but for the edges' anti-aliasing: 96% of its
pixels the same, 0.02% different by more than 48 of 255. WebGL is not offered
at 9_3 (Chromium's command buffer wants 8 varying vectors and ANGLE has 7
there; told 8, Chromium still made no WebGL context): a page's
`getContext("webgl")` gives none, as before.

What it costs a Lumia 650 (1 GB, 390 MB for an app): a functor's pbuffer of
the part shown, rounded up to 64 pixels (768x1216 for 720x1168: 3.7 MB), and
the shell's copy of it, as much; the two bitmaps of software frames (3.4 MB
each at that size) are let go, and Chromium made its tiles before too. A
program of Skia's is compiled by D3DCompile on the phone's processor the first
time it is needed, and a page's first frames wait for theirs; ANGLE keeps them
for the next start (`EGL_ANDROID_blob_cache`, `angle-cache` in the app's
data). The UI thread waits for such a draw to its end, as for any the render
thread has begun; on a display of OpenGL ES 2 the log speaks of it after 15 s,
not 4 (`WV_WAIT_ES2_MS`), and says each slow frame's time ("webview: slow
frame").

**The WebView's developer-mode flags, and HitTestOpaqueness.** The WebView in
the Android root is AOSP's, not Google's, and Chromium that is not
Chrome-branded applies its field trial testing config wherever no variations
seed says otherwise (`variations_field_trial_creator_base.cc`,
`ShouldUseFieldTrialTestingConfig`): with the flag `webview-verbose-logging`
its log lists 123 active field trials of that config, among them
"HitTestOpaqueness" in group "Enabled". That feature bounds a layer's
recording by what the layer paints rather than by the layer
(`RecordingSource`, `can_use_recorded_bounds`), and Chromium's software draw
does not take it into account: `PictureLayerImpl`'s resourceless draw gives
the quad the visible rectangle cut down to those bounds and the texture
coordinates of the whole visible rectangle, and
`SoftwareRenderer::DrawPictureQuad` maps the one onto the other. So a layer of
its own that paints only part of itself was drawn squeezed into that part,
about the part's top left. On a Lumia 650 Google's sign-in page in Play Store
(Google Play services' sign-in) showed its password field's floating label at
0.4 of its size, the password's bullets at a third and the "Show password"
checkbox at a third; drawn on the graphics processor, as on an HP Elite x3,
the bounds only say which tiles have something in them, and nothing is
squeezed. Material's checkbox is such a layer (`will-change: transform, opacity`):
a 48-pixel input that paints nothing round an 18-pixel box, whose box came out
13 pixels wide at 2.00, 11 pixels in from its own corner -- 18/48 of it, as
the arithmetic of those two rectangles has it; Google's "Create account"
button likewise. Megler now answers for the WebView DevTools app, through
which a phone's user sets the WebView's flags (`megler.WebViewFlags`): the
WebView asks, as it starts and before it loads its library
(`WebViewChromiumFactoryProvider.initialize`, `DeveloperModeUtils`), whether
the component `org.chromium.android_webview.devui.DeveloperModeState` of its
package is enabled (`PackageManager.getComponentEnabledSetting`) and then for
the rows of `content://<its package>.DeveloperModeContentProvider/flag-overrides`,
and puts them on its command line (`FlagOverrideHelper`); the platform says
the component is enabled and its provider answers HitTestOpaqueness off. The
log says "the WebView's developer-mode flags: {HitTestOpaqueness=false}", and
the WebView's own with `webview-verbose-logging` "Field trial config study
skipped: HitTestOpaqueness.Enabled" and a `disable-features` with
HitTestOpaqueness in it. Only flags of the WebView's own list are taken
(`ProductionSupportedFlagList`; a name it does not have ends its start), so
Megler's are named one by one and set only for the WebView they were checked
against, 128 (another version is said in the log and gets none):
`webview-layer-borders` (Chromium's
`show-composited-layer-borders`, a border round each of its layers),
`webview-verbose-logging` (its command line and field trials in the log) and
`webview-hit-test-opaqueness` (HitTestOpaqueness left as the testing config
has it). The WebView test app checks it: a page of layers that paint part of
themselves -- a checkbox as Material's, a box in an empty layer -- and one that
paints all of itself, each box found whole in the picture. With
HitTestOpaqueness on, 36 of the checkbox's 196 inner pixels and 792 of the
other box's 3136 were theirs, and the layer that paints all of itself was
whole (the desktop build's test program running the app natively on the
x86_64 WebView, the same release, which takes seconds where qemu takes
minutes: `mg_tests.exe --java webview ... root-x86_64 ...`).

**A WebView made for its user agent alone** (`megler.LazyWebView`). Gameloft's
games make a WebView at their start only to read its user agent and drop it
(`GLUtils.Device`: `new WebView(context).getSettings().getUserAgentString()`),
and Asphalt 9 had all of Chromium loaded for that while its races ran out of
addresses (0.1.0.840, 841): the library's 72 MB, its mappings and its threads'
stacks. So in a 32-bit process, while the WebView is loaded nowhere, a WebView's
provider is a stand-in (a `Proxy` of `WebViewProvider`) until something is asked
of the WebView but its user agent. What its constructor hands the provider and
the view delegate that returns nothing (`init`, Megler's chrome client, the
over-scroll mode and the scroll bars' style the View's constructor sets) is kept
and handed to the real provider, in its order, once that is made; after the
constructor, any other call makes the real provider and goes to it.
`getSettings()` gives settings (`megler.LazyWebSettings`, every public method of
`WebSettings` forwarded, written by a script from the overlay's
`WebSettings.java`) whose `getUserAgentString` is the WebView's default user
agent (`WebSettings.getDefaultUserAgent`, which loads nothing, the same string)
until the provider is made, and any other call of which makes it.
`WebView.getWebViewProvider()` makes it too and gives the real one (androidx.webkit
casts it to Chromium's). The log says when one is made ("a WebView made 214 ms ago
has its provider now, for ..."). The flag `webview-eager` makes every WebView's
provider at once, as before; a 64-bit process always does. The WebView test app
makes one for its agent first: Chromium's library is loaded only after it, for the
WebView it shows.

**The graphics memory Chromium may take, in a 32-bit process.** On the phones'
driver a buffer or a texture of Direct3D's (as a buffer of Mesa's) is a range of
the process's own 2 GB of addresses, and Chromium's budgets for the graphics
processor's memory are a phone's whose graphics memory lies apart: its tiles may
take twenty times the WebView's visible area in bytes, rounded up to 5 MB
(`BrowserViewRenderer::CalculateDesiredMemoryPolicy`, `kMemoryMultiplier`) --
255 MB for a WebView of 1440x2196 on the HP Elite x3 -- and its cache of
decoded images 128 MB on a phone of less than 4 GB
(`ServiceDiscardableManager`, `DiscardableCacheSizeLimit`). T-Bank's WebView
(0.1.0.836) took the process's graphics memory from 134 MB to 289 in twenty
seconds as its page was drawn, Chromium said "tile memory limits exceeded", and
the addresses ran out: 115 MB free, none of the stretches over 7 MB, and
Chromium's own out-of-memory end. Neither budget has a flag of the developer
mode's list, but both have Chromium's switches, which the WebView reads:
`force-gpu-mem-available-mb` and `force-gpu-mem-discardable-limit-mb`. So in a
32-bit process Megler puts them on the WebView's command line itself, 64 MB for
the tiles (some five screens of that WebView) and 32 MB for the images
(`megler.WebViewFlags.switches`): when the WebView asks for its developer mode's
flags its command line is made (`CommandLineUtil.initCommandLine`, in the
provider's constructor) and Chromium, which copies it to its native side, is not
started yet. The command line's class is obfuscated -- `WV.id` in the WebView
of the Android root, 128.0.6613.88 for every processor, whose static `c()` is
its instance, `b(String, String)` `appendSwitchWithValue` and `d(String)`
`getSwitchValue` -- so the switches are put only on that version, and read
back; the log says "the WebView's command line has
--force-gpu-mem-available-mb=64 --force-gpu-mem-discardable-limit-mb=32", or why
not. The flag `webview-gpu-full` leaves Chromium's own budgets; a 64-bit
process has them always. The WebView test app checks the line under qemu
(pages are drawn in software there: what the budgets change is seen only on a
phone, in the "graphics processor's memory" of the memory lines).

**Resources.** The WebView APK's `resources.arsc` is a shared library's:
package id 0, its own references through that id. `AssetManager.
addAssetPathAsSharedLibrary` (the overlay's) has the core open the APK as one
more of the APKs it reads (`megler.Native.addApk`, numbers from 34 on), and
`Resources` reads its table with the package given the next free id from
0x02, as Android's `AssetManager2` gives a dynamic package; ids that name
package 0 in that table are given 0x02 as they are read (`ResTable`), and so
are those of its compiled XML -- a layout's references, dynamic references
and attribute names (`XmlBlock.Parser.meglerPackageId`, which
`Resources.meglerXml` sets from the resource's id), as Android's
`DynamicRefTable` gives them to `ResXMLParser`. The XML's kept package 0:
Chromium's drop-down menu for a mouse's selection (on a screen 600 dp wide
or more) inflated its `list_menu_layout`, found no `ListView` by its id and
ended the app (issue #98); the WebView test app right-clicks its page's text
in a WebView of a context 640 dp wide.
`getAssignedPackageIdentifiers` says so, and the WebView renumbers its R
class to it (its log: `packageId=2`). Its assets are found through the app's
`AssetManager` too: Chromium maps `icudtl.dat`, its `.pak` files and V8's
snapshot out of the APK with `openNonAssetFd`.

**An APK's compiled XML.** `AssetManager.openXmlResourceParser(cookie, name)`
reads a compiled XML file of the cookie's APK (1 the app's, 2 on a library's,
0 the first that has it) into an `XmlBlock` parser; it answered null.
Google Play services 26 makes an `AssetManager` of its own for each of its
modules' APKs, adds the APK (`addAssetPath`, which here adds it as a library)
and reads the module's `AndroidManifest.xml` so; its Application ended in a
NullPointerException before anything ran. The data app's step
`asset-manager-manifest` does the same with its own APK. (The core reads an
APK's `resources.arsc` for its label and icon up to 256 MB, `ARSC_MAX` in
`apk/mg_apk.c`: Google Play services 26's is 88 MB, and at 64 MB it had its
package's name and no icon.)

`Resources.meglerXml` also reuses compiled APK XML by physical APK and path.
Each open gets a new parser with its own position, namespace stack and resource
owner; only the block, resource map and decoded names are shared. Layout-cache
flushes discard these blocks. Bytes supplied by a custom `meglerFile` reader
are not inserted in the shared APK cache.

**Input.** A touch reaches the page through `View.onTouchEvent` like any
view's. A tap on a field of the page focuses it, and Chromium's `ImeAdapter`
asks for the keyboard through `InputMethodManager`, which is
`megler.InputMethods` here and the shell's keyboard (`megler_keyboard_host`);
what is typed goes to the `InputConnection` the WebView makes, Chromium's
`ThreadedInputConnection`, unchanged.

**The network** is Chromium's own: its network service in the process, its
cookie store, its BoringSSL, over the layer's sockets (`bionic/mg_net.c`).
Nothing of the platform's TLS is used.

**What the platform had to give it**, each found by running it and each its
own commit with its test: `UserHandle.getAppId` (the WebView refused a process
whose app id read as root's), `NetworkSecurityPolicy` (every http:// request
refused), `CompatChanges` (a class the glue names), the package manager
knowing the WebView's own package (`megler.GooglePackages`, overlaid: Chromium's
crash handling asked for it), `etc/fonts.xml` in the root (Skia had no font at
all), `mmap` following an address it is given (PartitionAlloc's out-of-memory
crash), shared memory whose mappings are the same memory (every page arrived
empty: Mojo's data pipes), and surface control in `libandroid`
(`gfx::SurfaceControl::IsSupported` CHECKs that every function is there on
Android 10 and later); docs/ARCHITECTURE.md has the core's. On the phone,
VK's "not a robot" page found more, each a call through nothing or an
exception that ends the process on purpose: the EGL version (ANGLE over
Direct3D 11 says 1.5 and has no fence syncs; the ANGLE inside Chromium takes
1.5 to mean them and called an `eglCreateSyncKHR` it had not loaded, so an
app is told 1.4: `ndk/mg_egl.c`), hardware buffers (below),
`CameraManager.getCameraIdList` (null; now an empty list) and AAudio (now
`ndk/mg_aaudio.c`'s). Spotify's WebView, drawn on a `RenderNode`'s canvas
before there was a draw functor here, ended the app making its functor with a
null table: a canvas says it is hardware-accelerated to a WebView only where
the table is given.

**Direct system calls.** `libwebviewchromium.so` has five sites that make a
system call past libc: at +0x33c2dd2 (`gettid`), +0x33c2f6a (`futex`),
+0x33c2fee (`getpid`), +0x33c9574 (`rt_sigtimedwait`) and +0x33c971e
(`rt_sigprocmask`). Under qemu a direct system call goes to Linux and works
unseen; with the flag `trap-svc` the loader makes each site a fault
(arm/mg_patch.c). In every run of the WebView test with the flag on, none was
reached: loading, starting, five pages, JavaScript, cookies, a redirect and
typing make no direct system call.

**On the phone** (the HP Elite x3, packages 229 to 249): the test app
passes every step it passes under qemu, the provider made in 0.8 s and the
page loaded in 1.6 s, Chromium's GPU thread on ANGLE's Direct3D 11, with the
flag `trap-svc` as well; a tap where the log says the field is and the keys
h, e, l, l, o (the automation's flags `px-12-434-697` and `key-16-36` to
`key-20-43`) leave "hello" in the field, the window giving way to the
keyboard. Of real apps, VK mp3 mod and Kate open VK ID's "not a robot" check
in a WebView after a sign-in is tried, and it was shown -- the sheet, its
text, the button that closes it -- but the check itself went no further
than "loading" or "something went wrong, try again later", its canvases
having lost their GPU contexts (hardware buffers, below, came after; not yet
tried with it). Via, a browser built on the WebView, shows a search engine's
page of results over https; Chinese text in it is boxes (the root has no CJK
font; the host's fonts, next, came after). Twice a fresh start's first
connection, to an address that took one a moment later, failed with
ENETUNREACH, and the page with it; not explained.

**Its fonts for the writing the root has none for are the host's (0.1.0.699,
issue #7).** A view's text is drawn by the shell, whose DirectWrite falls back
on Windows' fonts by itself. Chromium draws its own, through Skia, which reads
Android's font list, `/system/etc/fonts.xml`, and the files it names in
`/system/fonts`; the root has Android 9's whole list and the fonts of Latin,
Greek and Cyrillic only, and Skia leaves out a family whose file is not
there. So Chinese, Japanese, Korean, Arabic, Hebrew, Thai, Hindi and emoji in
a page were the box of a missing glyph, each of them (Google's sign-in page
in Japanese, as the issue has it).

- The shell finds Windows' fonts (`GfxHost::hostFonts`,
  `app/Megler/player/GfxHost.cpp`): for each of 29 writings the regular face
  of the first of Windows' families for it that is there and has its
  characters, or of any family that has them, with the file DirectWrite reads
  it from and the face's number in a collection. A file the process cannot
  open itself is copied once through DirectWrite's own loader, into the shared
  folder's `fonts` (`LocalState\host-fonts` with no shared folder); the flag
  `test-font-copies` copies every one. The log has them:
  `session: Windows' fonts for Android's font list: 14, found in 0 ms: ...
  Microsoft YaHei UI (MSYH.TTC, face 1) for zh-Hans; ...`.
- It gives them in `megler_run_config.host_fonts` (`megler_host_font`: path,
  index, langs), for a Java app. The driver (`mount_host_fonts`,
  `drivers/mg_java.c`) has `mg_fs_host_fonts` (`bionic/mg_libc_io.c`) write
  `<data>/fonts/<package>.xml`, the root's list with a family for each font
  after Android's own (`<family lang="ja"><font weight="400" style="normal"
  index="1">host/12.ttc</font></family>`), which the app reads as
  `/system/etc/fonts.xml`; the root's own file is not changed. Each font is
  `/system/fonts/host/<n>.<ext>`: the host's file where it lies, nothing
  copied, read-only (EROFS), and mapped as a view of the file
  (`bionic/mg_libc_mem.c`), so a font of 20 MB costs the pages that are read.
  The log: `java: Android's font list (/system/etc/fonts.xml) has 14 of the
  host's 14 fonts after its own, for ...`.
- And the first font of Chinese, Japanese and Korean each is there under
  Android's own file names of its font for that language as well, for apps
  that open them by path to draw with FreeType (issue #25: Shattered Pixel
  Dungeon drew no Chinese): `NotoSansSC-Regular.otf` and
  `NotoSansHans-Regular.otf` (zh-Hans), `NotoSansTC-Regular.otf` and
  `NotoSansHant-Regular.otf` (zh-Hant), `NotoSansJP-Regular.otf`,
  `NotoSansKR-Regular.otf`, and `DroidSansFallback.ttf` and
  `DroidSansFallbackFull.ttf` (the first of the four); opened at their first
  face, which in a collection of Windows' is its family's (Microsoft YaHei for
  Microsoft YaHei UI). Not `NotoSansCJK-Regular.ttc`: apps open Android 7's
  collection at the face of their language by its number (2 for Simplified
  Chinese), which no file of Windows' has, and FreeType refuses a face that is
  not there. Roboto and the root's other fonts are the root's own files.
- A native-engine app has no `/system` of the root's and none of this.

The WebView test app checks it (`writings` in its `Main.java`): two
characters of each writing drawn on a canvas one after the other must differ,
since a character no font has is the same box every time. The Java tests give
the app the fonts of the Windows they run on or beside (`find_host_fonts` in
`core/tests/mg_java_tests.c`: `/mnt/c/Windows/Fonts` under WSL; the folder
`MG_JAVA_HOST_FONTS`, `none` for none) and ask for the writing of each font
given. Under qemu with the ARM WebView: `writings latin=1 han=1 kana=1
hangul=1 arabic=1 hebrew=1 thai=1 devanagari=1 emoji=1` with seven fonts
given, all but `latin` 0 with none, and the picture has the line of writing
under the field where it had a row of boxes. At a PC, the x64 package and the
shell's own finding: 14 fonts, the same line of ones and the same picture,
also with `test-font-copies` (14 copies, 89 MB, found and written in 172 ms).

Not tried: a phone. Whether a Windows 10 Mobile app may open the system's
font files itself is not known here (if not, the copies are made, and those
for Chinese, Japanese and Korean are some 70 MB of the shared folder, once
for all apps); nor which families DirectWrite has there, nor what the
mappings cost a 32-bit process. Flutter reads the same list and was not
tried.

**Canvases and WebGL** are drawn by Chromium's GPU service into hardware
buffers (`AHardwareBuffer`, `ndk/mg_ahb.c`) it makes EGL images of
(`EGL_ANDROID_image_native_buffer`, named by the layer's EGL where ANGLE has
images of textures): each buffer is a texture of ANGLE's made in a context of
the layer's own (docs/ARCHITECTURE.md, "Graphics"). Without them Chromium lost
each canvas's GPU context ("GPU state invalid"): a 2D canvas went on in
software and WebGL was not offered. With them, Chromium ends each access to
a buffer with a fence of Android's (EGL_SYNC_NATIVE_FENCE_ANDROID), made by
its ANGLE through the system's EGL whatever that EGL names: on the phone that
was a call through nothing until the layer's EGL had fence syncs of its own
(`EGL_KHR_fence_sync`, `EGL_KHR_wait_sync`, `EGL_ANDROID_native_fence_sync`:
making one flushes, waiting for one is `glFinish`, every context of a display
being in order on its one Direct3D 11 device; a native fence's descriptor is
a sync file signalled already, as libsync reads it; up to 0.1.0.792 none was
given out, and Chrome 158 said so twice a frame). Under qemu Chromium does not draw canvases on the stand-in, so the
buffers are tried there only through the core's tests (`mg_gl_tests.c`,
test_hardware_buffers and test_fence_syncs), the fences also by Chromium
itself, which uses them once they are named.
The WebView test app's step "canvas" fills a 300x150 canvas of the page's and
reads a pixel back (`getImageData`), and says whether the page has WebGL and
what a pixel it cleared green reads: under qemu `webgl=no`; on a phone,
with buffers, it should read `webgl=yes:0.255.0.255`, and the log name the
first buffer (`AHardwareBuffer_allocate: the first buffer: 300x150`).

**Between the two sides.** `AHardwareBuffer_toHardwareBuffer` and
`_fromHardwareBuffer` give native code's buffer a Java
`android.hardware.HardwareBuffer` (the framework's overlay: the buffer's
reference held until `close`, its size, format, layers and usage) and back;
`HardwareBuffer.create` allocates one, and `Bitmap.wrapHardwareBuffer` gives
an immutable bitmap of what it holds then (a copy, read through a CPU lock,
where Android's shares the buffer). Office's ARC renderer looks the three up
in `libandroid.so` at its first content surface and throws an OException
nobody catches when one is missing (`dlerror` after each `dlsym`): Word,
Excel and PowerPoint ended so (issue #75); its `airspace.Image` wraps each
buffer it locked for reading in such a bitmap. The natives app's step
"hardware-buffer" checks the way through.

**A display of its own.** Chromium's GPU thread draws while the app's own
threads may be drawing too: a game shows an ad page in a WebView over its
running game. ANGLE's Direct3D 11 renderer belongs to a display and serves all
of that display's contexts with one state manager (what was last bound and
set) and its device's one immediate context, and counts on the contexts taking
turns through `eglMakeCurrent`. Two threads that each keep a context of one
display current take no turns, and ANGLE as gecko-w10m builds it gives a
context that shares nothing a lock of its own and lets them draw at once:
Asphalt 9 ended in `glDrawElements` inside ANGLE (`VertexArray11::syncStateForDraw`
reading a null vertex array, which the WebView context's `eglMakeCurrent` had
reset), a second and a half after the WebView of an ad page started (package
276). So `eglGetDisplay` called from `libwebviewchromium.so` (the caller's
return address) gives a second display of ANGLE's, made for the native display
`EGL_D3D11_ONLY_DISPLAY_ANGLE`, with a renderer, a state manager and a
Direct3D device of its own (`ndk/mg_egl.c`, `webview_display`); any other
caller gets the app's. The WebView's display is initialised and told as the
app's; a hardware buffer's texture is made on the display its first image is
asked for on, by that display's own thread and context of the layer's
(`graphics-buffers-webview` for the WebView's), and an image of it on the
other display is refused. Where ANGLE cannot make a second display, Chromium
shares the app's, as before. The core's test `test_webview_display`
(`mg_gl_tests.c`) asks for both displays and makes a buffer's image on the
WebView's.

**Its OpenGL ES version, and its frames' timing.** At every start the
WebView's own ANGLE (its OpenGL ES back end over this layer's EGL) has its
first context refused four times with `EGL_BAD_MATCH` before it has one:
`DisplayEGL::initializeContext` (ANGLE's `chromium/6613`) asks for OpenGL ES
3.2, 3.1, 3.0 and 2.0 in turn, each first with
`EGL_CONTEXT_OPENGL_RESET_NOTIFICATION_STRATEGY` = `EGL_LOSE_CONTEXT_ON_RESET`
and then without, and ANGLE over Direct3D 11 makes 3.0 at most at any feature
level (`GetMaximumClientVersion` in `renderer11_utils.cpp`: "3.1 could
theoretically be supported on FL 11.0+, but is not supported in ANGLE"), so
3.2 and 3.1, with and without, are refused and 3.0 with its reset strategy is
made. That is EGL's answer on Android too wherever the graphics processor has
less than is asked (`EGL_KHR_create_context`); a phone's Adreno gives 3.2 at
the first try. The log said it as four refusals to look into; it now says
each version once as what it is (`context_refused` in `ndk/mg_egl.c`), and
any other refusal with what was asked (the version, the reset strategy,
robust access, flags, sharing). The WebView draws on the graphics processor
with its 3.0 context afterwards (Zona: "draw functor 1 drawn 29 times").
Dawn, Chromium's WebGPU, later asks for a 3.1 context of that ANGLE to find
an OpenGL ES adapter and is refused by it ("Requested version is not
supported"): there is no WebGPU here. And Chromium looks up Android 13's
`AChoreographer_postVsyncCallback` and `AChoreographerFrameCallbackData_*`
and says each is missing: this layer has no native `AChoreographer` at all
(none of Android 7's or 10's functions either). The WebView's begin frames do
not use it: `ExternalBeginFrameSourceAndroid` takes Java's `Choreographer`
when it is the WebView's (`requires_align_with_java`), and the lookup only
decides whether frames carry Android 13's deadlines; Flutter and the frame
pacing of Unity's Swappy take Java's `Choreographer` too while there is no
native one.

**Out of memory.** Chromium ends an app it cannot get memory for in
PartitionAlloc's `OnNoMemoryInternal`: the size it asked for goes into a
global of its library, and it traps (bkpt, then udf, where the phone's report
finds the pc). The crash report recognises that function's code at the pc
and reads the global: "Chromium ran out of memory asking for N bytes"
(`mg_core.c`, `mg_chromium_oom_global`). Checked on the function's bytes in
the core's tests, and under qemu by calling the library's own
`TerminateBecauseOutOfMemory` in a child process (test_chromium_oom_end,
with the Android root that carries the WebView). The report also gives the
address space views of shared memory and files hold, and the four largest
free stretches of it.

Spotify's WebView (packages 252 and 254) ended so, r4 holding 126,337,600,
which looks like the size: 4 bytes a pixel of an image. The stack has
Skia's cache of decoded images (`SkBitmapCache::Alloc`, its key tagged
'bmap'): a page drawn in software, as every WebView here is drawn, decodes
each image it draws at its full size, into Chromium's discardable memory. A
region of the image's size and a page more is made and mapped twice, on two
of Chromium's threads (the side that hands discardable memory out and the
side that uses it, both in this one process; measured under qemu with a
2048x2048 image: two views of 16 MB and 4 KB), and the descriptor's own view
made a third, while the largest free stretch of the 2 GB was 135 MB. Now a
descriptor keeps no view of its own (docs/ARCHITECTURE.md, the mmap row),
and the WebView's library no longer sits in a 130 MB reservation (above);
an image that big still needs two stretches its size. One view at one
address for both of Chromium's mappings was tried: Chromium counts its
mappings by address, and ended on its own check of that
(`shared_memory_tracker.cc(68)`, "Check failed: it != usages_.end()").

**What is not there.** Drawing on the graphics processor (the GL functor);
`AImageReader` and the rest of the imports the layer does not provide (video,
camera); the WebView APK's own processes and services (its developer UI, its
variations seed service: "Failed to bind to WebView service", which it
survives); class loaders of their own (above).

### Monitors and threads

A monitor is a lock with its owner and a count, made the first time an object is
locked; `wait` and `notify` are a condition on it. A wait ends when the monitor
is notified or its time is up by the clock, not when the host's own wait
happens to end: on Windows a timed wait ends at a tick of the system timer,
which can be most of the asked time too soon. A synchronized method in real
DEX is `monitor-enter`/`monitor-exit` instructions the compiler wrote (the
`synchronized` flag is only valid on native methods, where it is honoured).

The runtime's own tables -- classes, interned names and strings, registered
natives -- are under one lock. Each thread has its own frames and pending
exception.

A `Thread` is alive from `start()` until its `run()` returns, and
`getState()` is `NEW`, then `RUNNABLE`, then `TERMINATED` once it has ended
(it stayed `RUNNABLE`). The framework's `HandlerThread` is Android's: its
`getLooper()` is null at once for a thread not started or one that ended,
and waits only while the thread is alive and has no looper yet. It waited
for good: Facebook's stories loader stood in it for the whole run, the app
showing its loading circles (package 479). The data app's
"handler-thread" step asks one not started, one running, and one that quit.

### Memory

**A 32-bit process has 2 GB of addresses, and an app can run out of them
before its memory.** Yandex Maps did, half a minute after it started, each
time (package 489): 1.2 GB of its 2 GB of memory used, 69 MB of addresses
free and no stretch of them a megabyte long; the shell's own drawing failed
first (`CoreUIComponents.dll` writing through a NULL), then the map's OpenGL
(`GL_OUT_OF_MEMORY`) or its `malloc` (`std::bad_alloc`). What took them, and
what was done:
- **Google Play services' resource table** (84 MB, in every app it runs in:
  `megler.MicroG`) was read whole into the Java heap, and again for every
  `Resources` made of it. 58 MB of it is the strings of 75 languages. Another
  package's table is now read once for each APK, cut down to the resources of
  no language, of English and of the phone's languages (`apk/mg_arsc.c`, which
  also renumbers the strings the kept resources use; `readApkResourceTable`):
  about a tenth of it. The log says each one cut ("GmsCore.apk's resource
  table: ... KB, ... KB with the languages the app has"). The app's own table
  stays whole, since an app may switch its language itself. The core's tests
  cut microG's GmsCore's table to two languages and compare the strings the
  kept resources have with the whole table's.
- **Frame stacks**: the 199 threads each had 768 KB of addresses for one, 150
  MB. A thread the app's native code made and attached
  (`AttachCurrentThread`) calls into Java to be told something and comes back,
  and gets 128 KB (`DVM_STACK_ATTACHED_WORDS`). A thread Java starts gets 384
  KB (`DVM_STACK_JAVA_WORDS`, some four thousand frames, as many as ART's
  interpreter fits in an Android thread's 1 MB), or as much as it asked for when
  it asked for more than 1 MB; the main thread keeps the whole 768 KB. Yandex
  Maps had 229 threads Java started, Google Play services' among them, when its
  addresses ran out (package 493). The runtime's tests run a thousand calls deep
  and a recursion without end on an attached thread; the data app's
  "thread-stack" step two thousand on a thread of the default size, twenty
  thousand on one that asked for 16 MB, and one without end.
- **The memory line now says the addresses** too: how many megabytes are free,
  the largest free stretch, what is reserved and what committed. And a line
  after it ("java: addresses by kind") says what holds them: the program and
  its DLLs, views of files and shared memory, private memory and the sizes of
  allocation most of it is in, the threads (the core's, the runtime's and how
  many native code attached, their frame stacks), the runtime's tables and
  classes, and the graphics processor's memory. It asked the heaps too
  (`HeapSummary`, every heap of the process) in package 493, and was taken out
  of that: some of a process's heaps are not serialized, one was walked while
  its owner used it and the app ended, and the walk held the process heap's lock
  for most of a second.
- **And whose the sizes of allocation are**, where the core can tell
  (`address_whose`, which the census calls for each private allocation): of
  each of the four sizes, the owners with the most of them, in the form "599
  of 1024 KB (the Java heap's arenas 420, thread stacks 170, others 9), 2 of
  8192 KB (Go's runtime in libgojni.so)" (three owners a size at most;
  "others": those no owner is known of). The owners: the Java heap's arenas;
  an app's mapping by the library whose code made it (the place of a system
  call by number, else libc's caller), and Go's runtime when that was a
  library of Go's by number (`mg_mmap_whose`); a native library's image; the
  runtime's frame stacks; the threads' stacks for system calls; and, of what
  none of those is, an allocation with a guard page in it is a thread's
  stack. WhatsApp's log said "1 of 528384 KB" and "599 of 1024 KB", and whose
  they were took a disassembly and a guess (0.1.0.671). Private memory mapped
  write-combined or uncached that has no such owner is said apart, on the address
  map too, as "write-combined (a graphics driver's)": what a graphics driver maps
  for the processor of its buffers. On Mesa its buffers are most of what holds a
  game's addresses (Asphalt 9 and World of Tanks Blitz on 0.1.0.841: 493 and 555 MB
  of them), and the census had them among "others", with the heaps.

**An app's DEX files are views of files where they can be**
(`mg_dvm_apk.c`), not memory of the process's, which Windows counts against
the app's limit:
- One the APK stores as it is, on a 4-byte boundary as zipalign puts it, is a
  read-only view of those bytes of the APK. Google Play services 26 stores its
  fifteen (109 MB) so.
- One the APK deflates is inflated once into `<data_dir>/dex/`, named for the
  APK, the entry and the entry's CRC-32 and size, and viewed from there, as
  ART keeps an app's DEX files outside its APK too. It is made under another
  name and renamed when whole; the other files of the same APK and entry (an
  older version's) are removed. Play Store 53 deflates its eight (58 MB). The
  name had a hash of the APK's path in it, and the path of an APK Megler brings
  has Megler's version in it: every update of Megler made another copy (four
  of Facebook's, package 482).
- Where neither can be made, the file is read into memory, as before.
- **A view is made only when it is needed.** Every file was viewed whole from
  the start, its checksum read over all of it and its caches of what each
  index resolved to made: Yandex Maps' sixteen and Google Play services'
  fifteen in it were 245 MB of a 32-bit process's 2 GB of addresses, read from
  the flash at every start, whether a class of them was used or not (package
  494). Now the file is viewed for a moment, its header and tables checked and
  its classes' names copied into one block of its own (the table of
  definitions points at them, `mg_dvm_classes_add_dex`), and let go
  (`mg_dvm_add_dex_lazy`). The first of its classes to be linked views it
  again (`mg_dvm_dex_ready`, in `link_dex_class`): the same file, its checksum
  right, and its caches made then. A file changed on the disk meanwhile, or
  that cannot be viewed again, is said in the log, and its classes are
  `NoClassDefFoundError`s. Every lookup that reaches a file's bytes starts from
  a class linked from it, so that is the one place. The runtime's tests store
  a DEX file in an APK of their own: added, it is not viewed, nor when its class
  is only asked about; linked, it is; and one changed after it was added, in a
  scope of its own, gives the error. The same bytes of the same file registered
  for two scopes (a service's or a process's over the app's own APK) share one
  view, as the bytes read for the app's own served such a scope before ("N of
  its DEX files are the ones read before, shared").
**The code left out of a DEX file's view** (`mg_dvm_dex.c`). A file's section
of code items is half of it and more -- 65 of Google Play services' 121 MB in
seventeen files, which a game's process links a little of -- and was viewed whole
with the rest: T-Bank's DEX files, its own 31 and the Play services' it hosts,
took 376 MB of its 2 GB of addresses, Asphalt 9's 130, and both apps ended for
want of addresses (0.1.0.836). Now a file of an APK, or inflated from one, is
viewed when its first class is linked as two views at one place
(`mg_file_map_holed`): its header and tables, which come before its code, and
its data after the code (strings, class data, debug information, annotations),
each byte where a whole view would have it, and the addresses of its code free
-- not reserved: what is made next may go there. Windows wants a view to begin
on 64 KB, so what is left out is the code less the 64 KB granules it shares with
the rest. Each method's code item is copied from the file as its class is linked
(`mg_dvm_dex_code`, from `read_method`), through a window of 1 MB onto the file
(four kept, until another is wanted), into blocks of the file's own; the copy is
the method's code from then on, its length in the word before it, which bounds
the method's tries and handlers (`mg_dvm_code_end`, where they were bounded by
the file's end). Nothing else reads the code section, and nothing else is in it
in a file d8 or dx made: what the file's tables point at in the data -- the
strings, the prototypes' parameters, each class's interfaces, annotations,
members and static values, the call sites -- is checked to lie outside it, else
the file is viewed whole ("viewed whole: a string lies in its code ..."); an
annotation or a line table that a file puts there anyway is taken for none. The
checksum is still taken over the whole file, its code through the window. On by
default in a 32-bit process whose memory limit, if it has one, is 1.5 GB or more
-- where the addresses run out before the memory: the HP Elite x3's 2 GB of both,
a PC's 32-bit process -- for a file of 1 MB of code or more; where the limit is
lower (a Lumia 930's 900 MB) the copies would count against it where the views do
not, and the whole view stays. The flag `dex-whole-views` keeps every file whole;
`dex-code-out` leaves out what the host can of any file (the tests). Each file
says it as it is viewed ("dvm: GmsCore.apk!classes3.dex is viewed now, for the
first of its classes, without its code: 3140 KB of its 8936 KB left out"), and the
memory line, on the phone: "DEX files 0 MB in memory, 180 MB viewed in their APKs (46 of them
without their code: 196 MB left out, 42 MB of it copied for the methods linked)".
The runtime's tests run the java.util program (lib.dex) from an APK that stores
it, its file viewed without its code (a page is the granule under qemu): its
twenty tests, its methods' line numbers through the copies; and the data app's
second run has the flag on.

The log says it per APK ("N of its DEX files are views of files, each viewed
once a class of it is needed: ... of the APK, ... inflated into the data
folder's dex (... of them now)"), and after
each of the frame meter's lines a line "java: memory:" says the process's
parts the core can name: the heap's blocks and large objects, the DEX files
in memory and viewed, the native libraries' segments (`mg_ld_image_bytes`,
read into committed memory), what the app's native code has from `malloc`
and not freed (`mg_g_malloc_bytes`; the blocks are the host's) and the freed
blocks the threads that allocate fast keep in their caches for their next
(`mg_g_malloc_caches`, 32 KB a thread at most), the app's
own mappings, anonymous and private copies of files, as far as they are
mapped, not made no-access and not given back (`mg_mmap_usage`), and what
madvise has given back. What is left of the process's figure is the
runtime's own `malloc`, the shell, Direct2D and ANGLE. Play Store 53 with Google Play services
26 was 1100 MB in package 479, the heap's blocks and large objects 300 MB of
it.

**The views, by whose they are.** After the line of the addresses by kind, a
line "java: of the views" splits the views of files and shared memory: the DEX
files of APKs (`mg_dvm_dex_memory`), the boot class path's DEX files viewed
whole (`mg_dvm_boot_viewed`), files viewed where they lie in their APKs (the
resource tables, `Native.mapApkFile`), the libraries' code shared or filled as
touched (`mg_ld_text_totals`: each copy's views), the app's views of shared
memory and of files (`mg_mmap_view_usage`, a view that mappings share counted
once), and the rest, which is Windows' own and the shell's (DirectWrite's
fonts, the graphics driver's, the locale tables). X's log on 0.1.0.758 had 467
MB of views at its end and could say only that 294 MB of them were its DEX
files', those of X itself and of the Google Play services it hosts.

**The threads, by their names.** And a line "java: threads by name" counts the
threads by name, each run of digits in a name made `#` ("pool-#-thread-#"): the
runtime's by their `java.lang.Thread`'s names (`mg_dvm_thread_names`), and the
app's native threads by the names native code gave them (`pthread_setname_np`,
`prctl`), with how many have none; one that native code attached to the runtime
is among both. Each thread holds a stack of addresses, 1 MB for most, and World of
Tanks Blitz ended on 0.1.0.843 with 211 threads the core started and 161 of the
runtime's, its own, Chromium's (the WebView of its ads) and Google Play services'
in its process together, and nothing said how many were whose.

**Memory running short is told as Android tells it** (`drivers/mg_java.c`,
`memory_look`; `megler.AppRunner.memoryShort`). Android's ActivityManager tells
a process whose memory runs low `onTrimMemory` -- `TRIM_MEMORY_RUNNING_MODERATE`
(5), `_LOW` (10), `_CRITICAL` (15) as it gets worse, each once as the level
rises -- and, once its low-memory killer has had to end other processes,
`onLowMemory`, after which `ActivityThread` collects the heap. Megler told an
app only `TRIM_MEMORY_UI_HIDDEN`, for a hidden window. The sampler's thread now
looks every ten seconds, and every two while memory is short: on a 32-bit host
the addresses free (under 384 MB moderate, 256 low, 160 -- or a largest free
stretch under 24 MB -- critical), and the use against the app's limit where
there is one (80%, 88%, 95%); the worse of the two. A mapping of the app's of
32 MB or less that finds no room at all (`mg_mmap_refused`) is the critical
level at once. Each level is told once as it rises, to the activities, the
running services and the Applications (and through them every
`ComponentCallbacks2` registered with them); at the critical level also
`onLowMemory` and a collection, again at most once a minute while it stays;
and the level is forgotten once memory is back (512 MB of addresses free and
under 70% of the limit). The log says each ("memory: running short (... MB of
addresses free, the largest stretch ... MB): the app is told onTrimMemory(15)
and onLowMemory"; "memory: room again"). Chromium answers the critical ones with
its memory pressure: V8 collects what it can and gives its free pages back,
Blink's and Skia's caches go, PartitionAlloc gives back what is free. X's
WebView (0.1.0.758, a Lumia 950) went from 433 MB of addresses free to 84 in
seventy seconds and ended in V8's out-of-memory crash, never told; on a Lumia
930 X was ended over its 900 MB limit, at 896 MB. The hello test app is told
the levels and `onLowMemory` with the measures set by the test
(`mg_java_memory_measures_test`), and `mg_tests` checks the levels on X's
measures (`test_trim_level`).

**Addresses kept in reserve** (`mg_host_reserve_want`, `mg_host_reserve_free_for`).
What comes and goes cuts up a 32-bit process's free addresses as it runs, and a
big allocation late in it finds no stretch long enough with hundreds of megabytes
free: Asphalt 9 (0.1.0.836, Mesa) asked for a vertex buffer of 37 MB in its first
race ("Cannot map skynet vertex buffer"), which the kernel driver makes a range of
the process's addresses of 40 MB, and there were 238 MB free in stretches of 16 MB
at most; the game wrote through the null it got. So as an app starts in a 32-bit
process (`mg_run_start`, before any of its code) two stretches of 48 MB are
reserved, each at the top of the largest free stretch -- between what Windows
hands out from the bottom up and what the core puts at the top ("the two ends",
docs/ARCHITECTURE.md's mmap row), the stretch below them left whole -- and one is
given back to an allocation that has just found no room, which is then tried again
at once: an app's mapping (none for a probe bigger than every reserve), a library's
image, an arena of the Java heap, and a buffer of Mesa's core, which calls the
core's `mg_egl_mesa_reserve_for` (its address in `FDKMT_RESERVE_FN`) after the
buffers it caches, given back, did not make room either, and asks the kernel once
more (drivers/mesa-arm32, `fd_kmt.c`, `kmt_bo_alloc_i`). On 0.1.0.840 the one
reserve of 64 MB was given back when the addresses ran low, before the buffer that
needed it asked, and within two seconds 14 of Mesa's own 4 MB blocks had taken
56 MB of it; the 32 MB buffer that came three seconds later found no room. So a
reserve goes only to the allocation that needs it, the smallest that holds it,
none to one bigger than every reserve; an allocation bigger than they are makes the
reserves taken after it its size and 8 MB, in steps of 8 MB; and one given back is
taken again by the memory lines (`memory_look`, every 2 to 10 seconds) once a
free stretch three times its size is there. They are not counted as free in the
levels the app is told. The log says each ("host: 48 MB of addresses kept in
reserve at ..., at the top of the largest free stretch (1321 MB)"; "host: 48 MB of
addresses kept in reserve given back for a buffer of Mesa's core that found no room
(32768 KB): 297 MB free now, the largest stretch 48 MB; 48 MB still kept";
"mesa: fdkmt: alloc retry OK: 32.00MB in the addresses Megler kept in reserve"), the
memory line "(96 MB of it kept in reserve, 2 stretches)", and the address map names
them. The flag `address-reserve-<MB>` makes each another size (to 512),
`address-reserves-<N>` another number (to 4), `no-address-reserve` none. `mg_tests`
takes, gives back and refills them (`test_address_reserve`).

A block of the app's malloc gets one too (`mg_libc_mem.c`, `no_room`). The app's
malloc is the host's heap's (the segment heap on the phone), and in a 32-bit
process its malloc giving NULL is a want of addresses: the heap needs a free
stretch for a segment of its own (1 MB on the phone) or, for a block of more than
about half a megabyte, one of the block's size, which it maps alone. World of Tanks
Blitz (0.1.0.843, Mesa) ended so in its hangar after a WebView of its ads came:
an `operator new` of its C++ refused (`std::terminate`, then the game's own write
at 0), with both reserves still kept -- they went to mappings, libraries, the Java
heap and Mesa's buffers, never to malloc. Now malloc, calloc, realloc and memalign
ask for one when the host's heap gives NULL and ask the heap once more; the first
eight such blocks are said, with who asked -- the library of the code that called
malloc, or, where that is C++'s runtime (an `operator new` of `libc++_shared.so`),
the first library of the app's on the stack above it -- and how the addresses
stood ("malloc: a block of N KB that libfoo.so (through libc++_shared.so) asked
for found no room in the host's heap: M MB of addresses free, the largest stretch
S MB, ...").

The core's own allocations get one too (`mg_alloc`, `mg_realloc` in `mg_base.c`,
and the desktop host's in `host/win32/mg_host_base.c`): where the heap gives NULL a
reserve is given and the allocation tried once more before the process ends ("out
of memory (N bytes)"). South Park: Phone Destroyer (0.1.0.844, ANGLE) ended so,
the core's 8 MB for a 1920x1080 picture of a film of Unity's, with both reserves
kept. And what the core can do without asks `mg_try_alloc`, which says NULL
instead of ending: the NDK's codec's pictures (`ndk/mg_media.c`, `codec_failed`:
the codec fails, as Android's does that cannot go on), and an ASTC or ETC1 level
decoded on its way to ANGLE (`ndk/mg_gltex.c`: where it goes block-compressed it is
packed a band of rows at a time anyway, `mg_gltex_dec_packed`, and only its DXT5 or
BC1 buffer is asked for so).

**Big blocks** (`mg_big_alloc`, `mg_big_free` in `mg_base.c`): a bitmap's pixels.
A heap block of more than about half a megabyte is an allocation of its own, which
Windows places from the bottom up, among the heap's 1 MB segments, the Java heap's
arenas and the threads' stacks; given back, it is the lowest free stretch, and the
next segment goes into it. Facebook (0.1.0.876, HP Elite x3) scrolling its feed for
two minutes decoded pictures of 1 to 12 MB there, and at the end its 365 MB of free
addresses were in stretches of 11 MB at most, 604 allocations of 1 MB among them;
a 1520x2048 AVIF picture (12 MB) found no room, `Bitmap.createBitmap` threw
`OutOfMemoryError` and the app's handler ended the process. Both 48 MB reserves had
gone to two such pictures before it, and the 36 MB left of each went to the heap's
segments at once. So in a 32-bit process pixels of 512 KB or more are reserved at
the top of what is free (`mg_mem_reserve_high`) and committed there, as the app's
mappings and views are ("the two ends"): they fill the free stretches the DEX
files' views leave where their code is (4 MB or so each), the gaps between the
system's DLLs and the space below the views, and a picture given back leaves its
stretch to the next picture, the bottom's 1 MB allocations reaching it only when
nothing below is free. Where nothing holds one, the smallest reserve that does gives
it its top and stays a reserve with the whole megabytes below
(`mg_host_reserve_carve`: "host: 48 MB of addresses kept in reserve given to
bitmaps' pixels (12288 KB), at its top: 36 MB of it kept in reserve still"). The
address map and the census name them ("bitmaps' pixels"), the memory line counts
them ("the bitmaps' pixels N MB in M, K MB of the core's in J big blocks at the top
of the addresses"), and a bitmap of 4 MB or more that finds no room says so and the
map ("gfx: a bitmap of 1520x2048 (12160 KB) found no room"). The flag
`big-blocks-low` leaves them to the heap, to compare. `mg_tests` makes, names and
frees them and carves reserves (`test_big_blocks`). The Java heap's large objects
of 512 KB or more are big blocks too (`mg_dvm_heap.c`, `large_alloc`): the encoded
pictures Facebook's feed copies into arrays (`BitmapFactory.decodeStream`) came and
went among the segments by the hundred ("the Java heap's large objects" on the map).
`decodeStream` reads a stream into one array of what its `available()` says is left
(a file's rest, Fresco's pooled buffer's) and a byte more to see its end, grown only
where the stream had more, and decodes the bytes where they lie: a
`ByteArrayOutputStream` grew by doubling and `toByteArray` copied it again, some
three arrays of a picture's size each ("made: ... Arrays.copyOf [B for
BitmapFactory.decodeStream", a tenth of what Facebook's feed made in Java on
0.1.0.877).

**Font files** (`Typeface.createFromFile`, `Typeface.Builder(File)`: the native
`Gfx.tfFromFile`). The Java read the file into an array (`Files.readAllBytes`,
whose channel reads through a direct buffer of the file's size and keeps it for
the thread's next read) and gave the array to the shell, which copies the bytes
for its face, each call another face. Facebook (0.1.0.876) made a face of its
20 MB font on two threads: three allocations of 20288 KB each time, side by side
on the address map, the six held to the end -- 120 MB of a 32-bit process's
addresses for one font. Android's maps the file. Now the core opens the file by its
guest path and gives the shell a view of it (unmapped once the shell has its copy;
read whole into a big block where the file cannot be viewed), and a file asked for
again with the same size, time and identity is the same face ("gfx: the font file
... is a face now (20288 KB, read through a view of it)"). The same bytes under the
same name are the same face whatever the file's time says: Facebook's font was a
face twice on 0.1.0.877, five seconds apart -- two allocations of 20288 KB of the
shell's that the census named no one's ("2 of 20288 KB (others)"), its asset store
having written the file again or touched it. Each face keeps a sum of its file's
bytes (`font_sum`, FNV-1a), a file of a name and size known whose time or identity
differ is summed through its view, and the same sum is the same face, which takes
the file's new time ("gfx: the font file ... is the face it was"); one face is made
at a time (`g_font_making`), so that two threads asking at once make one. A file the core cannot
reach by its path is read by the Java through a stream, and `Font.Builder(File)`
likewise: no direct buffer kept. The gfx natives' tests make faces of a file, the
same face again, another for the file changed, the first face for its bytes
written again with other times, none for no font (`test_font_files`).

A heap never gives the addresses of its segments back: what is freed in them is
decommitted and stays reserved, the heap's to use again for blocks it keeps there,
no one else's. A 32-bit program on this PC (the NT heap) that made 300 MB of blocks
of 1 KB to 200 KB and freed them all had 315 MB fewer addresses free after as
before, 336 MB more reserved; `HeapCompact` and `HeapOptimizeResources` only
decommit. On 0.1.0.843 the census at 23:47:01 counted 559 allocations of 1 MB
among "others" (302 before the WebView came, with the app's malloc 98 MB; 270 MB
then), and the fault's report three seconds later 556 MB reserved, 229 more, and
1355 committed, 208 fewer, with 20 MB fewer free: some 200 MB of blocks had been
freed meanwhile, their addresses still the heap's, and the next block that needed
a stretch of its own found none.

So the census says the heap's part apart: of the private memory reserved and not
committed, "the heap's N MB (of its M segments of 1 MB ...)" -- the allocations of
exactly 1 MB no owner the core knows has, which on the phone are the segment
heap's. And who makes the app's malloc's blocks, and of what sizes, is sampled
(`made_marked`): whenever a thread has asked for another 256 KB, the block that
crossed the mark is counted for the library that asked (as the no-room line names
it) and for its size's class, the segment heap's ways of keeping it -- to 16 KB,
to 128 KB, to 508 KB in a segment's pages, and larger ones each mapped alone. The
memory lines say it when 8 MB or more was made since the last ("java: memory: the
app's malloc: N MB made since the last line (sampled every 256 KB); by who asked:
libfoo.so through libc++_shared.so P%, ...; by size: to 16 KB P%, ..."), and
`mg_tests` checks it (`test_malloc_made`). The flag `malloc-map-from-<KB>` (16
to 4096; off by default, to compare on a phone) makes every block of the app's
malloc of that size or more a mapping of its own (`mapped_block`), given back
whole when it is freed, its addresses free again for anyone; what it costs is each
such block's size rounded up to 64 KB of addresses while it lives, and a system
call to make it and one to free it (`test_malloc_map_from`). Chromium's WebView never calls malloc
(`libwebviewchromium.so` imports none of the family: PartitionAlloc is its malloc,
in mappings of its own), so its memory is among the app's mappings, not here.

**Objects are collected** (`mg_dvm_gc.c`, the next section). Every object is
a zeroed allocation from the runtime's own heap (`mg_dvm_heap.c`). Allocation
goes through one function, `alloc_raw` in `mg_dvm_object.c`, which also asks
for a collection when enough has been made.

**An allocation takes the heap's lock and no other atomic operation.**
- Each thread counts what it has made itself (`made_objects`, `made_bytes`);
  `mg_dvm_get_stats` sums them under the runtime's lock. Before, five
  atomic additions per object kept global counts.
- A thread tells the collector what it made in pieces of at least 32 KB
  (`gc_unsaid`, `mg_dvm_gc_counted`), so a collection comes late by less
  than a piece per thread.
- A cell's index in its block is the offset times the cell size's
  reciprocal (`cell_index`), not a division. 32-bit ARM divides in a library
  routine, and this is done for every allocation and every object a
  collection marks.

Benchmark on x64 in ns a turn, the interpreter at the same place in both
builds: a small object 60.5 to 52.7; an `int[16]` 40.1 to 33.0;
`Integer.valueOf` 92.1 to 81.2; `StringBuilder` 955 to 897; `HashMap.get`
329 to 307; an exception made and caught 345 to 315.

### The collector (design, round 7; built in steps)

Why now: the frame meter's first lines from the phone. Apktool M's heap grew by
about 5 MB a second, 239 MB at the start and 1227 MB after three and a half
minutes. The process reached 1.6 GB, Direct2D's `CreateBitmap` failed with
E_OUTOFMEMORY, and the core aborted. Part of that growth was a layout loop
that is fixed now (`AbsListView`, above). But any app that animates or
scrolls allocates without end, and an app that runs long enough dies.

This replaces the plan under "Threads and memory" below in one respect. That
plan had native code exact (a table of local references per thread) and native
stacks not scanned. This one scans every stack conservatively and stops threads
where they are. The reason is the runtime's own C code. The natives of the
drivers, of `mg_dvm_art*.c` and of the JNI layer hold raw `mg_jobj *` in C
locals across calls that allocate:
`args[0].l = mg_dvm_new_string(a); args[1].l = mg_dvm_new_string(b);` is the
pattern, and there are hundreds of them. An exact table would need every one of
them found and annotated, and a missed one is a use-after-free. Scanning the C
stack finds them all without a line changed. It also covers guest JNI code that
keeps a local reference in a local, which is what local references are for.

**What it is.** A non-moving, stop-the-world mark and sweep.
- *Non-moving*: objects stay at their addresses. Every `jobject` is an address,
  `Get<Type>ArrayElements` and `GetPrimitiveArrayCritical` hand out the array's
  own storage, the identity hash is the address, and `Unsafe` works on offsets
  from it. (Since round 8 a compaction after the sweep moves what it can of
  the arenas least in use and pins the rest: "The compaction", below.)
- *Mark*: the world stopped, from the roots below, with an explicit mark stack.
  The mark stack is the collector's own, kept from one collection to the next
  and grown before a stop to as many entries as the heap has objects (half
  again as many ahead), where that can be had; so is the list of reference
  objects found while marking. Each was allocated at every collection and
  freed after: WhatsApp's 1.5 million objects wanted 6 MB in one piece while
  its process had no stretch of addresses that long, and every collection from
  then on was given up, dozens a second, until an `OutOfMemoryError` (HP Elite
  x3, 0.1.0.671). Where one cannot grow it stays as it was: the stack
  overflows into walks of the heap for marked objects (`heap_rescan_marked`,
  each pass until one marks nothing new), a reference with no room on the list
  keeps its referent that time, a finalizable object with no room to be queued
  is kept for a later collection; and before the first growth there are small
  ones in the collector's own data. A collection is now given up only when a
  thread cannot be stopped, and the log says which and why (or when a stop
  stands still: "the stop's watch", below). Once it holds
  enough (2048 objects), the mark is shared with helper
  threads of the collector's own, one fewer than the processors and three at
  the most: the stack becomes a pool they take chunks of into stacks of their
  own, a mark bit is set with an interlocked compare-and-swap so that each
  object is pushed once, and a thread with more than it needs gives half back
  when another has nothing. The helpers are made with their stacks before the
  first collection, so nothing is allocated while the world is stopped. Yandex
  Maps' mark took 325 ms for 770,000 objects on one thread. The flag
  `no-parallel-gc` keeps it on one.
- *Sweep*: after the world goes on, under the heap's lock. Objects allocated
  while it runs are born marked. The same helpers share it, a block at a
  time; and the threads are stopped and resumed by all of them at once, each
  taking the next thread of a list made first.
- *A round is the helpers' to join.* Whatever is shared (`run_round`: the
  stop, the roots, the mark, the written pages, the resume, the sweep) is
  claimed piece by piece, the collecting thread does it itself, each helper
  that has woken by then takes part, and the round ends when those that
  joined have returned: no helper is waited for to begin. They all were, and
  Messenger's first collection never ended (Lumia 950, 0.1.0.696): it made
  its helpers and at once stopped the app's threads in a round, one of them
  inside the shell's making of its Direct2D device; a thread Windows has just
  made runs nothing of its own before it has had the loader's lock and the
  process heap's, and a stopped thread held one. The collector's threads are
  now also waited for where they are made, before anything is stopped, until
  each runs its own code (`helpers_start`, 300 ms at the most; the log says
  when one has not come). "marked by N threads" is how many took part.
- No generations. Fragmentation is limited by size classes, and by the
  compaction ("The compaction", below).

**The heap.** It is no longer the C heap.
- *Small objects*, up to 2 KB, live in blocks of 64 KB, each of one size class
  (16, 24, 32, 48, 64, 96, 128, 192, 256, 384, 512, 768, 1024, 1536, 2048
  bytes). Blocks come from the host as aligned reservations. A block has a
  header with its class, a free list, and two bitmaps, "allocated" and "marked".
- *Large objects*, over 2 KB, are allocated one by one. They are kept in an
  array sorted by address, each with its mark bit.
- "Is this word inside an object, and which one" is answered by the address.
  The arena is found from a table indexed by the megabyte of the address:
  it starts in that megabyte or the preceding one. Below 4 GB the table is
  flat; higher addresses below 2^48 use 16 GB pages, allocated as arenas come
  and never freed. Readers need no lock. An arena outside those tables, or
  one whose table page could not be allocated, is searched under the lock
  (`g_arenas_unindexed`, `mg_dvm_heap.c`). The object is found by
  `(address - first) / size` and the "allocated" bit. A large object is found
  by binary search over its sorted array.
- Interior addresses count. A pointer to an array's elements keeps the array.
  This is the case for `u.arr.data` in a C local, or for what
  `GetByteArrayElements` returned to guest code.
- An empty block goes back to the host after a sweep when more than a few are
  empty.
- Blocks come sixteen at a time in arenas of 1 MB, each a reservation of the
  host's watched for writes (marking alongside the app, below). An arena that
  cannot be watched is had unwatched and every page of it counts as written at
  a second stop; the next one is watched again. (The first such arena took the
  watch from every arena for good: each second stop of WhatsApp's after it
  looked at every marked object of a heap of 400 MB, 1.4 to 1.6 s.) The
  warning says Windows' error.
- *Lowest first, and arenas given back.* A sweep makes the lists of blocks
  with room and of spare blocks from the highest block down, so that each
  hands out its lowest first: what lives gathers low and the arenas high up
  empty. After the sweep, the arenas left wholly empty past what the next
  budget wants (two budgets of spare blocks, and 8 MB more) are given back to
  the host whole, the highest first, their addresses too
  (`mg_dvm_heap_trim`). The heap kept the addresses of the most it ever had:
  WhatsApp's 565 MB of arenas for some 95 MB that lived, until its process
  could not get one more megabyte. The memory line says the arenas and how
  many have been given back.
- *Where an arena goes* (`arena_fitted`; `mg_mem_alloc_fit` in
  `host/mg_host_win32.c`). Windows hands out addresses from the bottom up, the
  lowest free range that holds an allocation, and once the bottom of a 32-bit
  process's space is full (the heap's segments, the threads' stacks, Direct3D's
  memory, the arenas) that is the largest free stretch, eaten from below.
  Facebook (0.1.0.878, HP Elite x3) went from 790 MB in its largest stretch to
  75 in two minutes of its feed, 182 arenas among what took it, while 256 MB lay
  free in 84 stretches of 1 to 16 MB higher up -- between the system's DLLs and
  in the DEX files' views where their code is left out -- where nothing of a
  megabyte went. So in a 32-bit process an arena goes at the bottom of the
  smallest free stretch of 1 MB or more that holds it, the largest left out,
  and where Windows puts it only when nothing smaller does. The host walks the
  space for those stretches (a few milliseconds) and keeps them, smallest
  first, each one shorter by what goes into it; one whose place was taken
  meanwhile is dropped, and the space is walked again when none of those known
  holds an arena, at most once a second (once in ten after a walk that found
  none). The memory line counts them ("the
  heap's blocks 182 MB in 182 arenas of 1 MB (150 of them in free stretches
  smaller than the largest)"). On a 64-bit host, and on POSIX, which does not
  walk its space, nothing changes; the flag `arenas-low` puts them where
  Windows does, to compare. `mg_tests` (`test_alloc_fit`) and the collector's
  tests (`test_gc_arenas_fit`) place them in a window of stretches of their own
  on Windows.

**Roots, and exact or conservative.**
- *Conservative*:
  - Every registered thread's C stack, from its stack pointer at the stop to
    the top recorded at registration (`mg_thread_stack_bounds`), and its
    registers at the stop. This covers the runtime's C code, the drivers, the
    JNI layer and guest native code alike. Large primitive arrays, of 64 KB
    or more, are the exception (`loose_keeps` in `mg_dvm_gc.c`). ART is exact:
    only a reference keeps an object. A loose word that only points into a
    big array is usually something a wait or native code left behind, and
    any such word keeps the whole array. What such a word keeps depends on
    what runs on the thread at the stop:
    - The runtime's own code (bytecode, compiled code, a JNI function, the
      collector, the drawing): kept, as before. That code may hold a pointer
      into the elements while it copies them.
    - Native code (a native method, an attached thread's own code), or a
      thread parked in `wait()`: a word at the array's start is a reference
      and keeps it. A word inside the array keeps it only when native code
      holds the elements (`Get<Type>ArrayElements`,
      `GetPrimitiveArrayCritical`: `mg_dvm_gc_pin`), when the array's address
      went out as a number (`MG_JOBJ_FIXED`: direct buffers, GL), or when it
      is one of the thread's local references (`jni_held`). The table of
      holds is read under its own lock, taken before each stop.
    - An attached thread waiting in one of the app's waits (`mg_gwait_as`:
      its pthread conditions, mutexes, semaphores, futexes) with nothing of
      Java's under way (`mg_dvm_thread.idle_native`). Even a word at the
      array's start keeps it only for those same reasons. Such a thread's
      code can use no object except through its references; on ART it holds
      its local references and nothing else.
    Smaller objects stay conservative. Two Spotify logs showed the problem:
    - 0.1.0.894: Rive's "Rive CmdServer" threads kept the int[] of their
      last `ImageDecoder.decodeToBitmap` in a register while they waited for
      the next command. The large objects grew to 251 MB.
    - 0.1.0.897: ExoPlayer's, OkHttp's and RxJava's threads, parked in their
      waits or blocked in a socket's read, kept 9.6 MB int[] by stale words on
      their C stacks: 209 MB, until a `new[]` of Rive's found no room.
    The natives test app's steps `attached-decodes` and `loose-words` check
    this.
  - Every thread's frame stack, the interpreter's registers, from its base to
    its `sp` (plus a margin of 64 words, `DVM_FRAME_MARGIN`). A register is
    untyped here: an int that looks like an address keeps an object a little
    longer. In exchange nothing has to know which register holds a reference
    at which pc, which would take a verifier. When a native thread's outermost
    call into Java returns (`invoke_here`), the margin's words are cleared.
    Otherwise its last call's objects would stay for as long as it waits.
  - Which thread's word first reached a large object (1 MB or more), where
    the word was, and where it points in the object is said in the log at
    most every 30 s. The line is `gc: large objects a word of a thread's
    stack or registers reached first: [I 9.6 MB by a word of "..." (thread
    N): its C stack, 64 bytes in, pointing 1296 bytes into it`. It also says
    how many loose words into large arrays were let go.
- *Exact*:
  - Inside objects. A class's reference slots are its fields of type `L` or
    `[`, its superclasses' included, as a slot list made at link time. An
    object array is all references. A string has none. `mg_jobj.fields`, the
    JNI layer's by-name fields of its stand-in classes, counts by its
    `is_object` flags.
  - Every linked class: its statics (typed by their fields), its `Class`
    object, its `init_error`. Classes are never unloaded.
  - The runtime's tables: interned strings (each DEX file's resolved string
    constants, `scache`, are interned ones, and not walked apart),
    reflection's `Method`/`Field` objects (kept for good,
    one per member), proxy classes' method arrays, the preallocated
    `OutOfMemoryError`.
  - Each thread's pending exception, `peer` (its `java.lang.Thread`) and
    `scratch`.
  - The JNI layer's global reference table (`g_refs` in `mg_jni.c`, which
    `NewGlobalRef` already keeps with counts) and its stand-in classes' statics.
  - C globals of the drivers and the runtime that hold objects: the Java
    driver's clipboard, `g_dvm.app_loader`, and what an audit of every
    `mg_jobj *` in a static or a C struct finds. They are registered with
    `mg_dvm_add_root(mg_jobj **)`, and the audit's list goes into this section.
- *Weak global references* (`NewWeakGlobalRef`) are strong for now. A weak
  handle here is the object's address. If the object were freed and its
  address reused, `IsSameObject(weak, NULL)` would say "alive" for an unrelated
  object. Clearing them properly needs indirect handles, which is later work
  with its own commit.
- *Not covered*: a `jobject` that native code keeps in its own heap or globals
  without `NewGlobalRef`. That is invalid JNI, and on Android such a reference
  stops working at the native method's return. `jclass` values cached so do
  survive, because classes are never freed.

**How threads are stopped.** Asynchronously, with no safepoints.
- `mg_thread_suspend` and `mg_thread_resume` (host layer) stop a thread
  wherever it is and read its registers. On Windows: `SuspendThread`, then
  `GetThreadContext`. `SuspendThread` only asks, and `GetThreadContext` is the
  documented way to wait until the thread has stopped. The context is only
  read; `SetThreadContext` is never called. Elsewhere: a signal of the host's
  own whose handler saves the registers, says so (a semaphore) and waits in
  `sigsuspend` for the resume signal. `mg_thread_resume` returns only once the
  handler has left its wait, so the next suspension cannot find it still
  there (the first version deadlocked on exactly that).
- *A thread waiting in wait() is held, not stopped* (`mg_dvm_thread.parked`,
  `park_wait` in mg_dvm_object.c), as ART leaves a suspended thread alone.
  `Object.wait`, `LockSupport.park` and `Thread.sleep` all wait there; before
  its wait the thread puts its callee-saved registers in its record (`setjmp`,
  never jumped to) and where its stack is, and marks itself parked (1). A stop
  takes a parked thread from 1 to 2 (`mg_dvm_park_hold`) and scans those
  registers and its stack from there, with no `SuspendThread` and no wake-up;
  the thread, leaving its wait, takes itself from 1 to 0, and while a stop holds
  it waits at a gate with the monitor's lock let go, until every path that lets
  stopped threads go lets it go too (`mg_dvm_park_release`). The collection's
  line says how many of the threads stopped were held so. Before, Spotify's 215
  threads, most of them idle pool threads, were each stopped by Windows at both
  stops of every collection: 21 to 46 ms of each 26 to 51 ms pause (the HP Elite
  x3, 0.1.0.886).
- *A thread asked to stop is lifted until it has* (`stop_lift` in
  mg_host_win32.c): `SuspendThread` is done by the thread itself when it next
  gets a core, and an app's thread below normal on a busy phone waited for one
  -- 80 ms to stop 12 of Spotify's threads, 456 ms to stop 79, 1.6 s once
  (0.1.0.889). Between the ask and the stop it runs at
  `THREAD_PRIORITY_HIGHEST` (nothing of its own: only the kernel's stop), and is
  put back to its own level (`prio_apply`) while it is stopped.
- *ARM state.* Real libraries have hundreds of ARM-mode functions (MX
  Player's `libmxvp.so`: 358). If a thread stopped in one came back in Thumb
  state, the collector would crash apps at random. The core's tests have a
  case for it (`test_suspend_arm`, which the phone's Self-test runs). A
  thread counts in a hand-written ARM-mode loop (`mg_stub_arm_count`), each
  turn depending on the one before. It is stopped and resumed three
  thousand times with its registers read in between, and must go on
  counting, return when told, and its registers must say ARM state.
  - Under qemu: 3000 stops, 2996 of them in the loop, all 2996 in ARM state;
    the count reached 31 million.
  - On the phone (the Self-test of 0.1.0.138): 3000 stops, all 3000 of them
    in the loop, all in ARM state and none in Thumb state; the count reached
    354819. `SuspendThread`, `GetThreadContext` and `ResumeThread` keep a
    thread in ARM state there, as the device probe had shown for ordinary
    interrupts ("ARM mode" in ARCHITECTURE.md).
  - The same Self-test ran the collector's census and a collection on the
    phone, and both passed: 15712 of 21520 objects reachable, 2 threads
    stopped, 0.3 ms to stop and 7.5 ms to mark. The collection freed 7409
    objects (1053 KB) in 6.9 ms. Apps on the phone have not yet been seen
    collecting.
- *Which stack is scanned*: from the stopped stack pointer to the thread's
  real stack base, `mg_thread_stack_bounds`, recorded at registration
  (`GetCurrentThreadStackLimits` on Windows, `pthread_getattr_np` on Linux).
  Not "the top where it registered": a thread registered deep in a call may
  later run Java from shallower frames.
- The collector does this, in this order:
  1. It takes the runtime's locks: `mg_dvm_lock`, the heap's lock, the JNI
     references' lock and the interned strings' lock.
  2. It suspends every other registered thread and reads its stack pointer and
     registers.
  3. It marks.
  4. It processes references (below).
  5. It resumes the threads.
  6. It releases the locks.
  7. It sweeps.
- Because the locks are taken first, no stopped thread holds one of them.
- Between the stop and the resume the collector allocates nothing, frees
  nothing and logs nothing. A stopped thread may hold the C library's heap
  lock or the log's. Nor does it format a number or read a thread's name
  there (the line of the threads that made the most is put together after
  the resume: the C library's first formatted print on a thread allocates),
  make a thread, or touch a thread-local variable for the first time (the
  desktop builds' are emulated and allocated at first use). The lock of the
  list of objects with fields by name is one of the collection's own, taken
  before the stop with the others.
- *The stop's watch.* For a lock nobody knew of: a thread of the collector's
  looks every 250 ms while threads are stopped whether the stop moves (a
  thread stopped, a step begun, a reference looked at by any marking thread),
  and after 5 s of nothing it lets the stopped threads go itself. The
  collecting thread, when it comes back, reads nothing more of them, frees
  nothing, clears no reference, and the log says "gc: ...: not collected:
  nothing moved for N ms with the threads stopped (the step): they were let
  go". The next collection that allocations ask for comes a second later at
  the soonest (twice as long after each further one given up in a row, a
  minute at the most); one the app asks for, or one before an
  `OutOfMemoryError`, at once. From where the references are cleared the
  stop is no longer given up.
- A thread is registered by `mg_dvm_self` (it already is), with its `mg_thread`
  and its stack's top. It is unregistered when it ends: the end of a Java
  thread, `DetachCurrentThread`, and the bionic layer's thread exit for guest
  threads that attached. A thread that cannot be suspended because it is gone
  is dropped from the list.
- A thread suspended in the middle of anything is fine for a non-moving,
  non-incremental collector. A reference being moved is in a register or still
  in its old place, and both are scanned. An object just allocated is in a
  register or a local. The heap's lock means no thread is halfway through the
  allocator's lists.
- Threads that never touch the runtime are not stopped: the shell's UI thread,
  audio threads, the host's drawing threads.

**When it runs.**
- When an allocation finds that more than the budget has been allocated since
  the last collection. The budget is the larger of 8 MB and half of what
  survived the last one (three quarters before: Play Store with Google Play
  services had 350 MB of heap at each collection for 200 MB that lived). The
  bytes of bitmaps made since then count too
  (`mg_java_gfx_stats`), since that memory is freed only through the objects.
- `System.gc()` and `Runtime.gc()`. Where collections mark alongside the app,
  so does this one, of its own and begun after the call, the caller waiting
  for its end (as ART's explicit collection is concurrent): it stopped the
  app throughout before, and Play Store's stood still 660 ms on a Lumia 930,
  502 of them marking 48,704 classes, 52,388 strings and what they hold
  (0.1.0.758). A thread that holds the runtime's lock, or a process short of
  addresses, still has one that stops the app.
- Before an `OutOfMemoryError`. If an allocation would pass the heap's limit,
  a collection runs that also clears soft references, and only if that is not
  enough is `OutOfMemoryError` thrown. The limit is 512 MB, or half of
  `mg_mem_limit`, whichever is smaller.
- The collection runs on the allocating thread, before it takes the heap's
  lock. Its pause and the result are one line in the log ("gc: 41 ms, 212 MB
  live of 260, 48 MB freed, 3 threads stopped"), and the frame meter's line
  gets the time spent collecting.
- *Alongside the app.* Where the heap's arenas are watched for writes, or
  reference barriers are available, a collection due to allocation marks
  alongside the app (`collect_alongside`):
  two short stops, the marking between them by the collector's thread and its
  helpers at the lowest priority while the app runs, what the app makes
  meanwhile made marked and kept. Its budget comes from what it *traced*: what
  the heap holds after its sweep less what was made while it marked
  (`mg_dvm_heap_black_made`), which counts toward the next collection instead
  -- it is mostly the next one's garbage. A thread that has made two budgets
  since the last collection (the app's main thread three; one budget, two for
  the main thread, where the machine's memory is pressed) waits for the
  collection under way; at a budget and a half, or with any thread waiting,
  the collection is behind and its markers take their usual priority until it
  ends, and the next one starts so (`hurry`): raised by the thread that finds
  it behind, at once, since a marker of the lowest priority that the app's
  threads keep from running would not get to raising its own. The heap then
  holds at most what lives and two budgets, about twice what lives. Before,
  the budget was half of everything the heap held after the sweep, what was
  made while it marked included, and threads waited only at three budgets:
  WhatsApp's collections marked at the lowest priority for 4 to 16 s on the HP
  Elite x3 while its threads, Google Play services' among them, made 100 to
  320 MB, each took that for living, and its heap grew to 565 MB of blocks for
  some 95 MB that lived, in 90 s (0.1.0.671). The collection's line says what
  it traced, what the heap holds and what was made while it marked, the
  budget, the arenas and how many were given back, the mark stack's most, and
  when it was behind.
- *What a stop is timed from.* A stop's time starts once the collection has
  the runtime's locks; the wait for them is said apart ("the runtime's locks
  waited for N before"), since the app's threads run meanwhile but for one
  that asks for a lock (a thread linking classes holds the runtime's). The
  first stop of a collection alongside the app counted the wait in "to
  stop" before, and the longest stops of the users' 0.1.0.758 logs were all
  there -- Viber's 588 ms ("to stop 582.8", 6,959 page faults meanwhile), 270
  to 450 ms in four apps on a Lumia 930 -- so the next logs say whether the
  locks or stopping the threads took it. And the time Windows kept the app
  suspended during a stop (from the shell's `megler_settle_databases` to its
  `megler_resume_databases`) is said apart and not counted: one of X's second
  stops said 303,752 ms, the app minimized and frozen all but 150 of them.
  While the threads are stopped and being stopped, the collector's threads
  run above normal (`marker_priority`, by `g_window`): at normal, the app's
  threads above normal not stopped yet, and its native ones, kept them from
  the cores, and Facebook's collections took 10 to 50 ms "to stop" its
  threads while its feed was flung (the HP Elite x3, 0.1.0.877).
- *What the stops do, and what they leave to the app's time.* Facebook's
  collections on the HP Elite x3 (package 881, 160 to 190 MB that lived,
  16,000 classes, 107,000 interned strings) stopped it twice every 2 to 5 s:
  20 to 40 ms at the first, 15 to 30 of them reading the classes' statics
  and the interned strings; 40 to 110 ms at the second, 12 to 80 of them the
  marked objects on the 1,000 to 21,000 pages written while it marked, 7 to
  20 the references. Now, as ART's concurrent collectors do:
  - the classes and the interned strings are read after the first stop, the
    app running (`roots_alongside`): the second stop reads every class's
    statics again anyway, and the interned strings' table is held as the
    first stop found it (`mg_dvm_interned_hold`: grown meanwhile, the old
    table is freed only after it was read; nothing is ever taken out of it),
    a string put in since marked as it is put. Classes are put at the head
    of their bucket with an interlocked exchange, so that the walk needs no
    lock. The flag `gc-roots-at-stop` reads them at the first stop again;
  - the written pages are looked at before the second stop, the app running
    ("precleaning", `preclean_pass`): their watch started again as they are
    listed (`mg_dvm_heap_written_reset`), every processor's stores under way
    finished (`mg_mem_flush_writes`, Windows' `FlushProcessWriteBuffers`),
    and their marked objects followed by the collector's threads; up to four
    passes, while each leaves fewer than half the pages of the one before and
    more than 256. The second stop then looks at the pages written since the
    last pass. The marked objects of a page are listed under the heap's lock
    (`mg_dvm_heap_marked_on_page`), so that an object being made then reads as
    zeros or as written (its cell zeroed under that lock), never as what its
    cell held before; its page is written after its watch started again and
    is looked at again. Where the host cannot finish the stores, nothing is
    precleaned;
  - the references found while marking whose referent is marked by then, or
    which have none, are taken off the list before the second stop
    (`references_ahead`): a mark stays until the sweep, so nothing is to be
    decided about them there.
  The flag `no-gc-preclean` leaves the last two to the second stop again.
  Each collection's line says the classes and strings' time alongside, the
  pages looked at again and in how many passes, and the references decided
  ahead. `test_gc_stops_heap` measures both ways
  (`mg_dvm_gc_set_stop_ways`): three threads move int arrays about rows of a
  200 MB heap (`MEGLER_GC_STOPS_MB`; in a 32-bit process only when that is
  set: what it leaves of qemu-arm's addresses spreads the later tests'
  mappings at random addresses), put new ones in, make garbage, weak
  references and interned strings beside 120,000 interned already, while
  collections mark alongside them; every array still held and every weak
  reference's referent must read as written, and every string interned must
  be the table's. Its threads keep an app's pace (some 10 MB a second each,
  a row moved every eighth turn): unpaced, they wrote every page of the rows
  every few milliseconds, faster than any collector looks at pages, where
  the phone's looks at them some fifty times faster than Facebook writes
  them. On the PC (`tools/build-tests.sh win`, on libcore, 200 MB, five
  collections each way): the first stop 1.8 ms before, 0.1 now; the second
  5.6 and 3.2 -- the pages it looked at 705 and 95 (899 looked at before it
  in two passes, 5.8 ms), the references 3.1 ms and 0.9 (22,700 decided
  ahead each time). Under
  qemu-arm, on libcore, with `MEGLER_GC_STOPS_MB=200`: the first stop 8.9 ms
  before (7.9 of it the classes and strings), 0.8 now; the references at the
  second 11.4 ms and 6.6 (21,000 decided ahead each time). Nothing is watched
  there, every page is the second stop's either way (88 and 95 ms), and the
  precleaning is the PC's and the phone's alone. What it all makes of the
  phone's stops, the next Facebook log says.
- *The process's addresses* (a 32-bit host's 2 GB): after each collection's
  sweep, at most once a second, the free addresses are counted
  (`mg_host_address_space`). The budget stays within a quarter of them beyond
  192 MB. With fewer than 128 MB free a collection due to allocation (or
  System.gc) stopped the app while it marked, so that nothing made meanwhile
  was kept; Subway Surfers' game threads, which allocated nothing, stood
  still 170 to 280 ms every second with the rest (0.1.0.887). Now it marks
  alongside as ever, and, as ART's allocating threads wait at the heap's
  limit, every thread that makes anything after the budget it was asked at
  waits for it (the main thread too), its markers not giving way to the app
  (`test_gc_alongside_short_of_addresses`).
  `mg_dvm_gc_set_address_probe` stands in for them in the tests.
- `test_gc_heap_near_live` (`core/tests/mg_dvm_tests_gc.c`, and
  `MG_DVM_TESTS_ONLY=gc` with `mg_tests --dvm-only` runs the collector's tests
  alone): four threads make 480 MB of garbage, small arrays and some over 2 KB,
  and now and then replace an array of a live set of 130,000 that one root
  holds, while collections mark alongside them; the heap's blocks are sampled
  every 10 ms. Twice: as the host's scheduler has it, and with the markers
  starved as a phone's busy cores starve a thread of the lowest priority
  (`mg_dvm_gc_set_marker_pace`: 32 objects followed, then a millisecond
  asleep, while a marker's priority is the lowest -- under qemu and on the PC
  every marker has a core of its own, and its priority costs it nothing). The
  blocks must stay within three times what lives (and 24 MB), what is in use
  within two and a half, and once the live set is let go the empty arenas go
  back. The run is a thread of its own, which ends before the live set is let
  go: a word of it left on the test's stack kept all of it. Under qemu-arm,
  the collector's tests alone, with the markers starved: before, 4
  collections in 15.2 s and the blocks at most 218 MB for 35 MB that lived
  (6.3 times), in use 332 MB, the arenas' addresses 218 MB and never fewer;
  after, 30 collections in 2.7 s, the blocks at most 45 MB for 30.5 MB (1.5
  times), in use 64 MB, the arenas' addresses 45 MB, and 26 MB once the live
  set is let go. As the scheduler has it, the blocks at most 50 MB before and
  41 MB after.

**References, finalizers, queues.** libcore's `java.lang.ref.Reference` has a
`referent` that ART treats specially, and so will this collector.
- While marking, an object of a subclass of `Reference` has its `referent`
  slot skipped and goes on a list -- but a `SoftReference` in a collection
  that keeps soft ones (every one but the collection before an
  `OutOfMemoryError`, and so every one alongside the app) has its referent
  followed as a strong reference's is: alongside the app rather than at the
  second stop, and with the soft references that referent reaches kept too
  (followed after marking, those were found too late and cleared as weak
  ones).
- After marking:
  - `WeakReference`: the referent is cleared if it is unmarked.
  - `SoftReference`: the same, but only in a collection that clears soft
    references (before an `OutOfMemoryError`). A collection alongside the app
    retains soft referents and follows them during marking (`G.soft_kept`),
    rather than leaving their marking to the second stop.
  - `PhantomReference`, `sun.misc.Cleaner` among them: cleared and enqueued
    when the referent is unmarked. `NativeAllocationRegistry` frees native
    memory through `Cleaner`.
- A cleared reference with a queue goes on a pending list linked through
  `pendingNext`. Nothing runs Java on the collecting thread, which may be deep
  in C code holding locks. The list is handed to a reference thread of the
  runtime's own, a Java thread made at start, which calls
  `ReferenceQueue.enqueuePending(list)`. That is libcore's own method, the one
  the ReferenceQueueDaemon calls; it runs `Cleaner.clean()` for cleaners and
  enqueues the rest.
- *Finalizers.* An object whose class overrides `finalize()` with a body
  (ART's "finalizable") is recorded at allocation in a C list, not through
  libcore's `FinalizerReference`. After marking, every unmarked finalizable
  object is marked again with everything it reaches (resurrected), taken off
  the list, and queued. The same runtime thread calls `finalize()` on each,
  catching what it throws. The next collection frees the object if nothing
  revived it. `Runtime.runFinalization()` waits until the queue is empty.
- libcore's `Daemons` are not started. FinalizerWatchdogDaemon would end the
  app if a finalizer took ten seconds, which is a policy for later.

**Bitmaps' native memory.** The framework's `Bitmap` has a `finalize()` that
calls `recycle()`, which frees the `megler.Gfx` handle (`Gfx.bmFree`). So with
finalizers, a bitmap nobody holds frees its pixels at the collection after
next. Bitmap bytes made count toward the next collection's budget, as said, so
an app that makes bitmaps and drops them collects before Direct2D runs out.

**The sweep frees what an object owns besides itself**: its monitor, a string's
cached UTF-8, the `fields` array of a stand-in object.

**How it will be tested.**
- *The core's tests* (both hosts):
  - allocate and drop in a loop with a small heap limit, so that the limit is
    passed many times over and the live size stays put;
  - a root held only by a C local of a native, across a collection;
  - a reference held only in an interpreter register;
  - an interior pointer into an array;
  - statics and global references;
  - weak, soft and phantom references with queues;
  - a finalizer that resurrects its object;
  - four threads allocating and checking trees of objects while collections
    happen.
  - A debug switch (`MG_DVM_GC_POISON`) fills freed objects with a pattern and
    keeps their memory out of reuse, so that a use after free shows as the
    pattern.
- *A test app `gc`* under qemu: an Activity that allocates for minutes with a
  bounded heap, checks its own data, uses `WeakReference`, `SoftReference` and
  `ReferenceQueue` and finalizers, and runs threads that allocate at once.
- *The `natives` app*: a JNI method that makes objects (`NewStringUTF`,
  `NewObjectArray`), calls `System.gc()` through JNI, and checks them;
  a global reference that survives.
- *Apktool M under qemu with the frame meter*, for minutes: the heap must stay
  flat.

**Order of the work.** Each step is a commit that builds and passes.
1. The heap: blocks, size classes and large objects in place of the C heap,
   with nothing freed yet. (Done: `mg_dvm_heap.c`, with `test_gc` checking
   that an address inside an object, an array's elements included, is found
   to be that object's, small or large, and that a stack address is not.)
2. Registration and suspension of threads, and the conservative scan. Then a
   collection that only marks and reports what it would free, run by the
   tests. (Done: `mg_dvm_gc.c`'s census, with the roots as listed above. A
   thread is registered with its `mg_thread` and its stack's limits, and a
   host hook (`mg_thread_set_end_hook`) takes it out of the list when it
   ends; its frame stack is freed then. `test_gc` holds objects through each
   kind of root and checks that each is found: a C local of another thread
   that is stopped, a registered C root, a chain through an object array, an
   interior pointer. It also checks that 100 arrays nothing holds are not
   found. On libcore under qemu: 94,142 objects, 16,204 reachable (1.5 MB), 9
   found first by a conservative root; 8.6 ms to mark.)
3. The audit of C roots, the sweep, the trigger and `System.gc()`. (Done.
   The sweep frees the cells and large objects nothing reached, and what
   they own besides themselves: the monitor, a string's UTF-8, the JNI
   fields. An empty block becomes a spare for any class. Past the first 128
   spare blocks (8 MB), a spare block's memory after its first page, which
   holds its header, goes back to the host, and is committed again, zero,
   when the block gets a class: the heap's arenas no longer stay committed at
   the most the heap ever had.
   - `alloc_raw` collects when the bytes made since the last collection pass
     the budget: the larger of 8 MB and half of what lived after the last
     one. Native memory registered since counts too
     (`VMRuntime.registerNativeAllocation`, and every bitmap's pixels from
     `mg_java_gfx.c`). It collects once more before an allocation fails.
   - `Runtime.gc()` collects.
   - Each collection is a line in the log: reason, pause split into stop,
     mark and sweep, freed, live, threads stopped, and what only the
     conservative scans found.
   - The frame meter has "collecting N ms in M collections".
   - The audit of C roots found the Java driver's clipboard (registered) and
     the tables the collector reads itself; Unity's and NativeActivity's
     stand-ins run without the runtime.
   - Marking reads nothing of a reference until the heap has said it is an
     object's start in use (`mg_dvm_heap_set_mark`). The first runs found
     why: a JNI stand-in's static held the number 0x6B in an object-typed
     field.
   - All the tests run with collections on and poisoned (1 MB budget in the
     runtime's tests, 2 MB under the test apps): freed memory is 0xDB and
     never reused. Every test still passes. The libcore run alone collected
     about a hundred times, 10 to 14 ms each under qemu for 20,000 live
     objects.)
4. References and the reference thread.
5. Finalizers, and bitmaps with them.
   (4 and 5 done together.)
   - A class is known at its first instance as a `java.lang.ref` kind (soft,
     weak or phantom) and as finalizable: a `finalize()` other than
     `Object`'s that does more than return, as ART has it
     (`mg_dvm_gc_class_ready`).
   - While marking, a reference's `referent` is not followed: the reference
     is noted unless it already waits to be enqueued (`pendingNext` set). A
     soft one's is followed, as a strong one's, unless the collection is the
     one before an `OutOfMemoryError`.
   - After the strong marking, in Java's order:
     1. soft referents are kept (followed with the marking), unless the
        collection is the one before an `OutOfMemoryError`;
     2. weak (and cleared soft) references whose referent nothing reached
        are cleared, and those with a queue join a ring through `pendingNext`;
     3. finalizable objects nothing reached are taken off their list and
        kept, with what they reach, for their `finalize()`;
     4. phantom references whose referent is still not reached are cleared
        and enqueued.
   - The reference thread is a thread of the runtime's own, attached as a
     daemon and started at the first collection with work for it. It hands
     the ring to libcore's `ReferenceQueue.enqueuePending`, which runs a
     `Cleaner` and enqueues the rest. It calls each `finalize()`, catching
     what it throws. An object waiting for it is a root; after its
     `finalize()` the next collection frees it unless it came back, and
     `finalize()` is never called twice.
   - `VMRuntime.runFinalization` is Java in libcore and waits on
     `FinalizerReference`'s list for the FinalizerDaemon. That list is
     filled by Android's runtime, not this one. The method is made a native
     one before `VMRuntime` is first used, and it waits for the reference
     thread (`System.runFinalization()` threw "AssertionError: newly-created
     live Sentinel not on list!" before).
   - A bitmap nobody holds has its pixels freed through `Bitmap.finalize()`.
6. The `gc` app and the stress tests. (Done.)
   - `core/tests/app/gc`, run by `mg_tests --java gc` under the collector's
     poison, has eight steps, all passing under qemu:
     - weak: 100 cleared, 100 enqueued;
     - soft: kept;
     - phantom: 100 enqueued;
     - finalize: 100 finalized;
     - resurrect: brought back once and finalized once;
     - churn: 62 MB made through a window of a thousand arrays, each checked
       when it leaves;
     - threads: four threads building and checking trees and strings, 48
       rounds right;
     - bitmaps: 40 dropped, and 1 bitmap left at the end.
   - Afterwards 44 collections had taken 483 ms in all, and 3 MB was live.
   - The `natives` app's `gc-held` step: a native method holds a string and
     an array of strings in local references, and a string in a global
     reference made in an earlier call. It makes 2000 dropped byte arrays,
     calls `System.gc()` through JNI, and reads everything back unchanged,
     twice.
   - Apktool M under qemu with the collector and no poison: 49 MB of heap
     after its start (240 MB before), 43 MB after its licence, scrolling and
     waiting, 30 MB live after each collection; a collection of 200,000
     objects takes 60 to 100 ms there (mark nearly all of it).

### The compaction (round 8)

Why: nothing moved, so an arena that kept a few objects stayed, and a heap
that had held much kept its arenas. X on a 32-bit phone had 152 MB of arenas
for 107 MB that lived, in a process whose 2 GB of addresses the WebView needs
as well, and the "gc:" lines said "0 given back" app after app. In the
collector's own test (`test_gc_heap_near_live`), once the live set was let
go, a row of it that a stray word kept had its arrays in every arena, and not
one arena was given back ("5.5 MB live (5.3 before it), the arenas' addresses
47 MB, 0 more given back", qemu-arm, twice on 2026-11-29). (That word was a
thread of the test's that had said it was done and had not yet ended, still
stopped and scanned: the test now joins its threads first.)

**What it is** (`compact_after` in `mg_dvm_gc.c`, the heap's half at the end
of `mg_dvm_heap.c`). A mostly-copying step, as Bartlett's collector moves:
exact references are rewritten, and whatever something holds where a
reference cannot be rewritten stays where it is, its block pinned. It runs
after a collection's sweep, at a stop of its own (a third one after a
collection alongside the app), with the runtime's locks held:
1. *The plan*, the world going on: the arenas less than a share of their
   bytes in use, the least first, as many as the other arenas and their spare
   blocks have room for what they hold, class by class. Their blocks come off
   the lists; the spare blocks the copies will need are committed now. And the
   collector's table of identity hashes is grown to have room for every object
   of theirs whose hash was asked for. Nothing of this is done with the world
   stopped, which allocates nothing.
2. *The stop*: every thread of the runtime's stopped, as for a collection.
3. *The pins* (below): a block of the arenas chosen that holds an object
   something keeps where no reference is rewritten stays whole.
4. *The moves*: every object of the other blocks copied into a cell of the
   same size of the arenas not chosen, lowest first; the copy's pointers into
   itself (an array's elements, a string's characters) moved with it; the old
   cell's first word the new address and its mark bit set -- the marks are
   clear from a sweep until the next marking, and nothing is handed out of an
   arena being emptied. From here the stop is not given up.
5. *The references*: every object in use walked, a block at a time, shared
   among the collector's threads (the copies too, and the large objects): its
   reference slots (a reference's referent among them), an object array's
   elements, the JNI layer's fields by name; then the classes' statics, a part
   of the class table at a time, the collector's own lists (finalizable
   objects, those waiting for `finalize()`, the references waiting for the
   reference thread, the objects with fields by name) and each thread's
   answers (its pending exception, its last JNI local answers). A reference
   into an arena being emptied whose cell has its mark set takes the new
   address.
6. The threads go on; the old cells are freed (under the poison, filled with
   0xDB and never handed out again), the blocks left empty become spare ones,
   and `mg_dvm_heap_trim` gives back whole arenas past what the next budget
   wants, as after a sweep.

**Roots, and what is pinned.** What the collector reads, and whether it can
rewrite it:
- *Interpreter frames*: words of the frame stack, scanned conservatively (a
  register is untyped) -- pinned. So is the frame's `sync`.
- *Compiled code's frames and registers*: compiled code keeps the Dalvik
  registers in the same frames and its values in machine registers, both
  scanned conservatively -- pinned. The JIT puts no object's address in its
  code but a string constant's (`const-string`), and interned strings are
  fixed (below); its inline caches hold methods and classes, C memory.
- *C stacks and registers* of the runtime's threads, the stacks they went on
  from: conservative -- pinned. That covers the runtime's own C code, the
  drivers, and native code's local references while they are in its locals.
- *Native code's local references*: on ART a handle the collector rewrites,
  here the object's address, which native code may keep in its own memory
  until its method returns. Every object JNI hands a thread's native code --
  an answer, a new object -- is remembered for the thread (the last 1024,
  `mg_dvm_thread.jni_held`; twice what ART lets a frame hold) and pinned; a
  native method's go when it returns, and `DeleteLocalRef` forgets the newest
  of an object. A native method's own arguments are in the frames of the call
  that made it.
- *JNI global and weak global references*: the object's address, which native
  code keeps itself -- pinned (the JNI layer's table, `mg_jni_gc_roots`). So
  are reflected methods, the stand-in classes' statics, the slots C registered
  (`mg_dvm_add_root`), the hooks', the proxies', and the class loaders the
  runtime keeps in C (`mg_dvm_object_roots`, `mg_dvm_loader_roots`).
- *Thread fields*: the pending exception, the `Thread`, the monitor a thread
  waits to enter, the object it waits on, its native call's receiver, its
  scratch word -- pinned.
- *`Get<Type>ArrayElements`, `GetPrimitiveArrayCritical`, `GetStringChars`,
  `GetStringCritical`*: the object's own storage, which native code may keep
  until it calls Release -- pinned while held (`mg_dvm_gc_pin`, a count by
  address, taken at Get and given back at Release; `JNI_COMMIT` keeps it).
  ART copies a movable array for `Get<Type>ArrayElements` and pins it for the
  critical ones; native code is written for either. `GetStringUTFChars` is a
  copy of C's. If the table of holds cannot grow, nothing is moved from then
  on.
- *Direct buffers*: `NewDirectByteBuffer`'s memory is native code's.
  `ByteBuffer.allocateDirect`'s is an array from
  `VMRuntime.newNonMovableArray`, whose address `VMRuntime.addressOf` hands
  to Java as a number: both fix the array (`MG_JOBJ_FIXED`), as does the GL
  driver for a heap buffer's array it hands GL as a pointer
  (`glVertexAttribPointer` keeps it until a draw).
- *The framework's native side* (`core/src/drivers/mg_java*.c`): the objects
  its C structures keep are registered roots (pinned); every other use of an
  array's elements is within the call, or copied. A `Thread` that
  `Thread.start` hands the new thread in C memory before that thread is one of
  the runtime's is fixed by its class (`mg_dvm_class.gc_fixed`).
- *By kind*: a `Class` object, an object with C state of its own (`native`) or
  with fields by name, and an object a stopped thread is still making
  (`fixed_why`).
- *The fixed space.* What never moves and is known to as it is made is made
  apart, in arenas of its own (`mg_dvm_heap_alloc_fixed`): string constants
  (`const-string`, interned and in the JIT's code), `Class` objects, and the
  objects of the classes that never move (`mg_dvm_class.gc_fixed`: `Thread`,
  reflection's members, class loaders). Those arenas are never chosen and
  never given back. Made among the others, a string constant or a `Class`
  object, made whenever code first asks for one, kept an arena from being
  emptied wherever it was: the data app's compactions found 36 to 48 blocks
  of the arenas they chose fixed so. An arena that still keeps an object that
  never moves (one `String.intern` fixed, an array whose address went out) is
  passed over by the plan where it pays.
- *Monitors*: an object's monitor is C memory its header points to, and it
  moves with the header. A thread that holds one holds the object in its
  frames; one waiting to enter it or in `wait()` is a thread field: both
  pinned.
- *Weak references*: a `Reference`'s referent is an ordinary slot, rewritten;
  the collector's lists of references are rewritten. JNI weak globals are
  pinned, as strong as before.
- *Exact and rewritten*: other objects' fields and elements, the classes'
  statics and initialisation errors, the collector's lists.

**Identity hashes.** The hash is the address's
(`mg_dvm_identity_hash`). The first time an object's hash is asked for, a flag
of it says so (`MG_JOBJ_HASHED`, in what was padding of `mg_jobj`, set with an
interlocked OR on the word it shares with three fields that never change).
When the compaction moves such an object, the hash of its old address is kept
in a table of the collector's under the new one, and the object is flagged
`MG_JOBJ_HASH_KEPT`: its hash is read from the table from then on, under the
table's lock, and moved with it if it moves again; the sweep takes the entry
out when the object goes. A thread in the middle of asking holds the object,
which is then pinned. An object the table has no room for when it would move
stays (the room is had before the stop, so that does not happen).

**What is left.** A native method that keeps more than 1024 local references
at once, which ART refuses at 512, has its oldest unpinned. Native code that
keeps an object's address with no reference at all (no global reference, past
its method's return) is wrong on Android too, where the object moves. A
derived pointer that compiled code or C keeps past an object's end, with
nothing pointing into it, would not pin it (nothing is known to). And an
object's place is not chosen by age: what lives long is moved again when its
arena is chosen again.

**When it runs** (`mg_dvm_gc_set_compact`, `MEGLER_GC_COMPACT`, the flags
`compact-gc` and `no-compact-gc`).
- 0: never. 3, the default: as 1, but only short of addresses -- a 32-bit
  process with under 256 MB of them free, where an arena given back is what
  the next allocation of anyone's needs; elsewhere the phones' numbers are to
  say first (the flag `compact-gc` turns 1 on for an app, `no-compact-gc` 0).
- 1, where it pays: the arenas hold at least 4 MB more than their objects
  take, four or more of them are less than half in use, and the last
  compaction was 10 s ago or more and twenty times its stop; the arenas of one
  stop hold 32 MB at the most, and an arena that keeps an object that never
  moves (fixed, or pinned by its kind) is passed over: it would not be emptied.
  (The data app under qemu compacted three times so before, a few hundred
  objects each, 36 to 48 blocks of the arenas chosen fixed, nothing given back,
  8 to 37 ms each.) Short of addresses: one such arena is enough, three
  quarters in use, every 2 s.
- 2: after every collection, every arena below 95% in use (the tests).
- The runtime's tests and the test apps run with 2 and the poison, so that a
  reference the compaction did not rewrite, or an object it moved that
  something held where nothing is rewritten, reads 0xDB.
- The line: "gc: compacted after the collection (...): moved N objects (M MB)
  out of B blocks of A arenas below P% in use (and E empty ones); stayed K
  blocks (the stacks .., the runtime's roots .., native code's holds ..,
  fixed .., their kind .., being made ..), .. objects for want of room for
  their hashes; H identity hashes kept for moved objects; stopped T ms (to stop
  .., the pins .., the moves .., the references .. by W threads); the heap's
  blocks X MB in Y arenas before, X' MB in Y' after, R given back". The memory
  line says after the arenas given back ", N compactions so far moving M MB".

**Tests** (`core/tests/mg_dvm_tests_gc.c`, `test_gc_compact`): 200,000
objects of four kinds (int arrays, strings, two-element object arrays holding
an int array and a string of their own, byte arrays), seven in eight let go.
A collection without the compaction gives no arena back; with it the arenas
least in use go, every object reads as it was made, the identity hashes asked
for before are the same after one move and after a second, and an object a C
local holds, one with a JNI global reference, an array whose elements native
code holds critically, a string whose characters it holds, one whose monitor
another thread holds each stay where they were, the held storage still the
object's; an object whose monitor was made and let go of moves with the same
monitor; with libcore, a `WeakReference`'s referent moves and `get()` gives
it where it is.

**Numbers** (qemu-arm, 2026-11-29). `test_gc_compact`: 33 arenas stay after
the collection without the move; with it 31,689 objects (3.4 MB) move in a
stop of 14.0 ms -- to stop 0.1, the pins 2.1, the moves 6.2, the references
5.3 by 4 threads -- and 15 arenas go back (18 remain); on libcore 28,464
objects in 21.9 ms; on this PC natively (x64, and the Windows build's tests),
some 32,000 objects (4.5 MB) in stops of 1.5 to 2.7 ms, 19 or 20 arenas given
back of 48. In the whole arm suite, with a compaction after every
collection and the poison, every test app passes; 207 compactions in the
test apps took 2.9 ms at the median, 5.9 at the 90th percentile, 12.7 at the
most. What the move adds is a stop of its own, whose part that grows with the
heap is the references' walk: some 5 ms for 250,000 objects there, so a few
tens of ms for a heap of a million objects such as X's, at most every 10 s,
where it pays. The data app, its heap under 30 MB, compacted three times
where it pays, a few hundred objects each and nothing given back: what led to
the plan's passing over arenas fixed objects keep, and to the fixed space.

### What is not checked

There is no bytecode verifier and there are no access checks. A method whose
instructions name registers it does not have, or use an int as a reference, is
not caught; `private` is not enforced. What is checked is everything that comes
from outside the instruction stream's own logic: the file's header, checksum and
table bounds, every index before its table is read, array kinds and bounds, that
an object has the field an instruction reads. An app's DEX is trusted as its
native code is.

## What is not done

- On the phone, Java apps run and are shown (Apktool M among them), and the
  Self-test has run the runtime's tests there. Most of what is said proven in
  this document was proven under qemu and on the PC, not on the phone.
- The collector ("The collector" above) frees objects, clears and enqueues
  references and runs finalizers. Weak global JNI references stay strong.
  Finalizers run on one runtime thread with no watchdog.
- No `MethodHandle` (`invoke-polymorphic`, `invoke-custom`,
  `const-method-handle` and `const-method-type` throw). A class loader cannot
  give two classes one name, and classes are not unloaded.
- Of the framework's native side only `megler.Native` and `megler.Gfx` are there
  (see "The Java driver"): no database, no sound from Java, no web view, no
  sensors, no video, no keyboard. (Out of date: databases, the keyboard,
  OpenGL ES from Java and the sensors are there now, each in its section.)
- **OpenGL ES from Java on a phone has not run.** Under qemu and on the PC it
  runs on a stand-in that draws. A `SurfaceView` that the app's *native*
  code draws on is there now (above, "A SurfaceView drawn by native code"),
  a `SurfaceTexture`'s too, likewise only under qemu. (A surface ordered on top of
  the window, opaque or translucent, is composed over the views now -- up to
  package 681 nowhere: docs/ARCHITECTURE.md, "Surfaces over the window".) Not there at all: more than eight
  views with EGL at once, `GLES32.glDebugMessageCallback` and the other
  calls Android's own glue leaves "not yet implemented" (the same exception
  here), and the composition on the GPU (docs/ARCHITECTURE.md says what it
  would take). `PackageManager.hasSystemFeature` still says yes to the
  Android Extension Pack (OpenGL ES 3.1 and more), which ANGLE here does not
  have.
- Images other than what the shell decodes; the stand-in reads PNG alone, and
  Windows 10 Mobile has no WebP decoder, which apps' resources use heavily.
- **The network passes on the HP Elite x3** (2026-10-16): sockets and names are the phone's
  own Winsock's (`bionic/mg_net.c`, `mg_netdb.c`; docs/ARCHITECTURE.md, "The
  network"), and `java.net`, `HttpURLConnection` over http and `java.nio`
  work on them under qemu and on the phone. The phone also reads external
  HTTP and HTTPS responses; see [PHONE-NETWORK.md](PHONE-NETWORK.md).
- **TLS is conscrypt's** where `libjavacrypto.so` is in the root ("The
  security providers"): tested under qemu and on the phone, on loopback and
  against Internet servers. Android 10's SSLSockets and public ALPN APIs
  bridge to that same provider. Where it is not in the root,
  digests, random numbers, MACs and ciphers are had without it, and TLS and
  whatever asks conscrypt's provider by name for more than a digest are not.
  conscrypt's `SSLEngine` (what Netty and gRPC use) has not been tried.
- An app in several APKs runs as one ("Split APKs and bundles"), with up to
  96 splits. Components from validated feature manifests are described, and
  isolated split class loaders follow the dependency graph. These paths have
  host tests; the merged runtime has not yet been tried on a phone.
- Bytecode cannot call a method of a class only C implements.
- Thread interruption does not wake a waiting thread. A thread's state is not
  freed when it ends.
- The layer's libc now has every name the seven libraries import, but some
  only refuse: `splice` (`ENOSYS`); `mknod` of a device, `capset`
  (`EPERM`); the extended attributes (`ENOTSUP`); the terminal calls
  (`ENOTTY`); `setmntent` (no mount table); `seteuid` and its kin succeed for
  the app's own id and refuse any other. `sendfile`, `posix_fallocate64`,
  `pathconf`, `getgrgid_r` and the checked forms of `pread`, `pwrite` and
  `readlink` do what they say, and so do inotify (ARCHITECTURE.md,
  "Watches") and named pipes (`mkfifo`, `mknod` of a FIFO: "Named pipes").
- **Two things about the loader, known and left** (`ld/mg_ld.c`, not this
  module's): a library is known by its file name alone and an app's own are
  looked for first, so an app that bundles a `libcrypto.so`, `libexpat.so` or
  `libicuuc.so` of its own would collide with libcore's; and `libopenjdk.so`
  exports plain names (`equals`, `canonicalize`, `fdval`, `readBytes`) that the
  loader's last, "any library" step of resolution could hand to an app's
  library. A lookup by where a library came from fixes both.

## The plan

What is left, in the order it should be done.

### 1. On the phone

- Run the Self-test of a `--libcore` package (above) and fix what the Win32
  host shows.
- The shell's half: `megler_gfx_host` on Direct2D, DirectWrite and WIC, and
  `present_pixels`. Until then a Java app runs unseen.
- One shared mapping of a file mapped read-only more than once (ICU's data:
  47 MB down to 23.5).
- The resolution tables of a DEX file made on demand (7 MB at an app's
  start, more than its objects now).

### 2. The framework: `core/framework`, built here

Decided on measurements (`bash tools/dvm-report.sh link-framework`, and `link
<file>`; `python tools/dvm-natives.py` for the native methods):

| | Android 9's own `framework.jar` | the Java framework in `core/framework` |
|---|---|---|
| DEX | three files, 21.4 MB | one file, 7.6 MB |
| classes | 13,568 | 5965 |
| that link against libcore alone | all | all |
| classes, methods or fields it names and libcore lacks | 13 classes of `ext.jar` and elsewhere | none (with the overlay) |
| native methods it declares | 3713 in 222 classes | 1018 in 16 classes |
| of those, OpenGL ES and EGL wrappers | 1221 | 832 |
| the rest | 2492: Skia and hwui, media, SurfaceFlinger and input, Binder... | 186: `megler.Gfx` 54, `megler.Native` 35, `megler.Sqlite` 29, `megler.Audio` 27, `megler.Web` 18, `megler.MediaCodecNative` 11, `megler.EGLNative` 8, `megler.Sensors` 4 |

Android's own framework is the client half of a system: behind its natives
are Binder, `system_server` with the activity and window managers,
SurfaceFlinger, Skia. The one in `core/framework` is the same API with those
services written out in Java inside the app's own process.

`tools/build-framework.sh` builds it: `core/framework/src` and `core/framework/gen-src`
(3077 files of them used; `core/framework/stubs` to compile against), read where they are
and never written to, with `core/framework-overlay` on top, where a
file replaces the framework's own of the same path. javac of JDK 1.8.0_202, d8 of
build-tools 29.0.3 with `--min-api 26`; 5808 classes; `build/framework/
megler-framework.dex`, which `tools/dvm-android-root.sh` puts in the root. `bash
tools/dvm-report.sh link build/framework/megler-framework.dex` says: 5965
linked, 0 not; 0 classes, methods and fields named and not found.

**What differs from the framework as it came: a hundred and thirteen files** in the overlay,
most of them a statement or a few methods each inside an otherwise untouched copy
(the copies are whole files, because a file is what the overlay replaces),
**and thirteen files of members added** to its classes, **and four of its files taken
away**.

The second kind is for the platform's public members that the framework's own
class does not have and an app calls -- a `NoSuchMethodError` where Android
has a method, which nothing catches. `X.java.members` in the overlay holds
methods and fields that `tools/build-framework.sh` puts into the framework's own
`X.java` before the closing brace of its outermost class; the file begins
with comments that say what is added and why. Copying `View.java`, 1867
lines, to add three methods would hide what was added. What an app names
and the framework lacks is found without running the app:
`mg_tests --dvm-link <android root> megler-framework.dex <the app's dex>`
lists, among "methods named in one of their own classes that has none such",
every member of a framework class the app's DEX refers to that is not there.
For the three apps tried that list was `View.getDrawingTime`,
`cancelLongPress` and `getParentForAccessibility`, `Drawable.isProjected`
(all four added: `android/view/View.java.members`,
`android/graphics/drawable/Drawable.java.members`), and, not added because
no run reached them, `Typeface.Builder(FileDescriptor)`,
`TextUtils.CHAR_SEQUENCE_CREATOR` (there, but of the wrong type),
`PdfDocument.Page.getCanvas`, and members of Android 15 and 16 behind
version checks.

The other two files of members are the app's own folders on the shared
storage. `megler/ContextImpl.java.members`: `getObbDir()` is
`Android/obb/<package>` and `getExternalMediaDirs()` `Android/media/<package>`,
each made when asked for; the framework's own `Context` worked both out from
`getExternalFilesDir` and got `Android/data/<package>` (the parent of the
files folder) for the first and the files folder itself for the second.
`android/content/ContextWrapper.java.members`: a wrapper passes these, and
`getExternalCacheDir(s)` and `getExternalFilesDirs`, on to the context it
wraps; an Activity is a wrapper, and asked of an Activity they never reached
the context that knows. And `registerReceiver` with flags, a permission or a
handler: the framework's own wrapper passed on only the two-argument form, and
`Context`'s defaults for the others call `this.registerReceiver(r, f)`, which
reaches a subclass of the wrapper that overrides that form. Chromium's
wrapper makes it throw so that every caller uses the others, and Brave
1.97's `SmsProviderGms` ended the app with a `RuntimeException`; each form now
goes to the base, as on Android. The data app's step "wrapper-receiver"
registers through such a wrapper in all three forms.

`megler/AppRunner.java.members`, like those of `megler/Native`, `Gfx` and
`EGLNative` (each described with what uses it), adds to one of Megler's own
classes: `meglerBase()`, the activity at the bottom of the stack, which
`ActivityManager` (below) gives as the root of the app's task; the framework
as it came had only the top.

`android/os/MessageQueue.java.members` adds `next()`, Android's own name
for what `Looper.loop` takes the next message with (it calls the framework's own
`next(boolean main)` as `loop` does). It is hidden API, and code that runs its
own event loop takes the Java looper's messages with it: Gecko asks for it by
JNI on its own thread, and without it ended on a `NoSuchMethodError`
(`MOZ_CRASH()`) as it started. The data app's step "queue-next" sends a message
on a looper thread of its own and takes it back with `next()`.

- `android/webkit/MimeTypeMap.java`: the framework's own file hands its table to
  `libcore.content.type.MimeMap`, an Android 10 class; Android 9's `MimeUtils`
  has a table of its own that nothing can add to.
- `android/widget/AbsListView.java`, one statement: `onAttachedToWindow` asks
  for a layout after it has marked the list's data as changed. A list that is
  attached to a window again sets that mark, as Android's does, and while it
  is set a touch finds no row; only laying the list out clears it. On Android
  the layout follows by itself (a window's first traversal announces the
  touch mode, and the list lays itself out on hearing it); this framework
  has no such announcement. And it meets the case far more often than
  Android does: it takes a stopped activity's window away and puts it back
  on resume, where Android leaves a stopped activity's views attached. So
  every list was deaf to touches once its activity had been covered by
  another and come back. And one field, `mIsChildViewEnabled`: Android's own,
  not public, which AppCompat's `DropDownListView` (every popup menu and
  spinner of an AppCompat app) takes by reflection; without it each such list
  logged a `NoSuchFieldException` with its stack. And the rows a layout puts
  back: `ListView`'s and `GridView`'s `layoutChildren` scrapped every row and
  filled the list again through the adapter's `getView`, so every layout of
  the window bound every row again. Android keeps the rows of a layout whose
  data has not changed as "active views" and puts each back at its position
  without asking the adapter; here `addScrapView` keeps them so while
  `layoutChildren` runs from `onLayout` and the data is unchanged, and
  `obtainView` gives them back. The first numbers of the frame meter on the
  phone found it: Apktool M laid out in every frame, 30 to 150 ms of measure
  and layout, the main thread never idle and the heap growing by about 5 MB a
  second until the process ran out of memory after three and a half minutes.
  Its file list starts a task in `getView` that sets the row's size text when
  it ends; the text asked for a layout, the layout bound every row again, and
  every row started its task again. Under qemu, after its licence, the meter
  said "measure and layout 15.3" per frame and "3 more" MB of objects every
  five seconds before; 0.0 and 0 after. The demos app checks that a layout of
  its list with the data unchanged asks the adapter for no row.
- `android/widget/PopupMenu.java`, `PopupWindow.java` and `android/view/View.java`:
  the existing Silica menu bridge receives the tap's screen point for
  coordinate-positioned menus and for ordinary click-originated
  `PopupMenu`/`MenuItem`-adapter menus. The Android source model and callbacks
  remain authoritative, including AndroidX menu dispatch. The point is kept
  only through the click callback and transformed through the view hierarchy;
  the Silica popup is anchored to a one-pixel point there. Ordinary text lists,
  action-view/provider rows and prompt-wrapped lists remain Android popups,
  rather than being inferred as menus from their row appearance. Arbitrary
  `PopupWindow.showAtLocation` content is not classified as a menu.
- `android/os/Message.java`, seven methods that were signatures answering
  null or nothing: `obtain(Message)`, `copyFrom`, `getWhen`, `peekData`,
  `setCallback`, `setTarget`, `setWhat`. The first is the one that was felt.
  The support library's dialog (`androidx.appcompat.app.AlertController`, and
  the older `android.support.v7` one) keeps a message for each button and on
  a press sends a copy of it, `Message.obtain(mButtonPositiveMessage)`, then a
  second message that closes the dialog. The copy was null, so nothing was
  sent: every button of every such dialog closed it and did nothing else.
  (The platform's own `AlertDialog`, which the demos app uses, is the
  framework's own and calls its listeners directly.) Found with the runtime's
  trace and the profile of a run: of the two listeners neither had run.
- `android/os/WorkSource.java`, Android 14's in place of the generated stub,
  which kept no uids, wrote nothing into a parcel and had a null `CREATOR`. A
  location request of Google Play services' carries one: the client library
  in the app writes it into the transaction with its `writeToParcel`, inside a
  field whose size it patches in after (`SafeParcelWriter`), and Google Play
  services reads it back with the `CREATOR` -- null for a field of no size.
  Every `FusedLocationProviderClient` request then ended in Google Play
  services with a `NullPointerException` in `ImmutableWorkSource`'s
  constructor ("RegisterLocationCallback", "RegisterLocationListener" in its
  trace), and the app had no fix while Megler's own `LocationManager` had one:
  Transit, and the Google Maps "my location" layer (0.1.0.671). The data app's
  step "work-source" writes one so and reads it back.
- `android/app/PendingIntent.java`: its sends with an `OnFinished`, a
  required permission or options -- `send`'s six- and seven-argument forms,
  `send(Bundle)` and `sendAndReturnResult` -- were generated signatures that
  sent nothing. They send as the others do (a broadcast to the receivers that
  hold the permission) and then tell the `OnFinished`, on its `Handler`'s
  thread, or without one on a thread of its own once the send has returned
  (Android's binder thread), with the intent sent and Android's 0. Google Play
  services sends its `PendingIntent`s so (`bpep.d`): its network location's
  fixes to its fused provider were lost on the way, and with them every fix
  of Google's Wi-Fi positioning ("Wi-Fi, and Google's network location"
  below). The data app's step "pending-intent-options" sends one with an
  `OnFinished` on a `Handler` of its own and options, and one with a
  permission no receiver holds: each is told, the first heard.
- `android/location/LocationRequest.java`, Android 14's in place of the
  generated stub: its `Builder(intervalMillis)` forgot the interval, its
  factories made a request of nothing, `getMaxUpdates` said 0 where Android
  says "any number" (`Integer.MAX_VALUE`), and it wrote nothing into a parcel.
  Google Play services' location engine in the app asks for the passive
  provider with `createFromDeprecatedProvider("passive", ...)`, which came out
  a request of the fused provider every `Long.MAX_VALUE` ms that was never
  handed a fix. `megler/LocationService.java` hands a request of the passive
  interval every new fix without it setting how often the location is
  followed, and `LocationManager` takes Android's "any number" of updates for
  its own 0. The data app's step "location-request" builds requests, makes
  one of the deprecated provider, puts one through a parcel, and has one of
  the passive interval handed a fix.
  And its `Builder.build()` refuses what Android's refuses, a request of the
  passive interval whose minimum update interval was never set ("passive
  location requests must have an explicit minimum update interval"). It had
  the check the other way round and refused every passive request that did
  set one, which is every one androidx's `LocationRequestCompat` makes:
  microG's network location asks for the GPS provider's fixes so and failed
  at each start ("GPS location retriever not initialized"; Citymapper,
  0.1.0.690). The step builds a passive request with the interval set, and
  has one with none set refused.
- `android/location/Geocoder.java` and `Address.java` in place of the
  generated stubs, and `GeocoderParams.java`, `IGeocodeProvider.java`,
  `IGeocodeListener.java` and `com/android/location/provider/GeocodeProvider.java`,
  which the framework did not have: Android's Geocoder over the geocode
  provider of the Google Play services the app hosts (docs/MICROG.md,
  "Android's Geocoder"). `isPresent()` was false and every request an empty
  list, and an `Address` kept no lines and never a latitude: Transit named a
  place it was asked about by its coordinates ("Map location" and them). The
  synchronous forms and Android 13's listener forms, the provider's error as
  an `IOException` or `onError`, Android's argument checks; an `Address` with
  its lines numbered as Android's, its coordinates thrown for when none was
  set, and its `Parcel` layout. The data app's steps "geocoder" (no provider:
  not present, no addresses and no error, on the main thread and through the
  listener off it) and "address", and `gms-host` with a stand-in provider of
  Google Play services' (a place at a point and of a name in the request's
  locale, an error, the listener forms, the first request a synchronous one
  on the main thread).
- `com/android/location/provider/GeofenceProvider.java` and
  `android/hardware/location/GeofenceHardware.java` and
  `GeofenceHardwareRequest.java`, which the framework did not have. Google
  Play services' location service makes its hardware geofencer when it is
  created (unless flags of its say otherwise), a subclass of
  `GeofenceProvider`, a class of Android's location provider library that
  the module does not carry: `NoClassDefFoundError`, "Binding
  com.google.android.location.internal.GoogleLocationManagerService failed"
  and a null binding, so no fused location from Play services, in the logs
  of eight apps (0.1.0.695 and 0.1.0.696). The provider is Android's:
  `getBinder` for its service's `onBind`, and `onGeofenceHardwareChange`,
  which the system calls where the phone has geofencing hardware. Here
  nothing binds it and it is never given any; `GeofenceHardware` has
  Android's constants and methods and cannot be made, the request is
  Android's value. Not there yet: the same library's `LocationProviderBase`,
  `SignificantPlaceProvider` and `...Unbundled` classes, which Play services
  name too. The data app's step "geofence-provider".
- `android/net/wifi/sharedconnectivity/service/SharedConnectivityService.java`
  and, in `android/net/wifi/sharedconnectivity/app`, `NetworkProviderInfo.java`,
  `HotspotNetwork.java`, `KnownNetwork.java`,
  `HotspotNetworkConnectionStatus.java`, `KnownNetworkConnectionStatus.java`
  and `SharedConnectivitySettingsState.java`, Android 14's system API that the
  framework did not have: the service through which Google Play services'
  tethering module tells the Wi-Fi settings of the hotspots and known
  networks of the user's other devices. Play services start their
  `TetherService` in every process that hosts them, and from Android 14 on
  its `onCreate` makes one, a class the module does not carry:
  `NoClassDefFoundError`, "Starting
  com.google.android.gms.magictether.service.TetherService failed" in the
  logs of eighteen apps (0.1.0.673 to 0.1.0.699). The values are Android's,
  with their builders' checks and their parcels. The service is what
  Android's is where the system names no shared connectivity service:
  nothing binds it, what it sets is told to nobody, its `on...` methods are
  never called, and `areHotspotNetworksEnabledForService` and
  `areKnownNetworksEnabledForService` say no. The data app's step
  "shared-connectivity".
- `android/content/res/AssetManager.java`, `Resources.java` and
  `ResourcesImpl.java`, another package's splits: an `AssetManager` made for
  another package (`meglerForPackage`) takes its splits too, whose tables are
  merged into its own (`meglerPackageTable`) and whose files are read where
  the base has none, as an app's own splits are. Google Play services from
  Play Store are a base and splits of the phone's density and languages, and
  an app that hosted them had their base alone: the Google logo of their
  account and help screens, of densities' values alone, was not there, and Play
  Store ended on `Resources$NotFoundException` (0.1.0.685, docs/MICROG.md,
  "Google's own Play services from Play Store: their splits"). `gms-host`
  hosts a stand-in of theirs built as such a bundle.
- `megler/AppRunner.java`, an activity whose `onCreate` throws: `launch`
  takes it off the stack at once, marks it finished, closes any window it
  opened and resumes the one below; it is never stopped or destroyed. It
  stayed on the stack, the one below paused under it, and once it had
  finished itself it was stopped and destroyed at the next idle: Google Play
  services' help screen, whose layout failed so in Play Store (0.1.0.686),
  ended in their lifecycle's "State must be at least 'CREATED' to be moved
  to 'DESTROYED'" out of the idle handler. One of the app's own still ends
  the app, as the exception goes on. `gms-host` starts one of their
  stand-in's that throws and is resumed after it.
- `android/content/ContentProviderClient.java`: `openFile`, `openAssetFile`,
  `openTypedAssetFile(Descriptor)`, `query` with a `Bundle`, `insert`,
  `update` and `delete` with extras, `bulkInsert`, `call` with an authority,
  `getStreamTypes`, `canonicalize`, `uncanonicalize` and `refresh` go to the
  provider, where they were generated signatures answering null, 0 or false.
  Google Play services' DynamiteLoader reads its modules' Chimera
  configuration so (`content://com.google.android.gms.chimera/api/<n>`), and
  gave up on each module it loads that way: "Failed to create module
  context. java.io.IOException: Config file descriptor is null" -- the Google
  Maps module's own Google certificates among them (0.1.0.671). The data
  app's step "provider-client-file" reads its provider's file through a
  client.
- `android/graphics/Bitmap.java`, `writeToParcel` and `CREATOR`: a bitmap
  goes into a Parcel and the reader gets one of its own, the same pixels,
  size, config, density and mutability, which stays when the writer recycles
  its own, as on Android -- here the copy itself in the parcel's table of the
  process's objects (`Parcel.writeValue`), not its bytes. `CREATOR` was null
  and `writeToParcel` the interface's, which writes nothing. Google Play
  services' maps client in an app writes a marker's picture so
  (`BitmapDescriptorFactory.fromBitmap`: an int, then `writeToParcel`) and
  its maps module reads it with `Bitmap.CREATOR`
  (`IBitmapDescriptorFactoryDelegate`, transaction 6): Transit ended with a
  `NullPointerException` ("Parcelable$Creator.createFromParcel ... on a null
  object reference" in the module's `m6.ev.a`) as it put a bus route on its
  map (0.1.0.675). The data app's step "bitmap-parcel" writes two so and
  reads them back.
- The framework's other Parcelables with a null `CREATOR` -- 712 of them in
  the generated members and stubs (`core/framework/src`, `gen-src` and the
  overlay), `ResultReceiver`, `ComponentName`, `UserHandle`, `PackageInfo`,
  `KeyEvent`, `Notification.Action` and `CellInfoLte` among them -- have one
  (`megler/Parcels.java`), but for the three of Bluetooth's GATT, whose
  `writeToParcel` writes part of Android's layout. A value class writes Android's layout and reads it
  back: `ComponentName` (its two names, and the static `writeToParcel` and
  `readFromParcel` with null as Android writes it), `UserHandle` (its id),
  `Rect`, `RectF`, `PointF`, `Insets` and `SizeF` (their numbers; they are
  `Parcelable` now, as Android's are), so their bytes go through `marshall`
  and `unmarshall`. `ResultReceiver` is Android's: written into a parcel it is
  a binder made once, and the one read back is not local and sends through
  that binder to the first one's `onReceiveResult`, on its handler.
  `AbsSavedState`, `View.BaseSavedState`, `Preference.BaseSavedState` and
  `TextView.SavedState` read what their `writeToParcel` writes, the state
  before theirs first. Every other one writes itself into the parcel's table
  (`Parcel.writeValue`, as `Intent` does) where its `writeToParcel` was an
  empty stub or missing, and its `CREATOR` (`Parcels.kept`) reads it back
  from there; a `MotionEvent` writes a copy of itself, the framework
  recycling its own. Code outside the framework reads them with the
  `CREATOR`: androidx's credentials library copies the `ResultReceiver` it
  hands Google Play services' hidden activity
  (`CredentialProviderBaseController.toIpcFriendlyResultReceiver`), and
  WhatsApp ended as it offered to make a passkey while Aether Gazer's Google
  sign-in failed at once ("Failed to launch the selector UI"); Google Play
  services' binders read a `ComponentName` as an AIDL stub does (a non-zero
  word, then the `CREATOR`), and Play Store's registration of apps with their
  `AppImportanceApiService` failed ("GUIL: Failed to register apps",
  0.1.0.836). The data app's step "framework-creators" reads them back so.
- `android/service/credentials` (all thirteen of Android 14's value classes:
  `BeginGetCredentialRequest`, `BeginGetCredentialOption`, `CallingAppInfo`,
  `BeginGetCredentialResponse`, `CredentialEntry`, `Action`, `RemoteEntry`,
  the create and clear ones) and `android/app/slice` (`Slice`, `SliceItem`,
  `SliceSpec`), as Android's. The generated ones were signatures whose
  constructors dropped what they were given (tools/list-stubs.py leaves
  constructors out, so no "is a stub here" line said so): every getter said
  null and every builder's `add...` was lost. Google Play services' credential
  chooser (identitycredentials' `SignInCredentialChooserActivity`, which
  androidx.credentials' `HiddenActivity` starts for "Sign in with Google" and
  which runs in the app's process here) asks its credential provider
  (`auth.api.identity.service.credentialprovider`) with a
  `BeginGetCredentialRequest` in a Bundle, on Android 14 and later; the
  provider read a null option id, threw a NullPointerException on its binder
  thread (`alwr.d`) and never answered, and the chooser, which draws nothing
  until it has the answer, stayed an empty full-screen window over Spotify's
  sign-in that took every tap and handled none (0.1.0.902, a Lumia 950 XL,
  until Back). The provider's answer comes back the same way, each credential
  a `CredentialEntry` whose `Slice` holds its texts, times and PendingIntent.
  The data app's step "credential-provider-values" sends both through a
  Parcel.
- `android/credentials`: the values an app hands Android 14's Credential
  Manager and gets back (`GetCredentialRequest`, `CredentialOption`,
  `GetCredentialResponse`, `Credential`, `CreateCredentialRequest`,
  `CreateCredentialResponse`), as Android's -- the generated ones dropped
  what they were given, and the WebView's passkey request for Google's
  sign-in page asked for nothing (the data app's step
  "credential-request-values") -- and the manager itself
  (`CredentialManager.java`, `megler/Credentials.java`). With nothing to ask
  it answers as Android does with no credential provider: "no credential"
  (`TYPE_NO_CREDENTIAL`), nothing to create one with, the state cleared; an
  app's sign-in form waits for that (Avito's waited for ever on a call that
  never answered). A request with an option of a passkey
  (`androidx.credentials.TYPE_PUBLIC_KEY_CREDENTIAL`), and a request to make
  one, go to the credential providers of Google Play services hosted in the
  app, as Android's `CredentialManagerService` asks them: their
  `PasswordAndPasskeyService`, `GoogleIdService` and `RemoteService` (a
  passkey on another device) -- each only for the types the capabilities of
  its meta-data `android.credentials.provider` name, as Android filters them
  (`GoogleIdService` takes Google's ID tokens alone, and is not asked for a
  passkey) --, each bound by the manager's own binding
  (`CredentialProviderService.onBind` gives that one the service, in this
  process, and any other binding nothing), asked `onBeginGetCredential` with
  the app's options and a `CallingAppInfo` (the app's package and
  signatures, and a page's origin from an app that holds
  `CREDENTIAL_MANAGER_SET_ORIGIN` or from Google Play services themselves).
  What they answer is shown over the app's activity -- one entry is opened
  at once, several are a list -- and the entry's PendingIntent is started for
  a result from that activity (`Activity.meglerStartIntentSenderForResult`)
  with the request filled in (`EXTRA_GET_CREDENTIAL_REQUEST`); its
  `EXTRA_GET_CREDENTIAL_RESPONSE` or `EXTRA_GET_CREDENTIAL_EXCEPTION` is the
  app's answer, Back on it the user's cancel. The passkey is Play services'
  own business (their FIDO2 code, their hybrid screen for one on another
  device); nothing here touches a key or an attestation. Google's sign-in in
  Play Store asks for the account's passkey through the WebView ("Use your
  passkey to confirm it's really you"), which asks this manager wherever
  `getSystemService(CREDENTIAL_SERVICE)` gives one, and CONTINUE did nothing
  on "no credential" (0.1.0.953); the WebView's own way to Play services'
  FIDO2 API is closed in Play Store's process (its availability check wants
  the application's `com.google.android.gms.version` to be the WebView's).
  A request for passwords alone is answered "no credential" as before, and
  an app that carries Play services' AndroidX provider is not given the
  manager at all (`megler.ContextImpl`, the flag `framework-credentials`).
  The flag `no-credential-providers` takes the providers away again. The
  data app's F9 ("credential-providers") gives the manager two providers of
  its own in their place, declared with their capabilities as Play services'
  are: one entry opened and its assertion answered, Back, a list of two, a
  password alone, and the provider of ID tokens never asked.
- `android/media/audiofx/AudioEffect.java`, the effect types
  (`EFFECT_TYPE_EQUALIZER` and the twelve others): Android's UUIDs, Android
  9's and, for the haptic generator and the spatializer, Android 14's, where
  the generated members had left them null. An app compares a descriptor's
  type with them, and Kotlin checks that a platform constant it takes as one
  that is never null is not: PCRADIO stopped at its main screen on
  "EFFECT_TYPE_EQUALIZER must not be null" (0.1.0.836). The data app's step
  "audio-effect-types".
- `android/view/ViewPropertyAnimator.java`, as Android's in what it tells
  and what it cancels. The properties asked for since a start get a
  `ValueAnimator` of their own; a property asked for again is taken from the
  animator that had it there and then, and that animator is cancelled once
  it has none left, while animators of other properties run on beside the
  new one -- the framework's own ran one animation at a time and cancelled it
  when the next started. The listener and the update listener told are the
  ones the `ViewPropertyAnimator` has when an event comes, whichever animator
  it comes from, so a listener taken off in `onAnimationCancel` does not hear
  the `onAnimationEnd` that follows -- the framework's own told the ones set
  when the animation started. `withEndAction`'s runnable is not run for an
  animation cancelled, and `start()` starts even with nothing asked for, as
  Android's does. Spotify's carousel animator (through
  `ViewPropertyAnimatorCompat`) takes its listener off when an item's fade is
  cancelled so as to finish the item once; here the end that followed was
  told to it too, and the item was finished twice (RecyclerView's listener
  run twice for one fade). The data app's step "animator-listener" checks
  each of these.
- `android/text/method/ReplacementTransformationMethod.java` (the base of
  `SingleLineTransformationMethod` and `HideReturnsTransformationMethod`),
  Android's: text with none of the characters to replace is shown as it is,
  and text with some keeps its spans -- a copy for text that cannot change, a
  view that follows it for a `Spannable` or an `Editable`. The framework's own
  gave a `String` of the text in every case, so a TextView that is
  `android:singleLine` drew its text with no span at all. Transit 6.3.7 leaves
  the markup its native code writes in a search result's title
  (`<color|1e212d/f0f0f1>Choose on map`: a light theme's colour and a dark
  one's) and hides it under a `ReplacementSpan` of no width, the rest
  coloured by a span of its own (`com.thetransitapp.droid.shared.util.e.d`);
  its result cards' titles are single-line (`search_actionable_card_cell`),
  and on the phone they read `<color|1e212d/f0f0f1>Ch` in the view's own
  colour (0.1.0.684, a Lumia 650). The data app's step "single-line-spans"
  lays such a title out from a layout of its own
  (`res/layout/markup_row.xml`) and draws it: the words alone, in the span's
  colour; and checks what the transformation gives a `SpannableString` with
  no line break (itself), one with line breaks (its spans kept), a
  `SpannableStringBuilder` (a view that follows its edits) and a `String`.
- `android/app/usage/StorageStatsManager.java`, two methods in their two
  forms: `getTotalBytes` and `getFreeBytes` were signatures answering 0.
  Since Android 8 this is where an app asks how large the phone's storage is
  (`getTotalBytes(StorageManager.UUID_DEFAULT)`), with `StatFs` beside it for
  what is free. Device Info's card read "Internal Storage -2147483648%, Free:
  4.0 GB, Total: 0.0 GB" on the phone: a free space divided by a total of
  nothing. Both answer for the file system the app's data is on: the total as
  Android gives it, rounded up to a size storage is sold in (1, 2, 4 ... 512
  of the next decimal unit, `FileUtils.roundStorageSize`), the free space as
  it is. The figures are the C library's `statvfs` under `java.io.File`.
  And the `queryStatsFor*` methods, which answered null: they answer a
  `StorageStats` with nothing counted. Firefox 152 times `queryStatsForUid` for
  its telemetry, Kotlin checks that the result is not null, and the
  `NullPointerException` on its worker thread ended the app. The data app's
  step "storage-stats" asks for its own.
- `android/os/storage/StorageManager.java`, the old way to list the storage:
  `getVolumeList`, `getVolumePaths`, `getVolumeState` and the static
  `getVolumeList(userId, flags)` were signatures answering null. They are
  hidden on Android and file managers reach them by reflection, because
  `getStorageVolumes` did not exist before Android 7. There is one volume,
  the shared storage, which the framework's own `StorageVolume` describes; a path
  that is no volume is "unknown". And `UUID_DEFAULT` is Android's constant
  (it was null), which is what `getUuidForPath` answers. The hidden
  `getVolumes()` describes the private data volume and primary emulated
  volume, with Android's `VolumeInfo` and `DiskInfo` values. Neither is
  backed by a removable disk; `getDisks()` is empty. `findVolumeById`,
  `findVolumeByUuid` and `getBestVolumeDescription` use that list;
  `getWritablePrivateVolumes` returns its mounted writable private volume.
  No SD card or USB drive is invented.
- `android/os/Environment.java`: `getDataDirectory()` is `/data`, as on
  Android; the framework's own file answered the app's own folder, so that the documented
  `new File(getDataDirectory(), "data/" + packageName + ...)` named that
  folder twice over. `getDownloadCacheDirectory()` is `/data/cache`. And four
  generated signatures answer what the hand-written ones beside them answer:
  `getStorageState(File)`, `isExternalStorageEmulated(File)`,
  `isExternalStorageManager(File)`, `isStandardDirectory`.
- `android/graphics/drawable/GradientDrawable.java`, two statements in
  `draw`: a shape with neither a solid colour nor a gradient is filled all
  the same when it is tinted or has a colour filter. Android's `draw` says so
  in one line (`if (colorFilter != null && st.mSolidColors == null)
  mFillPaint.setColor(mAlpha << 24)`): filled with opaque black, which the
  filter turns into the tint. A `<shape>` that gives only its corners is the
  usual way to say "this outline, in whatever colour I am tinted", and
  Material's `TabLayout` tints its `tabIndicator` with `tabIndicatorColor`
  exactly so. The framework's own file filled only a solid or a gradient, and such a
  shape drew nothing: Device Info's indicator is a rounded rectangle in the
  theme's primary colour behind the selected tab, whose label is white to be
  read on it, and without it "Dashboard" was white on near-white.
- `megler/Broadcasts.java` and `android/os/BatteryManager.java`, the battery:
  both had a full battery written in, the intent with four extras (no
  voltage, temperature, health or technology) and never delivered to the
  receiver it was registered with. Both ask the core now
  (`megler.Native.battery()`, two natives added by `megler/Native.java.members`,
  which are `mg_battery_read`), the intent has Android's extras and is
  delivered, and `registerReceiver(null, filter)` no longer leaves a null in
  the list of receivers. Device Info's card read "Battery 0%, Voltage: 0 mV,
  Temperature: 0C" on the phone because it shows what its receiver is told.
  And `Broadcasts.batteryChanged`, which the driver calls when the battery
  has become another, sends `ACTION_BATTERY_CHANGED` again and the charger's
  coming or going ("The battery", above).
  (Counted as one of the framework's own faults: the battery nobody could set.)
  And the network's sticky `CONNECTIVITY_ACTION`, which the framework as it
  came did not keep: a receiver registered for it heard nothing, and Asphalt 9's native
  code, told the connection's type only from there, said there was no
  network ("The battery", above). (Counted as one of the framework's own faults.)
  And `Broadcasts.send`, who hears a broadcast. An intent that names a
  component goes to that component alone, as on Android; the framework as it came gave
  it as well to every receiver registered for its action and to every
  receiver of the manifest whose filter lists it. Spotify's
  `WidgetUpdateCoordinator` receives its own `ACTION_USER_LOGIN`,
  `ACTION_USER_LOGOUT` and `ACTION_END_SESSION` and passes each to its
  widget providers by an intent with the same action that names the
  provider. That intent came back to the coordinator, which passed it on
  again, without end. Spotify's main thread spent its time on the
  deliveries and on its queue's lock, which the delivering thread held
  thousands of times a second: on the phone one window of 63 seconds drew
  one frame, 38 seconds of it waiting to enter monitors. An implicit intent
  now goes to the manifest's receivers whose filters take it as Android
  matches a filter (`megler.Manifest.match`, the framework's own, which
  services already used). A receiver the manifest disables, or that the app
  disabled with `setComponentEnabledSetting`, receives nothing; Spotify
  disables two of its widget providers. The data app's step
  "broadcast-explicit" has a manifest receiver that relays to another by
  name, as Spotify's does, and a disabled one: each is heard once, the
  disabled one never. With the framework's own delivery the relay ran until the
  step's bound of 50. (Counted as one of the framework's own faults.)
- `android/widget/Switch.java`, `onMeasure` and the first branch of `onDraw`:
  a switch with a thumb and a track drawable is as wide as two thumbs and the
  track's padding, and as high as the taller of the two, and the thumb moves
  inside the track's padding -- Android's sums. The framework's own file took the track
  drawable's own width, and Android's track is a nine-patch a few pixels wide
  that is meant to be stretched: a switch measured 13 pixels wide at 280 dpi,
  and its thumb, drawn at its own size from the left of those 13, hung out
  over the edge. In a preference row the switch is the last thing, so it hung
  off the screen: Apktool M's preference screens showed a sliver of each
  (half of each on the phone). They are 70 x 47 now, off and on as Material
  draws them.
- `megler/TextRuns.java`, one statement of `draw`: a span that changes the
  text's measure is applied to the paint once when the text is drawn. A
  `MetricAffectingSpan` has `updateMeasureState` for measuring and
  `updateDrawState` for drawing, and they do the same thing to a paint;
  Android's `TextLine` calls the one or the other. The framework's own `draw`
  called both. For a span that sets something that is harmless; a
  `RelativeSizeSpan` multiplied the size twice, a `ScaleXSpan` likewise, a
  superscript rose twice as far. Lines were broken for one size and drawn in
  another: the heading of Apktool M's licence (`Html.fromHtml` makes an
  `<h1>` a `RelativeSizeSpan(1.5f)` and bold) was laid out at 1.5 times the
  text's size and drawn at 2.25 times, every line running out of the dialog
  on the right. Bold had nothing to do with it: the stand-in, whose bold is
  as wide as its regular, cut the heading off exactly as the phone did.
- `android/widget/ListPopupWindow.java`, one statement of `show`: a popup
  that wraps its content is as high as its rows and, around them, what the
  list and the popup's background keep clear (Android's `buildDropDown`:
  "listContent + otherHeights"). The framework's own file made the window as high as the
  rows alone. The platform's popup background is a nine-patch with a shadow
  around the panel, 14 pixels above and below at 280 dpi, and this class
  gives its list 8 dp of padding at either end: QuickShortcutMaker's overflow
  menu, two rows of 84 pixels, got a panel 140 high.
- `android/appwidget/AppWidgetHostView.java`: `getDefaultPaddingForWidget`
  answered null, and every launcher made from Launcher3 reads `.left` of it in
  its `DeviceProfile`'s constructor: Super S22 Launcher ended on its first
  screen. Android answers framework-res's `default_app_widget_padding_*`,
  which are looked up here by name (the framework's own `megler.IR` has a later
  Android's numbers for them, not Android 9's). And four more signatures of
  the class that answered nothing: two constructors that gave `FrameLayout`
  no Context, `generateLayoutParams(Context, AttributeSet)`, and
  `dispatchDraw`, which drew none of the view's children.
- `android/content/pm/LauncherApps.java` and `LauncherActivityInfo.java`
  (one fault, two files): since Android 5 a launcher lists the apps it shows
  by `LauncherApps.getActivityList`, which answered an empty list, and a
  `LauncherActivityInfo` answered nothing at all. Super S22 Launcher found its
  own activity through `PackageManager`, looked it up there for its title,
  found none, and the thread that loads the home screen ended on a null
  title. Now the list is the activities with MAIN and LAUNCHER that the
  framework's `PackageManager` resolves (the app's own; it knows no other),
  each with its label, icon, component and application, and
  `resolveActivity`, `isPackageEnabled`, `isActivityEnabled`,
  `getApplicationInfo` and `startMainActivity` answer from the same. The
  service is made by the constructor with the fewest arguments (that is how
  `megler.ContextImpl` makes a service it has no class for), and the framework's
  own one without arguments passed a null Context: it takes the application's.
- `android/view/SurfaceView.java`, three statements: the view clears its area
  of the window -- the hole through which a surface under the window shows --
  only once there is something under it, as Android's does (`mDrawFinished`,
  set at the surface's first frame). The framework's own file cleared from the start for
  every `GLSurfaceView`, and for any `SurfaceView` without a frame yet.
  AIDA64's main screen has a `GLSurfaceView` over its whole content area,
  only to ask the GPU its name; its renderer never starts here, and the list
  of pages behind it -- laid out, answering taps -- was cleared from the
  window. Here the hole is made when an EGL surface is made on the view, the
  first moment the framework knows of, and never for a software surface,
  whose frames are drawn where it stands. And the surface has its size when
  `surfaceCreated` is called, as on Android: `lockCanvas` there gave null.
  And for the window the core composes (OpenGL ES from Java): the view says
  where its hole is each time it draws it (`EGLNative.place`) and that its
  surface is gone (`EGLNative.forget`, where the framework as it came hid every view's),
  the latter for every surface, EGL or not: native code's windows of it
  (`ANativeWindow_fromSurface`) are no longer valid from then on.
- `android/opengl/GLSurfaceView.java`: the renderer runs on the layer's GL
  thread as in the framework's own file, and what that thread does each turn this class
  decides (`meglerFrame`): the surface's size from `surfaceChanged`, its going,
  `onPause` and `onResume` with `setPreserveEGLContextOnPause`, the view
  leaving its window ending the thread; every change wakes the thread, which
  otherwise waits; the configuration `onSurfaceCreated` is given is what the
  app's chooser chose, the `GL10` what its `GLWrapper` made. The framework's
  own render thread drew the views as well and had none of that.
- `javax/microedition/khronos/egl/MeglerEGL.java`: on a GL thread the real
  context and surface (so another thread can share the context); window
  surfaces made with their view; nine configurations (8888, 888, 565, each
  with depth 24 and stencil 8, depth 16, neither) in EGL's order, all one
  underneath, so that a chooser that wants an exact match finds one.
- `android/content/pm/ConfigurationInfo.java`, one statement: the device's
  OpenGL ES version is what a context can be made of here (3.0, or 2.0 at
  Direct3D's feature level 9_3), not 3.2.
- `megler/EGLNative.java.members`: `createWindowSurface`, `place`, `forget`,
  `glesVersion` (core/src/drivers/mg_java_gl.c).
- `android/os/Build.java` and `SystemProperties.java` (one fault, two files):
  the processor is 32-bit ARM's -- `CPU_ABI` armeabi-v7a, `CPU_ABI2`
  armeabi, `SUPPORTED_ABIS` and `SUPPORTED_32_BIT_ABIS` both, no 64-bit one,
  and `ro.product.cpu.abi`/`abilist` to match -- as the phone's is, as the
  C library's properties say, and as the driver places an app's libraries.
  The framework as it came names a 64-bit one only, and MX Player, which checks the
  processor against the decoders it carries, logged "ABIs=[arm64-v8a]".
- `android/os/Process.java` and `android/content/pm/ApplicationInfo.java`
  (one fault, two files), the same processor told two more ways:
  `Process.is64Bit()` is false, where the framework's own file, written for 64-bit iOS,
  said true; and the app's own `ApplicationInfo.primaryCpuAbi`, hidden API,
  is armeabi-v7a when the app has native libraries in its
  `nativeLibraryDir`, null when it has none, as the package manager records
  it at install. Facebook's SoLoader (WhatsApp, React Native apps) reads
  `primaryCpuAbi` by reflection and, finding null, keeps of
  `Build.SUPPORTED_ABIS` those of the process's width, which it asks
  `Process.is64Bit`: told 64 bits it kept nothing of the two 32-bit ones,
  and WhatsApp 2.26 ended at its start with "No supported ABIs found on this
  device" (package 270). The natives app's step "abi" asks as SoLoader does.
- `android/content/res/ResTable.java`, two methods: a resource is found by
  its name without indexing the whole package ("What an AlertDialog cost").
- `android/content/res/Resources.java`, the class `Bag`: a style's items are
  found by hashing (the same section). And one statement in `updateCfg`:
  resources are chosen for the API level of the platform's resources, 28
  (`PLATFORM_RESOURCES_SDK`), not for `Build.VERSION.SDK_INT`, 34. This one is
  not a fault of the framework's own but Megler's circumstance: the framework says
  it is Android 14, and the platform's resources here are Android 9's because
  libcore is. An app's `-v31` resources refer to Android 12's system colours
  by number, and under those numbers Android 9 has private resources of its
  own; Device Info recursed 6095 frames deep through a circle made that way
  (`control_checkable_material` asks the theme, the `-v31` theme answers with
  a colour that refers to it). Choosing as a phone with Android 9 chooses is
  the only choice that fits the resources that are there. The constant must
  follow the Android root. But an app's layouts, menus and XML documents are
  chosen for 34 (`ResTable.find`, `REPORTED_TYPES`): the app's code, told 34,
  finds by id the views of the layout Android 14 chooses. Android's Settings
  library keeps its main switch bar in `layout`, `layout-v31` and `layout-v33`,
  and only the last two have a frame round the title and the switch, which
  `MainSwitchBar.setEnabled` sets enabled and activated once `SDK_INT` is 31:
  chosen at 28 the layout had no frame, and Google Play services' Location
  accuracy screen ended on a `NullPointerException` there (0.1.0.673). Of the
  platform's resources that the layouts, menus and XML of API 29 to 34 in
  Google Play services, Maps, Files, Niagara and Device Info name, every one
  is a public resource of Android 9's. And a resource of the app's that has no
  choice of 28 at all is taken from up to 34, whatever its type (it was done
  for fonts, styles and colours alone): such a layout names dimensions and
  drawables of `values-v31` and `drawable-v31` alone. The data app's step
  "layout-api-level" inflates such a layout as `MainSwitchBar` does. And a
  colour or style of the app's whose choice at 34 names Android 12's system
  colours, directly or through colours of its own, is that choice
  (`ResTable.find`, `namesSystemColors`): those colours are Megler's
  (`SystemColors`). Compose's Material 3 reads its dynamic schemes' palettes
  from its style `mc3_palette`, black every colour in `values`: chosen at 28,
  `dynamicDarkColorScheme` was black on black, and Legado showed its logo
  alone (GitHub issue #60). Material Components' DynamicColors overlays are
  their parent alone at 28. The data app's step "system-colors-v31" checks
  both kinds and one whose `-v31` names no system colour.
- `android/content/res/Resources.java`, besides: a theme attribute whose
  value names an attribute that names another with no end -- a style's item
  that names itself, as Android's `TextAppearance` does with
  `textColorHighlight` -- is not there, as `AssetManager2`'s
  `Theme::GetAttribute` gives up after twenty steps: `obtainStyledAttributes`
  leaves it out and `resolveAttribute` says false. The framework's own file kept it as an
  unresolved attribute, which `TypedArray.getColor` throws on: GeckoView's
  `getSystemColors` applies `android.R.style.TextAppearance` to a theme and
  asks its colours, and Gecko ended on the Java exception (`MOZ_CRASH(JNI
  exception)`). The data app's step "theme-selfref" asks such a theme for its
  colours.
- `android/content/res/TypedArray.java`: `recycle` clears references and
  returns one small array per thread to a bounded pool; subsequent style
  lookups reuse its value objects and arrays. The host allocation test, with
  64 attributes, went   from 4016 to 48 bytes per call for plain values and
  from 4112 to 144 for referenced values. It measures allocation, not device
  layout time; arrays over 256 entries are not pooled.
- `android/content/res/Resources.java`, besides: the platform's preloaded
  drawables, `sPreloadedDrawables` (a `LongSparseArray` for each layout
  direction) and `sPreloadedColorDrawables`, which Android 7 to 9 keep in
  `ResourcesImpl` and look in before a drawable's file is read. The key is
  Android's: the value's asset cookie in the high word, its data (for a file,
  the string's index in the pool) in the low. Nothing is preloaded, so they
  start empty, but apps fill them by reflection, taking the field from
  `ResourcesImpl` (from `Resources` where there is none, as there was here
  until `ResourcesImpl` below; the fields are its now). Instagram 333 swaps
  each array element for a `LongSparseArray` of its own that answers its
  vector icons, whose values (`"I1801B8"`) name no file. Without the field it
  logged "Could not enable custom drawable support" and its main activity's
  layout ended the app with "File I1801B8 not found". The data app's step
  "preloaded-drawables" does as Instagram does with a platform drawable's key,
  gets its own drawable for it, and the file's again once the element is put
  back.
- Both `Resources` variants resolve string and text arrays through the same
  private lookup. A subclass can delegate `getTextArray` to `getStringArray`
  without being called recursively; references inside the bag and fallback
  from a missing plural bag use the internal text lookup.
- `android/content/res/ResourcesImpl.java` (a class the framework did not
  have), `Resources.java` and `android/view/DisplayAdjustments.java` (another):
  what a `Resources` is made of -- its `AssetManager`, configuration and
  metrics and the configuration its resources are chosen for, the app
  package's table, its loaders, the drawables, colours, fonts and bags made
  of them -- is a `ResourcesImpl` of its own, as on Android 7 and later, in
  Android's field `mResourcesImpl`; the hidden `getImpl()` gives it,
  `setImpl(ResourcesImpl)` gives `Resources` another (the themes they made
  are rebased onto it: `Theme.rebase` applies their styles again, where it
  did nothing), and the hidden constructor `Resources(ClassLoader)` makes
  `Resources` with none until then. Libraries make `Resources` of their own
  over the platform's so, by reflection, to answer some lookups themselves:
  Tuya Smart's dynamic strings for every activity
  (`DynamicResourceContextThemeWrapper.getResources`), and the app ended at
  its first activity on `NoSuchMethodException: getImpl []` (0.1.0.673).
  The screen's changes now reach each implementation once
  (`ResourcesImpl.meglerScreenChanged`), as Android's `ResourcesManager`
  applies a configuration to every `ResourcesImpl`. The data app's step
  "resources-impl" makes such `Resources` as Tuya does, and one of the
  public constructor that answers a string itself, and finds them alike.
- `android/graphics/drawable/RippleDrawable.java` and `megler/ResInflate.java`,
  a method and a statement: a ripple inflated from XML is told that it has a
  mask. Android's commonest ripple is nothing but a mask (the background of
  every list row and of everything that is `selectableItemBackground`), and
  the mask is what keeps it inside the view. The inflater left the mask layer
  out of what is drawn, rightly, and never told the drawable; with no mask
  and no layers the drawable took itself for a borderless one and drew its
  highlight as a disc of half its longer side: for a pressed row of a list, a
  grey disc as wide as the screen over the rows above and below.
- `android/graphics/drawable/LayerDrawable.java`, one statement in `draw`:
  every layer is drawn, visible or not, as Android's. A drawable's
  visibility (`setVisible`, which a LayerDrawable passes on to its layers,
  and which a view sets on its background as it hears whether it is shown)
  is a hint to it, and only a drawable that hides itself (Fresco's
  `RootDrawable`) draws nothing while it is not visible. The framework's own
  file drew only the layers that were visible, so a LayerDrawable told it was
  not visible drew nothing at all. Messenger's avatars are such drawables
  (`MigProfileImage` draws a user's picture with `UserTileDrawableComponent`:
  a LayerDrawable of the picture's round `ShapeDrawable`, a badge and the
  initials, in Litho's `MatrixDrawable`, whose `mount` does not give the new
  drawable its own visibility), and so is a `RippleDrawable` with content,
  the background of a view told it is not shown. The data app's step
  "layer-drawable-hidden" draws a LayerDrawable and a ripple told they are
  not visible.
- `android/graphics/drawable/InsetDrawable.java` and `megler/ResInflate.java`:
  an inset may be a fraction of the drawable's bounds as well as pixels, as
  Android 8 and later have it (`InsetDrawable.InsetValue`): an `<inset>`'s
  `android:inset="10%"` is read as a fraction, its type looked at first, as
  `InsetDrawable.getInset` does, and the bounds, the intrinsic size and the
  padding are Android's sums of both. The inflater read every inset with
  `getDimensionPixelOffset`, which throws for a fraction on Android too, and
  `InsetDrawable(Drawable, float)` made one with no inset. WhatsApp's adaptive
  icon is inset by 0.01% round its foreground, and its Appearance screen
  (Settings, Chats, Theme) ended the app: "Can't convert value at index 6 to
  dimension: type=0x6" (0.1.0.671). The data app's step "inset-fraction"
  inflates such insets and measures what they give.
- `megler/ResInflate.java`, a few lines: an animator's XML is read as
  Android's `AnimatorInflater` reads it, and an element that is no
  animator's -- a view animation's `<alpha>`, `<translate>`, `<scale>` or
  `<rotate>`, alone or in a `<set>` -- is "Unknown animator name", thrown.
  The inflater made a `ValueAnimator` of anything. AndroidX's fragments try
  an animation resource as an animator first when its type is not named
  "anim", and take the view animation when that throws; Facebook's apps name
  the type of theirs "anim.2", so Messenger's fragments came in by an
  animator of 200 ms that animated nothing, and a fragment is resumed only
  once its animator ends, where a view animation lets it be resumed at once.
  The step of Messenger's first-run screen that asks to import the contacts
  opens its Bloks screen as it is made and learns it did in its `onPause`;
  paused by that screen before its animator was over, it was never resumed,
  so never paused, and on coming back it did not move on: the screen stayed
  until Back (0.1.0.673). The data app's step "animator-not-animation"
  inflates both kinds both ways.
- `megler/ResInflate.java`, a case, and `android/graphics/drawable/AnimatedRotateDrawable.java`,
  added: an `<animated-rotate>` is Android's `AnimatedRotateDrawable`, an
  `Animatable` that turns the drawable it wraps a step at a time round its
  pivot while it runs (a fraction of the bounds, or pixels; `framesCount`
  steps a turn, one every `frameDuration` ms, through the drawable's
  callback), from 0 when it is made visible, as Android's. The inflater knew
  no such element and made it a transparent `ColorDrawable`: Apple Music
  finds its download icon's layer by its id and casts it to `Animatable` to
  start it in `onPrepareOptionsMenu`, and ended there with a
  `ClassCastException` (0.1.0.826). The data app's step "animated-rotate"
  inflates one in a layer list, starts it, steps it and draws it turned.
  Every other element Android 9's `Drawable.createFromXmlInner` knows is
  inflated (`selector`, `animated-selector`, `level-list`, `layer-list`,
  `transition`, `ripple`, `adaptive-icon`, `color`, `shape`, `vector`,
  `animated-vector`, `scale`, `clip`, `rotate`, `animation-list`, `inset`,
  `bitmap`, `nine-patch`, `<drawable class="...">` and a class's name), but
  `animated-image`, which needs an animated image's frames that Megler's
  `ImageDecoder` does not decode: it is still the transparent drawable, said
  in the log.
- `megler/ResInflate.java`, a case: a `<drawable class="...">` is the class's
  drawable inflated by its own `inflate` with the element's attributes, as
  Android's `DrawableInflater` makes it (and one without the attribute is
  `InflateException`). The inflater made the object and skipped the element,
  so a drawable named so never saw its attributes; one named by its tag (a
  class's name as the element) was inflated already. The data app's step
  "drawable-class".
- `android/text/TextLine.java`, added: Android's hidden `TextLine`, its cache
  of three lines (`private static final TextLine[] sCached`) and the
  `obtain` and `recycle` that keep lines there, for the apps that reach into
  it by reflection -- the common workaround for the cache leaking the last
  texts drawn empties it. Megler's layouts do not use it. Apple Music's
  `com.apple.android.music.k.e` logged a `ClassNotFoundException` for it at
  every start (0.1.0.826). The data app's step "text-line".

- `android/app/Activity.java`, two methods: `initWindowDecorActionBar` makes
  the window's decor before it asks whether the window has an action bar, as
  Android's does. Whether there is a bar is the theme's to say, and the
  window reads its theme when its decor is made. Without this
  `getActionBar()` was null for an activity that asks for its bar before
  `setContentView` -- the usual order with ActionBarSherlock, whose
  `getSupportActionBar()` wraps `Activity.getActionBar()` on Android 4 and
  later. QuickShortcutMaker's About screen ended the app with a
  `NullPointerException` on it.
  And, a fault of the framework's own too, `getWindow` gives the window the manifest's
  `android:windowSoftInputMode`, which the framework's own file read and never used.
  And an activity that starts one of the app's activities for a result
  before its window is on the screen (in `onCreate`, `onStart` or
  `onResume`) leaves its window off the screen until it resumes again with
  the result, as `ActivityThread.handleResumeActivity` does
  (`mStartedActivity`, "willBeVisible"); `meglerVisible`, which `AppRunner`
  asks whether the activity below must be started again, says whether it was
  started and not stopped. The framework's own file showed the window after every
  `onResume`, so the window had the focus and lost it to the activity it had
  started, which Android never gives it. Asphalt 9's `MainActivity` starts
  its data installer from `onResume`, makes its native game only in
  `onActivityResult`, and calls that game from `onWindowFocusChanged`: it
  read at 0x34 and ended (package 262). The crash app's first activity starts
  one for a result from `onResume` and says what it heard, in order, once it
  has the focus: the result, then the focus, and nothing before. Not done:
  when the activity started for a result is floating (a dialog's theme),
  Android shows the one under it too; here its window waits as well, since
  a window added later would lie above the dialog.
  And the managed dialogs: `showDialog` makes a dialog once by
  `onCreateDialog(id, args)`, keeps it by its id, and prepares
  (`onPrepareDialog`) and shows it at each call; `dismissDialog` dismisses it
  (and throws for an id never shown, as Android does) and `removeDialog`
  forgets it. They did nothing: WhatsApp asks whether the phone number is
  right with `showDialog(21)` when one taps Next, and nothing came of it
  (package 479). The data app's "managed-dialog" step makes, shows again,
  dismisses, removes and makes again. `onDestroy` dismisses them, as
  Android's does.
  And the activity's other windows, its dialogs and popups (application
  windows and sub-windows; not system windows such as a toast, which outlive
  it): hidden while it is stopped and shown again when its own window is
  (`megler.ViewRoot.ownerStopped`, from `meglerStop` and `makeVisible`) --
  not drawn, no touches, keys or focus, still attached, told
  `onWindowVisibilityChanged` -- and removed once it is destroyed, with a
  line in the log (`ViewRoot.closeAll`, as `WindowManagerGlobal.closeAll`
  removes a destroyed activity's "leaked" windows). They were drawn all the
  while: WhatsApp's progress dialog of its phone number screen stayed in the
  list of windows after that screen had gone, and showed through the screens
  after it (package 481). The data app's "dialog-of-stopped" step hides a dialog,
  shows it again and removes it.
- `megler/AppRunner.java`, `startActivity` with `FLAG_ACTIVITY_CLEAR_TOP` for
  an activity already in the stack, as Android does it. The activities above
  it go. Then, when its launch mode is standard and the intent has no
  `FLAG_ACTIVITY_SINGLE_TOP`, it goes too and the activity is started again
  with the new intent; otherwise it is brought back (`onRestart` and
  `onStart` when it was stopped) and hears `onNewIntent`. It is found by its
  class, as Android compares `realActivity`, so an activity started through
  an alias is found by an intent that names the activity. The framework's own file kept
  the old activity whatever its mode, gave it the intent by `setIntent`
  alone, and called its `onActivityResult(-1, RESULT_CANCELED, null)`, which
  Android never does. Instagram 333's signed-out screen, brought back so after
  it had downloaded its Russian strings, finished on that, and with no
  activity left the app ended with status 0. The crash app's first activity,
  started through an alias, goes through both cases with `Top` before it
  starts the activity that throws: a new first activity for the flag alone,
  `onNewIntent` with `FLAG_ACTIVITY_SINGLE_TOP`, and no result it did not ask
  for. An activity that is finishing is passed over, as Android passes over
  finishing records, and one finishing below a finished top one is not brought
  back. And `Activity.isTaskRoot` is Android's: the lowest activity of the
  stack that is not finishing (it was "started by none"). Instagram's launcher
  activity starts its main activity and finishes; the main activity, not the
  root by the old rule, finished in its `onCreate` ("is not the root"), and the
  launcher's second start with `FLAG_ACTIVITY_CLEAR_TOP` brought that finishing
  one back (`onRestart`, `onStart`), which failed for the state its `onCreate`
  never made ("Required value was null", package 561). The crash app's
  `Trampoline`, started as First finishes, is the root, and its `Main`, started
  twice so, finishes in `onCreate` and is never started.
  An activity that finishes and gives its place back to the one below is
  hidden at once (its windows not drawn and given no input,
  `ViewRoot.finishedHidden`), and stopped and destroyed only after the next
  frame, when the main thread is idle, ten seconds at most, as Android stops
  a finishing activity once the next one is visible and its thread reports
  idle. It was destroyed in the message that brought the one below back, and
  what it had begun as it finished was cut off: Pyaterochka's sign-in saves
  the address it was sent back to through DataStore from a coroutine of its
  `lifecycleScope` and finishes, and the edit, which DataStore runs on the
  main thread a message later, never ran ("No responseUri present", 576).
  The crash app's `Gate` posts work from its `onPause` as it finishes, which
  finds it not destroyed.
  And an intent for the phone's home screen, `ACTION_MAIN` with
  `CATEGORY_HOME` (an app sending itself home), sends the app to the back as
  `moveTaskToBack` does (`AppRunner.isHome`): the launcher coming in front
  on Android is Windows' Start coming in front here, and nothing of the app
  finishes. There was no home: the intent found the app's own launcher
  activity, because the manifest's filters were matched without their
  categories (`megler.Manifest.matches` now wants every category of the
  intent in the filter, as `IntentFilter.matchCategories`). Facebook's Back
  on Facebook Lite's sign-in screen and on Messenger's first-run screen goes
  home through its launcher of activities of other signatures
  (`DifferentKeyIntentScope`); it removed that one as its own, found nothing
  else ("No matching different-signature components", twice), and went on as
  without a home: Facebook Lite ended its process at its sign-in screen's
  Back (status 0, three runs of a user's on 673), and Messenger finished its
  first-run screen (`NeueNuxActivity`), its main activity below finished as
  well, and the app ended. The hello app's third Back goes home so (none of
  its own activities is the home) and the app goes to the back; the data
  app's step "intent-categories" resolves the home, the launcher's intent and
  an unknown category.
  And `Activity.finishAffinity` finishes the caller and the activities under
  it of its task affinity (`android:taskAffinity`, now read with the manifest:
  the application's, the package's unless it names another, none for an
  empty one) together, as `ActivityStack.finishActivityAffinityLocked`: all
  are finishing before the first goes, so none is resumed on the way, and the
  first one down of another affinity stays and comes back if the top went.
  They were finished one by one, each the top in its turn, and the one under
  each was resumed before it went too. Messenger's first-run screen finishes
  so on Back when it finds no home: its main activity, resumed for that
  moment, asked for the first-run screen again (Messenger looks for a pending
  first-run at every resume) and finished, and the screen it asked for
  finished in `onCreate`, the first not destroyed yet (673). The crash app's
  `Trampoline` starts `Away` and `AwayTop`, of an affinity of their own;
  `AwayTop` finishes it, `Away` is not resumed, and `Trampoline` comes back.

- `android/app/Activity.java`, `getCallingActivity` and `getCallingPackage`:
  who started the activity for a result, which its `setResult` answers, and
  nobody when it was started without one, as on Android; they named whoever
  started it. Android 14's `getLaunchedFromPackage` and `getLaunchedFromUid`
  name the app itself for an activity it launched, for a result or not. The
  crash app's `Gate`, started for a result, has `First` for its caller; its
  `Top`, started without one, has none.

- `android/app/Activity.java`, `getReferrer`: who started the activity, as
  Android says it -- the intent's `Intent.EXTRA_REFERRER` where it is a `Uri`,
  else its `EXTRA_REFERRER_NAME` parsed, else `android-app://` and the package
  that started it, which Android's `ActivityThread` hands `Activity.attach`.
  That is the app's own for an activity it started, and kept while an
  activity hears a new intent of the app's (`onNewIntent`). For the activity
  the shell starts for the user's tap on the app's tile it is the system's,
  `android-app://android` (`megler.AppRunner.SHELL_REFERRER`): on Android the
  launcher's package is named, and Windows' Start is no Android package; the
  platform's own name is one every app can see. An activity made again in
  its place keeps it. And `onProvideReferrer`'s `Uri` goes into the intents
  of the activities an activity starts (`Intent.EXTRA_REFERRER`), as
  `Instrumentation.execStartActivity` puts it. `getReferrer` was a stub's
  null: Device Info HW 5.27.1 keeps `getReferrer().getAuthority()` in its
  `DeviceInfoActivity.onCreate` (`b1.J.g`) and ended at its start on a
  `NullPointerException` (a Lumia 950, 0.1.0.681). The crash app's
  activities say theirs (the first `First` the system's; `Gate`, before and
  after it is made again, `Top` and the second `First` the app's; the second
  `Top` and `Trampoline` what the second `First` provides; `Away` the name
  `Trampoline` gives, a `String` under `EXTRA_REFERRER` passed over), and
  the screen app's launcher activity the system's at each of its four makings.

- `ActivityThread.getInstrumentation()` exposes the process instrumentation.
  An app can replace `mInstrumentation` during `attachBaseContext` to wrap
  its Application `onCreate`, Activity creation, and lifecycle callbacks.
  Hosted microG activities and system screens keep platform callbacks.
  This does not route `execStartActivity`, providers, or separate-process
  Applications through the replacement.

- `ResultReceiver` parcels its Binder callback endpoint and dispatches incoming
  results on the owner's Handler, if supplied. `ComponentName`, `UserHandle`,
  `Rect`, `RectF`, `PointF`, `Insets` and `SizeF` support direct value round trips
  through `writeToParcel` and `CREATOR`. These creators do not extend the
  shared Binder transport's allowlist for values sent inside containers.

- `android/widget/LinearLayout.java`, four statements: what a child with a
  weight and a size of 0 is given when the layout's own size is not exact.
  Android has two rules. For an app written for Android 7 or later the space
  to share is what is left plus what those children took when first
  measured, and each gets its share alone. For an older app
  (`mAllowInconsistentMeasurement`, targetSdkVersion 23 or less) the space to
  share is what is left, and each gets what it measured plus its share. The
  framework's own file shared the first rule's space by the second rule's sum, so such a
  child got what it measured twice over: the frame under a dialog's title was
  twice the height there was, appcompat's dialog laid its message out at
  full length and put the buttons below the screen, and Apktool M's first
  dialog could not be answered. Both rules are Android's now, chosen by the
  app's targetSdkVersion. They differ visibly in a row of tabs with no limit
  on its width (a tab strip in a `HorizontalScrollView`): the old rule leaves
  each tab as wide as its label needs, the new one makes them all the
  average. QuickShortcutMaker 2.5.0 says it is written for Android 10, so its
  four tabs are each a quarter of what the four labels need, and the longest
  label is cut; by Android's code that is what Android does with this APK.

- `megler/ViewRoot.java`, three calls and a field, and no fault of the
  framework's own: `doFrame` tells the driver where a frame's phases begin and how
  much of the screen it drew, for the frame meter ("The frame meter", above).
  And a window's dirty rectangle, which `drawAll` draws alone, with the tests'
  check of it ("Drawing only what changed"). And `keyFocus`, the focused
  view of the window that keys go to, for the next file's log line. And,
  this time a fault of the framework's own, what the keyboard does to a window: its
  `softInputMode` decides, as on Android ("The keyboard"). The framework's own file
  placed every dialog by gravity in the part above the keyboard without
  fitting it there, gave dialogs the keyboard as an inset, and resized every
  activity. And the frame of the insets it makes (`computeInsets`), for
  `WindowInsets.getFrame` (below): the screen's size for an activity's
  window, a dialog's or popup's own once laid out.
- `megler/DecorView.java`, one method: `dispatchApplyWindowInsets` sets the
  content stack's margins only while the stack is still the decor's own
  child with the decor's layout parameters. An app may take the decor's
  content out, put it in a view of its own and put that view in the decor
  -- the old way to have a navigation drawer over the whole window, which
  VK mp3 mod does with a `DrawerLayout` -- and Android's decor then leaves
  that content alone. The framework's own file cast the stack's parameters to
  `FrameLayout.LayoutParams` whatever they were, and VK ended at its first
  layout after signing in (package 271). The data app's step after the
  dialog fragment moves a dialog's content so and lays it out.
- `megler/InputMethods.java`: only what `deliverPending` writes in the log.
  What it does with the keyboard's text is the framework's own, unchanged
  ("The keyboard": where typed text went). This is for diagnosis; the
  framework's own file has no fault here.
- `android/view/View.java`, the invalidations and one statement of
  `drawFromParent`: each invalidation passes its rectangle up to the window,
  clipped on the way, and a child outside a partial frame's clip is not
  drawn. The framework's own file asked for the whole window each time, which the window
  then drew whole. (`megler/Gfx.java.members` adds `bmDiffer`, the tests'
  comparison of two bitmaps in C.)
  And `setScrollContainer`, which the framework's own file dropped: `isScrollContainer`
  now says what was set, which decides an unspecified `softInputMode`.
  And, with `megler/ViewRoot.java`'s `ScreenCanvas`, the size a view's canvas
  says while the view draws (a fault of the framework's own, counted as one): on
  Android a view draws into a display list of its own size (hardware
  acceleration is on for every app written for Android 4 or later), so
  `canvas.getWidth()` and `getHeight()` in an `onDraw` or a `dispatchDraw`
  are the view's. Here every view draws into the screen's one canvas, which
  said the screen's size everywhere. Now `drawFromParent` has it say the
  child's size while the child draws, and `ViewRoot.drawWindows` the
  window's while its views draw; anything else of the canvas is the
  screen's. VK mp3 mod's QR scanner frame (`Path.java` below) rounds its
  corners with a rounded rectangle of the canvas's size and draws a marker
  at each corner in a layer of that size, turned about its middle: with the
  screen's size it rounded the screen's corners, drew its markers off the
  screen and made a layer of the whole screen for every picture of the
  camera. The camera test app's frame logs the size its canvas says, which
  the test wants to be the frame's, and the test finds its bottom corners
  white.
  And now each view does draw into a display list of its own (a RenderNode's,
  which the core plays on the graphics processor), and is hardware
  accelerated as Android's are: `View.isHardwareAccelerated()` is true for a
  view attached to a window, and so is `isHardwareAccelerated()` of the canvas
  its list is recorded on. Compose then keeps each graphics layer as a
  RenderNode whose alpha, translation and scale change without its content
  being drawn again; on a canvas that said it was not, it drew every layer's
  content into its view's list, the layer's properties with it, and a fade or
  a scroll that only changed those left Spotify's screens black. A view
  without a list of its own (a WebView, a SurfaceView, a TextureView) draws
  on a canvas that says it is not (`RecordingCanvas.meglerSoftware`):
  Chromium's WebView draws its page into a bitmap only then. The flag
  `no-view-lists` turns both off. The data app's step
  "hardware-accelerated" checks the view, its list's canvas, a SurfaceView's
  and a bitmap's. (A WebView whose page is drawn through the draw functor
  says it is: "The WebView".)
  And the window's frames are drawn and shown by a render thread, as
  Android's RenderThread draws what the UI thread recorded:
  `megler.ViewRoot.drawAll` records a frame -- every window, the part of the
  screen it changes cleared -- on a recording canvas
  (`Canvas.meglerRecordFrame`), the views' lists by reference, and hands it
  over (`Gfx.frame`, `mg_java_gfx.c`); the render thread plays it onto the
  screen's canvas, which only it draws on, and has the shell show the screen,
  while the main thread goes on with its next frame. One frame is handed
  over at a time: before the next, the main thread waits for it to be drawn
  (`Gfx.frameWaitDrawn`; its showing may go on, and the render thread takes
  the next once it is shown) and then gives the core the nodes' properties
  that changed (`RenderNode.meglerSyncAll`; drawing on the screen did that
  before, and a recording does not) and walks them. Through 0.1.0.877 it waited
  for the frame to be shown, and Facebook's main thread waited for presents
  of 11.6 to 18.4 ms that wait for the graphics processor; Android's UI
  thread waits for its RenderThread to take the next frame up, not for the
  processor. The natives' test `test_handover` holds a present and hands the
  next frame over meanwhile. What a frame draws is kept by its list (nodes, lists,
  bitmaps, shaders are counted references), and a node's properties are read
  under the lock their setter takes. Before, the main thread drew every list
  onto the screen and waited for the shell's present itself: Spotify's spent
  26% of its time drawing lists and 62% presenting, 27 ms a frame, of which
  its own Java was 10. The log says "gfx: the render thread" every five
  seconds: frames, the time drawing the lists and showing each, the time
  from a frame's hand-over to its drawing begun, and how long the main thread
  waited for the frame before to be drawn. The render thread runs above normal, as Android's top app's
  RenderThread runs above the app's ordinary threads (hwui's
  PRIORITY_DISPLAY, raised with the UI thread by ActivityManager): at normal
  it waited behind Facebook's own threads, which it puts above normal, and
  the main thread waited 830 to 870 ms in five seconds for frames it had
  handed over (the HP Elite x3, 0.1.0.877). The flag `no-render-thread` draws
  and shows each frame on the main thread.
  And `dispatchDetachedFromWindow` leaves the view's `View.animate()`
  animation running, as Android's does: the framework's own cancelled it,
  which told its listener the animation's end inside whatever took the view
  out of the window. RecyclerView's layout removes a stale child it has
  taken from its scrap with `removeDetachedView` and then unscraps it
  (androidx's `Recycler.tryGetViewHolderForPositionByDeadline`); the item
  animator's listener, told the end in between, had recycled the child
  already (`removeAnimatingView`: no longer a child, so unscrapped), and the
  unscrap met null. Spotify's Now Playing carousel, whose covers its item
  animator fades out through `View.animate()`, ended so at a track change
  (0.1.0.678: a `NullPointerException` on `p.t7y0.n(Lp/c8y0;)V`, the
  recycler's `unscrapView`, in `p.t7y0.m` under `CarouselLayoutManager`'s
  `onLayoutChildren`). The data app's step "detached-animator" does that
  with a list of its own in the window: nothing is heard inside the removal,
  the child is still in the scrap after it, and the fade goes on to its end
  and is told then, once.
  And a view hears whether it is shown, `onVisibilityAggregated`, as
  Android's (7 and later) tells it: true at its attach to the window where it
  is shown, false at its detach, and the subtree of a view whose visibility
  changes in a window through `dispatchVisibilityAggregated` (`ViewGroup.java`
  tells its visible children); View's own makes its background and
  foreground visible or not, ImageView's its picture. Nothing called it: no
  drawable heard that its view had left the window. Facebook's network
  drawables let their pictures go only at `setVisible(false)`, and Messenger's
  log had 124 lines "AsyncDrawable with url ... wasn't hidden before it was
  GC'd" (0.1.0.683); Litho's `LithoView` takes its visibility hint from it.
  The data app's step "visibility-aggregated" hides a picture and a
  background with their parent made `GONE` and taken out of the window.
  And a view clipped to its outline (`setClipToOutline`, as androidx's
  `CardView` clips itself to its rounded background) and drawn through a
  list of its own is clipped by that list's node, as Android's `RenderNode`
  clips it (`setOutline`, `setClipToOutline`; `RenderNode.meglerViewOutline`
  in the overlay tells the core only of an outline that changed). The
  outline is worked out as the view's list is recorded, when its
  background's bounds are its size (`drawBackground`), as Android rebuilds it
  after `setBackgroundBounds`, and again whenever the list is recorded again:
  a new size, a new background, the background invalidating itself,
  `invalidateOutline`, `setOutlineProvider`, `setClipToOutline`. It was a clip
  in the parent's list, worked out by `drawFromParent` before the view's own
  list was recorded and kept as long as the parent's list was. WhatsApp's
  first screen (2.26, `com.whatsapp.registration.app.EULA`) gives the card
  that holds its "Accept and continue" button a plain colour from its
  `ScrollView`'s global layout listener, after the layout and before the
  first frame (`CardView.setCardElevation(8)`, `View.setBackgroundColor`):
  the new `ColorDrawable` had no bounds when the parent recorded the card, the
  outline was a rectangle of nothing, and the card and its button were never
  drawn, scrolled to or not (0.1.0.685, a Lumia 650, whose frame walk never
  reached the button's node). A view with no list of its own,
  or blurred (Android clips the blurred picture to the outline, not what is
  blurred), is clipped by its parent as before, its background's bounds made
  its size first. The test app `scroll` makes that screen, a `ScrollView`
  over a column taller than it with two such cards just below its bottom
  edge, one given its plain colour so: both are drawn once the app scrolls to
  them, with the frame walk and with the flag `no-node-damage`.

  `isShown` is Android's too: a view without a parent is shown only as the
  root of its window. RecyclerView takes its rows out of itself for each
  layout (`detachViewFromParent`: still attached, no parent), puts back
  those it keeps (`attachViewToParent`) and removes the others
  (`removeDetachedView`). Megler took a row out of its list for a shown one,
  so a row removed so heard that it was not shown as it left the window,
  where Android tells it nothing, and a row's own visibility changed while
  it was out was told to it; and putting a row back told nothing, where
  Android's `attachViewToParent` (7 and later) tells the list and its
  visible rows whether they are shown -- a row that was out when its list
  was shown again hears it then. Litho's `BaseMountingView`, with Facebook's
  `enableCheckVisibilityAggregated`, takes `onVisibilityAggregated(false)`
  for `setVisibilityHint(false)`: it mounts nothing more until it hears true,
  and at its detach it keeps what it has mounted (only unbinding it) where
  it unmounts it when it has not been told so. Messenger's chat list and its
  stories are such views: once 0.1.0.685 made views hear
  `onVisibilityAggregated`, no chat row showed its picture and story circles
  went and came back (Messenger 586 on 0.1.0.687, the Lumia 650; 0.1.0.683
  showed every row's but the first). The data app's step
  "visibility-scrap" takes a list's rows out and puts them back as
  RecyclerView does and checks what each row hears.
- `android/widget/ListView.java.members`: `findViewTraversal` and
  `findViewWithTagTraversal` look in the list's header and footer views too,
  as Android's do -- a header added with `addHeaderView` is no child of the
  list before a layout puts it on the screen, nor once it has scrolled off.
  WhatsApp 2.26's contact and group info (`ContactInfoActivity`,
  `GroupChatInfoActivity`) ended as they started: `ChatInfoLayoutV2` adds its
  layout to the list as a header and the activity asks `requireViewById` for
  its `ViewStub` `media_card_stub` at once ("ID does not reference a View
  inside this Activity", 0.1.0.825). The data app's step "list-header-views".
- `megler/KeyStoreProvider.java`, one method, and Megler's circumstance
  rather than a fault of the framework's own: `PairGen.generateKeyPair` takes another
  provider's key pair generator from its service, because
  `KeyPairGenerator.getInstance(algorithm, provider)` refuses the system's
  BouncyCastle for RSA and EC, and BouncyCastle is what has them while
  conscrypt's native library is not in the root ("On libcore").
- `android/media/MediaCodecList.java`, one method, Megler's circumstance
  again: every decoder is listed only when `megler.MediaCodecNative.supported`
  says its type can be decoded (the framework's own file listed H.264, AAC and MP3
  always and asked only for HEVC). The list must be what `MediaCodec` can
  make, and here that is whatever the shell's decoders are
  (`megler_codec_host`: Media Foundation's on a phone, "Decoders for
  MediaCodec" below), which a phone may lack one of. With no decoder at all
  the list is empty, which Android allows: an app finds none and
  `createDecoderByType` throws `IOException`. The framework's
  `MediaCodec.createDecoderByType` still says in that message that Megler
  decodes H.264, HEVC, AAC and MP3.
- `android/media/MediaCodec.java`, one rule, and a fault of the framework's own: an
  input buffer goes back to the app (`dequeueInputBuffer`, or the
  `Callback`) only while fewer outputs wait to be released than a phone's
  decoder has buffers for (eight pictures, sixteen blocks of sound); else it
  is held until `releaseOutputBuffer` brings them below that. The framework's
  own file handed every buffer back as soon as it was decoded, so the decoder never
  filled, and ExoPlayer, which feeds a renderer for as long as it is given
  buffers and has samples (up to fifty seconds of them), would have decoded
  everything it had loaded in one turn of its loop and kept every picture
  until its time. The NDK's decoder here (`ndk/mg_media.c`) had learnt the
  same from Unity.

- `android/preference/PreferenceActivity.java`, the largest: the activity's
  content and preference headers. Android's `onCreate` sets a layout in which
  the list (`android.R.id.list`) lies three layouts deep, and apps rely on it
  (`findViewById(android.R.id.list).getParent().getParent().getParent()` is
  how a `PreferenceActivity` is given a toolbar); the framework's own file had no list
  until asked. And `loadHeadersFromResource` was empty, so a settings screen
  made of headers -- the usual kind from Android 3 to 9 -- was an empty list.
  Now the headers are read, listed in the platform's row layout, and opened
  as Android opens them on a phone (the same activity again with
  `EXTRA_SHOW_FRAGMENT`). Apktool M's Settings ended the app on the first and
  was empty on the second; it shows its seven headers and their screens.
  Not done: two panes, bread crumbs.
- `android/preference/SeekBarPreference.java`, a class the framework's own
  package did not have. Android hides it from an app's code and still makes
  it for a preferences file that names it (`<SeekBarPreference android:max=
  "100" android:defaultValue="60"/>`), as it makes any class of the package
  by its tag; here the tag ended the screen with "InflateException: ...
  ClassNotFoundException: android.preference.SeekBarPreference" -- spacedesk's
  compression settings, on a Lumia 950 (0.1.0.679). It is Android 9's class
  on this package's `Preference`: an int from 0 to `android:max` (0 with no
  maximum, as Android's) kept under the key, the default written when the
  screen has no value yet; the row is `Preference`'s with a `SeekBar` under
  the title (or the bar of the app's own `android:layout`); a drag is told to
  the change listener once, when the finger lifts, and a refusal puts the bar
  back; a key's step is told at once. The data app's step
  "seekbar-preference" makes a `PreferenceFragment`'s screen from such a file
  and does all of that with touch events on the row's bar. Not done: the
  value of a preference that is not persistent across a recreated activity
  (the package saves no hierarchy state). Not tried in spacedesk itself.

- `android/util/Xml.java`, the class names of `newPullParser` and
  `newSerializer`. The framework's own file asked only for Android 10's names of kXML's
  classes, `com.android.org.kxml2.io.KXmlParser` and `KXmlSerializer`.
  Android 9's libcore (`core-libart.dex`) names them `org.kxml2.io.*`, so
  every `Xml.newPullParser()` threw an `AssertionError` of a
  `ClassNotFoundException`. MX Player 3.3.1 makes one at its start and ended
  there on the phone (0.1.0.207). The overlay asks for Android 9's name first,
  then Android 10's. The data app's step "xml" writes a small document with a
  serializer and reads it back with a pull parser, both through
  `android.util.Xml`. A search of `core/framework` for other names that differ
  between Android 9 and later (`com.android.org.*`, `libcore.*` and the like,
  in `Class.forName` and string literals) found no other.

- `android/content/res/AssetFileDescriptor.java`, `getParcelFileDescriptor()`.
  What `AssetManager.openFd` and `openNonAssetFd` give (the APK's file,
  opened anew for each call, and where in it a stored entry starts) was made
  from a plain `FileDescriptor`, and `getParcelFileDescriptor()` returned
  null. On Android every `AssetFileDescriptor` has one, and code takes the
  number from it: Chromium's `ApkAssets.open` (Brave 1.97) calls
  `getParcelFileDescriptor().detachFd()` to map `icudtl.dat` and its `.pak`
  files out of the APK, and ended in a `NullPointerException` that its native
  side makes fatal. Now one is made on the first call. It owns nothing:
  closing it, or the `AssetFileDescriptor`, leaves the descriptor open, as
  `close()` always has here; whoever detaches the number may close it. The
  core had a fault on the same path: a path from the APK's root, which
  `openNonAsset` and `openNonAssetFd` pass with a leading "/", was looked for
  under `assets/` (`core/src/drivers/mg_java.c`, `asset_name`), so neither
  found what it was asked for.
  The data app's step "asset-fd" opens `resources.arsc` (stored) with
  `openNonAssetFd`, detaches the number from its `ParcelFileDescriptor`
  and reads the table's header where the entry starts.
  `getLength()` returns the declared range when present, otherwise the
  size of the open regular file obtained through libcore `fstat`. Moving
  or unlinking the path does not change which file is measured; a pipe or
  closed descriptor still has unknown length. `getDeclaredLength()` does
  not change, and media playback and bounded asset streams use the
  declared value.

- `android/content/res/AssetFileDescriptor.java`, `getLength()`, and
  `android/os/ParcelFileDescriptor.java`, `getStatSize()`. Where no length
  was declared (-1: a whole file, as `ContentResolver.openAssetFileDescriptor`
  gives a `file://` or a `content://` URI's) `getLength()` is the size of the
  file the descriptor is of, as Android's -- `getStatSize()`, which now asks
  the descriptor (`Os.fstat`: a regular file's or a link's size, -1 of a
  socket or a pipe) and was the length of the file `open()` was given and -1
  for every descriptor made another way. `getLength()` gave the declared -1.
  `getDeclaredLength()` is still what was declared, and `MediaPlayer` and
  `SoundPool`, which play "to the end" for -1, go by it. Files by Google
  checks each file it has copied by `getLength()` of the source: moving a
  folder out of `/sdcard/DCIM` -- one of the phone's own folders, which
  nothing is renamed out of (`EXDEV`, "Failed to rename file"), so the app
  copies -- every copy was called failed ("Failed to copy the file"), the
  empty `.nomedia` too, and nothing was moved (0.1.0.699). The data app's step
  "link-move" moves a folder of three files out of `/sdcard/Movies` so: the
  rename refused, each file copied through the resolver and its length
  compared, the sizes of a file's and a socket's descriptor, and an asset's
  declared length.

- `android/app/ActivityManager.java`, `RecentTaskInfo`, which
  `AppTask.getTaskInfo()` returns: the fields it has from `TaskInfo` on
  Android 10 and later (`taskId`, `isRunning`, `numActivities`, `baseIntent`,
  `baseActivity`, `topActivity`, `origActivity`), filled from the activities
  as they are -- one task, id 1, as `Activity.getTaskId()` says, the first
  activity started at its root and the last on its top (`meglerBase()` above).
  The framework's own had only `id`, and a field a class lacks is a
  `NoSuchFieldError`, which nothing catches: Brave 1.97's
  `ChromeTabbedActivity.onCreate` reads `baseActivity` of its task and ended
  there under qemu. `mg_tests --dvm-link` over Brave's two DEX files names
  four fields of `RecentTaskInfo` (these), `TextUtils.CHAR_SEQUENCE_CREATOR`
  (there, of another type) and `ColorSpace.Named.OK_LAB` (Android 16) as the
  fields it names and the framework lacks. The data app's step "tasks" reads
  its own task so.

- `android/app/ActivityThread.java` and `megler/AppRunner.java`: Android's
  hidden fields that hold the process's `ActivityThread` and `Application`,
  `sCurrentActivityThread`, `mInitialApplication` and `mAllApplications`,
  which code with no `Context` reads by reflection as well as the methods.
  `AppRunner` puts the Application in them once it has made and attached it
  (`ActivityThread.meglerApplicationAttached`), after its `attachBaseContext`
  and before its providers and its `onCreate`, as Android's
  `LoadedApk.makeApplication` and `handleBindApplication` put it;
  `currentApplication()` and `getApplication()` answer from
  `mInitialApplication`, as Android's do, null in `attachBaseContext`
  (`currentPackageName()` answers from `mBoundApplication` there, and
  `getSystemContext()` from the process's base context, as Android's system
  context is there all along). Megler put it there before `attach` until
  0.1.0.781: Mir Pay's protection (the `JNI_OnLoad` of the code it unpacks,
  from `attachBaseContext`) checks that `mInitialApplication` is null before
  it puts its own Application there, and took its error path (120) with
  Megler's in it, after which its `onCreate` read through a null pointer.
  Tuya Smart's library loader (`ThingLibraryLoader.getContext`) reads
  `currentActivityThread()`'s `mInitialApplication` on a worker thread while
  the Application starts: there was no such field (`NoSuchFieldException`
  in its log), it had no `Context`, and the thread ended on "context is
  null" (0.1.0.673). The data app's Application (`DataApplication`) asks so
  on a thread of its own in its `onCreate`, and the step
  "activity-thread-application" checks what it found and every other way,
  and what its `attachBaseContext` found (no Application anywhere, a system
  context).

- `android/app/LoadedApk.java` (in place of the generated stand-in, an empty
  abstract class), `android/app/ActivityThread.java`,
  `android/app/Application.java` and `megler/AppRunner.java`: the process
  bound to the app's package as Android's `handleBindApplication` binds it,
  before the Application is made (`ActivityThread.meglerBind`):
  `mBoundApplication`, an `AppBindData` with the package's `LoadedApk` in
  `info`, the process name, the `ApplicationInfo` and the app's providers;
  `mPackages`, `peekPackageInfo` and `getPackageInfoNoCheck`; the
  `LoadedApk`'s fields and getters as Android's (`mPackageName`,
  `mApplicationInfo`, `mAppDir`, `mResDir`, `mDataDir`, `mLibDir`, the data
  directories' files, `mSplitAppDirs`, `mDefaultClassLoader` -- the
  PathClassLoader -- and `mClassLoader`, the component factory's, its factory,
  `mResources`, and `mApplication` once the Application is made and
  attached); `Application.mLoadedApk`, as `attach` sets it. The providers are
  installed from `mBoundApplication.providers` once the Application is made,
  as `handleBindApplication` installs them (an app that took them out has
  none installed), and the private `installContentProviders(Context, List)`
  installs the ones given. Mir Pay's protection library reads
  `mBoundApplication.info.mClassLoader` and the `LoadedApk`'s strings through
  JNI in its `JNI_OnLoad`, from `attachBaseContext`: the field was not there,
  and `JNI_OnLoad` answered -1206 (0.1.0.766; docs/NFC.md, "Mir Pay"). An
  app's own value put in `mClassLoader` is kept for whoever reads it;
  Megler's own code takes the class loader from `AppRunner`.
  `makeApplication`, the receivers' and services' dispatchers and the split
  loader are not there. The data app's Application asks for them from its
  `attachBaseContext`, and the step "activity-thread-bound-application"
  checks what it found and the fields afterwards.

- `android/app/Instrumentation.java` (in place of the generated stub),
  `android/app/ActivityThread.java`, `android/app/Activity.java` and
  `megler/AppRunner.java`: the process's `Instrumentation` in
  `ActivityThread`'s hidden field `mInstrumentation`, and asked as Android
  asks it. The Application is made and attached by its `newApplication` and
  started by its `callApplicationOnCreate`, the app's activities are made by
  its `newActivity`, and each step of an activity's life goes through its
  `callActivityOn...` (create, post-create, start, restart, resume, pause,
  stop, destroy, new intent, save and restore state) -- through the one in
  the field at that moment, so one an app puts there is the one asked from
  then on. TikTok Lite's "mini" app puts its own there
  (`ActivityDispatchService`) to make an activity of its own for the name
  of one whose class is in a feature module it does not have yet: there
  was no such field (`NoSuchFieldException: mInstrumentation`, 0.1.0.699).
  The activities of the Google Play services hosted and Megler's own
  system screens are other processes' on Android and keep to the
  platform's `Instrumentation`. Not there: `Activity.mInstrumentation` and
  `execStartActivity` (starts do not go through it), the Applications of
  an app's other processes and its content providers. The data app's steps
  "activity-thread-instrumentation" and, at the harness's F10,
  "instrumentation-replaced" check the field and an `Instrumentation` put
  in it.

- `android/app/DialogFragment.java`, in place of the generated stub, whose
  `show()` did nothing: `onCreateDialog` was never called and `getDialog()`
  was null. VK mp3 mod's sign-in, when VK asks for a confirmation code, shows
  `AuthCheckFragment`, a `DialogFragment` whose `onCreateDialog` builds an
  `AlertDialog` with the code's field, over `TransientAuthActivity`, whose
  window has nothing else: a black screen, and nothing more happened (the
  flag `trace-calls-...` showed `Auth.doAuth` answering 4, "open the
  browser" with type 2fa, and `open2FA` returning at once, package 261). Now
  Android 9's class over the framework's own `FragmentManager`: `show()` adds the
  fragment with no container and commits; the dialog gets the fragment's
  view if it made one, is shown in `onStart`, hidden in `onStop`, dismissed
  with the fragment's view; `dismiss()` takes the fragment away, by its back
  stack entry where `show(FragmentTransaction, String)` put it on one. Where
  the framework's `FragmentManager` differs, so does this: it never asks a
  fragment for its layout inflater, so the dialog is made in
  `onActivityCreated` (and by `onGetLayoutInflater` for whoever asks), and it
  calls `onDestroyView` only for a fragment with a view, so `onDestroy`
  dismisses a dialog still there. The data app shows one after its popup:
  `onCreateDialog` called once, the dialog showing with its field, the
  fragment found by its tag, and both gone after `dismiss()`.

- `android/view/WindowInsets.java`, `getFrame()` (Android 16): the size of
  the window the insets are relative to, which `megler/ViewRoot.java` gives the
  insets it makes. The insets carry it through copies, consuming, replacing
  and the `Builder` (whose `setFrame` the generated stub ignored); insets
  nobody gave one have 0 x 0. The framework's own generated stub returned null.
  Chromium asks every `WindowInsets` for its frame and catches the
  `NoSuchMethodError` an Android before 16 gives; here the method was there,
  returned null, and the `NullPointerException` that followed in a listener
  of `onApplyWindowInsets` ended Brave 1.97 at its first layout. The data
  app's content view logs the frame of the first insets it is given (by
  reflection: the app is built against API 29), and the test wants a size
  there (480x800 under qemu). A stub of a later API that returns null where
  the platform never does is a fault of this kind wherever an app calls it
  without asking the version first; this is the one a run has met.

- `android/view/ViewGroup.java`, one statement of the constructors' `init()`:
  the flag that says a group does not draw itself is set directly
  (`View.meglerWillNotDraw`, which the overlay's `View` adds), as Android's
  `ViewGroup` sets it, where the framework's own file called `setWillNotDraw(true)`.
  That method is public and not final; called from the constructor it runs a
  subclass's override before the subclass's own constructor has set
  anything up. Chromium's `CompositorView` (Brave 1.97) overrides it to pass
  the call on to its surfaces, made later in its constructor, and the
  browser's main activity ended inflating its layout with a
  `NullPointerException` there. The data app's step "viewgroup-flag" makes a
  `FrameLayout` whose override needs a field of its own: it is not called,
  and the group does not draw itself.
  And `addViewInner` gives a child its layout parameters through the child's
  own `setLayoutParams`, as Android's does (`addViewInLayout(.., true)` alone
  sets the field): the framework's file set the field for every child, so a
  view's override never ran as the view was added or inflated. Citymapper's
  `BottomSheetContainerView` (11.60) puts its behavior into the
  `CoordinatorLayout` parameters it is given there, its layout naming none,
  and the fragments inside it, which look for that behavior as their views
  are created, ended the app with "Not inside a bottom sheet" (0.1.0.690).
  The step "add-view-params" adds a view that writes down each
  `setLayoutParams` with parameters, with none, with another group's, in a
  layout, and inflates one.
  And `cleanupLayoutState` takes a view's layout request back
  (`PFLAG_FORCE_LAYOUT`), as Android's: the generated method did nothing.
  Compose's `AndroidViewsHandler`, the parent of every view a Compose screen
  holds, calls it on itself in a `requestLayout` that does not go on to
  `View`'s, so that the next request of a held view reaches it again; a group
  that kept its request did not hear them. The step "cleanup-layout-state"
  has such a group hear each request of its child.

- `android/widget/TextView.java`, the cursor's and the selection handles'
  drawables (API 29): `getTextCursorDrawable` gives what the style or
  `setTextCursorDrawable` set, else a stand-in made once (2 dp wide, in the
  text's colour); `getTextSelectHandle`, `Left` and `Right` give what was set,
  else a stand-in 22 dp square; their setters keep what they are given. The
  framework's own getters returned null, which Android's never do for an
  `EditText` of a platform theme, and its setters dropped what they were
  given or kept an `Integer` the getter cast to a `Drawable`. Chromium's
  omnibox (Brave 1.97) tints all four with `mutate().setTint(...)` and the
  browser's activity ended there. Nothing draws them here; the cursor is
  drawn as before. The data app's step "text-drawables" asks an `EditText`
  for all four, tints them, and sets one.
  And `onMeasure` makes the layout again for another width where the text
  ends in an ellipsis, as Android's does when the width it ellipsizes at
  changes. A single line scrolls horizontally, so a layout wider than the
  view was kept as good enough, its ellipsis where that wider width ended. A
  `LinearLayout` not given an exact width measures a weighted child at its
  own width first and at its share after: Transit's search cards'
  single-line titles kept the layout of the first measure, and the line was
  cut at the view's edge with no ellipsis (0.1.0.684). The data app's step
  "ellipsis-narrower" measures such a title at 500 pixels and then at 200:
  the ellipsis at 200.
  And a view that scrolls horizontally is laid out as wide as its text
  whatever its lines, as Android's `makeNewLayout` does (`VERY_WIDE`), and a
  text with a key listener (editable) is never ellipsized (Android's
  `shouldEllipsize`). Megler widened only a view of one line and ellipsized
  an editable one too: Chrome 158's address bar is a field of up to 5 lines
  (`setSingleLine(false)`, `setMaxLines`) that scrolls horizontally while it
  shows the page's address and asks an end ellipsis, and a long address took
  two lines of it (0.1.0.794). The data app's step "scrolling-lines": such a
  field is one line wider than the view, not ellipsized, and wraps once it no
  longer scrolls.

- `android/text/BoringLayout.java` and `android/text/StaticLayout.java`: a
  BoringLayout is one line whatever its width, as Android's -- the width
  places the line, and with an ellipsis the line is shortened to the
  ellipsized width. It was a StaticLayout made at the width, broken wherever
  the shell's line breaking found the text wider than that. Facebook's
  `TextLayoutBuilder` makes a BoringLayout of a single-line text at its own
  measured width (the ceiling of `Layout.getDesiredWidth`, or less where the
  text may take less), and Messenger's time badge on a story circle ("3 ч.")
  came out in two lines in its pill (0.1.0.687). The StaticLayout inside is
  told not to break its lines (`Builder.oneLine`, package-private). The data
  app's step "boring-layout-one-line" makes a badge's BoringLayout at half
  its width and at its own, and a name's with an ellipsis at half its width:
  one line each, all of the badge's text on it.

- `android/os/ParcelFileDescriptor.java`, what `dup` and the descriptors it
  is given own, which is now Android's: `dup(FileDescriptor)`, `dup()` and
  `fromFd(int)` make a descriptor of their own (`Os.dup`) that closing the
  result closes; `adoptFd(int)` takes the number over; `detachFd()` gives it
  away, so that closing no longer closes it. The framework's own wrapped the same
  descriptor and owned nothing. GeckoView's `startCrashHelper` (Firefox 152)
  makes two socket pairs, wraps each end with `dup`, closes the four
  originals and hands the duplicates' numbers to Gecko: with no duplicate
  those were the closed ones' -1, and Gecko stopped on `MOZ_CRASH: fd != -1`
  as it started. The data app's step "pfd-dup" duplicates a socket pair's end
  and a file's descriptor, closes the originals, writes through the
  duplicate, detaches it and adopts it again.

- `android/os/Parcel.java`, `marshall` and `unmarshall`, which carry the
  parcel's table of objects with its bytes. A parcel here keeps what
  Android would write out as bytes -- lists, maps, bundles, Parcelables,
  CharSequences -- as objects in a table, and its bytes hold their numbers
  in it. `marshall` gave the bytes alone, and a parcel unmarshalled from them
  had no table: every object read back as null. Facebook keeps an activity's
  Parcelables as their marshalled bytes
  (`com.facebook.base.activity.parcel.OpaqueParcelable`) and restores them
  with `unmarshall`, `setDataPosition(0)` and the creator: Messenger, opening
  a conversation, read null for the list its photo editor's layers had been
  written as ("ActivityParcelableHacks: Failed to restore"), and its
  composer's camera configuration ended the app ("Required value was null",
  a user's 12-minute run of 673). Now the bytes of a parcel with objects end
  with a trailer of 16 bytes (a mark, a number, the objects' count, a mark),
  the table is kept under the number (the last 16384 tables), and `unmarshall`
  takes the trailer off and gives the parcel the same objects. A parcel
  without objects marshals to its bytes alone, as before; bytes kept past the
  process find no table and read nulls, as before. The data app's step
  "parcel-marshall" writes a list and a bundle, marshals, unmarshals into
  another parcel and reads them, and marshals a parcel of data alone.

- `android/os/UserHandle.java`, the arithmetic of a uid, which is Android's:
  a uid is a user's id times `PER_USER_RANGE` plus an app's id, so
  `getAppId(uid)` is the remainder, `getUid(user, appId)` the sum, and
  `isSameApp`, `isSameUser`, `getCallingAppId`, `getCallingUserId`, `isSystem`
  and `isOwner` follow. The framework's own were generated signatures answering 0
  or false, and an app id of 0 is root's: AOSP's `WebViewFactory` refuses a
  WebView to a process whose app id is root's, the system's or the phone's,
  and refused every app ("For security reasons, WebView is not allowed in
  privileged processes"). The app's uid here is 10100, an app's. The data
  app's step "user-handle" asks its own app id by reflection.

- `android/security/NetworkSecurityPolicy.java`, whether cleartext HTTP is
  permitted, which the framework's own generated signature never permitted, to any
  host. Now as Android decides it: with `android:networkSecurityConfig`, that
  XML's `<base-config>` and, for a host, the most specific `<domain-config>`
  that names it; without one, `android:usesCleartextTraffic`; without either,
  permitted for an app written for Android 8.1 or earlier and not for a later
  one. Android's WebView asks this for every http:// request
  (`net::ERR_CLEARTEXT_NOT_PERMITTED` when it says no), so no http page loaded
  in any app. The answer comes from the configuration TLS goes by
  (`android/security/net/config`, below). The data app, written for Android 9,
  whose configuration permits it for `sub.megler.test` and its subdomains alone,
  is refused it elsewhere (its step "cleartext"); the WebView test app says
  `usesCleartextTraffic="true"` and loads its pages over http.

- `android/security/net/config/`, Android's network security configuration,
  of which the framework had `ApplicationConfig` as a signature alone: the
  app's XML read at its first use, its trust anchors, pins and cleartext for
  each host, and the provider `AndroidNSSP` whose `RootTrustManager` TLS goes
  by (`NetworkSecurityConfigProvider.java` says why; see the TLS paragraphs
  under "On libcore" above). conscrypt's classes it builds on are compile-time
  stubs in `core/framework/stubs/com/android/org/conscrypt`.

- `android/app/compat/CompatChanges.java`, new: Android 11's system API for
  whether a compatibility change is on for the app, which the WebView's glue
  asks about WebSettings' simplified dark mode (change 214741472) on Android
  13 and later; its start ended on `NoClassDefFoundError` without the class.
  A change is on unless it is enabled only from a target SDK the app does not
  reach (the changes asked about here are listed with theirs), as a change
  with neither `@Disabled` nor `@EnabledSince` is on Android. The data app's
  step "compat-change" asks for that change (off: it is written for Android 9)
  and for one the platform does not know (on).

- `android/content/res/AssetManager.java`, `Resources.java` and `ResTable.java`
  (one fault, three files), shared libraries: an APK added with
  `addAssetPathAsSharedLibrary` -- Android's WebView APK, whose resources
  and files the WebView's code finds through the app's `AssetManager` --
  where the framework's own methods were signatures answering 0 or null and every
  id that was not the platform's was looked for in the app's table. The core
  opens the APK beside the app's (`megler.Native.addApk`, two natives added by
  `megler/Native.java.members`); its table's package, id 0 in a shared
  library's file, is given the next free package id from 0x02, as Android's
  AssetManager2 gives a dynamic package, and the ids that name package 0 in
  that table are given it as they are read; `getAssignedPackageIdentifiers`,
  `getApkPaths` and `findCookieForPath` answer; `open`, `openFd`,
  `openNonAsset`, `openNonAssetFd` and `list` look in the library's APK after
  the app's. The data app's step "shared-library" adds the Android root's
  WebView APK, finds its package as 0x2, one of its drawables and one of its
  strings by name and reads both, and opens its `assets/icudtl.dat` as a
  descriptor where it is stored, as Chromium maps its ICU data.

- `android/content/res/loader/ResourcesLoader.java` and
  `ResourcesProvider.java`, `android/content/res/Resources.java` and
  `AssetManager.java`, `android/content/pm/PackageManager.java` and
  `android/os/ParcelFileDescriptor.java`: Android 11's resources loaders. A
  provider made from an APK (`ResourcesProvider.loadFromApk`, by the file its
  descriptor was opened from; `loadFromSplit`) is that APK opened beside the
  app's (`megler.Native.addApk`) with its table read as a package of its own
  (0x7f), and a loader's providers come before a Resources' own resources
  once it is added to them (`Resources.addLoaders`): an id one of them has is
  its value and its file, `getIdentifier` finds its names in its package, and
  only the Resources it was added to have it. And
  `getResourcesForApplication("android")` is the platform's resources alone, a
  `Resources` of their own with no app package (`Resources.meglerPlatform`),
  as Android gives framework-res.apk's: it gave the app's own. Google Play
  services' DynamiteLoader makes a module's resources so on Android 11 and
  later (the platform's, and a loader of the module's APK), and the stubs kept
  nothing: the Google Maps module's legacy renderer looked up its textures'
  0x7f ids (`maps_dav_one_way_16_256` and twenty more) in the app's table,
  `BitmapFactory.decodeResource` gave null, and the map's GL thread ended on
  `Bitmap.getWidth()` of it (`gmm6.vector.gl.aj`): Transit's map stayed empty
  (0.1.0.671). Not done: a provider of a directory or of a table alone
  (empty, said in the log), and the loaders' assets through the Resources'
  `AssetManager`. The data app's step "resources-loader" adds an APK of
  resources alone that it carries (`assets/loader.apk`,
  `core/tests/app/data/loader`, made by `tools/build-test-app.sh`) to the
  platform's resources and reads a string, a colour and a picture of it.

- `android/hardware/camera2/CameraManager.java`, `getCameraIdList` and
  `getCameraIdListNoLazy`, generated signatures that answered null: the
  phone's cameras (camera2 under "The cameras" below), and an empty list,
  never null, on a device without one. The WebView counts the cameras with
  `getCameraIdList().length` as soon as a page asks for its media devices,
  and the NullPointerException, thrown inside Chromium's native code, ended
  the app on VK's "not a robot" page. The data app's step "cameras" reads
  the list (empty, not null) and `Camera.getNumberOfCameras()`, 0 there: the
  data app is run without the stand-in's cameras, a phone with none.

- `android/hardware/Camera.java` and `megler/CameraNative.java` (new), in
  place of the generated stub, whose `getNumberOfCameras()` answered 0 and
  whose camera did nothing; and `android/view/SurfaceView.java` and
  `android/graphics/SurfaceTexture.java.members` (a frame posted as a whole
  bitmap), and `android/content/pm/PackageManager.java` (the camera
  features): the phone's cameras through Android's old camera API, which VK
  mp3 mod's sign-in by QR code (budiyev's code-scanner over ZXing) and most
  scanners use. "The cameras" below has all of it.

- `android/content/pm/PackageManager.java`, Android 13's calls with a flags
  object (`ResolveInfoFlags`, `ComponentInfoFlags`, `PackageInfoFlags`,
  `ApplicationInfoFlags`), which are the calls with an int, the flags passed
  on. Some passed 0 (`getInstalledPackages` gave no signatures asked for that
  way), and `queryIntentServices`, `resolveService`, `resolveContentProvider`,
  `queryBroadcastReceivers`, `getReceiverInfo`, `getProviderInfo`,
  `getPackageUid`, `getInstalledApplications` and `queryContentProviders`
  with one were generated stubs that found nothing: Facebook Lite asks
  `queryIntentServices` and `resolveContentProvider` so, and Messenger
  `resolveContentProvider`. The data app's step "package-flags" asks each
  for the app's own service, provider, receivers, uid and signatures.
  And the package "android" has the platform's certificate for its
  signature (`megler/PlatformSigner.java`, new in the overlay: the X.509
  certificates of the META-INF signature file of the platform's resources
  APK, read once), given as `signatures` with `GET_SIGNATURES` and as
  `signingInfo` with `GET_SIGNING_CERTIFICATES`, and not otherwise. It had
  one signature of no bytes. microG's location service asks, at each
  location it has for an app, whether the app is the platform's
  (`ExtendedPackageInfo.isPlatformPackage`) and wraps each of those
  signatures in a `CertData`, which refuses fewer than 25 bytes: "Exception
  while processing for WorkSource{}: CertData to small", the app's request
  cancelled, and an app that asks Google Play services for locations never
  had one under microG (Citymapper, 0.1.0.690). The data app's step
  "platform-signature" reads the certificate both ways.
- `android/provider/CalendarContract.java` in place of the generated stub,
  whose query helpers gave null: `Instances.query` (both forms),
  `Attendees.query`, `Reminders.query` and `EventDays.query` ask the
  `ContentResolver` as Android's do, which answers the calendar's authority
  with a cursor of the columns asked for and no rows, and the addresses the
  generator left null are Android's. An app that may read the calendar reads
  the cursor it is given: Citymapper asks for the coming events on a worker
  thread at each start, and each of its logs had "FATAL EXCEPTION:
  DefaultDispatcher-worker" with a `NullPointerException` at
  `Cursor.getCount()` (0.1.0.690). The phone's own appointments are not read:
  the calendar is empty. The data app's step "calendar-instances" asks each
  helper.

- `android/media/MediaMetadata.java`, in place of the generated stub, whose
  getters answered null and 0, whose `writeToParcel` wrote nothing and whose
  `CREATOR` was null. AndroidX's `MediaMetadataCompat.getMediaMetadata()`
  makes the platform's object by writing itself (its Bundle) into a Parcel and
  reading it back with `MediaMetadata.CREATOR`; `MediaSessionCompat` does that
  for every `setMetadata`. Spotify's "MediaSession worker" thread threw a
  NullPointerException there for each track, dozens of times a minute. Now
  Android's class: a Bundle of the keys, the Builder that fills it, the Parcel
  form (the Bundle, then the bitmap size limit, which a parcel holding the
  Bundle alone leaves at its default), and `getDescription` made of the display keys or
  the title, artist and album. The data app's step "media-metadata" sends one
  through a Parcel and reads one from a Bundle alone, as the compat class
  writes it.

- `android/net/wifi/WifiManager.java`, the generated stub with the Wi-Fi on,
  and `WifiInfo.java.members`. The stub answered from an empty map:
  `isWifiEnabled()` false, `getWifiState()` 0, `getConnectionInfo()` and
  `getDhcpInfo()` null, while `ConnectivityManager` says the phone is on
  Wi-Fi and connected. Asphalt 9's installer asks both before it fetches its
  data (`getNetworkInfo(TYPE_WIFI).isConnected() && isWifiEnabled()`), was
  told there was no Wi-Fi and no mobile network, and showed that the
  download had failed (package 264; the flag `trace-calls-...` on its
  installer showed the two checks answering false). Now the Wi-Fi is on and
  enabled; the connection is one the phone is connected to, as Android 9
  tells an app without the location permission ("<unknown ssid>", BSSID
  02:00:00:00:00:00), with the phone's IPv4 address from
  `NetworkInterface`, which `getDhcpInfo()` has too, with its netmask; and
  `calculateSignalLevel` is Android's formula. Since 2026-11-23 the
  connection follows the phone's network: while it is on a cellular network
  or none, `getConnectionInfo` is Android's for no Wi-Fi network and
  `getCurrentNetwork` null ("The phone's network").
  The data app's step "wifi" asks as the installer does. And the phone's
  scans and its connection's network for an app that may have the location
  ("Wi-Fi, and Google's network location" below; `ScanResult.java` and
  `WifiSsid.java`, Android's in place of the generated stubs).

- `android/media/session/PlaybackState.java`, in place of the generated stub,
  which dropped what `setState` and `addCustomAction` were given (the state,
  the position and the speed read back as 0), had a null `CREATOR`, and an
  empty abstract `CustomAction` without its `Builder`. AndroidX's
  `PlaybackStateCompat.getPlaybackState()` makes the platform's object with
  `PlaybackState.Builder` and `PlaybackState.CustomAction.Builder`, for every
  `setPlaybackState` of `MediaSessionCompat`: Spotify's "MediaSession worker"
  thread ended on `NoClassDefFoundError:
  android/media/session/PlaybackState$CustomAction$Builder` (package 249).
  Now Android's class: the state, the position at its update time and the
  speed, the buffered position, the actions, the custom actions, the active
  queue item, the error and the extras; its Builder, Parcel form and
  `CREATOR`; `CustomAction` with its own. The data app's step
  "playback-state" makes one with a custom action and sends it through a
  Parcel.

- `android/webkit/`, forty-nine files: AOSP's `android.webkit` at
  android-15.0.0_r36
  in the place of the framework's own WebView, written for iOS over WKWebView, and its generated
  signatures, so that `WebView`, `CookieManager`, `WebSettings`, `WebStorage`,
  `GeolocationPermissions`, `ServiceWorkerController`, `TracingController` and
  the rest are Android's, delegating to the native Aurora WebView's provider
  (`AuroraWebViewFactoryProvider`, `aurora/README.md`) in every mode, "Android
  elements only" too; Android's Chromium WebView (the WebView APK of "The
  WebView" above) is no longer selected or shipped on Aurora. Each file's annotations of Android's own are taken out
  (`@NonNull`, `@SystemApi` and their kind, which this framework has no
  classes for); each file that differs further says how at its top:
  `WebViewFactory` (the Aurora provider alone), `WebViewDelegate` (single process),
  `WebViewFactoryProvider` (Android 15's flags off), `WebView` (the hooks of
  this framework's `View`: `onDetachedFromWindow` and the public
  accessibility methods where AOSP overrides `...Internal` ones; the
  translation overrides and `encodeProperties` left out),
  `WebViewClient`, `FindActionModeCallback`, `JsDialogHelper` and
  `LegacyErrorStrings` (the platform's own resources found by name in Android
  9's framework-res). `MimeTypeMap`, `URLUtil` and `DateSorter` stay as they
  were. And three of the framework's own files are taken away
  (`X.java.removed`, a third kind of overlay file: `tools/build-framework.sh`
  leaves `core/framework`'s `X.java` out): `MeglerSupportLib`, `MeglerWebSettings`
  and `MeglerWebMessagePort`. `org/chromium/support_lib_glue/SupportLibReflectionUtil`
  is overlaid instead: it returns the native Aurora WebView's androidx.webkit
  glue (`android/webkit/AuroraSupportLib`, `WEB_MESSAGE_LISTENER` only; see
  `aurora/README.md`). Framework classes take precedence over same-named
  service classes, including this glue class.
- `megler/Web.java`: nothing left but `deliver()`, which `AppRunner` calls for
  input phase 9 and which has nothing to do; the WKWebView host is not used.
  `megler/ViewRoot.java` no longer tells the framework's own WebView that windows
  came and went.
- `megler/GooglePackages.java`: compatibility package information for apps
  that query the WebView package; it does not load an Android WebView APK.
- `android/graphics/RenderNode.java`, `RecordingCanvas.java`,
  `BaseRecordingCanvas.java` and `Picture.java`, and
  `android/graphics/Canvas.java.members`: a node and a picture are display
  lists the core records ("Drawing: `megler.Gfx` and the shell", display
  lists), where the framework as it came drew a node's content into a bitmap of its
  size when it was recorded and drew that bitmap where the node was.
  Compose makes a node for each graphics layer, dozens, many as large as
  the screen; Spotify, a Compose app, ended on the phone with
  `OutOfMemoryError: Bitmap 1650x2560` from `beginRecording`, after
  Direct2D's `EndDraw` had failed for want of memory. A node's canvas is
  over the core's recording canvas and `endRecording` gives the node its
  list; `drawRenderNode` on a recording canvas writes the node itself into
  the outer list, and on any other draws it now, with its list and
  properties as they are. The properties stay in the Java's fields: a
  setter that changes one marks the node, and the marked nodes hand theirs
  to the core, one call each, before anything is drawn on a canvas that does
  not record. The outline (with its path) and the layer paint are copied when
  set, as Android copies them, and a layer is made as Android makes one,
  for a translucent node or one asked to be composited (the framework's own file put
  every node on with its layer paint). A picture drawn into a list is the
  list it has then; `Picture(Picture)` copies it and `close()` frees it.
  `Canvas.java.members` adds the constructor of a canvas over a recording
  canvas, and what a node or a picture asks of the canvas it is drawn on:
  whether it records, and that something was drawn. And the generated
  `RenderNode.create(String, AnimationHost)`, which answered null, makes a
  node. The data app's six `render-node` steps check it: twelve nodes and
  three of 1440 x 2560 recorded once and drawn by a parent recorded once
  give the picture the nodes' bitmaps gave, pixel for pixel; the children
  moved, scaled, made translucent and invisible without the parent recorded
  again give it again; nodes nested three deep and moved, one discarded and
  recorded again; a paint, a path, a matrix and a picture changed after
  recording do not change the list, a bitmap does; two hundred nodes of
  1440 x 2560 take 110 KB, where the framework's own ran out of memory.

- `android/graphics/Path.java`, two methods: Android's inverse fill rules.
  `toggleInverseFillType` did nothing, and what Canvas hands megler.Gfx with
  a path (`meglerFill`) said only winding or even-odd, so a path set to
  `INVERSE_WINDING` or `INVERSE_EVEN_ODD` was filled and clipped by as if
  it were not inverse. An inverse path is how a view rounds its corners by
  painting over them, and VK mp3 mod's QR sign-in does exactly that round
  its camera's picture: its `BarcodeViewfinderLayout` toggles a rounded
  rectangle to inverse in its constructor and, after its `TextureView` has
  drawn, fills it in white -- the four corners. Taken as an ordinary path
  the white filled the rectangle itself: on the phone (package 267) the
  camera streamed, every picture was drawn, and the scanner showed white.
  Now `meglerFill` has a second bit for inverse, and the core
  (`drivers/mg_java_gfx.c`) fills an inverse path as a rectangle holding
  the canvas's clip with the path inside it, by even-odd (exact for
  `INVERSE_EVEN_ODD`, and for `INVERSE_WINDING` wherever the path winds no
  more than once round a point, which a rounded rectangle or a circle does),
  and clips by one as the other op (clipping to an inverse path is cutting
  the path out). A stroke ignores the inverse, an empty inverse path draws
  nothing (Java does not pass it on). The core's tests of megler.Gfx's
  natives draw VK's frame over a picture on the stand-in and, on the PC, on
  the shell's own Direct2D: by `INVERSE_WINDING` the picture shows with
  white corners, straight, under a matrix and through a display list, and
  by plain winding the white covers it; `INVERSE_EVEN_ODD` of two squares;
  a rectangle clipped to and clipped out by `INVERSE_WINDING`. The camera
  test app frames its `TextureView` as VK does, and the test finds the
  camera's picture in it and the white corner.
  And `getPathIterator`, which gave null, with `PathIterator.java` in
  place of the generated stub: the segments are the path as the core draws
  it (`Gfx.pathSegments`, the same `path_build`), arcs, ovals and round
  rectangles in cubics and the transforms gone into the points, given as
  Android 14 gives Skia's (`SkPath::RawIter`): a line, quad or cubic with its
  start point first, a close with none, then `VERB_DONE`. There are no
  conics, since `conicTo` is a quad here. Compose walks paths with it on
  Android 14 and later (androidx.graphics.path), and the Play Store's app
  pages ended on a `NullPointerException` at `PathIterator.hasNext()`
  (package 479). The data app's "path-iterator" step walks a path of each
  verb and a rectangle, one moved by `offset`, an empty one, and a points
  array too short.
  And `MutableContextWrapper.setBaseContext`, whose generated stub kept the
  context as a property and left the wrapper on its old base. WhatsApp
  inflates a chat's views ahead of time in a `PrewarmContextWrapper` over
  the application and sets the Conversation activity as its base when the
  chat opens; the list of messages unwraps its context to that activity to
  measure the unread divider, found none ("The Context is not an
  Activity"), and the app ended as a chat with an unread message opened
  (package 487). The overlay sets the base. The data app's
  "mutable-context" step changes a view's wrapper to the activity and
  unwraps it.

The framework's own files in `core/framework` still have all forty-six faults;
the overlay is where they are fixed.

That the framework was written against a later libcore (Android 16's ART
module) showed nowhere else in linking; whether it shows in
*behaviour* is known only as far as the two test apps go. The framework is
now kept here, in `core/framework`, with the overlay apart from it.

The platform's resources it reads are Android 9's own `framework-res.apk`,
and they fit: the action bar, the dialog, the list row and the button of the
test apps are that file's layouts, styles and nine-patches.

**Its native side still to write**, in this order of need:

| The framework's natives (as written for iOS) | What it is | Here |
|---|---|---|
| `megler.Sqlite` | the system's SQLite | (done) `drivers/mg_java_sqlite.c` on SQLite's amalgamation compiled into the core, with a VFS over the host layer: "Databases" |
| `megler.Audio` | `AudioTrack`, `SoundPool`, `MediaPlayer` | (done) `drivers/mg_java_audio.c`: "Sound from Java", below |
| `megler.MediaCodecNative` | `MediaCodec` | (done) `drivers/mg_java_media.c` over the shell's decoders (`megler_codec_host`): "Decoders for MediaCodec", below |
| `android.opengl.GLES*`, `EGLNative` | generated calls into ANGLE | (done) `drivers/mg_java_gles.c`, generated by `tools/gles-natives.py` from the declarations and Khronos' prototypes, and `drivers/mg_java_gl.c`: "OpenGL ES from Java"; the picture over OpenGL is composed in the core |
| `android.webkit.WebView` | `WebView` | Aurora's native WebView provider ("The WebView") |
| `megler.Sensors` | sensors | (done) `drivers/mg_java_sensors.c` over `ndk/mg_sensors.c` and the shell's sensors (`megler_sensor_host`, `player/SensorHost.cpp`: Windows.Devices.Sensors): "Sensors", below |
| the keyboard, clipboard, sharing, URLs, orientation, insets | `megler.Native`'s calls to the host | (done but the clipboard, which is the app's own) `megler_keyboard_host`, `megler_system_host`, `megler_set_insets`; the screen's way up and its size: `megler_display_host` and `megler_set_surface` ("The screen resized and turned") |

### The microphone

`AudioRecord` hears the phone's microphone (`megler_microphone_host`,
megler.h; `player/MicrophoneHost.cpp`). `startRecording` asks the shell for
it at the record's rate and channels (`megler.Native.micStart`). Windows asks
the user the first time: MediaCapture, for audio alone, on the UI thread; the
package declares the microphone capability. Then an AudioGraph runs at that
rate and those channels, which the graph resamples the microphone to. Each of
its quanta, 32-bit float, is made 16-bit and pushed to the core
(`megler_microphone_push`) into a ring of two seconds, which `read` takes from
(`micRead`): 16-bit as it is, 8-bit or float made from it, into arrays or a
`ByteBuffer`. A blocking read waits for what it asked for; after a second of
nothing it is given silence, so that the app does not hang. `stop` and
`release` let the microphone go (`micStop`). With no microphone, or after the
user's no, a record is silence at the microphone's pace, as before. The ring
is the core's (`ndk/mg_mic.c`), shared with OpenSL ES's audio recorders
(`ndk/mg_opensles.c`, ARCHITECTURE.md "Sound"), which native voice engines
record through; one recording has the microphone at a time, and a later one
takes it over.
`hasSystemFeature` has `android.hardware.microphone`. `MediaRecorder`, which
encodes as it records (AAC, AMR), is not done yet. The data app's step
`microphone` records from the harness's microphone, which hears a ramp, and
reads it back; the harness checks it was asked for at 16000 Hz, mono, and let
go.

### Biometrics: Windows Hello

`BiometricPrompt`, `BiometricManager` and `FingerprintManager` check the
user with Windows Hello (`megler_biometric_host`, megler.h;
`player/BiometricHost.cpp`; `megler.Biometrics` in the framework overlay):
the iris, a fingerprint or the PIN, however the user set it up.
`canAuthenticate` is `BIOMETRIC_SUCCESS` where `UserConsentVerifier` says
Windows Hello is available, `BIOMETRIC_ERROR_NONE_ENROLLED` where it is not
set up, `BIOMETRIC_ERROR_NO_HARDWARE` where the phone has none (asked again
after five seconds at the most); `FingerprintManager.isHardwareDetected` and
`hasEnrolledFingerprints`, and `hasSystemFeature("android.hardware.fingerprint")`,
say the same. `authenticate` shows Windows' own dialog with the prompt's title
and text, on the UI thread, while a thread of the framework's waits, and tells
the app's callback on its executor (`FingerprintManager`'s on its handler):
succeeded, with the `CryptoObject` it was given (concrete now: the stubs'
was abstract, and Play Store ended in an `InstantiationError` making one);
the negative button's listener, or `BIOMETRIC_ERROR_USER_CANCELED`, when the
user cancels; `BIOMETRIC_ERROR_CANCELED` when the app cancels (its
`CancellationSignal` closes the dialog); `BIOMETRIC_ERROR_LOCKOUT` after too
many tries; `BIOMETRIC_ERROR_HW_UNAVAILABLE` otherwise. One check at a time.
Keys that need the user's check (`setUserAuthenticationRequired`) are not
bound to it: Megler's keystore uses them whenever the app does.

Android's screens where the phone's lock is set
(`DevicePolicyManager.ACTION_SET_NEW_PASSWORD`, `ACTION_SECURITY_SETTINGS`,
enrolling a fingerprint or a face) open Windows' sign-in options
(`ms-settings:signinoptions`, `AppRunner`), a caller that asked for a result
hearing `RESULT_CANCELED` once it is in front again (the data app's step
`lock-screens`); Sberbank Online's "set up a screen lock" ended on an
`ActivityNotFoundException` before.

**A call's sound** goes where the app's `AudioManager` says, as on a phone:
in `MODE_IN_COMMUNICATION` or `MODE_IN_CALL`, or with a communication device
set, to the earpiece, or to the loudspeaker after `setSpeakerphoneOn(true)` or
`setCommunicationDevice` of the speaker; `MODE_NORMAL` ends it. The two are
the communication devices there are (`getAvailableCommunicationDevices`,
`getCommunicationDevice`), and `getDevices` lists both. Each change is told to
the shell (`megler.Native.audioRoute`, `megler_audio_host.route`), which makes
its XAudio2 output again in the Communications category for a call and sets
the phone's endpoint, the earpiece or the speakerphone
(`Windows.Phone.Media.Devices.AudioRoutingManager`, declared in
`player/AudioHost.cpp` from the phone contract's metadata), and the default
once the call has ended; the microphone then hears as a call does
(Communications, the echo taken out). The data app's step `audio-route` goes
to the earpiece, the loudspeaker and back; the harness checks the shell was
told each.

### Text to speech: Windows' voices

Every app has a text-to-speech engine, as a phone has one installed: Megler's
own (`megler.Speech`, a package of the system's, `megler.speech`, "Windows'
speech"), which speaks with the voices Windows has
(`megler_speech_host`, megler.h; `player/SpeechHost.cpp`:
Windows.Media.SpeechSynthesis). A phone has the voices of its speech
languages, a PC its own; the user adds more in Windows' speech settings.
Before, `TextToSpeech` was a generated stub that bound nothing and never
called its `OnInitListener`: Top Reader said "Модуль синтеза речи не готов"
(the speech module is not ready) at every word it was asked to read out
(a Lumia 550, 0.1.0.734), and Google's engine could not be installed from
the Play Store on the user's network.

- **Android's client and service**, as Android 9 has them, in the overlay:
  `TextToSpeech` binds an engine -- the one asked for, else the user's
  default (`Settings.Secure.TTS_DEFAULT_SYNTH`), else the first system engine
  `TtsEngines` finds among the package manager's services of the action
  `TTS_SERVICE` -- and says `SUCCESS` to its `OnInitListener` on the main
  thread once the default language and voice are set up.
  `TextToSpeechService` queues each caller's requests on its synthesis
  thread (`QUEUE_FLUSH` and `stop` flush a caller's), and plays what an
  engine hands its `SynthesisCallback` on its playback thread through an
  `AudioTrack` of the app's own (`PlaybackSynthesisCallback`,
  `SynthesisPlaybackQueueItem`, `BlockingAudioTrack`): `onStart` as the
  sound begins, `onRangeStart` as the track reaches each word's mark (by the
  track's position: Megler's `AudioTrack` has no marker notifications),
  `onDone` once all of it has been heard, `onStop` for what is stopped and
  what was queued behind it. `synthesizeToFile` writes a WAV
  (`FileSynthesisCallback`). The two talk through `ITextToSpeechService` and
  `ITextToSpeechCallback`, whose binders are local: an engine and its
  clients are in one process here, Megler's engine and an engine app's
  hosted by `megler.HostedApps` alike.
- **The engine.** The package manager lists its service and knows its
  package (`queryIntentServices`, `getServiceInfo`, `getApplicationInfo`,
  `getPackageInfo`); binding it (`megler.Services.bind`) makes it once in the
  app's process, on the main thread, and it goes with its last binding. Its
  languages are those of the voices: `isLanguageAvailable` is
  `LANG_COUNTRY_AVAILABLE` for a voice of the language and the country,
  `LANG_AVAILABLE` for one of the language, `LANG_MISSING_DATA` for a
  language Windows has a speech language of and none installed, and
  `LANG_NOT_SUPPORTED` for any other, as Android's engines tell a voice not
  downloaded from a language they have not. Its voices are Windows', by their
  names ("Microsoft Irina Mobile"). A request is made as SSML
  (`Speech.ssml`): the text in the voice's language, a `<prosody>` with the
  rate (a multiplier) and the pitch (in semitones: twice the pitch is an
  octave) -- in the SSML because Windows 10 Mobile has no
  `SpeechSynthesizer.Options` -- and a `<mark>` before each word, whose time
  Windows gives back. Windows makes all of an utterance before it gives any
  of it, so a text goes a sentence or so at a time (`Speech.pieces`), the
  next made while the one before is played. A request in a language with no
  voice is spoken by Windows' default voice; with no voice at all it ends in
  `onError` with `ERROR_NOT_INSTALLED_YET`. `stop` cancels the synthesis that
  runs (`IAsyncOperation.Cancel`).
- **Its activities**: `ACTION_CHECK_TTS_DATA` answers with the voices there
  are (`availableVoices`, as "rus-RUS") and the speech languages Windows
  could add (`unavailableVoices`), `CHECK_VOICE_DATA_PASS` where there is a
  voice; `ACTION_GET_SAMPLE_TEXT` whether the language has one;
  `ACTION_INSTALL_TTS_DATA`, and the engine's settings, open Windows' speech
  settings (`ms-settings:speech`).
- **Android's Settings** (Accessibility, Text-to-speech output) lists the
  engine, its languages, the speech rate and pitch, and plays its sample:
  the rate, the pitch, the engine and each engine's language are the phone's
  own settings, every app's (`android.provider.Settings`' shared store), as
  on Android.

The data app's step `text-to-speech` runs on the harness's two voices
(`core/tests/mg_speech_standin.c`, English and Russian, a tone 30 ms a
character): the engine listed, the voices' check, the languages, an
utterance heard for as long as its sound lasts with a range for each word,
one stopped and one queued behind it, a WAV written; the harness checks the
SSML the last one was made from. `mg_tests --speech-windows`
(`tools/build-tests.sh win`) has this PC's own voices speak that SSML through
`SpeechHost.cpp` and checks the sound, its format and its marks; at twice the
rate it is shorter by a third at least, an octave up the voice's pitch
(autocorrelation) is higher by a seventh at least; and a long utterance is
stopped. On the PC it was written on (Windows 11, Microsoft Irina and Pavel,
ru-RU): 16 kHz mono, ten words 5.27 s at the usual rate and 2.74 s at twice
it, every mark in order. **The pitch goes less far than asked:** Windows'
voices take about half the semitones of a `<prosody pitch>` and stop near
five -- Irina from 193 Hz to 225 at +6st, and to 254 at +12st, +50% and
+200Hz alike; down, 158 at -6st. So an app's `setPitch(2.0f)` is a third
higher, not an octave; the rate is as asked. Android's Settings under qemu
(its Text-to-speech output, started by its activity) shows the engine ("Preferred
engine", its gear opening Windows' speech settings), its languages, the
speech rate and pitch, and plays its sample: the rate slider wrote
`tts_default_rate` for every app and the next sample was spoken at it.

On a phone with no voice at all (the speech languages removed in Windows'
settings, or a shell with no `megler_speech_host`), `TextToSpeech` still
binds the engine and says `SUCCESS`; every language is `LANG_MISSING_DATA` or
`LANG_NOT_SUPPORTED`, `getVoices` is empty, `CHECK_TTS_DATA` answers
`CHECK_VOICE_DATA_FAIL` with the languages Windows could add, and an
utterance ends in `onError` with `ERROR_NOT_INSTALLED_YET` -- what an app
tells as "install voice data" on Android. (So the code says; no test runs
with no voices.)

### Sensors

`SensorManager` hands out the phone's sensors as Android's own
`SystemSensorManager` does (the overlay's `android.hardware.SensorManager`
and `Sensor`, over `megler.Sensors`, `drivers/mg_java_sensors.c`). What they
are made of -- Windows' sensors, in Android's units and signs, with Android's
times -- is the core's, for Java and native code alike (ARCHITECTURE.md,
"Sensors"). No permission is asked: on Android none of these needs one
(`BODY_SENSORS` is the heart rate's).

- **The list**: `getSensorList` by type (unmodifiable, as Android's),
  `getDefaultSensor` by Android's rule -- the proximity's default is the one
  that wakes the device, and there is no other -- and each `Sensor`'s name,
  vendor, version, type, string type, maximum range, resolution, power, least
  and greatest delay, reporting mode, whether it wakes the device, handle; its
  `toString` is Android's. It is asked of the core when the app first wants
  it, not at the app's start.
- **Listeners**: `registerListener` at a `SENSOR_DELAY_*` (0, 20, 66.667 and
  200 ms) or a period in microseconds, on the listener's handler's thread or
  the main thread's; the same sensor twice for a listener is refused, and a
  listener's thread is the one it first registered with, as on Android. Each
  sensor runs in the core's queue for the framework at the shortest period its
  listeners want; one thread of the framework's, "SensorEventThread", waits on
  that queue and posts each event to the listeners of its sensor whose own
  period has gone by since their last (four fifths of it), at most a hundred
  of a sensor's waiting on a listener's thread that does not take them (the
  newest lost, as Android's socket loses them). A listener's `SensorEvent` is
  one object for each of its sensors, its values as many as
  `Sensor.getMaxLengthValuesArray` says (the rotation vector's three for an app
  made for Android 4.2 or before, five after); `onAccuracyChanged` comes before
  the first event and whenever the accuracy changes, as Android's
  `dispatchSensorEvent` calls it. Nothing is delivered for a sensor a listener
  has removed. `flush` ends with `onFlushCompleted` for each of the listener's
  sensors after the events already queued.
- While the app is paused no events come: the core keeps Windows' sensors
  stopped.
- **Not there**: sensors that trigger once (`requestTriggerSensor` is false:
  Windows has no significant motion), dynamic sensors, direct channels, data
  injection. Android 1.x's `SensorListener` is served as Android's
  `LegacySensorManager` serves it (its old signs), for a display that is not
  turned.

The data app's step `sensors`, on the stand-in for the shell's sensors
(`core/tests/mg_sensor_standin.c`: one of each kind, each reading a known
value in Windows' units and signs): the eleven listed, by type, with the
stand-in's names, ranges and least delays; the proximity the default that
wakes the device; every sensor's first event on the main thread in Android's
units and signs to the last digit (the accelerometer's (0.25, -0.5, -0.75) g
as (-2.45, 4.90, 7.35) m/s², the gyrometer's degrees as radians, the
orientation's quaternion with w made positive, the inclinometer's pitch 30,
roll -20, yaw 300 as azimuth 70.31, pitch -31.57, roll 17.23), each after
`onAccuracyChanged`, its time read after the listener was registered and
before it was handed over; the accelerometer at `SENSOR_DELAY_GAME` no
sooner than 16 ms apart, in order, while the stand-in reads every 5 ms; a
flush of all eleven; then the listener removed and every one of Windows'
sensors stopped (the harness checks the stand-in's counts). The natives app's
step `sensors` does the same from native code: the list and the defaults
through libandroid, a queue on the main thread's looper with a callback
(found by `dlsym` of `ASensorManager_getInstanceForPackage`, as NativeActivity's
sample glue finds it), the accelerometer at 20 ms and the light.

### Bluetooth LE

`android.bluetooth` is the phone's radio, Bluetooth Low Energy's central side,
as Android 13 has it (the overlay's `BluetoothAdapter`, `BluetoothManager`,
`BluetoothDevice`, `BluetoothGatt`, `BluetoothGattCallback`, the GATT service,
characteristic and descriptor, and `android.bluetooth.le`'s `BluetoothLeScanner`,
`ScanFilter`, `ScanSettings`, `ScanRecord`, `ScanResult`; `android.os.ParcelUuid`,
a stub before; over `megler.Bluetooth`, `drivers/mg_java_bluetooth.c`, and the
core's `run/mg_bluetooth.c`; ARCHITECTURE.md, "Bluetooth LE"). One thread of the
framework's, "BluetoothEventThread", from the app's first use of Bluetooth (or
a receiver of its broadcasts) on, takes what the radio did and hands it on:

- **The adapter**: one, on or off as Windows' radio is (a phone without a radio
  for LE has one that is always off, and no `android.hardware.bluetooth` nor
  `.bluetooth_le` feature), named as the phone is, its address Android's for
  every app since Android 6 (02:00:00:00:00:00); `ACTION_STATE_CHANGED` as the
  radio turns, through `STATE_TURNING_ON` and `STATE_TURNING_OFF`; the scanner
  while it is on; devices by their address; the paired ones. It turns the radio
  on and off: `enable()`, `disable()` (an app of a target before Android 13, and
  Android's own Settings) and `ACTION_REQUEST_ENABLE` ask Windows' radio
  (`megler_bluetooth_host.power`: `Radio.SetStateAsync`, Windows asking the user
  first, the package's `radios` capability), and the request's result is
  `RESULT_OK` once the radio is on, `RESULT_CANCELED` when it does not come on or
  the app is in front again with it off. Only a shell that cannot turn it shows
  the phone's Bluetooth settings instead. Discovery (`startDiscovery`, Android's
  Settings' "Pair new device") is an LE scan of 12 seconds with Android's
  `ACTION_DISCOVERY_STARTED`, `ACTION_FOUND` and `ACTION_DISCOVERY_FINISHED`. No
  classic Bluetooth, no advertising (no peripheral role,
  `getBluetoothLeAdvertiser` null, `openGattServer` null).
- **Scans**: each of the app's scans hears, on the main thread, the
  advertisements its filters pass (all of them with none): `onScanResult` for
  each, or the first of a device's alone (`CALLBACK_TYPE_FIRST_MATCH`), or
  `onBatchScanResults` every report delay; a record read as Android reads one
  (flags, service UUIDs of every size, the local name, the power, the service
  and manufacturer data, Android 13's map of every AD structure), its bytes as
  the radio heard them, the advertisement's with the scan response's after. A
  callback started twice hears `SCAN_FAILED_ALREADY_STARTED`; the radio turned
  off ends every scan, unheard. Android 4.3's `startLeScan` is a scan of its own
  with the raw record. An app of a target before Android 12 hears results
  without the location as well, where Android 10 and later would ask it of the
  app: the location is Windows' to grant.
- **`BluetoothGatt`**: `connectGatt` (null with the radio off), `connect`,
  `disconnect`, `close`; the services by their instance ids, which are the
  device's handles; one request at a time, as Android's stack has it -- a read
  while one is answered is refused, a write tried for a while and then answered
  `ERROR_GATT_WRITE_REQUEST_BUSY`; Android 13's `writeCharacteristic` and
  `writeDescriptor` with the value, and the old ones with the object's own value
  and write type; a write without response answered once it is sent; the
  notifications of a characteristic `setCharacteristicNotification` let through
  (its Client Characteristic Configuration descriptor, written, subscribes at the
  device); `requestMtu`, `readRemoteRssi`, the PHY's calls and the connection's
  priority taken. Its callbacks come on the Handler `connectGatt` was given, else
  in order on a thread of the framework's, "BluetoothGatt", as Android's come on
  a binder thread; Android 13's forms with the value, which `BluetoothGattCallback`
  hands to the old ones (setting the characteristic's value first) for an app
  built before. A request the device refuses for want of pairing is sent again
  once the radio has paired, as Android's stack does.
- **Pairing**: `createBond`, `removeBond` (Android's hidden one, which apps call
  by reflection), the bond as Windows has it (`getBondState`, `getBondedDevices`),
  `ACTION_BOND_STATE_CHANGED` with the bond before and the reason, and the
  ordered `ACTION_PAIRING_REQUEST`, whose PIN a receiver gives with `setPin`
  (flutter_blue_plus does, with the PIN its app gave `createBond`); one no
  receiver answers is the user's to answer, as Android's own dialog asks.
- **Permissions**: an app that targets Android 12 needs `BLUETOOTH_SCAN` to scan
  and `BLUETOOTH_CONNECT` for the adapter's name and for what touches a device,
  else `SecurityException`, as there; the group, nearby devices, is granted with
  no one asked (Windows asks nothing for Bluetooth LE).

The test app `bluetooth`, on the stand-in for the shell's radio
(`core/tests/mg_bluetooth_standin.c`: MeshCore-Test, a random address with the
Nordic UART service, which echoes what is written to RX as a notification on TX
and answers one characteristic only once bonded with the PIN 123456; a beacon;
a device paired before), goes through what MeshCore's app does, in steps the
harness reads (`run_bluetooth`): the adapter and its feature, Android 12's
permissions requested, the adapter's name and address and the paired device;
a scan filtered by the Nordic UART service (MeshCore-Test heard on the main
thread with every field of its record, the beacon not; the same callback
started again refused) and the old scan (both, with their raw records); a
connection (its callback not on the main thread), the services with their
handles, properties and write types, the MTU (185 of 247 asked), notifications
on through Android 13's `writeDescriptor`, writes with and without response
and the old way, each echoed as a notification with the value; two reads at
once (the second refused); the RSSI; a read the device answers only bonded
(BONDING, the PIN asked for and given by a receiver, BONDED, then the read
answered), the bond removed by reflection, a bond whose PIN no receiver gives
(the user asked); the connection ended, one the device drops (19), one to a
device that never answers (133); the radio turned off by the harness
(`STATE_TURNING_OFF`, `STATE_OFF`, no scanner, `connectGatt` null) and
`ACTION_REQUEST_ENABLE` (the settings shown, where the stand-in's user turns it
on: `STATE_TURNING_ON`, `STATE_ON`, `RESULT_OK`; asked again while on,
`RESULT_OK` at once). The harness checks what the stand-in was asked -- two
active scans, both stopped, every connection ended, the bytes written, the MTU,
two pairings, one PIN given by the app and one by the user, the settings shown
once -- and the core's lines in the log.

### Wi-Fi, and Google's network location

`WifiManager`'s scans are the phone's (the overlay's `WifiManager`,
`ScanResult` and `WifiSsid`, Android's now, over `megler.Wifi`,
`drivers/mg_java_wifi.c` and the shell's `megler_wifi_host`, `player/WifiHost.cpp`
over Windows.Devices.WiFi; ARCHITECTURE.md, "Wi-Fi"). They are what Google Play
services in the app finds the phone from, as on Android: its network location
sends the networks a scan hears to Google's location server and has back where
they are, a fix of tens of metres, where Windows' own location gives some phones
the cell network's 300 to 660 m alone (Transit, 0.1.0.679: "location is still
kinda awful", every minute's summary "0 of them from the satellites").

- **A scan**: `startScan` returns at once; one thread of the framework's,
  "megler-wifi", has the shell scan (a few seconds on a phone), keeps the
  networks as the last results and sends `SCAN_RESULTS_AVAILABLE_ACTION` with
  `EXTRA_RESULTS_UPDATED` (false where no scan could be made, the results then
  the last ones), then calls Android 11's `ScanResultsCallback`s. A request that
  comes while a scan is made is answered by it; none begins sooner than three
  seconds after the last began, a request inside that waiting for it (Google
  Play services waits five seconds for its scan and drops a result older than
  its request, so a scan made before it cannot answer it).
- **The results**: `getScanResults` gives copies of the last scan's, each as
  Android has it: the BSSID ("aa:bb:cc:dd:ee:ff"), `SSID` as text (empty for a
  hidden network) and `getWifiSsid` as the octets, the signal, the channel's
  frequency (and `centerFreq0`), Android's capabilities of Windows' security
  ("[WPA2-PSK-CCMP][RSN-PSK-CCMP][ESS]", "[IBSS]" for an ad hoc network), the
  standard of Windows' physical layer, a width Windows does not say (20 MHz,
  80 MHz for 802.11ac and ax on 5 GHz), and the time each was heard:
  microseconds of `elapsedRealtime` at Windows' report, which Google Play
  services checks against its request. Through a `Parcel` and back.
- **Android's rules**: a scan and its results only while the app may have the
  location -- the location not switched off, and `ACCESS_FINE_LOCATION` from
  Android 10 (FINE or COARSE before, or Android 13's `NEARBY_WIFI_DEVICES`) --
  else `startScan` false and an empty list, as Android has them, and said once
  in the log. Android's own Settings (holding `NETWORK_SETTINGS`) has them and
  the network's name whatever the location, as Android 9 lets it. Google Play services in the app scans for it: the app's
  permission is what counts. The Wi-Fi's own permissions are not asked of the
  app (Transit, which asks Google Play services for the location, names
  neither). `getConnectionInfo`'s network has its name (quoted), BSSID, signal
  and channel where the app may have the location, else what Android 8.1 tells
  others ("<unknown ssid>", 02:00:00:00:00:00). `isScanAlwaysAvailable` stays
  false: Windows scans only with the Wi-Fi on. `getSystemService("wifiscanner")`
  stays null (`WifiScanner.java` says why).
- **Joining and the radio**, as Android's Settings does them: `connect` with a
  configuration (its SSID, its password) joins the network of that name the last
  scan heard (`megler_wifi_host.join`, Windows' `WiFiAdapter.ConnectAsync`,
  Windows joining it again by itself later), the listener hearing `onSuccess` or
  `onFailure` and `NETWORK_STATE_CHANGED_ACTION` following; `setWifiEnabled`
  (Settings, an app before Android 10) turns Windows' Wi-Fi radio
  (`megler_wifi_host.power`, `Radio.SetStateAsync`, the package's `radios`
  capability), `WIFI_STATE_CHANGED_ACTION` saying it as it turns, and
  `getWifiState` says off while the radio is. Windows keeps the networks it
  knows to itself: `getConfiguredNetworks` is empty, and there is nothing to
  forget.

**What Google Play services needs** (26.41.31, jadx of the user's GmsCore). Its
network location is a module of its own ("network_location_provider") that runs
in the app's process here, started by its fused provider
(`com.google.android.location.internal.GMS_NLP`, its
`GoogleLocationChimeraService`), and three things stood in its way:

1. **Scans.** Without a `WifiScanner` it scans through `WifiManager`
   (`gezt.a`: `startScan`; its `CallbackRunner`, `gexg`, listens for
   `SCAN_RESULTS_AVAILABLE_ACTION` only then; `gexb` reads `getScanResults`),
   and a result is used only if heard after its request and less than 30 s
   ago (`geyw`), its BSSID a MAC address and its SSID not ending in "_nomap".
   `startScan` answered false and the results were none.
2. **Google Location Accuracy.** It locates only while
   `network_location_opt_in` is 1 in Google's settings
   (`content://com.google.settings/partner`, Google Services Framework's
   `GoogleSettingsProvider`, which Megler mounts): its "network" provider is on
   only where the location's mode is and that is 1 (`dhcg.a`, `dhce`), its
   network location operates only then (`geup`: location permission, "network"
   on, consent), and its fused provider asks it for fixes only then (`gedl`).
   Android asks this as a phone is set up, or through an app's
   `SettingsClient` when the settings fall short; Transit checks them only
   while `LocationManager` says every provider is off, so it was never asked.
   `megler.LocationAccuracy` asks it: the first time the app's own code binds
   Google Play services' location API (`GoogleLocationManagerService.START`,
   an app's `FusedLocationProviderClient` or `SettingsClient`; `MicroG.bind`)
   while it holds the location, where Google's own Play services are the app's,
   Megler's question ("Allow Transit to use Google Location Accuracy?", the
   shell's group `location_accuracy`) is put unless an answer is kept for the app
   or the setting is decided already, and the answer written into Google's
   settings -- 1 or 0, as Google Play services writes it (an insert of the name
   and the value). The setting is one for every app, as Android's is; the
   app's Settings in Megler change its answer, written at its next start. Google
   Play services follows the setting (its own observer of its `Uri`), so the app
   that asked has it at once.
3. **Its fixes' way to the fused provider.** It hands each fix to its fused
   provider by a `PendingIntent` sent with an `OnFinished`, a permission and
   options (`bpep.d`: `send(context, 0, intent, onFinished, null, permission,
   options)`), a form that sent nothing (the `PendingIntent` overlay's
   `sendAndReturnResult`, android/app/PendingIntent.java above).

Then its server: the module asks Google's `VoilaTileService/FindTiles` over
gRPC for the access points it does not know (`GmsCoreVoilaTileGrpc`, `gded`;
`GlsClientGrpc`, `gexu`) and locates the phone among them itself (its "frewle"
model); whether Google answers a phone of Megler's is for a phone to show.
The call names no account: its credential is an `X-Goog-Spatula` header
(`hamx`, `hamz`: "Could not retrieve spatula header" where it has none),
which Google Play services' own AppCert service makes for the package
(`com.google.android.gms.auth.APP_CERT`, `appp.a`): the package's name and
certificate hash, and either a signature with the device key (the
`device_key` file, `apps`, got from Google's `devicekey` endpoint with a
DroidGuard result, `appr.b`) or, without one, the check-in's Android ID
alone. The account's own credential (BAD_AUTHENTICATION on the Lumia 650)
is not asked for; a phone without the device key ("DeviceKeyStore: Cannot
load key: Device key file not found", Google Play services' own line) sends
the header unsigned, and whether the server takes it is what the network's
and the location's lines below say. Google refuses Megler the device key,
whose request carries a DroidGuard result: docs/MICROG.md, "Google's own
Play services: DroidGuard", says where and why.

**What a phone showed next** (0.1.0.684, a Lumia 650, Google Play services
26.43.30 updated through Aurora): Google Location Accuracy on, one scan
asked for by the module (its `hpsb`), three networks handed to it -- and
then no second scan in two minutes and no fix. The module runs on alarms of
its own (`GmsAlarm`, `dhmz`: on Android 12 and later through
`AlarmManager.setExact`/`setWindow` with an `Executor` and a `WorkSource`, or
`set` with a window, an interval and a `WorkSource`; its timers' names are
its wake locks', "NetworkLocationLocator", "NetworkLocationScanner",
"NetworkLocationActivityDetection"), and every one of those forms was a
signature that did nothing ("AlarmManager.setWindow(...) is a stub here,
first called from dlib.g", just after the module set
"NetworkLocationActivityDetection"); `cancel(OnAlarmListener)` did nothing
either. They are Android's now (`core/framework/src/android/app/
AlarmManager.java`): one alarm a listener, moved when set again, gone when
cancelled, told on its `Handler` or through its `Executor`, timed on a
thread of their own. And at each of its scans the module asks for the cells
around (`TelephonyManager.requestCellInfoUpdate`, `gezs.e`) and waits for
them on a latch (`geyj`) until a timeout: those forms never answered, and
answer now with no cells, as Windows gives an app none. It follows the
network by Android 12's `registerBestMatchingNetworkCallback`
(`NetworkConnectionMonitor`, `geup`), which now tells it as the other
callbacks do (it read the first state itself). A wake lock is held from
`acquire` to its `release` now (`isHeld` said false, and Google Play
services said "<tag> should be held!" 64 times in those two and a half
minutes). Ruled out on that log: the module's own location listener takes
only "gps" fixes (`CallbackRunner$MyLocationListener$1.a`), and Google Play
services had asked `LocationManager` for nothing but "passive", whose
Windows' fixes are named "network" -- no cell fix reached it as a GPS one;
and it trusts a scan's timestamps from the first, as long as they are
within an hour (`gezy`: "six scans" decides only whether to stop checking).

The log says more of it now: each alarm the first time it is set and goes
off ("MeglerAlarms", 40 lines at most: `"NetworkLocationLocator" set to go
off in 20.0 s (a listener's, told through an Executor)`), when no scan has
been asked for in a minute ("MeglerWifi": "no scan asked for in the last
60 s: 1 asked for so far, 1 made, the last asked for by hpsb"), a minute of
the network location's scans without a fix ("MeglerLocation": "Google's
network location: no fix in the last 60 s; it asked for 3 Wi-Fi scans in
them ..."), and whether the location server's name was looked up ("network:
Google's location server, "voilatile-pa.googleapis.com" ..., has 4
addresses", or that it was not found): what the server answered is inside
TLS.

**The fixes**, as `megler.LocationService` sees them on their way (a
`PendingIntent` of Google Play services' whose intent carries its network
location's `EXTRA_RELEASE_VERSION`): the app's own requests of
`LocationManager` are handed the better of a fix of Google's and Windows'
newest -- the more accurate, each taken 3 m less accurate for every second of
its age -- as on Android, where the network provider is Google Play services'
network location. An app of `LocationManager` alone gets none of Google's:
the module runs only for Google Play services' fused provider, which such an
app never binds, and Megler does not start it for `LocationManager` (GmsCore
read into the app's process -- seconds and tens of megabytes on a Lumia -- and
the phone's Wi-Fi networks sent to Google for an app that asked nothing of
Google). Google Play services' own requests ("gps" and "passive", its fused
provider's and its network location's, and its `getLastKnownLocation`: told
by GmsCore's class loader, the listener's or the closest up the stack, not by
any scope's, which an app's own other processes have too) are never handed
its own fixes back, and while a fix of its network location is fresh (a
minute) are handed Windows' from the satellites alone: Windows' cell fixes
came every second as "gps" ones, fresher than the Wi-Fi's, and are what its
collection takes satellite positions for. With none for a minute they have
Windows' as before. Google's network location does not need Google Play
services' package context to have an attribution tag of its own (066d60ea):
an app's `FusedLocationProviderClient` requests are made as the app, and the
module hands its fixes to the fused provider by its `PendingIntent`, not
through the location API that refuses Google Play services' own requests
with a null tag (`gerz.h`).

The log says, in the shell's lines and the framework's ("MeglerWifi",
"MeglerLocation"): what Windows says of the Wi-Fi ("wifi: Windows' access:
allowed, 1 Wi-Fi adapter; the Wi-Fi is on"), each of the first eight scans'
networks and then a minute's ("wifi: scan 1 found 14 networks (3 on 5 GHz),
the strongest at -48 dBm, in 2804 ms"), who asked for the first scans ("a scan
asked for by gezt") and to whom results were handed, Google Location
Accuracy's answer ("Google Location Accuracy on: the user was asked, and said
Allow"), Google's network location's first fix and then each minute's ("its
first fix, 24 m accurate", "4 fixes in the last 60 s, accurate to 18 m at best,
25 m the last; Windows' newest 640 m"), and when Windows' cell fixes stop and
start going to Google Play services.

The test app `wifi`, on the stand-in for the shell's Wi-Fi
(`core/tests/mg_wifi_standin.c`: four networks -- one UTF-8 name, a hidden one,
an ad hoc one -- the first a little weaker at each scan, the phone connected to
the first), asks for a scan and hears its broadcast on the main thread, reads
every field of the four results, a second scan's three seconds later, two
requests answered by one scan and its callback, the connection, and a result
through a `Parcel` (`run_wifi`: three scans of the stand-in's, the core's and
the framework's lines). The data app, which names no location permission, is
refused its scan and results. And `gms-host`, holding the location, binds the
location API of the stand-in for Google's own Play services, which has a
stand-in for Google's settings: the user is asked once, and
`network_location_opt_in=1` is written there. Windows' fix is the cell
network's 600 m in that run (`mg_location_standin_cell`), and the stand-in's
network location hands its fused provider a fix of 5 m as Google's does (a
`PendingIntent` of its own, sent with an `OnFinished`, the intent marked with
the module's release): the app's `getLastKnownLocation("network")` and the
first fix of its "gps" request are that one, named for the provider asked,
and the stand-in's own "gps" request is handed none of Windows' while it is
fresh. A second later an alarm of the stand-in's, set as `GmsAlarm` sets
theirs (`setExact` with an `Executor` and a `WorkSource`), goes off and its
second fix is sent. The data app's steps "alarm-listeners" (a listener's
alarm moved, cancelled, through an `Executor` with a `WorkSource`, with a
window, repeating), "wake-lock" (counted, uncounted, timed out) and
"cell-info-update" (no cells, told; the best-matching network callback
told) check the rest.

### Network service discovery: `NsdManager` over multicast DNS

`android/net/nsd/NsdManager.java`, `NsdServiceInfo.java` and `megler/Mdns.java`
(issue #74; the generated stand-ins did nothing and called no listener).
Discovery sends a PTR question for the type to 224.0.0.251:5353 at once and
then after 1, 2, 4 ... seconds (a minute apart at most) until it is stopped;
an instance is found once and lost on a goodbye (TTL 0) or when its TTL runs
out. Resolution asks SRV and TXT, then A and AAAA of the SRV's host, and fails
after 6 s. Questions go from a socket of their own port, so that a responder
answers the app directly (legacy unicast, RFC 6762 6.7) whatever holds 5353 on
the host (Windows' own mDNS); 5353 itself is joined with SO_REUSEADDR where the
host shares it, and a registration needs it: its PTR, SRV, TXT and the
network's addresses under an `Android_<hex>.local` host name are announced
twice, answered for while it is registered and said goodbye to at its end.
Where 5353 cannot be had a registration fails (`FAILURE_INTERNAL_ERROR`) and
discovery still works. Listeners hear on their executor, else on the
"NsdManager" thread, as on Android; the log tag is `MeglerNsd`. Wi-Fi P2P
stays absent (`WifiP2pManager.initialize` null, no
`android.hardware.wifi.direct`). The data app registers a service, finds it,
resolves it and unregisters it ("nsd", "nsd-loop").

### Custom Tabs: `megler/CustomTabs.java`

A browser's Custom Tabs connection (`android.support.customtabs.action.
CustomTabsService`), as androidx.browser's `CustomTabsClient.getPackageName`
looks for it on the default browser (issue #70: GitHub's sign-in asked for
Chrome or Firefox with two browsers there). Windows' browser
(`com.android.browser`) and every browser app of the phone that declares the
service answer for it in `queryIntentServices` and `bindService`, with a
connection of Megler's that speaks `ICustomTabsService`'s transactions:
warmup, a new session and `mayLaunchUrl` said done, post messages,
relationships and engagement signals refused. A browser's own service is never
hosted in the asking app. The tab is the browser's `ACTION_VIEW`, which the app
starts with the browser's package: Windows' browser opens the address, another
app's is started by the shell. The data app finds the default browser's
service and binds it ("custom-tabs", "custom-tabs-bound").

### Android's HTTP engine: `android.net.http.HttpEngine`

Android 14 gives apps an HTTP stack of the platform's, `HttpEngine`: Cronet,
Chromium's network stack, in the Tethering module, over a native library of
its own. Megler does not carry that library, and the framework had the API as
generated signatures: `HttpEngine.Builder.build()` answered null.

**Who takes it.** Cronet's own provider list (`CronetEngine.Builder`, which an
app carrying Cronet's API makes) offers HttpEngine only where
`SdkExtensions.getExtensionVersion(31)` is 7 or more. Megler said 0 until
0.1.0.748 (a generated stub, `SdkExtensions` in the overlay since), which no
Android 14 says: Android 14 came with 7 of R, S, T and U, the level that
brought `android.net.http` to Android 12 and 13. Cronet's list ranks an
HttpEngine whose version is below the one it prefers (133) under the others,
so an app's own Cronet, or Google Play services', is still taken where there
is one. The Google Play Store (53.7.23, `sxi.g` in the jadx of its classes3)
asks for HttpEngine itself on Android 14 when a server flag of its,
`NetworkOptimizationsAutogen` / `enable_bypass_sdk_extensions_check_for_platform_cronet_on_u`,
is on for the phone: "Device is eligible for platform Cronet and will attempt
to use it." It then builds the engine with no check of its own
(`HttpEngineNativeProvider.createBuilder`), and a null went into Cronet's
wrapper as its engine: every request of its Volley stack (`openConnection`)
and every gRPC call (`newBidirectionalStreamBuilder`, its channel to
play-fe.googleapis.com) ended on that null -- "Uncaught exception in the
SynchronizationContext. Panic!", no search suggestions as the user typed, and
Google Play services' modules (Maps, the OCR) never downloaded, since Google
Play services asks the Play Store's ModuleDelivery for them (a user's
Lumia 950, 0.1.0.681: "Error while loading ModuleDelivery: ... HttpEngine.openConnection
... on a null object", "Zapp module request failed: 1,-5007"). Where the flag
is off -- the Lumia 650's and the Elite x3's logs: "Device is ineligible for
platform Cronet and will use embedded Cronet instead" -- the Play Store uses
the Cronet it carries ("source: Statically Linked") and all of that works.
The Play Store has a fallback, OkHttp and gRPC's OkHttp transport, but only
for an engine whose build throws (`aeus.e` catches it and uses none); a null
it takes as an engine.

The Play Store's build for Android 14 (54.3.08-34, "Android 14+" on
APKMirror, the one Play gives a phone of SDK 34 when it updates itself)
carries no Cronet: no `libcronet.*.so` of any ABI in its APK, and of Cronet's
Java only `HttpEngineNativeProvider`. Its `ukb.a` takes HttpEngine where the S
extension is 7 or more ("Device is eligible for platform Cronet") and builds
Cronet's provider list otherwise, in which nothing is left
(`PlayServicesCronetProvider`, `NativeCronetProvider` and `JavaCronetProvider`
are names it tries, not classes it has), and `afdt.e` says what it says of any
failure there, "Cronet native library failed to load; Possible ABI mismatch.",
and falls back to OkHttp (a Spanish user's Elite x3 on 0.1.0.734, at every
start). With Android 14's extension levels it takes HttpEngine, Megler's
engine, and sets on its builder the options of stale DNS, QUIC (idle timeout,
in-memory server configs, handshake user agent) and connection migration
(path degradation): kept, as the others are. The earlier builds that carry
Cronet take HttpEngine too now, as on any Android 14 (the data app's step
"sdk-extensions").

**Megler's engine** (`megler.http`, in the overlay; `HttpEngine.java` there
hands the Builder's calls to `megler.http.EngineBuilder`, as Android hands them
to Cronet's builder through the hidden `IHttpEngineBuilder`) is Java over what
Android 9's libcore has, and a client of HTTP/2 of its own:

- `UrlRequest` (`Request.java`): Android's own HTTP client, libcore's
  `HttpURLConnection` (okhttp 2.7, HTTP/1.1), on the engine's threads, its
  redirects off: Cronet's states and callbacks -- `onRedirectReceived` and
  `followRedirect` (303, and 301 or 302 after a POST, go on as GET without the
  body; 307 and 308 rewind the upload), `onResponseStarted`, a `read` into the
  app's buffer at a time and `onReadCompleted`, `onSucceeded` at the body's end,
  `onCanceled` after `cancel()`, `getStatus`. The upload is the app's
  `UploadDataProvider`, read on its executor, of a fixed length or chunked, and
  closed when the request ends; one without a Content-Type is refused at
  `start()`, as Cronet refuses it. The client's own `X-Android-*` headers are
  not the response's (one of them gives the protocol, "http/1.1"); an app's
  Accept-Encoding is dropped, as Cronet drops it (the client asks for gzip and
  decodes it). https gets the platform's TLS and Android's host name check,
  whatever defaults the app set for `HttpsURLConnection` or for `SSLContext`.
- `BidirectionalStream` (`Stream.java`): what gRPC's Cronet transport makes, a
  request's body and its response flowing both ways at once. HTTP/2 over TLS
  alone (an http URL is refused, as Cronet's are): `H2.java`, `Hpack.java` and
  `Connections.java`. A connection is TLS by a context of the platform's own
  conscrypt, made by the provider's name ("AndroidOpenSSL") and kept for the
  process (the app's network security configuration and Android's authorities,
  as `HttpsURLConnection` trusts), the host's name checked by Android's
  `OkHostnameVerifier`, ALPN offering "h2" alone (a server that does not take
  it fails the stream, "net::ERR_ALPN_NEGOTIATION_FAILED"). Not
  `SSLContext.getDefault()`, as it was until 0.1.0.694: that one is the
  process's to set, and Google Play services' ProviderInstaller sets it, in
  every process it runs in, to the Conscrypt GmsCore carries
  ("GmsCore_OpenSSL"), whose sockets take no ALPN protocols from
  `SSLParameters` (its `Platform.setSSLParameters` reads the host name, the
  endpoint identification and the cipher order; GmsCore 26.41.31). On a
  Lumia 950 (0.1.0.690) the provider was installed 2.5 s before the Play
  Store's first stream, "h2" was never offered, and every stream to
  play-fe.googleapis.com ended "did not take HTTP/2 (ALPN none)". One or
  more for each host and port, shared by the engine's streams, the first
  thread that needs one making it while the others wait for it. This side's
  settings: no push, a megabyte that a stream may receive ahead of the app's
  reads and 16 MB for the connection, given back by WINDOW_UPDATE as the app
  reads, half a window at a time; what is sent waits for the server's windows.
  The response's first HEADERS are its headers (1xx skipped), a later one with
  END_STREAM its trailers, kept apart and handed to
  `onResponseTrailersReceived` before the body's end; header compression is
  RFC 7541's both ways (the encoder writes plain literals, never indexing the
  sensitive ones; the decoder has the dynamic table and Huffman's code, from
  the code lengths of Android 9's okhttp). A connection with no stream for
  five minutes is let go; one the server has said nothing on for 30 s is
  asked for a PING when it is taken again and closed if no answer comes in
  10 s (a phone that was suspended, a network that changed). GOAWAY: what the
  server did not take fails as a closed connection's, which may be tried again.
  Android 9's own HTTP/2 (okhttp 2.7's `FramedConnection`) is not used: its
  stream merges a response's trailers into the headers it has already handed
  over, so where a response's frames arrive together -- a unary gRPC call's,
  often -- gRPC's status would be read as a header; and its settings' methods
  are its package's alone.
- `openConnection` and `createUrlStreamHandlerFactory`: libcore's
  `HttpURLConnection`, made through libcore's own handlers
  (`com.android.okhttp.HttpHandler`, `HttpsHandler`), so that the factory,
  installed as the process's, does not come back to itself.
- Failures as Android's engine says them: a `NetworkException` with Android's
  error code and Chromium's name of the error in the message ("Exception in
  BidirectionalStream: net::ERR_CONNECTION_REFUSED (...)"), the Java exception
  its cause; a `CallbackException` for what the app's callback or upload
  threw. `HttpException` keeps its message and cause (the stub dropped both),
  and `QuicOptions` the hosts and values it is given (the stub's
  `addAllowedQuicHost`, which the Play Store's Cronet wrapper calls, was a
  signature alone).
- The builder checks what Cronet checks (the storage folder there, a disk
  cache with one, 32-byte pins, QUIC hints' hosts); the options of QUIC, the
  cache, Brotli, DNS and connection migration are kept and change nothing,
  and public key pins are kept and not enforced, which the log says once
  ("HttpEngine: the app pins public keys (...): kept, not enforced here").
  `getVersionString()` is "1.0.0.0": Cronet's list ranks an HttpEngine below
  the version it prefers (133) under the Cronet an app carries, so where both
  are offered, Chromium's stack is taken. The default user agent is Android
  14's form, "AndroidHttpClient (Linux; U; Android 14; ...; Cronet/1.0.0.0)".
  `shutdown()` with requests running is refused, and nothing starts after it.

The log says it: "HttpEngine: the app made one: Megler's own ...", once a
process; each HTTP/2 connection made, with TLS's protocol and suite and the
time it took, the first sixteen ("HttpEngine: HTTP/2 to <host>:<port>
(<protocol>, <suite>) in <n> ms"); and the network failures of requests and
streams still running (not those the app ended), the host alone, the first
twenty ("HttpEngine: a stream to <host> failed: ...").

**Tested** in the data app (`HttpEngineSteps.java`; `mg_java_tests.c` checks
the steps and the lines): "http-engine", the builder as the Play Store drives
it, the version and user agent, what is refused, `shutdown`; "http-engine-request",
a GET redirected (302, a relative Location) and followed, read four bytes at a
time on the app's executor, the URL chain, status, protocol and a header of
two values, no X-Android-* headers, the user agent and the app's header sent,
a 404 and its body; "http-engine-upload", an upload of a fixed length given
five bytes a read and a chunked one, each provider closed, one without a
Content-Type refused, a 303 after a POST followed as a GET without the body;
"http-engine-failures", a refused connection (ERROR_CONNECTION_REFUSED), an
exception of the app's callback and of its upload (CallbackException, theirs
the cause), a cancel in the middle of a body; "http-engine-connection", the
engine's URLConnection and a URL of its handler factory's. These run on both
hosts, against an HTTP/1.1 server of the app's own on 127.0.0.1. Where
conscrypt's TLS is (qemu), against an HTTP/2 server of the app's own over TLS
(localhost, the test authority the app's configuration trusts, ALPN h2), whose
frames are written by hand and which shares no code with the engine:
"http-engine-own-tls", the process's first connection of the engine's made
while the default `SSLContext` is one that gives no sockets at all: the stream
is answered over HTTP/2, the context was asked for nothing and is the default
still; "http-engine-stream", two echoes at once on one connection, each writing twice
and ending as gRPC does, the headers before the body, the trailers
(grpc-status 0) before its end, and a GET, whose HEADERS end the request; the
server saw the engine's settings, pseudo-headers and headers;
"http-engine-stream-flow", 200 000 bytes up to a server whose streams take
16 KB at a time and 1.25 MB down, past the megabyte a stream may receive ahead
(the server waits for the engine's WINDOW_UPDATE), CRC32s equal, no window
ever overrun; "http-engine-stream-cancel", a stream canceled (RST_STREAM
CANCEL at the server), one the server resets (NetworkException, INTERNAL_ERROR),
an http URL refused, an exception of `onStreamReady` (CallbackException, the
stream reset); "http-engine-hpack", RFC 7541's C.6.1 to C.6.3 as three
responses on one connection after a size update of the table to 256 bytes,
the second padded and the third cut by a CONTINUATION: each status and header
as the RFC has them. Once, against Google's own front end (2026-11-10, the
engine's classes on a desktop JVM, with its TLS): HTTP/2 to
play-fe.googleapis.com over TLS 1.3, Google's compressed headers read, and a
gRPC call to the Play Store's BrowseService without credentials answered in
its trailers, apart from the headers ("grpc-status" 7, "Permission denied on
the service."); a request to www.google.com/generate_204 got its 204. **On a
phone** it has run in one user's Play Store (the Lumia 950 above), where no
stream got through; with the platform's context it is **not tried on a phone**
yet: the Play Store's log there says "HttpEngine: the app made one" and its
HTTP/2 connections ("HttpEngine: HTTP/2 to play-fe.googleapis.com:443 ...")
when the flag is on, and search suggestions answer.

Not there: QUIC; an HTTP cache (`wasCached` is false); Brotli; public key
pinning; HTTP/2 for `UrlRequest` (it is HTTP/1.1, as Android's
`HttpURLConnection` is); `bindToNetwork` (there is one network); request
priorities. Cookies follow libcore's: a `CookieHandler` the app installed is
used by `UrlRequest` too, which Cronet's own store would not be; cleartext is
allowed where libcore allows it (Megler's libcore does not consult the app's
network security configuration for it).

### Sound from Java

`megler.Audio`'s natives (`drivers/mg_java_audio.c`) are what the framework's
`AudioTrack`, `MediaPlayer` and `SoundPool` play through, on the mixer of
`ndk/mg_audio.c`:

- a track (an `AudioTrack`; the music a `MediaPlayer` decodes and writes) is
  one of AAudio's written streams (`mg_pcm_*`, `ndk/mg_aaudio.c`): 16-bit PCM
  at the track's rate and channels, 100 ms of it waiting at most. A blocking
  write waits for room only while the track plays, as Android's does
  (`AudioTrack::obtainBuffer` is non-blocking unless the track is active, and
  `pause()` and `stop()` interrupt a write that waits): one into a track that
  is paused, stopped or not yet played takes what fits and returns, and one
  that waits returns with what it took when the track is paused, stopped,
  flushed or closed (data app "audio-track-paused"). It waited for the play
  whatever the state, and TikTok Lite's players paused for a swipe back kept
  a thread in `AudioTrack.write` for good: the feed's next clip never played
  (0.1.0.919). A static track's own thread waits for its play itself;
- a sound (`SoundPool`) is decoded whole when loaded, and each play of it is a
  voice of the mixer at the sound's rate times the play's, with its two
  volumes and its loops;
- a decoder reads what the app has in memory or behind a descriptor:
  - Ogg Vorbis through stb_vorbis (`core/third_party/stb_vorbis`, public
    domain; Windows has no Vorbis decoder);
  - WAV (8, 16, 24 or 32-bit PCM, or float), read here;
  - anything else (MP3, AAC and M4A, FLAC, WMA) through the shell's decoder
    (`megler_media_host`). It wants a file, so the bytes are written to one
    under `media/` in the data folder, named for what they are, and deleted
    with the decoder. The shell's reader (`player/MediaHost.cpp`) was made
    for films and refused a file with no picture ("no picture in the file");
    on the phone Spotify's SoundPool sounds, MP3s, were all refused so. A file
    with no picture at all is opened for its sound now (width and height 0,
    as `megler_media_host` allows); a picture that is there and cannot be
    decoded still makes the film one that cannot be played. The PC test
    (`--codec-windows`, which builds MediaHost.cpp in) reads the data app's
    `tone.mp3` and `tone.m4a`: half a second of 440 Hz each, as sound alone.
  A decoder gives 16-bit samples, at most two channels.
- the shell's decoder gives a file's pictures as well (`decVideo`: the next one
  into a bitmap, with its time; `decInfo` its width and height). `MediaPlayer`
  (the overlay's, `core/framework-overlay/android/media/MediaPlayer.java`)
  draws each on the Surface given by `setSurface` or `setDisplay`, fitted or
  cropped (`setVideoScalingMode`), once its clock reaches the picture's time:
  the track's position while there is sound, a monotonic clock after it or
  without it. One worker decodes and writes, and stop, reset and release wait
  for it; a generation number keeps an old worker or a cancelled
  `prepareAsync` from reporting. A source is read whole into memory (256 MiB
  at most), an HTTP one while preparing, with the headers given. `VideoView`
  plays through it, and puts off `start` and `seekTo` until it is prepared.
  (mayconus's work, docs/LUMIA-950XL.md.)

The mixer gained per-channel volumes and a rate that can change
(`mg_voice_set_gains`, `mg_voice_set_rate`) for these.

The data app's steps:
- "audio-track": a playing track takes a second of PCM in about a second;
- "media-player": a WAV the step writes plays to its end in about its half second;
- "media-player-ogg": the Ogg asset `tone.ogg` (440 Hz, half a second, made
  with ffmpeg's libvorbis), through its descriptor, plays to its end likewise;
- "sound-pool": the same asset, loaded and then played.

### Decoders for MediaCodec

`megler.MediaCodecNative`'s natives (`drivers/mg_java_media.c`) are what the
framework's `MediaCodec` decodes through. `MediaCodec` itself is the framework's own
Java: it decodes each queued buffer at once, on the thread that queues it,
keeps the outputs in order for `dequeueOutputBuffer` or for the `Callback`
on its handler (ExoPlayer's asynchronous mode), and draws a picture that is
released with `render` into the output `Surface` with `lockCanvas`, scaled
to it. The decoding proper is the shell's, through a call of its own in
`megler.h`, `megler_codec_host`: a decoder of a kind (H.264, H.265, AAC, MP3)
opened with the stream's configuration, fed one sample at a time, giving
pictures (NV12 or RGBA) and blocks of 16-bit sound. The shell's side is
Media Foundation's synchronous decoder transforms (`player/CodecHost.cpp`):
found with `MFTEnumEx`, fed with `ProcessInput`, emptied with
`ProcessOutput`, a change of size or format followed, NV12 pictures held in
the shell's own buffers until the core lets them go (P010, which a decoder
of ten-bit streams may offer alone, is copied out as NV12, the high eight
of each sample's ten bits), sound asked for as 16-bit PCM in two channels at
most, each decoder on a thread of its own.
Picture decoders are asked for low latency (`MF_LOW_LATENCY`): a picture
then comes out as soon as the stream's own reordering allows, as from
Android's decoders, rather than once the decoder's whole picture buffer is
full (on this PC's H.264 decoder, after 2 units of the test stream instead
of 18 to 24, varying with its threads). The flag file
`codec-no-low-latency` brings the decoders' own way back.
What the core does between an app's buffers and that call:

- **Pictures.** An app may hand H.264 and H.265 over with start codes or
  length-prefixed, with the parameter sets in the stream, as csd-0 and csd-1
  (or as MP4's avcC or hvcC record), or in a buffer flagged as codec-specific
  data. The shell is given Annex-B alone, without access unit delimiters,
  and the parameter sets in front of the first unit after a start or a flush
  when the unit does not carry them.
- **Display order.** Media Foundation's decoders give pictures in display
  order. A decoder that gives them in decode order says how
  far out they can be (`reorder`): that many are held, sorted by time, the
  earliest going on as each new one comes, all of them at the end of the
  stream. A flush drops what is held. In low-latency mode a Media
  Foundation decoder trusts the stream to say how far its pictures are
  reordered; should one come out after a later one has gone on, that is
  said in the log, and four are held back from then on (twice as many each
  time it happens again, up to sixteen).
- **Sound.** One packet per buffer. AAC's AudioSpecificConfig is csd-0 or a
  codec-specific buffer; ADTS headers are taken off, and the first one is the
  configuration when there is no other; with neither, one is made from the
  format's rate and channels. MP3's rate and channels are its first frame's.
- **AAC that Windows does not decode.** Windows' AAC decoder (Media
  Foundation's) takes AAC LC and HE-AAC v1 and v2 alone, and Android's has
  decoded xHE-AAC (USAC, audio object type 42) since Android 9: Facebook's
  videos all have xHE-AAC sound. Every other audio object type libxaac
  decodes -- xHE-AAC, AAC-LD (23), AAC-ELD (39), Main, LTP, ER LC -- goes to
  Ittiam's libxaac, Android's own xHE-AAC decoder (`external/libxaac`,
  Apache 2.0), compiled into the core on every processor in plain C
  (`core/third_party/libxaac`, `core/src/xaac`), as does any AAC where the
  shell has no AAC decoder. `xaac/mg_xaac.c` drives it as Android's
  `c2.android.xaac.decoder` does (`C2SoftXaacDec.cpp`): the
  AudioSpecificConfig starts the decoder, each access unit gives a frame of
  16-bit PCM (2048 samples for xHE-AAC with 2:1 eSBR; of a USAC pre-roll the
  unit's own frame), libxaac's MPEG-D DRC decoder applies the stream's
  loudness and DRC metadata with the format's `aac-target-ref-level`,
  `aac-drc-cut-level`, `aac-drc-boost-level`, `aac-drc-heavy-compression`
  and `aac-drc-effect-type` (`MediaCodecNative.setDrc`; Android's defaults,
  -16 dB, full cut and boost, heavy compression, "limited playback range",
  where the format has none; `aac-encoded-target-level` is taken and not
  used, as by Android's), more than two channels are mixed down to two, and a
  unit it cannot decode gives a frame of silence. The frames wait in the
  codec with their packets' times until Java takes them. The log says
  "media codec: an AAC decoder of libxaac's (audio object type 42)" and
  "xaac: libxaac's decoder for audio object type 42 (xHE-AAC), ... with the
  stream's MPEG-D DRC".
- **A picture to the screen.** `renderFrame` turns the shell's picture into
  the `Bitmap` MediaCodec draws: NV12 to colour with BT.601 or BT.709, video
  range or full, as the stream says, and as Android does when it says
  nothing (BT.601 under 720 lines, BT.709 from there), from tables, a block
  of 2 x 2 pixels at a time.

`MediaCodecList` (the overlay's) lists a decoder for each kind the shell
says it has, and AAC wherever the shell has decoders at all (see below). A picture decoder's `VideoCapabilities` are the device's, as a
phone's `media_codecs.xml` says them: the shell's `limits`
(`megler_codec_host`; `CodecHost` asks the graphics processor's DXVA decoder
for H.264's VLD or HEVC's Main profile and the largest picture it takes, as
Chromium asks it, never past what the processor's class decodes: an Adreno
304's 1080p at 30, an Adreno 405's or 505's 1080p at 60, an Adreno 330's,
4xx's from 418 and 5xx's from 508 4K at 30; without a DXVA decoder what the
class decodes in software, 720p at 30 on an Adreno 304; 1920 x 1088 at 30
where nothing can be said). From that picture and rate: sizes either way
up to it (Android's can-swap-width-height), blocks of 16 x 16 as many as it
has and as many a second as its rate gives (a smaller picture faster, up to
240), the performance points, and each profile at the highest level whose
usual stream fits (H.264 4.1 is 1080p at 30, 5.1 4K at 30; HEVC 4 and 5
the same), with that level's bit rate. `createFromProfileLevel` gives a
level's own limits. The log says each kind's limits once ("codec: H.264
pictures up to ...").

The AAC decoder lists AAC LC, HE-AAC v1 and v2, AAC-LD, AAC-ELD and xHE-AAC, so
`isFormatSupported` and `findDecoderForFormat` find it for a format with
profile 42, as Android's AAC decoder lists them. Its audio decoders say
they are software only and not the vendor's (`isSoftwareOnly`), as
Android's `c2.android.*` audio decoders do; the video decoders stand for a
phone's hardware ones.

The tests:
- the core's ("the decoders behind a Java app's MediaCodec", both hosts and
  the phone's Self-test): `core/tests/mg_codec_standin.c` stands in for the
  shell's decoders and decodes nothing, but refuses a unit that is not
  Annex-B, has no slice, or comes first without the parameter sets, refuses
  ADTS, and hands pictures out in decode order (`reorder` 4), each a grey
  whose luma says its time. Ten units in decode order come out as ten
  pictures in display order in the right grey, with the parameter sets as
  csd in Annex-B, as an avcC record with length-prefixed units, in the first
  unit, and in a codec-config buffer; a flush with four held drops them and
  the four after it come out alone; AAC with csd, with a configuration over
  what the format said, with a codec-config buffer, and with ADTS and none;
  MP3 whose first frame says 22050 Hz in one channel; NV12's red in BT.601
  and BT.709, video range and full, and RGBA. And a decoder that says it
  gives pictures in order and does not: after the first picture out of
  place the rest come in order, and after a flush all of them.
- the data app's steps, under qemu with the same stand-in (the assets
  `avc.mgau`, `aac.mgau`, `mp3.mgau`, made by `tools/media-test-streams.py`
  with ffmpeg: 24 pictures of H.264 with two B-pictures between references
  and an IDR at 0 and 12, 168 x 94; half a second of a 440 Hz tone as AAC LC
  and as MP3):
  - "codecs": the stand-in's three decoders listed, one found for a film's
    format and made, and H.265 an `IOException`;
  - "codec-avc": csd-0 and csd-1, each picture shown on a `Surface` over a
    `SurfaceTexture`: the output format, then the 24 pictures in display
    order, then the end of the stream; the last one is in the
    `SurfaceTexture` in its grey;
  - "codec-avc-flush": seven units, a flush, then from the IDR at 12: only
    pictures 12 to 23 come out;
  - "codec-avc-flush-stale": an input buffer and an output the app held from
    before a flush, queued and released after it: both refused with a
    `CodecException`, as Android refuses a buffer that is not the app's
    (-EACCES), and pictures 12 to 23 all come out, none twice. The overlay's
    `MediaCodec` keeps which buffers are the app's, as Android's does: an
    input from `dequeueInputBuffer` or `onInputBufferAvailable` until it is
    queued, an output from `dequeueOutputBuffer` or
    `onOutputBufferAvailable` until it is released; a flush or a stop takes
    them all back at once, waits for a sample being decoded on another
    thread, and nothing queued before it reaches the decoder or the app after
    it. TikTok Lite's player flushes its H.265 decoder on one thread to play
    the next clip on it (the shell then makes the decoder anew, 0.1 to 1 s)
    while its other threads still queue and release; at a swipe the next
    clip never showed a picture (0.1.0.916);
  - "codec-avc-async-flush": the asynchronous mode's flush from a thread of
    the app's and `start()` posted to the callbacks' thread, as TikTok Lite's
    `AJMediaCodec` makes them: nothing between, then all eight input buffers
    again, pictures 12 to 23 and the end;
  - "codec-avc-inband": the parameter sets in a codec-config buffer;
  - "textureview-kept" (its result "textureview-kept-done", which the runner
    waits for): two TextureViews whose listeners keep their textures when
    they are detached (`onSurfaceTextureDestroyed` false), as TikTok Lite's
    TextureViewHolder does. The overlay's TextureView lives as Android's
    (`getTextureLayer`, `releaseSurfaceTexture`, `setSurfaceTexture`): a
    detached view's texture is its no more either way; one the app gives back
    with `setSurfaceTexture` is shown again with no
    `onSurfaceTextureAvailable` (only a texture the view makes is told of),
    one not given back is replaced by a new one, told; `setSurfaceTexture`
    releases the texture the view had. Megler told of the kept texture again
    at every attach, and TikTok's feed ran its waiting play and prerender
    commands at every swipe out of turn (0.1.0.917: the next clip never
    played);
  - "codec-avc-async": the callbacks on a `HandlerThread`, the 24 pictures in
    order on its thread ("codec-avc-async-done", which the runner waits for);
  - "codec-aac", "codec-aac-adts", "codec-mp3": a block of PCM for each
    packet, 44100 Hz in two channels;
  - "codec-aac-profiles": the AAC decoder found for profiles 2, 42 and 39 and
    for none, and no decoder for a profile it does not list (AAC SSR, 3);
  - "codec-xhe": `xhe.mgau` (`tools/media-test-streams.py --xhe`, made with
    libxaac's own encoder: a second of the 440 Hz tone as xHE-AAC with
    MPEG-D DRC, 22 units) through `MediaCodec` with DRC keys in the format,
    decoded by libxaac: 22 blocks of 2048 frames, 44100 Hz in two channels,
    sound and not silence;
  - "codec-avc-full": units queued and no output taken: the decoder is
    full (`dequeueInputBuffer` says try again) with eight pictures or more
    waiting, before all 24 are in; once the waiting ones are released it
    takes input again, and all 24 come out in order.
- the shell's own decoders on a PC (`tools/build-tests.sh win`, as
  `mg_tests --codec-windows`: `core/tests/mg_codec_tests.c` over
  `player/CodecHost.cpp`, built into the test program with
  `core/tests/mg_codec_windows.cpp`), fed the same streams and
  `avc-small.mgau`. On this PC (Windows 11) MFTEnumEx finds "Microsoft H264
  Video Decoder MFT", "HEVCVideoExtension" (the Store's), "Microsoft AAC
  Audio Decoder MFT" and "MP3 Decoder MFT", and:
  - H.264, with the parameter sets as csd, in the first unit, in a
    codec-config buffer, and as avcC with length-prefixed units: all 24
    pictures in display order (Media Foundation's decoder reorders them
    itself), the first after 2 units, each 168 x 94 out of 176 x 96
    decoded, its luma and its colour after `renderFrame` the grey its number
    says; a flush after seven units (pictures 0 to 5 out by then) and then
    from the IDR at 12 gives 12 to 23 alone; and a stream that goes on at
    96 x 64 after a codec-config buffer gives all 36 in order, each at its
    own size;
  - H.265 the same three ways and the flush (168 x 94 of 168 x 96, the first
    picture after 3 units), and H.265 Main 10 (`hevc10.mgau`, ten bits a
    sample) likewise, which this PC's decoder hands out as NV12 itself; and
    both once more with P010 taken where it is offered beside NV12
    (`CodecHost::preferTenBits`, for the tests), which is the way of a
    decoder that offers P010 alone: rows of 336 bytes for 168 pixels, made
    NV12, every picture in order in its grey;
  - AAC raw with csd-0 and with ADTS headers alone: 23 blocks of 1024 frames,
    44100 Hz in two channels, the tone 440.0 Hz at 8181 RMS (the stream's
    8192); MP3 configured without a rate: 23664 frames of the 24192 the
    frames hold (the decoder's own delay), 440.0 Hz at 7782 RMS;
  - H.264 and AAC decoded at once on two threads, five times each, every run
    whole;
  - xHE-AAC (`xhe.mgau`), by libxaac in the core whatever the host: 22 blocks
    of 2048 frames, 44100 Hz in two channels, the tone 440 Hz at about 1960
    RMS, the stream's MPEG-D DRC applied with Android's defaults (libxaac's
    own test decoder gives the same with `-target_loudness:-16 -effect:3`;
    without the DRC the tone is 8100 RMS).
  And timed (`mg_codec_speed_run`) on two seconds of ffmpeg's moving test
  picture at 720p and 1080p, made into `build/media-speed` by
  `tools/media-test-streams.py --speed` (not kept in the repository): on
  this PC (the test program's `/O1`), H.264 at 720p 3.2 ms a picture to
  decode and 4.3 ms for `renderFrame` to turn it into a bitmap, at 1080p
  5.7 and 9.8 ms, H.265 at 1080p 3.9 and 10.6 ms; the first picture after 3
  units (three B-pictures between references; H.265 after 4). The
  conversion cost more than the decoding, so `renderFrame` takes its terms
  from tables now and does a block of 2 x 2 pixels at a time, the pixels
  unchanged: a picture of 1920 x 1080 in 3.8 ms where it took 13.0, built as
  the app is (`/O2`). The speed run times it alone first, with no decoder at
  work beside it (4.4 ms in a `/O2` build of the test program, 6.8 in the
  usual `/O1` one); with the decoder's threads at work beside it the times
  wander by a half.
- the same on a phone: `tools/build-appx.sh arm --auto codec` packs the
  streams and makes the timed ones into the package's folder `codec`, and
  the auto run goes through both with the phone's own decoders, a line each
  into `megler-auto.log` (`tools/phone.py auto` fetches it), starting with
  which decoder the phone has for each kind.

**On the phone** (HP Elite x3, 2026-10-18, packages 245 to 248):
- **The decoders.** For H.264, Microsoft H264 Video Decoder MFT. For H.265,
  HEVCVideoExtension, then Microsoft H265 Video Decoder MFT. For AAC,
  Microsoft AAC Audio Decoder MFT. For MP3, MP3 Decoder MFT. All are
  synchronous.
- **HEVCVideoExtension never returned from its first `ProcessOutput`.** The
  first run of the speed and order checks stood still there; nothing else
  moved. So every call of a decoder's is limited now (`callLimit`, 8 s, in
  `CodecHost.cpp`). A call that has not returned by then is given up on: the
  core is told the call failed, the decoder and its worker's thread are left
  to it, and a later call answers at once. The decoder's name is said in the
  log with the call it was in, and written to `LocalState\codec-hung.txt`, so
  that no later open, in this run or the next, takes it; the next decoder for
  the kind is taken instead. On the phone that is Microsoft's own H.265
  decoder: the second run went past HEVCVideoExtension at once. The PC test
  checks the limit itself (`CodecHost::checkCallLimit`).
- **What passes:** H.264 in every form of parameter sets, a flush, a change of
  size, all in display order with the right pixels; H.265 and H.265 Main 10
  through Microsoft's decoder; AAC raw and with ADTS; MP3; two decoders at once.
- **What does not:** after a flush, Microsoft's H.265 decoder gives the first
  picture (12, the stream's IDR) black, and one picture or three short at the
  end. Telling it of a discontinuity and a new start of the stream changed
  nothing (tried, not kept), nor did low latency off. The test stream is
  x265's, whose GOPs may be open: whether a stream of a phone's camera or a
  service does the same is not known.
- **Speed**, a picture each:

  | Stream | Decode | NV12 to a bitmap | Pictures a second |
  |---|---|---|---|
  | H.264 720p | 21 to 29 ms | 5.0 ms | 29 to 39 |
  | H.264 1080p | 47 to 55 ms | 11.8 ms | 15 to 17 |
  | H.265 1080p | 11 to 17 ms | 14.2 ms | 31 to 40 |

  `renderFrame` alone takes 9.6 to 10.6 ms for 1080p. Microsoft's H.264
  decoder works in software here; it would use the graphics processor if it
  were given a Direct3D device manager, which it is not yet.

### Protected media: there is no DRM

Megler has no content decryption module: no Widevine, no PlayReady, no
ClearKey, and no secure decoder. It says so the way an Android device without
a scheme does, and nothing pretends otherwise (no keys, no attestation):

- `MediaDrm.isCryptoSchemeSupported` (all three forms) and `MediaCrypto.
  isCryptoSchemeSupported` are false for every UUID, and `MediaDrm.
  getSupportedCryptoSchemes()` is empty;
- `new MediaDrm(uuid)` throws `UnsupportedSchemeException` and `new
  MediaCrypto(uuid, data)` throws `MediaCryptoException`, with Android's
  messages; `MediaDrmException`, `MediaDrmResetException` and
  `MediaCryptoException` keep their messages (they were generated classes
  that dropped them);
- `MediaCodecList` has no `.secure` decoder, no decoder has
  `FEATURE_SecurePlayback`, a format that requires it finds none, and
  `MediaCodec.queueSecureInputBuffer` of an encrypted sample throws
  `MediaCodec.CryptoException` (`ERROR_UNSUPPORTED_OPERATION`).

`MediaDrm` was a generated class: an object whose `openSession()` was null.
A player went on with it until the null failed somewhere inside it (HBO Max:
a `NullPointerException` in its DRM session, retried four times). Now
ExoPlayer and media3 take the path they have for such a device: their
`FrameworkMediaDrm` cannot be made, and the session fails with "Attempting
to open a session using a dummy ExoMediaDrm" (media3's error 6006), or the
app is told the scheme is unsupported (6001) where it asks first. An app
that streams only protected video shows its own error for that; it cannot
play here. Clear streams play as before.

The test app `data`: "drm-no-scheme" and "drm-no-secure-decoder".

### The cameras

An app's `android.hardware.Camera` -- the old camera API, deprecated since
Android 5 and still what most code scanners use, VK mp3 mod's sign-in by QR
code among them (budiyev's code-scanner over ZXing) -- is the overlay's
`Camera.java`, Android 9's class written out in Java, over the natives of
`megler.CameraNative` (`drivers/mg_java_camera.c`), over the shell's cameras
(`megler_camera_host` in megler.h).

VK mp3 mod (version 190) scans two ways, both in its DEX files: code-scanner
in `BarcodeScanFragment` (`open(n)` on a thread of its own, a `SurfaceView`
by `setPreviewDisplay`, `setPreviewCallback`, autofocus),
and a ZXing scanner of its own in `BarcodeShareFragment` (`open()`, a
`TextureView`'s `SurfaceTexture` by `setPreviewTexture`,
`setPreviewCallbackWithBuffer` with a buffer added back after each frame,
`autoFocus` straight after `startPreview`). Neither takes a picture. The QR
sign-in is the second (seen on the phone, package 267: its
`CameraConfigurationUtils` lines, "preview size = 640x640, view size=770"):
a `DialogFragment` whose `TextureView`, 220 dp square, sits in a
`BarcodeViewfinderLayout` that paints its corners over with an inverse
path. That path was the white over the picture on the phone (`Path.java`
in the overlay's list above).

- **The cameras.** `getNumberOfCameras` and `getCameraInfo` (which way the
  camera faces, how many degrees its picture is turned) are the shell's
  answers; `open()` is the first camera at the back, or null where there is
  none. `PackageManager.hasSystemFeature` says `android.hardware.camera`
  (one at the back), `.any`, `.front`, `.autofocus` and `.flash` from them:
  a back camera's focus and light are known once it has been opened (the
  shell keeps what it saw), and until then focus is taken as there and a
  light as not. The CAMERA permission is a dangerous one ("Permissions", in
  Design): an app requests it and Windows asks the user, once; the camera
  test app's stand-in for the shell grants it.
- **Opening.** `open(n)` connects; as on Android 9, whose `native_setup`
  answers `EACCES` whenever the camera service gives no camera, every
  failure -- refused, held by something else, no such camera -- is a
  `RuntimeException("Fail to connect to camera service")`, and the log says
  which ("camera: camera 0 could not be opened: ..."). The camera's event
  handler is on the looper of the thread that opened it, or the main one.
- **Parameters** are Android's: a map of keys and values in the order they
  were set, `flatten` as `k=v;k=v`, `unflatten`, and every getter and setter
  reading and writing Android's keys, so that `get("preview-size-values")`
  works as it does there. What a camera's driver would start with and offer
  is made from what the shell says the camera does: its preview sizes (up to
  1920 x 1080, the largest first; the preview starts at the largest within
  1280 x 720), NV21 (`yuv420sp`) and YV12 (`yuv420p`), its frame rates and
  their ranges, focus modes `auto`, `continuous-picture`,
  `continuous-video` and `macro` where it focuses close up (`fixed`
  otherwise), flash modes `off` and `torch` where it has a torch (none at
  all otherwise: `getSupportedFlashModes()` is null, as on Android), one
  scene mode, white balance, effect and antibanding each, no zoom, no
  exposure compensation, no focus or metering areas, and a focal length and
  angles of view that are a phone's usual (made up). `setParameters` refuses
  what is not offered as a driver does (`RuntimeException("setParameters
  failed")`, the key and the value in the log), and applies the focus mode
  and the torch at once while the camera previews.
- **The preview.** `startPreview` starts the shell's camera at the preview
  size and at the slow end of the preview's frame rate range, but not below
  15 frames a second unless the range's top is (a camera may run anywhere in
  its range; a scanner's usual 15 to 30 is then 15, half the pictures to copy
  into the app's Java and to show), and a thread of the camera's own
  ("Camera preview N") waits for its news (`waitNews`): a picture, an end
  of focusing, the camera gone. A camera that streams faster than it was
  started at (the shell takes the nearest rate it has, and a phone's preview
  may have only 30) has the pictures that come sooner than four fifths of the
  period after the last one kept dropped before they are copied. The core
  copies each picture it keeps as it comes (the shell's memory is its own for
  the call alone), NV12 into NV21, in three buffers -- the one the shell's thread fills, the latest whole one,
  the one the preview thread works from -- so that neither waits for the
  other and a picture not taken in time is replaced by the next. Each
  picture goes to the app's preview callback first and then to the view,
  the slower of the two, as Android's camera hands both out at once. For the
  view the picture is drawn into a `Bitmap` of the turned size, mirrored
  first for a front camera, then turned by `setDisplayOrientation`, as
  Android shows a preview (BT.601 video range, from tables; on the phone's
  ARM with NEON, in blocks of 8 x 8, eight pixels converted at a time and a
  block turned a quarter in registers, the tables' sums to the bit;
  elsewhere in squares of 32 x 32 of the result, so that a turned picture's
  columns are read from rows still in the processor's cache, and in blocks
  of 2 x 2 that share one V, U pair -- a pixel at a time, down the
  picture's columns, it took most of a scanner's time on the HP Elite x3,
  and 31 to 35 ms a 1280 x 720 picture in squares); the bitmap is
  then posted whole as the surface's front buffer (`meglerPostBitmap`, on the
  `SurfaceView` given by `setPreviewDisplay` or the `SurfaceTexture` given by
  `setPreviewTexture`, which a `TextureView` shows), and the view scales it
  to its size. Drawn into a canvas of the surface's first, it would be read
  back from the graphics processor once a picture. Two bitmaps take turns,
  and a `SurfaceView` whose window has not yet drawn the last picture is not
  given another (`meglerFrameDrawn`). Any other surface gets the picture drawn
  into its `lockCanvas`, scaled. A `SurfaceTexture` drawn by OpenGL ES gets
  the posted picture on its texture at `updateTexImage` (see "A
  `SurfaceTexture` consumed with OpenGL ES").
- **Preview frames**, as Android's JNI hands them: with `setPreviewCallback`
  a new array for each picture, but the next is copied only once the message
  with the last one is being handled, as Android re-arms its one-shot mode
  in `handleMessage` -- a slow callback misses pictures rather than having
  them queue; with `setOneShotPreviewCallback` one picture; with
  `setPreviewCallbackWithBuffer` the app's buffers in the order they were
  added, each used once, no buffer no picture, and a buffer too small taken
  off the queue ("Callback buffer was too small! ...") and the picture given
  as null while other buffers remain, dropped when none do -- both Android's
  JNI. `setPreviewCallback`, the one-shot one and
  `setPreviewCallbackWithBuffer(null)` drop the buffers.
- **Focus.** `autoFocus` in `auto` focuses once (`FOCUS_ONCE`), in `macro`
  close up; in the continuous modes focusing goes on by itself from the
  moment the mode is set during the preview, and `autoFocus` answers when the
  picture is in focus; with fixed focus it answers at once, in focus, as
  Android's cameras without focus do. `onAutoFocus` comes on the camera's
  event handler; nothing comes after `cancelAutoFocus`; `autoFocus` outside
  the preview is `RuntimeException("autoFocus failed")`; `stopPreview`
  forgets the callback, as Android's does.
- **The torch** is flash mode `torch`: on while the camera streams, off with
  `off` and when it stops.
- **The end.** `release` stops and closes; a camera used after it throws
  "Camera is being used after Camera.release() was called"; a camera the app
  leaves open is closed when the app ends (`mg_java_camera_close_all`).
- **Not done:** `takePicture` (refused with `RuntimeException("takePicture
  failed")`, said in the log), zoom, exposure compensation, focus and
  metering areas, face detection (refused as Android refuses it where there
  is none), the `AutoFocusMoveCallback` (never called), RenderScript
  allocations as preview targets.

The tests:
- the core's ("the cameras behind a Java app's android.hardware.Camera",
  both hosts and the phone's Self-test, 44 checks), on
  `core/tests/mg_camera_standin.c`, which stands in for the shell's cameras:
  a back camera turned 90 degrees with focus and a torch, a front one turned
  270 without, each at a few sizes, a picture every 1/fps of a second on a
  thread of its own, four quarters of known colours (red, green, blue,
  white, in BT.601's video-range values) with the picture's number in its
  first four bytes, its rows longer than the picture and the rest 0xEE. What
  the cameras are; opening refused (the stand-in can refuse as Windows does),
  busy and no such camera; nothing held before streaming; each picture held
  as NV21 byte for byte; NV21 and YV12 copies (YV12's aligned rows, V's plane
  before U's); the picture drawn for a view in the four turns, mirrored and
  not; the next picture numbered higher; focusing once, close up and
  cancelled, continuous; the torch on, and off at stop; nothing after stop;
  the front camera beside the back one; closing and opening again; started
  at 10 frames a second on the stand-in's slowest 15, pictures dropped and
  kept, each one or the other; and a camera left open closed at the app's
  end.
- the test app `camera` under qemu with the same stand-in
  (`core/tests/app/camera`, 40 checks): the permission; the features; the
  cameras' information and an unknown one refused; `open()` on a
  `HandlerThread`, `open(9)` refused, the same camera again refused; the
  parameters offered, read through Android's getters and `get`, flattened
  and unflattened, an area written as Android writes it, set as a scanner
  sets them and read back, and what is not offered refused; the display
  orientation; buffers added before the callback -- two of the right size,
  one too small between them, one larger -- filled in order with the small
  one's frame given as null and nothing after the last, every byte of each
  right, their numbers rising, all on the `HandlerThread`; the preview on
  the `SurfaceView`, where the test finds the picture turned 90 degrees and
  scaled; autofocus, and its cancelling; the torch through the parameters;
  `setPreviewCallback` with a slow callback (new arrays, numbers with gaps,
  nothing after it is taken away); the one-shot callback; stop and start
  again; release and use after release; and the front camera opened on a
  thread with no looper (its callbacks on the main thread), fixed focus
  answering at once, no flash modes, its preview on the `TextureView`, where
  the test finds the picture mirrored and then turned -- the `TextureView`
  framed as VK mp3 mod frames its QR scanner's (corners painted white with a
  rounded rectangle toggled to inverse, markers in a layer), so that the
  test finds the picture under the frame, the frame's canvas the frame's
  size, and its white corners. And once more with
  every camera refused (14 checks): the first open fails with "Fail to
  connect to camera service" and the core's log line says the user or the
  system refused it.

camera2, which CameraX speaks and nothing else (urent's QR scanner: a
CameraX `Preview` on a `PreviewView` and an `ImageAnalysis` handing each
image to Huawei's ScanKit), is over the same natives:
- `camera2/CameraManager.java` lists the cameras by index ("0", "1"),
  answers their characteristics and opens them;
  `camera2/impl/MeglerCameras.java` answers hardware level LEGACY, the
  capability BACKWARD_COMPATIBLE (CameraX drops a camera without it), facing
  and orientation without opening the camera. It probes for stream sizes,
  frame rates, focus and torch only when an app reads those fields and the
  data is not already known from an open camera.
- `camera2/impl/MeglerCameraDevice.java` is the device and its sessions, one
  stream at a time as a LEGACY camera has it: the size of the session's
  `ImageReader` of YUV when it has one (the largest of them), else the
  camera's nearest to 1280 x 720. A reader of JPEG or another format does not
  set it: it gets no pictures here, and CameraX's `ImageCapture` beside its
  `ImageAnalysis` (1024 x 768 against 640 x 480, a scanner's usual pair)
  left the analysis without any.
  Each picture answers the next request queued by `capture`, else the
  repeating one, and goes to the request's targets: an `ImageReader` gets it
  as an image at once, on the camera's thread ("Camera2 N"); a `SurfaceView`
  or `SurfaceTexture` as a bitmap turned upright (mirrored for the front
  camera), drawn on a thread of its own ("Camera2 N preview") from a copy of
  the picture (`CameraNative.holdView`, `renderView`), so that drawing it --
  the slowest part on a phone -- holds up neither the reader's images nor the
  next picture. A picture that comes while the preview still draws the one
  before is not drawn, as a display shows only the latest. Every ten seconds
  of streaming the log says what the camera's threads did ("camera 0, 10.0 s:
  N pictures from the core (it kept K, dropped D ...); I images to readers
  (... ms each to copy); P previews drawn (... ms each to turn, ... to post),
  S pictures not drawn while the one before was"). `PreviewView` uses a
  `TextureView` on a LEGACY camera and lays it out at the stream's size,
  then scales the view, so the upright bitmap squeezed into it comes out
  right. The result is a `TotalCaptureResult` whose `SENSOR_TIMESTAMP` is
  the image's timestamp (CameraX's `MetadataImageReader` pairs images and
  results by it), with the focus state following `CONTROL_AF_MODE` and
  `CONTROL_AF_TRIGGER`, exposure and white balance CONVERGED, and
  `FLASH_MODE` TORCH lighting the torch.
- `android/media/ImageReader.java` in place of the stub (null surface, no
  images): NV21 buffers the camera fills, given as YUV_420_888's three
  planes as Android's devices give them (Y pixel stride 1, U and V 2, row
  stride the width), `maxImages` enforced. The buffers are direct ones
  (`allocateDirect`, filled by `CameraNative.copyFrameTo` at their address),
  as an Android image's planes are: native code reads them by
  `GetDirectBufferAddress`, which has no address for an array's buffer.
  SberBank Online's QR scanner (SaluteVision, `initSaluteVisionImageWithYuvPlanes`)
  then fell back to turning each image into a bitmap through RenderScript.
- `params/StreamConfigurationMap`'s output classes are Android's six
  (`ImageReader`, `MediaRecorder`, `MediaCodec`, RenderScript's `Allocation`,
  `SurfaceHolder`, `SurfaceTexture`), each with the camera's sizes:
  Instagram's camera reads `getOutputSizes(MediaRecorder.class)` as it opens
  one.
- `android/media/CamcorderProfile.java` in place of the stub (no profile
  anywhere): every Android camera has camcorder profiles (`QUALITY_HIGH` and
  `QUALITY_LOW` at least), and apps take its video sizes from them --
  Instagram's camera (Facebook's Optic) lists them by `hasProfile` as it
  opens a camera, CameraX its video qualities. A camera has the profiles of
  the standard sizes it streams at (QCIF, QVGA, CIF, VGA, 480P, 720P, 1080P
  and the larger ones), each also as its time-lapse profile; HIGH is the
  largest, LOW the smallest; H.264 and AAC in MPEG-4, 30 frames a second.
  `get` refuses a quality of no known kind (`IllegalArgumentException`) and
  one the camera has not (`RuntimeException`), as Android's does; `getAll`,
  Android 12's way, is the same profile as an `EncoderProfiles`
  (`android/media/EncoderProfiles.java`, in place of the stub, whose
  `VideoProfile` had no methods) or null where there is none: Instagram
  reads each profile's frame rate from it on Android 12 and later. Without
  profiles Instagram's camera opened and closed again at once, "No supported
  profile found" in its code and "Unable to start camera" on the screen.
- The metadata classes (`CameraCharacteristics`, `CaptureRequest`,
  `CaptureResult`, `CameraCaptureSession`'s state callback, and
  `params/StreamConfigurationMap`, `OutputConfiguration`,
  `SessionConfiguration`) are written from the generated stubs by
  `tools/compat/camera2-overlays.py`: each key a real key with Android's
  name, values kept by name.
- **Not done:** an `ImageReader` of YUV of another size than the stream (it
  gets no pictures, said once in the log), JPEG captures, reprocessing,
  high-speed and custom sessions (`onConfigureFailed`), zoom, regions,
  manual sensor control, and a display turned from 0.
- The test app `camera`'s step "camera2": two cameras, facing and
  orientation, 640 x 480 among the YUV sizes and among `MediaRecorder`'s,
  `MediaCodec` an output class; the camcorder profiles of the stand-in's
  sizes (HIGH 1280 x 720, LOW 320 x 240, VGA, a time-lapse one; no 1080P,
  which `get` refuses, no high-speed one, none of a camera there is not;
  `getAll`'s video profile of HIGH, 1280 x 720, 30 a second, `video/avc`);
  the back camera opened, a session of a 640 x 480 `ImageReader`, a
  1280 x 720 one of JPEG and a `SurfaceTexture`, a repeating request with a
  tag to the first and the last; three images with the stand-in's picture in
  their planes (its number, the red top left and white bottom right in
  YUV), the planes direct buffers, the strides, and each image's timestamp
  among the results' `SENSOR_TIMESTAMP`s; the `SurfaceTexture`'s picture
  480 x 640, turned upright (its quarters blue, red, white, green); closed.
  The core's checks add the drawing for a view against the plain way, a
  pixel at a time, byte for byte on pictures of noise in every turn,
  mirrored and not, at sizes in and out of whole squares and blocks of 8
  (NEON's path in the ARM builds), 1280 x 720 among them, and at an odd one;
  and the picture held for a view drawn the same as the one held.

Native code's camera2, `libcamera2ndk.so` (`drivers/mg_java_camera_ndk.c`),
has the camera manager and the cameras' characteristics over the same
cameras: `ACameraManager_create` and `_delete`, `_getCameraIdList` (the same
ids, an empty list where there is no camera) and `_deleteCameraIdList`,
`_getCameraCharacteristics`, and `ACameraMetadata_getConstEntry`,
`_getAllTags`, `_copy`, `_free` and `_isLogicalMultiCamera` (false). The
characteristics are `MeglerCameras`' for what a camera says without being
opened -- facing, orientation, hardware level LEGACY, BACKWARD_COMPATIBLE,
the focus modes, the flash, and the fixed values beside them -- and leave out
what only an open camera says (sizes, frame rates, the stream map): Android
answers characteristics with no camera opened, and opening one here asks
Windows for it. Before, none of these names was there and a call fell to
the loader's stub, which answers 0: T-Bank's `libi.so` (8.7.0, its
`+0x13ce5c` on a thread of its own) took that 0 for `ACAMERA_OK`, read the
id list nothing had written, and ended the app reading through null at
`+0x13cf98` (HP Elite x3, 0.1.0.799, twice on 2026-11-25). **Not done:** opening a
camera from native code (`ACameraManager_openCamera`, `ACameraDevice_*`,
capture sessions) and the availability callbacks; those names are still
the loader's stub. Tested by the core's `test_camera_ndk` over the
stand-in's two cameras.

The shell's side is `player/CameraHost.cpp`, over Windows.Media.Capture
(docs/ARCHITECTURE.md, "Cameras"): the cameras found as media frame source
groups, opened on the UI thread where Windows asks the user the first time,
NV12 pictures from a frame reader, focus and the torch. `tools/build-tests.sh
win` builds it into the test program and runs `mg_tests --camera-windows`:
the PC's first camera through the host and the core's camera code, ten
pictures at its smallest size taken in order and copied and drawn, focus and
the light where it has them, nothing after stop (a PC without a camera
says so and checks nothing). This PC's one camera is DroidCam's virtual one
("DroidCam Source 3", a source group with no panel, so a camera at the back
turned 0), which with no phone behind it streams a flat orange: opened at
640 x 480 and 30 frames a second, given as RGB24 and turned into NV12 by the
frame reader, ten pictures in order, no focus, no light, 9 checks; the last
picture, written to the scratch folder as `camera-0.bmp`, is that orange.
Not tried on a phone.

### 3. Apps that are not the test apps

What stands between this and an app from a shop, as far as reading tells
(*none of it tried*):

- **Native libraries with Java.** Done: "An app's native libraries" above.
  What a particular library asks of `libandroid` and the C library beyond
  what the test app does is found by running it.
- **Kotlin.** No Kotlin compiler is on this PC, so nothing of it was run. A
  Kotlin app brings its standard library in its own DEX, which is ordinary
  bytecode: `kotlin.jvm.internal.Intrinsics`' checks on every parameter,
  lambdas as classes (d8 leaves no `invoke-custom` at a `minSdk` an app really
  has). Coroutines lean on `AtomicReferenceFieldUpdater` and so on `Unsafe`'s
  compare-and-swap, on `ThreadLocal`, and on finding the main dispatcher,
  which is by `ServiceLoader` over `META-INF/services` in the APK (the app's
  class loader finds those now) or by `Class.forName` of a known name; all of
  which exist here and are tested singly, not together. Kotlin's reflection
  reads the `kotlin.Metadata` annotation, which is a run-time annotation with
  string arrays: read here.
- **The big libraries**: an HTTP client needs sockets, which are here, and
  TLS, which is conscrypt's where its library is in the root; a JSON library that reflects on generic field types needs
  `Signature`, which is; dependency injection that generates code needs
  nothing; one that scans a `DexFile`'s class names gets them.
- **A collector**, before any of them runs for long (below).

### 4. Threads and memory in 2 GB

A 32-bit process here has 2 GB of addresses for everything: ANGLE, textures,
the app's native heap, the libraries, and Java. Hollow Knight alone left 690 MB
of them free. Three things follow.

**Threads are cheap here and must stay so.** A Java thread costs a host stack
and a frame stack. The host stack can be small, since Java frames are not on it:
160 KB (or what a thread asks for above that, for native code that wants a deep
stack). `mg_thread_whole_stack` commits it whole for Android code, so it is
memory, not only addresses, which Windows counts against the app's limit. It
once gave 1 MB; the interpreter recurses in C only where C stands between two
pieces of bytecode (`mg_dvm_invoke`), and the guard there (`c_stack_low`, 48 KB
above the bottom) turns running out into a catchable `StackOverflowError` --
except where native code and Java call each other deeper than that, as Meta's
FlexLayout does to measure a layout (Instagram, Messenger and Facebook Lite
stopped at "22 calls from native code deep"): on 32-bit ARM the call goes on in
a stack of 512 KB of its own, made then and let go when it returns
(`on_more_stack`, the stub `on_stack` of `mg_stubs.S`), whose part below the
collector scans as well (`outer_lo`, `outer_hi`); the natives test app runs
such a layout 150 deep, with collections at its bottom. The
deepest any thread's host stack was seen to use, measured over a heavy app of
213 threads (`java: addresses by kind` reports it, and the data app's run says
it): 23 KB; the data app itself 7 KB. So 256 KB was a tenfold margin and 768 KB
a thread less than the 1 MB before it -- Yandex Maps' 253 threads held 253 MB
of host stacks, then some 65 (package 498 → 499) -- and 160 KB still leaves
112 KB above the guard (c7053436). The frame stack is 384 KB of
addresses for an ordinary thread, reserved at once and committed as it grows:
64 KB first, doubled as frames need it (`stack_grow`). A thread's state is not
freed when the thread ends yet; the host layer has no hook for that.

**The runtime's own tables are kept small.** What it keeps of DEX files and
linked classes is counted by kind (`mg_dvm_meta_alloc_kind`;
`java: addresses by kind` and the Java tests' runs say it): classes, methods,
fields, vtables, the DEX files' tables (each index's cache), names, and the
class names of files registered and not viewed yet. A buffer that is freed
once used (a name looked up by its descriptor, a prototype's signature before
it is interned) is not counted; it was, and the count grew with every lookup.
Measured on avito under qemu (213 threads, 50,000 classes linked), 126 MB at
first: a method was 128 bytes, 40 of them the profile's counts, which are now
apart (`mg_dvm_prof`, made the first time the profile counts the method): 88
bytes, and the methods 42 MB to 29. A lazily registered DEX file's class names
are copied while the file is not viewed (the table of definitions points at
them); once it is viewed its entries point at the file's own again and the
copies go (`mg_dvm_classes_viewed`), and every file of a big app is viewed
within seconds. And names, a million of them, small and kept for good, are
laid end to end in blocks of 256 KB, without the heap's header and rounding
of each: names 35 MB to 9, the tables 126 MB to 87. What is left is the
methods, the DEX files' tables (28 MB) and the classes (11 MB).

**And kept together, out of the host's heap** (`meta_chunk_alloc` in
`mg_dvm_dex.c`). In a 32-bit process every table but the pools of class names
(which go as their files are viewed) and what is over 512 KB is laid end to end
in chunks of 1 MB of the runtime's own, with no heap header between them and
16 bytes' alignment: one chunk being filled with what is under 16 KB, one with
the rest (a DEX file's caches, the code copied out of it, the names' blocks),
what is left of the second going to the first when it is set aside. They were
120 MB of Facebook's process after two minutes of its feed (0.1.0.878, HP
Elite x3), in the host's heap among the app's malloc's blocks, which came and
went at 110 MB every ten seconds; the heap's 305 segments of 1 MB, never given
back, held both and packed the bottom of the addresses. A chunk goes where an
arena does, into the smallest free stretch that holds it ("Where an arena
goes"), or where Windows puts it. What is given back of a chunk -- a DEX file's
header read for its class names alone, a class that failed to link
(`free_unlinked`, `mg_dvm_meta_release`) -- stays the chunk's. The census names
them ("the runtime's tables") and says how many ("the runtime's tables and
classes 120 MB (..., in 120 chunks of 1 MB of its own (90 in free stretches
smaller than the largest))"). On a 64-bit host, and under the flag
`tables-in-heap`, they are the heap's as before. The collector's tests
(`test_gc_meta_chunks`) find a class's methods and its DEX file's caches there
under qemu (32-bit ARM).

**A DEX file's caches in pages.** What each index of a DEX file resolved to --
its strings, types, prototypes, fields and methods -- was a table of a slot
for every one the file names, made when the file was viewed: a megabyte for
each of Facebook's thirty big DEX files, and of "the DEX files' tables" of its
process (66 MB after three minutes of its feed on the HP Elite x3, 0.1.0.881)
some 36 MB, the rest being the code copied out of the files. The code that
runs names a small part of them. So each cache is in pages of 32 slots
(`DVM_CACHE_PAGE`), a page made when the first of its slots is filled, and a
table of the pages' addresses: a read is one load more (`mg_dvm_cached_type`
and the others), a write makes the page where there is none
(`mg_dvm_cache_put`, published with an interlocked exchange). Measured on
Facebook's APK (583.0.0.39.55, 21 DEX files) by the indices its baseline
profile's methods name, as a script reads them: the tables were 14.7 MB, the
pages of 32 slots 4.9 MB (of 64, 5.8; of 1024, 10.1). The census says them
("the DEX files' tables 66 (their caches ...)"), and the Java tests' runs too;
`test_dex_caches_paged` fills a page under qemu.

**And a class's members are lists as long as they are.** Its static and
instance fields, its direct and virtual methods had one entry more each, never
used, and a list of one where it had none: two method records (76 bytes each
on 32-bit ARM) and two fields (24) a class, some 200 bytes. For the 19,574 of
Facebook's classes its baseline profile names, 3.8 MB of 14.5; for the some
50,000 classes of its process, an estimated 9 MB. A class's cache of where
interface calls on its objects went (`icache`, 16 entries) is made at the
first such call: 64 bytes of every class before, of which most never see one
(some 3 MB). And a method's record keeps no pointer to its code item beside
its instructions' (`mg_dvm_code_item` finds it 16 bytes before them): 72 bytes
on 32-bit ARM, not 76.

What is left of the runtime's tables is mostly the code copied out of the
DEX files viewed without it (30 of Facebook's 66 MB of "the DEX files'
tables" after three minutes of its feed): every method's code is copied as
its class is linked, and by Facebook's baseline profile 44% of what the
classes it names hold is code of methods that run (6.9 MB of 15.7). Copying a
method's code at its first call instead would leave the rest out, but every
reader of a method's instructions -- the interpreter's calls, the JIT and its
inlining, the trivial bodies, the JIT's caches, hooks -- would have to make
sure of it first.

**Objects have to be freed.** A process that never collects is a
demonstration. Measured on `hello` under qemu, with the runtime's own counts
(instructions counted by `mg_dvm_count_instructions`):

| | pictures | objects made | bytes | instructions |
|---|---|---|---|---|
| three seconds with nothing touched | 0 | 0 | 0 | 14 thousand (371 turns of the main loop) |
| ten presses of the button | 30 | 3493 | 268 KB | 419 thousand |
| for each picture of those | | 116 | 9.2 KB | 13 thousand |

An app that waits allocates nothing at all: the main loop's poll returns null
and its wait is a monitor. A press costs 27 KB (three pictures: pressed, the
changed text, released). So with the 40 MB the app holds once started, **500
MB is reached after some 17,000 presses** -- hours of use -- **or after 14
minutes of anything that redraws at 60 pictures a second** (9.2 KB a picture
is 550 KB a second), and sooner for a screen with more on it than five views:
a scrolling list was not measured. An animation is what makes the collector
urgent; a form is not.

Thirteen thousand instructions a picture is a fifth of a millisecond of
interpreting on the phone at the rate expected below; what a picture costs
there will be the shell's drawing and the copy of 1.5 MB.

The collector planned (superseded in round 7 by "The collector" under Design,
which scans native stacks conservatively and stops threads where they are,
instead of the exact native roots and safepoints below):

- *Non-moving mark and sweep, stopping the world.* Non-moving because pointers to
  objects are everywhere outside the runtime's sight: every `jobject` native
  code holds is the object's address, `Get...ArrayElements` hands out the
  array's own storage, an object's identity hash is its address, and
  `Unsafe` works on addresses.
- *The heap as the runtime's own regions* (`mg_mem_reserve`, a megabyte or a few
  at a time, size classes inside), not the C heap: so that "is this word the
  address of an object" is a bitmap lookup, mark bits sit beside the heap rather
  than in every header, and empty regions go back to the system.
- *Exact inside the heap*: a class knows which of its slots are references (the
  field's type says), an object array is all references, static fields the
  same.
- *Conservative for the interpreter's registers*: a thread's frame stack is
  scanned word by word, and a word that is the address of an object keeps it. An
  int that looks like a pointer keeps something alive a little longer, and in
  exchange nothing has to know which register holds what at which instruction,
  which would take a verifier.
- *Exact for native code*: a table of global references (`NewGlobalRef` records
  them, which `mg_jni.c` does not do today) and, per thread, of the objects JNI
  calls have handed out since the native method was entered, dropped when it
  returns. Native stacks are not scanned.
- *The roots that exist today and are nowhere written down as roots*: each
  thread's frame stack and its pending exception and `Thread` object; every
  linked class's statics and its `Class` object; interned strings and each DEX
  file's resolved string constants; the JNI layer's C-only classes' own fields
  and statics (`mg_jobj.fields` of the stand-ins), which hold runtime objects;
  what the drivers keep in C (the Java driver's clipboard string, the app's
  class loader, the `Method[]` of every proxy class, monitors' owners); and
  the handles of `megler.Gfx`, which are C memory the Java objects point at and
  which must be freed when those die -- the framework frees bitmaps in
  finalizers, so finalizers come with it.
- *Safepoints* at backward branches, calls and allocation: the check every
  instruction makes today for the step limit (`g_dvm.slow`) is the place.
  A thread in native code is stopped where it next calls JNI.
- With it: the daemons, finalizers, `Reference` and `ReferenceQueue`, and
  libcore's `NativeAllocationRegistry`, without which the native memory behind
  every `Bitmap` is never freed.

**The header has to shrink.** 48 bytes an object is 24 MB for half a million
objects. Every read of an object's fields is behind a function now, so
`mg_jobj` can lose `fields`, `nfields`, `refs` and `permanent` for the runtime's
objects and come down to 16 bytes; the C-only world keeps the full one.

### 5. Speed

*Measured in round 8* ("The interpreter's benchmark" above has how):
- On the phone (0.1.0.139, Apktool M, frame meter): the start interpreted at
  71.5 M instructions a second, and steady use at 10 to 30 M;
- "other native methods" took 5 to 30% of Java's time.

Round 8 did, in order, each with its own numbers in its section and commit:
- the meter's clock reads (natives, allocation);
- a call's frame without the C library's memset and memcpy;
- intrinsics;
- trivial methods;
- allocation without atomics;
- `slow_step` out of line;
- the two loops;
- a JNI call's argument words.

The interpreter's place in the program matters as much as any of these:
where its loop falls moved x64 by up to 70%.

x64 `/O2`, the interpreter at the same place in both builds, ns a turn,
before the round (9f2001d) and after (44fa81f):

| item | before | after | |
| --- | ---: | ---: | ---: |
| int arithmetic | 12.5 | 7.7 | 1.6x |
| long and double arithmetic | 21.1 | 16.5 | 1.3x |
| iget and iput | 21.7 | 14.5 | 1.5x |
| sget and sput | 10.0 | 7.1 | 1.4x |
| invoke-static | 17.1 | 14.5 | 1.2x |
| invoke-virtual | 19.7 | 17.1 | 1.2x |
| invoke-interface, two classes | 28.2 | 22.3 | 1.3x |
| aget and aput | 20.4 | 13.6 | 1.5x |
| String.charAt and length | 63.4 | 12.7 | 5x |
| String.equals, 23 characters | 2899 | 14.3 | 200x |
| String.hashCode, kept | 43.2 | 10.5 | 4x |
| StringBuilder, 3 appends | 1201 | 738 | 1.6x |
| HashMap.get | 336 | 235 | 1.4x |
| ArrayList iterator | 92.5 | 69.6 | 1.3x |
| a small object made | 98.6 | 46.6 | 2.1x |
| an int[16] made | 69.5 | 28.2 | 2.5x |
| synchronized block | 19.2 | 14.8 | 1.3x |
| exception made, thrown, caught | 389 | 282 | 1.4x |
| Math.min, max, abs | 55.5 | 23.2 | 2.4x |
| System.arraycopy, 16 ints | 62.0 | 14.2 | 4.4x |
| Integer.valueOf | 131 | 70.9 | 1.9x |
| getClass and casts | 55.9 | 36.7 | 1.5x |

Under qemu, which is noisier and is not the phone: int arithmetic 136 to 130,
invoke-static 268 to 170, String.equals 28195 to 245, a small object 1277 to
632, HashMap.get 4495 to 2609, Math.sin by JNI 817 to 688; in all 25.1 to
32.9 M instructions a second. The phone's Self-test now prints its own table.

Starts under qemu (the real workload): Apktool M to its splash screen at rest,
501 M instructions in 26.2 s before and 471 M in 18.1 s after; hello 4.7 M in
0.64 s and 4.1 M in 0.56 s; demos 5.4 M in 0.74 s and 5.0 M in 0.70 s.

What did not pay:
- Moving the field and array instructions' throwing out of line
  (`field_slow`, `array_refused`): every item got slower by 5 to 30%, since the
  compiler laid the loop out worse. Not kept.
- Taking the instruction counter out: 3 to 8%, and the meter needs it. Kept.

What is next, cheapest first:
1. **Link the package with the interpreter in a fixed place** (`/ORDER`, as
   the benchmark's build does). Until then the phone's speed can move by tens
   of percent between builds for no reason in the code. It is a line in
   `tools/build-appx.sh`.
2. **A thin lock** for the uncontended monitor: one compare-and-swap of a word
   in the object, a monitor made only when another thread wants it or `wait`
   is called. Under qemu a synchronized block costs 1100 ns against 15 on
   x64. The phone's table will say what it costs there.
3. **Quickening** of field access and invokes into a side table per method
   (the DEX is used where it lies, and other threads read it). x64 shows iget
   and iput at about 1.5 ns an instruction against arithmetic's 1.1.
4. **An inline cache** for invoke-interface: two classes at a site cost 22.3
   ns against invoke-virtual's 17.1.
5. Common pairs of instructions as one.

**A JIT is possible and should wait.** Megler can make executable memory, but
only by turning a written page into an executable one (56 to 82 µs a pair of
flips on the phone, plus the cache flush), never both at once. Code generated in
batches and never changed afterwards fits that; code that patches itself (inline
caches in the instruction stream) does not, and must keep what changes in data. A
template compiler -- each Dalvik instruction as a fixed run of Thumb-2 over the
register array, a call into C for anything hard -- would give perhaps three to six
times the interpreter on loops and arithmetic. It needs a Thumb-2 encoder, faults
in generated code told apart by the fault handler, and a way to debug it on a
device that is only seen through its log. It is worth that when an app is known
to be held back by the interpreter and the cheaper things are done; not before
apps run.

## Existing files that changed, and that will

Changed for the second milestone, outside `core/src/dvm`:

| File | What |
|---|---|
| `core/src/jni/mg_jni.c`, `mg_jni.h` | the join: "One Java world" above; `mg_jobj.dvm`; `mg_jni_native_counts` |
| `core/src/host/mg_host.h`, `mg_host_win32.c`, `mg_host_posix.c` | `mg_atomic_cas64` |
| `core/src/bionic/mg_bionic.c` | `libopenjdkjvm.so` is a system library |
| `core/src/bionic/mg_libc_io.c`, `mg_libc_misc.c`, `mg_net.c` | the names libcore's libraries import that were missing: the 37 of `build/android9/lib/report/layer-missing.txt` and a few before that list was made |
| `core/tests/mg_tests.c`, `mg_tests.h`, `mg_tests_main.c` | the runtime's tests in the core's; the reports' modes in the command-line program |
| `core/tests/guest/t_jni.c`, `tools/build-guest.sh` | the guest library for the join's tests |
| `tools/build-tests.sh` | the fixtures first; the second run on libcore |
| `tools/build-appx.sh` | the fixtures in `selftest/dvm`; `--libcore` |

Changed for the third, outside `core/src/dvm`:

| File | What |
|---|---|
| `core/include/megler.h` | `megler_gfx_host`; `megler_window_host.present_pixels`; `megler_run_config.gfx` and `.android_root` |
| `core/src/drivers/mg_driver.c`, `mg_driver.h` | list the Java driver (`mg_java.c`, `mg_java_gfx.c` are new) |
| `core/src/apk/mg_apk.c`, `mg_apk.h` | an APK that is Java alone is runnable; how the launcher activity asks to be held (`"orientation"` in the report) |
| `core/src/bionic/mg_net.c` | asking whether a descriptor is a socket is answered "it is not", quietly (libcore asks it of every file it closes) |
| `core/tests/mg_tests.c`, `mg_tests.h`, `mg_tests_main.c` | the drawing's tests in the core's; the Android root looked for in the package; `--java` |
| `tools/build-tests.sh` | the two Java apps under qemu-arm |
| `tools/build-appx.sh` | `--libcore` puts the Android root at `android` in the package (it was `selftest/android`) |
| `tools/dvm-android-root.sh` | the framework's DEX and the platform's resources in the root |

Still to change, for the steps above:

| File | Why |
|---|---|
| `core/src/jni/mg_jni_android.c`, `mg_jni_loop.c`, `mg_jni_prefs.c` | what they implement in C exists in Java in the framework; for a Java app they serve as natives under it or not at all, and stay as they are for the engine drivers |
| `core/src/apk/mg_apk.c` | (done) an APK with Java and native libraries that no engine was recognised in is `java` |
| `core/src/run/mg_run.c` | it refuses every app where guest code cannot run; a Java app without native libraries needs none (only the PC's tests meet this) |
| `core/src/host/*` | something called when a thread ends |
| `core/src/bionic/mg_libc_mem.c`, `mg_net.c` | a shared mapping for a file mapped twice; (done) sockets |
| `core/src/ld/mg_ld.c` | (done) libraries told apart by where they came from |
| `app/Megler` | `megler_gfx_host` and `present_pixels`; a Java app's page and state; the keyboard and the rest of what `megler.Native` asks of a host; the Android root in the ordinary package or unpacked once |
| `docs/STATUS.md`, `docs/ARCHITECTURE.md`, `README.md` | they describe the first milestone |

## What is on disk, and what would still need a download

`build/android9` (not in the repository; `tools/android9-*.sh` made it) has
Android 9's boot class path as DEX files (`boot/`), the system image's
`framework` folder, ICU's data and the time zones (`system/`), libcore's and
ART's sources at `android-9.0.0_r47` (`aosp/`), and the nine native libraries
built or taken for 32-bit ARM (`lib/`: conscrypt's `libjavacrypto.so` is built,
`libcrypto.so` and `libssl.so` are Android 9's own from the VNDK snapshot). Everything above runs from those, from
the Java framework's sources in `core/framework`, and
from what the build scripts make of them: `build/framework/megler-framework.dex`
and `build/guest/java/*.apk`.

Not there:

| What | For |
|---|---|
| R8 8.5 or later (Google's Maven, `com.android.tools:r8`, 10 to 15 MB) | only if the local d8's output of the framework proves unusable |
| SQLite's source (sqlite.org, `sqlite-amalgamation-3540000.zip`) | (there: `build/sqlite`, fetched by `tools/sqlite-fetch.sh`) |

## On this PC

Things found while working that the plan leans on:

- A JDK with `javac`: `C:\Program Files\Java\jdk1.8.0_202`.
- An Android SDK in `C:\Users\User\Documents`: build-tools 22.0.1, 28.0.3 and
  29.0.3 (`d8.jar`, `dx.jar`, `dexdump.exe`), platforms 23, 29 and 30
  (`android.jar`), and NDKs r10e, r17c, r19c and r21e.
- `smali` and `baksmali` 3.0.5 are in `Downloads\BatchApkTool\bin`. They were
  not run (a third-party bundle); the fixtures are in smali's syntax so that they
  can be.

The tests do not depend on any of these: the fixtures are assembled by
`tools/dexasm.py`, and the two programs javac and d8 made are kept as they made
them.
