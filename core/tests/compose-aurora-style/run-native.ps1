$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$parent = Split-Path -Parent $root
$mount = $parent + ':/workspace'
$work = '/workspace/megler-w10m/core/tests/compose-aurora-style'
$build = '/tmp/compose-aurora-style-native-build'
docker run --rm -v $mount -w $work aurora-build-tools:5.2.1.200 sh -c "cmake -S . -B $build && cmake --build $build --target compose_aurora_layer_pixels_test -j2 && $build/compose_aurora_layer_pixels_test"
if ($LASTEXITCODE -ne 0) { throw 'Compose graphics-layer pixel tests failed.' }
