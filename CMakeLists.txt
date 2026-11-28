cmake_minimum_required(VERSION 3.29)

project(valis2_recomp
    VERSION 0.7.0
    DESCRIPTION "Native recompilation of Valis II for the Sharp X68000"
    LANGUAGES C)

if(PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
    message(FATAL_ERROR "In-source builds are not supported. Use a preset: cmake --preset release")
endif()

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Static C runtime with MSVC-compatible toolchains: the executable then only
# needs SDL3.dll next to it.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")

option(V2_CONSOLE "Build the Windows executable as a console program (log visible live)" ON)
option(V2_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(V2_BUILD_TESTS "Build the unit tests (run them with ctest)" ON)

set(V2_SDL3_DIR "${PROJECT_SOURCE_DIR}/third_party/SDL3-3.4.20"
    CACHE PATH "Location of a prebuilt SDL3 development package")
find_package(SDL3 3.2 REQUIRED CONFIG HINTS "${V2_SDL3_DIR}")
message(STATUS "SDL3 package: ${SDL3_DIR}")

# Compiler settings shared by every target of the project.
add_library(v2_options INTERFACE)
if(CMAKE_C_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    target_compile_options(v2_options INTERFACE /W4 $<$<BOOL:${V2_WARNINGS_AS_ERRORS}>:/WX>)
else()
    target_compile_options(v2_options INTERFACE
        -Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes -Wmissing-prototypes
        $<$<BOOL:${V2_WARNINGS_AS_ERRORS}>:-Werror>)
endif()
if(WIN32)
    # The portable C library functions are used on purpose; silence the
    # Microsoft C runtime deprecation warnings that recommend *_s variants.
    target_compile_definitions(v2_options INTERFACE _CRT_SECURE_NO_WARNINGS)
endif()

add_subdirectory(src)
add_subdirectory(tools)

if(V2_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
