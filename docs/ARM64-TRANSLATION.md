# ARM64 Translation in Megler on x64

Current implementation and local test status as of December 4, 2026.

## What Megler runs

Megler itself is an x64 executable on Windows Desktop and Xbox. When an APK offers compatible Android x86_64 libraries, Megler prefers native execution. When a compatible APK requires ARM64 libraries, Megler can launch an AArch64 Android core under Dynarmic inside the x64 process. This supports NativeActivity apps and Java apps that load native libraries through JNI, provided the Megler package includes the required ARM64 Android runtime.

Dynarmic translates the AArch64 machine code in Android ELF files. The ARM64 Megler core, the Android environment, and the APK's native libraries share the same guest ABI. Java classes still execute in Megler's Java/Dalvik runtime. A Java app can load an ARM64 shared library with `System.loadLibrary`, execute `JNI_OnLoad`, invoke a native method, and receive its return value or a callback into Java. The current implementation uses Dynarmic and a separate ARM64 core. Houdini and libndk_translation are alternative Android Native Bridge providers outside this implementation.

## ABI selection, Play Store, and APPX conversion

When the translator is included, the x64 Android environment advertises `x86_64,arm64-v8a` for APK selection. The installer prefers x86_64 libraries and can fall back to ARM64 in a standalone APK or a bundle with splits. Package analysis and split handling remain part of the normal installation process. Compatible apps can also be converted to individual APPX packages through Megler's normal workflow. The APPX uses an x64 Windows host, and translation takes place when the APK launches.

Advertising ARM64 is one part of Play Store selection. Catalog visibility, availability by device and account, and installation directly through Google Play still need validation in the target environment. The OpenTTD test explicitly forced ARM64 execution with a F-Droid APK that also includes other ABIs.

## Components

| Component | Responsibility |
| --- | --- |
| `app/Megler/shell/Arm64Runtime.cpp` | Checks whether the translation components are available, determines whether an app can launch, and connects the translator to the player's window, controls, audio, and keyboard. |
| `core/include/megler_arm64_runtime.h` | Defines the contract between the x64 player and the translator DLL. The current launch ABI is 8. |
| `tools/arm64-translation/runtime_api.cpp` and `core_runtime.cpp` | Receive the player configuration, load the ARM64 core, and forward session events. |
| `guest_elf.cpp`, `guest_cpu.h`, and `guest_scheduler.h` | Map ELF images, resolve relocations, run A64 code through Dynarmic, and schedule guest threads. |
| `core_bridge.cpp` | Bridges host services, arguments, and buffers between the Android guest and Windows. |
| `graphics_bridge.cpp` and `java_graphics_bridge.cpp` | Connect EGL and OpenGL ES to the x64 graphics driver and Java drawing to the Windows renderer. |
| `core/framework-overlay/megler/Abis.java` | Exposes the supported ABIs to the Android environment. |

The guest uses its own virtual addresses and import thunks to call host functions. The translator checks buffer bounds and permissions before forwarding calls. Worker stacks occupy a separate address range from the guest heap. The current configuration limits total mapped guest memory to 640 MiB, individual heap blocks to 128 MiB, and guest worker contexts to 192. Worker stacks count toward the same memory limit. The scheduler shares execution time between guest threads and exposes suspended thread registers to Java's garbage collector.

The graphics bridge forwards supported EGL and OpenGL ES operations to x64 ANGLE and delivers pixels to the player. Java drawing uses the Windows renderer, with Direct2D and DirectWrite exercised by the text tests. Tests also exercised touch, focus, pause, resize, text entry, Backspace, and `System.exit`. The graphics bridge covers a subset of OpenGL ES operations. The translated network bridge uses Megler’s Winsock backend for sockets, DNS and interface queries. DNS lookups run off the guest scheduler. The Windows player supplies its network profile at launch. Translated apps verified name resolution, TCP transfer and shutdown, and an HTTPS GET using the Android TLS stack on the Windows desktop.

## Building and packaging

1. Use Visual Studio 2022 with the x64 C++ tools, CMake, Boost, and the Android NDK for the guest core. Prepare Dynarmic with its submodules at revision `a46601580d5512d324104f985b5f0209dc980ddc` and apply `tools/arm64-translation/dynarmic-windows-wx.patch`. The patch adapts executable JIT memory to AppContainer APIs and separates writable and executable states.
2. Configure the CMake project in `tools/arm64-translation` for x64 with `DYNARMIC_SOURCE_DIR` and `BOOST_ROOT`. Build the Release target `megler-arm64-runtime` in `build/arm64-probe`.
3. For Java apps, prepare the framework and ARM64 Android libraries using `tools/build-framework.sh`, `tools/android9-natives.sh arm64-v8a`, and `tools/dvm-android-root.sh --abi arm64-v8a`. This requires the NDK, JDK, Android SDK components used by the project tools, and the Android 9 system image.
4. The local `Desktop|x64` and `Xbox|x64` configurations look for the Release DLL at `build/arm64-probe/Release/megler-arm64-runtime.dll`. Override the path with the `MeglerArm64RuntimeDll` MSBuild property. `tools/build-appx.sh` run by itself takes the DLL only when `MEGLER_ARM64_RUNTIME_DLL` names it, so Megler's release packages have no translator.
5. When the DLL is available, the packaging script builds and stages `megler-core-arm64.so`. When libcore staging is enabled, it also includes the `android-arm64` root with the available dependencies. Translated apps store their data under `LocalState/arm64-translation`.

See [the translation probe README](../tools/arm64-translation/README.md) for the CMake commands and optional test suite parameters. This integration applies to x64 hosts. Megler's native ARM configurations do not use the translation DLL.

## Verified behavior

- The local ARM64 suite passed all 11 tests, covering CPU execution, memory access and page protection, ELF loading, core initialization, NativeActivity, ANGLE, audio, and player events.
- Java tests confirmed a round trip from Java through ARM64 JNI and back, text rendering, keyboard input, and exit through `System.exit(0)`.
- OpenTTD 14.1.rev128 executed `JNI_OnLoad` and `SDL_main` in ARM64. In the interactive Windows x64 test, the menu opened, touch input activated **New Game**, the game generated a 256×256 map, and the zoom control responded during gameplay. Frame-rate samples after entering the map were about 6–8 FPS at 960×540.
- Caching guest memory region lookups reduced the median from 273 ms to 89 ms in an isolated benchmark of 20 million accesses. OpenTTD startup still took more than a minute in the measured runs.
- A texture upload failure after releasing the current EGL context was reproduced and fixed. The isolated graphics test passed with the fix. Stopping OpenTTD through the probe still exceeded the shutdown deadline.

## Current limitations and diagnostics

The desktop test established that an offline OpenTTD session is playable through the translator. Broader app compatibility, Play Store catalog behavior, clean shutdown in OpenTTD, and deployment and execution on a physical Xbox still need validation or additional work. The local DLL was updated for both x64 Visual Studio configurations. These tests did not generate an APPX.

Use `megler-arm64-probe.exe --java <ARM64 core> <APK> <ARM64 Android root> [log marker]` to isolate Java and JNI startup. To test the graphics path of a real APK, configure `MEGLER_ARM64_TEST_NATIVE_GFX=ON` and use `--android-app <ARM64 core> <APK> <ARM64 Android root> <x64 ANGLE directory> [log marker]`. The probe reports missing imports, memory faults, presented frames, and guest thread state on timeout. In the Megler player, translator messages carry the `arm64:` prefix.

