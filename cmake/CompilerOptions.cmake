include_guard(GLOBAL)

include(CheckIPOSupported)

# Enforce C++23 strictly without compiler extensions
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(UMBRA_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

# Optional compiler launcher auto-detection for faster incremental rebuilds
if(NOT CMAKE_CXX_COMPILER_LAUNCHER AND NOT MSVC)
  find_program(UMBRA_CCACHE_PROGRAM NAMES sccache ccache)
  if(UMBRA_CCACHE_PROGRAM)
    set(CMAKE_CXX_COMPILER_LAUNCHER "${UMBRA_CCACHE_PROGRAM}" CACHE STRING "Compiler launcher" FORCE)
    message(STATUS "Umbra25D: Using compiler launcher: ${UMBRA_CCACHE_PROGRAM}")
  endif()
endif()

# Enable LTO/IPO automatically in Release builds when supported by the toolchain
check_ipo_supported(RESULT UMBRA_IPO_SUPPORTED OUTPUT UMBRA_IPO_ERROR LANGUAGES CXX)
if(UMBRA_IPO_SUPPORTED)
  set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
else()
  message(STATUS "Umbra25D: IPO/LTO not supported by toolchain (${UMBRA_IPO_ERROR})")
endif()

add_library(umbra_compiler_options INTERFACE)
target_compile_features(umbra_compiler_options INTERFACE cxx_std_23)

# Platform macros
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_compile_definitions(umbra_compiler_options INTERFACE UMBRA_PLATFORM_LINUX=1)
elseif(WIN32)
  target_compile_definitions(umbra_compiler_options INTERFACE
    UMBRA_PLATFORM_WINDOWS=1
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    _CRT_SECURE_NO_WARNINGS
  )
elseif(APPLE)
  target_compile_definitions(umbra_compiler_options INTERFACE UMBRA_PLATFORM_MACOS=1)
endif()

# Compiler warnings and per-configuration optimization flags
if(MSVC)
  target_compile_options(umbra_compiler_options INTERFACE
    /W4
    /permissive-
    /Zc:__cplusplus
    /EHsc
    /bigobj
    /utf-8
    /wd4324
    $<$<BOOL:${UMBRA_WARNINGS_AS_ERRORS}>:/WX>
    $<$<CONFIG:Debug>:/Od /Zi>
    $<$<CONFIG:RelWithDebInfo>:/O2 /Zi>
    $<$<CONFIG:Release>:/O2>
  )
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(umbra_compiler_options INTERFACE
    -Wall
    -Wextra
    -Wpedantic
    -Wshadow
    -Wconversion
    -Wnon-virtual-dtor
    $<$<BOOL:${UMBRA_WARNINGS_AS_ERRORS}>:-Werror>
    $<$<CONFIG:Debug>:-O0 -g3>
    $<$<CONFIG:RelWithDebInfo>:-O2 -g -fno-omit-frame-pointer>
    $<$<CONFIG:Release>:-O3>
  )
endif()

target_compile_definitions(umbra_compiler_options INTERFACE
  $<$<CONFIG:Debug>:UMBRA_DEBUG=1>
  $<$<CONFIG:RelWithDebInfo>:NDEBUG>
  $<$<CONFIG:Release>:NDEBUG>
)
