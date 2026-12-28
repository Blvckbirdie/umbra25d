# Umbra25D WebAssembly / Emscripten toolchain scaffold (requires emsdk)
if(NOT DEFINED ENV{EMSDK})
  message(FATAL_ERROR "EMSDK must point to an Emscripten SDK installation.")
endif()

include("$ENV{EMSDK}/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake")

set(UMBRA_ENABLE_GLFW OFF CACHE BOOL "" FORCE)
set(UMBRA_ENABLE_ALSA OFF CACHE BOOL "" FORCE)
set(UMBRA_ENABLE_VULKAN OFF CACHE BOOL "" FORCE)
set(UMBRA_WITH_EDITOR OFF CACHE BOOL "" FORCE)
set(UMBRA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
