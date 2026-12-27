cmake_minimum_required(VERSION 3.12)
project(AndroidCompatibilityLayer LANGUAGES C CXX)

find_program(ACL_CCACHE_EXECUTABLE NAMES ccache)
if(ACL_CCACHE_EXECUTABLE)
    foreach(lang C CXX)
        if(NOT DEFINED CMAKE_${lang}_COMPILER_LAUNCHER)
            set(CMAKE_${lang}_COMPILER_LAUNCHER "${ACL_CCACHE_EXECUTABLE}")
        endif()
    endforeach()
    message(STATUS "Compiler cache available: ${ACL_CCACHE_EXECUTABLE}")
else()
    message(STATUS "ccache not found; using any explicitly configured compiler launchers")
endif()

option(ANDROID_COMPATIBILITY_LAYER_BUILD_TEST_TARGETS "Generate optional test targets" ON)

set(APP_ID ru.androidcompatibilitylayer.appmanager)
set(MANAGER_SPEC "${CMAKE_CURRENT_SOURCE_DIR}/rpm/ru.androidcompatibilitylayer.appmanager.spec")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${MANAGER_SPEC}")
foreach(field Version Release)
    file(STRINGS "${MANAGER_SPEC}" manager_field REGEX "^${field}:[ \t]*")
    if(NOT manager_field MATCHES "^${field}:[ \t]*([0-9][A-Za-z0-9._+~^]*)[ \t]*$")
        message(FATAL_ERROR "The manager RPM spec must contain a literal ${field}")
    endif()
    set(MANAGER_${field} "${CMAKE_MATCH_1}")
endforeach()
file(STRINGS "${MANAGER_SPEC}" native_runtime_abi_line REGEX "^%global acl_native_runtime_abi ")
if(NOT native_runtime_abi_line MATCHES "^%global acl_native_runtime_abi ([1-9][0-9]*)$")
    message(FATAL_ERROR "The manager RPM spec must contain a literal native runtime ABI")
endif()
set(ACL_NATIVE_RUNTIME_ABI "${CMAKE_MATCH_1}")
set_source_files_properties(aurora/main.cpp PROPERTIES COMPILE_DEFINITIONS
    "ACL_MANAGER_BUILD_VERSION=\"${MANAGER_Version}-${MANAGER_Release}\"")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/aurora/standalone-runtime-abi")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/aurora/standalone-runtime-abi" STANDALONE_RUNTIME_ABI)
string(STRIP "${STANDALONE_RUNTIME_ABI}" STANDALONE_RUNTIME_ABI)
if(NOT STANDALONE_RUNTIME_ABI MATCHES "^[1-9][0-9]*$" OR
   STANDALONE_RUNTIME_ABI GREATER 999999999)
    message(FATAL_ERROR "Invalid standalone runtime ABI marker")
endif()

find_package(Qt5 COMPONENTS Core Gui Qml Quick Multimedia Sensors Network DBus Positioning Sql LinguistTools REQUIRED)
find_package(PkgConfig REQUIRED)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
pkg_check_modules(AURORA REQUIRED IMPORTED_TARGET auroraapp)
pkg_check_modules(RUNTIME_MANAGER REQUIRED runtime-manager-qt5)
pkg_check_modules(AURORA_WEBVIEW REQUIRED aurorawebview)
# pkg-config can otherwise inject host Qt headers when a cross build is reconfigured.
if(CMAKE_CROSSCOMPILING)
    set(SILICA_ROOT_ONLY ONLY_CMAKE_FIND_ROOT_PATH)
endif()
find_path(SILICA_INCLUDE_DIR NAMES silicatheme.h PATH_SUFFIXES libsailfishsilica ${SILICA_ROOT_ONLY})
find_library(SILICA_LIBRARY NAMES sailfishsilica ${SILICA_ROOT_ONLY})
if(NOT SILICA_INCLUDE_DIR OR NOT SILICA_LIBRARY)
    message(FATAL_ERROR "Sailfish Silica headers and library are required")
endif()

