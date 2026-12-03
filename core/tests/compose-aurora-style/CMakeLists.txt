cmake_minimum_required(VERSION 3.12)
project(ComposeAuroraLayerPixels LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
file(GLOB_RECURSE CORE_SOURCES CONFIGURE_DEPENDS "${ROOT}/core/src/*.c")
list(FILTER CORE_SOURCES EXCLUDE REGEX "/mg_diag\\.c$")
file(GLOB ZLIB_SOURCES "${ROOT}/core/third_party/zlib/*.c")
list(FILTER ZLIB_SOURCES EXCLUDE REGEX "/gz[^/]*\\.c$")

add_executable(compose_aurora_layer_pixels_test
    RenderNodeLayerPixelsTest.c
    "${ROOT}/core/tests/mg_gfx_standin.c"
    ${CORE_SOURCES}
    ${ZLIB_SOURCES}
)
target_include_directories(compose_aurora_layer_pixels_test PRIVATE "${ROOT}/core/third_party/zlib")
target_compile_definitions(compose_aurora_layer_pixels_test PRIVATE _GNU_SOURCE)
target_link_libraries(compose_aurora_layer_pixels_test PRIVATE m pthread dl)
