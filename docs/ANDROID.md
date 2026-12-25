# Megler on Android: apps of a later Android on an older one

Megler stands in for Android around an app: its own linker and C library, its own Java runtime, Android 9's libcore and
a framework that answers as Android 14 (API 34) ([ARCHITECTURE.md](ARCHITECTURE.md), [JAVA.md](JAVA.md)). Nothing of
that needs the system under it to be Windows. On an Android phone it needs nothing of the phone's Android either but its
Linux kernel, its screen, its sound and its keyboard -- so an app made for Android 14 can run on a phone of Android
4.4, with the framework, the C library and the ELF features of Android 14 that the phone's own Android does not have.
(It has run on a phone: an Xperia Z Ultra of Android 5.1.1, 32-bit ARM, Linux 3.4, where the core's own tests pass whole,
a Java app draws and takes touches, and Google Play Store 53.7 -- an app for Android 14 alone -- comes to its sign-in:
"Proven" below.)

This document says how, and what of it is **proven** (built, tested here) and what is only **expected** until it has run
on a phone.

## Why the phone's own Android cannot run such an app

An app made for a later Android meets three walls on an older one, and each is a part of Megler already:

| What the app needs | What an old Android lacks | What Megler has instead |
|---|---|---|
| `minSdkVersion` 24..34: the installer refuses it | -- | Megler installs nothing into the phone's Android: the APK is Megler's to read (`apk/`) |
| DEX 037..041 (default methods, `invoke-polymorphic`, `invoke-custom`, const-method-handle); Kotlin's and D8's desugared code calling `java.util.function`, `java.time`, `java.util.stream` | Dalvik (4.4) reads DEX 035 alone; ART 5..7 has none of the newer libcore | Megler's own Dalvik runtime, interpreter and JIT (`dvm/`), on Android 9's libcore |
| The framework of Android 8..14: `NotificationChannel`, `JobScheduler`'s later forms, `BiometricPrompt`, `WindowInsetsController`, `ActivityResultRegistry`'s calls into the platform... | Missing classes and methods: `NoSuchMethodError` | Megler's framework, which answers as API 34 (`core/framework`, `framework-overlay`) |
| Native libraries linked for API 24+: `getrandom`, `pthread_getattr_np`'s later kin, `__register_atfork`, ELF TLS (API 29), RELR (API 28), `DT_RUNPATH`, GNU hash only | The old linker refuses the library ("cannot locate symbol", "unsupported flags", "TLS") | Megler's linker (`ld/`): relocations of every kind, packed (APS2, RELR), ELF TLS of its own, and its own bionic (`bionic/`) for every name |

So the compatibility layer is Megler itself, with the phone's Android as its host, as Windows is for the Windows
shell.

## The pieces

```
┌──────────────────────────────────────────────────────────────────────────┐
│ The app (an unchanged APK, or a bundle: .apks .xapk .apkm)                │
├──────────────────────────────────────────────────────────────────────────┤
│ libmegler.so: Megler's core (core/, the same C as everywhere)              │
│   ld/ bionic/   linker and C library for the app's native code            │
│   dvm/          Java runtime: interpreter, JIT, collector, JNI            │
│   framework     Android 14's API, in the Android root (files/root)         │
│   host/         mg_host_posix.c + mg_host_android.c: the phone's bionic   │
│ + app/MeglerDroid/jni: the shell's native half                             │
│   droid_gfx.c     the app's views drawn by the phone's Skia               │
│   droid_window.c  ANativeWindow: the picture on the SurfaceView           │
│   droid_audio.c   OpenSL ES                                               │
│   droid_jni.c     input, keyboard, links, permissions, lifecycle          │
├──────────────────────────────────────────────────────────────────────────┤
│ app/MeglerDroid/java: an ordinary Android app (minSdk 19, target 23)       │
│   LibraryActivity  the apps; Add app; Self-test; unpacks the root         │
│   PlayerActivity   one app in one process (:app0..:app3)                  │
│   ProfileActivity  how each app is run (Profile)                          │
│   HostGfx          android.graphics behind megler_gfx_host                │
├──────────────────────────────────────────────────────────────────────────┤
│ The phone's Android 4.4 .. 14: its kernel, Skia, SurfaceFlinger, OpenSL ES │
└──────────────────────────────────────────────────────────────────────────┘
```

