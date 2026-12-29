cmake_minimum_required(VERSION 3.28)
project(Umbra25D_Android LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Links the full Android NDK arm64-v8a build of Blood Song (blood_song_core + umbra_engine
# containing AndroidBridge.cpp, Vulkan 1.3 RHI, and AAudio backend) into a single NativeActivity .so.
set(UMBRA_ANDROID_BUILD_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../build/android-arm64" CACHE PATH
    "Directory containing libblood_song_core.a and libumbra_engine.a built for arm64-v8a")

if(NOT EXISTS "${UMBRA_ANDROID_BUILD_DIR}/libblood_song_core.a" OR
   NOT EXISTS "${UMBRA_ANDROID_BUILD_DIR}/libumbra_engine.a")
  message(FATAL_ERROR
    "Missing prebuilt Android static libraries in ${UMBRA_ANDROID_BUILD_DIR}. "
    "Run scripts/build_android_apk.sh to build them first.")
endif()

add_library(umbra_blood_song_android SHARED AndroidGameEntry.cpp)

target_include_directories(umbra_blood_song_android PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/../../include"
  "${CMAKE_CURRENT_SOURCE_DIR}/../../games/blood_song/include"
)

target_link_options(umbra_blood_song_android PRIVATE
  "-Wl,--start-group"
  "${UMBRA_ANDROID_BUILD_DIR}/libblood_song_core.a"
  "${UMBRA_ANDROID_BUILD_DIR}/libumbra_engine.a"
  "-Wl,--end-group"
  "-Wl,--undefined=ANativeActivity_onCreate"
  "-Wl,--undefined=umbra_android_create_vk_surface"
  "-Wl,--undefined=umbra_android_on_touch"
  "-Wl,--undefined=umbra_android_game_status"
)

target_link_libraries(umbra_blood_song_android PRIVATE
  android
  log
  vulkan
  aaudio
  dl
)
