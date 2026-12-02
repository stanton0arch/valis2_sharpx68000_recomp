cmake_minimum_required(VERSION 3.29)

project(valis2_recomp
    VERSION 0.34.0
    DESCRIPTION "Native recompilation of Valis II for the Sharp X68000"
    LANGUAGES C CXX)

if(PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
    message(FATAL_ERROR "In-source builds are not supported. Use a preset: cmake --preset release")
endif()

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
# C++ only for the third-party YM2151 core and its C interface.
set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Static C runtime with MSVC-compatible toolchains: the executable then only
# needs SDL3.dll next to it.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")

option(V2_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(V2_BUILD_TESTS "Build the unit tests (run them with ctest)" ON)
option(V2_NATIVE "Translate the game's programs into C when the disk images are present" ON)
set(V2_ROM_DIR "${PROJECT_SOURCE_DIR}/rom"
    CACHE PATH "Disk images the native code is translated from (never distributed)")
set(V2_NATIVE_TRACES ""
    CACHE STRING "Execution traces of valis2 adding code the analysis did not reach (list)")

set(V2_SDL3_DIR "${PROJECT_SOURCE_DIR}/third_party/SDL3-3.4.20"
    CACHE PATH "Location of a prebuilt SDL3 development package")
find_package(SDL3 3.2 REQUIRED CONFIG HINTS "${V2_SDL3_DIR}")
message(STATUS "SDL3 package: ${SDL3_DIR}")

set(V2_YMFM_DIR "${PROJECT_SOURCE_DIR}/third_party/ymfm"
    CACHE PATH "Location of the ymfm sources (YM2151 synthesis)")
if(NOT EXISTS "${V2_YMFM_DIR}/src/ymfm_opm.cpp")
    message(FATAL_ERROR "ymfm not found in ${V2_YMFM_DIR}: see third_party/README.md")
endif()
message(STATUS "ymfm sources: ${V2_YMFM_DIR}")

# Compiler settings shared by every target of the project.
add_library(v2_options INTERFACE)
if(CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    target_compile_options(v2_options INTERFACE /W4 $<$<BOOL:${V2_WARNINGS_AS_ERRORS}>:/WX>)
else()
    target_compile_options(v2_options INTERFACE
        -Wall -Wextra -Wpedantic -Wshadow
        $<$<COMPILE_LANGUAGE:C>:-Wstrict-prototypes -Wmissing-prototypes>
        $<$<BOOL:${V2_WARNINGS_AS_ERRORS}>:-Werror>)
endif()
if(WIN32)
    # The portable C library functions are used on purpose; silence the
    # Microsoft C runtime deprecation warnings that recommend *_s variants.
    target_compile_definitions(v2_options INTERFACE _CRT_SECURE_NO_WARNINGS)
endif()

add_subdirectory(src)
add_subdirectory(tools)

# The folder ready to play, made locally from one's own disk images (cmake --build --preset
# release --target valis2_package): never distributed, it holds the game's data and the code
# translated from it.
set(V2_FONT_DIR "${PROJECT_SOURCE_DIR}/third_party/bdf"
    CACHE PATH "BDF fonts copied into the folder ready to play")
set(V2_PACKAGE_DIR "${PROJECT_BINARY_DIR}/package/Valis2")
add_custom_target(valis2_package
    COMMAND "${CMAKE_COMMAND}"
            "-DV2_PACKAGE_DIR=${V2_PACKAGE_DIR}"
            "-DV2_EXE=$<TARGET_FILE:valis2>"
            "-DV2_ROM_DIR=${V2_ROM_DIR}"
            "-DV2_FONT_DIR=${V2_FONT_DIR}"
            "-DV2_LANG_DIR=${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/lang"
            "-DV2_SDL3_DIR=${V2_SDL3_DIR}"
            "-DV2_YMFM_DIR=${V2_YMFM_DIR}"
            "-DV2_TRANSLATION_PATCH=${V2_TRANSLATION_PATCH}"
            "-DV2_README=${PROJECT_SOURCE_DIR}/cmake/package_readme.txt"
            "-DV2_VERSION=${PROJECT_VERSION}"
            -P "${PROJECT_SOURCE_DIR}/cmake/package.cmake"
    DEPENDS valis2
    COMMENT "Making the folder ready to play"
    VERBATIM)
if(TARGET valis2_languages)
    add_dependencies(valis2_package valis2_languages)
endif()

if(V2_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