set(CMAKE_AUTOMOC ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
qt5_add_translation(ANDROID_COMPATIBILITY_LAYER_TRANSLATIONS translations/androidcompatibilitylayer_ru.ts)
add_custom_target(android_compatibility_layer_translations ALL DEPENDS ${ANDROID_COMPATIBILITY_LAYER_TRANSLATIONS})

set(NATIVE_STORE_HELPER_PROJECT "${CMAKE_CURRENT_SOURCE_DIR}/tools/native-store-helper")
set(NATIVE_STORE_HELPER_APK "${CMAKE_CURRENT_BINARY_DIR}/native-store-helper.apk")
add_custom_command(OUTPUT "${NATIVE_STORE_HELPER_APK}"
    COMMAND "${CMAKE_COMMAND}"
        "-DHELPER_PROJECT=${NATIVE_STORE_HELPER_PROJECT}"
        "-DHELPER_OUTPUT=${NATIVE_STORE_HELPER_APK}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/aurora/build_native_store_helper.cmake"
    DEPENDS
        tools/native-store-helper/settings.gradle.kts
        tools/native-store-helper/build.gradle.kts
        tools/native-store-helper/app/build.gradle.kts
        tools/native-store-helper/app/src/main/AndroidManifest.xml
        tools/native-store-helper/app/src/main/java/ru/androidcompatibilitylayer/storehelper/StoreHelperActivity.kt
        tools/aurora/build_native_store_helper.cmake
    VERBATIM)
add_custom_target(acl_native_store_helper_apk ALL DEPENDS "${NATIVE_STORE_HELPER_APK}")

file(GLOB_RECURSE CORE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/core/src/*.c")
if(NOT WIN32)
    list(FILTER CORE_SOURCES EXCLUDE REGEX "/host/(win32/|mg_host_win32\\.c$)")
endif()
set(XAAC_SOURCES ${CORE_SOURCES})
list(FILTER XAAC_SOURCES INCLUDE REGEX "/xaac/[^/]*\\.c$")
set_source_files_properties(${XAAC_SOURCES} PROPERTIES
    INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/core/third_party/libxaac")
file(GLOB TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/core/tests/*.c")
list(FILTER TEST_SOURCES EXCLUDE REGEX "/mg_tests_main\\.c$")
file(GLOB ZLIB_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/core/third_party/zlib/*.c")
list(FILTER ZLIB_SOURCES EXCLUDE REGEX "/gz[^/]*\\.c$")

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    # Keep the embedded SQLite and its OS hooks separate from Qt's SQLite driver.
    set_source_files_properties(core/src/sqlite/mg_sqlite3.c PROPERTIES
        COMPILE_OPTIONS "-fvisibility=hidden;$<$<CONFIG:Debug>:-g1>")
    set_source_files_properties(core/src/sqlite/mg_sqlite.c PROPERTIES
        COMPILE_OPTIONS "-fvisibility=hidden")
endif()

set(ANDROID_COMPATIBILITY_LAYER_SQLITE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/aurora/sqlite")
foreach(file sqlite3.c sqlite3.h)
    if(NOT EXISTS "${ANDROID_COMPATIBILITY_LAYER_SQLITE_DIR}/${file}")
        message(FATAL_ERROR "SQLite source is missing: ${ANDROID_COMPATIBILITY_LAYER_SQLITE_DIR}/${file}. See aurora/README.md.")
    endif()
endforeach()

add_library(acl_runtime_objects OBJECT
    aurora/main.cpp
    aurora/application_entry.cpp
    aurora/native_runtime_api.h
    aurora/system_cacerts.c
    aurora/system_cacerts.h
    aurora/microg_watchdog.cpp
    aurora/microg_watchdog.h
    aurora/microg_watchdog_schedule.h
    aurora/probe.h
    aurora/runtime_settings.h
    aurora/log_channel.cpp
    aurora/log_channel.h
    aurora/diagnostic_log.cpp
    aurora/diagnostic_log.h
    aurora/error_log.cpp
    aurora/error_log.h
    aurora/memory_log_bus.cpp
    aurora/memory_log_bus.h
    aurora/side_mouse_buttons.cpp
    aurora/side_mouse_buttons.h
    aurora/preview_activation_channel.cpp
    aurora/preview_activation_channel.h
    aurora/apk_store.cpp
    aurora/apk_store.h
    aurora/library_app_index.cpp
    aurora/library_app_index.h
    aurora/standalone_cleanup.cpp
    aurora/standalone_cleanup.h
    aurora/standalone_update_guard.h
    aurora/standalone_rpm_version.h
    aurora/apk_bundle_install.cpp
    aurora/apk_bundle_install.h
    aurora/worker_process.cpp
    aurora/worker_process.h
    aurora/audio_output.cpp
    aurora/audio_output.h
    aurora/microphone_host.cpp
    aurora/microphone_host.h
    aurora/microphone_format.h
    aurora/audio_queue.h
    aurora/audio_format.h
    aurora/audio_mp3_codec.cpp
    aurora/audio_mp3_codec.h
    aurora/audio_minimp3.h
    aurora/media_mp3_host.cpp
    aurora/media_mp3_host.h
    aurora/bluetooth_dbus.h
    aurora/camera_host.cpp
    aurora/camera_host.h
    aurora/camera_frame.h
    aurora/camera_qt_frame.h
    aurora/sensor_host.cpp
    aurora/sensor_host.h
    aurora/location_host.cpp
    aurora/location_host.h
    aurora/bluetooth_host.cpp
    aurora/bluetooth_host.h
    aurora/nfc_host.cpp
    aurora/nfc_host.h
    aurora/nfc_apdu.h
    aurora/nfc_type2.h
    aurora/wifi_host.cpp
    aurora/wifi_host.h
    aurora/bluetooth_advertisement.cpp
    aurora/bluetooth_advertisement.h
    aurora/network_host.cpp
    aurora/network_host.h
    aurora/input_devices.cpp
    aurora/input_devices.h
    aurora/network_connman.h
    aurora/network_snapshot.h
    aurora/picker_host.cpp
    aurora/picker_host.h
    aurora/shared_folders.cpp
    aurora/shared_folders.h
    aurora/app_cache_clear.cpp
    aurora/app_cache_clear.h
    aurora/install_request_channel.cpp
    aurora/install_request_channel.h
    aurora/install_request_host.cpp
    aurora/install_request_host.h
    aurora/standalone_apk_export.cpp
    aurora/standalone_apk_export.h
    aurora/standalone_start.cpp
    aurora/standalone_start.h
    aurora/standalone_app_mapping.cpp
    aurora/standalone_app_mapping.h
    aurora/install_request_candidate.cpp
    aurora/install_request_candidate.h
    aurora/install_request_prepare.cpp
    aurora/install_request_prepare.h
    aurora/install_request_snapshot.cpp
    aurora/install_request_snapshot.h
    aurora/install_request_commit.cpp
    aurora/install_request_commit.h
    aurora/install_request_coordinator.cpp
    aurora/install_request_coordinator.h
    aurora/preview_sessions.cpp
    aurora/preview_sessions.h
    aurora/external_apk_path.cpp
    aurora/external_apk_path.h
    aurora/external_apk_install.cpp
    aurora/external_apk_install.h
    aurora/microg_install.cpp
    aurora/microg_install.h
    aurora/external_apk_receiver.cpp
    aurora/external_apk_receiver.h
    aurora/manager_lifecycle.cpp
    aurora/manager_lifecycle.h
    aurora/single_instance_lock.cpp
    aurora/single_instance_lock.h
    aurora/shared_microg_ipc.cpp
    aurora/shared_microg_ipc.h
    aurora/shared_microg_supervisor.cpp
    aurora/shared_microg_supervisor.h
    aurora/shared_microg_worker.c
    aurora/shared_microg_worker.h
    aurora/standalone_background.cpp
    aurora/standalone_background.h
    aurora/standalone_background_finish.h
    aurora/standalone_alarm_wake_schedule.h
    aurora/standalone_alarm_wake_stop.h
    aurora/standalone_background_natives.c
    aurora/preview.cpp
    aurora/preview.h
    aurora/native_text_input.cpp aurora/native_text_input.h
    aurora/preview_scene_transform.cpp
    aurora/preview_scene_transform.h
    aurora/preview_scene_command_model.cpp
    aurora/preview_scene_command_model.h
    aurora/preview_scene_image_item.cpp
    aurora/preview_scene_image_item.h
    aurora/preview_scene_path_item.cpp
    aurora/preview_scene_path_item.h
    aurora/preview_scene_composition.cpp
    aurora/preview_scene_composition.h
    aurora/refresh_offscreen_surface.cpp
    aurora/refresh_offscreen_surface.h
    aurora/preview_scene_segment.cpp
    aurora/preview_scene_segment.h
    aurora/preview_scene_frame.h
    aurora/preview_scene_wire.cpp
    aurora/preview_scene_wire.h
    aurora/standalone_splash_gate.cpp aurora/standalone_splash_gate.h aurora/scene_frame_probe.cpp aurora/scene_frame_probe.h
    aurora/preview_frame_export.cpp
    aurora/preview_frame_export.h
    aurora/notification_host.cpp aurora/notification_host.h
    aurora/embedded_preview.cpp
    aurora/embedded_preview.h
    aurora/store_preview_supervisor.cpp
    aurora/store_preview_supervisor.h
    aurora/preview_viewport.h
    aurora/preview_text.cpp
    aurora/preview_text.h
    aurora/preview_image.cpp
    aurora/preview_image.h
    aurora/preview_theme_icon.cpp
    aurora/preview_theme_icon.h
    aurora/preview_keyboard.cpp
    aurora/preview_keyboard.h
    aurora/system_clipboard_host.cpp
    aurora/system_clipboard_host.h
    aurora/rpm_writer.cpp
    aurora/rpm_writer.h
    aurora/rpm_signers.cpp
    aurora/rpm_signers.h
    aurora/rpm_icon.cpp
    aurora/rpm_icon.h
    aurora/rpm_standalone.cpp
    aurora/rpm_standalone.h
    aurora/standalone_paths.cpp
    aurora/standalone_paths.h
    aurora/rpm_test_keys.h
    ${CORE_SOURCES}
    core/tests/mg_gfx_standin.c
    ${ZLIB_SOURCES}
)
find_package(Python3 COMPONENTS Interpreter REQUIRED)
if(UNIX AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
    set(acl_c_launcher ${CMAKE_C_COMPILER_LAUNCHER})
    list(LENGTH acl_c_launcher acl_c_launcher_count)
    set_property(TARGET acl_runtime_objects PROPERTY C_COMPILER_LAUNCHER
        /bin/sh "${CMAKE_CURRENT_SOURCE_DIR}/tools/aurora/sqlite-cache-launcher.sh"
        "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/aurora/prebuilt-cache.py"
        "${acl_c_launcher_count}" ${acl_c_launcher})
    set_property(SOURCE core/src/sqlite/mg_sqlite3.c APPEND PROPERTY OBJECT_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/aurora/prebuilt-cache.py"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/aurora/sqlite-cache-launcher.sh")
endif()
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
    set(FFMPEG8_ARCH aarch64)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(armv7.*|arm)$")
    set(FFMPEG8_ARCH arm)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64)$")
    set(FFMPEG8_ARCH x86_64)
else()
    message(FATAL_ERROR "Unsupported architecture for the private FFmpeg bridge: ${CMAKE_SYSTEM_PROCESSOR}")
endif()
set(FFMPEG8_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ffmpeg8")
set(FFMPEG8_ARCHIVE "${CMAKE_CURRENT_SOURCE_DIR}/aurora/third_party/ffmpeg/ffmpeg-aurora-b545fc0.tar.gz")
set(FFMPEG8_PATCH "${CMAKE_CURRENT_SOURCE_DIR}/aurora/third_party/ffmpeg/droidmedia-copy.patch")
set(FFMPEG8_SYSROOT_ARG)
if(CMAKE_SYSROOT)
    set(FFMPEG8_SYSROOT_ARG "--sysroot=${CMAKE_SYSROOT}")
endif()
set(FFMPEG8_COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/prepare-ffmpeg8.py"
    "--arch=${FFMPEG8_ARCH}" "--cc=${CMAKE_C_COMPILER}" "--ar=${CMAKE_AR}"
    "--ranlib=${CMAKE_RANLIB}" "--nm=${CMAKE_NM}" "--strip=${CMAKE_STRIP}"
    ${FFMPEG8_SYSROOT_ARG} "--output=${FFMPEG8_OUTPUT}")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git" AND UNIX AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
    add_custom_target(acl_ffmpeg8_build
        COMMAND ${FFMPEG8_COMMAND}
        BYPRODUCTS "${FFMPEG8_OUTPUT}/ACL-FFMPEG8.txt"
        VERBATIM)
    set_property(SOURCE aurora/codec_audio.cpp aurora/codec_demux.cpp APPEND PROPERTY
        OBJECT_DEPENDS "${FFMPEG8_OUTPUT}/ACL-FFMPEG8.txt")
else()
    add_custom_command(
        OUTPUT "${FFMPEG8_OUTPUT}/ACL-FFMPEG8.txt"
        COMMAND ${FFMPEG8_COMMAND}
        DEPENDS "${FFMPEG8_ARCHIVE}" "${FFMPEG8_PATCH}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/prepare-ffmpeg8.py"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/aurora/prebuilt-cache.py"
        VERBATIM)
    add_custom_target(acl_ffmpeg8_build DEPENDS "${FFMPEG8_OUTPUT}/ACL-FFMPEG8.txt")
endif()
set(DROIDMEDIA_TEST_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ffmpeg8-droidmedia-test")
add_custom_command(
    OUTPUT "${DROIDMEDIA_TEST_OUTPUT}/ACL-DROIDMEDIA-TEST.txt"
    BYPRODUCTS "${DROIDMEDIA_TEST_OUTPUT}/lib/libavcodec-acl-dmtest.so.62"
               "${DROIDMEDIA_TEST_OUTPUT}/lib/libavutil-acl-dmtest.so.60"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/prepare-droidmedia-test.py"
        "--arch=${FFMPEG8_ARCH}" "--cc=${CMAKE_C_COMPILER}" "--ar=${CMAKE_AR}"
        "--ranlib=${CMAKE_RANLIB}" "--nm=${CMAKE_NM}" "--strip=${CMAKE_STRIP}"
        ${FFMPEG8_SYSROOT_ARG} "--output=${DROIDMEDIA_TEST_OUTPUT}"
    DEPENDS "${FFMPEG8_ARCHIVE}" "${FFMPEG8_PATCH}"
            "${CMAKE_CURRENT_SOURCE_DIR}/aurora/tests/droidmedia-trace.patch"
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/prepare-ffmpeg8.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/prepare-droidmedia-test.py"
    VERBATIM)
add_custom_target(acl_droidmedia_test_ffmpeg DEPENDS "${DROIDMEDIA_TEST_OUTPUT}/ACL-DROIDMEDIA-TEST.txt")
add_executable(acl_droidmedia_probe EXCLUDE_FROM_ALL aurora/tests/droidmedia_probe.cpp)
add_dependencies(acl_droidmedia_probe acl_droidmedia_test_ffmpeg)
target_include_directories(acl_droidmedia_probe PRIVATE "${DROIDMEDIA_TEST_OUTPUT}/include")
target_link_libraries(acl_droidmedia_probe PRIVATE
    "${DROIDMEDIA_TEST_OUTPUT}/lib/libavcodec-acl-dmtest.so.62"
    "${DROIDMEDIA_TEST_OUTPUT}/lib/libavutil-acl-dmtest.so.60")
set_target_properties(acl_droidmedia_probe PROPERTIES CXX_STANDARD 11
    BUILD_RPATH "${DROIDMEDIA_TEST_OUTPUT}/lib")
add_library(acl_ffmpeg8 OBJECT aurora/codec_audio.cpp aurora/codec_demux.cpp)
set_target_properties(acl_ffmpeg8 PROPERTIES POSITION_INDEPENDENT_CODE ON AUTOMOC OFF)
add_dependencies(acl_ffmpeg8 acl_ffmpeg8_build)
target_include_directories(acl_ffmpeg8 PRIVATE "${FFMPEG8_OUTPUT}/include" ${AURORA_INCLUDE_DIRS})
target_compile_definitions(acl_ffmpeg8 PRIVATE ACL_FFMPEG_8)
target_link_libraries(acl_ffmpeg8 PRIVATE Qt5::Core Qt5::Quick)
target_sources(acl_runtime_objects PRIVATE
    aurora/codec_audio.h aurora/codec_media_host.cpp aurora/codec_mpp.cpp aurora/codec_mpp_abi.h aurora/codec_mpp_gpu.h)
target_compile_definitions(acl_runtime_objects PRIVATE ACL_WITH_FFMPEG7_MEDIA)
if(ANDROID_COMPATIBILITY_LAYER_FFMPEG7_INCLUDE_DIR)
    foreach(header
            libavcodec/avcodec.h
            libavcodec/version_major.h
            libavutil/avconfig.h
            libavutil/version.h)
        if(NOT EXISTS "${ANDROID_COMPATIBILITY_LAYER_FFMPEG7_INCLUDE_DIR}/${header}")
            message(FATAL_ERROR
                "FFmpeg 7 include directory is incomplete: missing ${ANDROID_COMPATIBILITY_LAYER_FFMPEG7_INCLUDE_DIR}/${header}. "
                "Run tools/prepare-ffmpeg7-headers.py --arch aarch64.")
        endif()
    endforeach()
    file(STRINGS "${ANDROID_COMPATIBILITY_LAYER_FFMPEG7_INCLUDE_DIR}/libavcodec/version_major.h"
        FFMPEG7_CODEC_VERSION_LINE REGEX "^#define LIBAVCODEC_VERSION_MAJOR")
    file(STRINGS "${ANDROID_COMPATIBILITY_LAYER_FFMPEG7_INCLUDE_DIR}/libavutil/version.h"
        FFMPEG7_UTIL_VERSION_LINE REGEX "^#define LIBAVUTIL_VERSION_MAJOR")
    string(REGEX MATCH "[0-9]+" FFMPEG7_CODEC_MAJOR "${FFMPEG7_CODEC_VERSION_LINE}")
    string(REGEX MATCH "[0-9]+" FFMPEG7_UTIL_MAJOR "${FFMPEG7_UTIL_VERSION_LINE}")
    if(NOT FFMPEG7_CODEC_MAJOR STREQUAL "61" OR NOT FFMPEG7_UTIL_MAJOR STREQUAL "59")
        message(FATAL_ERROR "FFmpeg bridge requires libavcodec 61 and libavutil 59 headers.")
    endif()
    set(FFMPEG7_EXPECTED_ARCH "")
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
        set(FFMPEG7_EXPECTED_ARCH "aarch64")
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64)$")
        set(FFMPEG7_EXPECTED_ARCH "x86_64")
    endif()
    if(FFMPEG7_EXPECTED_ARCH AND EXISTS
            "${ANDROID_COMPATIBILITY_LAYER_FFMPEG7_INCLUDE_DIR}/FFmpeg-HEADERS.txt")
        file(STRINGS "${ANDROID_COMPATIBILITY_LAYER_FFMPEG7_INCLUDE_DIR}/FFmpeg-HEADERS.txt"
            FFMPEG7_ARCH_LINE REGEX "^architecture=")
        if(NOT FFMPEG7_ARCH_LINE STREQUAL "architecture=${FFMPEG7_EXPECTED_ARCH}")
            message(FATAL_ERROR
                "FFmpeg headers were prepared for '${FFMPEG7_ARCH_LINE}', but this build targets '${FFMPEG7_EXPECTED_ARCH}'.")
        endif()
    endif()
    add_library(acl_ffmpeg7 OBJECT aurora/codec_audio.cpp)
    set_target_properties(acl_ffmpeg7 PROPERTIES POSITION_INDEPENDENT_CODE ON AUTOMOC OFF)
    target_include_directories(acl_ffmpeg7 PRIVATE "${ANDROID_COMPATIBILITY_LAYER_FFMPEG7_INCLUDE_DIR}")
    target_link_libraries(acl_ffmpeg7 PRIVATE Qt5::Core)
    target_compile_definitions(acl_runtime_objects PRIVATE ACL_WITH_FFMPEG7_BACKEND)
endif()
qt5_wrap_cpp(NATIVE_WEBVIEW_FRAME_COUNTER_MOC aurora/native_webview_frame_counter.h)
add_executable(${APP_ID} aurora/native_runtime_launcher.cpp aurora/native_runtime_load.cpp aurora/native_runtime_tls.c
    aurora/native_gpu_metrics.cpp
    aurora/report_webview.cpp aurora/native_webview_gpu.cpp
    ${NATIVE_WEBVIEW_FRAME_COUNTER_MOC}
    aurora/native_webview_cookie.cpp aurora/native_webview_cookie.h aurora/cef_cookie_store.cpp aurora/cef_cookie_store.h)
add_executable(acl-runtime aurora/native_runtime_launcher.cpp aurora/native_runtime_load.cpp aurora/native_runtime_tls.c
    aurora/native_gpu_metrics.cpp)
add_executable(acl-webview-runtime aurora/native_runtime_launcher.cpp aurora/native_runtime_load.cpp
    aurora/native_runtime_tls.c aurora/native_gpu_metrics.cpp)
target_compile_definitions(acl-webview-runtime PRIVATE ACL_DYNAMIC_STANDALONE_WEBVIEW)
add_library(acl-webview-bridge SHARED aurora/native_webview_bridge.cpp
    aurora/report_webview.cpp aurora/native_webview_gpu.cpp ${NATIVE_WEBVIEW_FRAME_COUNTER_MOC}
    aurora/native_webview_cookie.cpp aurora/native_webview_cookie.h aurora/cef_cookie_store.cpp aurora/cef_cookie_store.h)
set_target_properties(acl-webview-bridge PROPERTIES
    OUTPUT_NAME "acl-webview-bridge-abi1" AUTOMOC OFF CXX_STANDARD 17)
target_include_directories(acl-webview-bridge PRIVATE ${AURORA_WEBVIEW_INCLUDE_DIRS})
target_link_libraries(acl-webview-bridge PRIVATE Qt5::Quick)
set_target_properties(${APP_ID} acl-runtime PROPERTIES AUTOMOC OFF)
set_target_properties(acl-webview-runtime PROPERTIES AUTOMOC OFF)
set_target_properties(acl_runtime_objects PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_library(acl_runtime_shared SHARED $<TARGET_OBJECTS:acl_ffmpeg8>)
if(TARGET acl_ffmpeg7)
    target_sources(acl_runtime_shared PRIVATE $<TARGET_OBJECTS:acl_ffmpeg7>)
endif()
set_target_properties(acl_runtime_shared PROPERTIES
    OUTPUT_NAME "acl-runtime-abi${ACL_NATIVE_RUNTIME_ABI}")
target_link_libraries(acl_runtime_shared PRIVATE acl_runtime_objects)
target_link_libraries(acl_runtime_shared PUBLIC
    "$<TARGET_PROPERTY:acl_runtime_objects,INTERFACE_LINK_LIBRARIES>")
set(ACL_RUNTIME_LIBRARY_INSTALL_DIR "share/common/ru.androidcompatibilitylayer/appmanager/native")
target_compile_definitions(acl_runtime_objects PRIVATE ACL_RUNTIME_ENTRY=acl_runtime_entry_abi${ACL_NATIVE_RUNTIME_ABI})
set_property(SOURCE core/src/host/mg_host_posix.c APPEND PROPERTY COMPILE_DEFINITIONS ACL_EXTERNAL_STATIC_TLS)
foreach(target ${APP_ID} acl-runtime acl-webview-runtime)
    target_compile_definitions(${target} PRIVATE
        ACL_RUNTIME_ENTRY=acl_runtime_entry_abi${ACL_NATIVE_RUNTIME_ABI}
        ACL_NATIVE_RUNTIME_ABI="${ACL_NATIVE_RUNTIME_ABI}")
    target_include_directories(${target} PRIVATE ${AURORA_INCLUDE_DIRS})
    target_link_libraries(${target} PRIVATE Qt5::Quick dl)
    target_link_options(${target} PRIVATE "LINKER:--export-dynamic")
endforeach()
set_target_properties(acl-runtime PROPERTIES OUTPUT_NAME "${APP_ID}.runtime")
set_target_properties(acl-webview-runtime PROPERTIES OUTPUT_NAME "${APP_ID}.webview-runtime")
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang" AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(acl_runtime_objects PRIVATE -g)
    target_compile_options(acl-runtime PRIVATE -g)
    target_compile_options(acl-webview-runtime PRIVATE -g)
endif()
set(ACL_RUNTIME_PACKAGE_FILE "${CMAKE_CURRENT_BINARY_DIR}/${APP_ID}.runtime.stripped")
set(ACL_WEBVIEW_RUNTIME_PACKAGE_FILE "${CMAKE_CURRENT_BINARY_DIR}/${APP_ID}.webview-runtime.stripped")
set(ACL_RUNTIME_LIBRARY_PACKAGE_FILE
    "${CMAKE_CURRENT_BINARY_DIR}/libacl-runtime-abi${ACL_NATIVE_RUNTIME_ABI}.so.stripped")
set(ACL_RUNTIME_SPLIT_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/tools/aurora/split-runtime-debug.cmake")
add_custom_command(
    OUTPUT "${ACL_RUNTIME_PACKAGE_FILE}"
    COMMAND "${CMAKE_COMMAND}"
        "-DINPUT=$<TARGET_FILE:acl-runtime>"
        "-DOUTPUT=${ACL_RUNTIME_PACKAGE_FILE}"
        "-DDEBUG_DIR=${CMAKE_CURRENT_BINARY_DIR}/debug-symbols"
        "-DOBJCOPY=${CMAKE_OBJCOPY}"
        "-DSTRIP=${CMAKE_STRIP}"
        -P "${ACL_RUNTIME_SPLIT_SCRIPT}"
    DEPENDS acl-runtime "${ACL_RUNTIME_SPLIT_SCRIPT}"
    VERBATIM)
add_custom_command(
    OUTPUT "${ACL_RUNTIME_LIBRARY_PACKAGE_FILE}"
    COMMAND "${CMAKE_COMMAND}"
        "-DINPUT=$<TARGET_FILE:acl_runtime_shared>"
        "-DOUTPUT=${ACL_RUNTIME_LIBRARY_PACKAGE_FILE}"
        "-DDEBUG_DIR=${CMAKE_CURRENT_BINARY_DIR}/debug-symbols"
        "-DOBJCOPY=${CMAKE_OBJCOPY}"
        "-DSTRIP=${CMAKE_STRIP}"
        -P "${ACL_RUNTIME_SPLIT_SCRIPT}"
    DEPENDS acl_runtime_shared "${ACL_RUNTIME_SPLIT_SCRIPT}"
    VERBATIM)
add_custom_command(
    OUTPUT "${ACL_WEBVIEW_RUNTIME_PACKAGE_FILE}"
    COMMAND "${CMAKE_COMMAND}"
        "-DINPUT=$<TARGET_FILE:acl-webview-runtime>"
        "-DOUTPUT=${ACL_WEBVIEW_RUNTIME_PACKAGE_FILE}"
        "-DDEBUG_DIR=${CMAKE_CURRENT_BINARY_DIR}/debug-symbols"
        "-DOBJCOPY=${CMAKE_OBJCOPY}"
        "-DSTRIP=${CMAKE_STRIP}"
        -P "${ACL_RUNTIME_SPLIT_SCRIPT}"
    DEPENDS acl-webview-runtime "${ACL_RUNTIME_SPLIT_SCRIPT}"
    VERBATIM)
add_custom_target(acl-runtime-package ALL
    DEPENDS "${ACL_RUNTIME_PACKAGE_FILE}" "${ACL_WEBVIEW_RUNTIME_PACKAGE_FILE}" "${ACL_RUNTIME_LIBRARY_PACKAGE_FILE}")
add_dependencies(${APP_ID} acl-runtime-package acl-webview-bridge android_compatibility_layer_translations)
set_target_properties(${APP_ID} PROPERTIES CXX_STANDARD 17)
target_compile_definitions(${APP_ID} PRIVATE ACL_WITH_REPORT_WEBVIEW)
target_include_directories(${APP_ID} PRIVATE ${AURORA_WEBVIEW_INCLUDE_DIRS})
# Keep the SDK's ordered CEF link flags, but do not inherit SDK build paths.
set(REPORT_WEBVIEW_LINK_FLAGS)
set(REPORT_WEBVIEW_RPATH)
foreach(flag IN LISTS AURORA_WEBVIEW_LDFLAGS)
    if(flag MATCHES "^-Wl,-rpath,(/usr/lib(64)?/cef)$")
        list(APPEND REPORT_WEBVIEW_RPATH "${CMAKE_MATCH_1}")
    elseif(NOT flag MATCHES "^-Wl,-rpath," AND NOT flag MATCHES "^(-pie|-rdynamic)$")
        list(APPEND REPORT_WEBVIEW_LINK_FLAGS "${flag}")
    endif()
endforeach()
if(NOT REPORT_WEBVIEW_RPATH)
    message(FATAL_ERROR "Aurora WebView pkg-config metadata did not specify a system CEF library path")
endif()
# Aurora's RPM build sets CMAKE_SKIP_RPATH, so pass these SDK system paths
# explicitly to the launcher; the runtime-only binary does not load CEF.
foreach(path IN LISTS REPORT_WEBVIEW_RPATH)
    target_link_options(${APP_ID} PRIVATE "LINKER:-rpath,${path}")
    target_link_options(acl-webview-runtime PRIVATE "LINKER:-rpath,${path}")
    target_link_options(acl-webview-bridge PRIVATE "LINKER:-rpath,${path}")
endforeach()
target_link_libraries(${APP_ID} PRIVATE ${REPORT_WEBVIEW_LINK_FLAGS})
target_link_libraries(acl-webview-runtime PRIVATE "-Wl,--no-as-needed" ${REPORT_WEBVIEW_LINK_FLAGS} "-Wl,--as-needed")
target_link_libraries(acl-webview-bridge PRIVATE ${REPORT_WEBVIEW_LINK_FLAGS})
target_include_directories(acl_runtime_objects PRIVATE
    ${AURORA_INCLUDE_DIRS}
    ${RUNTIME_MANAGER_INCLUDE_DIRS}
    ${SILICA_INCLUDE_DIR}
    ${Qt5Gui_PRIVATE_INCLUDE_DIRS}
    core/third_party/zlib
)
target_compile_definitions(acl_runtime_objects PRIVATE _GNU_SOURCE MEGLER_NO_EMBEDDED_TESTS)
target_compile_definitions(acl_runtime_objects PRIVATE ACL_AURORA_CACERTS)
target_compile_definitions(acl_runtime_objects PRIVATE STANDALONE_RUNTIME_ABI="${STANDALONE_RUNTIME_ABI}")
pkg_check_modules(EGL REQUIRED egl)
pkg_check_modules(GLES2 REQUIRED glesv2)
foreach(target ${APP_ID} acl-runtime acl-webview-runtime)
    target_include_directories(${target} PRIVATE ${EGL_INCLUDE_DIRS} ${GLES2_INCLUDE_DIRS})
    target_link_libraries(${target} PRIVATE ${EGL_LDFLAGS} ${GLES2_LDFLAGS})
endforeach()
pkg_check_modules(WAYLAND_EGL QUIET wayland-client wayland-egl)
set(ACL_QT_WAYLAND_NATIVE_HEADERS FALSE)
foreach(path IN LISTS Qt5Gui_PRIVATE_INCLUDE_DIRS)
    if(EXISTS "${path}/qpa/qplatformnativeinterface.h")
        set(ACL_QT_WAYLAND_NATIVE_HEADERS TRUE)
    endif()
endforeach()
target_sources(acl_runtime_objects PRIVATE
    aurora/egl_frame_transport.c aurora/egl_video_nv12.cpp aurora/egl_video_nv12.h
    aurora/egl_video_nv12_shader.h aurora/preview_gpu.cpp aurora/preview_gpu.h
    aurora/embedded_gpu_transport.cpp aurora/embedded_gpu_transport.h
    aurora/embedded_scene_resources.cpp aurora/embedded_scene_resources.h
    aurora/embedded_scene_sender.cpp aurora/embedded_scene_sender.h
    aurora/preview_gpu_canvas.cpp aurora/preview_gpu_canvas.h
    aurora/preview_scene_egl_texture.h)
target_compile_definitions(acl_runtime_objects PRIVATE
    MG_EXPERIMENTAL_NATIVE_EGL MG_EXPERIMENTAL_GPU_COMPOSITION MG_EXPERIMENTAL_GPU_CANVAS)
target_include_directories(acl_runtime_objects PRIVATE ${EGL_INCLUDE_DIRS} ${GLES2_INCLUDE_DIRS})
target_link_libraries(acl_runtime_objects PUBLIC ${EGL_LDFLAGS} ${GLES2_LDFLAGS})
if(WAYLAND_EGL_FOUND AND ACL_QT_WAYLAND_NATIVE_HEADERS)
    target_compile_definitions(acl_runtime_objects PRIVATE ACL_HAVE_WAYLAND_EGL)
    target_include_directories(acl_runtime_objects PRIVATE ${WAYLAND_EGL_INCLUDE_DIRS} ${Qt5Gui_PRIVATE_INCLUDE_DIRS})
    target_link_libraries(acl_runtime_objects PUBLIC ${WAYLAND_EGL_LDFLAGS})
endif()
set(ACL_AURORA_SHARED_LDFLAGS ${AURORA_LDFLAGS})
list(REMOVE_ITEM ACL_AURORA_SHARED_LDFLAGS -pie -rdynamic)
target_link_libraries(${APP_ID} PRIVATE ${ACL_AURORA_SHARED_LDFLAGS})
target_link_libraries(acl-runtime PRIVATE ${ACL_AURORA_SHARED_LDFLAGS})
target_link_libraries(acl-webview-runtime PRIVATE ${ACL_AURORA_SHARED_LDFLAGS})
target_link_libraries(acl_runtime_objects PUBLIC
    Qt5::Quick Qt5::Multimedia Qt5::Sensors Qt5::Network Qt5::DBus Qt5::Positioning Qt5::Sql
    OpenSSL::Crypto ${ACL_AURORA_SHARED_LDFLAGS} ${RUNTIME_MANAGER_LDFLAGS} ${SILICA_LIBRARY} m pthread dl
)

if(ANDROID_COMPATIBILITY_LAYER_BUILD_TEST_TARGETS)
find_package(Qt5 COMPONENTS Test REQUIRED)
add_executable(android_compatibility_layer_microg_account_profiles_test EXCLUDE_FROM_ALL
    aurora/tests/microg_account_profiles_test.cpp aurora/microg_account_profiles.h)
target_link_libraries(android_compatibility_layer_microg_account_profiles_test PRIVATE Qt5::Core Qt5::Sql)
if(UNIX AND NOT CMAKE_CROSSCOMPILING AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    add_library(android_compatibility_layer_sqlite_coexistence_runtime SHARED EXCLUDE_FROM_ALL
        aurora/tests/sqlite_coexistence_runtime.c aurora/native_runtime_tls.c core/src/sqlite/mg_sqlite3.c
        core/src/sqlite/mg_sqlite.c core/src/host/mg_host_posix.c
        core/src/host/mg_host_common.c core/src/mg_base.c)
    target_compile_definitions(android_compatibility_layer_sqlite_coexistence_runtime PRIVATE _GNU_SOURCE MG_HAVE_SQLITE=1)
    target_compile_options(android_compatibility_layer_sqlite_coexistence_runtime PRIVATE -ffunction-sections -fdata-sections)
    target_include_directories(android_compatibility_layer_sqlite_coexistence_runtime PRIVATE "${ANDROID_COMPATIBILITY_LAYER_SQLITE_DIR}")
    target_link_libraries(android_compatibility_layer_sqlite_coexistence_runtime PRIVATE -Wl,--gc-sections -Wl,--no-undefined m pthread dl)
    add_executable(android_compatibility_layer_sqlite_coexistence_test EXCLUDE_FROM_ALL
        aurora/tests/sqlite_coexistence_test.cpp)
    target_link_libraries(android_compatibility_layer_sqlite_coexistence_test PRIVATE Qt5::Core Qt5::Sql dl)
    add_dependencies(android_compatibility_layer_sqlite_coexistence_test android_compatibility_layer_sqlite_coexistence_runtime)
endif()
add_executable(android_compatibility_layer_native_webview_frame_counter_test EXCLUDE_FROM_ALL
    aurora/tests/native_webview_frame_counter_test.cpp ${NATIVE_WEBVIEW_FRAME_COUNTER_MOC})
target_link_libraries(android_compatibility_layer_native_webview_frame_counter_test PRIVATE Qt5::Core pthread)
add_executable(android_compatibility_layer_report_webview_startup_test EXCLUDE_FROM_ALL
    aurora/tests/report_webview_startup_test.cpp aurora/report_webview.cpp
    aurora/embedded_gpu_transport.cpp aurora/embedded_gpu_transport.h)
set_target_properties(android_compatibility_layer_report_webview_startup_test PROPERTIES CXX_STANDARD 17)
target_compile_definitions(android_compatibility_layer_report_webview_startup_test PRIVATE ACL_WITH_REPORT_WEBVIEW)
target_include_directories(android_compatibility_layer_report_webview_startup_test PRIVATE ${AURORA_WEBVIEW_INCLUDE_DIRS})
target_link_libraries(android_compatibility_layer_report_webview_startup_test PRIVATE Qt5::Core Qt5::Gui ${EGL_LDFLAGS} ${GLES2_LDFLAGS})
add_executable(android_compatibility_layer_shared_microg_graphics_test EXCLUDE_FROM_ALL
    aurora/tests/shared_microg_graphics_test.cpp aurora/preview_text.cpp aurora/preview_image.cpp
    core/tests/microg-binder-boundary/worker_graphics_fixture.c core/tests/mg_gfx_standin.c
    ${ZLIB_SOURCES})
target_compile_options(android_compatibility_layer_shared_microg_graphics_test PRIVATE
    -ffunction-sections -fdata-sections)
target_include_directories(android_compatibility_layer_shared_microg_graphics_test PRIVATE ${SILICA_INCLUDE_DIR})
target_link_libraries(android_compatibility_layer_shared_microg_graphics_test PRIVATE
    Qt5::Gui ${SILICA_LIBRARY} -Wl,--gc-sections m pthread)
add_subdirectory(aurora/tests/shared_microg_headless EXCLUDE_FROM_ALL)
    add_executable(android_compatibility_layer_webview_native_probe EXCLUDE_FROM_ALL aurora/tests/webview_native_probe.cpp)
    set_property(TARGET android_compatibility_layer_webview_native_probe PROPERTY CXX_STANDARD 17)
    target_include_directories(android_compatibility_layer_webview_native_probe PRIVATE ${AURORA_WEBVIEW_INCLUDE_DIRS})
    target_link_libraries(android_compatibility_layer_webview_native_probe PRIVATE Qt5::Quick ${AURORA_WEBVIEW_LDFLAGS})
add_executable(android_compatibility_layer_webview_host_test EXCLUDE_FROM_ALL aurora/tests/native_ui_smoke.cpp)
target_link_libraries(android_compatibility_layer_webview_host_test PRIVATE Qt5::Quick)
add_executable(android_compatibility_layer_native_webview_cookie_test EXCLUDE_FROM_ALL
    aurora/tests/native_webview_cookie_test.cpp aurora/native_webview_cookie.cpp aurora/native_webview_cookie.h)
target_link_libraries(android_compatibility_layer_native_webview_cookie_test PRIVATE Qt5::Core)
add_executable(android_compatibility_layer_native_webview_input_test EXCLUDE_FROM_ALL
    aurora/tests/native_webview_input_test.cpp aurora/native_webview_input.h)
target_link_libraries(android_compatibility_layer_native_webview_input_test PRIVATE Qt5::Quick)
add_executable(android_compatibility_layer_cef_cookie_store_test EXCLUDE_FROM_ALL
    aurora/tests/cef_cookie_store_test.cpp aurora/native_webview_cookie.cpp)
target_link_libraries(android_compatibility_layer_cef_cookie_store_test PRIVATE Qt5::Core)
add_executable(android_compatibility_layer_rpm_icon_test EXCLUDE_FROM_ALL aurora/tests/rpm_icon_test.cpp aurora/rpm_icon.cpp)
target_link_libraries(android_compatibility_layer_rpm_icon_test PRIVATE Qt5::Gui)
add_executable(android_compatibility_layer_log_actions_qml_test EXCLUDE_FROM_ALL
    aurora/tests/log_actions_qml_test.cpp)
target_link_libraries(android_compatibility_layer_log_actions_qml_test PRIVATE Qt5::Quick Qt5::Test)
add_executable(android_compatibility_layer_yandex_form_qml_test EXCLUDE_FROM_ALL
    aurora/tests/yandex_form_qml_test.cpp)
target_link_libraries(android_compatibility_layer_yandex_form_qml_test PRIVATE Qt5::Quick Qt5::Qml)
add_executable(android_compatibility_layer_rpm_stream_test EXCLUDE_FROM_ALL aurora/tests/rpm_stream_test.cpp aurora/rpm_writer.cpp)
target_link_libraries(android_compatibility_layer_rpm_stream_test PRIVATE Qt5::Core)
add_executable(android_compatibility_layer_rpm_sign_test EXCLUDE_FROM_ALL aurora/tests/rpm_sign_test.cpp aurora/rpm_signers.cpp)
target_link_libraries(android_compatibility_layer_rpm_sign_test PRIVATE Qt5::Core ${CMAKE_DL_LIBS})
add_executable(android_compatibility_layer_rpm_standalone_test EXCLUDE_FROM_ALL aurora/tests/rpm_standalone_test.cpp
    aurora/rpm_standalone.cpp aurora/rpm_icon.cpp aurora/rpm_writer.cpp aurora/apk_store.cpp
    aurora/standalone_app_mapping.cpp aurora/install_request_snapshot.cpp)
target_compile_definitions(android_compatibility_layer_rpm_standalone_test PRIVATE
    STANDALONE_RUNTIME_ABI="${STANDALONE_RUNTIME_ABI}")
target_link_libraries(android_compatibility_layer_rpm_standalone_test PRIVATE Qt5::Gui)
add_executable(android_compatibility_layer_standalone_install_status_test EXCLUDE_FROM_ALL
    aurora/tests/standalone_install_status_test.cpp)
target_link_libraries(android_compatibility_layer_standalone_install_status_test PRIVATE Qt5::Core)
add_executable(android_compatibility_layer_standalone_cleanup_test EXCLUDE_FROM_ALL
    aurora/tests/standalone_cleanup_test.cpp aurora/standalone_cleanup.cpp)
target_link_libraries(android_compatibility_layer_standalone_cleanup_test PRIVATE Qt5::Core)
add_executable(android_compatibility_layer_standalone_paths_test EXCLUDE_FROM_ALL
    aurora/tests/standalone_paths_test.cpp aurora/standalone_paths.cpp aurora/apk_store.cpp)
target_link_libraries(android_compatibility_layer_standalone_paths_test PRIVATE Qt5::Core)
add_executable(android_compatibility_layer_network_snapshot_test EXCLUDE_FROM_ALL aurora/tests/network_snapshot_test.cpp)
add_executable(android_compatibility_layer_native_egl_system_test EXCLUDE_FROM_ALL
    tools/native-egl-system-test.c
    aurora/native_runtime_tls.c
    ${CORE_SOURCES}
    ${ZLIB_SOURCES}
)
target_include_directories(android_compatibility_layer_native_egl_system_test PRIVATE core/third_party/zlib)
target_compile_definitions(android_compatibility_layer_native_egl_system_test PRIVATE _GNU_SOURCE MEGLER_NO_EMBEDDED_TESTS MG_EXPERIMENTAL_NATIVE_EGL)
target_link_libraries(android_compatibility_layer_native_egl_system_test PRIVATE m pthread dl)

add_executable(android_compatibility_layer_native_egl_image_test EXCLUDE_FROM_ALL
    tools/native-egl-image-test.c aurora/egl_frame_transport.c)
target_link_libraries(android_compatibility_layer_native_egl_image_test PRIVATE EGL GLESv2)
add_executable(android_compatibility_layer_video_nv12_shader_test EXCLUDE_FROM_ALL
    aurora/tests/egl_video_nv12_shader_test.c)
target_link_libraries(android_compatibility_layer_video_nv12_shader_test PRIVATE EGL GLESv2)
add_executable(android_compatibility_layer_preview_gpu_order_test EXCLUDE_FROM_ALL aurora/tests/preview_gpu_order_test.cpp)
    add_executable(android_compatibility_layer_preview_gpu_state_test EXCLUDE_FROM_ALL
        aurora/tests/preview_gpu_state_test.cpp aurora/preview_gpu.cpp aurora/preview_gpu.h
        aurora/preview_frame_export.cpp aurora/embedded_gpu_transport.cpp aurora/embedded_gpu_transport.h
        aurora/preview_scene_composition.cpp aurora/preview_scene_composition.h
        aurora/preview_scene_segment.cpp aurora/preview_scene_segment.h
        aurora/preview_scene_path_item.cpp aurora/preview_scene_path_item.h
        aurora/preview_scene_image_item.cpp aurora/preview_scene_image_item.h
        aurora/refresh_offscreen_surface.cpp aurora/refresh_offscreen_surface.h
        aurora/egl_frame_transport.c)
    target_include_directories(android_compatibility_layer_preview_gpu_state_test PRIVATE ${EGL_INCLUDE_DIRS} ${GLES2_INCLUDE_DIRS} ${Qt5Gui_PRIVATE_INCLUDE_DIRS})
    target_link_libraries(android_compatibility_layer_preview_gpu_state_test PRIVATE Qt5::Quick ${EGL_LDFLAGS} ${GLES2_LDFLAGS} pthread)
    add_executable(android_compatibility_layer_embedded_gpu_transport_test EXCLUDE_FROM_ALL
        aurora/tests/embedded_gpu_transport_test.cpp aurora/embedded_gpu_transport.cpp aurora/embedded_gpu_transport.h)
    target_link_libraries(android_compatibility_layer_embedded_gpu_transport_test PRIVATE
        Qt5::Core ${EGL_LDFLAGS} ${GLES2_LDFLAGS} pthread)
    add_executable(android_compatibility_layer_embedded_scene_resources_test EXCLUDE_FROM_ALL
        aurora/tests/embedded_scene_resources_test.cpp
        aurora/embedded_scene_resources.cpp aurora/embedded_scene_resources.h
        aurora/embedded_gpu_transport.cpp aurora/embedded_gpu_transport.h
        aurora/preview_scene_wire.cpp aurora/preview_scene_wire.h
        aurora/egl_frame_transport.c)
    target_link_libraries(android_compatibility_layer_embedded_scene_resources_test PRIVATE
        Qt5::Gui ${EGL_LDFLAGS} ${GLES2_LDFLAGS} pthread)
    add_executable(android_compatibility_layer_embedded_scene_sender_test EXCLUDE_FROM_ALL
        aurora/tests/embedded_scene_sender_test.cpp
        aurora/embedded_scene_sender.cpp aurora/embedded_scene_sender.h
        aurora/embedded_gpu_transport.cpp aurora/embedded_gpu_transport.h
        aurora/preview_scene_wire.cpp aurora/preview_scene_wire.h
        aurora/egl_frame_transport.c)
    target_link_libraries(android_compatibility_layer_embedded_scene_sender_test PRIVATE
        Qt5::Gui ${EGL_LDFLAGS} ${GLES2_LDFLAGS} pthread)
    add_executable(android_compatibility_layer_embedded_gpu_import_test EXCLUDE_FROM_ALL
        aurora/tests/embedded_gpu_import_test.cpp aurora/embedded_gpu_transport.cpp aurora/embedded_gpu_transport.h)
    target_link_libraries(android_compatibility_layer_embedded_gpu_import_test PRIVATE
        Qt5::Core ${EGL_LDFLAGS} ${GLES2_LDFLAGS} pthread)
add_executable(android_compatibility_layer_gl_native_test EXCLUDE_FROM_ALL tools/gl-native-test-main.c ${CORE_SOURCES} ${TEST_SOURCES} ${ZLIB_SOURCES})
target_include_directories(android_compatibility_layer_gl_native_test PRIVATE core/third_party/zlib)
target_compile_definitions(android_compatibility_layer_gl_native_test PRIVATE _GNU_SOURCE)
target_link_libraries(android_compatibility_layer_gl_native_test PRIVATE m pthread dl)

add_executable(android_compatibility_layer_gfx_native_test EXCLUDE_FROM_ALL tools/gfx-native-test-main.c ${CORE_SOURCES} ${TEST_SOURCES} ${ZLIB_SOURCES})
target_include_directories(android_compatibility_layer_gfx_native_test PRIVATE core/third_party/zlib)
target_compile_definitions(android_compatibility_layer_gfx_native_test PRIVATE _GNU_SOURCE)
target_link_libraries(android_compatibility_layer_gfx_native_test PRIVATE m pthread dl)

add_executable(android_compatibility_layer_opensles_recorder_test EXCLUDE_FROM_ALL
    core/tests/microphone-native/opensles_recorder_test.c ${CORE_SOURCES} ${TEST_SOURCES} ${ZLIB_SOURCES})
target_include_directories(android_compatibility_layer_opensles_recorder_test PRIVATE core/third_party/zlib)
target_compile_definitions(android_compatibility_layer_opensles_recorder_test PRIVATE _GNU_SOURCE)
target_compile_options(android_compatibility_layer_opensles_recorder_test PRIVATE -UNDEBUG)
target_link_options(android_compatibility_layer_opensles_recorder_test PRIVATE -Wl,--wrap=mg_run_config)
target_link_libraries(android_compatibility_layer_opensles_recorder_test PRIVATE m pthread dl)
    pkg_check_modules(GPU_CANVAS_TEST_GLES2 REQUIRED glesv2)
    add_executable(android_compatibility_layer_gpu_canvas_test EXCLUDE_FROM_ALL
        aurora/tests/preview_gpu_canvas_test.cpp
        aurora/preview_gpu_canvas.cpp
        aurora/preview_scene_segment.cpp aurora/preview_scene_segment.h
        aurora/preview_scene_path_item.cpp aurora/preview_scene_path_item.h
        aurora/preview_scene_image_item.cpp aurora/preview_scene_image_item.h
        aurora/egl_video_nv12.cpp
        aurora/egl_frame_transport.c
        core/tests/mg_gfx_standin.c
        ${CORE_SOURCES}
        ${ZLIB_SOURCES}
    )
    target_include_directories(android_compatibility_layer_gpu_canvas_test PRIVATE core/third_party/zlib ${Qt5Gui_PRIVATE_INCLUDE_DIRS})
    target_compile_definitions(android_compatibility_layer_gpu_canvas_test PRIVATE _GNU_SOURCE MEGLER_NO_EMBEDDED_TESTS)
    target_link_libraries(android_compatibility_layer_gpu_canvas_test PRIVATE Qt5::Quick ${EGL_LDFLAGS} ${GPU_CANVAS_TEST_GLES2_LDFLAGS} m pthread dl)
    if(WAYLAND_EGL_FOUND AND ACL_QT_WAYLAND_NATIVE_HEADERS)
        target_compile_definitions(android_compatibility_layer_gpu_canvas_test PRIVATE ACL_HAVE_WAYLAND_EGL)
        target_include_directories(android_compatibility_layer_gpu_canvas_test PRIVATE ${WAYLAND_EGL_INCLUDE_DIRS} ${Qt5Gui_PRIVATE_INCLUDE_DIRS})
        target_link_libraries(android_compatibility_layer_gpu_canvas_test PRIVATE ${WAYLAND_EGL_LDFLAGS})
    endif()

add_library(jni_load_fixture SHARED EXCLUDE_FROM_ALL aurora/tests/jni_load_fixture.c)
add_library(jni_load_failure SHARED EXCLUDE_FROM_ALL aurora/tests/jni_load_fixture.c)
add_library(jni_unity_load_fixture SHARED EXCLUDE_FROM_ALL aurora/tests/jni_load_fixture.c)
target_compile_definitions(jni_load_failure PRIVATE JNI_LOAD_FAILURE)
target_compile_definitions(jni_unity_load_fixture PRIVATE JNI_LOAD_NO_WAIT)
set_target_properties(jni_unity_load_fixture PROPERTIES OUTPUT_NAME "FirebaseCppApp-13_6_0")
set_target_properties(jni_load_fixture jni_load_failure jni_unity_load_fixture PROPERTIES LINK_FLAGS "-nostdlib")
add_executable(android_compatibility_layer_jni_load_test EXCLUDE_FROM_ALL aurora/tests/jni_load_test.c ${CORE_SOURCES} ${ZLIB_SOURCES})
target_include_directories(android_compatibility_layer_jni_load_test PRIVATE core/third_party/zlib)
target_compile_definitions(android_compatibility_layer_jni_load_test PRIVATE _GNU_SOURCE MEGLER_NO_EMBEDDED_TESTS)
target_link_libraries(android_compatibility_layer_jni_load_test PRIVATE m pthread dl)
add_dependencies(android_compatibility_layer_jni_load_test jni_load_fixture jni_load_failure jni_unity_load_fixture)

add_executable(android_compatibility_layer_network_host_test EXCLUDE_FROM_ALL
    aurora/tests/network_host_test.cpp aurora/network_host.cpp)
target_link_libraries(android_compatibility_layer_network_host_test PRIVATE Qt5::Core Qt5::Network Qt5::DBus)
add_executable(android_compatibility_layer_input_devices_test EXCLUDE_FROM_ALL
    aurora/tests/input_devices_test.cpp aurora/input_devices.cpp aurora/input_devices.h)
target_link_libraries(android_compatibility_layer_input_devices_test PRIVATE Qt5::Core)
add_executable(android_compatibility_layer_wifi_host_test EXCLUDE_FROM_ALL
    aurora/tests/wifi_host_test.cpp aurora/wifi_host.cpp aurora/wifi_host.h)
target_link_libraries(android_compatibility_layer_wifi_host_test PRIVATE Qt5::Core Qt5::DBus)
add_executable(android_compatibility_layer_network_connman_dbus_test EXCLUDE_FROM_ALL
    aurora/tests/network_connman_dbus_test.cpp)
target_link_libraries(android_compatibility_layer_network_connman_dbus_test PRIVATE Qt5::Core Qt5::DBus)
add_executable(android_compatibility_layer_location_host_test EXCLUDE_FROM_ALL
    aurora/tests/location_host_test.cpp aurora/location_host.cpp aurora/location_host_test_support.h)
target_compile_definitions(android_compatibility_layer_location_host_test PRIVATE ANDROID_COMPATIBILITY_LAYER_LOCATION_HOST_TESTING)
target_link_libraries(android_compatibility_layer_location_host_test PRIVATE Qt5::Core Qt5::Positioning)

add_executable(android_compatibility_layer_bluetooth_advertisement_test EXCLUDE_FROM_ALL
    aurora/tests/bluetooth_advertisement_test.cpp aurora/bluetooth_advertisement.cpp)
target_link_libraries(android_compatibility_layer_bluetooth_advertisement_test PRIVATE Qt5::Core)

add_executable(android_compatibility_layer_bluetooth_host_state_test EXCLUDE_FROM_ALL
    aurora/tests/bluetooth_host_state_test.cpp aurora/bluetooth_host.cpp aurora/bluetooth_advertisement.cpp)
target_compile_options(android_compatibility_layer_bluetooth_host_state_test PRIVATE -UNDEBUG)
target_link_libraries(android_compatibility_layer_bluetooth_host_state_test PRIVATE Qt5::Core Qt5::DBus)

add_executable(android_compatibility_layer_nfc_host_test EXCLUDE_FROM_ALL
    aurora/tests/nfc_host_test.cpp aurora/nfc_host.cpp aurora/nfc_host.h)
target_link_libraries(android_compatibility_layer_nfc_host_test PRIVATE Qt5::Core Qt5::DBus)
add_executable(android_compatibility_layer_nfc_apdu_test EXCLUDE_FROM_ALL aurora/tests/nfc_apdu_test.cpp)
target_compile_options(android_compatibility_layer_nfc_apdu_test PRIVATE -UNDEBUG)
target_link_libraries(android_compatibility_layer_nfc_apdu_test PRIVATE Qt5::Core)

pkg_check_modules(DBUS_TEST QUIET dbus-1)
if(DBUS_TEST_FOUND)
    add_executable(android_compatibility_layer_bluetooth_dbus_test EXCLUDE_FROM_ALL
        aurora/tests/bluetooth_dbus_test.cpp)
    target_include_directories(android_compatibility_layer_bluetooth_dbus_test PRIVATE ${DBUS_TEST_INCLUDE_DIRS})
    target_compile_options(android_compatibility_layer_bluetooth_dbus_test PRIVATE ${DBUS_TEST_CFLAGS_OTHER})
    target_link_libraries(android_compatibility_layer_bluetooth_dbus_test PRIVATE
        Qt5::Core Qt5::DBus ${DBUS_TEST_LDFLAGS})
endif()

add_executable(android_compatibility_layer_preview_text_test EXCLUDE_FROM_ALL
    aurora/tests/preview_text_test.cpp
    aurora/preview_text.cpp
    aurora/preview_image.cpp
    ${CORE_SOURCES}
    ${TEST_SOURCES}
    ${ZLIB_SOURCES}
)
target_include_directories(android_compatibility_layer_preview_text_test PRIVATE core/third_party/zlib ${SILICA_INCLUDE_DIR})
target_compile_definitions(android_compatibility_layer_preview_text_test PRIVATE _GNU_SOURCE)
target_link_libraries(android_compatibility_layer_preview_text_test PRIVATE Qt5::Quick ${SILICA_LIBRARY} m pthread dl)

add_executable(android_compatibility_layer_preview_image_test EXCLUDE_FROM_ALL
    aurora/tests/preview_image_test.cpp
    aurora/preview_image.cpp
)
target_link_libraries(android_compatibility_layer_preview_image_test PRIVATE Qt5::Gui)

add_executable(android_compatibility_layer_preview_frame_test EXCLUDE_FROM_ALL aurora/tests/preview_frame_test.cpp)
target_link_libraries(android_compatibility_layer_preview_frame_test PRIVATE Qt5::Gui)

add_executable(android_compatibility_layer_preview_frame_export_test EXCLUDE_FROM_ALL
    aurora/tests/preview_frame_export_test.cpp
    aurora/preview_frame_export.cpp
)
target_link_libraries(android_compatibility_layer_preview_frame_export_test PRIVATE Qt5::Gui)

add_executable(android_compatibility_layer_preview_keyboard_test EXCLUDE_FROM_ALL
    aurora/tests/preview_keyboard_test.cpp
    aurora/preview_keyboard.cpp
    aurora/preview_keyboard.h
    aurora/system_clipboard_host.cpp
    aurora/system_clipboard_host.h
)
target_link_libraries(android_compatibility_layer_preview_keyboard_test PRIVATE Qt5::Quick pthread)

add_executable(android_compatibility_layer_native_text_input_test EXCLUDE_FROM_ALL
    aurora/tests/native_text_input_test.cpp aurora/native_text_input.cpp aurora/native_text_input.h)
target_link_libraries(android_compatibility_layer_native_text_input_test PRIVATE Qt5::Quick)

add_executable(android_compatibility_layer_audio_queue_test EXCLUDE_FROM_ALL aurora/tests/audio_queue_test.cpp)
target_link_libraries(android_compatibility_layer_audio_queue_test PRIVATE pthread)

add_executable(android_compatibility_layer_camera_frame_test EXCLUDE_FROM_ALL aurora/tests/camera_frame_test.cpp)
add_executable(android_compatibility_layer_camera_qt_frame_test EXCLUDE_FROM_ALL aurora/tests/camera_qt_frame_test.cpp)
target_link_libraries(android_compatibility_layer_camera_qt_frame_test PRIVATE Qt5::Multimedia)

add_executable(android_compatibility_layer_preview_viewport_test EXCLUDE_FROM_ALL aurora/tests/preview_viewport_test.cpp)
target_link_libraries(android_compatibility_layer_preview_viewport_test PRIVATE Qt5::Core)

add_executable(android_compatibility_layer_preview_scene_wire_test EXCLUDE_FROM_ALL
    aurora/tests/preview_scene_wire_test.cpp aurora/preview_scene_wire.cpp)
target_link_libraries(android_compatibility_layer_preview_scene_wire_test PRIVATE Qt5::Gui)

add_executable(android_compatibility_layer_standalone_runtime_error_test EXCLUDE_FROM_ALL
    aurora/tests/standalone_runtime_error_test.cpp)
target_link_libraries(android_compatibility_layer_standalone_runtime_error_test PRIVATE Qt5::Quick)

add_executable(android_compatibility_layer_standalone_splash_test EXCLUDE_FROM_ALL
    aurora/tests/standalone_splash_test.cpp aurora/standalone_splash_gate.cpp aurora/standalone_splash_gate.h aurora/scene_frame_probe.cpp aurora/scene_frame_probe.h)
target_link_libraries(android_compatibility_layer_standalone_splash_test PRIVATE Qt5::Quick)

add_executable(android_compatibility_layer_runtime_settings_test EXCLUDE_FROM_ALL aurora/tests/runtime_settings_test.cpp)
add_executable(android_compatibility_layer_translation_test EXCLUDE_FROM_ALL aurora/tests/translation_test.cpp)
target_link_libraries(android_compatibility_layer_translation_test PRIVATE Qt5::Core)
add_dependencies(android_compatibility_layer_translation_test android_compatibility_layer_translations)
target_link_libraries(android_compatibility_layer_runtime_settings_test PRIVATE Qt5::Core)

add_executable(android_compatibility_layer_shared_folders_test EXCLUDE_FROM_ALL
    aurora/tests/shared_folders_test.cpp aurora/shared_folders.cpp)
target_link_libraries(android_compatibility_layer_shared_folders_test PRIVATE Qt5::Core)

add_executable(android_compatibility_layer_app_cache_clear_test EXCLUDE_FROM_ALL
    aurora/tests/app_cache_clear_test.cpp aurora/app_cache_clear.cpp)
target_link_libraries(android_compatibility_layer_app_cache_clear_test PRIVATE Qt5::Core)

add_executable(android_compatibility_layer_google_services_runtime_test EXCLUDE_FROM_ALL aurora/tests/google_services_runtime_test.cpp)
add_executable(android_compatibility_layer_shared_microg_module_test EXCLUDE_FROM_ALL
    aurora/tests/shared_microg_module_test.cpp)
target_link_libraries(android_compatibility_layer_shared_microg_module_test PRIVATE Qt5::Core)
add_executable(android_compatibility_layer_manager_lifecycle_test EXCLUDE_FROM_ALL
    aurora/tests/manager_lifecycle_test.cpp
    aurora/manager_lifecycle.cpp aurora/manager_lifecycle.h
    aurora/shared_microg_supervisor.cpp aurora/shared_microg_supervisor.h
    aurora/single_instance_lock.cpp aurora/single_instance_lock.h
    aurora/preview_keyboard.cpp aurora/preview_keyboard.h
    aurora/system_clipboard_host.cpp aurora/system_clipboard_host.h
    aurora/external_apk_receiver.cpp aurora/external_apk_receiver.h
    aurora/external_apk_path.cpp aurora/shared_microg_ipc.cpp)
target_include_directories(android_compatibility_layer_manager_lifecycle_test PRIVATE ${RUNTIME_MANAGER_INCLUDE_DIRS})
target_link_libraries(android_compatibility_layer_manager_lifecycle_test PRIVATE Qt5::Quick Qt5::Qml Qt5::Network Qt5::DBus ${RUNTIME_MANAGER_LDFLAGS})
add_executable(android_compatibility_layer_shared_microg_supervisor_test EXCLUDE_FROM_ALL
    aurora/tests/shared_microg_supervisor_test.cpp
    aurora/shared_microg_supervisor.cpp aurora/shared_microg_supervisor.h
    aurora/embedded_scene_resources.cpp aurora/preview_scene_wire.cpp aurora/egl_frame_transport.c
    aurora/embedded_gpu_transport.cpp aurora/embedded_gpu_transport.h)
target_compile_definitions(android_compatibility_layer_shared_microg_supervisor_test PRIVATE
    MG_EXPERIMENTAL_GPU_COMPOSITION MG_EXPERIMENTAL_GPU_CANVAS)
target_link_libraries(android_compatibility_layer_shared_microg_supervisor_test PRIVATE
    Qt5::Core Qt5::Gui ${EGL_LDFLAGS} ${GLES2_LDFLAGS})
add_executable(android_compatibility_layer_shared_microg_scene_send_test EXCLUDE_FROM_ALL
    aurora/tests/shared_microg_scene_send_test.c)
target_compile_options(android_compatibility_layer_shared_microg_scene_send_test PRIVATE -ffunction-sections -fdata-sections)
set_target_properties(android_compatibility_layer_shared_microg_scene_send_test PROPERTIES LINK_FLAGS "-Wl,--gc-sections")
target_link_libraries(android_compatibility_layer_shared_microg_scene_send_test PRIVATE pthread)
add_executable(android_compatibility_layer_microg_watchdog_test EXCLUDE_FROM_ALL
    aurora/tests/microg_watchdog_test.cpp aurora/microg_watchdog.cpp aurora/shared_microg_ipc.cpp)
target_link_libraries(android_compatibility_layer_microg_watchdog_test PRIVATE Qt5::Core Qt5::DBus)
add_executable(android_compatibility_layer_shared_microg_async_ipc_test EXCLUDE_FROM_ALL
    aurora/tests/shared_microg_async_ipc_test.cpp aurora/shared_microg_ipc.cpp)
target_link_libraries(android_compatibility_layer_shared_microg_async_ipc_test PRIVATE Qt5::Core Qt5::DBus)
add_executable(android_compatibility_layer_microg_watchdog_schedule_test EXCLUDE_FROM_ALL
    aurora/tests/microg_watchdog_schedule_test.cpp)
add_executable(android_compatibility_layer_standalone_background_natives_test EXCLUDE_FROM_ALL
    aurora/tests/standalone_background_natives_test.c aurora/standalone_background_natives.c)
target_link_libraries(android_compatibility_layer_standalone_background_natives_test PRIVATE pthread)
add_executable(android_compatibility_layer_standalone_background_finish_test EXCLUDE_FROM_ALL
    aurora/tests/standalone_background_finish_test.cpp)
target_link_libraries(android_compatibility_layer_standalone_background_finish_test PRIVATE Qt5::Core pthread)
add_executable(android_compatibility_layer_standalone_alarm_wake_schedule_test EXCLUDE_FROM_ALL
    aurora/tests/standalone_alarm_wake_schedule_test.cpp)
target_link_libraries(android_compatibility_layer_standalone_alarm_wake_schedule_test PRIVATE Qt5::Core pthread)
target_link_libraries(android_compatibility_layer_microg_watchdog_schedule_test PRIVATE Qt5::Core)

add_executable(android_compatibility_layer_shared_microg_startup_client EXCLUDE_FROM_ALL
    tools/shared-microg-startup-client.cpp aurora/shared_microg_ipc.cpp
    ${CORE_SOURCES} ${TEST_SOURCES} ${ZLIB_SOURCES})
target_include_directories(android_compatibility_layer_shared_microg_startup_client PRIVATE
    core/third_party/zlib aurora/sqlite)
target_compile_definitions(android_compatibility_layer_shared_microg_startup_client PRIVATE
    _GNU_SOURCE MG_HAVE_SQLITE=1)
target_link_libraries(android_compatibility_layer_shared_microg_startup_client PRIVATE Qt5::Core Qt5::DBus m pthread dl)
    target_compile_definitions(android_compatibility_layer_manager_lifecycle_test PRIVATE ACL_STANDALONE_MICROG_DIAGNOSTIC)
    add_executable(android_compatibility_layer_standalone_microg_diagnostic_page_test EXCLUDE_FROM_ALL
        aurora/tests/standalone_microg_diagnostic_page_test.cpp)
    target_link_libraries(android_compatibility_layer_standalone_microg_diagnostic_page_test
        PRIVATE Qt5::Quick Qt5::DBus)
target_link_libraries(android_compatibility_layer_google_services_runtime_test PRIVATE Qt5::Core)

add_executable(android_compatibility_layer_download_notification_test EXCLUDE_FROM_ALL
    aurora/tests/download_notification_test.cpp)
target_link_libraries(android_compatibility_layer_download_notification_test PRIVATE Qt5::Quick Qt5::DBus)

add_executable(android_compatibility_layer_microg_install_test EXCLUDE_FROM_ALL
    aurora/tests/microg_install_test.cpp aurora/microg_install.cpp aurora/microg_install.h
    aurora/external_apk_path.cpp)
target_link_libraries(android_compatibility_layer_microg_install_test PRIVATE Qt5::Network)

add_executable(android_compatibility_layer_microg_preview_paths_test EXCLUDE_FROM_ALL
    aurora/tests/microg_preview_paths_test.cpp aurora/microg_preview_paths.h)
target_link_libraries(android_compatibility_layer_microg_preview_paths_test PRIVATE Qt5::Core)

add_executable(android_compatibility_layer_log_channel_test EXCLUDE_FROM_ALL
    aurora/tests/log_channel_test.cpp aurora/log_channel.cpp aurora/log_channel.h)
target_link_libraries(android_compatibility_layer_log_channel_test PRIVATE Qt5::Core)

add_executable(android_compatibility_layer_error_log_test EXCLUDE_FROM_ALL
    aurora/tests/error_log_test.cpp aurora/error_log.cpp aurora/error_log.h
    aurora/memory_log_bus.cpp aurora/memory_log_bus.h
    aurora/diagnostic_log.cpp aurora/diagnostic_log.h)
target_compile_definitions(android_compatibility_layer_error_log_test PRIVATE _GNU_SOURCE)
target_link_libraries(android_compatibility_layer_error_log_test PRIVATE Qt5::Core Qt5::DBus pthread)

add_executable(android_compatibility_layer_codec_overlay_test EXCLUDE_FROM_ALL
    aurora/tests/codec_overlay_test.cpp aurora/error_log.cpp aurora/memory_log_bus.cpp)
target_compile_definitions(android_compatibility_layer_codec_overlay_test PRIVATE _GNU_SOURCE)
target_link_libraries(android_compatibility_layer_codec_overlay_test PRIVATE Qt5::Core Qt5::DBus pthread)

add_executable(android_compatibility_layer_memory_log_bus_test EXCLUDE_FROM_ALL
    aurora/tests/memory_log_bus_test.cpp aurora/memory_log_bus.cpp aurora/memory_log_bus.h)
target_link_libraries(android_compatibility_layer_memory_log_bus_test PRIVATE Qt5::Core Qt5::DBus)

add_executable(android_compatibility_layer_preview_activation_channel_test EXCLUDE_FROM_ALL
    aurora/tests/preview_activation_channel_test.cpp
    aurora/preview_activation_channel.cpp aurora/preview_activation_channel.h)
target_link_libraries(android_compatibility_layer_preview_activation_channel_test PRIVATE Qt5::Gui Qt5::Network)

add_executable(android_compatibility_layer_audio_output_test EXCLUDE_FROM_ALL
    aurora/tests/audio_output_test.cpp
    aurora/audio_output.cpp
)
target_link_libraries(android_compatibility_layer_audio_output_test PRIVATE Qt5::Multimedia pthread)

set(ANDROID_COMPATIBILITY_LAYER_FFMPEG7_INCLUDE_DIR "" CACHE PATH
    "Directory containing matching FFmpeg 7 libavcodec and libavutil headers")
add_executable(android_compatibility_layer_codec_media_test EXCLUDE_FROM_ALL
    aurora/tests/codec_audio_test.cpp
    aurora/codec_media_host.cpp
    aurora/codec_mpp.cpp
    aurora/audio_mp3_codec.cpp
    $<TARGET_OBJECTS:acl_ffmpeg8_test>
)
add_library(acl_ffmpeg8_test OBJECT EXCLUDE_FROM_ALL aurora/codec_audio.cpp)
set_target_properties(acl_ffmpeg8_test PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_dependencies(acl_ffmpeg8_test acl_ffmpeg8_build)
target_include_directories(acl_ffmpeg8_test PRIVATE "${FFMPEG8_OUTPUT}/include")
target_compile_definitions(acl_ffmpeg8_test PRIVATE ACL_FFMPEG_8
    "ACL_FFMPEG8_TEST_DIRECTORY=\"${FFMPEG8_OUTPUT}/lib\"")
target_link_libraries(acl_ffmpeg8_test PRIVATE Qt5::Core)
if(ANDROID_COMPATIBILITY_LAYER_FFMPEG7_INCLUDE_DIR)
    target_sources(android_compatibility_layer_codec_media_test PRIVATE $<TARGET_OBJECTS:acl_ffmpeg7>)
    target_compile_definitions(android_compatibility_layer_codec_media_test PRIVATE ACL_WITH_FFMPEG7_BACKEND)
endif()
target_link_libraries(android_compatibility_layer_codec_media_test PRIVATE Qt5::Core dl)

add_executable(android_compatibility_layer_codec_fallback_test EXCLUDE_FROM_ALL
    aurora/tests/codec_fallback_test.cpp aurora/codec_media_host.cpp)

add_library(acl_fake_mpp SHARED EXCLUDE_FROM_ALL aurora/tests/fake_mpp.cpp)
set_target_properties(acl_fake_mpp PROPERTIES OUTPUT_NAME rockchip_mpp SOVERSION 1
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/mpp-test")
add_executable(android_compatibility_layer_codec_mpp_test EXCLUDE_FROM_ALL
    aurora/tests/codec_mpp_test.cpp aurora/codec_mpp.cpp)
add_executable(android_compatibility_layer_codec_mpp_timing_test EXCLUDE_FROM_ALL
    aurora/tests/codec_mpp_timing_test.cpp)
target_link_libraries(android_compatibility_layer_codec_mpp_timing_test PRIVATE dl)
add_dependencies(android_compatibility_layer_codec_mpp_test acl_fake_mpp)
set_target_properties(android_compatibility_layer_codec_mpp_test PROPERTIES
    BUILD_RPATH "${CMAKE_CURRENT_BINARY_DIR}/mpp-test")
target_link_libraries(android_compatibility_layer_codec_mpp_test PRIVATE dl)
add_library(acl_fake_mpp_optional SHARED EXCLUDE_FROM_ALL aurora/tests/fake_mpp.cpp)
target_compile_definitions(acl_fake_mpp_optional PRIVATE FAKE_MPP_OMIT_OPTIONAL)
set_target_properties(acl_fake_mpp_optional PROPERTIES OUTPUT_NAME rockchip_mpp SOVERSION 1
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/mpp-optional-test")
add_executable(android_compatibility_layer_codec_mpp_optional_test EXCLUDE_FROM_ALL
    aurora/tests/codec_mpp_test.cpp aurora/codec_mpp.cpp)
add_dependencies(android_compatibility_layer_codec_mpp_optional_test acl_fake_mpp_optional)
set_target_properties(android_compatibility_layer_codec_mpp_optional_test PROPERTIES
    BUILD_RPATH "${CMAKE_CURRENT_BINARY_DIR}/mpp-optional-test")
target_link_libraries(android_compatibility_layer_codec_mpp_optional_test PRIVATE dl)
add_executable(android_compatibility_layer_codec_mpp_routed_test EXCLUDE_FROM_ALL
    aurora/tests/codec_mpp_routed_test.cpp aurora/codec_media_host.cpp aurora/codec_mpp.cpp)
add_dependencies(android_compatibility_layer_codec_mpp_routed_test acl_fake_mpp)
set_target_properties(android_compatibility_layer_codec_mpp_routed_test PROPERTIES
    BUILD_RPATH "${CMAKE_CURRENT_BINARY_DIR}/mpp-test")
target_link_libraries(android_compatibility_layer_codec_mpp_routed_test PRIVATE dl)
add_library(acl_fake_mpp_incomplete SHARED EXCLUDE_FROM_ALL aurora/tests/fake_mpp_incomplete.cpp)
set_target_properties(acl_fake_mpp_incomplete PROPERTIES OUTPUT_NAME rockchip_mpp SOVERSION 1
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/mpp-incomplete-test")
add_executable(android_compatibility_layer_codec_mpp_unavailable_test EXCLUDE_FROM_ALL
    aurora/tests/codec_mpp_unavailable_test.cpp aurora/codec_mpp.cpp)
add_dependencies(android_compatibility_layer_codec_mpp_unavailable_test acl_fake_mpp_incomplete)
set_target_properties(android_compatibility_layer_codec_mpp_unavailable_test PROPERTIES
    BUILD_RPATH "${CMAKE_CURRENT_BINARY_DIR}/mpp-incomplete-test")
target_link_libraries(android_compatibility_layer_codec_mpp_unavailable_test PRIVATE dl)

add_executable(android_compatibility_layer_codec_packet_test EXCLUDE_FROM_ALL
    aurora/tests/codec_packet_test.cpp)
add_dependencies(android_compatibility_layer_codec_packet_test acl_ffmpeg8_build)
target_include_directories(android_compatibility_layer_codec_packet_test PRIVATE "${FFMPEG8_OUTPUT}/include")
target_compile_definitions(android_compatibility_layer_codec_packet_test PRIVATE ACL_FFMPEG_8
    "ACL_FFMPEG8_TEST_DIRECTORY=\"${FFMPEG8_OUTPUT}/lib\"")
target_link_libraries(android_compatibility_layer_codec_packet_test PRIVATE Qt5::Core)

add_executable(android_compatibility_layer_codec_demux_test EXCLUDE_FROM_ALL
    aurora/tests/codec_demux_test.cpp aurora/codec_demux.cpp)
add_dependencies(android_compatibility_layer_codec_demux_test acl_ffmpeg8_build)
target_include_directories(android_compatibility_layer_codec_demux_test PRIVATE "${FFMPEG8_OUTPUT}/include")
target_compile_definitions(android_compatibility_layer_codec_demux_test PRIVATE
    "ACL_FFMPEG8_TEST_DIRECTORY=\"${FFMPEG8_OUTPUT}/lib\"")
target_link_libraries(android_compatibility_layer_codec_demux_test PRIVATE Qt5::Core)

add_executable(android_compatibility_layer_codec_ndk_test EXCLUDE_FROM_ALL
    aurora/tests/codec_ndk_test.cpp aurora/codec_demux.cpp aurora/codec_media_host.cpp aurora/codec_mpp.cpp
    aurora/audio_mp3_codec.cpp $<TARGET_OBJECTS:acl_ffmpeg8_test> ${CORE_SOURCES} ${ZLIB_SOURCES})
add_dependencies(android_compatibility_layer_codec_ndk_test acl_ffmpeg8_build)
target_include_directories(android_compatibility_layer_codec_ndk_test PRIVATE
    "${FFMPEG8_OUTPUT}/include" core/third_party/zlib)
target_compile_definitions(android_compatibility_layer_codec_ndk_test PRIVATE
    _GNU_SOURCE MEGLER_NO_EMBEDDED_TESTS "ACL_FFMPEG8_TEST_DIRECTORY=\"${FFMPEG8_OUTPUT}/lib\"")
target_link_libraries(android_compatibility_layer_codec_ndk_test PRIVATE Qt5::Core m pthread dl)

add_library(acl_ffmpeg8_missing_test OBJECT EXCLUDE_FROM_ALL aurora/codec_audio.cpp)
set_target_properties(acl_ffmpeg8_missing_test PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_dependencies(acl_ffmpeg8_missing_test acl_ffmpeg8_build)
target_include_directories(acl_ffmpeg8_missing_test PRIVATE "${FFMPEG8_OUTPUT}/include")
target_compile_definitions(acl_ffmpeg8_missing_test PRIVATE ACL_FFMPEG_8
    "ACL_FFMPEG8_TEST_DIRECTORY=\"${FFMPEG8_OUTPUT}/missing\"")
target_link_libraries(acl_ffmpeg8_missing_test PRIVATE Qt5::Core)
add_library(acl_codec_fake_avcodec SHARED EXCLUDE_FROM_ALL aurora/tests/fake_avcodec.c)
set_target_properties(acl_codec_fake_avcodec PROPERTIES OUTPUT_NAME avcodec SOVERSION 61
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/codec-test-fake")
add_executable(android_compatibility_layer_codec_unavailable_test EXCLUDE_FROM_ALL
    aurora/tests/codec_unavailable_test.cpp aurora/codec_media_host.cpp aurora/codec_mpp.cpp
    aurora/audio_mp3_codec.cpp $<TARGET_OBJECTS:acl_ffmpeg8_missing_test>)
add_dependencies(android_compatibility_layer_codec_unavailable_test acl_codec_fake_avcodec)
target_link_libraries(android_compatibility_layer_codec_unavailable_test PRIVATE Qt5::Core dl)
if(ANDROID_COMPATIBILITY_LAYER_FFMPEG7_INCLUDE_DIR)
    target_sources(android_compatibility_layer_codec_unavailable_test PRIVATE $<TARGET_OBJECTS:acl_ffmpeg7>)
    target_compile_definitions(android_compatibility_layer_codec_unavailable_test PRIVATE ACL_WITH_FFMPEG7_BACKEND)
    add_executable(android_compatibility_layer_codec_ffmpeg7_fallback_test EXCLUDE_FROM_ALL
        aurora/tests/codec_audio_test.cpp aurora/codec_media_host.cpp aurora/codec_mpp.cpp
        aurora/audio_mp3_codec.cpp $<TARGET_OBJECTS:acl_ffmpeg8_missing_test>
        $<TARGET_OBJECTS:acl_ffmpeg7>)
    target_compile_definitions(android_compatibility_layer_codec_ffmpeg7_fallback_test PRIVATE ACL_WITH_FFMPEG7_BACKEND)
    target_link_libraries(android_compatibility_layer_codec_ffmpeg7_fallback_test PRIVATE Qt5::Core dl)
endif()

add_executable(android_compatibility_layer_audio_resampling_test EXCLUDE_FROM_ALL aurora/tests/audio_resampling_test.c)
target_compile_options(android_compatibility_layer_audio_resampling_test PRIVATE -ffunction-sections -fdata-sections)
target_link_libraries(android_compatibility_layer_audio_resampling_test PRIVATE m -Wl,--gc-sections)

add_executable(android_compatibility_layer_background_sampler_test EXCLUDE_FROM_ALL
    core/tests/background-sampler/sampler_test.c)
target_compile_definitions(android_compatibility_layer_background_sampler_test PRIVATE _GNU_SOURCE MEGLER_NO_EMBEDDED_TESTS)
target_compile_options(android_compatibility_layer_background_sampler_test PRIVATE -UNDEBUG -ffunction-sections -fdata-sections)
target_link_options(android_compatibility_layer_background_sampler_test PRIVATE -Wl,--gc-sections)
target_link_libraries(android_compatibility_layer_background_sampler_test PRIVATE pthread)

add_executable(android_compatibility_layer_microphone_host_test EXCLUDE_FROM_ALL
    aurora/tests/microphone_host_test.cpp aurora/microphone_host.cpp)
target_link_libraries(android_compatibility_layer_microphone_host_test PRIVATE Qt5::Multimedia pthread)

add_executable(android_compatibility_layer_microphone_native_test EXCLUDE_FROM_ALL
    core/tests/microphone-native/microphone_native_test.c)
target_compile_definitions(android_compatibility_layer_microphone_native_test PRIVATE _GNU_SOURCE MEGLER_NO_EMBEDDED_TESTS)
target_compile_options(android_compatibility_layer_microphone_native_test PRIVATE -ffunction-sections -fdata-sections)
target_link_options(android_compatibility_layer_microphone_native_test PRIVATE -Wl,--gc-sections)
target_link_libraries(android_compatibility_layer_microphone_native_test PRIVATE pthread)

add_executable(android_compatibility_layer_back_background_test EXCLUDE_FROM_ALL
    core/tests/back-background/observer_test.c)
target_compile_definitions(android_compatibility_layer_back_background_test PRIVATE _GNU_SOURCE MEGLER_NO_EMBEDDED_TESTS)
target_compile_options(android_compatibility_layer_back_background_test PRIVATE -ffunction-sections -fdata-sections)
target_link_options(android_compatibility_layer_back_background_test PRIVATE -Wl,--gc-sections)
target_link_libraries(android_compatibility_layer_back_background_test PRIVATE pthread)

add_executable(android_compatibility_layer_audio_mp3_codec_test EXCLUDE_FROM_ALL
    aurora/tests/audio_mp3_codec_test.cpp
    aurora/audio_mp3_codec.cpp
)
target_link_libraries(android_compatibility_layer_audio_mp3_codec_test PRIVATE pthread)

add_executable(android_compatibility_layer_media_mp3_host_test EXCLUDE_FROM_ALL
    aurora/tests/media_mp3_host_test.cpp
    aurora/media_mp3_host.cpp
)
target_link_libraries(android_compatibility_layer_media_mp3_host_test PRIVATE Qt5::Multimedia)

add_executable(android_compatibility_layer_audio_preview_codec_test EXCLUDE_FROM_ALL
    aurora/tests/audio_preview_codec_test.cpp
    aurora/preview.cpp
    aurora/preview.h
    aurora/native_text_input.cpp aurora/native_text_input.h
    aurora/preview_frame_export.cpp aurora/preview_frame_export.h
    aurora/notification_host.cpp aurora/notification_host.h
    aurora/error_log.cpp aurora/error_log.h
    aurora/memory_log_bus.cpp aurora/memory_log_bus.h
    aurora/shared_folders.cpp
    aurora/shared_folders.h
    aurora/audio_mp3_codec.cpp
    aurora/media_mp3_host.cpp
    aurora/log_channel.cpp
    aurora/log_channel.h
)
target_compile_definitions(android_compatibility_layer_audio_preview_codec_test PRIVATE ACL_TEST_ALLOW_NO_NATIVE_SCENE)
target_link_libraries(android_compatibility_layer_audio_preview_codec_test PRIVATE Qt5::Quick Qt5::Multimedia Qt5::Network Qt5::DBus pthread)

add_executable(android_compatibility_layer_preview_theme_icon_test EXCLUDE_FROM_ALL
    aurora/tests/preview_theme_icon_test.cpp
    aurora/preview_theme_icon.cpp aurora/preview_theme_icon.h)
target_include_directories(android_compatibility_layer_preview_theme_icon_test PRIVATE ${SILICA_INCLUDE_DIR})
target_link_libraries(android_compatibility_layer_preview_theme_icon_test PRIVATE Qt5::Gui ${SILICA_LIBRARY} pthread)

add_executable(android_compatibility_layer_preview_theme_icon_names_test EXCLUDE_FROM_ALL
    aurora/tests/preview_theme_icon_names_test.cpp)
target_include_directories(android_compatibility_layer_preview_theme_icon_names_test PRIVATE ${SILICA_INCLUDE_DIR})
target_link_libraries(android_compatibility_layer_preview_theme_icon_names_test PRIVATE Qt5::Gui ${SILICA_LIBRARY} pthread)

add_executable(android_compatibility_layer_preview_theme_icon_cache_test EXCLUDE_FROM_ALL
    aurora/tests/preview_theme_icon_cache_test.cpp)
target_include_directories(android_compatibility_layer_preview_theme_icon_cache_test PRIVATE ${SILICA_INCLUDE_DIR})
target_link_libraries(android_compatibility_layer_preview_theme_icon_cache_test PRIVATE Qt5::Gui ${SILICA_LIBRARY} pthread)

if(UNIX AND NOT APPLE)
    add_executable(android_compatibility_layer_theme_icon_native_test EXCLUDE_FROM_ALL
        core/tests/aurora-widget-style/theme_icon_native_test.c)
    target_compile_definitions(android_compatibility_layer_theme_icon_native_test PRIVATE _GNU_SOURCE MEGLER_NO_EMBEDDED_TESTS)
    target_compile_options(android_compatibility_layer_theme_icon_native_test PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(android_compatibility_layer_theme_icon_native_test PRIVATE -Wl,--gc-sections)
    target_link_libraries(android_compatibility_layer_theme_icon_native_test PRIVATE pthread)
endif()

get_target_property(AUDIO_PREVIEW_TEST_SOURCES android_compatibility_layer_audio_preview_codec_test SOURCES)

add_executable(android_compatibility_layer_preview_no_scene_test EXCLUDE_FROM_ALL ${AUDIO_PREVIEW_TEST_SOURCES})
target_link_libraries(android_compatibility_layer_preview_no_scene_test PRIVATE
    Qt5::Quick Qt5::Multimedia Qt5::Network Qt5::DBus pthread)

add_executable(android_compatibility_layer_preview_cover_media_test EXCLUDE_FROM_ALL
    aurora/tests/preview_cover_media_test.cpp)
target_compile_options(android_compatibility_layer_preview_cover_media_test PRIVATE -ffunction-sections -fdata-sections)
target_link_options(android_compatibility_layer_preview_cover_media_test PRIVATE -Wl,--gc-sections)
target_link_libraries(android_compatibility_layer_preview_cover_media_test PRIVATE
    Qt5::Quick Qt5::Multimedia Qt5::Network Qt5::DBus pthread)

set(COVER_RUNTIME_TEST_SOURCES ${AUDIO_PREVIEW_TEST_SOURCES})
list(REMOVE_ITEM COVER_RUNTIME_TEST_SOURCES aurora/tests/audio_preview_codec_test.cpp)
add_executable(android_compatibility_layer_preview_cover_runtime_test EXCLUDE_FROM_ALL
    aurora/tests/preview_cover_runtime_test.cpp ${COVER_RUNTIME_TEST_SOURCES})
target_link_libraries(android_compatibility_layer_preview_cover_runtime_test PRIVATE
    Qt5::Quick Qt5::Multimedia Qt5::Network Qt5::DBus pthread)

add_executable(android_compatibility_layer_preview_back_gpu_test EXCLUDE_FROM_ALL
    ${AUDIO_PREVIEW_TEST_SOURCES}
    aurora/native_gpu_metrics.cpp
    aurora/refresh_offscreen_surface.cpp aurora/refresh_offscreen_surface.h
    aurora/preview_scene_composition.cpp aurora/preview_scene_composition.h
    aurora/preview_scene_segment.cpp aurora/preview_scene_segment.h
    aurora/preview_scene_path_item.cpp aurora/preview_scene_path_item.h
    aurora/preview_scene_image_item.cpp aurora/preview_scene_image_item.h
    aurora/preview_gpu.cpp aurora/preview_gpu.h
    aurora/embedded_gpu_transport.cpp aurora/embedded_gpu_transport.h
    aurora/egl_frame_transport.c)
target_compile_definitions(android_compatibility_layer_preview_back_gpu_test PRIVATE
    MG_EXPERIMENTAL_GPU_COMPOSITION MG_EXPERIMENTAL_GPU_CANVAS)
target_include_directories(android_compatibility_layer_preview_back_gpu_test PRIVATE ${EGL_INCLUDE_DIRS} ${GLES2_INCLUDE_DIRS} ${Qt5Gui_PRIVATE_INCLUDE_DIRS})
target_link_libraries(android_compatibility_layer_preview_back_gpu_test PRIVATE
    Qt5::Quick Qt5::Multimedia Qt5::Network Qt5::DBus ${EGL_LDFLAGS} ${GLES2_LDFLAGS} pthread dl)

add_executable(android_compatibility_layer_notification_host_test EXCLUDE_FROM_ALL
    aurora/tests/notification_host_test.cpp
    aurora/notification_host.cpp aurora/notification_host.h)
target_link_libraries(android_compatibility_layer_notification_host_test PRIVATE Qt5::Core Qt5::DBus)

set(EMBEDDED_PREVIEW_TEST_SOURCES
    aurora/tests/embedded_preview_test.cpp
    aurora/embedded_preview.cpp aurora/embedded_preview.h aurora/scene_frame_probe.cpp aurora/scene_frame_probe.h
    aurora/preview_scene_wire.cpp aurora/preview_scene_wire.h
    aurora/preview.cpp aurora/preview.h
    aurora/native_text_input.cpp aurora/native_text_input.h
    aurora/notification_host.cpp aurora/notification_host.h
    aurora/preview_keyboard.cpp aurora/preview_keyboard.h
    aurora/system_clipboard_host.cpp aurora/system_clipboard_host.h
    aurora/picker_host.cpp aurora/picker_host.h
    aurora/error_log.cpp aurora/error_log.h
    aurora/memory_log_bus.cpp aurora/memory_log_bus.h
    aurora/shared_folders.cpp aurora/shared_folders.h
    aurora/preview_image.cpp aurora/preview_frame_export.cpp aurora/preview_frame_export.h
    aurora/audio_mp3_codec.cpp
    aurora/media_mp3_host.cpp aurora/log_channel.cpp aurora/log_channel.h
    aurora/store_preview_supervisor.cpp aurora/store_preview_supervisor.h
    core/src/drivers/mg_store_restart.c)
add_executable(android_compatibility_layer_embedded_preview_test EXCLUDE_FROM_ALL
    ${EMBEDDED_PREVIEW_TEST_SOURCES})
target_compile_definitions(android_compatibility_layer_embedded_preview_test PRIVATE _GNU_SOURCE)
target_link_libraries(android_compatibility_layer_embedded_preview_test PRIVATE Qt5::Quick Qt5::Multimedia Qt5::Network Qt5::DBus ${RUNTIME_MANAGER_LDFLAGS} pthread)

    add_executable(android_compatibility_layer_embedded_preview_gpu_test EXCLUDE_FROM_ALL
        ${EMBEDDED_PREVIEW_TEST_SOURCES}
        aurora/native_gpu_metrics.cpp
        aurora/refresh_offscreen_surface.cpp aurora/refresh_offscreen_surface.h
        aurora/preview_scene_composition.cpp aurora/preview_scene_composition.h
        aurora/preview_scene_segment.cpp aurora/preview_scene_segment.h
        aurora/preview_scene_path_item.cpp aurora/preview_scene_path_item.h
        aurora/preview_scene_image_item.cpp aurora/preview_scene_image_item.h
        aurora/embedded_gpu_transport.cpp aurora/embedded_gpu_transport.h
        aurora/embedded_scene_resources.cpp aurora/embedded_scene_resources.h
        aurora/embedded_scene_sender.cpp aurora/embedded_scene_sender.h
        aurora/preview_gpu.cpp aurora/preview_gpu.h
        aurora/preview_gpu_canvas.cpp aurora/preview_gpu_canvas.h aurora/egl_video_nv12.cpp
        aurora/egl_frame_transport.c)
    target_compile_definitions(android_compatibility_layer_embedded_preview_gpu_test PRIVATE
        _GNU_SOURCE MG_EXPERIMENTAL_GPU_COMPOSITION MG_EXPERIMENTAL_GPU_CANVAS ACL_TEST_LEGACY_EMBEDDED_GPU)
    target_include_directories(android_compatibility_layer_embedded_preview_gpu_test PRIVATE ${EGL_INCLUDE_DIRS} ${GLES2_INCLUDE_DIRS} ${Qt5Gui_PRIVATE_INCLUDE_DIRS})
    target_link_libraries(android_compatibility_layer_embedded_preview_gpu_test PRIVATE
        Qt5::Quick Qt5::Multimedia Qt5::Network Qt5::DBus ${RUNTIME_MANAGER_LDFLAGS} ${EGL_LDFLAGS} ${GLES2_LDFLAGS} pthread dl)

add_executable(android_compatibility_layer_gallery_host_test EXCLUDE_FROM_ALL
    aurora/tests/gallery_host_test.cpp aurora/picker_host.h)
target_link_libraries(android_compatibility_layer_gallery_host_test PRIVATE Qt5::Core Qt5::Gui ${RUNTIME_MANAGER_LDFLAGS})

add_executable(android_compatibility_layer_embedded_preview_silica_test EXCLUDE_FROM_ALL
    aurora/tests/embedded_preview_silica_test.cpp
    aurora/tests/embedded_preview_silica_test.qml
    aurora/refresh_offscreen_surface.cpp aurora/refresh_offscreen_surface.h
    aurora/preview_scene_composition.cpp aurora/preview_scene_composition.h
    aurora/preview_scene_segment.cpp aurora/preview_scene_segment.h
    aurora/preview_scene_path_item.cpp aurora/preview_scene_path_item.h
    aurora/preview_scene_image_item.cpp aurora/preview_scene_image_item.h
    aurora/preview_scene_transform.cpp aurora/preview_scene_transform.h
    aurora/egl_frame_transport.c)
target_link_libraries(android_compatibility_layer_embedded_preview_silica_test PRIVATE
    Qt5::Quick ${EGL_LDFLAGS} ${GLES2_LDFLAGS})
target_include_directories(android_compatibility_layer_embedded_preview_silica_test PRIVATE
    ${Qt5Gui_PRIVATE_INCLUDE_DIRS})

add_executable(android_compatibility_layer_install_request_qml_test EXCLUDE_FROM_ALL
    aurora/tests/install_request_qml_test.cpp
    aurora/side_mouse_buttons.cpp aurora/side_mouse_buttons.h
    aurora/refresh_offscreen_surface.cpp aurora/refresh_offscreen_surface.h
    aurora/preview_scene_composition.cpp aurora/preview_scene_composition.h
    aurora/preview_scene_segment.cpp aurora/preview_scene_segment.h
    aurora/preview_scene_path_item.cpp aurora/preview_scene_path_item.h
    aurora/preview_scene_image_item.cpp aurora/preview_scene_image_item.h
    aurora/preview_scene_transform.cpp aurora/preview_scene_transform.h
    aurora/egl_frame_transport.c)
target_link_libraries(android_compatibility_layer_install_request_qml_test PRIVATE
    Qt5::Quick Qt5::Test ${EGL_LDFLAGS} ${GLES2_LDFLAGS})
target_include_directories(android_compatibility_layer_install_request_qml_test PRIVATE
    ${Qt5Gui_PRIVATE_INCLUDE_DIRS})

add_executable(android_compatibility_layer_preview_navigation_silica_test EXCLUDE_FROM_ALL
    aurora/tests/preview_navigation_silica_test.cpp
    aurora/refresh_offscreen_surface.cpp aurora/refresh_offscreen_surface.h
    aurora/preview_scene_composition.cpp aurora/preview_scene_composition.h
    aurora/preview_scene_segment.cpp aurora/preview_scene_segment.h
    aurora/preview_scene_transform.cpp
    aurora/preview_scene_transform.h
    aurora/preview_scene_command_model.cpp
    aurora/preview_scene_command_model.h
    aurora/egl_frame_transport.c
    aurora/preview_scene_egl_texture.h
    aurora/preview_scene_image_item.cpp
    aurora/preview_scene_image_item.h
    aurora/preview_scene_path_item.cpp
    aurora/preview_scene_path_item.h)
target_link_libraries(android_compatibility_layer_preview_navigation_silica_test PRIVATE
    Qt5::Quick ${EGL_LDFLAGS} ${GLES2_LDFLAGS})
target_include_directories(android_compatibility_layer_preview_navigation_silica_test PRIVATE ${Qt5Gui_PRIVATE_INCLUDE_DIRS})

add_executable(android_compatibility_layer_preview_scene_path_test EXCLUDE_FROM_ALL
    aurora/tests/preview_scene_path_item_test.cpp
    aurora/preview_scene_path_item.cpp
    aurora/preview_scene_path_item.h)
target_link_libraries(android_compatibility_layer_preview_scene_path_test PRIVATE Qt5::Quick)
target_include_directories(android_compatibility_layer_preview_scene_path_test PRIVATE ${Qt5Gui_PRIVATE_INCLUDE_DIRS})

add_executable(android_compatibility_layer_preview_scene_gradient_test EXCLUDE_FROM_ALL
    aurora/tests/preview_scene_gradient_test.cpp
    aurora/preview_scene_path_item.cpp
    aurora/preview_scene_path_item.h)
target_link_libraries(android_compatibility_layer_preview_scene_gradient_test PRIVATE Qt5::Quick)
target_include_directories(android_compatibility_layer_preview_scene_gradient_test PRIVATE ${Qt5Gui_PRIVATE_INCLUDE_DIRS})

add_executable(android_compatibility_layer_preview_scene_segment_test EXCLUDE_FROM_ALL
    aurora/tests/preview_scene_segment_test.cpp
    aurora/refresh_offscreen_surface.cpp aurora/refresh_offscreen_surface.h
    aurora/preview_scene_composition.cpp
    aurora/preview_scene_composition.h
    aurora/preview_scene_segment.cpp
    aurora/preview_scene_segment.h
    aurora/preview_scene_frame.h
    aurora/preview_scene_path_item.cpp
    aurora/preview_scene_path_item.h
    aurora/preview_scene_image_item.cpp
    aurora/preview_scene_image_item.h
    aurora/egl_frame_transport.c)
target_link_libraries(android_compatibility_layer_preview_scene_segment_test PRIVATE
    Qt5::Quick ${EGL_LDFLAGS} ${GLES2_LDFLAGS})
target_include_directories(android_compatibility_layer_preview_scene_segment_test PRIVATE ${Qt5Gui_PRIVATE_INCLUDE_DIRS})

add_executable(android_compatibility_layer_preview_scene_control_clip_test EXCLUDE_FROM_ALL
    aurora/tests/preview_scene_control_clip_test.cpp
    aurora/refresh_offscreen_surface.cpp aurora/refresh_offscreen_surface.h
    aurora/preview_scene_composition.cpp aurora/preview_scene_composition.h
    aurora/preview_scene_segment.cpp aurora/preview_scene_segment.h
    aurora/preview_scene_path_item.cpp aurora/preview_scene_path_item.h
    aurora/preview_scene_image_item.cpp aurora/preview_scene_image_item.h
    aurora/egl_frame_transport.c)
target_link_libraries(android_compatibility_layer_preview_scene_control_clip_test PRIVATE
    Qt5::Quick ${EGL_LDFLAGS} ${GLES2_LDFLAGS})
target_include_directories(android_compatibility_layer_preview_scene_control_clip_test PRIVATE ${Qt5Gui_PRIVATE_INCLUDE_DIRS})

add_executable(android_compatibility_layer_native_pull_refresh_test EXCLUDE_FROM_ALL
    aurora/tests/native_pull_refresh_test.cpp)
target_link_libraries(android_compatibility_layer_native_pull_refresh_test PRIVATE Qt5::Quick)

add_executable(android_compatibility_layer_preview_scene_pool_test EXCLUDE_FROM_ALL
    aurora/tests/preview_scene_pool_test.cpp
    aurora/preview_scene_segment.cpp aurora/preview_scene_segment.h
    aurora/preview_scene_path_item.cpp aurora/preview_scene_path_item.h
    aurora/preview_scene_image_item.cpp aurora/preview_scene_image_item.h
    aurora/egl_frame_transport.c)
target_link_libraries(android_compatibility_layer_preview_scene_pool_test PRIVATE
    Qt5::Quick ${EGL_LDFLAGS} ${GLES2_LDFLAGS})
target_compile_definitions(android_compatibility_layer_preview_scene_pool_test PRIVATE MEGLER_TEST_POOL_THREAD)
target_include_directories(android_compatibility_layer_preview_scene_pool_test PRIVATE ${Qt5Gui_PRIVATE_INCLUDE_DIRS})

add_executable(android_compatibility_layer_preview_scene_clip_budget_test EXCLUDE_FROM_ALL
    aurora/tests/preview_scene_clip_budget_test.cpp
    aurora/preview_scene_segment.h
    aurora/preview_scene_path_item.cpp aurora/preview_scene_path_item.h
    aurora/preview_scene_image_item.cpp aurora/preview_scene_image_item.h
    aurora/egl_frame_transport.c)
target_link_libraries(android_compatibility_layer_preview_scene_clip_budget_test PRIVATE
    Qt5::Quick ${EGL_LDFLAGS} ${GLES2_LDFLAGS})
target_include_directories(android_compatibility_layer_preview_scene_clip_budget_test PRIVATE ${Qt5Gui_PRIVATE_INCLUDE_DIRS})

add_executable(android_compatibility_layer_preview_scene_recovery_test EXCLUDE_FROM_ALL
    aurora/tests/preview_scene_recovery_test.cpp
    aurora/preview_scene_segment.cpp)
target_link_libraries(android_compatibility_layer_preview_scene_recovery_test PRIVATE Qt5::Quick)
target_include_directories(android_compatibility_layer_preview_scene_recovery_test PRIVATE ${Qt5Gui_PRIVATE_INCLUDE_DIRS})

add_executable(android_compatibility_layer_preview_scene_src_atop_gles_test EXCLUDE_FROM_ALL
    aurora/tests/preview_scene_src_atop_gles_test.cpp
    aurora/preview_scene_segment.cpp aurora/preview_scene_segment.h
    aurora/preview_scene_path_item.cpp aurora/preview_scene_path_item.h
    aurora/preview_scene_image_item.cpp aurora/preview_scene_image_item.h
    aurora/egl_frame_transport.c)
target_link_libraries(android_compatibility_layer_preview_scene_src_atop_gles_test PRIVATE
    Qt5::Quick ${EGL_LDFLAGS} ${GLES2_LDFLAGS})
target_include_directories(android_compatibility_layer_preview_scene_src_atop_gles_test PRIVATE ${Qt5Gui_PRIVATE_INCLUDE_DIRS})

add_executable(android_compatibility_layer_native_scene_timings_test EXCLUDE_FROM_ALL
    aurora/tests/native_scene_timings_test.cpp)
target_link_libraries(android_compatibility_layer_native_scene_timings_test PRIVATE Qt5::Core)

add_executable(android_compatibility_layer_egl_frame_transport_benchmark EXCLUDE_FROM_ALL
    aurora/tests/egl_frame_transport_benchmark.c aurora/egl_frame_transport.c)
set_target_properties(android_compatibility_layer_egl_frame_transport_benchmark PROPERTIES C_STANDARD 11)
target_link_libraries(android_compatibility_layer_egl_frame_transport_benchmark PRIVATE
    ${EGL_LDFLAGS} ${GLES2_LDFLAGS})

add_executable(android_compatibility_layer_preview_scene_gpu_benchmark EXCLUDE_FROM_ALL
    aurora/tests/preview_scene_gpu_benchmark.cpp aurora/native_gpu_metrics.cpp
    aurora/preview_scene_segment.cpp aurora/preview_scene_segment.h
    aurora/preview_scene_path_item.cpp aurora/preview_scene_path_item.h
    aurora/preview_scene_image_item.cpp aurora/preview_scene_image_item.h
    aurora/egl_frame_transport.c)
target_link_libraries(android_compatibility_layer_preview_scene_gpu_benchmark PRIVATE
    Qt5::Quick ${EGL_LDFLAGS} ${GLES2_LDFLAGS} dl)
target_include_directories(android_compatibility_layer_preview_scene_gpu_benchmark PRIVATE
    ${Qt5Gui_PRIVATE_INCLUDE_DIRS})

add_executable(android_compatibility_layer_preview_scene_text_qml_test EXCLUDE_FROM_ALL
    aurora/tests/preview_scene_text_qml_test.cpp
    aurora/preview_scene_segment.cpp aurora/preview_scene_segment.h
    aurora/preview_scene_path_item.cpp aurora/preview_scene_path_item.h
    aurora/preview_scene_image_item.cpp aurora/preview_scene_image_item.h
    aurora/egl_frame_transport.c)
target_link_libraries(android_compatibility_layer_preview_scene_text_qml_test PRIVATE
    Qt5::Quick ${EGL_LDFLAGS} ${GLES2_LDFLAGS})
target_include_directories(android_compatibility_layer_preview_scene_text_qml_test PRIVATE ${Qt5Gui_PRIVATE_INCLUDE_DIRS})

add_executable(android_compatibility_layer_preview_scene_image_qml_test EXCLUDE_FROM_ALL
    aurora/tests/preview_scene_image_qml_test.cpp
    aurora/tests/preview_scene_image_qml_test.qml
    aurora/preview_scene_segment.cpp aurora/preview_scene_segment.h
    aurora/preview_scene_path_item.cpp aurora/preview_scene_path_item.h
    aurora/egl_frame_transport.c
    aurora/preview_scene_egl_texture.h
    aurora/preview_scene_image_item.cpp
    aurora/preview_scene_image_item.h)
target_link_libraries(android_compatibility_layer_preview_scene_image_qml_test PRIVATE
    Qt5::Quick ${EGL_LDFLAGS} ${GLES2_LDFLAGS})
target_include_directories(android_compatibility_layer_preview_scene_image_qml_test PRIVATE ${Qt5Gui_PRIVATE_INCLUDE_DIRS})

add_executable(android_compatibility_layer_preview_cover_qml_test EXCLUDE_FROM_ALL
    aurora/tests/preview_cover_qml_test.cpp)
target_link_libraries(android_compatibility_layer_preview_cover_qml_test PRIVATE Qt5::Quick)

add_executable(android_compatibility_layer_audio_mixer_path_test EXCLUDE_FROM_ALL
    aurora/tests/audio_mixer_path_test.cpp
    aurora/audio_output.cpp
    aurora/audio_mp3_codec.cpp
    core/src/ndk/mg_audio.c
    core/src/ndk/mg_aaudio.c
    core/src/drivers/mg_java_media.c
    core/src/mg_base.c
    core/src/host/mg_host_common.c
    core/src/host/mg_host_posix.c
)
target_compile_definitions(android_compatibility_layer_audio_mixer_path_test PRIVATE _GNU_SOURCE)
target_compile_options(android_compatibility_layer_audio_mixer_path_test PRIVATE -ffunction-sections -fdata-sections)
target_link_libraries(android_compatibility_layer_audio_mixer_path_test PRIVATE Qt5::Multimedia pthread dl m -Wl,--gc-sections)

add_executable(android_compatibility_layer_apk_store_test EXCLUDE_FROM_ALL
    aurora/tests/apk_store_test.cpp
    aurora/apk_store.cpp
    ${CORE_SOURCES}
    ${TEST_SOURCES}
    ${ZLIB_SOURCES}
)
target_include_directories(android_compatibility_layer_apk_store_test PRIVATE core/third_party/zlib)
target_compile_definitions(android_compatibility_layer_apk_store_test PRIVATE _GNU_SOURCE)
target_link_libraries(android_compatibility_layer_apk_store_test PRIVATE Qt5::Core m pthread dl)

add_executable(android_compatibility_layer_apk_store_library_test EXCLUDE_FROM_ALL
    aurora/tests/apk_store_library_test.cpp
    aurora/apk_store.cpp
)
target_link_libraries(android_compatibility_layer_apk_store_library_test PRIVATE Qt5::Core)

add_executable(android_compatibility_layer_install_request_candidate_test EXCLUDE_FROM_ALL
    aurora/tests/install_request_candidate_test.cpp
    aurora/install_request_candidate.cpp aurora/install_request_prepare.cpp aurora/install_request_prepare.h
    aurora/install_request_snapshot.cpp)
target_link_libraries(android_compatibility_layer_install_request_candidate_test PRIVATE Qt5::Core)

add_executable(android_compatibility_layer_install_request_channel_test EXCLUDE_FROM_ALL
    aurora/tests/install_request_channel_test.cpp aurora/install_request_channel.cpp aurora/install_request_channel.h)
target_link_libraries(android_compatibility_layer_install_request_channel_test PRIVATE Qt5::Network)

add_executable(android_compatibility_layer_install_request_host_test EXCLUDE_FROM_ALL
    aurora/tests/install_request_host_test.cpp aurora/install_request_channel.cpp aurora/install_request_channel.h
    aurora/install_request_host.cpp aurora/install_request_host.h)
target_link_libraries(android_compatibility_layer_install_request_host_test PRIVATE Qt5::Network)

add_executable(android_compatibility_layer_standalone_apk_export_test EXCLUDE_FROM_ALL
    aurora/tests/standalone_apk_export_test.cpp
    aurora/library_app_index.cpp aurora/library_app_index.h
    aurora/standalone_app_mapping.cpp aurora/standalone_app_mapping.h
    aurora/standalone_apk_export.cpp aurora/standalone_apk_export.h
    aurora/external_apk_install.cpp aurora/external_apk_install.h aurora/external_apk_path.cpp
    aurora/install_request_candidate.cpp aurora/install_request_prepare.cpp aurora/install_request_prepare.h
    aurora/install_request_snapshot.cpp aurora/install_request_commit.cpp)
target_link_libraries(android_compatibility_layer_standalone_apk_export_test PRIVATE Qt5::Gui Qt5::DBus)

add_executable(android_compatibility_layer_preview_sessions_test EXCLUDE_FROM_ALL
    aurora/tests/preview_sessions_test.cpp
    aurora/preview_sessions.cpp aurora/preview_sessions.h
    aurora/diagnostic_log.cpp aurora/diagnostic_log.h
    aurora/error_log.cpp aurora/error_log.h
    aurora/memory_log_bus.cpp aurora/memory_log_bus.h
    aurora/preview_activation_channel.cpp aurora/preview_activation_channel.h
    aurora/log_channel.cpp aurora/log_channel.h
    aurora/install_request_channel.cpp aurora/install_request_channel.h
    aurora/install_request_host.cpp aurora/install_request_host.h
    aurora/install_request_candidate.cpp aurora/install_request_prepare.cpp aurora/install_request_prepare.h
    aurora/install_request_snapshot.cpp aurora/install_request_commit.cpp
    aurora/install_request_coordinator.cpp aurora/install_request_coordinator.h)
target_compile_definitions(android_compatibility_layer_preview_sessions_test PRIVATE _GNU_SOURCE)
target_link_libraries(android_compatibility_layer_preview_sessions_test PRIVATE Qt5::Network Qt5::Gui Qt5::DBus)

if(NOT CMAKE_CROSSCOMPILING)
    add_executable(android_compatibility_layer_probe_multitask_test EXCLUDE_FROM_ALL
        aurora/tests/probe_multitask_test.cpp aurora/probe.h
        aurora/apk_store.cpp aurora/external_apk_install.cpp aurora/external_apk_install.h
        aurora/apk_bundle_install.cpp aurora/apk_bundle_install.h
        aurora/worker_process.cpp aurora/worker_process.h
        aurora/microg_install.cpp aurora/microg_install.h
        aurora/shared_folders.cpp aurora/shared_folders.h
        aurora/external_apk_path.cpp aurora/preview_sessions.cpp aurora/preview_sessions.h
        aurora/diagnostic_log.cpp aurora/diagnostic_log.h
        aurora/error_log.cpp aurora/error_log.h
        aurora/memory_log_bus.cpp aurora/memory_log_bus.h
        aurora/preview_activation_channel.cpp aurora/preview_activation_channel.h
        aurora/log_channel.cpp aurora/log_channel.h
        aurora/install_request_channel.cpp aurora/install_request_channel.h
        aurora/install_request_host.cpp aurora/install_request_host.h
        aurora/install_request_candidate.cpp aurora/install_request_prepare.cpp aurora/install_request_prepare.h
        aurora/install_request_snapshot.cpp aurora/install_request_commit.cpp
        aurora/install_request_coordinator.cpp aurora/install_request_coordinator.h
        aurora/standalone_start.cpp aurora/standalone_start.h
        aurora/standalone_app_mapping.cpp aurora/standalone_app_mapping.h
        aurora/rpm_writer.cpp aurora/rpm_signers.cpp aurora/rpm_icon.cpp)
    target_compile_definitions(android_compatibility_layer_probe_multitask_test PRIVATE _GNU_SOURCE ACL_PROBE_TESTING)
    target_include_directories(android_compatibility_layer_probe_multitask_test PRIVATE ${RUNTIME_MANAGER_INCLUDE_DIRS})
    target_link_libraries(android_compatibility_layer_probe_multitask_test PRIVATE Qt5::Quick Qt5::Network Qt5::DBus Qt5::Sql PkgConfig::AURORA ${RUNTIME_MANAGER_LDFLAGS} ${CMAKE_DL_LIBS})
endif()

add_executable(android_compatibility_layer_install_request_commit_test EXCLUDE_FROM_ALL
    aurora/tests/install_request_commit_test.cpp aurora/install_request_commit.cpp)
target_compile_definitions(android_compatibility_layer_install_request_commit_test PRIVATE _GNU_SOURCE)
target_link_libraries(android_compatibility_layer_install_request_commit_test PRIVATE Qt5::Core)
add_executable(android_compatibility_layer_external_apk_install_test EXCLUDE_FROM_ALL
    aurora/tests/external_apk_install_test.cpp aurora/external_apk_install.cpp aurora/external_apk_install.h
    aurora/external_apk_path.cpp aurora/install_request_candidate.cpp
    aurora/install_request_prepare.cpp aurora/install_request_prepare.h
    aurora/install_request_snapshot.cpp aurora/install_request_commit.cpp)
target_compile_definitions(android_compatibility_layer_external_apk_install_test PRIVATE _GNU_SOURCE)
target_link_libraries(android_compatibility_layer_external_apk_install_test PRIVATE Qt5::Core)

add_executable(android_compatibility_layer_worker_process_test EXCLUDE_FROM_ALL
    aurora/tests/worker_process_test.cpp aurora/worker_process.cpp aurora/worker_process.h)
target_link_libraries(android_compatibility_layer_worker_process_test PRIVATE Qt5::Core)

add_executable(android_compatibility_layer_install_request_real_test EXCLUDE_FROM_ALL
    aurora/tests/install_request_real_test.cpp aurora/install_request_candidate.cpp
    aurora/install_request_snapshot.cpp aurora/apk_store.cpp
    ${CORE_SOURCES} ${TEST_SOURCES} ${ZLIB_SOURCES})
target_include_directories(android_compatibility_layer_install_request_real_test PRIVATE core/third_party/zlib)
target_compile_definitions(android_compatibility_layer_install_request_real_test PRIVATE _GNU_SOURCE)
target_link_libraries(android_compatibility_layer_install_request_real_test PRIVATE Qt5::Core m pthread dl)

add_executable(android_compatibility_layer_install_request_integration_test EXCLUDE_FROM_ALL
    aurora/tests/install_request_integration_test.cpp
    aurora/install_request_channel.cpp aurora/install_request_channel.h
    aurora/install_request_host.cpp aurora/install_request_host.h
    aurora/install_request_candidate.cpp aurora/install_request_prepare.cpp aurora/install_request_prepare.h
    aurora/install_request_snapshot.cpp aurora/install_request_commit.cpp
    aurora/install_request_coordinator.cpp aurora/install_request_coordinator.h
    ${CORE_SOURCES} ${TEST_SOURCES} ${ZLIB_SOURCES})
target_include_directories(android_compatibility_layer_install_request_integration_test PRIVATE core/third_party/zlib)
target_compile_definitions(android_compatibility_layer_install_request_integration_test PRIVATE _GNU_SOURCE)
target_link_libraries(android_compatibility_layer_install_request_integration_test PRIVATE Qt5::Network m pthread dl)

foreach(target android_compatibility_layer_preview_text_test android_compatibility_layer_apk_store_test android_compatibility_layer_install_request_real_test android_compatibility_layer_install_request_integration_test)
    target_include_directories(${target} PRIVATE "${ANDROID_COMPATIBILITY_LAYER_SQLITE_DIR}")
    target_compile_definitions(${target} PRIVATE MG_HAVE_SQLITE=1)
endforeach()
endif()

target_include_directories(acl_runtime_objects PRIVATE "${ANDROID_COMPATIBILITY_LAYER_SQLITE_DIR}")
target_compile_definitions(acl_runtime_objects PRIVATE MG_HAVE_SQLITE=1)

install(TARGETS ${APP_ID} RUNTIME DESTINATION bin)
# This ELF is read only to build standalone RPMs; workers self-spawn within
# Sailjail's private-bin instead of executing another binary.
install(FILES "${ACL_RUNTIME_PACKAGE_FILE}" DESTINATION share/${APP_ID}
    RENAME "${APP_ID}.runtime"
    PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
install(FILES "${ACL_WEBVIEW_RUNTIME_PACKAGE_FILE}" DESTINATION share/${APP_ID}
    RENAME "${APP_ID}.webview-runtime"
    PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
install(TARGETS acl-webview-bridge LIBRARY DESTINATION "${ACL_RUNTIME_LIBRARY_INSTALL_DIR}"
    PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
install(FILES "${ACL_RUNTIME_LIBRARY_PACKAGE_FILE}" DESTINATION "${ACL_RUNTIME_LIBRARY_INSTALL_DIR}"
    RENAME "libacl-runtime-abi${ACL_NATIVE_RUNTIME_ABI}.so"
    PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/native-runtime-abi" "${ACL_NATIVE_RUNTIME_ABI}\n")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/native-runtime-abi"
    DESTINATION "${ACL_RUNTIME_LIBRARY_INSTALL_DIR}" RENAME .native-abi)
set(ANDROID_ROOT "" CACHE PATH "Override the ABI-matched Android runtime to install")
if(ANDROID_ROOT STREQUAL "")
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(armv7.*|arm)$")
        set(ANDROID_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/build/android9/root")
    else()
        set(ANDROID_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/aurora/android-runtime")
    endif()
endif()
message(STATUS "Android runtime: ${ANDROID_ROOT}")
foreach(file framework/megler-libcore.dex framework/core-oj.dex framework/core-libart.dex
             framework/conscrypt.dex framework/okhttp.dex framework/bouncycastle.dex framework/apache-xml.dex
             framework/megler-framework.dex framework/megler-framework-classes2.dex
             lib/libcrypto.so lib/libssl.so lib/libexpat.so
             lib/libjavacore.so lib/libjavacrypto.so lib/libopenjdk.so lib/libnativehelper.so
             lib/libicuuc.so lib/libicui18n.so usr/icu/icudt60l.dat
             framework/framework-res.apk)
    if(NOT EXISTS "${ANDROID_ROOT}/${file}")
        message(FATAL_ERROR "Android runtime is incomplete: ${ANDROID_ROOT}/${file}. See tools/aurora/README.md.")
    endif()
endforeach()
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|armv7.*|arm)$")
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
        set(ANDROID_RUNTIME_ARCH aarch64)
    else()
        set(ANDROID_RUNTIME_ARCH armv7hl)
    endif()
    configure_file(tools/aurora/check_runtime.cmake.in
        "${CMAKE_CURRENT_BINARY_DIR}/check_android_runtime.cmake" @ONLY)
    include("${CMAKE_CURRENT_BINARY_DIR}/check_android_runtime.cmake")
    install(SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/check_android_runtime.cmake")
endif()
set(SHARED_ANDROID_RUNTIME share/common/ru.androidcompatibilitylayer/appmanager/android-runtime)
set(SHARED_FFMPEG8 share/common/ru.androidcompatibilitylayer/appmanager/ffmpeg8)
set(ACL_FRAMEWORK_RES "${CMAKE_CURRENT_BINARY_DIR}/framework-res-acl.apk")
set(ACL_ICON_MAPPINGS "${CMAKE_CURRENT_SOURCE_DIR}/core/framework-overlay/android/content/res/AuroraThemeIcons.java")
set(ACL_ICON_NAMES "${CMAKE_CURRENT_SOURCE_DIR}/core/framework-overlay/megler/SystemThemeIcons.java")
add_custom_command(OUTPUT "${ACL_FRAMEWORK_RES}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/aurora/replace_framework_icons.py"
            "${ANDROID_ROOT}/framework/framework-res.apk" "${ACL_FRAMEWORK_RES}" "${ACL_ICON_MAPPINGS}" "${ACL_ICON_NAMES}"
    DEPENDS "${ANDROID_ROOT}/framework/framework-res.apk" "${ACL_ICON_MAPPINGS}" "${ACL_ICON_NAMES}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/aurora/replace_framework_icons.py"
    VERBATIM)
add_custom_target(acl-framework-res ALL DEPENDS "${ACL_FRAMEWORK_RES}")
add_dependencies(${APP_ID} acl-framework-res)
install(DIRECTORY "${FFMPEG8_OUTPUT}/lib/" DESTINATION "${SHARED_FFMPEG8}"
    FILES_MATCHING PATTERN "libavformat-acl.so*" PATTERN "libavcodec-acl.so*" PATTERN "libavutil-acl.so*"
    PATTERN "pkgconfig" EXCLUDE)
install(FILES "${FFMPEG8_OUTPUT}/COPYING.LGPLv2.1"
              "${CMAKE_CURRENT_SOURCE_DIR}/aurora/third_party/ffmpeg/SOURCE-INFO.txt"
    DESTINATION "${SHARED_FFMPEG8}")
# Android's own Chromium WebView is not shipped: every app uses the native Aurora WebView (aurora/README.md).
install(DIRECTORY "${ANDROID_ROOT}/" DESTINATION "${SHARED_ANDROID_RUNTIME}"
    FILE_PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ
    PATTERN "fixtures" EXCLUDE
    PATTERN "fonts" EXCLUDE
    PATTERN "webview" EXCLUDE
    PATTERN "platform-framework*.dex" EXCLUDE
    PATTERN "framework-res.apk" EXCLUDE
    PATTERN "webview.apk" EXCLUDE
    PATTERN "libwebviewchromium_plat_support.so" EXCLUDE
    PATTERN ".standalone-abi" EXCLUDE)
install(CODE "
    execute_process(
        COMMAND \"${Python3_EXECUTABLE}\" -c
            \"import os, sys; p = sys.argv[1]; os.path.isdir(p) and not os.listdir(p) and os.rmdir(p)\"
            \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${SHARED_ANDROID_RUNTIME}/app\"
        RESULT_VARIABLE empty_app_result)
    if(NOT empty_app_result EQUAL 0)
        message(FATAL_ERROR \"Unable to remove the empty Android app directory: \${empty_app_result}\")
    endif()
")
install(CODE "
    execute_process(
        COMMAND \"${Python3_EXECUTABLE}\" \"${CMAKE_CURRENT_SOURCE_DIR}/tools/aurora/install_system_fonts.py\"
            \"${ANDROID_ROOT}/fonts\" \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${SHARED_ANDROID_RUNTIME}/fonts\"
        RESULT_VARIABLE font_install_result)
    if(NOT font_install_result EQUAL 0)
        message(FATAL_ERROR \"Unable to install system font links: \${font_install_result}\")
    endif()
")
install(FILES "${ACL_FRAMEWORK_RES}" DESTINATION "${SHARED_ANDROID_RUNTIME}/framework" RENAME framework-res.apk)
install(FILES aurora/standalone-runtime-abi DESTINATION "${SHARED_ANDROID_RUNTIME}"
    RENAME .standalone-abi)
install(DIRECTORY qml DESTINATION share/${APP_ID})
install(FILES ${ANDROID_COMPATIBILITY_LAYER_TRANSLATIONS} DESTINATION share/${APP_ID}/qml)
install(DIRECTORY qml DESTINATION share/common/ru.androidcompatibilitylayer/appmanager)
install(FILES ${ANDROID_COMPATIBILITY_LAYER_TRANSLATIONS}
    DESTINATION share/common/ru.androidcompatibilitylayer/appmanager/qml)
install(FILES "${NATIVE_STORE_HELPER_APK}" DESTINATION share/${APP_ID})
install(FILES tools/native-store-helper/LICENSE.gplayapi DESTINATION share/${APP_ID})
install(FILES ${APP_ID}.desktop DESTINATION share/applications)
foreach(size 86 108 128 172)
    install(FILES aurora/icons/${size}.png DESTINATION share/icons/hicolor/${size}x${size}/apps
        RENAME ${APP_ID}.png)
endforeach()

add_custom_target(project_files SOURCES
    ${APP_ID}.desktop
    rpm/${APP_ID}.spec
    qml/AndroidCompatibilityLayer.qml
    qml/PlayStorePage.qml
    qml/SplitActionBar.qml
    qml/Preview.qml
    qml/AuroraOrientation.js
    qml/BackFallbackGlass.qml
    qml/BackBlurFade.qml
    qml/OrientationFrameCover.qml
    qml/StandaloneSplash.qml
    tools/native-store-helper/settings.gradle.kts
    tools/native-store-helper/build.gradle.kts
    tools/native-store-helper/app/build.gradle.kts
    tools/native-store-helper/app/src/main/AndroidManifest.xml
    tools/native-store-helper/app/src/main/java/ru/androidcompatibilitylayer/storehelper/StoreHelperActivity.kt
    tools/native-store-helper/README.md
    tools/native-store-helper/LICENSE.gplayapi
    tools/aurora/build_native_store_helper.cmake
    qml/NativeSceneLayer.qml
    qml/NativeSceneComposition.qml
    qml/NativeSceneControlClip.qml
    qml/AndroidWebViewHost.qml
    qml/NativeSceneWebView.qml
    aurora/preview_scene_transform.cpp
    aurora/preview_scene_transform.h
    aurora/preview_scene_command_model.cpp
    aurora/preview_scene_command_model.h
    aurora/preview_scene_image_item.cpp
    aurora/preview_scene_image_item.h
    aurora/preview_scene_path_item.cpp
    aurora/preview_scene_path_item.h
    aurora/preview_scene_egl_texture.h
    aurora/tests/preview_scene_image_qml_test.cpp
    aurora/tests/preview_scene_image_qml_test.qml
    aurora/icons/86.png
    aurora/icons/108.png
    aurora/icons/128.png
    aurora/icons/172.png
)
file(WRITE "${CMAKE_BINARY_DIR}/QtCreatorDeployment.txt"
    "${CMAKE_INSTALL_PREFIX}\n${CMAKE_BINARY_DIR}/${APP_ID}:bin\n${CMAKE_BINARY_DIR}/${APP_ID}.runtime:share/${APP_ID}\n")
