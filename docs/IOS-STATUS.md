# Status

What has been seen working, and where. "Device" means an iOS device; nothing
is claimed for one until it has run there.

## 2026-10-28: the first day

**Built, not yet run on a device.** The test device (an iPad 2 with iOS 6.1,
jailbroken) was not connected.

- The core builds for armv7 / iOS 6 with Android's calling convention
  (docs/IOS-ABI.md): the command-line tests (`tools/ios-run-tests.sh`, 2.6 MB) and
  the app (`tools/build-ios.sh`, a 1.3 MB .deb).
- `tools/ios-check-abi.sh`: 232 functions of iOS called from the core, none
  whose arguments the two conventions place differently.
- `tools/ios-check-imports.py`: the program imports 411 symbols, none of those
  known to have come after iOS 6.
- The shared core still passes where it came from: megler-ios's tools/linux-tests.inner.sh
  (gcc, qemu-arm; now `tools/build-tests.sh arm`): 2332 checks, 1 failed -- `add_fixtures` of the Dalvik
  runtime's tests, whose DEX fixtures Megler's tools/build-dvm-fixtures.sh
  makes and this repository does not have yet; nothing this port changed.
- ETC textures where the GPU has none (iOS's OpenGL ES 2, PowerVR SGX): decoded
  in the core and given as RGB 565 or RGBA8, and the app told
  GL_OES_compressed_ETC1_RGB8_texture (ndk/mg_gltex.c, iOS only). On OpenGL ES
  3 an ETC1 level goes as ETC2 RGB8. Not yet seen on a device.
- A guest test of r9 across calls into the host (`t_r9_kept`, in
  core/tests/guest/t_basic.c): on Linux it passes by itself; on iOS it is
  what the entry stubs are for.

## 2026-10-28: the first runs on a device

iPad 2 (iPad2,2), iOS 6.1.3, PowerVR SGX 543, jailbroken; over USB.

- The core's tests (`tools/ios-run-tests.sh`): **2332 checks, 1 failed**, the
  same one as under qemu (the Dalvik tests' DEX fixtures). Executable memory,
  guest libraries in Thumb and ARM mode, the guest thread pointer (pthread key
  through TPIDRURO), r9 across calls into the host, threads, signals, sockets,
  files. The first run's 37 other failures were Darwin's differences, fixed
  (fdopendir, EISDIR, POLLHUP, ping sockets, executable shared memory).
- The app (`tools/ios-play.sh`): Megler opens, the demo (NativeActivity,
  OpenGL ES 2, OpenSL ES) runs at **60 frames a second** at 768x1024 and its
  frames are right (build/play/shots: upright, colours in order), sound
  buffers go to RemoteIO at the rate they are played. Seen by me through
  frames written by the flag `shots`; not yet looked at or listened to by a
  person.
- Leaving with Home and coming back: the app's drawing is held while Megler is
  not in front, and goes on at 60 frames a second after; no crash.

What it took (each in app/ios, said where it is done):

- `[CATransaction flush]` after each frame: the app draws on a thread with no
  run loop, where the present's transaction was never committed; three
  frames, then one a second.
- r9 kept on the layer's own threads: a thread is given its guest block before
  it first runs guest code (`mg_code_entry`); the demo's sound callback
  faulted writing through r9.
- The window's focus given to the core (`megler_set_focused`).
- No OpenGL shader cache: an app in /Applications has it in the shared
  Caches, and iOS kills an app suspended while holding its lock (0xdead10cc).

## 2026-10-28: an app written in Java (AIDA64 2.22, armeabi-v7a)

Runs on the iPad 2: the Dalvik runtime on Android 9's libcore and its
natives (libjavacore, libopenjdk, ICU, conscrypt), Megler's framework built
here (tools/build-framework.sh), the app's own native libraries. Its window
is drawn by app/ios/MGGfx.m -- Android's Canvas on CoreGraphics, its text
with CoreText in Android's Roboto, image files through ImageIO -- and shown
from the pictures the core composes (present_pixels), its GLSurfaceView's
frames composed under the views. Two panes, the dark theme, Russian text
(the device's language and time zone are given to the core). The Android
root is put on the device by tools/ios-android-root.sh (66 MB, no WebView).

Slow: the first layout takes about 6 seconds (the interpreter runs at ~14 M
instructions a second on an A5), later screens about 2; the process holds
~105 MB. Not yet tried by a person.

Not yet tried: touch by a person, sound by ear, a real game (Unity).

## 2026-10-28: what the Windows 10 Mobile shell gives a Java app

Ported from the W10M shell (app/Megler), each on iOS's own
frameworks, and checked on the iPad 2 with the Java test apps
(tools/build-test-app.sh, put in /var/mobile/Media/Megler/.tests) driven by
the unattended-run flags px-S-X-Y, key-S-C and text-S-WORD
(tools/ios-play.sh takes them as steps):

- Keyboard (MGKeyboard.m): demos.apk's Typing screen got text, a number with
  a decimal point, Done and Next; the field's kind picks iOS's keyboard type
  and Return key, its height goes to the core.
- Status bar and insets, links, sharing, installing and launching an APK,
  now-playing and the remote-control keys, location, battery (MGSystem.m).
  Location asks with requestWhenInUseAuthorization on iOS 8 and later;
  not yet seen answering an app, since the test app does not ask.
- MediaCodec (MGCodec.m): H.264 by VideoToolbox, which iOS 6.1 already has
  as a public framework; AAC and MP3 by AudioConverter; no H.265 on 32-bit
  ARM. data.apk's codec steps pass but codec-mp3, which counts one block
  more than frames: Apple's MP3 decoder holds back its 529-frame delay and
  will not be told not to ('prop'); the sound and its times are right.
- Films and sounds in files (MGMedia.m, AVAssetReader): MediaPlayer with
  M4A and OGG played to the end.
- Cameras (MGCamera.m, AVFoundation): both found, the back one streams
  1280x720 NV12 to the preview. The camera test app's steps that expect the
  test shell's 320x240 stand-in fail here, as they should.
- Name servers: dnsinfo.h's DNS_PTR unions laid out as iOS's ABI has them
  (every resolver read as having none before).

data.apk: 111 steps ok; the six that fail expect the test shell's own
answers (its accent colour, no cameras, a set location, a list of the
phone's apps) or are codec-mp3.

## 2026-10-29: the rest of the W10M shell

Each checked on the iPad 2 (the commits say how):

- Apps in several APKs (.apks, .xapk, .apkm) unpacked in the library into
  X.apk and X.apk.splits; the splits test app ran from both bundles.
- The device's folders in the apps' storage (MGStorage.m): DCIM to read;
  Download, Documents, Music, Movies, Pictures in /var/mobile/Media/Megler.
  The checks' page: storage 123 checks and net 16, none failed.
- Settings, Megler's and each app's own: surface size (renderCap), language
  and region, location (or a place set by hand), light or dark, accent.
- The app page: Add to Home Screen, Settings, Clear data, Remove.
- The device's apps for launchers (phone-apps, apps_dir); microG and the
  services framework given to apps when the library has them (not tried:
  no microG APK on the device yet).
- Every APK an app of its own, as on W10M (MGSeparateApps.m): Megler is the
  library, and /Applications/Megler-<package>.app (Megler's executable through
  a link, the app's name, icon, bundle id and URL scheme) runs the APK at once
  in a process of its own, beside Megler and the other apps. Same data folder,
  so the same app data and one shared storage for all. Made and taken away by
  app/ios-helper/megler-helper.c (setuid root) and uicache: the icons come
  without a respring. Seen on the iPad 2: six apps made from the library,
  AIDA64 and Cool Reader run from their own; Megler's library ran beside.
  (The web clips of the day before are gone: iOS 6.1 showed them only after
  a respring.)
- A Java app whose media session plays is heard in the background
  (UIBackgroundModes audio, Playback): Megler was seen running 30 s in the
  background. Not yet seen: the lock screen's controls reaching the app in
  the background (Activator's play/pause went elsewhere).

Not ported: the W10M shell's AppX making (megler_appx_*: Windows only), its
Device Portal installer, and the three-tap menu (Back held gives it here).

## 2026-12-18: the codex core (4a49aed6)

The core is codex/microg-classloaders at 4a49aed6, the day's commits included (then megler-ios's core/UPSTREAM), with the
iOS changes merged three ways. Seen on the iPad 2:

- The core's tests: **6286 checks, 2 failed** -- the Dalvik tests' DEX fixtures (as before) and once a select of a
  loopback socket and a pipe that returned with the pipe alone (it passed in the four runs before). What it took, each
  in a commit of its own:
  - iOS starts threads with FPSCR's FZ and DN set: cleared at the core's entries, the caller's put back.
  - iOS 6's sigreturn puts back neither the VFP registers nor FPSCR: the signal handlers keep all of them
    (mg_call_signal). A guest's loop holding a value in s0 across an interruption had ended early.
  - iOS 6 ignores SA_ONSTACK (SIGILL and SIGBUS ran on the thread's own stack): memory given back with madvise stays
    readable and writable, zero, as Linux's MADV_DONTNEED, so that no fault is due on a page the kernel cannot write.
  - Entries that keep r9 for EGL's turn thunks (code made at run time) and libart.so's OpenCommon; mg_host_caller
    for the shims that ask who called them.
  - The svc way out of Go's ARM code reads the thread pointer with TPIDRURO's low bits cleared (the A5's second core).
  - A file handle's locks bind the other handles of this process (SQLite's connections), as Linux's OFD locks.
  - Sockets: a refused connection is writable; datagram ports shared by SO_REUSEADDR (Darwin's SO_REUSEPORT).
  - A foreign folder listed with its stats in one call (F_GETPATH).
  - (Then) no libraries' code shared between scopes: Mach's copy of a section is a snapshot, and the codex core fills a
    text after its views are made. Done the next day, below.
- The app (package 0.1.0-52) with the codex framework (tools/ios-android-root.sh): the demo at 60 frames a second,
  AIDA64, Cool Reader, MAX (its phone number page), V4K (its news page, "access token has expired"), MobiOffice (its
  home page), each in a process of its own (MGSeparateApps.h), no crash report.
- The device's sensors (MGSensors.m, CoreMotion): AIDA64 lists five, and reads them.
- Sent to the background, an app writes its files out and lets its databases go (megler_settle_*).

## 2026-12-19: libraries' code shared, the microphone, the screen, the system's questions

Seen on the iPad 2:

- Libraries' code shared between an app's processes (ld/mg_ld_text.c's texts): a view of a section is the section
  itself, and a part given write access is made the process's own in place first (vm_map's copy over it,
  VM_FLAGS_OVERWRITE). The core's tests: **6362 checks, 1 failed** (the DEX fixtures), the shared-text tests among them
  ("540 KB of text shared with scope 60's copy").
- The microphone (MGAudio.m, an AudioQueue): AudioRecord at 16 kHz mono heard the room (app/ios-tests/hosts).
- The screen (MGPlayerViewController.m, megler_display_host): the app's orientation turns the iPad, and every turn
  gives the app its new surface and rotation as a configuration change (the screen test app's onConfigurationChanged at
  1024x768, rotation 1; AIDA64 relaunched upright and on its side); brightness and staying on while the app is in front.
- Permissions, the picker and the camera, an app uninstalled, adb's question (MGAsk.m, MGPicker.m): with a person
  answering, the permissions granted, a file picked from /sdcard's browser copied for the app, megler.test.hello
  uninstalled and gone from the phone's apps and the home screen. Then by the script (tools/ios-play.sh's pick- and
  answer- steps): the file picked read by the app; the camera's photo given as a picture; /sdcard/Download given as a
  document tree with its entries; an uninstall declined; adb's question asked of a computer's adb (connected over USB
  through usbmuxd) and allowed once, then adb shell ran.
- Another app started out of sight for an app's request (MGBackground.m, megler_system_host.background_app): with the
  core's lvlclient and its stand-in Play Store (com.android.vending), the client stayed in front, the Play Store was
  launched suspended by SpringBoard, took the visit in 4.4 s, answered five licence checks as the app's calls, and ended
  when the visit was let go.
- iOS 6 traps: the device locks while an app no longer keeps it on, and an app opened then starts in the background
  (tools: Activator's libactivator.lockscreen.dismiss unlocks it).

## 2026-12-19: one repository, one core

Megler for iOS is built from this repository now, from the core every other platform has (codex c7c3af7f with the iOS
changes on it, each a commit of its own), and no longer from a copy that fell behind (megler-ios). Seen on the iPad 2
with it:

- The core's tests: **11743 checks, 0 failed** -- the first run with the Dalvik tests' DEX fixtures, which megler-ios
  never had, and which found two things:
  - Java's remainder of doubles was wrong: iOS 6's fmod(x, x) is not 0 for an x near DBL_MAX. fmod is the core's own on
    iOS (core/src/host/mg_ios_libm.c), for the interpreter, the JIT and Android code alike.
  - The JIT cache's checks of a file changed under the run expect code run from the file's view, which iOS has none of
    (mg_file_map_code): left out there.
- The stubs' blob (core/src/arm/mg_stubs_blob.h) had been left as the core had it before the iOS port: the 64-bit
  division stubs kept no r9, and guest code that held a value in r9 across a division lost it (the AAudio test faulted
  with r9 = 0). Assembled again from mg_stubs.S (tools/gen-stubs.sh).
- The app, package 0.1.0-60, built by tools/build-ios.sh from this tree, with this tree's framework
  (tools/build-framework.sh, then tools/ios-android-root.sh): AIDA64 shows its System page, the demo draws at 60 frames
  a second, Cool Reader opens its reader and turns the iPad upright; no fault, no crash report.
- The same tree on the other systems: tools/build-tests.sh win and arm pass; the touched core files compile for Linux
  (gcc), Android (clang, API 19) and QNX (qcc).
