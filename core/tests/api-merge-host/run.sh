#!/bin/sh
set -eu
cd "$(dirname "$0")"
dir="$(mktemp -d)"
trap 'rm -f "$dir/network-test" "$dir/memory-test" "$dir/fault-test" "$dir/suspend-test" "$dir/posix-suspend-test" "$dir/code-views-test" "$dir/input-test" "$dir/nfc-test" "$dir/pthread-keys-test" "$dir/stack-census-test" "$dir/media-frames-test" "$dir/unity-gamepad-test" "$dir/apk-manifest-test" "$dir/flag-cache-test" "$dir/webview-surface-test" "$dir/gfx-layers-test" "$dir/audio-mix-test" "$dir/file-lock-ofd-test" "$dir/file-lock-process-test" "$dir/fd-tags-test"; rmdir "$dir"' EXIT HUP INT TERM
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    posix_suspend_test.c ../../src/host/mg_host_posix.c \
    -Wl,--gc-sections -pthread -lm -o "$dir/posix-suspend-test"
"$dir/posix-suspend-test"
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    code_views_test.c ../../src/host/mg_host_posix.c ../../src/ld/mg_ld_text.c \
    -Wl,--gc-sections,--wrap=mprotect -pthread -lm -o "$dir/code-views-test"
"$dir/code-views-test" deny
"$dir/code-views-test"
for mode in ofd process; do
    flags=
    [ "$mode" != process ] || flags=-DMG_TEST_PROCESS_LOCKS
    cc -D_GNU_SOURCE $flags -std=gnu11 -ffunction-sections -fdata-sections \
        file_lock_test.c ../../src/host/mg_host_posix.c \
        -Wl,--gc-sections -pthread -lm -o "$dir/file-lock-$mode-test"
    "$dir/file-lock-$mode-test"
done
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    fd_tags_test.c -Wl,--gc-sections -pthread -lm -o "$dir/fd-tags-test"
"$dir/fd-tags-test"
echo "File descriptor tag checks passed"
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    audio_mix_test.c -Wl,--gc-sections -lm -o "$dir/audio-mix-test"
"$dir/audio-mix-test"
echo "Audio buffer and limiter checks passed"
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections -I../../third_party/zlib \
    gfx_layers_test.c -Wl,--gc-sections -lm -o "$dir/gfx-layers-test"
"$dir/gfx-layers-test"
echo "Nested graphics layer cleanup passed"
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    pthread_keys_test.c -Wl,--gc-sections -pthread -lm -o "$dir/pthread-keys-test"
"$dir/pthread-keys-test"
echo "pthread key checks passed"
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    stack_census_test.c -Wl,--gc-sections -pthread -lm -o "$dir/stack-census-test"
"$dir/stack-census-test"
echo "Stack census checks passed"
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    media_frames_test.c -Wl,--gc-sections -pthread -lm -o "$dir/media-frames-test"
"$dir/media-frames-test"
echo "Media frame counting checks passed"
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    unity_gamepad_test.c -Wl,--gc-sections -pthread -lm -o "$dir/unity-gamepad-test"
"$dir/unity-gamepad-test"
echo "Unity gamepad routing checks passed"
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    apk_manifest_test.c -Wl,--gc-sections -pthread -lm -o "$dir/apk-manifest-test"
"$dir/apk-manifest-test"
echo "APK manifest and split checks passed"
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    flag_cache_test.c -Wl,--gc-sections -pthread -lm -o "$dir/flag-cache-test"
"$dir/flag-cache-test"
echo "Flag cache checks passed"
for mode in mobile xbox; do
    flags=
    [ "$mode" != xbox ] || flags=-DMG_TEST_XBOX_GRAPHICS
    cc -D_GNU_SOURCE $flags -std=gnu11 -ffunction-sections -fdata-sections \
        webview_surface_test.c -Wl,--gc-sections -pthread -lm -o "$dir/webview-surface-test"
    "$dir/webview-surface-test"
done
echo "WebView surface cleanup checks passed"
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    network_test.c ../../src/mg_api.c ../../src/run/mg_run.c \
    -Wl,--gc-sections -pthread -lm -o "$dir/network-test"
"$dir/network-test"
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    memory_test.c -Wl,--gc-sections -pthread -lm -o "$dir/memory-test"
"$dir/memory-test"
"$dir/memory-test" 2048
"$dir/memory-test" 0
"$dir/memory-test" 65537
echo "Memory API checks passed"
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    fault_test.c -Wl,--gc-sections -pthread -lm -o "$dir/fault-test"
"$dir/fault-test"
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    suspend_test.c ../../src/mg_api.c -Wl,--gc-sections -pthread -lm -o "$dir/suspend-test"
"$dir/suspend-test"
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    input_test.c ../../src/mg_api.c -Wl,--gc-sections -pthread -lm -o "$dir/input-test"
"$dir/input-test"
cc -D_GNU_SOURCE -std=gnu11 -ffunction-sections -fdata-sections \
    nfc_test.c ../../src/run/mg_nfc.c -Wl,--gc-sections -pthread -lm -o "$dir/nfc-test"
"$dir/nfc-test"
