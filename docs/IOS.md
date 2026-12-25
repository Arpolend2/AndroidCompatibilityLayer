# Megler for iOS

Megler runs Android apps and games on **iOS 6 and later** (32-bit, armv7: iPhone
3GS to iPhone 5c, iPad 2 to iPad 4 and mini, iPod touch 4 and 5, and the
64-bit devices up to iOS 10, which run 32-bit programs). It is a translation
layer, not an emulator: an app's own Android code (`armeabi-v7a`) runs
directly on the device's processor, and Megler stands in for Android around
it -- the dynamic linker, the C library, the NDK, the Java side the app
calls through JNI, OpenGL ES, sound and touch.

It is built from this repository, next to the Windows shell (`app/Megler`) and
Android's (`app/MeglerDroid`), from the same core (`core/`): the loader,
bionic, the NDK, the JNI world, the Dalvik runtime and the drivers are the same
C, so a change to the core reaches iOS with every other platform. What differs
is below the core (`core/src/host/mg_host_darwin.c`, `core/src/host/darwin/`),
between Android's calling convention and iOS's ([IOS-ABI.md](IOS-ABI.md)), and
the app around it (`app/ios`, `app/ios-helper`; the iOS shell's own test app,
`app/ios-tests`).

**A jailbreak is required.** An app's libraries are written into memory,
relocated and then executed; iOS runs only code covered by a signature
unless the kernel has been told otherwise, which is what a jailbreak does.

[IOS-STATUS.md](IOS-STATUS.md) says what has run on a device and what has
not.

## What can run

- APKs with 32-bit ARM code (`armeabi-v7a`, or `armeabi`).
- Apps built on NativeActivity, and Unity games (the drivers of Megler's core).
- OpenGL ES 2.0 (3.0 on an A7 or later with iOS 7+), through iOS's own OpenGL
  ES: Megler's EGL is made of EAGL (`app/ios/MGEGL.m`). PowerVR's PVRTC
  textures, which Android games for PowerVR devices carry, are the GPU's own.
- Sound through OpenSL ES and AAudio, out of RemoteIO.

## Using it

Install `packages/megler_*.deb` (Cydia, Filza, or `dpkg -i` over SSH). Put
APKs in `/var/mobile/Media/Megler` (iFunBox, iTools and Filza see that
folder), or open an APK in Megler from Safari or Mail. The first launch adds
a small demo. **Tests** runs the core's self-test on the device; its log is
`/var/mobile/Library/Megler/megler.log`.

One app runs per process (Android libraries cannot be unloaded): when it
ends, Megler says so and closes, and is opened again for the next.

## Building

Everything builds in WSL (Ubuntu) with Theos's iOS toolchain
(`~/theos/toolchain/linux/iphone`, clang 11) and the iPhoneOS 9.3 SDK; call
`wsl.exe` from PowerShell.

```
bash tools/build-guest.sh                # on Windows: the guest test libraries and the demo (LLVM clang)
bash tools/build-ios.sh [--install]      # in WSL: packages/megler_0.1.0-N_iphoneos-arm.deb
bash tools/ios-run-tests.sh              # in WSL: the core's tests on the device on USB
bash tools/ios-check-abi.sh              # in WSL: calls into iOS checked by both conventions
bash tools/ios-check-api-layout.sh       # in WSL: megler.h's structures laid out alike by both
bash tools/ios-android-root.sh           # in WSL: the Android root (tools/dvm-android-root.sh's) to the device
tools/build-tests.sh arm                 # the same core under qemu-arm, as every change to it is tested
```

The device is reached over USB through Apple Mobile Device Service:
`tools/ios-usbmux.py` is ssh's ProxyCommand (`tools/ios-device.sh`).

`tools/build-ios.sh` leaves its objects in WSL's own file system
(`~/megler-ios-build`, or `MEGLER_IOS_BUILD`) and the package in `packages/`.
Its optional parts come from this repository's `build/` folder as the other
builds leave them: SQLite (`build/sqlite`) and WebP (`build/webp`).

## Packages and updates

The package is a Debian package for Cydia, `megler_0.1.0-N_iphoneos-arm.deb`.
A release that carries it names it `Megler_<version>_iOS.deb`. The updaters of
the other platforms take their files by exact name -- Windows'
`Megler_<version>_<suffix>.appx` or `.msix` (`app/Megler/ui/Ota.cpp`),
BlackBerry 10's `Megler_<version>_BB10.bar` -- so none of them takes it
([RELEASES.md](RELEASES.md)).
