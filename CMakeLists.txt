cmake_minimum_required(VERSION 3.29)

project(valis2_recomp
    VERSION 1.2.1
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

# The picture at the top of the start menu (a PNG, with transparency), copied beside the
# executables as artwork/title.png; without it the menu shows the game's name.
set(V2_MENU_PICTURE "${PROJECT_SOURCE_DIR}/artwork/title.png"
    CACHE FILEPATH "Picture shown at the top of the start menu (PNG)")
set(V2_ARTWORK_FILE "")
if(EXISTS "${V2_MENU_PICTURE}")
    set(V2_ARTWORK_FILE "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/artwork/title.png")
    add_custom_command(
        OUTPUT "${V2_ARTWORK_FILE}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/artwork"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${V2_MENU_PICTURE}" "${V2_ARTWORK_FILE}"
        DEPENDS "${V2_MENU_PICTURE}"
        COMMENT "Copying the start menu's picture"
        VERBATIM)
    add_custom_target(valis2_artwork ALL DEPENDS "${V2_ARTWORK_FILE}")
    message(STATUS "Start menu picture: ${V2_MENU_PICTURE}")
else()
    message(STATUS "Start menu picture: none (${V2_MENU_PICTURE} not found), the game's name")
endif()

# The folder ready to play, made locally from one's own disk images (cmake --build --preset
# release --target valis2_package): it holds the disk images and the code translated from them.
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
            "-DV2_ARTWORK_FILE=${V2_ARTWORK_FILE}"
            "-DV2_SDL3_DIR=${V2_SDL3_DIR}"
            "-DV2_YMFM_DIR=${V2_YMFM_DIR}"
            "-DV2_TRANSLATION_PATCH=${V2_TRANSLATION_PATCH}"
            "-DV2_README=${PROJECT_SOURCE_DIR}/cmake/package_readme.txt"
            "-DV2_LAUNCHER_FILE=${PROJECT_SOURCE_DIR}/recomplauncher.json"
            "-DV2_VERSION=${PROJECT_VERSION}"
            -P "${PROJECT_SOURCE_DIR}/cmake/package.cmake"
    DEPENDS valis2
    COMMENT "Making the folder ready to play"
    VERBATIM)
if(TARGET valis2_languages)
    add_dependencies(valis2_package valis2_languages)
endif()
if(TARGET valis2_extra_languages)
    add_dependencies(valis2_package valis2_extra_languages)
endif()
if(TARGET valis2_artwork)
    add_dependencies(valis2_package valis2_artwork)
endif()

# The release archive (cmake --build --preset release --target valis2_release): the folder ready
# to play without the disk images, Valis2-<platform>-<version>.zip in the build directory.
if(WIN32)
    set(V2_RELEASE_OS "windows")
elseif(APPLE)
    set(V2_RELEASE_OS "mac")
else()
    set(V2_RELEASE_OS "linux")
endif()
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" V2_RELEASE_ARCH)
if(V2_RELEASE_ARCH MATCHES "^(amd64|x86_64|x64)$")
    set(V2_RELEASE_ARCH "x64")
elseif(V2_RELEASE_ARCH MATCHES "^(arm64|aarch64)$")
    set(V2_RELEASE_ARCH "arm64")
endif()
set(V2_RELEASE_ZIP
    "${PROJECT_BINARY_DIR}/Valis2-${V2_RELEASE_OS}-${V2_RELEASE_ARCH}-${PROJECT_VERSION}.zip")
add_custom_target(valis2_release
    COMMAND "${CMAKE_COMMAND}"
            "-DV2_PACKAGE_DIR=${V2_PACKAGE_DIR}"
            "-DV2_STAGE_DIR=${PROJECT_BINARY_DIR}/release_stage"
            "-DV2_ZIP=${V2_RELEASE_ZIP}"
            -P "${PROJECT_SOURCE_DIR}/cmake/release.cmake"
    COMMENT "Making the release archive"
    VERBATIM)
add_dependencies(valis2_release valis2_package)

if(V2_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
