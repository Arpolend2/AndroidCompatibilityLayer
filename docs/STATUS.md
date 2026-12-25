# Status

What has been seen working, and where. "qemu" is the ARM32 build of the core under
qemu-arm on Linux (`tools/build-tests.sh arm`): it executes guest code, on a
hard-float Thumb-2 host like the phone, but its kernel is Linux. "PC" is the x64
Windows build (`tools/build-tests.sh win`): the real Win32 host layer, no guest
code. "Phone" is a Snapdragon 820 phone (Adreno 530) on Windows 10 Mobile
10.0.15254.603, where the Probe and the Self-test of build 0.1.0.18 ran to the end
on 2026-10-12, and the demo app (builds 0.1.0.19 and 0.1.0.21) put its picture on
the screen at 59 frames a second, followed five fingers, was heard, and ended on
Back. No real app has been tried.

| | State |
|---|---|
| Host layer, Win32 (memory, threads, wait-on-address, files) | **passes on the phone** and on PC (52 checks) |
| Executable memory in the app container (`codeGeneration`, write/execute flips) | **works on the phone**: a flip pair of one page takes 56–82 µs, an instruction-cache flush 8–15 µs a page |
| The guest thread pointer in a TEB slot | **works on the phone**: TEB+0xEA4, checked against `TlsGetValue` |
| An undefined instruction reaching the fault handler and the thread resumed elsewhere | **works on the phone**, in Thumb and in ARM state; 5 µs a time |
| A thread staying in ARM state | **it does on the phone**: 1.5 billion iterations (0.8 s) undisturbed |
| APK reader, manifest and resources | **passes on the phone**; read CPU-Z's and a Java app's real APKs correctly on PC (label, version, ABIs, icon) |
| Apps in several APKs: a bundle of split APKs (.apks, .xapk) unpacked into its base and the splits this phone can use (32-bit ARM, the densities nearest the screen's, English and the phone's languages, feature splits, asset packs), an .xapk's OBB put in the app's own `Android/obb`; the report of the app as one; the app run with its splits (docs/JAVA.md, "Split APKs and bundles") | **passes under qemu and on PC**: `mg_tests --bundles`, 125 checks -- the test app `splits` as an .apks and an .xapk, and three real bundles: BiP 4.2.42 and MangaDex 1.0.0.0 accepted (package, version, ABI), Magnit 8.107.1 refused for having native code for arm64-v8a only; and the test app from each bundle through `megler_run` under qemu, 32 checks each (its library loaded from `config.armeabi_v7a`, a picture and strings found in its density and language splits, an asset pack, a feature split's code, `splitNames` and `splitSourceDirs` as Android gives them, the OBB). **Not tried on a phone**: the library's picker for .apks and .xapk and its unpacking are the shell's |
| An app's native libraries across an update: its library folder (`ApplicationInfo.nativeLibraryDir`) holds this version's libraries and nothing else, as Android's installer leaves it -- a file written anew when the APK's entry changed, even at the same size (an index of the entries' CRC-32s and sizes, so a start that changes nothing reads no library), an older version's removed; `System.load` and `dlopen` of a library the app wrote itself load that file, whatever library of its name the APK or the folder has (docs/JAVA.md, "An app's native libraries") | **passes under qemu** (`test_place_libs`: an install, an update with a library of the same size and other bytes, one dropped, one added, a folder placed before the index; the test app `natives`: an older version's libraries in its folder before the start, a library of the APK's name and size built by the app and loaded by its path, a `dlopen` of a file the app wrote) **and on PC** (`test_place_libs`). **Not tried on a phone**: TikTok Lite 47.7.4, which unpacks its `libnpth.so` itself, ended at its start on a Lumia 650 with 0.1.0.685, given the older version's from the folder |
| Loader: REL, packed (APS2) and RELR relocations, GNU and SysV hash, constructors, scope | **passes on the phone** |
| Thumb-2 guest library: data, calls both ways, floats, variadics, 64-bit division, heap, `qsort` callbacks, `setjmp`, threads, TLS, files, pipes | **passes on the phone** |
| The same library built in ARM mode | **passes on the phone** |
| PLT entries rewritten; the rescue of an entry entered in Thumb state | **passes on the phone** |
| A library that checks its own code (ByteDance's `libmetasec_ov.so` in TikTok Lite) left as the file has it: no PLT rewritten, its `svc`s and thread-pointer reads stopped at the processor's hardware breakpoints, every guest thread given them (docs/ARCHITECTURE.md, "Libraries left as the file has them") | **works on the phone** (HP Elite x3, 0.1.0.606 to 0.1.0.609): TikTok Lite starts and plays its feed, video after video, with unbroken sound |
| A library whose init function unpacks its code in place (a packer's stub in an executable segment of its own past its data, its DT_INIT: Ark ReCode's `libil2cpp.so` and `libAppGuard.so`): the packed code not walked as it loads but once unpacked and made executable again; its mprotect over the text's view and the image's own memory past it given at once on Windows; what it changed looked up among its symbols only for the log's lines (docs/ARCHITECTURE.md, "A library that unpacks its code in place") | **passes under qemu** (`test_unpack_in_place`, `test_packed_by_init`; Ark ReCode's 64680 KB unpacked in 0.12 s, Unity starting after it) and **on PC** (the host's view and private memory in one call). **Not tried on a phone**: there the unpacking took 96 s and then minutes (0.1.0.844) |
| The JNIEnv and JavaVM functions as code an app may hook, as ART's in libart.so: a stub for each slot in memory of the app's (listed as libart.so's code), which `mprotect` makes writable, in front of the core's function; the flag `jni-direct` keeps the core's own (docs/ARCHITECTURE.md, "JNI functions an app may hook") | **passes under qemu** (arm, arm64) **and on desktop x64** (`t_jni_hook`: GetVersion hooked as a hook installer does, its original called through the trampoline; a call 1.2 ns through the stub, 1.6 ns direct on desktop x64). Ark ReCode's AppGuard hooks `FatalError` so under qemu. **Not tried on a phone** |
| bionic's own `___close` and `__openat` in libc.so's `.symtab`, where Android 9's has them (`___close` local; `__openat` exported on the 32-bit ABIs, local on the 64-bit ones), hookable: 32 bytes of `nop`s before the jump to the core's `close` and `openat`, and a page of libc.so asked writable and executable is so at once where the host allows it (docs/ARCHITECTURE.md, "The system's libc.so") | **passes under qemu** (arm, arm64) **and on desktop x64** (`t_libc_internal_hooks`: both found in the file's SYMTAB as AppGuard finds them, hooked at libc's base in maps plus their values, called through the hooks and their originals, put back; `dlsym` finds no `___close`). Ark ReCode's AppGuard hooks both so under qemu. **Not tried on a phone** |
| An app's opens and closes through libc.so's `__openat` and `___close`, by bionic 9's call graph: libc.so's `open`, `open64`, `__open_2`, `openat`, `openat64`, `__openat_2`, `creat`, `creat64` and `close` bionic's code in C (`tools/libc-calls.c`), and the core's `fopen`, `freopen`, `fclose`, `tmpfile`, `mkstemp`, `gzopen` and `gzclose` through them; the core's own files not (docs/ARCHITECTURE.md, "The system's libc.so") | **passes under qemu** (arm, arm64) **and on desktop x64** (`t_libc_hooks_see_opens`: each reaches the hook on `__openat` once with what bionic passes, `close` and `fclose` the hook on `___close`, the originals working; an open and a close of `/dev/null` 4.48 µs through libc.so against 4.37 µs to the core's own under qemu on 32-bit ARM, 4.72 against 4.58 µs on ARM64, 230 against 231 ns on desktop x64). Ark ReCode's AppGuard sees the app's opens so under qemu. **Not tried on a phone** |
| `DexFile.mCookie` as ART 9 makes it: `[0]` no oat file, `[1..n]` an `art::DexFile` of each DEX file in Android 9's layout, of its own bytes (`begin_` the runtime's view, or a whole view where that leaves the code out; `size_`, `location_`, `location_checksum_` the CRC-32, `header_` and the id tables), made when an app's code first reads the cookie (docs/ARCHITECTURE.md, "ART's own objects an app reads") | **passes under qemu** (arm: the natives app's step `art-dexfile`, native code and reflection). Ark ReCode's AppGuard reads its APK's DEX file through it under qemu. **Not tried on a phone** |
| `/system/bin/linker` (`linker64`) a file and a line of maps, its own functions (`do_dlopen`, `dlsym_impl`, the failure guard, `__openat`, `read`, `__mmap2`) in its `.symtab`, hookable, going on to the core's; its `__loader_*` exports through them (docs/ARCHITECTURE.md, "The system's linker") | **passes under qemu** (arm, arm64) **and on desktop x64** (`t_linker_real`: found as AppGuard finds it, `do_dlopen` hooked, `__loader_dlopen` through the hook). libdl's `dlopen` and `System.loadLibrary` do not go through it yet. **Not tried on a phone** |
| `/proc/self/task` (a folder per thread of the process, with `comm`, `stat`, `status`) and `/proc/self/fd` (a link per open descriptor) | **passes under qemu** (arm, arm64) **and on desktop x64** (`t_proc_tasks`). **Not tried on a phone** |
| `process_vm_readv` and `process_vm_writev` by number (376 and 377 on 32-bit ARM; 310/311 on x86_64, 270/271 on ARM64, 347/348 on x86), of the process's own memory: a piece that cannot be read ends the copy, EFAULT where nothing was copied, a library's text filled first; another process ESRCH | **passes under qemu** (arm, arm64) **and on desktop x64** (`t_ffcalls`: two pieces into one by number, ESRCH for another process). Ark ReCode's AppGuard reads libart.so's symbol names so under qemu. **Not tried on a phone** |
| `/system/lib/libart.so` (`lib64`) a real library, mapped from its file where maps says: the JNIEnv's and JavaVM's stubs and their tables in its RELRO (every JNIEnv pointed at them once it is loaded), `art::DexFileLoader::OpenCommon` and `art::ArtDexFileLoader::Open` under Android 9's names as hookable entries with ART's C++ signatures, `art::Runtime::instance_` and `Runtime::IsVerificationEnabled` (`verify_` at 0x2f8, `kNone`); the DEX files an app opens while it runs (in memory, a `.dex` file by its path) opened through OpenCommon, and the bytes of the `art::DexFile` it hands back loaded (docs/ARCHITECTURE.md, "The system's libart.so") | **passes under qemu** (arm, arm64) **and on desktop x64** (`t_art.cpp` in `test_system_libc`: the four entry points found as AppGuard finds them, IsVerificationEnabled's offset and answer, OpenCommon hooked inline and reached by `ArtDexFileLoader::Open` from guest code, an enciphered DEX header deciphered by the hook and what it opened handed back; `t_jni_hook` on libart.so's stubs); on arm with libcore (`test_dex_opens_hooked`): a DEX file handed to `InMemoryDexClassLoader` enciphered, deciphered by the hook, and its class loaded from what the hook handed back, a `.dex` file through a `DexClassLoader` seen by it too; an open 0.94 µs through libart.so against 0.76 µs the core's own. Ark ReCode's AppGuard finds what it asks of libart.so under qemu. **Not tried on a phone** |
| A library of Go's: its runtime's ARM `svc 0` led out of its code to the core, the calls made on a stack of the thread's for them where the caller is on a goroutine's stack, never a trap whose handler runs below it (docs/ARCHITECTURE.md, "Direct system calls") | **passes under qemu** (`test_go_stack`: 1305 calls by number from a Go-like library, 501 of them on goroutines' stacks of 2 KB with no memory below, registers, flags and VFP registers kept, here and on four threads; MCO Advanced's `libgojni.so`, Go 1.27.2, started and called through its own gomobile binding, `status`, `storage_info`, `network`, `refresh` and `start` answered). The Self-test runs the same checks on a phone. **Not tried on a phone**: there, as traps, MCO Advanced ended as its runtime started (package 669) |
| Real libraries: OpenSSL `libcrypto.so`/`libssl.so` (ARM mode), CPU-Z's `libcpuid.so` | **load under qemu**; SHA-256, AES and bignum results correct. Not tried on the phone |
| A NativeActivity app through `megler_run`: manifest, JNI, assets, looper, EGL, frames, touch, focus, pause, Back, teardown | **passes on the phone**, with a stand-in for OpenGL ES |
| Sound: an OpenSL ES buffer-queue player, resampled and mixed to 44.1 kHz stereo for the shell | **passes on the phone** as far as the mixer's output (sample counts and levels) |
| Sound: AAudio output streams (`libaaudio.so`), fed by a data callback or written to, on the same mixer | **passes under qemu**; not yet heard on the phone |
| Sound from Java: `AudioTrack`, `MediaPlayer` and `SoundPool` (`megler.Audio`), with Ogg Vorbis (stb_vorbis), WAV, and the shell's decoder for MP3 and AAC | **passes under qemu** (Vorbis and WAV) and **on PC** (MP3 and M4A through the shell's reader, which on the phone refused files with no picture until 0.1.0.250); not yet heard on the phone |
| Decoders for a Java app's `MediaCodec` (`megler.MediaCodecNative`, H.264, H.265, AAC, MP3) over a call of the shell's that decodes samples (`megler_codec_host`: Media Foundation's decoder transforms, `player/CodecHost.cpp`; docs/JAVA.md, "Decoders for MediaCodec") | **passes under qemu and on PC** with a stand-in for the shell's decoders (the core's tests; the data app's eight steps under qemu: pictures in display order on a `Surface`, a flush, the asynchronous mode, AAC raw and with ADTS, MP3, and a decoder that fills while its outputs wait, as Android's do and as ExoPlayer needs: the framework's own, as it came in `core/framework`, never filled), and **on PC with Windows' own decoders** through the shell's host (`mg_tests --codec-windows`: H.264 with B-pictures in display order in every form of parameter sets, a flush, a change of size, H.265, AAC, MP3, two decoders at once). **On the phone** (`--auto codec`, packages 245 to 248), all of that passes with Microsoft's decoders for H.264, H.265, AAC and MP3, except after a flush in H.265, where the first picture was black: mayconus's fix, the transform made again on a flush, passed all 77 codec checks on a Lumia 950 XL (docs/LUMIA-950XL.md) and has not been tried on the Elite x3 yet. HEVCVideoExtension, the phone's first H.265 decoder, never returned from a call; it is given up on after 8 s and remembered in `LocalState\codec-hung.txt`. Speed: H.264 720p 29 to 39 pictures a second, 1080p 15 to 17 (in software); H.265 1080p 31 to 40 (docs/JAVA.md, "On the phone") |
| xHE-AAC (USAC), AAC-LD and AAC-ELD in a Java app's `MediaCodec` (Facebook's videos' sound): Ittiam's libxaac, Android's own decoder (`external/libxaac`, android-14.0.0_r75, Apache 2.0), compiled into the core on every processor in plain C (`core/third_party/libxaac`, `core/src/xaac`) and driven as Android's `c2.android.xaac.decoder` drives it, MPEG-D DRC and the format's `aac-*` DRC keys included; Windows' decoder keeps AAC LC and HE-AAC; `c2.megler.aac.decoder` lists profiles 23, 39 and 42, and the audio decoders say they are software only, as Android's (docs/JAVA.md, "AAC that Windows does not decode") | **passes under qemu (ARM32) and on PC (x64)**: `xhe.mgau` (made by libxaac's own encoder) decoded to 22 frames of 2048 samples, 44100 Hz stereo, the 440 Hz tone at 1964 RMS after the stream's DRC, as libxaac's own test decoder gives (`mg_tests --codec-windows`; the data app's `codec-xhe` and `codec-aac-profiles`); built into the ARM64 suite's and the desktop x64 ELF core, whose suites pass without decoding it. About 1.4 MB more in the ARM Megler.exe (810 KB code, 590 KB tables). Not yet heard on a phone: Facebook's feed videos are the check |
| Films: `libmediandk.so` (extractor, decoders, formats) over the shell's Media Foundation reader; pictures onto a `SurfaceTexture` | **works on the phone** with Hollow Knight's two opening films (H.264 360x202, AAC): every picture decoded and shown full screen, the sound in step with them; watched and heard by the phone's owner, played through and skipped |
| Video from Java: `MediaPlayer` and `VideoView` draw a file's pictures on the app's `Surface` (`megler.Audio.decVideo` over the shell's Media Foundation reader), fitted or cropped, timed by the sound or by a clock of their own (docs/JAVA.md, "Sound from Java"; mayconus's work, docs/LUMIA-950XL.md) | **passes on a JVM** with stand-ins for the host (`tools/test-media-player.py`, 24 checks: sound alone, pictures alone, both, pause, seek while paused, looping, a cancelled preparation, HTTP headers, VideoView's deferred start) and **on a Lumia 950 XL** (the test app `core/tests/app/video`: 8 checks, an H.264/AAC MP4 and one with no sound) and **on the HP Elite x3** (0.1.0.583, the same app as an app of the phone's own: the 8 checks pass, but at the full 1440x2560 render size the screen shows about 5 of the films' 30 pictures a second, each picture's canvas flushed to memory). A source is read whole into memory (256 MiB at most); `MediaExtractor` is still a stub, so ExoPlayer gets nothing from it |
| Cameras for a Java app's `android.hardware.Camera` (the overlay's class over `megler.CameraNative`, `drivers/mg_java_camera.c`, and the shell's `megler_camera_host` over Windows.Media.Capture, `player/CameraHost.cpp`; docs/JAVA.md, "The cameras") | **passes under qemu** with a stand-in for the shell's cameras (the core's 44 checks, on the PC as well; the test app `camera`, 38 checks: the parameters as Android keeps them, a preview on a `SurfaceView` and one on a `TextureView` checked in the window, turned and mirrored as Android shows them, frames in the app's buffers byte for byte and in their order, autofocus, the torch, the threads the callbacks come on; and 13 more with every camera refused, as when the user says no). The shell's host is built for the phone and into the PC's test program, whose `--camera-windows` opens this PC's one camera (DroidCam's virtual one) through it and takes ten pictures (9 checks). **On the phone** (package 267, VK mp3 mod's QR sign-in): the back camera opens and streams 640 x 640 at 30 a second, and every picture is drawn and read by ZXing, but the scanner showed white -- its frame's inverse path, now drawn as Android draws it (the camera test app frames its `TextureView` the same way); not yet tried again |
| The phone's sensors for a Java app's `SensorManager` and native code's `ASensorManager` (`ndk/mg_sensors.c`, `drivers/mg_java_sensors.c`, the overlay's `SensorManager` and `Sensor`; the shell's `megler_sensor_host` over Windows.Devices.Sensors, `player/SensorHost.cpp`; ARCHITECTURE.md, "Sensors"): the accelerometer, gravity, linear acceleration, gyroscope, magnetic field, rotation vectors, the old orientation, light, proximity and pressure, in Android's units and signs | **passes under qemu** with a stand-in for the shell's sensors (the core's tests of the list, every conversion, the times, rates, pause, flush and libandroid's functions, on the PC as well; the data app's step `sensors` in Java and the natives app's in native code on the main thread's looper). The shell's host is built for the phone and into the PC's test program, whose `--sensors-windows` finds no sensors on this PC. **Not tried on a phone**: the signs are Windows' documented ones (the hardware lab kit's tests) and Chromium's mapping of the orientation sensor and the inclinometer |
| Bluetooth LE's central side for a Java app's `android.bluetooth` (`run/mg_bluetooth.c`, `drivers/mg_java_bluetooth.c`, the overlay's `BluetoothAdapter`, `BluetoothDevice`, `BluetoothGatt` and `android.bluetooth.le`, `megler.Bluetooth`; the shell's `megler_bluetooth_host` over Windows.Devices.Bluetooth, `player/BluetoothHost.cpp`; the `bluetooth` capability in Megler's and the apps' packages; ARCHITECTURE.md, "Bluetooth LE"): the adapter and its state's broadcasts, scans with filters and the old one, GATT connections, services, reads, writes with and without response, notifications, the MTU, the RSSI, pairing with a PIN (the app's or the user's), the request to turn the radio on -- what MeshCore's app (flutter_blue_plus) calls | **passes under qemu** with a stand-in for the shell's radio (a MeshCore radio of the Nordic UART service that echoes writes as notifications and wants a PIN for one characteristic, a beacon): the core's tests (307 checks, on the PC as well) and the test app `bluetooth` (22 steps, 51 checks), which goes through what MeshCore's app does, Android 13's calls and callbacks. The shell's host is built for the phone and the PC and into the PC's test program, whose `--bluetooth-windows` has it connect to devices made up as Windows gives them (62 checks: a MeshCore radio with the interfaces of Windows 10 Mobile and no more, and each way Windows has of not answering, with what the app hears) and then listens passively (this PC has no Bluetooth adapter, which it says). 0.1.0.690 ended the app at `connectGatt` on Windows 10 Mobile (a call of an interface the phone's Windows lacks, `IBluetoothLEDevice4`): fixed, the session now coming from the device's first service there -- not yet tried on the phone. **Not tried with a real device**: a MeshCore radio in range of a phone (or a PC) is what shows the connection, the database, the notifications, the MTU Windows negotiates and pairing with the radio's PIN |
| The phone's Wi-Fi for a Java app's `WifiManager` (`drivers/mg_java_wifi.c`, `megler.Wifi`, the overlay's `WifiManager`, `ScanResult` and `WifiSsid`; the shell's `megler_wifi_host` over Windows.Devices.WiFi, `player/WifiHost.cpp`; the `wiFiControl` capability in Megler's and in the packages of apps that hold the location; ARCHITECTURE.md, "Wi-Fi"): scans, their broadcast and results under Android's rules of the location, the connection's network -- and Google Play services' network location from them: Google Location Accuracy asked and written into Google's settings (`megler.LocationAccuracy`), its fixes on their way to its fused provider (`PendingIntent`'s sends with options, which sent nothing), the better of them and Windows' for the app's `LocationManager`, Windows' cell fixes withheld from Google Play services while it finds the phone (docs/JAVA.md, "Wi-Fi, and Google's network location") | **passes under qemu** with a stand-in for the shell's Wi-Fi: the core's tests (`mg_wifi_tests.c`, on the PC as well), the test app `wifi` (8 steps), the data app (no location permission, no scan; a `PendingIntent` sent with an `OnFinished` and options) and `gms-host` (Google Location Accuracy asked once and written into a stand-in for Google's settings). The shell's host is built for the phone and into the PC's test program (`--wifi-windows`). **Not tried on a phone**: a phone's scans, and whether Google's location server answers Google Play services there ("Google's network location: its first fix" in the log) |
| NFC for a Java app's `android.nfc` (`run/mg_nfc.c`, `drivers/mg_java_nfc.c`, `megler.Nfc`, the overlay's `NfcAdapter`, `Tag`, `NdefMessage`, `NdefRecord`, `IsoDep`, `NfcA`, `Ndef`, `HostApduService`, `CardEmulation`; the shell's `megler_nfc_host` over Windows.Networking.Proximity and Windows.Devices.SmartCards, `player/NfcHost.cpp`; docs/NFC.md): the adapter and its features, tags in reader mode and by foreground dispatch, host card emulation's AID groups, routing, default and preferred service | **passes under qemu** with a stand-in for the shell (`core/tests/mg_nfc_standin.c`, the test app `nfc`); the shell's host found the HP Elite x3's NFC reader and card emulator (0.1.0.764); packages declare `proximity` for `NFC`; no tag or terminal has been held to the phone yet (docs/NFC.md, "What is done") |
| Android's runtime permissions (`megler.Permissions`: normal ones with the install, dangerous ones asked when the app requests them, by Windows for the camera, the microphone and the location and by Megler's own question for the storage, the media, the messages, the phone and the calls, kept for each app; docs/JAVA.md, "Permissions"), and an app's own package declaring only the capabilities its permissions need (docs/PER-APP-PACKAGES.md, "What a package declares") | **passes under qemu** (the data app's step `permissions` and the answers after it, two runs on one data folder, with a stand-in for the shell's answers; the report's permissions; the manifest made with the capabilities, `test_appx_manifest`). The shell's side (`player/PermissionHost.cpp`: Windows' consent read and asked, Megler's dialog, App Settings' Permissions) is built, **not tried on a phone** |
| The shared storage: one `/sdcard` for every app, the app's own `Android/data` and `obb` in it, and links to folders of the phone's own through handles the shell hands over | **passes under qemu and on PC** with a stand-in for the shell (`core/tests/mg_storage_tests.c`, 451 checks), and on PC with the shell's own host over Windows.Storage (`player/StorageHost.cpp`, the same checks; a test program is no app container). **On the phone** (HP Elite x3, 0.1.0.126, `tools/build-appx.sh arm --auto storage`): Music, Pictures, Movies and DCIM are found and answer, and the check's 102 steps pass -- 24 in each link, in a folder of its own: files made, written, read back, appended to, emptied, renamed, moved, removed, folders likewise, and a file moved from one link to another. One thing the PC did not show: an open straight after a close is at times refused with a sharing violation, something of Windows' own having the new file for a moment (2 steps of 102, different ones each run); the host asks again for up to a second. A folder is not moved into another folder by renaming (the app is told EXDEV, and copies). **Not tried**: the Settings section (the list, Add a Folder with the folder picker, the folders Windows remembers across starts), Documents, Downloads, a memory card |
| The real Android owner and writability of each path, reported and enforced the same way for every app (`fs_owner_of`, `fs_write_denied` in `bionic/mg_libc_io.c`; docs/ARCHITECTURE.md, "The Android filesystem's owners and permissions"): the read-only system image `root:root` and a write there `EROFS`; the installed package under `/data/app` `system:system`, world-readable and read-only to the app (an app cannot write its own `base.apk`: `EACCES`); the app's own data under `/data/data` the app's uid and writable; `/sdcard` the app with the `sdcard_rw` group. `stat`/`fstat`/`lstat`/`access`/`faccessat` report it and `open`/`creat`/`unlink`/`rename`/`mkdir`/`chmod`/`utimensat` enforce it, with the AOSP-documented ids and modes (`android_filesystem_config.h`, init's read-only partitions, installd/PackageManagerService) | **passes under qemu and on PC** (`test_fs_ownership`, `mg_tests.c`): the system image, the installed APK, the app's own data file and `/sdcard` each checked for owner and mode against the AOSP value, reads of the world-readable system image and APK allowed, and `access(W_OK)`, an open for writing, a create, an unlink and a `mkdir` refused on `/system` (`EROFS`) and the APK (`EACCES`) while the app's own data accepts them all. **Not tried on a phone**: that ordinary apps still read and write their own data, that install still works, and that nothing legitimately writing its own files broke |
| The phone's photos, videos and sounds through MediaStore: Android's media provider (`megler.MediaProvider`, `content://media`) over the shared storage and the phone's own folders linked into it -- an index of the app's own in SQLite, the app's SQL run against it (selections, sort orders, LIMIT and OFFSET, GROUP BY, Bundle arguments), sizes, turns, times taken and lengths read from the files' headers, folders listed with each entry's size and time in one call (`mg_path_list_stat`), Android 14's permissions, saving (insert, IS_PENDING, unique names, `insertImage`, `MediaScannerConnection`), thumbnails upright in the app's cache, change notifications (docs/JAVA.md, "The media provider: MediaStore") | **passes under qemu** (the data app's nine `media-*` steps, two runs: without the storage permission, then with it; the listing's checks in `mg_storage_tests.c` on every host, through the stand-in and on PC through the shell's own storage host). **Not tried on a phone**: Avito's photo picker, Telegram X's attach panel, WhatsApp's gallery, a save to the gallery; how long the first scan of a phone's Camera Roll takes (the log's "media: the shared storage indexed" line). Thumbnails of videos and of big photos in the phone's folders are Windows' own pictures (the shell's `megler_storage_host.thumbnail`: `GetThumbnailAsync`, asked for without waiting): **passes on PC** through the shell's own storage host (a PNG and a second of video, `--storage-windows`) and **under qemu** through a stand-in; **not tried on a phone** (the log's "media: thumbnails from Windows' own pictures" line). A file's times are set (`setLastModified`, utimensat and its kind), on every host and through the links |
| libc's POSIX regular expressions (`regcomp`, `regexec`, `regerror`, `regfree`: basic and extended, the leftmost longest, back references, GNU's word escapes), zlib's gzip files on the guest's files (`gzopen`, `gzdopen`, `gzread`, `gzgets`, `gzwrite`, `gzputs`, `gzrewind`, `gzclose` and the rest), `j0` and `j1`, `eventfd_read` and `eventfd_write`, `fchmodat`: what Zalo's libraries import that was not there | **passes under qemu and on PC** (`test_libc_gaps`, 44 checks) |
| inotify: watches on the app's files and directories, and the events of what its own calls do to them -- made, opened, read, written, closed after writing or not, moved, removed -- read, polled and counted as Linux's (docs/ARCHITECTURE.md, "Watches"); Firebase Cloud Messaging's C++ library waits in one, and Jetpack Joyride ended in `abort()` at every start where it was `ENOSYS` (0.1.0.681) | **passes under qemu and on PC** (`mg_tests`' inotify: a thread waiting in `read` while another writes the file and closes it, as Firebase's does, and each kind of event). **Not tried on a phone** |
| Named pipes: `mkfifo`, `mknod(S_IFIFO)` and their `*at` forms make a node that stays (a file that says it is one), a FIFO of no size to `stat` and `readdir`; its ends are one pipe of the process's, opened as Linux's `fifo_open` opens them, read, written, polled and in epoll as a pipe (docs/ARCHITECTURE.md, "Named pipes (mkfifo)"). Realm makes one for each of its condition variables and its notifier, and every app on Realm (Friendly For Twitter, 0.1.0.825) ended at its first Realm on "Failed to create fifo" | **passes under qemu and on the PC's x64 build** (`mg_tests`' `t_fifo`, Realm's calls in its order and Linux's rules, 31 steps). Friendly For Twitter 4.7.0 under qemu makes its named pipes, opens its Realm (with its reader's view kept in step, `t_realm_view`) and shows its onboarding screen. **Not tried on a phone** |
| The network: TCP and UDP sockets, servers included, blocking and not; the app's own AF_UNIX sockets; names (`getaddrinfo`, `getnameinfo`, `gethostbyname`); the interfaces; poll, select and epoll over sockets with pipes, eventfds and files (docs/ARCHITECTURE.md, "The network") | **passes under qemu and on PC** over loopback (`core/tests/mg_net_tests.c`: 234 checks under qemu, 225 on the PC, which cannot run the test of signal 34 ending a blocked call), and from Java under qemu (the test app `data`: `InetAddress`, `HttpURLConnection` against a `ServerSocket` of the app's own, `DatagramSocket`, a `ServerSocket` closed under the thread in `accept`, a `java.nio` selector, `NetworkInterface`). The check a phone is to run (`megler_net_check`: a public name, `HEAD /generate_204` on its port 80, a server of its own on 127.0.0.1, UDP on 127.0.0.1) passes on both with the internet. **Passed on the HP Elite x3, 2026-10-16**: 16 native network checks, Java loopback TLS including rejection of an untrusted certificate, external HTTP/HTTPS, and HTTP/2 ALPN through the Android 10 public API. See [PHONE-NETWORK.md](PHONE-NETWORK.md) for the app failures and fixes. |
| Android 14's HttpEngine for a Java app (`android.net.http`, Megler's own engine in `megler.http`: `UrlRequest` over libcore's HttpURLConnection, `BidirectionalStream` -- gRPC's Cronet transport -- over an HTTP/2 client of its own on conscrypt's TLS with ALPN; docs/JAVA.md, "Android's HTTP engine"), which the Google Play Store takes on Android 14 when a server flag of its says so, and whose stub's null left its gRPC and its requests failing | **passes under qemu** (the data app's steps `http-engine*`: the builder, requests through redirects, uploads, failures and cancels, URLConnections, against an HTTP/1.1 server of its own; two bidirectional streams on one connection with trailers, flow control both ways past the windows, cancels, a server's reset and RFC 7541's examples, against an HTTP/2 server of its own over TLS) and **on PC** (the requests; there is no TLS there). **Not tried on a phone**: a Play Store whose log says "Device is eligible for platform Cronet" (a user's Lumia 950, 0.1.0.681) |
| Passkeys through Android 14's Credential Manager (`android.credentials`, `megler.Credentials`): a request with a passkey's option, and a request to make one, asked of the credential providers of Google Play services hosted in the app as Android's service asks them (their own binding, by the capabilities they declare: `PasswordAndPasskeyService`, `RemoteService`), one entry opened at once or a list over the app's activity, the entry's screen's answer the app's; a password alone "no credential" as before; the flag `no-credential-providers` (docs/JAVA.md, `android/credentials`) | **passes under qemu** with the data app's own providers in Play services' place (F9, "credential-providers"; the values through a Parcel, "credential-request-values"). **Not tried on a phone**: Google's sign-in in Play Store at "Use your passkey to confirm it's really you" (the log's `Credentials:` lines; a passkey on another device is Play services' own hybrid screen, a QR code and Bluetooth) |
| OpenGL ES from an app's Java: the 832 natives of `GLES10` to `GLES32` (793 generated, 39 by hand), EGL14 and EGL10 over `megler.EGLNative`, a `GLSurfaceView`'s renderer on a GL thread of the layer's own, the window composed in the core of the views over the frames read back (docs/ARCHITECTURE.md, "OpenGL ES from an app's Java") | **passes under qemu and on PC** on a stand-in for OpenGL ES that draws (`core/tests/mg_gl_tests.c`: 86 checks on libcore, 67 on the built-in java.lang; the test app `gl`: 49 checks under qemu -- a renderer's calls in Android's order, sixty frames a second at most, `RENDERMODE_WHEN_DIRTY`, `queueEvent`, a fixed size, pause and resume, EGL14 on a pbuffer, EGL10 and GL10 on a `SurfaceView`, and the picture). AIDA64 and Device Info read the GPU's strings and show them under qemu. A swap of a 720 x 1182 surface costs 1.45 ms on the PC with the stand-in's read-back (a copy of memory); ANGLE's waits for the GPU and **has not been measured: nothing of it has run on a phone** (the log's `java: OpenGL frames` line will say it there) |
| A `SurfaceView` drawn by an app's native code: `ANativeWindow_fromSurface` on its `Surface`, EGL window surfaces on that window from the app's own threads, composed under the views as those of EGL from Java are, and `ANativeWindow_lock`; a `SurfaceTexture`'s `Surface` likewise, its frames handed to the texture (docs/JAVA.md, "A SurfaceView drawn by native code") | **passes under qemu** (the test app `natives`, 31 checks, with the shell composing the window and with the core: the window's size and format, an EGL surface on it from a thread never attached to Java, its frames in the view's place the right way up, the surface resized by `setFixedSize` and by the geometry at the next swap, the window no longer valid and the swap refused after `surfaceDestroyed`, a new window when the surface comes back, a software buffer in RGB 565 scaled into its view; a `TextureView`'s texture drawn in software and with EGL). **Not tried on a phone**; Asphalt 9 is the app it was made for (its log: `java: ANativeWindow_fromSurface: a window of`, `egl: window surface ... on a view's window`, `java: OpenGL frames`) |
| A `SurfaceView`'s window drawn on Mesa by a render thread that makes its surface current once and swaps on and on (DAVA's, World of Tanks Blitz's): from its second swap the frames go to the shell from three pbuffers in turn, each swap making the next one current through the layer's own `eglMakeCurrent`, and the app's window surface stays the thread's current one (`ndk/mg_egl.c`, `stood_for`; docs/JAVA.md, "A SurfaceView drawn by native code"). Up to 0.1.0.841 the third swap and every one after were refused, `egl: eglSwapBuffers of a window surface on a view's window that is not current on this thread: EGL_BAD_SURFACE`: the game's screen froze on Mesa while it went on loading, and never on ANGLE | **passes under qemu, on PC and on the desktop's x64** (`mg_gl_tests.c` test_dava_window: DAVA's sequence from guest code, `guest/t_eglswap.c`, and from the tests' own code in MSVC's build, on a SurfaceView's window shown by a shell that takes the frames; the stand-in's surfaces shared as Mesa's are and as ANGLE's, the window made smaller halfway: 12 of 12 swaps through, the surface current after, the frames in order; without the change, Mesa's way had 2 of 12 through, the third refused with 0x300d, one frame shown). **Not yet seen on the phone** |
| Sound out of the phone (XAudio2) | **heard on the phone** with build 0.1.0.21, the Probe's tone and the demo's; XAudio2 played every frame it was given. With 0.1.0.19 nothing was heard and the log could not say why: the engine was built on the app's own thread then, and nothing was counted |
| A Java app's sound with Megler minimised, and the phone's media controls (lock screen, volume flyout) for its media session (docs/JAVA.md, "Sound in the background") | **passes under qemu** as far as the core (the data app's media session: its state and metadata told, the media keys to its callback). **Not yet heard on the phone** in the background |
| A media session's controllers in the app's own process: the session's token, a `MediaController` on it whose transport controls, commands and volume reach the session's callback and whose own callback hears the session's state, metadata, queue and events; `RemoteCallbackList` (docs/JAVA.md, "A media session's controllers") | **passes under qemu** (the data app: a session and two controllers, one from the token out of a parcel). **Not tried on a phone**: Deezer, whose play button goes this way, needs an account. Another app's session and `MediaBrowser` are not there |
| Protected media: there is no DRM scheme, and Megler says so -- `MediaDrm` and `MediaCrypto` support none and their constructors throw, no decoder is secure (docs/JAVA.md, "Protected media: there is no DRM") | **passes under qemu** (the data app: Widevine, PlayReady and ClearKey asked for). A stream that needs Widevine (HBO Max) **does not play**, and the app shows its own error for that, where its player failed on a null session four times over |
| Android's accent colours from the phone's accent, and its light or dark theme; Material You's system colours in HCT (docs/JAVA.md, "The phone's accent and theme") | **passes under qemu** (the data app: DeviceDefault's `colorAccent` and `system_accent1_600` from a cobalt accent) and **on PC** (the palettes against Material 3's baseline colours). **Not seen on a phone** in an app |
| APKs, .apks and .xapk opened in Megler from the phone's file manager; an Android app's install intent or `PackageInstaller` session handed to Megler's installer (docs/JAVA.md, "Installing, and the phone's other apps") | **passes under qemu** (the data app: an APK by `ACTION_VIEW`; a session of one file, handed over by its package's name, which the user says no to, and its `STATUS_FAILURE_ABORTED`; a session of a base and a split handed over as one `.apks` of both, and its `STATUS_SUCCESS` once the phone's apps have it); the shell's side is built. On the phone (0.1.0.457) Google Play's download reached Megler, but under a name Megler's link refused, and Google Play, told of success at once, reported a failed install; both are fixed since, **not yet tried again** |
| Jobs (`JobScheduler`): run once their minimum latency has passed, by their service's `onStartJob`, ended by `jobFinished` or the end of their work, again after a backoff or an interval (docs/JAVA.md, "Jobs") | **passes under qemu** (the data app: a job with extras and a latency, and one given work twice, which it takes in order). **Not yet seen on a phone** |
| An app's other processes (`android:process`: Play Store's `:download_service`) as class scopes of the app's own APK, each with its Application, its process's name and a pid of its own, ending alone when a thread of it throws to its end (docs/JAVA.md, "Jobs"; Fennec 161's GPU and content processes, issue #93); the app runs as the process of the activity it is started for (the Google app's `:googleapp`, Gemini's `:search`), and an activity of another process runs in that process's scope | **passes under qemu** (the data app: a service in `:elsewhere` with statics of its own and that name, reached through `transact`; the test app `procs`, from its launcher and started for its activity in `:far`; the Google app 17.6.63 and 17.76.20 past its start, and with Google's own Play services hosted its home screen; Gemini's own shell's link to it opens its Gemini screen). **Not yet seen on a phone**. Each process has its own list of security providers (`java.security.Security`), and the contexts made from its own are its: from the launcher (`:googleapp`), Gemini's request opens Gemini's screen in `:search`, whose Application installs its SslGuard (test app `procs`, the Google app under qemu); a process whose Application throws ends, as it crashes on Android, and the app goes on. Not done: providers of every process are made in the own one, receivers of other processes are not run, libcore's other process-wide state (security properties, `SSLContext`'s default) is one for all scopes, and an ended process is not made again until the app starts again |
| An app that restarts its own process, as Jake Wharton's ProcessPhoenix does (Viber, at every start of 0.1.0.758): its process ends with an activity still to come, or with one of another of its processes on the screen, and the app is started again for them, a new process, which runs as the first one's process and starts their intents whole in place of its launcher activity (`megler.Restarts`; the shell's `megler_restart_asked`: Windows' `RequestRestartAsync` on a PC, Megler's own package on Windows 10 Mobile, `megler:relaunch`, once the ending process has let go of its file; docs/JAVA.md, "Jobs") | **passes under qemu** (the test app `phoenix`, ProcessPhoenix 1.x's two steps, four runs over one data folder, 88 checks: the main process ends with its activity of `:phoenix` to come, the app runs as `:phoenix` with that activity's intent and extras, which starts the main activity and ends, the app runs as its main process with the intent it was given and ends with nothing to come, and a record two minutes old is not taken) and **on PC** (the shell's wait for the ending process, `mg_shell_tests`). **Not tried on a phone or a PC's package**: Viber, and the shell's restart of a package. Not done: ProcessPhoenix 2 and later, whose `:phoenix` kills the main process by its pid, which every process but an isolated one shares here |
| Methods an app hooks through Xposed's XposedBridge, as Aliucord's Aliuhook declares its natives (whose LSPlant needs ART): the runtime's own hooks, every call of a hooked method -- interpreted, compiled, through reflection or JNI -- going to the app's callback and a backup running the original; the library loaded without its `JNI_OnLoad` (docs/JAVA.md, "Methods an app hooks") | **passes under qemu and on PC** (`test_hooks` on libcore: instance, static and constructor hooks, a default and a native method, from bytecode, from loops compiled before the first hook and after it, through reflection and JNI, arguments and results changed, exceptions, unhooking, two threads, a hook only the runtime keeps across collections; under qemu a stand-in for libaliuhook.so loaded with none of its functions called). **Not tried on a phone**: Aliucord is the app it was made for |
| Launchers: the apps of Megler's library listed to a Java app (`PackageManager`, `LauncherApps`, icons) and started by it, through their own packages or Megler; every activity of theirs, with its label, icon and filters (`megler_apk_describe_activities`), for a shortcut maker | **passes under qemu** (the data app: one other app listed with its label and icon, and started by its launch intent; Nova Launcher 8.9.4 starts to its welcome screen at the phone's size). **On the phone** Nova ended at its start with package 373 (docs/JAVA.md, "Real apps"); fixed under qemu, not yet tried there again |
| The screen resized and turned (`megler_set_surface`, `megler_display_host`): a Java app's configuration change -- `onConfigurationChanged` for an activity whose `android:configChanges` takes it, a relaunch with its saved state (its views' too) and retained object for the others, none for a size that crosses no size its resources are made for -- its windows laid out at the new size, `Display.getRotation`, the activity's wish of orientation to the shell; a game's window made again at the new size; the player turning the phone as the app asks and resizing the surface with a PC's window (docs/JAVA.md, "The screen resized and turned") | **passes under qemu** (the test app `screen`, 63 checks: turned, narrowed within and across a size of its resources, an activity that takes the change, one relaunched as it comes back, the orientations asked for). **Not tried on a phone or a PC yet** |
| ANGLE: its DLLs, a display, a context | **works on the phone**: Direct3D 11 at feature level 11_1, EGL 1.5, OpenGL ES 3.0; 16384-pixel textures, DXT, depth textures, NPOT; no ETC1, no ASTC |
| ASTC textures, which every Android phone's OpenGL ES has and Direct3D and ANGLE have not: the app told GL_KHR_texture_compression_astc_ldr (`glGetString`, `glGetStringi`, the compressed formats' count and list), and its ASTC levels decoded on their way to ANGLE (`ndk/mg_astc.c`: the LDR profile, every footprint from 4x4 to 12x12, one to four partitions, two planes, void extents, sRGB) as DXT5, as BC1 where a 2D texture's first level is opaque throughout, as RGBA8 where its base level is not whole blocks of four, every block-compressed level decoded and packed a band of rows at a time, with no RGBA8 of the whole level (World of Tanks Blitz lost two of 1024x1024 on 0.1.0.844 as its addresses ran out; `mg_gltex_dec_packed`, `test_dec_packed`, `test_astc_banded`) (`ndk/mg_gltex.c`; flag `no-astc` tells and decodes nothing; flag `astc-decode` decodes it here even where the OpenGL has its own, Mesa's freedreno, to tell its own ASTC from the rest). World of Tanks Blitz from 11.20 publishes its downloadable content as ASTC packs alone: on a phone without ASTC its manifest (`s11.22.0.yaml`, one line, `astc: ...dvpm`) names no pack for it, and it said "Error reading the file. Error code: -1; HTTP status: 200" (a user's 0.1.0.825/826) | **passes under qemu and on PC** (`test_astc`: the unpacking of trits and quints, every range's unquantization, the specification's orders, blocks made by hand; `test_astc_uploads`: what the app is told, an upload as BC1, DXT5, sRGB DXT5 into storage, RGBA8, an OpenGL that has ASTC itself; `test_astc_textures`: through the functions a guest is given, on the stand-in for OpenGL ES, levels of seven footprints and kinds, a part of one, read back pixel for pixel), and World of Tanks Blitz 11.22.0's own textures (the 229 ASTC `.astc.pvr` in its APK: every footprint but 5x4, sRGB ones, about 630,000 blocks of every partition count, two planes, void extents) decode with no error block, to the pictures they are where looked at, a 1024x1024 level of 6x6 blocks in 23 ms on this PC; and the game itself under qemu on the stand-in (11.22.0.921, ETC1 named too: next row) finds its ASTC pack in the manifest, gets past its EULA, has its DLC manager ready with the server's footer, file table (54391 files) and meta saved in its packs folder, and comes to its new player's login screen. **Not tried on a phone**: the game itself, and how long its textures take to decode there |
| ETC1, which every Android graphics processor names in OpenGL ES 1 and 2 and ANGLE over Direct3D 11 does not always (a Lumia 930's ANGLE at 9_3, the ANGLE of a user's 0.1.0.826 log): the app told GL_OES_compressed_ETC1_RGB8_texture where the host names none (`glGetString`, `glGetStringi`, GL_ETC1_RGB8_OES among the compressed formats), and its uploads given as ETC's are (ANGLE's lossy decoding, halved) or else decoded here, as BC1, as RGBA8 where there is no DXT or the level is not whole blocks (`ndk/mg_gltex.c`). DAVA's engine takes its family of graphics processor from OpenGL ES 1's list in its splash view (PVRTC, S3TC, ATC, ETC1 or ETC2, by substrings); with none of them, on the tests' stand-in, World of Tanks Blitz ended right after its EULA, on its DLC manager's settings line (`current_device_gpu`: a family it has no name for) | **passes under qemu** (`mg_tests.c` test_etc1; `mg_gl_tests.c` test_etc1_textures: contexts of version 1 and 2, the pixels read back); **not tried on a phone or a PC yet** |
| OpenGL ES 3.2's functions under their own names in a context of 3.0 (ANGLE over Direct3D 11 makes none of 3.2): ANGLE has an entry point for each and refuses every call of it (GL_INVALID_OPERATION, "OpenGL ES 3.2 Required"), while the same function under its extension's name works; an app is given the extension's (`ndk/mg_egl.c`, `mg_egl_as_angle_has_it`: the base-vertex draws, KHR_debug's, the indexed blends and masks, copy image, the robustness reads, texture buffers, border-clamp parameters, and the rest that have one), not on Mesa, which takes both. World of Tanks Blitz's loader asks for 3.2's names alone and draws its landscape with glDrawElementsInstancedBaseVertex: on the HP Elite x3's ANGLE its patches were black, the background showing between them (0.1.0.836 to 840) | **passes on PC** (`mg_angle_windows.c` gl3_es32_names, this PC's ANGLE: the three base-vertex draws land through the core, ANGLE's own entry is refused); **not yet seen on the phone** |
| OpenGL ES 1 at Direct3D feature level 9_x (a Lumia 650's Adreno 304, most Lumias): ANGLE's fixed-function pipeline as ESSL 1.00 shaders written for each state (`angle/0004-gles1-feature-level-9.patch`, in Megler's own ANGLE: `tools/build-angle.py`), the core trying one draw before it makes the app's version-1 contexts, and making them of version 2 where ANGLE does not draw them (`ndk/mg_egl.c`, `es1_drawn_here`) | **passes on PC** with that ANGLE at feature level 9_3 and at the PC's own, 12_1 (`core/tests/mg_angle_windows.c`, `tools/build-tests.sh win`: Google Maps' ways of drawing with GL10 and every texture environment, combiner, light, fog, clip plane, point and line, thirty pictures checked and the same at both levels); gecko-w10m's ANGLE as it is fails the first draw at 9_3 and crashes at the second there too; **runs on a Lumia 650** (0.1.0.684): Transit's map draws, land, sea and borders, its names grey boxes, which were `Paint.getTextPath`'s (the row below) |
| What an app is told of the graphics processor: OpenGL ES's `GL_RENDERER` and `GL_VENDOR` as Android's driver names it -- "Adreno (TM) 530" by "Qualcomm" on the HP Elite x3, where ANGLE says "ANGLE (Qualcomm, Qualcomm Adreno 530 (0x46363432) Direct3D11 ...)" and Mesa "FD530" by "freedreno"; a Lumia 650's "Adreno (TM) 304", a Lumia 950 XL's 430, a Snapdragon X's "Adreno (TM) X1-85"; another vendor's adapter by Windows' name of it, by "Intel", "NVIDIA Corporation" or "AMD" -- to native code however it reaches `glGetString` and to Java's `GLES10`/`GLES20`; `EGL_VENDOR` "Android"; `GL_VERSION` and the shading language's version never changed; not to Chromium's code (the WebView's, Chrome's) nor the core's own drawing and logs; the flag `gpu-host-name` for the host's as before; `device-midrange-gpu` (the Adreno 506) is no more (`ndk/mg_gpuname.c`; docs/ARCHITECTURE.md, "What an app is told of the graphics processor") | **passes under qemu and on PC** (`test_gpu_names`: the names from ANGLE's, Mesa's and Windows' strings; `test_gpu_name_guest`: glGetString through a guest library's import, an app's told the Android name and ANGLE's versions, one named as the WebView's the host's strings; the GL tests' `test_gpu_name`: Java's GLES20, GLES10, the native function, EGL_VENDOR; on the PC's own ANGLE, an NVIDIA GeForce RTX 3090's, at its own feature level and at 9_3, an app told "NVIDIA GeForce RTX 3090" by "NVIDIA Corporation" and ANGLE's own GL_VERSION). **Not seen on a phone**: what World of Tanks Blitz, Asphalt 9 and Unity games choose when told "Adreno (TM) 530" |
| Text as outlines: `Paint.getTextPath` gives the glyphs' outlines where `drawText` would draw them (the shell's `text_path`: DirectWrite's `GetGlyphRunOutline` in `player/GfxHost.cpp`; `megler.Gfx.txPath`), the path holding them alone at each call. Google Maps' legacy renderer draws every name of its map so, stroked for a halo and filled; up to 0.1.0.684 the framework added the run's box to the path instead, and the names were grey boxes | **passes under qemu** with the stand-in's glyphs (`mg_gfx_natives_tests.c`, the data app's `text-path`) and **on PC** with the shell's (`mg_gfx_scenes.c`: the outlines filled cover what the glyphs drawn cover, five ways, and a halo; `mg_angle_windows.c`: names drawn so shown by OpenGL ES 1 at 9_3, texel for pixel); **not yet seen on a phone** |
| A window surface over the shell's texture, the copy to the swap chain, the picture on screen | **works on the phone**: the right way up, the right colours, 1280x720 scaled to a 2560x1440 screen, 59 frames a second paced by `Present(1)` |
| Touch | **works on the phone**: five fingers at once, about a hundred events a second for each |
| App shell (library, app page, player with swap chain and XAudio2 output, device checks, log) | **runs on the phone**: adding an app, its page, the player in landscape, the checks |
| A screen saver against AMOLED burn-in (`ui/ScreenSaver.cpp`, `shell/ScreenSaver.h`): while Megler keeps the display on, one of its own screens with no input for 2 minutes (Settings, Screen Saver: off, 1, 2, 5, 10) goes black but for Megler's mark, moved edge to edge by the compositor and recoloured at each bounce; the phone's bars hidden; any touch, key or Back takes it away; never over an app's own window; the flag `ui-saver` | **passes on PC** (mg_shell_tests: the delay, the clock, the path) and **seen on the phone** (HP Elite x3, 0.1.0.770 to 774: shown by the flag and by itself over the Library and over Update All, pictures by `ui-shot`, dismissed by `ui-back`). Its log's processor time on 774: the UI thread 8.5% of a core with the saver moving, 1.9% with it still (flag `saver-still`), 7.4-8.4% for the Library without it -- the compositor's motion of a XAML element's visual still costs the UI thread some 6.5% |
| Whether the device's TPM makes a key for the app and attests it, nobody asked (the Probe's `tpm:` and `tpm-winrt:` lines, `megler-probe.log`; `host/mg_tpm_probe.c`, `shell/TpmHello.cpp`): TPM Base Services' word on the TPM (version, interface, maker, firmware), the Platform Crypto Provider's endorsement keys (kind) and certificates (issuer and subject names, the chain here, nothing fetched), an attestation identity key made and its credential activated with an endorsement key, RSA 2048 and P-256 keys made, used and attested (`NCryptCreateClaim`), Windows' own AIK, every key deleted and looked for again; the system id's source (TPM, UEFI, registry; never the id), Windows Hello and `KeyCredentialManager`; the flag `probe-tpm-hello` makes a Windows Hello key with Windows Hello's dialog, shows Windows' attestation of it and deletes it. Nothing is sent anywhere; no serial number, public key or id is written | **runs on the PC** (Windows 11 26300, AMD firmware TPM 2.0, 6.33.0.6): as a desktop process everything but the activation (0x80280084, with the RSA and the ECC endorsement key alike -- go-attestation's issue 479 on STM and Nuvoton), the endorsement certificates' chains incomplete here (AMD's intermediate is not on the PC), each claim a 'KAST' statement signed by a key the claim carries, not the AIK given; in an app container (`host/mg_tpm_probe.c` in a program of its own, run in a container with Megler's capabilities) TBS still answers and RSA and P-256 keys are made, used and deleted, but the endorsement certificates are refused (0x80090010), the AIK and every claim are blocked by TBS (0x80280400) and Windows' AIK is not permitted: on desktop Windows an app's TPM keys are not attestable but through Windows Hello. The PC has no Windows Hello: `probe-tpm-hello` not tried. The win suite runs both halves (no key left, no dialog without the flag). **Not run on a phone** |
| Compatibility reports to the Megler project ([REPORTS.md](REPORTS.md), protocol v1 of megler-reports/inbox): Report How It Works on an app's page, Send the Log on an app's end after a fault, Send All Logs on the Log screen; a form (in Megler's eight languages, docs/I18N.md) with the facts (device, class T1-T4/A64, Windows, Megler, app, Graphics, flags, device key), a status, a comment, View What Will Be Sent (the public header, report.json and every scrubbed line) and Send, nothing sent without it; the logs scrubbed with the inbox's rules (`shell/ReportScrub.cpp`, std::regex with prefilters), report.json signed by a Windows Hello key Windows attests (opt-in) or carrying the hashed system id, zipped with the logs, AES-256-GCM and RSA-OAEP-SHA256 through CNG (`shell/ReportCrypto.cpp`), cut into 44000-byte parts, only a routing header public; a queue in LocalState that waits out no network and GitHub's rate limits, finds what a lost answer made, and sends a report afresh under a new report_id where the inbox's 15 minutes passed (`shell/ReportQueue.cpp`); the bot's token and the key from the build (`tools/report-config.py`), never the repository; Settings: On/Off, Windows Hello, the queue | **passes on PC** (`tools/report-test.sh`, mg_report_tests): every scrub case, the prefilters equal to every rule on every line on three of a Lumia 930's logs and the worker's own scrubber equal to Megler's on them; the worker's log checks, asked before Send, giving its own verdicts on 33 logs of 758's users; NIST's and the inbox's AES-GCM answers, the inbox's two sample reports read and opened, their report.json, signed bytes, signature and blob met; a report sealed under the TEST key opened by Python's cryptography and by the worker's own code; reports made from the inbox's sample log **accepted** (signed, attested) and **quarantined** (no key) by `python -m worker check`; the queue against a GitHub of the tests' own (lost answers, 5xx, 429, 403 limits, deleted issues, expired parts, Windows Hello's Send Again). Sealed with the inbox's TEST key until the owner makes the project's; no token in any build yet; the screens, Windows Hello and the sending itself **not run on a phone** |
| Megler's own screens in eight languages, English, Russian, German, Spanish, Portuguese (Brazil), French, Vietnamese, Chinese (Simplified) ([I18N.md](I18N.md)): about 1000 texts in `app/Megler/strings/<language>.json`, compiled in (`tools/strings-gen.py`, `shell/Text.h`), with Russian's three plural forms; Windows' first language Megler has, else English, or Settings › Language (from the next start); the log stays English; rows of buttons that go on to a next line, tab names that shrink, a dialog's buttons stacked where the words are long | **passes on PC** (`tools/report-test.sh`, testText: every file has every key and no other, English's placeholders, its plural forms; ru-RU, pt, zh-Hans-CN, zh-TW picked right); every screen file compiles for x64. **Not seen on a phone**: wording and clipping in Russian and German on a 4.5-6" screen are for the owner to look at |
| Package | **installs and starts on the phone**: `Megler.exe` imports only api-sets of 1703 and `bcrypt.dll`; ANGLE with its runtime and forwarders staged by gecko-w10m's own scripts |

208 checks under qemu and on the phone (build 0.1.0.28), none failing.

## What the phone taught

- When a vectored exception handler changes `Pc`, the thread's state on resume is
  taken from **bit 0 of `Pc`**, not from the T bit in `Cpsr`. Resuming Thumb code at
  an even address runs it as ARM code. (Linux wants the opposite: an even `pc` and
  the T bit.) `mg_fault_resume_at` is the one place that knows; both crashes of
  the first build on a phone were this.
- The `Pc` an exception reports for Thumb code has bit 0 set as well
  (`0x05420091`, `Cpsr` `0x80000030`).
- `TPIDRURO` holds the processor's number and `TPIDRURW` the TEB.
- `LoadPackagedLibrary` takes ANGLE's DLLs with no forwarders for
  `kernel32.dll`/`ole32.dll`.
- Touches come from another thread on another core, and a race that qemu never
  showed was hit within seconds: the input queue counted an event in its
  descriptor after queueing it, an app thread already taking events took it in
  between, and the descriptor stayed readable with nothing behind it. The demo,
  which polls without waiting like any game, then went round its event loop for
  ever: no frames, one core burning, touches still answered. The queue and its
  descriptor now change under one lock, moves that have not been taken are brought
  up to date instead of piling up, and a test with two threads (`input queue`)
  fails on the old code on this PC.
- A sleep of one millisecond took sixteen: Windows ends a wait on the next tick of
  its timer, 15.6 ms apart unless a process asks for finer, and Android code sleeps
  a millisecond at a time everywhere. `NtSetTimerResolution` (what winmm's
  `timeBeginPeriod` calls; winmm is not there for an app, ntdll is) is asked for
  1 ms at the first sleep, and the phone grants it.
- ANGLE does not list ETC1 there, the format most older Android games ship their
  textures in, so it would refuse them. Nothing is done about it yet. OpenGL ES 3.0
  requires ETC2, of which ETC1 is a subset, so handing ETC1 data to an ES 3 context
  as ETC2 is the first thing to try.

## Not known until it runs on a phone

The demo (`core/tests/guest/t_demo.c`, in the package as **Add the Demo** on an
empty library) is made to answer these by eye and ear, and logs what it was given.
What it has answered is in the table above. What is left:

1. That the picture keeps its 59 frames a second with fingers on the screen, now
   that the input queue is fixed (0.1.0.22; shown by the test, not yet on the phone).
2. Whether a touch lands exactly under the finger (nothing said it does not).
3. Any real app. Everything seen so far is this project's own test code.

## Unity

The native-only JNI bridge implements `System.load` and `System.loadLibrary` using the shared native
library loader, including `JNI_OnLoad` and its `JavaVM`. Concurrent loads wait
for initialization, and a failed `JNI_OnLoad` is reported as an error. This
addresses a possible cause of Crossy Road's Firebase crash; it has not yet
been verified in the game on a device.

For the Aurora port, the JNI loading changes follow upstream commits `adf5eb42`
and `d36ca977`; the synthetic Unity driver fixture follows `fafba788` and
`bbccf12d`. Its Linux x86_64 host run passes in both landscape and portrait,
but uses a stand-in engine and EGL, not a Unity build.

An open test candidate is the MIT-licensed
[Chrome-Dino-Android](https://github.com/leander-dsouza/Chrome-Dino-Android)
APK in its `Build` folder (SHA-256
`0e078934a8e32207e767b8912ef33bccaf4304130e7f7bcd57d770cd2aa80a9c`):
its manifest specifies `UnityPlayerActivity` and landscape; it includes
arm64-v8a `libmain.so`, `libunity.so` and `libil2cpp.so`. Static symbol
comparison identified `tcflush`, now exported with the same no-terminal
behavior as the other terminal functions, and `eglGetCurrentContext`, resolved
through the EGL provider rather than the static symbol tables. An ARM64 probe
built with the Aurora SDK cross-compiler and run under QEMU 10.2.3 loads and
initializes all three libraries with zero unresolved ELF imports when given
the test EGL provider. The real Unity 2019.4.4f1 build reaches `JNI_OnLoad`,
`NativeLoader.load`, `initJni`, surface setup, resume and focus, loads IL2CPP,
and makes an EGL context. It then faults on the test provider's missing
`glBlendFuncSeparate`: Unity resolves the name at `0xa54bf0` through
`dlsym(libGLESv2.so, ...)`, stores its result at table offset 40
(`libunity.so+0x30ce7c`), and calls that slot at `+0x32b190`. No game frame was
produced; the stand-in's successful shader replies are not evidence of
rendering. The SDK's real ARM64 Mesa EGL was also tried under QEMU with a
surfaceless display, but `eglInitialize` fails with `EGL_NOT_INITIALIZED`
because `swrast_dri.so` is absent. This is not an Aurora device compatibility
result: the actual EGL/GLES provider and gameplay still need verification.
Unity's soft keyboard remains unimplemented; GameActivity is deferred.

Begun, on a real game: an unofficial Android build of Hollow Knight (Unity 2020.2,
IL2CPP, with armeabi-v7a libraries). Under qemu, with the stand-in for OpenGL ES:

- `libmain.so`, `libunity.so` (17 MB) and `libil2cpp.so` (30 MB, a fifth of its
  functions in ARM mode) load with every import provided, and their constructors run;
- the driver (`core/src/drivers/mg_unity.c`) does what `UnityPlayer` does: the
  loader's `JNI_OnLoad`, `NativeLoader.load`, `initJni`, the surface, resume, focus,
  and `nativeRender` in a loop;
- IL2CPP starts, and its garbage collector stops and restarts the world. That needed
  signals between threads (`pthread_kill`, `sigsuspend`), which are new: a thread is
  interrupted in the middle of guest code, or woken where it waits. The test
  `t_signals` stops three threads twenty times, in Thumb and in ARM code;
- the engine reaches its graphics set-up and, finding the stand-in, says "Your
  device does not match the hardware requirements". That is as far as qemu goes.

On the phone, the signals work (build 0.1.0.28): `t_signals` passes there in Thumb
and in ARM code. A thread in the middle of guest code is stopped with
`SuspendThread`, sent to a function of this layer with `SetThreadContext`, and put
back exactly where it was through the vectored handler; a thread that waits or
sleeps is woken instead. (The first build to try it hung: a thread's handle was
closed as soon as the thread was made, since nothing joins a guest thread through
it, so there was nothing to stop it by. Each thread now keeps a handle of its own
for as long as it runs.)

**Hollow Knight is played on the phone** (build 0.1.0.68, 2026-10-13): the engine
and IL2CPP start, ANGLE takes the game's graphics (an ES 3 context, a 565
configuration turned into an 8888 one, no complaint about the hardware), the game
loads for forty seconds, and from its menus on it answers the finger: language,
main menu at 58 frames a second, options, save slots, a new game, its opening
verses, and then King's Pass itself, with the port's on-screen stick and buttons,
two fingers at once, the knight walking and striking, geo counted. The pictures
are right (seen in screenshots the shell takes: below). About 1100 MB in use,
690 MB of addresses free. **Sound** and the two **opening films** came with build
0.1.0.80 (both below), and the phone's owner has since heard and watched them
(builds 0.1.0.90 to 0.1.0.103): the sound is right, the films fill the screen
(they look coarse because the port's own files are 360x202 at 64 kbit/s), and a
film skipped with a tap goes on to the game since 0.1.0.98 (what it took is
under "Films" below). What it took, beyond what qemu had shown:

- Touches as the engine wants them: it does not read an event inside
  `nativeInjectEvent`, it asks for a copy (`MotionEvent.obtain(event)`) and reads
  that later. Every event is an object with its own contents now, from a ring.
  (With one object refilled for each call and no `obtain`, the first build that
  drew the menu ignored every tap.)
- Settings that are kept: `SharedPreferences` (Unity's PlayerPrefs) are files of
  the app's now (`mg_jni_prefs.c`), read back through `getAll()` as Unity does
  when it starts. Without them the game could not be begun at all: a new game's
  first time goes by way of a page of picture settings (the game's port has its
  "Select Graphics Tier" there, whose Back leads to the options, not on) and then
  one of brightness, each remembered as done, and a game that forgets asks for the
  first one for ever. With them the second try brings the brightness page, and
  its Done starts the game.
- `new String(bytes)`: native code makes its Java strings this way when it does
  not trust `NewStringUTF` with its text, Unity for every PlayerPrefs key and
  value. A `java.lang.String` constructor that did nothing left them all empty:
  one value under the key "", and a saved language read back as "".
- A thread's stack made whole before Android code runs on it (below).
- Unity's frame pacing: message loops and Java proxies (below).
- **Room.** A 32-bit process has 2 GB of addresses here, whatever the phone's
  memory (on Android the same 32-bit game has about 4 GB), and three things were
  eating them:
  - `munmap` gave no addresses back when a block was unmapped in two pieces,
    which is how Unity's allocator frees every large block (it maps a little more
    than it wants and unmaps the end first). Half a minute in, 755 MB of addresses
    were reserved and unusable. A region now knows which of its pages the app
    still has and goes when the last one does (`mg_libc_mem.c`; the test
    `t_map_pieces` maps and unmaps 4 GB that way).
  - The APK, 462 MB, was mapped whole. It is read where needed now (`mg_zip.c`).
  - The game's textures reach OpenGL as plain RGBA8: Unity decodes them itself
    from a format this OpenGL does not offer (almost certainly ASTC; ANGLE over
    Direct3D 11 has none), a few bits a pixel in the APK and thirty-two here, 930 MB
    of them by the time the game is up. `mg_gltex.c` counts what is asked for and,
    once an app has asked for 160 MB, keeps large RGBA8 textures that are only ever
    filled and sampled as DXT5, compressing the pixels as they are uploaded: 661 MB
    became 165. It costs some of the picture and nothing has judged how much.
    Flags `plain-textures` and `pack-textures` turn it off and on from the start.
    And while the process has less than 768 MB of addresses free, a texture of
    1024x1024 or more is packed whatever was asked for before, glTexImage2D's too:
    BC1 when its first level is opaque, else DXT5, its mipmaps made here (Yandex
    Maps' panorama of 2048x2048 textures ended in GL_OUT_OF_MEMORY, packages
    540 and 543).
  - (Asphalt 9, package 278.) A game made for OpenGL ES 3 ships ETC2, which
    Direct3D does not have: ANGLE decodes it to RGBA8 and keeps it so, 112 MB
    of ETC2 came to 507 MB, and the addresses ran out in the first race (231 MB
    left, the largest piece 17 MB; Direct3D's driver threw, and the game wrote
    through the null it got). ETC textures now reach ANGLE in a format Direct3D
    has, of the same size (`mg_gltex.c`): the RGB ones as ANGLE's own
    `GL_ANGLE_lossy_etc_decode` formats, which ANGLE turns into BC1 as it loads
    them; RGBA8 ETC2 EAC, which that extension does not offer over Direct3D, as
    DXT5, each block decoded here and packed again (the decoder is checked
    against ANGLE's own over 65536 blocks). A texture whose base level is not
    whole blocks stays as the app gave it. Flag `etc-by-angle` gives every ETC
    texture to ANGLE as the app gave it. On Mesa's freedreno, whose Adreno
    samples ETC itself as a phone's driver does, ETC goes as the app gave it
    (Subway Surfers' RGBA8 ETC2 EAC levels were packed again as DXT5 for
    nothing, 0.1.0.887); only the halving below is done there too.
  - (Asphalt 9, package 281, with `trace-cpu`'s memory figures.) At the same
    size it still ran out in its first race: 1238 MB of 2048 in use, 254 MB of
    textures held, 507 MB of graphics memory, and 442 MB of addresses free in
    pieces of 31 MB at most; Direct3D could not make a texture (the road and
    buildings untextured) and then a vertex buffer's mapping, whose null the
    game wrote through. ANGLE over Direct3D 11 keeps a staging copy of a buffer
    to map or update it and of a compressed texture until it is first drawn,
    all in the same addresses. So an ETC texture of 1024 pixels a side or more
    at its base now goes at half its size, a quarter of the memory: each level
    decoded, each 2x2 averaged, packed as BC1 or DXT5, its level numbers kept
    (`mg_gltex.c`; flag `full-textures` keeps them whole). The RGB decoders are
    checked against ANGLE's own as the RGBA one is.

Unity's frame pacing is `core/src/jni/mg_jni_loop.c`: Android's `Looper`,
`Handler`, `HandlerThread`, `Message` and `Choreographer`, the boxed numbers, and
the Java proxies native code implements interfaces with (`JNIBridge`: calling one
is calling the library's own `JNIBridge.invoke` with a `java.lang.reflect.Method`
and the arguments boxed). Each loop is a thread; a Runnable or a Handler that is
one of the app's own Java classes is noted and dropped, since no Java runs.

**Where UnityPlayer's constructor runs, and with what.** On Android it runs on
the main ("UI") thread: `NativeLoader.load` loads `libunity.so` and runs its
`JNI_OnLoad` there, and the engine takes that thread's native looper
(`ALooper_forThread`) to run its jobs for the UI thread through; then
`initJni` hands it the player and the Context it asks Java through from then
on. The driver did all of it on the engine's own thread, which had no looper
("E/Unity: Couldn't retrieve native ALooper for UI thread"), and called
`initJni` only by the two signatures it had seen, `(Context)` up to 2022 and
`(Context, int)` in Unity 6.0, on `UnityPlayer` alone for the first. WOW
(`com.kzapp.wowua`, Unity 6: it asks `shouldSetGameState`, Android 13's game
state hints) registered it otherwise, and it was never called ("the engine has
no ...initJni"): the engine went on with neither, called the player's
`executeMainThreadJobs`, `initializeGoogleAr` and `shouldSetGameState` on null
(the log names the class of null: "java/lang/Object.initializeGoogleAr()Z is
not implemented"), and set up its crash handler -- the 128 KB alternate signal
stack it maps with `MAP_STACK | MAP_GROWSDOWN` is the trace's last line, as in
Unity 2019's `libunity.so` -- where it ended in `strlen(NULL)` called straight
from `libunity.so`, no Java called and no file opened in between: most likely
a string the handler keeps for its reports that `initJni` would have given it
(the game's `libunity.so` was not at hand to say which). Now the constructor's
part runs on the main
looper's thread (`jni/mg_jni_loop.c`), whose threads say they are Java
loopers (`mg_looper_java_thread`: a native looper for the asking) and run
what native code watches on them between their events, every 8 ms at most
while they have one; the engine's own thread has a native looper too, polled
before each frame, as UnityPlayer's main thread has a `Looper`. `initJni` is
called as the engine registered it, on whichever of the three classes,
whatever its parameters: the Context for a Context or an activity, the player
for a view, 0 for a number, null for the rest; where it registered none, the
log lists the natives it did register on each class. The player is an object
of the class the engine's natives are on (Unity 6's
`UnityPlayerForActivityOrService`, which extends `UnityPlayer`). The flag
`unity-load-here` loads the engine on its own thread as before. And
`getauxval(AT_EXECFN)` -- the path a process was started from, which every
Linux process has (an app's is its zygote's, `/system/bin/app_process32`),
and code takes for a process's name in a crash report -- was zero; it is
that path now, as `realpath("/proc/self/exe")` is (it was not found), and
`getauxval` says ENOENT, as bionic does, for what the vector has not.

**Libraries loaded the way Java loads them.** A game's C# code (and its plugins'
Java, here played in C) loads native libraries through JNI with
`System.load(path)` and `System.loadLibrary(name)`, so that their `JNI_OnLoad`
runs: Firebase's C++ SDK has its C# side find `libFirebaseCppApp-<version>.so`
with UnityPlayer's `ClassLoader.findLibrary`, `System.load` it, and only then
open it by `dlopen` (IL2CPP's P/Invoke) and call it; its `JNI_OnLoad` keeps the
JavaVM that everything of Firebase's asks Java through. `System.load` was not
there and `loadLibrary` did nothing, and Temple Run 2 (a user's log, 0.1.0.678,
Unity 2019.2, Firebase 7.0.2) ended at its start in Firebase's
`GetThreadsafeJNIEnv`, reading the JavaVM no `JNI_OnLoad` had kept: null. Both
now do what Android's `Runtime` does for a class of the app's
(`jni/mg_jni_android.c`): the library loaded by the Java driver's rules for
`Runtime.nativeLoad` (`mg_dvm_load_app_library`, `dvm/mg_dvm_jvm.c`: the app's
library folder, a file of the app's own, a path it gives), its `JNI_OnLoad`
run once with the driver's JavaVM and the version it returns checked, and an
`UnsatisfiedLinkError` in Android's words for a library the app does not have,
a path that is not absolute, `JNI_ERR` or a bad version; `UnityPlayer.loadLibrary`
answers false where that throws, as its Java does. UnityPlayer's constructor
also leaves the activity in its static `currentActivity`, where plugins look for
it, and Firebase's C++ App (`UnityGetActivity`) before anything else. **Passes
under qemu** (arm and arm64) **and on desktop x64**: the Unity test game (`mg_tests --unity`,
`core/tests/guest/t_unity.c`), a loader, an engine and a library that keeps its
JavaVM as Firebase's does, through `megler_run` and the Unity driver, 24 checks
(of the 23 before `currentActivity`'s, 10 failed without `System.load`'s
change). **Not tried on a phone.**

What Firebase does next needs its Java, which the Unity driver does not run.
Temple Run 2 1.99.0 (Unity 2020.3, Firebase 9.1.0; its base and
`config.armeabi_v7a`) runs under qemu with the stand-in for OpenGL ES that
draws, complete (`mg_tests --run <base.apk> <data> <ms> complete`, the splits in
`<base.apk>.splits`; with the recorder Unity says the device "does not match the
hardware requirements"): the engine and IL2CPP start, the first scene loads
(107 textures, 195 MB), `libFirebaseCppApp-9_1_0.so` is loaded by `System.load`
and its `JNI_OnLoad` runs, and Firebase's App asks Firebase's own Java for its
options (`FirebaseOptions.fromResource`, in the app's DEX), is told null -- what
Android answers where an app's resources have no Firebase options -- and says
"Failed to read Firebase options from the app's resources". Nothing is faked:
App creation fails, and Firebase's C# throws `InitializationException`
("Firebase app creation failed") from `FirebaseAnalytics`'s type initializer
into the game's own `TRWorldInfo.Awake`, which does not catch it. The game goes
on drawing (47,000 frames in 30 s on the stand-in) but loads nothing more: the
textures stay at 107. A game whose code assumes Firebase starts, as this one
does, gets no further in the Unity driver; Firebase's Java (FirebaseApp, its
options, its components) runs only where the app's Java does, in the Java
driver.

**So a Unity game that carries Firebase's C++ SDK runs in the Java driver**
(`apk/mg_apk.c`): one with `libunity.so` and `libFirebaseCppApp-<version>.so`,
`classes.dex` and an activity of its own is the engine `java`, its page says
why ("A Unity game with Firebase: it runs as a Java app..."), and the log says so
as the APK is read (and so is one whose launcher is an activity of its own,
below); every other Unity game keeps the Unity driver. There the
game's own UnityPlayer (and Imangi's activity on top of it) starts the engine as
on Android, and Firebase's Java starts with it. Temple Run 2 1.99.0 so under
qemu (`mg_tests --java app`, its splits in `MG_JAVA_SPLITS`): "FirebaseApp
initialization successful", the C++ side's "analytics API Initialized", the
game's store initialized, its profile looked for (none on a first start),
Adjust's SDK started, and Remote Config asked for what the title screen, the
welcome screen, the store's items and the tutorial show -- the game going on to
them -- for the three minutes it was run, at 11 to 30 frames a second on the
stand-in; Google Play services' measurement unreachable (API_UNAVAILABLE), as
on a phone without them. The stand-in draws nothing to look at, so whether its
menu shows is for a phone to say. On the way it had met a gap of the
framework's: Unity's `ReflectionHelper.getMethodID` lists a class's methods
(`getDeclaredMethods`), one of them returning `android.app.IActivityManager`,
which Megler's framework had only as a compile-time declaration
(`NoClassDefFoundError`, caught by the game's promotions, each time); it is an
interface with no method there now, as the platform's other hidden ones are
(`core/framework-overlay/android/app/IActivityManager.java`; the data app's step
`hidden-interface-types`). The bundle tests check the choice: the natives app
with Unity's and Firebase's libraries is `java`, with Unity's alone (its
activity `.Main` is its own) `java` too, and `unity` with the flag
`unity-driver`.

**Unity 6 on the Lumia 950 XL: Muv-Luv Girls Garden X** (com.erolabs.kms.muvluvgg
1.0.75, Unity 6000.0.59f2, il2cpp, arm64-v8a only; 0.1.0.826 ARM64, W10M
15254) ended in the Unity driver right after it read the audio properties:
`access violation at libunity.so+0xc2a2b0, address 0x2980000003d`. The
engine's FMOD had used x18 as a register of its own -- libunity.so writes it in
2485 instructions, in its PhysX, Enlighten, NvCloth and FMOD -- and the next
function with an array on its stack read its stack guard through the patched
`ldr x26, [x18, #0x14b0]`; 15254's kernel never keeps a user's x18 (it puts
the TEB back at every return to user mode) but keeps TPIDR_EL0 with each
thread, so the guest's thread pointer is TPIDR_EL0's now, as on Android
(docs/DESKTOP.md, "The guest's thread pointer in TPIDR_EL0, and code that uses
x18", which also says what is left of x18). The game's launcher is its own
`com.kms.muvluv.UnityPlayerActivityOverride`, on Unity's activity: it signs in
with Google (androidx.credentials), asks for a review and answers the C#
through UnitySendMessage, and the C# names Erolabs' SDK (its login page, a
WebView over the game), Adjust and Google Play Billing -- Java the Unity driver
does not run, where each call was "not implemented (returns zero)". **So a
Unity game whose launcher is an activity of its own runs in the Java driver**
(`apk/mg_apk.c`; the flag `unity-driver` keeps it in the Unity driver), as one
with Firebase does. Unity 6's gaps the log showed were filled on the way, for
the Unity driver's other games and both drivers: the activity's
`getWindowManager()` (it was answered as `getSystemService` with no name, a
service of no kind whose `getDefaultDisplay()` was null), `PREVIEW_SDK_INT`
(0), `HFPStatus.clearHFPStat`; AChoreographer as Android 9 has it, by which
Swappy paces the frames (getInstance, postFrameCallback and
postFrameCallbackDelayed; the refresh rate's callbacks and ATrace_setCounter
are later Androids', and not there, as on a phone of Android 9); and EGL's
error is the app's last call's ("[EGL] eglGetConfigAttrib(): EGL_BAD_MATCH"
was the refused OpenGL ES 3.2 context's, read after a call that succeeded).
Under qemu-aarch64 (`mg_tests --java app` with `MG_JAVA_GL=complete3`, and
`mg_tests --run <apk> <data> <ms> complete3` with the flag `unity-driver`) the
game first stopped at Unity's own check, "Your device does not match the
hardware requirements of this application", in both drivers: the stand-in for
OpenGL ES was a driver of 2.0 alone in its complete mode, and Unity 6 wants
3.0; its complete mode of 3.0 (3.0's limits, buffers mapped to memory of
their own, fences signalled) gets it past. Then, in the Java driver, the
game's activity (it asks Unity for Vulkan on a "Google Pixel", has none here,
and goes on with OpenGL ES), IL2CPP, a context of 3.0 after 3.2 and 3.1
refused, Swappy on AChoreographer, FMOD's output on AAudio started -- the
place the 950 XL ended at -- Erolabs' SDK (its deep links) and the game's own
start ("Platform selected: Erolabs"), its menu's header ticking, 59 frames a
second on the stand-in for the five minutes it was run; the Unity driver as
far, with more of Unity 6's Java answered zero (FmodAndroidAudioManager,
startOrientationListener, Configuration.getLocales, ReflectionHelper's
fields). What the stand-in cannot say ends Unity's render pipeline's set-up
in both: "R16G16B16A16_SFloat is not supported on this platform" (a render
target of half floats, which ANGLE over Direct3D 11 has), and the game's
localization table is not found after it. Not run on a phone.

**x18 made virtual** (docs/DESKTOP.md, "A virtual x18"): what was left of
x18 -- FMOD's own value replaced by the TEB at any interrupt, and a call into
the core or Windows, or an exception, made with it -- is mended without the
kernel: as libunity.so is loaded, every one of the 5492 instructions that
name x18 (2486 write it) becomes a branch to a piece of island that works on a
word of the guest's thread block through TPIDR_EL0, so the real x18 is the TEB
throughout. Under qemu-aarch64 with x18 given junk behind the code's back at a
timer's signal every 200 us of the process's time (`MG_TESTS_X18_CLOBBER`, as
Windows' interrupts put the TEB there), the game got as far as untouched in
five minutes -- Erolabs' SDK, "Platform selected: Erolabs", FMOD's AAudio
output, 61 frames a second, the stand-in's R16G16B16A16_SFloat -- and the
process took 1.240 cores at the menu against 1.243 untouched. The flag
`no-virtual-x18` leaves such libraries as they were. Not run on a phone.

**Ark ReCode** (com.nerversoft.ark.recode 5.0.0.116271, Unity 2022.3.62f2,
il2cpp, armeabi-v7a; its launcher Unity's own `UnityPlayerActivity`) stood on
"Starting Ark ReCode…" on the HP Elite x3 with 0.1.0.844, in the Unity driver: one
thread at a core, in Windows' kernel for 96 s, then in Megler's code, no picture.
Its `libil2cpp.so` is packed -- its init function a packer's stub (Bangcle's
mark), in a segment of its own past the data, which inflates 5 MB of code and
XORs 46 MB in place between an mprotect of 63 MB read-write-execute and one back
-- and Megler did three things wrong with it (docs/ARCHITECTURE.md, "A library
that unpacks its code in place"): it patched two of the packed bytes as system
calls, which garbled what was unpacked; on Windows it refused the first mprotect
whole (its range runs from the text's view into the image's own memory) and the
stub then wrote 51 MB a page and a fault at a time, each fault's VirtualQuery
walking the rest of the view (the 96 s); and it looked the library's symbols up
for each of the 25 million halfwords that changed (minutes). All three are mended;
under qemu the stub unpacks in 0.12 s, IL2CPP's JNI_OnLoad runs and Unity starts.
It then reads its IL2CPP metadata, `global-metadata.dat`, which the game ships
enciphered, takes its sizes from the enciphered bytes and ends asking for 3.4 GB
("Could not allocate memory", then an access violation in libunity.so): nothing
of the Unity driver's deciphers it. The game's protection is AppGuard: its
Application (`com.AppGuard.AppGuard.ENILG`) is the APK's, its classes.dex holds
AppGuard's five classes and androidx's and, past the end of its data (the
header's file_size counts it), the rest -- Unity's player, Erolabs' SDK,
UniWebView, Google Play Billing -- which ENILG and its `libAppGuard.so` load as
the app starts, on Android before any activity. The Unity driver runs no Java,
so none of it. **So a Unity game whose own Application makes the rest of its
Java -- none of its DEX files names even its launcher activity within its data --
runs in the Java driver** (`apk/mg_apk.c`, the flag `unity-driver` keeps the
Unity driver), and **the flag `java-driver` runs any app with bytecode and an
activity in the Java driver**, whatever its engine. Under qemu (`mg_tests --java
app`, no flag) the Java driver makes ENILG; its `libAppGuard.so`, packed the same
way, unpacks as on Android, and its stub never asks for its code back as
read-execute, so each page is walked as it first runs (seven system calls by svc
of its own made traps there: getpid, readlink of `/proc/<pid>/fd/...`). It says
that it found no ART it knows ("[init_art_sdk] art sdk version is : 0"), reads
`/system/lib/libc.so` and `/proc/self/maps`, asks for the page of JNIEnv's
`FatalError` -- Megler's own code (`j_FatalError`), where on a phone it is ART's
`libart.so` -- writable and executable (refused, as host memory is), and wrote
its inline hook into it anyway: an access violation in `libAppGuard.so`. **So
the JNIEnv and JavaVM functions are code an app may hook, as ART's are**
(docs/ARCHITECTURE.md, "JNI functions an app may hook"): a stub for each slot in
memory of the app's, listed as `libart.so`'s code, in front of the core's
function. AppGuard then gets its window (16 KB from the 16 KB boundary below the
function), hooks `FatalError`, reads `/proc/self/cmdline`, looks for its oat
file, writes its `.cache/classes.dve` (24 bytes of it) and reads its APK; after
reading `/proc/<pid>/maps` and `/system/lib/libc.so` it looked in libc.so's
`.symtab` for `___close`, which Megler's did not have, ran on past the table and
called `strcmp` with a pointer made of the strings' bytes (0xbaabe189). **So
libc.so has `___close` and `__openat` where Android 9's has them** (docs/
ARCHITECTURE.md, "The system's libc.so"), and AppGuard finds and hooks both; **and
the app's opens and closes go through them by bionic 9's call graph** (`open` and
its kin, `close`, and inside the C library `fopen`, `fclose`, `mkstemp`,
`gzopen`), so its hooks see every one, as on Android (the flag
`trace-files-libAppGuard` says them from its hook, `libAppGuard.so+0x385fd`). It
then writes `.edata`, looks for BlackDex's files, starts five threads of its own
(one reads `/proc/<pid>/maps` over and over), and its main thread reads through a
null pointer (address 4, at `libAppGuard.so+0x2c23a`): it walks the app's class
loader's `dexElements` to the one whose `path` ends with `base.apk`, takes its
`DexFile`'s `mCookie` -- on Android 6 and later an array of native pointers,
`[1]` the first `art::DexFile` -- and reads that object's `begin_`, where ART has
the DEX's bytes in memory. **So the cookie is ART 9's, its `art::DexFile`
objects of the DEX files' own bytes** (docs/ARCHITECTURE.md, "ART's own objects
an app reads"), **`/system/bin/linker` is a file and a line of maps with its own
functions in its `.symtab`** ("The system's linker"), and `/proc/self/task` and
`/proc/self/fd` list the process's threads and descriptors. AppGuard then reads
the DEX at `begin_` (its trailer and payload), finds the linker's `do_dlopen`
and the rest and hooks them, writes its own code (under qemu, after a write the
host took for a read was told as one: docs/ARCHITECTURE.md), and looks up ART's
and the framework's C++ internals: `dlsym(RTLD_DEFAULT, ...)` first, then the
library maps names, taken for an ELF in memory from its first line -- program
headers, dynamic section, `.dynsym`, `.dynstr` --, each symbol's name read with
`process_vm_readv` on its own process, by number, calling `abort()` where one it
needs is missing (`libAppGuard.so+0x2f222`). Megler did not answer that call, so
every such lookup failed; and its `libart.so` in maps was the JNI functions'
stubs, no ELF. **So `process_vm_readv` is answered by number, and
`/system/lib/libart.so` is a real library** (docs/ARCHITECTURE.md, "The system's
libart.so"): the JNI functions' stubs and tables, `art::DexFileLoader::OpenCommon`
and `art::ArtDexFileLoader::Open` (Android 9's), `art::Runtime::instance_` and
`Runtime::IsVerificationEnabled`, and the DEX files an app opens go through
OpenCommon. AppGuard then finds what it asks of libart.so, opens a DEX file of
its own in memory (one class), and looks for `art::ArtDexFileLoader::Open` in
`libdexfile.so`, which maps does not name: `abort()` (`libAppGuard.so+0x2748c`).
It picks the internals it looks for by the API level -- the greater of
`ro.build.version.sdk` and the ART module's version (none here) -- and Megler's
framework says 34: so it asks for Android 14's, not Android 9's (what was
written here before took its Android 9 branch for the one it takes). For 34 those are, besides
`Runtime::instance_` and `IsVerificationEnabled`: `libdexfile.so` (Android 10
and later) with `art::ArtDexFileLoader::Open` (the 8-argument form or the one
with a `unique_ptr<DexFileContainer>`) and Android 14's
`art::DexFileLoader::OpenCommon` (a `shared_ptr<DexFileContainer>` first, an
`optional<uint32_t>` checksum, a `DexFileLoaderErrorCode*`); in libart.so
`art::OatFileManager::OpenDexFilesFromOat`, which it hooks (ART's open of the
APK's DEX files; on Android 8 and 9 too, where OpenCommon is libdexfile.so's as
well); and in `libandroidfw.so` `android::ZipAssetsProvider::Create`
(Android 14's: a `std::string`, a flags word, a `unique_fd`), which it calls, and
`ZipAssetsProvider::OpenInternal`, which it hooks, in place of Android 9's
`ApkAssets::Load` and `Open`. That is where Ark ReCode ends now under qemu, in
its own driver, the Java one; in the Unity driver (the flag `unity-driver`) at
the metadata above. **Not run on a phone** since: with this build the owner
should see the app end with a crash report (`libAppGuard.so`) instead of
"Starting…" for good.

Builds 0.1.0.29 to 0.1.0.47 all died 0.7 s into the first scene, and the log
blamed the wrong thing for a day. What it was, since the same will happen to any
engine:

- **A thread's stack has to be whole before Android code runs on it.** Windows
  hands a stack out a page at a time: the page below the used part is a guard, and
  touching it brings the next. Code built for Windows feels its way down (a frame
  bigger than a page probes every page in turn). Android code does not: a function
  with a 300 KB array moves `sp` and writes. That lands beyond the guard page, in
  memory not yet given, and the fault cannot be delivered, because the stack it
  would be delivered on is the one that is missing. Windows ends the process: no
  vectored handler, no unhandled-exception filter, nothing. Unity's texture decoder
  did it on the graphics thread. `mg_thread_whole_stack` now commits the whole
  stack (down to a guard page of its own) the first time a thread is given a guest
  thread pointer, whoever made the thread; the test `t_big_frame` writes a 300 KB
  frame bottom first, on the calling thread and on a new one.
- **What the log showed instead** was a fault of the shell's UI thread inside
  `CoreUIComponents.dll`, a tenth of a second later. That was the phone taking the
  window away from a process already being reported as crashed (`WerFault.exe`
  was running by then), and the system's `NavigationClient` falling over the
  unexpected order of events (hidden while still active) in what was left of the
  process. A fault on a thread that has never run Android code, in a system DLL,
  with nothing of this layer on its stack, should be read as "something else
  already ended this process". One such something else is the phone's own
  hang report, for a UI thread that does not answer: no dump, and the window
  taken away (Instagram signing in with Google, package 567). The shell watches
  its UI thread (`ui/AppShell.cpp`, `megler_thread_where`): one that has not
  answered a ping in two, five and ten seconds is said in the log with where it
  stands, and how late it answered when it does.
- **What found it** was the phone's own event tracing, relayed by the Device
  Portal: `tools/phone-etw.py` records any ETW provider registered on the phone
  while Megler runs. `Microsoft-WindowsPhone-CoreUIComponents` and
  `Microsoft-Windows-AppModel-Exec` showed the shell closing the app's task for an
  error report before the UI thread's fault; `Microsoft-Windows-Kernel-Process`
  showed `services.exe` and then Megler itself starting helper processes 120 ms
  before it.
- Ruled out on the way, each by a run on the phone: the swap chain on the XAML
  panel, interrupting threads for the collector, thread priorities, Windows Runtime
  calls from the app's threads, the thread that set ANGLE up ending, memory,
  address space, graphics memory, a removed Direct3D device.

The host layer now says something about every way a process ends that it can see:
an exception it does not repair (code, module and offset, `lr`), a C++ exception
when thrown (with the callers found on the stack), `abort()`, an argument the C
runtime refuses (which no longer ends the process: the call fails, as on Android),
a pure virtual call, a stack overflow (reported from a spare stack), and a last
line from the unhandled-exception filter. A call through a null pointer used to be
dropped by the fault handler without a word; it is a fault like any other now.

Seeing a phone's screen from the PC: an auto run (`tools/build-appx.sh arm --auto
play`) with the flag `shots` writes the app's picture to `LocalState` every five
seconds, and `python tools/phone.py shots` fetches them as PNGs; flags named
`tap-S-X-Y` make it put a finger down at second S at X,Y of a 1280x720 picture
fitted into the app's surface and centred (whatever size the game has since made
it) and take a picture two seconds later, `key-S-C` press the key with Android's
code C, `play-N` run for N seconds. A phone that has locked itself runs what the
Device Portal launches under its lock screen: the window is never activated, the
log says "background execution denied", and the screen does not turn, so a
landscape game gets an upright surface and draws itself small in the middle of it
(and Hollow Knight squeezes its films into a strip there). The flag `as-landscape`
gives the app the landscape surface all the same, for the pictures' sake. `python tools/phone-flags.py only NAME...` sets them (and `clear`
removes them); `tools/phone-tree.py` lists a folder of the app's on the phone. (Only the names of flag files are read: what the
Device Portal puts in `LocalState` cannot be opened by the app.) The driver logs
every finger that goes down or comes up, so a log tells a scripted tap (finger 1)
from the owner's own (finger 0) when both are at the phone.
`python tools/phone-get.py PATH` prints one of the app's files.

Tools made for this, all still there: the trace (`mg_trace`: a ring of the last
4096 calls of note, printed by the crash report), the crash report's module names,
stack scan, thread and memory lines, the flags (`mg_flag`: a file's presence in
`LocalState\flags`, put there through the Device Portal: `no-interrupt`,
`no-render`, `late-render`, `no-egl`, `egl-level-9_3` (the app's display made
at Direct3D feature level 9_3, a Lumia 650's, on any graphics processor),
`no-panel`, `early-present`, `no-present`,
`fail-present` (every Present taken as refused, uncalled: docs/XBOX.md),
`app-threads-below-normal` (an app's nice-0 threads below normal, as before 0.1.0.891; `normal-priority`, which turned them normal, is the default now), `trace-gl`), `trace-gl` (every GL call through a generated
thunk), `no-gl-turns` (the thunks that have two threads' calls of one ANGLE
display take turns left out; `ndk/mg_egl.c`, "turns"; on Mesa there are no
thunks and no turns, its contexts needing none, LV's way -- `gl-turns` has
them there too), the unattended `play` mode, and `tools/phone-etw.py`. And for what an app
does that it says nothing of: `trace-net` (every TCP connection the app makes,
where to, how it ended and how long it took, and every name it looks up with its
addresses; `bionic/mg_net.c`, `mg_netdb.c`) and `trace-exceptions` (every Java
exception thrown, once, with its message and the method it was thrown in, caught
or not; `dvm/mg_dvm_interp.c`), at most 1000 and 2000 lines a run; and
`trace-stacks` (five seconds in, every Java thread's stack, its 24 top frames;
then every two seconds those whose stack changed, the others counted; threads as
they end, and any that could not be stopped; each thread stopped only while its
frames are copied; at most 6000 lines; `dvm/mg_dvm_object.c`); and
`trace-textures` (every texture an app makes -- its storage or first level -- and every one attached to a framebuffer:
its name, target, formats, size and levels, and how the core gives it to the OpenGL beneath, as asked, packed, held back,
decoded or halved; at most 3000 lines; `ndk/mg_gltex.c`; and every parameter an app sets on a sampler object, and a
texture's own that change how it reads -- comparison, swizzle, levels, LOD, sRGB decode -- at most 3000 more;
`ndk/mg_egl.c`); and
`dump-shaders` (every shader source an app gives written once into the data folder's `shaders\<FNV-1a hash>.glsl`,
with a line for each source given and each shader attached to a program, at most 4000; and every program binary an app
gives back (`glProgramBinary`, as Unity does from its shader cache at every start after the first, giving no source at all)
written once as `shaders\<hash>.bin` -- ANGLE's binary holds the program's HLSL as text -- with whether ANGLE loaded it;
`ndk/mg_egl.c`; a landscape
fragment shader put in the probe's data folder as `probe-draws.glsl` is drawn by the probe on the device, term by
term, as its `gles-landscape-*` lines); and
`trace-draws` (at a program's 1st, 100th and 1000th draw, every uniform's value and, for each sampler, the texture on its
unit: its levels, sizes and formats, filters, wraps, base and max level; the call, the vertex attributes, the
framebuffer and the fixed-function state; and whether any sample passed; at most 3000 lines; `ndk/mg_egl.c`); and
`dump-draws` (with `trace-draws`: at an instanced draw's program's 1st and 100th draw, its vertex, instance and index
buffers and its vertex shader's textures written into the data folder's `draws\p<program>-<nth>`; `ndk/mg_egl.c`); and
`vtf-fetch` (a vertex shader's `textureLod` given to ANGLE as a nearest texel fetch, the level and texel
`GL_NEAREST_MIPMAP_NEAREST` and `GL_CLAMP_TO_EDGE` pick: the HP Elite x3's Adreno drew World of Tanks Blitz's landscape
patches past LOD 0 as nothing, the probe's `gles-landscape-state` too; `ndk/mg_egl.c`); and
`probe-cube` (Megler's checks draw the pieces of Subway Surfers' reflective shader that hung the HP Elite x3's Adreno under
ANGLE, 0.1.0.888 -- a `samplerCube` read with a long reflection, the bent world, the cube as RGBA8, BC1, ETC2 given as ANGLE's
lossy decode and as itself, one level or all, made whole or by `glTexStorage2D` -- one at a time, a `gles-cube-<name>:
drawing` line written out before each draw, so that the probe's step file ends with the one that hung the device;
`probe-cube-skip-<name>` leaves one out; `ndk/mg_egl.c`, `mg_egl_cube_checks`; then, where the data folder's
`probe-cube\vs.glsl` and `fs.glsl` -- or its root's `probe-cube-vs.glsl` and `probe-cube-fs.glsl` -- hold the game's own
shaders, they are drawn as `trace-draws` logged the game's first draw with them, its uniforms, 1986 indices of interleaved
vertices, a 512x512 and a 256x256 cube of ANGLE's lossy ETC2 decode into 720x1280 with depth, in four ways, the least likely
to hang first: `given-nocube` (the cube's read taken out), `given-lod0` (read by `textureLod` at 0), `given`, and
`given-binary` (the same program loaded from its binary, as Unity draws it); `cube_given_checks`); and
`angle-enable-<feature>` (one of ANGLE's FeaturesD3D turned on for the app's display -- `zeroMaxLodWorkaround`,
`emulateIsnanFloat`... -- where ANGLE does not turn it on for the device: this ANGLE has no driver workaround for Qualcomm's
Direct3D 11 at all; at most eight); and
`angle-no-uniform-ring` and `angle-uniform-ring` (angle/0013: on a Qualcomm driver of feature level 10_0 or above that
binds constant buffers at offsets, ANGLE writes the programs' default uniforms into one ring of constants mapped with
`WRITE_NO_OVERWRITE`; the first keeps a buffer for each program, mapped with `WRITE_DISCARD` on Qualcomm's drivers as the
flag `angle-uniforms-mapped` makes it anywhere, the second asks for the ring on any driver that can; the log's
`egl: ANGLE's uniforms:` line says the way taken and the device's two capabilities for it; `ndk/mg_egl.c`); and
`no-program-binary` (every program binary an app gives back refused, as a driver refuses another's after an update:
the link fails, and the app links the program from its sources, which `dump-shaders` then catches; a line counts them;
`ndk/mg_egl.c`, `program_binary`. Without the flag, a binary an app is given by `glGetProgramBinary` is marked as its
ANGLE's -- its first 16 bytes, ANGLE's version, crossed with a key of libGLESv2.dll's link time and size and the features
turned on and off -- and one of another ANGLE, or kept before the marking, is refused when given back: every ANGLE of
Megler's says the same version, so Unity's shader cache had a program linked by whichever ANGLE first ran the game loaded
by every later one; `binary_key`); and
`no-shader-cache` (ANGLE's translated shaders not kept: since angle/0009-d3d-shader-cache.patch the app's display is made
with ANGLE's `cacheCompiledShader`, each shader translated once and loaded from the app's `angle-cache` in every later context
and start; with the flag every context translates its shaders again, as before; its linked programs are still kept, which
`no-angle-cache` turns off too; `ndk/mg_egl.c`); and
`trace-shader-time` (each glCompileShader and glLinkProgram timed with its result asked for at once, a "gl: shader time" line
at the 1st, 10th and every 25th: counts, milliseconds in all and the longest, what ANGLE's cache gave; with and without
`no-shader-cache` it shows what the translated shaders kept save; `ndk/mg_egl.c`); and
`trace-nulls` (at a NullPointerException an instruction of the app's bytecode throws, once a place, which register
was null and where the method last gave it its value: which call's result, which field, the constant null, a
parameter; at most 320 lines; `dvm/mg_dvm_interp.c`); and
`cronet-netlog` (an app that carries Cronet in its own code, as YouTube does: each
`org.chromium.net.impl.CronetUrlRequestContext` it makes logs to Cronet's own NetLog
with everything, the decrypted bytes of every request and response and so the
account's cookies and tokens too, into `files/netlog-<n>/` of the app's data, at
most 64 MB each; Cronet writes `netlog.json.inprogress/` as it goes; the
constructor is hooked by `megler.CronetNetLog` through the runtime's own hooks,
`dvm/mg_dvm_hook.c`; and every body the app hands Cronet whole,
`UploadDataProviders.create`, YouTube's InnerTube requests, into
`files/netlog-bodies/<n>.bin` with `index.txt` saying the URL the thread last asked
a builder for; delete the folders after the diagnosis) with `no-quic` (UDP to port
443 told the network is unreachable, so QUIC falls back to TCP and TLS, whose
bytes the NetLog has; `bionic/mg_net.c`); and
`trace-calls-<prefix>`, the prefix a class name with dots (every call of a method
of a class whose name starts with it, with its thread and depth, and its return
with the value or the exception it ends with; up to eight such flags; at most 8000
lines; `dvm/mg_dvm_interp.c`, the flags read by `mg_flags_each`); and
`trace-calls-within-<prefix>` (every call made while a method of such a class
runs, whatever the callee's class, up to three frames below the nearest such
method, and its return: what the method asks of the framework and is told,
without tracing the framework's classes for the whole run; the same lines and
the same 8000); and
`cpu-profile` (the processor's profile, which runs in every app -- every thread every 25 ms, a `cpu:` line every 20 s
of where the process's time went, bytecode interpreted and compiled, the runtime, the collector, the JIT, native code by
whose library, Megler's own, graphics, Windows, and a startup line at the first frame: docs/PERFORMANCE.md -- sampled
every 5 ms instead, said every 10 s with more methods and modules, and every method and native address since the start in
`LocalState\cpu-profile.txt` for `tools/profile-names.py`; `run/mg_cpu.c`); and `no-cpu` (that profile off, to compare);
and `trace-cpu` (every five seconds, the processor the app had in the phone's cores,
and its eight busiest threads that ran guest code, by id and name, each as a
share of one core: whether a slow app is held by one thread; at most 2000 lines;
`bionic/mg_bionic.c`); and `trace-waits` (LV's: every ten seconds, for each thread that waited half a second at
least, its sleeps and futex waits -- how many, how long asked for and how long taken, how many timed waits ran out and
how late; `bionic/mg_libc_misc.c`); and `mem-crt` (an app's memcpy, memmove and memset all the C runtime's on the
phone, where LV's NEON copies take those of up to 128 bytes, a memset's up to 256; `bionic/mg_libc_str.c`); and
`trace-profile` (every second the three busiest
threads that ran guest code are chosen and each is sampled about sixty times a
second -- stopped while its pc and the top 2 KB of its stack are copied; a
sample in the system's own code is a wait, put to the first return address on
the stack outside the system and the layer; every ten seconds the log says each
thread's share of a core and its samples by module, running and waiting, and
the six addresses it ran at and waited for most, and `LocalState\profile.txt`
has every address with its count, which `tools/profile-names.py` names by
function with the build's maps and an app library's exported symbols: where a
game that is slow with the graphics processor idle spends its time; Windows
only; at most 1000 lines; `bionic/mg_bionic.c`); and `trace-views` (a Java app's
view tree as its window is laid out, at most every three seconds, and every four
seconds by a timer: each view's class, place and size, padding, translation, id,
text and layout parameters, indented by depth; what keeps content off a bar, or
twice off it, shows as padding. Tracing and diagnostic screenshots run only while
detailed logging is enabled and unpaused; they can contain app text and images;
`megler/ViewRoot.java`, the flag read through
`megler.Native.flag`); and `malloc-guard` (64-bit processors: 64 bytes of 0xFD
after every block malloc gives, looked at when it is freed and each second while
it lives, and freed blocks kept poisoned before they are given back, 8192 of them:
a block written past its end, written after it was freed or freed twice is said,
with the code that asked for it and that freed it; Windows' own heap says only
c0000374 later, at another block; `bionic/mg_libc_mem.c`); and `no-malloc-cache`
(no thread keeps a cache of the small blocks it frees: malloc as it was before the
caches, every block the host heap's at once, to tell what they do on a phone;
`bionic/mg_libc_mem.c`); and `keep-sound-output` (the shell's: a Java app whose
setting In the Background is Rests, in
Windows' background, unheard for ten seconds and its media session not playing
(five minutes when the session is paused),
keeps its sound output, which is otherwise let go of until its first sound so
that Windows can suspend the app -- to compare the two on a phone; an app that
Keeps Running, which is what an app does unless Rests is chosen, keeps it anyway;
`player/AudioHost.cpp`, docs/JAVA.md, "Sound in the background"); and
`play-licensing-foreground` and `play-splits-foreground` (an app's licence checks, or its requests for feature modules,
passed to the Play Store started in front, shown over the app, as before Megler started it in the background for them:
for a diagnosis; `megler/PlayLicensing.java`, `megler/PlaySplits.java`, docs/PLAY-LICENSING.md); and `fast-cores` (LV's: every two seconds the
app's two busiest threads, a fifth of a core at least, are asked to run on the fastest cores alone -- Windows' CPU sets
of the highest efficiency class, or where there are none, as on Windows 10 Mobile, the cores of the highest clock
(`NtPowerInformation`) by `SetThreadAffinityMask` from kernel32: a Snapdragon 820's two Kryo cores at 2.15 GHz -- at normal priority, where an app's
threads run below normal otherwise, and a busy thread in a service's library, of another scope than the app's
(DroidGuard while Asphalt 9 loaded), at the lowest; a thread no longer busy goes back to any core; Windows only;
`bionic/mg_bionic.c`, `mg_thread_prefer_fast_cores`) -- on by itself since LV's third batch wherever some cores are
faster than others (`mg_host_has_fast_cores`: CPU sets of several classes, or cores of several highest clocks), so the
flag only starts it where they are not, and `no-fast-cores` keeps it off; `fast-cores-hard` keeps those threads on
the fastest cores alone with an affinity mask, where CPU sets are only Windows' wish (the Lumia 950 XL's arm64 port ran
them on its Cortex-A53s); and `no-starved-watch` (the watch of starved
threads left off: every 25 ms an app's thread at normal priority or below that has not run for 100 ms, though in none of
the layer's waits, is lifted above normal until it has run -- Windows runs only the highest ready threads and lifts a starved
one after about four seconds, where Linux gives each a share; `host/mg_host_win32.c`, `mg_thread_watch_starved`, Windows
only); and `device-midrange` (LV's: the app is told
of a Moto G5 Plus, a Snapdragon 625 with an Adreno 506, instead of the Pixel -- Build and the system properties, not the
graphics processor: OpenGL ES names the real one, and the flag `device-midrange-gpu`, which named the Adreno 506 and
alone made Asphalt 9 load 900 MB of 4 MB buffers and run out of addresses, is no more -- for a game that chooses its
detail by the device and draws too much for the processor at the Pixel's, as Asphalt 9;
`framework-overlay/android/os/Build.java`, `bionic/mg_bionic.c`); and `gpu-host-name` (the app is told of the graphics
processor as the host's OpenGL ES names it, ANGLE's "ANGLE (Qualcomm, ...)" or Mesa's "FD530", and EGL_VENDOR as the
host's, not Android's "Adreno (TM) 530" by "Qualcomm" and "Android"; docs/ARCHITECTURE.md, "What an app is told of the
graphics processor", `ndk/mg_gpuname.c`); and for Mesa (docs/ARCHITECTURE.md, "Mesa's freedreno, chosen per app"): `mesa-sysmem` (every batch
in system memory, `FD_D3DKMT_GMEM=0`: GMEM is Mesa's default since LV's patch 0036), `mesa-window-readback` (a
NativeActivity's window read back at each swap, not shown from its pbuffers' shared textures), `mesa-buffer-size` (an
EGL surface on a view's window the size `ANativeWindow_setBuffersGeometry` asked for, as on ANGLE, not the view's), and
the shell's `gl-copy-frames` (every OpenGL ES frame copied out of its texture and the copy waited for, none drawn from
Mesa's as it is), and `mesa-probe` (at the start of the process that has it -- Megler's own is enough -- LV's checks of
a new GPU step by step: the adapters and the SoC their drivers name, a device and a context, allocations and the
driver's own private data, command buffers of NOPs and CP_MEM_WRITE, then ANGLE and Mesa drawing the same frames,
read back and timed; `mesa-probe:` lines in the log and `LocalState\mesa-probe.txt`; `mesa-probe-nosubmit`,
`mesa-probe-noangle`, `mesa-probe-nomesa` leave steps out; `host/mg_kmt_probe.c`); and `raise-buffers-<N>` (a size
the app's native code asks its window's buffers for, `ANativeWindow_setBuffersGeometry`, whose longer side is under N
pixels is raised to N, the same shape, where the window is that large, for an engine that draws at its window's size --
not Asphalt 9, which told of a Moto G5 Plus asks for 888x499 on the HP Elite x3 and drew that into the corner of the
1280x720 `raise-buffers-1280` gave it; `ndk/mg_ndk.c`); and `memory-<MB>` (the app is told the
phone has that much memory -- /proc/meminfo's MemTotal, sysinfo, sysconf's _SC_PHYS_PAGES, ActivityManager's totalMem --
where it is told the process's limit otherwise, 2 GB on the HP Elite x3: Asphalt 9 chooses its textures by it, under
1800 MB a mipmap level smaller; `mg_api.c`, `mg_mem_told`); and the shell's `probe-card` (in Megler's package, once a
start: the drives, package volumes and removable devices, a folder `<drive>:\Megler-probe` written and read on each drive
but C: by the plain file functions and by Windows.Storage, and a symbolic link and a junction to it in
`<shared>\cardprobe`, read and written through; in an app's own package, the same folder by its path and through those
links: whether the shared folder's APKs and /sdcard could be put on a memory card by a link; `card probe:` lines;
`shell/CardProbe.h`, docs/PER-APP-PACKAGES.md, "A link to the card"). Without any flag, on Windows, a
watchdog looks every two seconds at who holds the log's lock, the guest
threads' lock and the mappings' lock: one held by the same thread for ten seconds is an app that stands
still, whose core lines have stopped while the shell's go on (urent did, on the
page after asking for its SMS code). Once for each such stand-still it says who
holds which lock since when, the line that thread was writing or the function
that took the threads' lock (and the thread `trace-profile` was stopping), and
where every thread that runs guest code is, as `trace-native-stacks` says it:
first as bare addresses in `LocalState\hang.txt`, then named there and in the
log past its lock; at most five reports; `bionic/mg_bionic.c`. Each holder's
record is read whole and the clock after it (`mg_holder_look`, `mg_base.c`): read
the other way round, a lock taken a moment after the watchdog's clock was read
came out held 2^64 ns, "18446744073.7 s", and a stand-still that was none was
reported -- Viber's file write-back thread between its passes (0.1.0.669), a
fault's report writing its trace lines (Tuya Smart, 671). A report's first line
says when it was said (the local time, and how far into the run) and the
linker's time stamp of the module of the core, which the build's map has at its
top ("Timestamp is ..."): the map that names its addresses. And as the watchdog
begins, an earlier run's `hang.txt` goes aside as `hang.prev.txt`, so that
`hang.txt` is this run's or none: a Lumia 650's Spotify still had one of
0.1.0.674's under 0.1.0.687 -- the old count, and the write-back thread asleep
between two passes, as Viber's -- which was taken for 687's after a tap that
seemed to stop the app, and named with 687's map it gave nonsense. For an app
that stands still while its own threads go on (no lock held long), the shell's
flag `ui-stacks-<n>`, set while it does, says where every thread of it is, once,
at once (`megler_say_stacks`, `bionic/mg_bionic.c`, `dvm/mg_dvm_object.c`): every
Java thread's frames, the monitor it waits to enter and its holder, the object it
waits on, then a native round as `trace-native-stacks` has it -- those two flags
are read at the start and say their lines in the first minutes (TikTok Lite stood
still at a swipe eight minutes in, 0.1.0.916, and nothing said where its threads
were). The data app's test asks for it while its main thread waits for a monitor.
`trace-net` also says, when the app closes a connection,
what went over it: the bytes and calls each way, the first sixteen bytes each
way, when the first came in, the other end's close, errors and timeouts. Of a
connection made it says which call the app learnt it by (`getsockopt SO_ERROR`,
connect itself or asked again, a send, a receive), the first bytes each way as
they go, and every twenty seconds, for each connection still open whose counts
changed, the same counts with how long ago bytes last went each way: a
connection an app keeps open, and waits on, is otherwise never said. The
data app's second run under qemu has all of them on, and the test finds their lines.
For OpenGL ES drawn on a view (a GLSurfaceView, or native code's EGL surface on a
SurfaceView's window): `trace-surfaces` (every three seconds each window surface's
frame read back just before it is handed over -- its centre and a 4 x 4 grid of
pixels, R, G, B, A, rows from the top -- with where its view last said it is,
when, and who composes it; and the views' picture at the same grid over each
placed view, its alpha, `00` where the view's hole lets the frame through:
`java: trace-surfaces: ...` lines, `drivers/mg_java_gl.c`) and `gl-compose-here`
(the core composes the window from frames read back, as where EGL shares no
textures, instead of the shell on the graphics processor). A black frame, a frame
the views hide, and a frame the shell loses tell apart so: the first has a black
grid, the second alpha other than `00` over it, the third a good grid and alpha
`00` and a black screen that `gl-compose-here` mends. Without a flag the log says
each view's first six places (`java: OpenGL layer N (class) is at x,y wxh in the
window`, and `, over the views` with `, translucent` for a surface on top of the
window), every EGL call of the app's for these surfaces that EGL refused with its
error (`egl: ... was refused (EGL error 0x...)`), and the OpenGL frames' minute
lines end with who composes and where each layer is, or that it is nowhere (its
view has not been drawn). The natives app runs under qemu with
`trace-surfaces` on, and the test checks its lines.

**Sound.** FMOD said "Error initializing output device" twice and made no player.
It had not got as far as OpenSL ES: before that it asks `AudioManager.getProperty`
for the output's sample rate and frames per buffer, under the names the constants
`AudioManager.PROPERTY_OUTPUT_SAMPLE_RATE` and `..._FRAMES_PER_BUFFER` hold, and
parses the answers with `Integer.parseInt`. The constants were static fields
nobody had given a value, so the names were null, so were the answers. Three
things follow from that one: a table of Android's constants
(`android_constants` in `jni/mg_jni_android.c`: the ones engines read, by class),
the parsers (`jni/mg_jni_loop.c`), and a warning, once for each field, when a
static field is read that nothing has given a value -- a silent null is the kind
of thing that costs a day. With them FMOD makes its OpenSL ES player (44100 Hz,
stereo, 16 bits) and the game is heard: the flag `record-audio` writes half a
minute of the mixer's output to `megler-audio.wav`, and what came back was music
(tonal, at musical pitches, 0.01% of it clipped, no gaps).

**Films.** Unity's VideoPlayer wants `libmediandk.so` (and falls back to the Java
`MediaExtractor`, which is not there). `ndk/mg_media.c` is that library with no
decoder in it: the extractor copies the film out of the APK to a file and has the
shell open it (`megler_media_host` in `megler.h`), hands the engine a ticket for each
sample, and the codec, given a ticket, asks the shell for the next picture or
block of sound. The shell (`player/MediaHost.cpp`) decodes with Media Foundation's
source reader, in software, on a thread of its own: RGB32 pictures and 16-bit PCM.
A picture the core finds no memory for, even with a reserve of addresses given
(1920x1080 RGB32 is 8 MB; South Park: Phone Destroyer's film on 0.1.0.844 found
none, and the core's own allocation ended the process), fails the codec as
Android's fails one that cannot go on: its dequeues answer `AMEDIA_ERROR_UNKNOWN`
until it is stopped, and the engine gives the film up. These pictures are RGB32
from the software decoder because what takes them -- a `SurfaceTexture`'s upload,
an app's output buffers -- takes RGBA; the decoders on the graphics processor
(DXVA, since 0.1.0.635) are `android.media.MediaCodec`'s, the Java one's, and not
this library's yet.
Pictures go where Android puts them: the engine makes a `SurfaceTexture` on an
external texture of its own, and `updateTexImage` uploads the newest picture to an
ordinary texture and makes the external one an EGLImage of it (ANGLE has
`GL_OES_EGL_image_external`), with the transform that turns it the right way up.
Hollow Knight's opening is two such films, H.264 at 360x202 with AAC at 48 kHz,
30 and 38 seconds: every picture of both is decoded (906 and 1143), they fill the
screen, the right colours, and each ends when its length has passed.

What the first try got wrong is worth keeping. All of a film's sound was played
in its first four seconds, and the pictures skipped ahead after it. Unity feeds
both decoders in the order the file has the samples, takes sound as fast as it is
decoded and pictures as their times come; nothing in that paces the sound except
the picture decoder being *full* -- a real one has a handful of input buffers.
This one took everything it was offered. It now refuses input once eight pictures
(sixteen blocks of sound) are queued that nobody has asked the output for. With
that, the mixer's half minute from the start of the first film (the flag
`record-film`) matches the film's own sound track, decoded on the PC by ffmpeg,
with a correlation of 0.97 between the waveforms, a sixth of a second behind --
which is also where the first picture was.

Skipping a film took three builds, each wrong in a way the last one's log
showed. Unity ends a decoder's thread like this: it posts one last message to
the thread, whose handler quits the thread's loop from inside with
`message.getTarget().getLooper().quit()`; it calls `HandlerThread.join()`; and
then it deletes the handler's native object. Here `join` was a stub that
returned at once and `Message.getTarget` was not there at all. A film that
played to its end never showed it (the thread was idle when its handler was
deleted, and simply never ended). A film skipped in the middle did: the thread
called a handler that was being deleted -- a jump to nowhere the first time,
"Pure virtual function called!" the second. With a `join` that waits, the game
stood still for good, because the loop was never told to quit; the log's line
just above said why (`Message.getTarget ... is not implemented`). Now both are
there, a call through one of Unity's interface proxies and its being disabled
exclude each other (as they do in the engine's own Java), and a `join` on a
loop that is idle and was never told to quit ends it after a second and says
so. The test `test_proxies` plays the three endings. The rule drawn from it: a
Java method whose whole job is to *wait* (`join`, `await`, `acquire`) must
never be answered with "returns at once".

Touches and keys for the engine go through `nativeInjectEvent`: touches work
(two fingers at once in play), keys reach the engine but did
nothing in the one menu tried (`KeyCharacterMap` is not there). Not there (when
this was tried; sound through `AudioTrack` and decoders through `MediaCodec` are there now): films for an engine that asks Java (`MediaExtractor`,
`MediaCodec`, `MediaPlayer`) instead of `libmediandk.so`, films that are not
something Windows decodes (WebM/VP8, Ogg), and the listeners the engine registers
(display, input devices, system UI) are never called.

## Logs

Every package of Megler's, Megler and each app's own package, keeps its log in
its own `LocalState` (`megler.log`, the two runs before as `megler.prev.log` and
`megler.prev2.log`, `megler-boot.txt`, the checks' logs), which no other package
can read. Each also keeps copies of them in the shared folder,
`<shared>\logs\<its package identity name>\` (`shell/LogMirror.cpp`): at its
start (ten seconds in, out of the start's way) the runs before, whole; while it
runs, `megler.log`'s new lines every
30 s and as it is suspended or exits; the other files when they change, and
`flags.txt`, the names of its flags. A run that ended in a crash is there whole
from the package's next start, and the part before the crash at once. A log over
16 MB is copied as its last 16 MB, after a line that says so. Megler removes the
folder of a package that is no longer installed whenever it lists the apps'
packages.

**No line waits for the disk but its own.** `megler.log` is written every 200 ms,
and at once for a line that has to be on the disk before its thread goes on (a
fault's report, its trace lines, `FATAL`, the core's word on a process about to
end). On a phone such a write is a millisecond or more a line, and far longer
while another thread puts a file on the disk (SQLite's fsync). It was made under
the shell's log lock, and the core's lines came through the core's log lock, so
every thread that logged meanwhile waited for the disk: Tuya Smart's main thread
waited in `mg_logv` while a fault's report wrote its 161 trace lines one by one
(0.1.0.671). The core now hands a line to the shell past its own lock
(`mg_base.c`; `megler_log_fn` may be called from several threads at once), and
the shell takes lines out of its buffer under its lock and writes them with only
the writers' own lock held (`shell/ShellLog.cpp`): a thread waits for a write only
when it writes too.

**The start** (`App.cpp`, `shell/Startup.cpp`) says each of its steps before it
begins, the log written out with it (`start: reading the library`), and until
the window is shown a watch says at 2, 5, 10, 15, 20, 30, 45 and 60 s which step
the start is on and where the UI thread stands (`megler_thread_where`);
`start: the window is shown, N s after the launch` ends it. Windows ends an app
whose window it has not been shown in time and tells the app nothing, so the last
`start:` line is the step it was ended in, and the watch's last line how long it
lived. A step that throws is said as `FATAL` with its exception and the start
goes on (a page that says why where the screens could not be made), and
`std::terminate` on the UI thread is said with its exception. What the core says
of a process about to end (`host: abort() was called`, an exception nothing
handled, a pure call) is written out at once, as a fault's report is; it waited
for the writer before, and went with the process. The start's lines say too what
the phone is (`phone:` its maker and model as Windows names them, its memory and
how much is free) and the room on the disks Megler writes to (`disk:`), and the
log says each step of the app's use of memory toward its limit as Windows counts
it (`memory: Windows counts the app's use as high now`). **Passes on PC**:
`mg_shell_tests.exe` (`tools/build-tests.sh win`). Made for a Lumia 630 whose
Megler 0.1.0.671 closed at every start with its splash screen up, the log ending
a second in, with nothing of what the UI thread was doing (it was copying the
package's Google APKs: [PER-APP-PACKAGES.md](PER-APP-PACKAGES.md), "The Google
APKs Megler brings").

**Save All Logs** (the Log screen, in Megler and in an app's own package,
`shell/LogArchive.cpp`) writes one ZIP, `megler-logs-<yyyyMMdd-HHmmss>.zip`, to
`Pictures\Megler\logs`, which the phone's file manager shows and a PC reaches over
USB (on a PC, the user's Pictures); Share sends it from the phone itself. In it:

- `summary.txt`: Megler's and the core's versions, the processor, the device
  family and model, Windows's version, memory, whether Android code can run,
  ANGLE, the packages of Megler's publisher as Windows lists them, free space, the
  time with its offset from UTC, the last install Windows refused
  (`LocalState\install-refusal.txt`), and what the ZIP holds;
- `<identity>/`: the files of the package that saves it, from its own LocalState;
- `<identity>/` of every other package: its copies from the shared folder, with
  `package.txt` (what it is) and `flags.txt`;
- `shared/settings.ini`, `shared/apps/<package>/settings.ini`: the settings every
  package reads.

Where the Pictures folder cannot be had (an Xbox; an app's own package that does
not declare it) the ZIP stays in `LocalState\logs`, the newest three kept, and the
Log screen says so. An app's own package made by an older Megler copies nothing
until Update All makes it again. The shell writes the ZIP itself
(`shell/ZipWriter.cpp`, zlib's deflate). **Passes on PC**, the very files with
stand-ins for the rest of the shell: `tools/zip-writer-test.sh` (Python's zipfile
and Explorer read the writer's ZIP whole), `tools/log-mirror-test.sh` (29 checks:
a crashed run's start, new lines, changed and vanished files, a log over 16 MB,
the folder taken away, the removal), `tools/log-archive-test.sh` (Save All Logs as
an Xbox's Megler, its ZIP read by zipfile). **Not tried on a phone yet.**

## Not there yet

- **Drivers** other than NativeActivity: Unity, Unreal, Godot (cocos2d-x's and
  SDL's activities are Java ones, and run as the app's Java code). This
  is what stands between the layer and most games.
- **Java.** Apps with no native engine cannot run yet. What there is
  ([JAVA.md](JAVA.md) has all of it, with the commands): a Dalvik interpreter
  (`core/src/dvm`), joined to the JNI layer so that bytecode and guest native
  code call each other with one kind of object, and Android 9's own class
  library under it -- libcore's bytecode from Google's emulator image
  (`tools/android9-unpack.sh`, `vdex-dex.py`, `android9-boot.sh`) and libcore's
  native libraries compiled from AOSP's source for plain ARMv7
  (`tools/android9-sources.sh`, `android9-natives.sh`: no image of Android 9
  that Google publishes has 32-bit ones). Under qemu a Java program compiled by
  javac and d8 runs on it -- collections, streams, regex, formats, files,
  threads -- and prints what the JVM prints for the same classes, through the
  real `System.out` and libopenjdk's native write (`tools/build-tests.sh arm`:
  2861 checks on the runtime's built-in java.lang, 2896 on libcore). On the PC
  the same without the native libraries (2673 and 2685).
  **On the phone** (2026-10-13, builds 0.1.0.90 and 0.1.0.103, run by its
  owner): the Self-test with libcore in the package passes, 3595 checks, libcore
  starting in 167 ms; and two test apps that are Java alone
  (`core/tests/app`, packaged by `tools/build-appx.sh arm --java`) run: an
  Activity with Android 9's action bar, a text, a button and a view that draws
  on a Canvas, 0.7 s from Play to its first picture, 33 presses each answered;
  and a list whose rows try preferences, a delayed message, an AsyncTask, a
  second Activity with a result and a toast, all as on Android. They run on the
  Java framework in `core/framework` (built by
  `tools/build-framework.sh`) and are drawn by the shell through
  `megler_gfx_host` (`app/Megler/player/GfxHost.cpp`: Direct2D straight into
  the app's bitmaps, DirectWrite, WIC; `tools/build-tests.sh win` checks it on
  a PC), shown through `present_pixels`.
  With build 0.1.0.110 (driven from the PC with scripted taps, pictures taken
  by the shell): apps are held upright unless their manifest asks for
  landscape (the APK report has `orientation`), at the density an Android
  phone of this size would report; the second app's whole list was gone
  through twice -- a dialog and its button, a second Activity and its button,
  a toast, then single rows again -- and every touch was answered. The shell's
  drawing was checked on the phone by itself too
  (`tools/build-appx.sh arm --auto gfx`): 260 checks, none failed, shapes'
  insides equal to the stand-in's pixel for pixel, and text right in Latin,
  Cyrillic, Chinese, Japanese, Korean and colour emoji.

  **On the graphics processor** (2026-10-14; docs/ARCHITECTURE.md, "A Java
  app's views, on the graphics processor"): Direct2D's software rasterizer
  cost 18-20 ms of drawing for a caret's frame on the phone, so the shell now
  draws through Direct2D 1.1 on a hardware Direct3D 11 device (the flag file
  `gfx-software` brings the old way back), the host's own arithmetic on
  Direct2D's effects. Seen on the phone (build 0.1.0.202, Apktool M): the
  Adreno 530 found, drawing itself 1.4-2.7 ms a frame, but every read-back of
  a canvas into memory 10-17 ms whatever its size -- so the window's pictures
  are now shown straight from the processor (`megler_gfx_host.present`), and a
  window with OpenGL ES views is composed there too, from ANGLE's surfaces
  shared by handle (`gl_frame`, `gl_place`; seen with AIDA64 on build 0.1.0.204
  still composed in memory, the way builds before 0.1.0.205 take). On the PC
  (`tools/build-tests.sh win`): the scenes on the RTX 3090 and on WARP, 294
  checks each, the eighteen modes within a step of the table, nothing read back
  for the window. Not yet seen on the phone: 0.1.0.203's window path and
  0.1.0.205's GL composition.

  **A lost device made again** (2026-12-20; docs/ARCHITECTURE.md, "A lost
  device is made again"): after the HP Elite x3 lost its device under TikTok
  Lite (0.1.0.933, `DXGI_ERROR_DEVICE_HUNG`), the app was drawn in memory and
  every H.265 decoder after refused the dead device for half an hour. Now the
  shell makes a new device at the next call of a canvas, the canvases, the
  window's swap chain and the decoders move to it, and a device lost again and
  again is given up on after four tries in a row with growing waits. On the PC
  (`tools/build-tests.sh win`, the loss taken by a test's hook): the canvases,
  the window composed with an OpenGL ES view's frame, a video's picture, the
  window host's swap chain (memory's way while lost, back on the new device
  after) and the decoders (moved at a sample, at a flush, a new one) all on the
  new device, on the RTX 3090 and on WARP. Not yet seen on the phone: a real
  device loss cannot be made on the PC, and ANGLE's own lost device is not made
  again (its display stays lost until it is terminated).

  Four faults found on the way were the framework's own, each fixed in a copy
  of one file under `core/framework-overlay` (the framework's own files in
  `core/framework` have them still): a list that no longer answers a finger once its Activity has been
  covered and shown again (`AbsListView`, re-attached, never laid out); an
  `AlertDialog` that took 14 seconds to appear on the phone, because the first
  look-up of a resource by name walked all 161,000 entries of Android 9's
  resource table and the items of a style were searched one by one
  (`ResTable`, `Resources`: 710 million instructions down to 3 million, found
  with the interpreter's profile, `mg_dvm_profile`); a pressed row's ripple
  drawn as a disc over its neighbours (`ResInflate`, `RippleDrawable`: the
  mask that bounds it was dropped); and `MimeTypeMap` using a class Android 9
  does not have. The platform's resources are now cut to two languages and
  two densities when the Android root is made (`tools/dvm-android-root.sh`:
  43 MB to 12, and 28 MB less held by every app).

  **Real apps** (2026-10-14, the phone's owner added three; builds 0.1.0.110
  to 0.1.0.130). An app with bytecode *and* native libraries is an ordinary
  Java app now: `System.loadLibrary` loads the library out of the APK with
  the layer's linker and its native methods are bound to the bytecode
  (`core/tests/app/natives`, a test app with a library built by the NDK,
  goes through 28 steps of JNI and the NDK); the app's libraries and the
  runtime's own never see each other.
  - *QuickShortcutMaker 2.5.0* (Java only, ActionBarSherlock): runs on the
    phone -- its tabs, its settings; its second start, which ended on a
    missing native of Java serialization, works again. Its lists of other
    apps are empty: there are no other apps.
  - *Apktool M 2.4.0* (two native libraries): on the phone (0.1.0.128, by
    scripted taps) its licence is accepted, its two questions answered, and
    its drawer lists `/storage/emulated/0` -- twelve folders, its own
    `Apktool_M` among them -- and, `Music` tapped, the four files of the
    phone's Music library. The drawer had been empty because no button of a
    support-library dialog did anything (`Message.obtain(Message)` answered
    null), so the licence was never accepted; the files were not the cause.
    It lasts: four minutes of redrawing twenty times a second were run. The
    line under each name that says a size and a date shows "..." on the
    phone. Its Settings open and their switches are whole under qemu; on
    the phone that has not been looked at since.
  - *Device Info 3.4.3.4* (Kotlin, AndroidX, Material, two native libraries;
    its target is Android 15): runs on the phone since 0.1.0.122, the build
    with the WebP decoder -- its dashboard with the memory chart, the
    processor's cores, the display. Since 0.1.0.129 the selected tab has its
    pill, the storage card the phone's real room (59.6 GB, 34.1 free) and the
    battery card the phone's battery (100 % on the cable; the voltage and
    the temperature are made up, Windows saying neither). Its GPU (on its
    CPU tab) is asked through EGL14 and GLES20 and shown, under qemu with
    the stand-in's strings; not yet on the phone.
  Also since then: databases (`android.database.sqlite` on SQLite compiled
  into the core over the host layer's files, `tools/sqlite-fetch.sh`); WebP
  (libwebp's decoder in the core, `tools/webp-fetch.sh`: Windows 10 Mobile
  has none); the touch keyboard (asked for by the app through
  `megler_keyboard_host`; the shell brings Windows' keyboard up over a text box
  nobody sees and tells the app what was typed -- the request has been seen
  to arrive on the phone, the keyboard itself and typing have not, the phone
  having been locked); an app that ends on an uncaught exception says which,
  in one sentence.
  **Storage**, measured on the phone: with the library capabilities declared,
  the plain file functions are still refused in every library folder, but
  Windows.Storage's broker hands out real file and folder handles in Music,
  Pictures and Videos; Documents, Downloads and a memory card can only be
  given by the user picking a folder. On that the shared storage is built
  (the table above; docs/ARCHITECTURE.md, "Files and the shared storage"):
  one `/sdcard` for all apps in Megler's own folder, each app's `Android/data`
  and `obb` where they were (and, since 2026-10-18, there for the other apps
  too, as on Android 9: Total Commander puts the file Asphalt 9 reads in
  `Android/data/<its package>/files`), and `Music`, `Pictures`, `Movies`, `DCIM` and
  whatever the user adds in Settings being the phone's own folders. `statfs`
  answers the phone's real room (34.9 GB free of 56.7 on that phone).
  **One package, one entry** (2026-10-18): an APK or bundle added for a
  package the library already has replaces what was there once its report
  names the package, whatever its file's name, version or signature (none is
  compared: a debug build over a release one and back); the app's own files
  stay (`app/Megler/library/Library.cpp`, `analyse`).
  **Apps in several APKs** (2026-10-18; docs/JAVA.md, "Split APKs and
  bundles"): the library takes .apks and .xapk files beside plain APKs. Such
  a bundle is unpacked by the core into the base and the splits this phone
  can use, kept as `LocalState\apks\<name>.apk` and the folder
  `<name>.apk.splits` (the splits as `split_<name>.apk`, the bundle's icon,
  and the core's record of what it kept and left out); an .xapk's expansion
  files go straight into the app's own `Android/obb`. The report and the run
  take the base with the folder, so the app is one app: its native library
  out of its `config.armeabi_v7a` split, its resources merged from all its
  APKs, its assets and feature splits' code found, its split names and paths
  what Android would give. Under qemu and on the PC (the table above), not
  yet on the phone.
  **Text** is Android's own since 0.1.0.124: the fonts of Android 9's named
  families (Roboto, Roboto Condensed, Noto Serif, Droid Sans Mono and four
  more, 7.7 MB) are in the package's Android folder and the shell's drawing
  makes its faces of them, with the line measures Android reads out of a
  font (a line of Roboto is 23.4 for an em of 20; by DirectWrite's own
  measures it was 26.4, and Segoe UI before that 26.6). What the fonts lack
  -- other scripts, emoji -- is the phone's own fallback. A label that is
  still cut off is no longer the font's doing. QuickShortcutMaker's
  "APPLICATIONS" tab is cut off as Android's own rule has it for an app that
  targets Android 7 or later (four weighted tabs in a row that scrolls get
  equal shares of their summed widths: 187 each of 720); whether a real
  phone shows it so has not been compared.
  **The phone, for an app** (0.1.0.129): the shell tells the core the time
  zone as Windows names it (tzdata's names) and the battery with its
  changes (`megler_set_timezone`, `megler_set_battery`; `player/PhoneState.cpp`);
  a Java app's default zone is the phone's and a receiver of
  ACTION_BATTERY_CHANGED hears each change. The language is still English.
  **OpenGL ES from Java** (2026-10-14): the GLES classes' natives, EGL14
  and EGL10, a `GLSurfaceView`'s renderer on a GL thread of the layer's
  own, and the window composed in the core of the views over the frames read
  back at each swap (the table above; docs/JAVA.md, "OpenGL ES from Java").
  Under qemu AIDA64 lists the stand-in's vendor, renderer and version on its
  Display page and Device Info on its CPU tab. Not tried on a phone.
  **WebView** (2026-10-16; docs/JAVA.md, "The WebView"): `android.webkit`
  is AOSP's (Android 15's), and a `WebView` is Android's System WebView,
  Chromium 128.0.6613.88 for 32-bit ARM from AOSP's prebuilts, which the
  Android root carries where Android's image does and which runs in the
  app's process: its renderer on threads of the app's (single process), its
  network stack and TLS its own, its pages drawn in software into the view.
  Under qemu (the test app `webview`): a page from a server of the app's own
  on loopback is loaded and shown in the window, its script calls an object
  the app gave it, `evaluateJavascript` answers, cookies are kept and sent,
  a redirect to a callback URL of the app's scheme reaches
  `shouldOverrideUrlLoading`, as an OAuth login ends, and a tap on a field of
  the page brings the keyboard, whose text arrives in the field. On the
  phone (2026-10-17 and 18, packages 229 to 249) the test app passes the
  same, the WebView started in 0.8 s, Chromium's GPU thread on ANGLE; VK mp3
  mod and Kate show VK ID's "not a robot" sheet in their WebViews, but the
  check in it did not load ("something went wrong") while its canvases had
  no hardware buffers; those are there since (`ndk/mg_ahb.c`, with fence
  syncs), as is the WebView on a `RenderNode`'s canvas. Since (packages 256
  to 261) VK mp3 mod's sign-in has asked for a confirmation code instead,
  with a platform `DialogFragment`, which was a stub that showed nothing: a
  black screen; it is Android's now (docs/JAVA.md), and on the phone
  (package 262) VK's code dialog shows. VK now signs this app in only by a
  QR code, scanned with the old camera API (`android.hardware.Camera`, its
  own ZXing scanner on a `TextureView`): the phone's cameras are there for
  it now (docs/JAVA.md, "The cameras"). On the phone (package 267) the back
  camera opened without a prompt and streamed, ZXing read every picture, but
  the scanner showed white: the frame round the picture paints its corners
  over with a path toggled to inverse, which was taken as an ordinary path
  and painted over all of it. Inverse paths are drawn as Android draws them
  now (docs/JAVA.md, `Path.java`), and a view's canvas says the view's size
  while it draws, so that the frame's rounded corners and markers are its
  own (`View.java`); not yet tried on the phone. Asphalt 9 ended as it started
  (package 262): its window had focus, and lost it to its data installer,
  before the game it calls on a focus change was made; an activity that
  starts another for a result before it is shown now waits to be shown, as
  on Android (docs/JAVA.md, `android/app/Activity.java`). Its installer then
  said the download had failed: `WifiManager` said the Wi-Fi was off; it is
  on now (docs/JAVA.md, `android/net/wifi/WifiManager.java`). Past its
  installer it showed Gameloft's splash and then nothing (package 267): its
  engine draws from native code on its `SurfaceView`, and
  `ANativeWindow_fromSurface` gave NULL for the framework's `Surface`; a window
  of the view's surface, with EGL and software drawing on it, is there now
  (docs/JAVA.md, "A SurfaceView drawn by native code"). On the phone (package
  270) its engine had its window, made its surface on it and swapped 28 frames
  a second, all handed to the shell -- and the screen stayed black: ANGLE as
  gecko-w10m builds it shares every pbuffer's texture with a keyed mutex that
  nobody acquired, and Direct3D drops whatever is done with such a texture
  without it, the app's drawing and the shell's copy alike. The core now has
  ANGLE's device hold each pbuffer's mutex and lets go of it only while the
  shell copies a frame, which the shell does holding it (docs/ARCHITECTURE.md,
  "Keyed mutexes"). The same was true of every OpenGL ES view a Java app ever
  had here, none of which had been looked at on the phone. Not yet tried on
  the phone. Spotify's WebView
  then (packages 252 and 254) ended out of memory on an image of 126 MB that
  Chromium decodes and maps twice, in a 2 GB address space whose largest
  free stretch was 135 MB (docs/JAVA.md, "Out of memory"); the layer's
  changes for it (no shared memory view of the descriptor's own, the
  WebView's library at its own size) are not yet tried on a phone.
  **RenderNode and Picture** (2026-10-18; docs/JAVA.md, "Drawing"): display
  lists the core records and draws again with what each node has when it is
  drawn, as on Android, where each node had been a bitmap of its size, and
  Spotify, a Compose app, had ended with an `OutOfMemoryError` for one of
  1650 x 2560. Under qemu (the data app's `render-node` steps) nodes are
  drawn as their bitmaps were, pixel for pixel, children moved and made
  translucent without the parent recorded again, and 200 nodes of
  1440 x 2560 take 110 KB. On the phone (package 255, the same day) Spotify
  played, and showed its now-playing screen for a minute, with 14 to 44 KB
  of lists in up to 472 nodes. Its play button there was a white disc with
  no pause glyph. That is not the lists' doing: the button (the View form
  of Spotify's element, a disc drawing one glyph of its icon font, 224 px
  high under a scale of 0.46) is drawn straight onto the window, and on
  this PC the shell draws its glyph every way it draws, through a list and
  a node as well. Not known yet why the phone does not; the shell's scenes
  check a letter of that size under that scale for the phone to say.
  Not there: garbage collection (an app that animates lasts minutes); sound
  from Java; method
  handles; other apps (the
  package manager knows only the one running); Kotlin has run only as part of
  Device Info.
- **Sound from files.** OpenSL ES players fed PCM through a buffer queue, and AAudio output streams, are mixed; a player given a file or a URL (which would need MP3/Ogg decoding here) is refused. AAudio has no input streams.
- **The network on a phone.** On 2026-10-16 the HP Elite x3 passed the native
  network check (16 checks), Java loopback TLS tests, and external HTTP/HTTPS
  requests to example.com and Google with certificate verification. **TLS** is Conscrypt's
  (2026-10-14: `libjavacrypto.so` built for ARMv7 over Android 9's own
  `libssl.so`; docs/JAVA.md, "The security providers"): under qemu a TLS 1.2
  handshake on loopback and an https request through Android's HTTP client
  work, and the platform trusts Android 9's 137 certificate authorities.
  Build 222 also negotiates HTTP/2 ALPN through the Android 10 public socket
  APIs; see [the phone network investigation](PHONE-NETWORK.md). Not there: ancillary
  data over sockets (no descriptors passed), `AF_NETLINK` (an app asking the
  kernel for routes is told there is no such family). `ConnectivityManager`
  follows the phone's network since 2026-11-23 (docs/JAVA.md, "The phone's
  network"): no network, Wi-Fi or cellular, metered, validated or behind a
  captive portal, as Windows says it; not yet seen on a phone.
- **ETC1 textures** (see above).
- **Direct system calls outside the recognised loader patterns**, including newly generated JIT code. Recognised ARM/Thumb `svc 0` wrappers now dispatch through the Linux shims; literal-loaded `cacheflush`, raw errno and a 4-byte-aligned guest stack pass under qemu-arm. The Windows exception path still needs a phone run (ARCHITECTURE.md, "Direct system calls"). Code a protection unpacks at run time has them too: Mir Pay's and T-Bank's (`libgp.so`, `libprotector.ydsb.so`, one packer: docs/NFC.md, "Mir Pay", "T-Bank") make some 240 calls (`readlinkat` of `/proc/self/exe`, `openat`, `read`, `lseek`, `close`, `prctl`, `setrlimit`, `getpid`, `uname`...) by `svc` from anonymous memory they made executable, which no loader pattern sees: on 0.1.0.778 both ended at their start, reading through the null they kept for `r_debug`. Avito's fingerprint library has DexProtector's code do the same (`libdexprotector.*.so`), and on 0.1.0.799 the app ended writing to the status Windows answered with (`0xC000001C`). Those calls are made the core's (ARCHITECTURE.md, "Code an app writes into memory of its own"; under qemu T-Bank's then find `r_debug`), by rewriting each `svc` into the core's trap: by default each shaped as a system call stub's (`r7` set just before the `svc` and just after it), as all of theirs are; with the flag `written-svc` every one found, with `no-written-svc` none. That code takes a SipHash of itself and could see the change (T-Bank's does not get that far), and a phone's six hardware breakpoints cannot hold its 238 sites; but left as written it cannot work on Windows at all. An `svc` that Windows would make fault, or another way to see one without changing the code, is not known.
- **The on-screen keyboard**, the software `ANativeWindow_lock` path on a driver's window (a NativeActivity's; a `SurfaceView`'s has one).
- **Room.** A 32-bit process has 2 GB of addresses, and a big game wants more (see Unity above). On 0.1.0.836 Asphalt 9
  (Mesa) ended for want of 40 MB of them in one stretch with 238 MB free, and T-Bank's WebView with 115 MB free in
  stretches of 7 MB at most: DEX files viewed whole took 130 and 376 MB of them, Google Play services' in the app's process
  among them, and the WebView's tiles and decoded images 155 MB of graphics memory, which is addresses on the phones'
  driver. Since then (not yet seen on a phone): a DEX file is viewed without its code, half of it (docs/JAVA.md, "The code
  left out of a DEX file's view"; flag `dex-whole-views`); the WebView's graphics memory has a 32-bit process's budgets
  (docs/JAVA.md, "The graphics memory Chromium may take"; flag `webview-gpu-full`); 64 MB of addresses are kept in reserve
  for when they run short (docs/JAVA.md, "Addresses kept in reserve"; flag `no-address-reserve`); and the address map is in
  the log where Mesa's core found no room and where memory first runs critically short. World of Tanks Blitz (0.1.0.843,
  Mesa) ended in its hangar after the WebView of its ads came: its malloc grew from 107 to 270 MB in ten seconds, some
  200 MB of it was freed, the host's heap kept the addresses of its segments (229 MB more reserved in three seconds), and
  an `operator new` found no stretch with both reserves still kept. Now a block of malloc gets a reserve too, the first
  such blocks are said with who asked, the memory lines say who made the app's malloc's blocks and of what sizes, the
  census the heap's reserved part and the threads by name; the flag `malloc-map-from-<KB>` maps big blocks on their own
  (docs/JAVA.md, "A block of the app's malloc gets one too"). South Park (888), Subway Surfers (887) and T-Bank (836) ended
  in Chromium's own out-of-memory crash in the WebView of their ads (`libwebviewchromium.so+0x1f4c35a`). Since 2026-12-13 a
  fatal fault or abort() on a thread of one of the app's other processes ends that process alone, as on Android (the
  test app `isoproc`); the WebView's renderer in such a process of its own (Android 9's multiprocess WebView) is behind
  the flag `webview-multiprocess`: under qemu the test app `webview` passes with its renderer apart, ended
  (onRenderProcessGone) and started again (docs/JAVA.md, "The WebView", "What it took"); not seen on a phone yet. It does
  not give the renderer addresses of its own on a phone: an app's processes are scopes of one Windows process. Facebook (0.1.0.876, HP Elite x3) ended after two minutes
  of its feed on a 12 MB picture (`OutOfMemoryError: Bitmap 1520x2048`) with 365 MB free in stretches of 11 MB at most:
  pictures' pixels had come and gone among the heap's 1 MB segments at the bottom, each reserve had gone whole to one
  picture, and its 20 MB font was held six times over. Since then (not yet seen on a phone): bitmaps' pixels and the Java
  heap's large objects of 512 KB or more go at the top of the free addresses, a reserve gives such a block its top and
  keeps the rest (docs/JAVA.md, "Big blocks"; flag `big-blocks-low`); a bitmap is refused only after a collection and
  finalization; a font file is viewed, not read into arrays, and one face is made of it (docs/JAVA.md, "Font files").
  On 0.1.0.878 it kept going, but its largest free stretch fell from 790 MB to 75 in two minutes: the bottom of the
  addresses was full (the heap's 305 segments, 182 arenas of the Java heap for some 145 MB that lived, the threads'
  stacks, the graphics driver's 174 MB), and what came next of a megabyte went into the largest stretch from below,
  while 256 MB lay free in 84 stretches of 1 to 16 MB higher up. Since then (not yet seen on a phone) an arena goes into
  the smallest free stretch that holds it, the largest left out (docs/JAVA.md, "Where an arena goes"; flag `arenas-low`),
  and the runtime's tables (120 MB of it) are laid in chunks of 1 MB of their own placed so, out of the heap's segments
  (docs/JAVA.md, "And kept together, out of the host's heap"; flag `tables-in-heap`).
- **Apps protected by Google Play's PairIP** (`libpairipcore.so`: DevCheck, Knowunity, Earn to Die Rogue; GitHub issue
  20). As the app starts, PairIP's code (`ExecuteProgram`, plain ARM in DevCheck 6.65's library) sets
  `PR_SET_DUMPABLE` and `PR_SET_PTRACER_ANY` and forks -- `syscall(__NR_clone, 0, 0, 0, 0)`. The child takes
  `getppid()`, `PTRACE_ATTACH`es to its parent, waits for it to stop (passing any other signal on with `PTRACE_CONT`),
  copies words of the parent's memory with `PTRACE_PEEKDATA` and `PTRACE_POKEDATA` (two on 32-bit ARM, one 64-bit word
  on arm64) -- a value the parent worked out just before the fork, into a slot it reads right after -- detaches and
  exits with 0; the parent waits in `wait4(__WCLONE)` and kills a child that ended otherwise. When the fork or the attach
  fails, the parent says nothing and goes on with the slot empty. (A debugger attached first makes the attach fail: that
  is what it is for.) Knowunity 6.47.6's arm64 library does the same. Then it maps its own APK, reads
  `/proc/self/status` and `maps`, lists `/proc/self/map_files` and reads the link of its own code's mapping (all answered
  as Android answers them now; `map_files` was not there at all), reads 512 bytes of `/dev/urandom`, starts a thread,
  and its startup program (`assets/<name>`, read whole by `com.pairip.VMRunner` through `ZipFile` and handed to
  `executeVM`) goes on. Its Java side makes the app's Context first, by reflection, from
  `ActivityThread.mBoundApplication` and `ContextImpl.createAppContext` (there now too).

  Under qemu (DevCheck 6.65, armeabi-v7a) it then faults at `libpairipcore.so+0x60878`, an FNV-1a hash of a stretch of
  its program whose length, a signed 16-bit field, reads -634: past the program's end. It does so the same with
  `map_files` there or not, with the Context or without, and -- tried with a diagnostic not kept in the tree, under
  which `clone` with no flags forked the emulator and the child's `PTRACE_PEEKDATA` and `POKEDATA` were done on the
  parent's memory -- with the child doing its work and the parent's `wait4` seeing it exit with 0. So under qemu the
  fork is not the only thing in the way: something PairIP reads still differs from a phone's, or its timing (it reads
  the monotonic clock all along, and qemu is many times slower) takes the emulator for a debugger. Not found yet. (Its
  library is mapped from the split APK on Android where the manifest says `extractNativeLibs="false"`, as DevCheck's
  does; Megler names `lib/arm/libpairipcore.so`, which is Android's name only where the libraries are extracted, as
  Knowunity's are.)

  The fork itself cannot be had on a phone: Megler runs an app in one Windows process, Windows has neither fork nor
  ptrace, and a phone's app can start no process and reach no other process's memory. On desktop Windows a real child
  might be had (ntdll's `RtlCloneUserProcess` clones a process copy-on-write; the clone could be handed a handle to its
  parent with which to read and write its memory, and the parent wait for the clone's handle), if a packaged app may
  clone itself at all -- not known -- and if Megler's runtime can go on in a clone that has one thread, every other
  thread's locks held for good. Inside one process it could only be imitated (the child run first on the parent's
  thread, the memory it writes put back afterwards), which is fork in name only unless every page the child writes is
  tracked. Neither is done; the child's work is never done for it. The app's page says it is PairIP's
  (`core/src/apk/mg_apk.c`).
- C++ exceptions: on x86_64, arm64-v8a and x86 libc has the unwinder Android 11's exports
  (`_Unwind_RaiseException`, `_Unwind_Resume`, `_Unwind_Backtrace`...: `core/src/bionic/mg_unwind.c`, over
  the libraries' DWARF tables, its frames LLVM cursors to an app's own copy of LLVM's unwinder), which
  Microsoft Office's libraries import (issue #47); *proven* by `test_cxx_exceptions` (libt_cxx.so and
  libt_cxx_user.so, the NDK's libc++abi, a throw caught across the two with destructors between) on x64,
  x86 and arm64. On armeabi-v7a, whose tables are ARM's own, libc has only the lookup
  (`dl_unwind_find_exidx`) and no unwinder: a library that imports `_Unwind_Resume` from libc there still
  finds a stub.
- **ARM-to-Thumb translation** is not needed on the phone tried. It stays designed
  ([ARM-TO-THUMB.md](ARM-TO-THUMB.md)) for a phone whose probe says otherwise.
