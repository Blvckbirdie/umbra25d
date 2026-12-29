# Umbra25D Android arm64-v8a CMake toolchain wrapper (requires Android NDK)
if(NOT DEFINED ENV{ANDROID_NDK_HOME})
  message(FATAL_ERROR "ANDROID_NDK_HOME must point to an Android NDK installation.")
endif()

set(ANDROID_ABI "arm64-v8a")
set(ANDROID_PLATFORM "android-28")
set(ANDROID_STL "c++_shared")
include("$ENV{ANDROID_NDK_HOME}/build/cmake/android.toolchain.cmake")

set(UMBRA_ENABLE_GLFW OFF CACHE BOOL "" FORCE)
set(UMBRA_ENABLE_ALSA OFF CACHE BOOL "" FORCE)
set(UMBRA_ENABLE_VULKAN ON CACHE BOOL "" FORCE)
set(UMBRA_WITH_EDITOR OFF CACHE BOOL "" FORCE)
