# -----------------------------------------------------------------------------
# The engine without SDL (CANNONBALL_PORT) and its tests, for the PC and, with
# -DCMAKE_TOOLCHAIN_FILE="$PWD/tests/cmake/ppc-linux-qemu.cmake", for big-endian
# PowerPC under qemu: the Xbox 360's byte order (platform/xbox360/README.md).
#
#   cmake -S tests -B build/le -G Ninja && cmake --build build/le && ctest --test-dir build/le
#
#   test_endian_parity   ROM-free: video, sound chips, sound driver, ROM reads; the same hash on both byte orders
#   test_ptree           config.xml and the hiscore files through frontend/ptree.hpp
#   cbrun                the whole game, headless, with your ROM set (roms/), frame and sound hashes
# -----------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.16)
project(cannonball_tests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
# Rounding the same on every host: no fused multiply-add (PowerPC GCC contracts by default).
add_compile_options(-ffp-contract=off -fno-fast-math)
option(CANNONBALL_SANITIZE "Address and undefined-behaviour sanitizers (PC only)" OFF)
if(CANNONBALL_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

get_filename_component(CANNONBALL_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(main_cpp_base "${CANNONBALL_ROOT}/src/main")
include("${CANNONBALL_ROOT}/cmake/sources.cmake")

add_library(cannonball_engine STATIC ${src_engine_all}
    "${main_cpp_base}/port/input.cpp"
    "${main_cpp_base}/port/audio.cpp"
    "${main_cpp_base}/port/render.cpp")
target_include_directories(cannonball_engine PUBLIC "${main_cpp_base}")
target_compile_definitions(cannonball_engine PUBLIC CANNONBALL_PORT CANNONBALL_NO_KEYBOARD)
target_compile_options(cannonball_engine PRIVATE -w)

# An object library: always linked whole, as the engine calls into it
add_library(cannonball_null OBJECT port_null.cpp)
target_link_libraries(cannonball_null PUBLIC cannonball_engine)

add_executable(test_endian_parity test_endian_parity.cpp)
target_link_libraries(test_endian_parity PRIVATE cannonball_null)

add_executable(test_ptree test_ptree.cpp)
target_include_directories(test_ptree PRIVATE "${main_cpp_base}")
target_compile_definitions(test_ptree PRIVATE CANNONBALL_RES="${CANNONBALL_ROOT}/res")

add_executable(cbrun cbrun.cpp "${main_cpp_base}/port/engine.cpp")
target_link_libraries(cbrun PRIVATE cannonball_null)

enable_testing()
add_test(NAME endian_parity COMMAND test_endian_parity)
add_test(NAME ptree COMMAND test_ptree WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

# The Xbox 360 frontend's console-free parts
add_executable(test_xbox360_frontend test_xbox360_frontend.cpp)
target_include_directories(test_xbox360_frontend PRIVATE "${CANNONBALL_ROOT}/platform/xbox360")
target_link_libraries(test_xbox360_frontend PRIVATE cannonball_null)
add_test(NAME xbox360_frontend COMMAND test_xbox360_frontend)

# The Car Select enhancement against a synthetic ROM
add_executable(test_carselect test_carselect.cpp)
target_link_libraries(test_carselect PRIVATE cannonball_null)
add_test(NAME carselect COMMAND test_carselect)

# Car Select's centring on synthetic sprites, drawn by the real sprite renderer
add_executable(test_carselect_fit test_carselect_fit.cpp)
target_link_libraries(test_carselect_fit PRIVATE cannonball_null)
add_test(NAME carselect_fit COMMAND test_carselect_fit)

# Car Select's crash sequences for the vehicles (tumble, spin, wobble, upside-down drawing)
add_executable(test_carselect_crash test_carselect_crash.cpp)
target_link_libraries(test_carselect_crash PRIVATE cannonball_null)
add_test(NAME carselect_crash COMMAND test_carselect_crash)

# The 2 player mode: each player's game kept apart, the split picture, the score table, the winner, the 1P/2P choice
add_executable(test_twoplayer test_twoplayer.cpp)
target_link_libraries(test_twoplayer PRIVATE cannonball_null)
add_test(NAME twoplayer COMMAND test_twoplayer)

# The GPU renderer against the software renderer, on OpenGL (Mesa's llvmpipe will do), with the Xbox 360's shaders
find_library(CANNONBALL_GL_LIB NAMES GL OpenGL)
find_library(CANNONBALL_EGL_LIB NAMES EGL)
find_path(CANNONBALL_EGL_INCLUDE EGL/egl.h)
if(CANNONBALL_GL_LIB AND CANNONBALL_EGL_LIB AND CANNONBALL_EGL_INCLUDE)
    add_executable(test_gpu_parity test_gpu_parity.cpp gpu_gl.cpp)
    target_include_directories(test_gpu_parity PRIVATE "${CANNONBALL_EGL_INCLUDE}")
    target_link_libraries(test_gpu_parity PRIVATE cannonball_null "${CANNONBALL_GL_LIB}" "${CANNONBALL_EGL_LIB}")
    target_compile_definitions(test_gpu_parity PRIVATE
        CANNONBALL_SHADERS="${CANNONBALL_ROOT}/platform/xbox360/shaders")
    add_test(NAME gpu_parity COMMAND test_gpu_parity 6)
    set_tests_properties(gpu_parity PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1")
else()
    message(STATUS "No OpenGL/EGL: test_gpu_parity not built")
endif()
