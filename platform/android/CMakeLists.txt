cmake_minimum_required(VERSION 3.28)
project(Umbra25D_Android LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Android NDK NativeActivity entry point: ANativeWindow + Vulkan 1.3 + AAudio + PlatformRuntime.
add_library(umbra_blood_song_android SHARED
  AndroidBridge.cpp
  "${CMAKE_CURRENT_SOURCE_DIR}/../../src/platform/PlatformTarget.cpp"
)
target_include_directories(umbra_blood_song_android PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../include")
target_link_libraries(umbra_blood_song_android PRIVATE android log vulkan aaudio)
