cmake_minimum_required(VERSION 3.20)
# The Xbox 360 build: a cross-build with xsdk's toolchain (scripts/build_xbox360.py configures it). The engine
# (cmake/sources.cmake) without SDL (src/main/port/), and this folder's frontend. No ROM data goes into it: the
# player's own ROM files sit beside default.xex on the console.
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    set(CANNONBALL_XSDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../extern/xsdk" CACHE PATH "xsdk checkout")
    set(CMAKE_TOOLCHAIN_FILE "${CANNONBALL_XSDK_DIR}/cmake/xsdk.cmake" CACHE FILEPATH "xsdk toolchain")
endif()
project(cannonball_xbox360 LANGUAGES C CXX)
if(NOT XSDK)
    message(FATAL_ERROR "This directory needs xsdk's toolchain file (cmake/xsdk.cmake), not a desktop compiler: "
            "python3 scripts/build_xbox360.py")
endif()

get_filename_component(CANNONBALL_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
# The same arithmetic as the PC's build, which the big-endian tests compare against (no fused multiply-add).
add_compile_options(-ffp-contract=off -fno-fast-math -ffunction-sections -fdata-sections)

set(CANNONBALL_X360_VERSION "1.0.0.0" CACHE STRING "The .xex's version")
# A title ID of our own, so its Aurora entry and any XAM saves are apart (xsdk docs/GUIDE.md); 0x4342 is "CB".
set(CANNONBALL_X360_TITLE_ID 0x43420001)

set(main_cpp_base "${CANNONBALL_ROOT}/src/main")
include("${CANNONBALL_ROOT}/cmake/sources.cmake")

add_library(x360_engine STATIC ${src_engine_all}
    "${main_cpp_base}/port/input.cpp"
    "${main_cpp_base}/port/audio.cpp"
    "${main_cpp_base}/port/render.cpp"
    "${main_cpp_base}/port/engine.cpp")
target_include_directories(x360_engine PUBLIC "${main_cpp_base}")
target_compile_definitions(x360_engine PUBLIC CANNONBALL_PORT CANNONBALL_NO_KEYBOARD)
target_compile_options(x360_engine PRIVATE -w)

set(FRONTEND_SOURCES main.cpp video_xenos.c gpu_xenos.cpp)
# blit: the screen onto the display; gpu_*: the GPU renderer (gpu_xenos.cpp, src/main/gpu/gpu.hpp)
set(FRONTEND_SHADERS shaders/blit.vert shaders/blit.frag shaders/gpu_quad.vert shaders/gpu_start.frag
    shaders/gpu_tiles.frag shaders/gpu_text.frag shaders/gpu_road.frag shaders/gpu_sprite.frag shaders/gpu_view.frag
    shaders/gpu_rgb.frag)

# "default": the .xex the dashboard and Aurora start from a folder.
add_executable(default ${FRONTEND_SOURCES})
target_include_directories(default PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(default PRIVATE x360_engine)
target_compile_options(default PRIVATE -Wall -Wextra)
target_link_options(default PRIVATE -Wl,--gc-sections)
xsdk_add_shaders(default ${FRONTEND_SHADERS})
target_compile_definitions(default PRIVATE CANNONBALL_SHADERS_HEADER="default_shaders.h")
xsdk_add_xex(default TITLE_ID ${CANNONBALL_X360_TITLE_ID} NAME "Cannonball (OutRun)" VERSION ${CANNONBALL_X360_VERSION})
