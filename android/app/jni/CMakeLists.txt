# The Android app's native half: SDL 2, and the runtime as libmain.so. No generated code: the game runs from the
# ROM (runtime/direct.h).
cmake_minimum_required(VERSION 3.18)
project(dqix C)
get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)

set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
add_subdirectory("${ROOT}/android/SDL" SDL)

file(GLOB RT "${ROOT}/runtime/*.c")
list(FILTER RT EXCLUDE REGEX "/(stub_runtime|frontend_none|exe_main)\\.c$")
file(GLOB SLIRP "${ROOT}/third_party/libslirp/src/*.c" "${ROOT}/third_party/libslirp/glib/glib.c")
add_library(slirp STATIC ${SLIRP})
target_include_directories(slirp PUBLIC "${ROOT}/third_party/libslirp/src" "${ROOT}/third_party/libslirp/glib")
target_compile_definitions(slirp PUBLIC LIBSLIRP_STATIC_BUILD PRIVATE BUILDING_LIBSLIRP "G_LOG_DOMAIN=\"Slirp\"")

add_library(main SHARED ${RT})
target_compile_definitions(main PRIVATE DQIX_DIRECT DQIX_MOBILE)
target_include_directories(main PRIVATE "${ROOT}/runtime")
target_link_libraries(main PRIVATE SDL2 slirp m log android dl)
# as build.mk: every CPU computes exactly the same
foreach(t main slirp)
  target_compile_options(${t} PRIVATE -O2 -g -fsigned-char -ffp-contract=off -ftrivial-auto-var-init=zero -w)
endforeach()
set_source_files_properties("${ROOT}/runtime/interp.c" "${ROOT}/runtime/interp7.c" PROPERTIES COMPILE_OPTIONS "-O3;-fomit-frame-pointer")