### The core on the phone's bionic

`tools/build-android.sh lib <abi>` compiles the core with clang against the NDK's (r21e) headers **of the oldest
Android the ABI has**: API 19 (Android 4.4) for `armeabi-v7a` and `x86`, API 21 (5.0) for `arm64-v8a` and `x86_64`.
A function those headers mark newer is a compile error (`-Werror=implicit-function-declaration`,
`-Werror=unguarded-availability`), and the library is linked with `-z defs` against that API level's stubs of libc,
libm, libdl, liblog, libandroid, libjnigraphics and OpenSL ES: a name a phone of that Android lacks stops the build
here, where it would otherwise stop `System.loadLibrary` there. Both hash tables, no packed relocations, no TLS
segment: what Android 4.4's linker reads.

The host layer is the POSIX one the tests already run on (`host/mg_host_posix.c`, Linux under qemu), with
`MG_HOST_ANDROID` (`host/mg_host_android.[ch]`) for what differs on a phone:

- **What Android 4.4's bionic lacks.** Of the core's 174,000 lines, six calls: `epoll_create1` and `accept4` (5.0),
  `pthread_condattr_setclock` (5.0; before it bionic's own `pthread_cond_timedwait_monotonic_np`), `getifaddrs`
  (7.0; before it `SIOCGIFCONF`, `/proc/net/if_inet6` and `SIOCGIFHWADDR`). Each is the phone's own where it has it
  (`mg_android_later`: dlsym of the name), else done the other way. `-fno-builtin-stpcpy` below API 21: clang made a
  `strcpy` whose end was used into `stpcpy`, which 4.4 lacks.
- **Shared memory.** `memfd_create` is Linux 3.17's; most phones of Android 4.4 to 6 have 3.4 or 3.10. There the
  core's sections are ashmem (`ASharedMemory_create` from 8.0, `/dev/ashmem` before), whose private views are not
  copies of the region but anonymous memory: `mg_section_map_private` copies the region into it, taking its address
  first (the view it copies from had gone to that very address, just given back). Such a copy is the region as it was
  when mapped, so the loader's libraries' code shared between copies and filled as it is touched (`ld/mg_ld_text.c`)
  cannot be views there: `mg_section_code_views` says no, and each copy of a library keeps its code of its own, as the
  flag `ld-private-copies` has it (the Xperia Z Ultra's self-test called a library's constructor at the file's address
  before that).
- **The words the patched guest code reads.** The linker rewrites a library's reads of its thread pointer
  (`mrc p15, 0, rX, c13, c0, 3`; `mrs Xt, TPIDR_EL0`; `%fs:`/`%gs:`) into loads from a fixed offset of the host's
  thread pointer ([ARCHITECTURE.md](ARCHITECTURE.md), "The thread pointer"). On Linux the three words there are
  initial-exec thread-locals; a library `System.loadLibrary` loads has no ELF TLS before Android 10 (its
  thread-locals are emulated, each found by a call). So each word is a pthread key whose value bionic keeps in the
  thread's own block at one offset from the thread pointer in every thread -- in its very slots on 4.4, beside them in
  `pthread_internal_t` on 5.0 to 9, in the static TLS block's `bionic_tls` from 10 -- found once by setting the key
  to values no word near the thread pointer holds and looking for the one place that follows them, and checked on a
  second thread (`mg_android_slots_init`). On Android 9's own bionic (arm64, below) they are at +112, +128 and +144.
  From Android 10 the values are before the thread pointer (bionic's static TLS block puts `bionic_tls` first: -11052
  bytes on 32-bit ARM), out of the patched code's reach, an `ldr`'s positive offset. There, on 32-bit ARM, the words are
  a block of each thread's own that **TPIDRURW** points at -- ARM's user read/write thread register, which bionic leaves
  alone and Linux keeps per thread from 3.14 (every Android 10's kernel is later) -- read by the island's `mrc` with
  opc2 2, as it reads Windows' TEB on a phone; it is checked first that nothing holds the register and that each thread
  keeps its own. Elsewhere (ARM64 on Android 10 and later) the core makes the reads traps its fault handler answers:
  right, and slower where a library reads its thread pointer often.
- **File locks on 32-bit ARM and x86.** 32-bit bionic's `struct flock` has 32-bit offsets, `_FILE_OFFSET_BITS` does
  not change it before API 21, and the kernel's OFD locks take a `flock64` alone through `fcntl64`: they were refused,
  and two connections of one process to a database did not see each other's locks. The 64-bit structure is named
  there (`mg_flock`).
- **File locks on a kernel before 3.15.** OFD locks are Linux 3.15's. Without them the per-process kind binds other
  processes alone, and closing any descriptor of a file lets go of all the process's locks on it: two connections of
  one process to a database did not see each other's locks, and one's close dropped the other's -- a database spoilt
  waiting to happen. There the host keeps a book of its own holders, by file and by `mg_file`: the book decides between
  them, the kernel gets their union for the other processes, and a close gives back to the kernel what the others hold
  (`held_lock`). `-DMG_TEST_PROCESS_LOCKS` (`MEGLER_CFLAGS`) makes a test build use it on any kernel: the core's tests
  pass whole so under qemu-arm (11956 checks), and on the Xperia Z Ultra's 3.4 itself.
- **Names.** The host's resolver on bionic was the core's own, /etc/hosts and /etc/resolv.conf's name servers, as the
  tests under qemu need on plain Linux; a phone has neither file, its name servers are netd's, and every name was
  `EAI_AGAIN` there (VK said it had no network). Where netd is (`/dev/socket/dnsproxyd`), bionic's own `getaddrinfo`
  answers; the name servers an app is told of (`LinkProperties.getDnsServers`, Chromium's DnsConfig) are `net.dns1`..
- **`SO_REUSEPORT` on a kernel before 3.9**: refused there (`ENOPROTOOPT`). It is kept as asked, and a datagram socket
  shares its port by `SO_REUSEADDR`, as Linux's UDP does with it and as the Windows host does (issue #90).
- **Stopping a thread on 32-bit bionic.** The collector stops a thread by a real-time signal and lets it go on by
  another (`mg_thread_suspend`); its handler waits with every other signal held back. 32-bit bionic's `sigset_t` is 32
  bits before API 28 and its `SIGRTMIN` is 35: `sigfillset` held back neither, the signal that lets the thread go on
  could come between the handler's look at its flag and `sigsuspend` and be lost, and the thread and the collector
  waited for each other for ever (the core's test of a thread stopped 3000 times in ARM code hung so). There the
  handler waits on the flag itself, a futex a millisecond at a time.
- **The JIT's helpers on softfp.** Android's `armeabi-v7a` passes floats in integer registers (softfp), and the core is
  compiled so on a phone, to call the phone's libc and libm as they are. The Thumb-2 JIT calls six helpers with floats
  in VFP registers (a remainder, conversions to and from long): they say `MG_VFP_CC` (`pcs("aapcs-vfp")`).

Two bionics share the process: the phone's, which the core and the shell call, and Megler's, which the app's code
calls. They never meet: the app's libraries are loaded by Megler's linker, never by `dlopen`, and their names (`libc.so`,
`liblog.so`...) are bound to Megler's functions.

### The shell

`app/MeglerDroid` is an ordinary Android app, built without Gradle by `tools/build-android-apk.sh` (aapt2, javac for
Java 7, d8 for API 19, zipalign, apksigner). Each Megler app runs in a process of its own -- PlayerActivity's four
slots, `:app0` to `:app3`, the one used longest ago, or the oldest killed when all four run -- because the core runs
one app a process (`megler_run`), as each is a Windows app of its own on Windows.

**Drawing** (`droid_gfx.c`, `HostGfx.java`). megler.h's drawing contract is Android's `Canvas` described for a shell
that is not Android; here each call goes back to the `Canvas` call it was made from, on the phone's own Skia: a canvas
of the core's is a host `Bitmap` with a `Canvas` on it, flush and touched copy between it and the core's memory
(swapping B and R: Megler's pixels are BGRA, Android's RGBA), the images the app draws are made host bitmaps once and
kept by id and version (48 MB at most, the least recently drawn let go), typefaces and shaders are Java objects.
Where the contract differs from Android it is kept: a restore leaves the matrix as last set. The window's picture goes
to the SurfaceView straight from its Bitmap (`present`), nothing read back; a picture of the core's own memory
(`present_pixels`) is swizzled into the window's buffer. Not done yet, each optional in the contract: a blurred layer
(drawn sharp), a run's outlines (`text_path`), OpenGL ES frames and TextureViews on the graphics processor.

**The window** (`droid_window.c`): `ANativeWindow` (Android 2.3), RGBX, its buffers the size the app draws at, which
a profile's resolution scale makes smaller than the view's: the phone's compositor stretches them. Only the part that
changed is copied, unless the system says the buffer lost what it had; the last picture is shown again when the
surface is made again.

**Sound** (`droid_audio.c`): the core's mix, 16-bit stereo, played by OpenSL ES (Android 2.3) out of a ring of 200 ms,
`write` waiting while more than 50 ms waits.

**Input and the rest** (`droid_jni.c`, `PlayerActivity.java`): touches (scaled to the app's surface), keys, the
mouse's wheel and hover; the phone's keyboard as the app's (an `InputConnection` over `megler_text_commit` and
`megler_text_key`, what the keyboard composes typed as it goes and taken back as it changes; `inputType` and
`imeOptions` from the field's kind and Enter); Back (`megler_back`, waited for off the UI thread); the orientation the
app asks (MEGLER_ORIENTATION_* are Android's numbers); the bars; the screen kept on; links opened in the phone's
browser, text shared through its chooser; another app started -- one of Megler's in its slot, one of the phone's as
the phone starts it; an APK an app installs added to Megler's library; permissions by the profile.

**Android's BlendModes past PorterDuff's** -- COLOR_DODGE, COLOR_BURN, HARD_LIGHT, SOFT_LIGHT, DIFFERENCE, EXCLUSION, HUE,
SATURATION, COLOR, LUMINOSITY, megler.h's 19 to 28 -- were SRC_OVER to every shell (the framework gave them all 3): VK's
frosted text field, white with two of them over it, was a dark grey slab. They have their numbers now, and a shell says
which it draws (`megler_gfx_host.blend_max`; the Windows shell, which leaves it 0, is given SRC_OVER for them as before).
From Android 10 they are the phone's own (`Paint.setBlendMode`); before it android.graphics has none, so HostGfx draws
such a call into a bitmap of its own, puts it on what is under it by the core's formulas (`mg_gfx_blend_pixel`, the W3C's)
and writes it back through the clip -- and to read what is under a layer, every layer there is a bitmap of its own.
**Blurred layers** (`save_layer_blur`: a view's `RenderEffect.createBlurEffect`) are a bitmap of their own on every
Android, blurred at their restore (three box blurs an axis): VK's soft light over its buttons was a sharp white half.

The flag `trace-gfx-host` (in an app's flags) says every call of the drawing contract in logcat, tag MeglerGfx, with what
it is given; `--debuggable` builds an APK whose files `adb shell run-as org.megler.droid` reads and writes (an app's
megler.log, its flags), for looking into an app on a phone.

**OpenGL ES** (`droid_jni.c`, `host_gl`): the phone's own `libEGL.so` and `libGLESv2.so` are the app's, given to the
core through the hook its tests use for their stand-in (`mg_egl_set_provider`). They are of the app's ABI, so the core's
wrappers call them as they are. The core takes an EGL that is not ANGLE's the way it takes Mesa's on a Windows phone
(the flag `egl-default-display`, which the profile writes): the default display, a window surface made of pbuffers taking
turns, and -- no Direct3D texture to share here -- each frame read back and composed with the views, then handed to
`present_pixels`. Slower than a SurfaceView of its own would be (below, "What is left"), and a profile's lower resolution
makes it cheaper. The profile's `gles` "none" leaves it out for a phone whose driver ends the app.

**One APK holds everything**: the shell, the core of its ABI, the self-test's code and **the Android root** Java apps
run on (libcore, the framework, fonts, ICU, Chromium's WebView: some 185 MB, 100 without the WebView), as
`assets/root/`. Megler unpacks the root into `files/root` at its first start, with a dialog (some thousands of files,
a minute or two on an old phone), and again after an update that brings another root: `assets/root/megler-root.txt`
says which root it is (its ABI and a digest of its files' names, sizes and times), and the unpacked root keeps a copy
(`Library.rootCurrent`, `unpackRoot`). So there is one APK for each ABI, `MeglerDroid-<abi>.apk`: the root's
libraries are the ABI's, and an APK of all four would carry four roots. The core opens the root's files by their
paths, so they are unpacked rather than read from the APK: the phone keeps both (the APK and its unpacked root).

**And the apps Megler's Windows package brings** (`tools/build-appx.sh`: `bitgapps`, `platform-apps`, `demo`), in
`assets/bundled/`, put in place after the root at the first start (`Library.installBundled`), each once:

| In the APK | On the phone | What it is for |
|---|---|---|
| `apps/PrebuiltGmsCore.apk` | an app of the library | Google Play services, Google's own, of the ABI's variant (`tools/bitgapps-check.py`) |
| `apps/Phonesky.apk` | an app of the library | Google Play Store |
| `apps/AndroidSettings.apk` | an app of the library | Android's own Settings (AOSP 9's: `tools/android9-unpack.sh settings`), a platform app the framework answers |
| `apps/megler-demo.apk`, `apps/demo-*.apk` | apps of the library | the demos: the native one, and the Java test apps (hello, demos, gl, data, network, webview) |
| `services/gsf/GoogleServicesFramework.apk` | `files/services/gsf` | Google Services Framework, given to every app (`megler_run_config.gsf_apk_path`); no activity, so no app of the library |
| `services/microg/GmsCore.apk` | `files/services/microg` | microG's Google Play services, for the apps set to them |

`files/bundled.txt` keeps what was done, an entry and its CRC-32 a line: an app the user removes is not put back until a
Megler brings another version of it, as on Windows. Which Google Play services an app is given is the Windows player's
choice (`player/Session.cpp`, here `PlayerActivity`): Google's own (the library's app, with its splits) where the profile
says Google's own, the default, and they are in the library; else microG's; none where the profile says none. Google
Play Store always has Google's own: with microG's its front page has no Android ID. The APK is then some 700 MB for
`armeabi-v7a` (the root 185, Google Play services 260, Play Store 110, microG 110, Settings 45): `--no-google`,
`--no-settings`, `--no-demo` and `--no-webview` leave parts out.

### Profiles

How each app runs is its profile: the global one (`files/profiles/default.json`) with the app's own on top
(`files/apps/<package>/profile.json`), which keeps only what was set for that app -- the editor has a box for each
setting, "own setting for this app", and a setting without it follows the global one. Settings are `Profile.FIELDS`
(a new one there is in the editor, its words in the strings: `field_<key>`, `hint_<key>`, `choice_<key>_<value>`):

| Setting | What it does | How it reaches the core |
|---|---|---|
| `sdk` | the Android the app is told it runs on: Megler's own (34), or 21..34 | the flag `sdk-<N>`: `Build.VERSION.SDK_INT`, `ro.build.version.sdk`, `android_get_device_api_level` (`drivers/mg_java.c`, `apply_profile`) |
| `device` | the device it is told of: Megler's Pixel, this phone, a mid-range one, or the properties alone | `props.txt` (this phone's `Build` fields), the flag `device-midrange` |
| `props` | any system property, `name=value` a line | `props.txt` in the app's data folder: over the defaults (`bionic/mg_bionic.c`), and `Build`'s fields that name them (`mg_props_each`) |
| `locale` | its language | `persist.sys.locale`, `megler_set_locale` |
| `scale`, `dpi` | the resolution it draws at (100..50%, stretched to the screen), its density | the shell: `megler_run_config.width`, `height`, `density_dpi` |
| `orientation`, `fullscreen` | as the app asks, or held | the shell |
| `gles` | the phone's OpenGL ES, or none | `mg_egl_set_provider`, the flag `egl-default-display` |
| `jit` | compile hot Java code | the flag `no-jit` |
| `memory` | the memory it is told the phone has | the flag `memory-<MB>` |
| `fastCores` | its busy threads on the big cores | the flag `fast-cores` |
| `gms` | Google Play services: Google's own (the default; the library's app Megler brings), microG's, or none | `megler_run_config.gms_apk_path`, `gms_splits_dir`; Google Services Framework always (`gsf_apk_path`) |
| `permissions` | grant every group, ask (remembered per app), deny | `megler_system_host.permission` |
| `flags` | any of the core's flags, one a line | files in the data folder's `flags/` |

The flags the shell writes are listed in `flags/.profile`, so that a later profile takes them away and leaves the ones
put there by hand.

Under these, on every platform, the core has compatibility profiles of its own (`drivers/mg_java_compat.c`): what a known
app is told where the phone needs it, said once in the log ("compat: ..."), the user's profile over it, the flag
`no-compat-profile` keeping every one off. TikTok Lite (`com.zhiliaoapp.musically.go`) on a phone whose graphics
processor decodes no H.265 (`mg_mcodec_gpu_decodes`: the shell's codec limits, on Windows a DXVA decoder profile; a Lumia
650, not an HP Elite x3) is told of a Redmi Note 7S on API 31, and its request header `x-tt-lite-enable-h265` is given
as `x-tt-lite-enable-h26x` -- the flag `string-swap-<old>=<new>`'s way, a string constant of the app's own DEX files
given to its code as another, in Megler's runtime and in ART's class linker (`tools/android9-art/patch-art.py`,
"swaphelpers", "stringbss"), the APK untouched: its server then sends H.264, which Megler's MediaCodec decodes on the
graphics processor.

## Building

```bash
bash tools/build-android.sh lib armeabi-v7a        # build/android/armeabi-v7a/libmegler.so, for Android 4.4 and later
bash tools/build-android.sh apk armeabi-v7a        # its library, then build/android/MeglerDroid-armeabi-v7a.apk
bash tools/build-android.sh apk                    # the same for armeabi-v7a and arm64-v8a
bash tools/build-android.sh apk x86 --no-webview   # without Chromium's WebView (--no-root: without the root)
bash tools/build-android.sh apk armeabi-v7a --bitgapps BiTGApps.zip --gms gms-armeabi-v7a.apk \
  --play-store vending.apk --microg microg.apk      # Google's APKs named (else MEGLER_GOOGLE_APKS, MEGLER_BITGAPPS)
bash tools/build-android.sh tests armeabi-v7a      # the core's tests on the same build, under qemu-arm in WSL
MEGLER_ANDROID_SYSTEM=~/android9img/root \
  bash tools/build-android.sh tests arm64-v8a      # the same on a real Android's own linker and bionic (see below)
```

A real Android's bionic for the tests is in the SDK's emulator images: in WSL,
`7z x -o<dir> system.img system/bin/linker64 'system/lib64/*'` (an image of Android 9, `arm64-v8a-28_r02.zip`, has
64-bit libraries alone) and `MEGLER_ANDROID_SYSTEM=<dir>`: the tests are then linked as a phone's program and run on
that Android's linker under qemu (`-L`), as `libmegler.so` runs on a phone.

The APK carries the core's tests too: each ABI's guest test libraries and the Dalvik runtime's DEX files in
`assets/selftest`, which Library › Self-test unpacks and runs (`megler_selftest`) in a slot's process -- the tests above,
on the phone itself.

What they need: NDK r21e (`MEGLER_NDK`), LLVM (`MEGLER_LLVM`), an Android SDK with build-tools 29.0.3 and
platforms/android-30 (`MEGLER_ANDROID_SDK`), a JDK 8 (`MEGLER_JDK`), and for the tests WSL with qemu-user. SQLite and
libwebp go in where their sources are, as in the other builds (`MEGLER_SQLITE`, `MEGLER_WEBP`). The APK is signed with
a debug key made in `build/android` unless `MEGLER_ANDROID_KEYSTORE` names another. The roots are
`tools/dvm-android-root.sh [--abi <abi>]`'s, in `build/android9` (`root` for `armeabi-v7a`, `root-<abi>`), or that of the
repository's main checkout for a worktree, or `MEGLER_ANDROID_ROOTS`.

On the phone: install `MeglerDroid-<abi>.apk` of its ABI (`adb shell getprop ro.product.cpu.abi`), start Megler and let
it unpack its root and install what it brings; Google Play Store is then in its library, and Add app takes any other.

**Sound and the app's media out of sight.** The core's mix goes to OpenSL ES (`jni/droid_audio.c`). An app's AAC and MP3
are decoded by the phone's own MediaCodec (`megler_codec_host`: `jni/droid_codec.c`, `HostCodec.java`; the core's own
decodes some AAC alone, and MP3 not at all, so VK's music played silent before). Out of sight -- another app in front,
the screen off -- the app plays on, as on Android: the player rests only once it has been silent there for 3 s, and plays
again with its first sound (it was paused with the activity, and the music stopped). While the app's media session says
it plays (`megler_media_session_host`), a foreground service in its slot's process (`MediaKeeper`) shows what plays with
the buttons the session allows, and holds a partial wake lock and a Wi-Fi lock: Android ranks the process as one the
user hears, not a cached one it ends first when memory is short (VK holds 700 MB). Its buttons reach the app as media
keys; its notification brings the app's window back.

**The collector alongside the app.** The core's collector marks while the app runs where the host watches the Java
heap's pages for writes (Windows' write watch). A phone's kernel (3.4 on the Xperia) has neither soft-dirty bits nor
userfaultfd, so the watch is made of page protection here, as QNX's (`core/src/host/mg_host_posix.c`,
`MG_WATCH_BY_PROTECTION`): a page is read-only until it is written, the fault notes it and opens it. Without it each
collection of VK's 155 MB stopped the app for 350 to 400 ms, about once a second as it ran. Should the kernel refuse a
page (`vm.max_map_count`), the region is opened whole and taken for written: nothing is missed. Each first store into a
page is a fault here, so the collector lets go of the watch after its second stop (`mg_mem_watch_open`) and starts it
again before the next first one: the sweep, with the heap locked, writes nearly every page, and was 0.5 s of faults on
VK's heap (now 70 to 160 ms), every thread that made something waiting -- ExoPlayer's, whose track of 250 ms ran dry, a
gap in the music at each collection. The lock of the watch holds every signal back while it is had, the collector's stop
too; 32-bit bionic's `sigset_t` holds none of the real-time ones, so the kernel's own mask is set (a thread stopped
holding it kept the second stop waiting until it was given up, 5 s, at every other start of VK).

## Proven

| What | State |
|---|---|
| The core and the shell's native half, built against API 19's headers and linked `-z defs` against its stubs (`armeabi-v7a`, `x86`) and API 21's (`arm64-v8a`, `x86_64`): every name it imports is in that Android | **builds**, all four ABIs: no TLS segment, both hash tables, no text relocations; 289 imports on `armeabi-v7a`, all in 4.4's libraries |
| The core's tests on a real Android's bionic: `arm64-v8a`, built for API 21, linked as a phone's program and run on **Android 9's own linker and libc** (`MEGLER_ANDROID_SYSTEM`, qemu-aarch64) | **11962 of 11963 checks pass**. The one left, `t_svc64_signal`, finds x18 changed across a system call whose signal handler ran inside it: Android 9's libc is older than the Shadow Call Stack and does not keep x18, as it does not for any app on that phone (on the NDK's libc of Android 10 the check passes). An app built with `-fsanitize=shadow-call-stack` wants an Android 10 under it |
| The same tests on `armeabi-v7a` (API 19's headers, the NDK's static libc of Android 10's layout) under qemu-arm | **11916 of 11916 checks pass**, the words in TPIDRURW's block. Getting there found the three 32-bit bionic fixes above: the SQLite lock tests (`flock64`), the thread-pointer words (TPIDRURW, after the keys' values were out of reach), and the thread stopped for ever (`sigset_t`) |
| The APK: aapt2, d8 for API 19, zipalign, apksigner | **builds and verifies** (`apksigner verify --min-sdk-version 19`) |
| The thread-pointer words found through pthread keys, on a real Android's bionic | **proven on Android 9's own** linker and libc (arm64, out of the SDK's emulator image, run under qemu-aarch64 with `-L`): +112, +128, +144 from the thread pointer, the same on a new thread; its `getifaddrs`, `pthread_condattr_setclock` and `memfd_create` taken. On the NDK's static libc (Android 10's layout) the keys are out of reach on 32-bit ARM, and TPIDRURW's block is used |
| **The core's tests on a phone**: an Xperia Z Ultra (C6833), Android 5.1.1 (API 22), 32-bit ARM, Linux 3.4: Library › Self-test, in a slot's process, out of the APK | **11873 of 11873 checks pass** (2 groups left out: the shared code of libraries, which ashmem cannot have). Getting there found what qemu on a later kernel could not: file locks without OFD (3.15), `SO_REUSEPORT` (3.9), ashmem's private views and the loader's texts (no memfd, 3.17), the linker missing from the APK's self-test files; and the self-test crashed the process before the texts were left out |
| The shell on that phone: the library, its menu, the profile editor, the root unpacked from the APK (213 files in some 5 s), Google's apps, Settings and the demos put in the library from it (12 APKs, some 50 s), the self-test's screen | **runs** |
| A Java app through it on that phone (the demo Hello): its views drawn by the phone's Skia, its SurfaceView, the window, a touch on its button | **runs**: its first frame 1.49 s after its start, the JIT at work. A fresh slot's process ended at once before: a native method called before the core was loaded (`PlayerActivity` loads it first now) |
| Google Play Store 53.7 (`minSdk` 34) on that phone, with Google's own Google Play services 26.41 and Google Services Framework | **comes to its sign-in page**, in the phone's language; signing in not tried |
| VK 10.3 (`minSdk` 28), added from its APK: its sign-in screen | **as on Android**: its frosted field (COLOR_DODGE), its buttons' light (a blurred layer), the field's hint and text, the network. It found five things: the resolver, the BlendModes, the blur, and two of the framework's own -- its layouts read their paddings through getters an app may override (`LinearLayout`, `FrameLayout`, `RelativeLayout`...: VK's field row hands its padding to its field, which was then squeezed to 48 px) and TextView clipped its text to the box inside its paddings, where Android clips from its top. Signing in not tried |
| VK signed in, started again: its feed, its music | **plays**, through the phone's AAC decoder (`OMX.google.aac.decoder`). It found: `Parcel.marshall`'s bytes held their objects only as this process's (VK keeps its account's UserId so, in a file, and read null for it once started again: they carry them written out now, `megler.Flat`); `PathMeasure` measured lengths alone (Lottie moves its player's buttons along paths and trims them by it: the arrows were missing); `Path.op` intersected and subtracted only rectangles (Lottie merges shapes so: exact now, `PathOps`); Android 5's `Paint.reset()` keeps the letter spacing (titles were cut at both sides); the player was paused with the activity; a primitive's class was looked up under the runtime's lock (each `Field` of an int that reflection made: VK's main thread waited a quarter of its time); and the collector stopped the app for 400 ms each time (the write watch above). Then gaps in the music, 1 to 5 every 10 s, of 170 to 435 ms: the sweep with the watch on (above), VK's preferences of 112 KB written anew at each of its commits, most of which changed nothing (a commit that changes nothing writes nothing now, and the file is written without a string a line), and an array made at each of ExoPlayer's writes to its track; one gap of 7 ms in 3 minutes after. And its player's pause button was one bar and the other below and to the right of it, which looked like a morph stopped half way: Lottie fills a group's shapes as one path, each added with the group's matrix, and `Path.addPath` with a matrix put the matrix after the added path in the stream, where it moved the shapes already there too -- the first bar by the group's offset twice (an added path is a sub-path of its own now, `OP_SUB`). VK pauses its music out of sight itself, without a subscription (`music_background_restriction_dates` in its preferences), and says so in a notification the shell does not show yet |
| The keyboard's own languages, OpenGL ES, other apps | **not tried yet** |

## What is left

- **OpenGL ES without reading frames back.** The frames of an app that draws with OpenGL ES are read back now
  (above). A GL view's window surface should be a SurfaceView of the shell's of its own, placed where `gl_place` says,
  and a NativeActivity's the window's own `ANativeWindow`: nothing read back. And whether the core's Mesa path holds
  on a phone's EGL -- its pbuffers, the rows' order of what it reads -- is **not run yet**.
- **Video codecs, cameras, sensors, location, the microphone**: each a `megler_*_host` the phone's own Android has an
  API for (MediaCodec's H.264 and H.265 decoders from 4.1, Camera, SensorManager, LocationManager, AudioRecord). Sound's
  decoders are given (above); the rest not yet: the app is told the phone has none.
- **The file picker** (`megler_system_host.pick`): the phone's `ACTION_GET_CONTENT`, its files copied into the app's
  storage.
- **Installs from inside an app in several APKs** (a session's folder): only a single APK is taken now.
- **A phone of each kind**: 4.4 on 32-bit ARM (the oldest), 6.x, 7.x..9 on 64-bit (5.1 on 32-bit ARM: above).
- **Google Play services' own databases** (`/data/megler-services/com.google.android.gms/databases`) could not be opened
  on the phone ("Cannot open database"): not looked into yet.
- **Addresses on a 32-bit phone**: an app's process is cut up by ART's spaces and the zygote's libraries before the core
  maps anything, and mappings at random addresses lie 1 to 1.3 GB apart there (the self-test says it, not checks it):
  a reservation of the core's own at the start would keep them together.
