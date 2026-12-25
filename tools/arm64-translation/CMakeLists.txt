cmake_minimum_required(VERSION 3.20)
project(MeglerArm64Probe LANGUAGES C CXX)

if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "The ARM64 probe targets Windows x64")
endif()

set(DYNARMIC_SOURCE_DIR "" CACHE PATH "Path to a Dynarmic source checkout with submodules")
if(NOT EXISTS "${DYNARMIC_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "Set DYNARMIC_SOURCE_DIR to the Dynarmic checkout")
endif()

# Match Megler's package targets so the DLL carries no dependency on VCLibs.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(DYNARMIC_FRONTENDS A64)
set(DYNARMIC_TESTS OFF)
set(DYNARMIC_USE_BUNDLED_EXTERNALS ON)
set(DYNARMIC_ENABLE_NO_EXECUTE_SUPPORT ON)
add_subdirectory("${DYNARMIC_SOURCE_DIR}" dynarmic)

# Keep the JIT within the AppContainer API partition on both test and Xbox builds.
# Dynarmic uses Xbyak CPUID feature detection but never queries processor-group topology.
target_compile_definitions(dynarmic PRIVATE WINAPI_FAMILY=WINAPI_FAMILY_APP XBYAK_CPU_CACHE=0)

add_library(megler-arm64-core STATIC core_runtime.cpp guest_elf.cpp core_bridge.cpp graphics_bridge.cpp java_graphics_bridge.cpp media_bridge.cpp
    core_network.cpp win32_sockets.c ../../core/src/host/mg_host_frame.c)
target_include_directories(megler-arm64-core PUBLIC ../../core/src ../../core/include)
target_compile_features(megler-arm64-core PUBLIC cxx_std_20)
target_compile_definitions(megler-arm64-core PRIVATE WINAPI_FAMILY=WINAPI_FAMILY_APP)
target_link_libraries(megler-arm64-core PUBLIC dynarmic WindowsApp bcrypt ws2_32 iphlpapi)

add_library(megler-arm64-runtime SHARED runtime_api.cpp)
target_compile_definitions(megler-arm64-runtime PRIVATE MEGLER_ARM64_EXPORTS)
target_link_libraries(megler-arm64-runtime PRIVATE megler-arm64-core)

add_executable(megler-arm64-probe probe.cpp)
target_link_libraries(megler-arm64-probe PRIVATE megler-arm64-core megler-arm64-runtime)
option(MEGLER_ARM64_TEST_NATIVE_GFX "Build the player renderer into the probe to verify translated Java text" OFF)
if(MEGLER_ARM64_TEST_NATIVE_GFX)
    target_sources(megler-arm64-probe PRIVATE ../../app/Megler/player/GfxHost.cpp)
    target_include_directories(megler-arm64-probe PRIVATE ../../app/Megler)
    target_compile_definitions(megler-arm64-probe PRIVATE MEGLER_ARM64_TEST_NATIVE_GFX)
    target_link_libraries(megler-arm64-probe PRIVATE d2d1 dwrite d3d11 dxgi ole32)
endif()

option(MEGLER_ARM64_TEST_NATIVE_MEDIA "Build Media Foundation hosts into the ARM64 probe" OFF)
set(MEGLER_ARM64_CPPWINRT_DIR "" CACHE PATH "Windows SDK cppwinrt include folder for native media tests")
if(MEGLER_ARM64_TEST_NATIVE_MEDIA)
    if(NOT MEGLER_ARM64_TEST_NATIVE_GFX OR NOT EXISTS "${MEGLER_ARM64_CPPWINRT_DIR}/winrt/base.h")
        message(FATAL_ERROR "Native media probes require MEGLER_ARM64_TEST_NATIVE_GFX and MEGLER_ARM64_CPPWINRT_DIR")
    endif()
    target_sources(megler-arm64-probe PRIVATE media_probe_host.cpp ../../app/Megler/player/CodecHost.cpp
        ../../app/Megler/player/MediaHost.cpp ../../app/Megler/shell/Strings.cpp)
    target_include_directories(megler-arm64-probe PRIVATE "${MEGLER_ARM64_CPPWINRT_DIR}")
    target_compile_definitions(megler-arm64-probe PRIVATE MEGLER_ARM64_TEST_NATIVE_MEDIA)
    target_link_libraries(megler-arm64-probe PRIVATE mfplat mfreadwrite mfuuid)
endif()

enable_testing()
add_test(NAME megler-arm64-probe COMMAND megler-arm64-probe)


set(MEGLER_ARM64_CLANG "" CACHE FILEPATH "Clang executable that can link an AArch64 Android shared object")
if(MEGLER_ARM64_CLANG)
    set(guest_source "${CMAKE_CURRENT_SOURCE_DIR}/guest-fixture.c")
    set(guest_elf "${CMAKE_CURRENT_BINARY_DIR}/libmegler-arm64-fixture.so")
    add_custom_command(
        OUTPUT "${guest_elf}"
        COMMAND "${MEGLER_ARM64_CLANG}" --target=aarch64-linux-android21 -fuse-ld=lld
                -fPIC -nostdlib -shared -O2 -fvisibility=hidden
                -Wl,--hash-style=sysv,--pack-dyn-relocs=none,-soname,libmegler-arm64-fixture.so
                -o "${guest_elf}" "${guest_source}"
        DEPENDS "${guest_source}"
        VERBATIM
    )
    add_custom_target(megler-arm64-fixture DEPENDS "${guest_elf}")
    add_dependencies(megler-arm64-probe megler-arm64-fixture)
    add_test(NAME megler-arm64-elf COMMAND megler-arm64-probe "${guest_elf}")
endif()

set(MEGLER_ARM64_FORK_APK "" CACHE FILEPATH "Optional ARM64 NativeActivity fixture APK for fork and wait")
set(MEGLER_ARM64_FORK_ANDROID_ROOT "" CACHE PATH "Optional Android ARM64 system files for the fork fixture")
set(MEGLER_ARM64_AUDIO_APK "" CACHE FILEPATH "Optional ARM64 NativeActivity fixture APK for AAudio")
set(MEGLER_ARM64_CONTROLS_APK "" CACHE FILEPATH "Optional ARM64 NativeActivity fixture APK for the player controls test")
set(MEGLER_ARM64_LAUNCH_APK "" CACHE FILEPATH "Optional ARM64 NativeActivity fixture APK for the launch test")
set(MEGLER_ARM64_TEST_APK "" CACHE FILEPATH "Optional ARM64 fixture APK with package org.megler.test.arm64bridge")
set(MEGLER_ARM64_CORE "" CACHE FILEPATH "Optional ARM64 Megler core to exercise")
set(MEGLER_ARM64_EXAMPLE_APK "" CACHE FILEPATH "Optional upstream android-native-example APK")
set(MEGLER_ARM64_GLUE_APK "" CACHE FILEPATH "Optional threaded NDK fixture APK for the NativeActivity test")
set(MEGLER_ARM64_GRAPHICS_APK "" CACHE FILEPATH "Optional ARM64 NativeActivity fixture APK for the EGL test")
set(MEGLER_ARM64_ANGLE_DIR "" CACHE PATH "Directory containing the x64 ANGLE DLLs")
set(MEGLER_ARM64_MEDIA_APK "" CACHE FILEPATH "Optional APK built from fixtures/media/Main.java and the test media assets")
set(MEGLER_ARM64_MEDIA_ROOT "" CACHE PATH "ARM64 Android root for the media test")
if(MEGLER_ARM64_TEST_NATIVE_MEDIA AND MEGLER_ARM64_MEDIA_APK AND MEGLER_ARM64_MEDIA_ROOT AND MEGLER_ARM64_CORE)
    add_test(NAME megler-arm64-media COMMAND megler-arm64-probe --java-media
        "${MEGLER_ARM64_CORE}" "${MEGLER_ARM64_MEDIA_APK}" "${MEGLER_ARM64_MEDIA_ROOT}" ARM64_MEDIA_FILE_OK)
    set_tests_properties(megler-arm64-media PROPERTIES TIMEOUT 35)
endif()
set(MEGLER_ARM64_MESA_DIR "" CACHE PATH "Optional Mesa D3D12 DLL directory for the OpenGL ES 3.1 compute probe")
if(MEGLER_ARM64_MESA_DIR)
    add_test(NAME megler-arm64-graphics-compute COMMAND megler-arm64-probe --graphics-compute "${MEGLER_ARM64_MESA_DIR}")
    set_tests_properties(megler-arm64-graphics-compute PROPERTIES ENVIRONMENT "GALLIUM_DRIVER=d3d12" TIMEOUT 10)
    if(MEGLER_ARM64_CORE AND MEGLER_ARM64_GRAPHICS_APK)
        add_test(NAME megler-arm64-graphics-mesa COMMAND megler-arm64-probe --graphics-mesa
            "${MEGLER_ARM64_CORE}" "${MEGLER_ARM64_GRAPHICS_APK}" "${MEGLER_ARM64_MESA_DIR}")
        set_tests_properties(megler-arm64-graphics-mesa PROPERTIES ENVIRONMENT "GALLIUM_DRIVER=d3d12" TIMEOUT 15)
    endif()
endif()
if(MEGLER_ARM64_CORE AND MEGLER_ARM64_GRAPHICS_APK AND MEGLER_ARM64_ANGLE_DIR)
    add_test(NAME megler-arm64-graphics COMMAND megler-arm64-probe --graphics
        "${MEGLER_ARM64_CORE}" "${MEGLER_ARM64_GRAPHICS_APK}" "${MEGLER_ARM64_ANGLE_DIR}")
    add_test(NAME megler-arm64-graphics-direct COMMAND megler-arm64-probe --graphics-direct
        "${MEGLER_ARM64_CORE}" "${MEGLER_ARM64_GRAPHICS_APK}" "${MEGLER_ARM64_ANGLE_DIR}")
    add_test(NAME megler-arm64-graphics-rejected-target COMMAND megler-arm64-probe --graphics-rejected-target
        "${MEGLER_ARM64_CORE}" "${MEGLER_ARM64_GRAPHICS_APK}" "${MEGLER_ARM64_ANGLE_DIR}")
endif()
if(MEGLER_ARM64_CORE AND MEGLER_ARM64_GLUE_APK AND MEGLER_ARM64_ANGLE_DIR)
    add_test(NAME megler-arm64-native-glue COMMAND megler-arm64-probe --native-glue
        "${MEGLER_ARM64_CORE}" "${MEGLER_ARM64_GLUE_APK}" "${MEGLER_ARM64_ANGLE_DIR}")
endif()
if(MEGLER_ARM64_CORE AND MEGLER_ARM64_EXAMPLE_APK AND MEGLER_ARM64_ANGLE_DIR)
    add_test(NAME megler-arm64-native-example COMMAND megler-arm64-probe --native-example
        "${MEGLER_ARM64_CORE}" "${MEGLER_ARM64_EXAMPLE_APK}" "${MEGLER_ARM64_ANGLE_DIR}")
endif()
if(MEGLER_ARM64_CORE)
    if(MEGLER_ARM64_FORK_APK)
        add_test(NAME megler-arm64-fork COMMAND megler-arm64-probe --fork "${MEGLER_ARM64_CORE}"
            "${MEGLER_ARM64_FORK_APK}" "${MEGLER_ARM64_FORK_ANDROID_ROOT}")
    endif()
    add_test(NAME megler-arm64-core COMMAND megler-arm64-probe --core "${MEGLER_ARM64_CORE}")
    add_test(NAME megler-arm64-core-init COMMAND megler-arm64-probe --init "${MEGLER_ARM64_CORE}")
    if(MEGLER_ARM64_LAUNCH_APK)
        add_test(NAME megler-arm64-native COMMAND megler-arm64-probe --launch "${MEGLER_ARM64_CORE}" "${MEGLER_ARM64_LAUNCH_APK}")
    endif()
    if(MEGLER_ARM64_AUDIO_APK)
        add_test(NAME megler-arm64-audio COMMAND megler-arm64-probe --audio "${MEGLER_ARM64_CORE}" "${MEGLER_ARM64_AUDIO_APK}")
    endif()
    if(MEGLER_ARM64_CONTROLS_APK)
        add_test(NAME megler-arm64-controls COMMAND megler-arm64-probe --controls "${MEGLER_ARM64_CORE}" "${MEGLER_ARM64_CONTROLS_APK}")
    endif()
    if(MEGLER_ARM64_TEST_APK)
        add_test(NAME megler-arm64-core-apk COMMAND megler-arm64-probe --apk "${MEGLER_ARM64_CORE}" "${MEGLER_ARM64_TEST_APK}")
    endif()
endif()
