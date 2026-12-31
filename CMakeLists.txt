cmake_minimum_required(VERSION 3.28)

project(Umbra25D
  VERSION 1.1.1
  DESCRIPTION "High-performance 2.5D Game Engine in C++23"
  LANGUAGES CXX
)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

option(UMBRA_ENABLE_PROFILING "Enable built-in CPU/frame profiler" ON)
option(UMBRA_AUDIT_ALLOCS "Enable frame allocation auditing" OFF)
option(UMBRA_BUILD_TESTS "Build Umbra25D test suite" ON)
option(UMBRA_BUILD_BENCHMARKS "Build Umbra25D benchmarks" ON)
option(UMBRA_BUILD_SANDBOX "Build Umbra25D sandbox application" ON)
option(UMBRA_BUILD_BAKER "Build Umbra25D 3D-to-2.5D baker CLI" ON)
option(UMBRA_BUILD_GAME "Build Umbra25D playable game executable" ON)
option(UMBRA_WITH_EDITOR "Build isolated umbra_editor library and CLI" ON)
option(UMBRA_TARGET_ANDROID "Enable Android NDK bridge (ANativeWindow + Vulkan 1.3 + AAudio + touch)" OFF)
option(UMBRA_TARGET_IOS "Enable iOS bridge (MoltenVK/CAMetalLayer + CoreAudio + UIKit touch)" OFF)

include(CompilerOptions)
include(Sanitizers)
include(Backends)
include(ThirdPartyTools)
include(Shaders)

find_package(Threads REQUIRED)

# Core static library
add_library(umbra_engine STATIC
  src/jobs/JobSystem.cpp
  src/profiler/Profiler.cpp
  src/profiler/DebugTools.cpp
  src/physics/Physics2D.cpp
  src/physics/LevelMechanics.cpp
  src/physics/JoltBridge.cpp
  src/audio/Audio2D.cpp
  src/audio/AudioMixerGraph.cpp
  src/audio/WavLoader.cpp
  src/audio/AudioDevice.cpp
  src/audio/BgmStreamer.cpp
  src/platform/Window.cpp
  src/platform/PlatformTarget.cpp
  src/platform/PlatformContractHarness.cpp
  src/art/Art25D.cpp
  src/art/Flipbook.cpp
  src/art/Animation2D.cpp
  src/art/ProceduralAssets.cpp
  src/art/SkinnedAnimator.cpp
  src/art/Baker3Dto25D.cpp
  src/assets/GltfLoader.cpp
  src/assets/PngCodec.cpp
  src/assets/AssetPipeline.cpp
  src/scene/SceneSerializer.cpp
  src/scene/BakedScenePackage.cpp
  src/scene/TiledLoader.cpp
  src/navigation/GridPathfinder2D.cpp
  src/navigation/RecastBridge.cpp
  src/combat/Combat2D.cpp
  src/gameplay/EnemyAI.cpp
  src/gameplay/Camera25D.cpp
  src/gameplay/SparkParticles.cpp
  src/vfx/VfxSystem.cpp
  src/vfx/GpuParticleSimulator.cpp
  src/vfx/AmbientGpuParticles.cpp
  src/vfx/EffekseerBridge.cpp
  src/game/GameSystems.cpp
  src/scripting/ScriptHost.cpp
  src/scripting/ScriptVm.cpp
  src/input/SemanticInput.cpp
  src/ui/Localization.cpp
  src/ui/BitmapFont.cpp
  src/ui/MetaSchemas.cpp
  src/ui/UiSystem.cpp
  src/ui/UiP32Screens.cpp
  src/ui/Presentation25D.cpp
  src/ui/UiP33Polish.cpp
  src/rhi/SoftwareRefBackend.cpp
  src/rhi/VulkanBackend.cpp
  src/rhi/VulkanSwapchain.cpp
  src/rhi/HudRenderer.cpp
  src/rhi/SdlGpuBackend.cpp
)
add_library(umbra::engine ALIAS umbra_engine)

target_include_directories(umbra_engine
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

target_compile_definitions(umbra_engine
  PUBLIC
    UMBRA_ENABLE_PROFILING=$<BOOL:${UMBRA_ENABLE_PROFILING}>
    UMBRA_AUDIT_ALLOCS=$<BOOL:${UMBRA_AUDIT_ALLOCS}>
    UMBRA_SHADER_SPV_DIR="${UMBRA_SHADER_SPV_DIR}"
    UMBRA_HAS_SHADER_COMPILER=${UMBRA_HAS_SHADER_COMPILER}
)

if(TARGET umbra_shaders)
  add_dependencies(umbra_engine umbra_shaders)
endif()

target_link_libraries(umbra_engine
  PUBLIC
    umbra_compiler_options
    umbra_sanitizers
    umbra_backends
    umbra_third_party
    Threads::Threads
)

if(UNIX AND CMAKE_DL_LIBS)
  target_link_libraries(umbra_engine PRIVATE ${CMAKE_DL_LIBS})
endif()

if(UMBRA_TARGET_ANDROID OR ANDROID)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/platform/android/AndroidBridge.cpp")
    target_sources(umbra_engine PRIVATE platform/android/AndroidBridge.cpp)
    target_compile_definitions(umbra_engine PUBLIC UMBRA_PLATFORM_ANDROID=1)
  endif()
endif()

if(UMBRA_TARGET_IOS OR IOS)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/platform/ios/IosBridge.mm")
    target_sources(umbra_engine PRIVATE platform/ios/IosBridge.mm)
    target_compile_definitions(umbra_engine PUBLIC UMBRA_PLATFORM_IOS=1)
  endif()
endif()

# Offline Flipbook 2D Converter (PNG sheet / preview GIF -> atlas + sidecar; never linked into game runtime)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/art/FlipbookConverter.cpp")
  add_library(umbra_flipbook_converter STATIC
    src/art/FlipbookConverter.cpp
  )
  target_link_libraries(umbra_flipbook_converter
    PUBLIC
      umbra::engine
    PRIVATE
      umbra_compiler_options
      umbra_sanitizers
  )

  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/apps/flipbook_tool/main.cpp")
    add_executable(umbra_flipbook_tool apps/flipbook_tool/main.cpp)
    target_link_libraries(umbra_flipbook_tool PRIVATE umbra_flipbook_converter)
  endif()
endif()

# Sample hot-reloadable native gameplay module (.so/.dll/.dylib)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/modules/sample_game_module/SampleModule.cpp")
  add_library(umbra_sample_module SHARED
    modules/sample_game_module/SampleModule.cpp
  )
  # SampleModule.cpp explicitly exports umbra_get_module_api via UMBRA_MODULE_EXPORT (__declspec(dllexport)).
  target_include_directories(umbra_sample_module
    PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/include
  )
  target_link_libraries(umbra_sample_module
    PRIVATE
      umbra_compiler_options
  )
endif()

# Isolated Editor library, CLI & interactive visual GUI (excluded when UMBRA_WITH_EDITOR=OFF)
if(UMBRA_WITH_EDITOR)
  add_library(umbra_editor STATIC
    src/editor/EditorDocument.cpp
    src/editor/EditorOverlay.cpp
    src/editor/EditorApp.cpp
  )
  add_library(umbra::editor ALIAS umbra_editor)

  target_link_libraries(umbra_editor
    PUBLIC
      umbra::engine
    PRIVATE
      umbra_compiler_options
      umbra_sanitizers
  )

  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/apps/editor/main.cpp")
    add_executable(umbra_editor_cli apps/editor/main.cpp)
    target_link_libraries(umbra_editor_cli PRIVATE umbra::editor)
  endif()

  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/apps/editor_gui/main.cpp")
    add_executable(umbra_editor_gui apps/editor_gui/main.cpp)
    target_link_libraries(umbra_editor_gui PRIVATE umbra::editor)
  endif()
endif()

# Testing
enable_testing()

if(UMBRA_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_main.cpp")
  add_executable(umbra_tests tests/test_main.cpp)
  target_link_libraries(umbra_tests PRIVATE umbra::engine)
  if(TARGET umbra_flipbook_converter)
    target_link_libraries(umbra_tests PRIVATE umbra_flipbook_converter)
  endif()
  if(TARGET umbra_editor)
    target_link_libraries(umbra_tests PRIVATE umbra::editor)
    target_compile_definitions(umbra_tests PRIVATE UMBRA_HAS_EDITOR=1)
  else()
    target_compile_definitions(umbra_tests PRIVATE UMBRA_HAS_EDITOR=0)
  endif()
  if(TARGET umbra_sample_module)
    add_dependencies(umbra_tests umbra_sample_module)
    target_compile_definitions(umbra_tests PRIVATE UMBRA_SAMPLE_MODULE_PATH="$<TARGET_FILE:umbra_sample_module>")
  endif()
  add_test(NAME umbra_tests COMMAND umbra_tests)
endif()

if(UMBRA_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/upgrade_tests.cpp")
  add_executable(umbra_upgrade_tests tests/upgrade_tests.cpp)
  target_link_libraries(umbra_upgrade_tests PRIVATE umbra::engine)
  if(TARGET umbra_editor)
    target_link_libraries(umbra_upgrade_tests PRIVATE umbra::editor)
    target_compile_definitions(umbra_upgrade_tests PRIVATE UMBRA_HAS_EDITOR=1)
  else()
    target_compile_definitions(umbra_upgrade_tests PRIVATE UMBRA_HAS_EDITOR=0)
  endif()
  target_compile_definitions(umbra_upgrade_tests PRIVATE UMBRA_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME umbra_upgrade_tests COMMAND umbra_upgrade_tests)
endif()

if(UMBRA_BUILD_BENCHMARKS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/benchmarks/bench_main.cpp")
  add_executable(umbra_bench benchmarks/bench_main.cpp)
  target_link_libraries(umbra_bench PRIVATE umbra::engine)
endif()

if(UMBRA_BUILD_SANDBOX AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/apps/sandbox/main.cpp")
  add_executable(umbra_sandbox apps/sandbox/main.cpp)
  target_link_libraries(umbra_sandbox PRIVATE umbra::engine)
endif()

if(UMBRA_BUILD_BAKER AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/apps/baker/main.cpp")
  add_executable(umbra_baker apps/baker/main.cpp)
  target_link_libraries(umbra_baker PRIVATE umbra::engine)
endif()

if(UMBRA_BUILD_GAME AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/apps/game/main.cpp")
  add_executable(umbra_game apps/game/main.cpp)
  target_link_libraries(umbra_game PRIVATE umbra::engine)
  if(TARGET umbra_sample_module)
    add_dependencies(umbra_game umbra_sample_module)
    target_compile_definitions(umbra_game PRIVATE UMBRA_SAMPLE_MODULE_PATH="$<TARGET_FILE:umbra_sample_module>")
  endif()
endif()

# Game Project: Umbra: Descida ao Abismo (151 phases, 10 dark-gothic biomes, 8 bosses)
if(UMBRA_BUILD_GAME AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/games/umbra_descent/src/CampaignData.cpp")
  add_library(umbra_descent_core STATIC
    games/umbra_descent/src/CampaignData.cpp
    games/umbra_descent/src/HunterCombat.cpp
    games/umbra_descent/src/DarkCartoonRenderer.cpp
  )
  target_include_directories(umbra_descent_core
    PUBLIC
      "${CMAKE_CURRENT_SOURCE_DIR}/games/umbra_descent/include"
  )
  target_link_libraries(umbra_descent_core
    PUBLIC
      umbra::engine
    PRIVATE
      umbra_compiler_options
      umbra_sanitizers
  )

  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/games/umbra_descent/src/main.cpp")
    add_executable(umbra_descent games/umbra_descent/src/main.cpp)
    target_link_libraries(umbra_descent PRIVATE umbra_descent_core)
  endif()

  if(UMBRA_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/games/umbra_descent/tests/descent_tests.cpp")
    add_executable(umbra_descent_tests games/umbra_descent/tests/descent_tests.cpp)
    target_link_libraries(umbra_descent_tests PRIVATE umbra_descent_core)
    add_test(NAME umbra_descent_tests COMMAND umbra_descent_tests)
  endif()
endif()

# Game Project: Blood Song (original 2.5D gothic action-RPG at 120 Hz on Umbra25D)
if(UMBRA_BUILD_GAME AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/games/blood_song/src/CanonicalData.cpp")
  add_library(blood_song_core STATIC
    games/blood_song/src/CanonicalData.cpp
    games/blood_song/src/RpgSystems.cpp
    games/blood_song/src/GameWorld.cpp
    games/blood_song/src/AudioEngine.cpp
    games/blood_song/src/Renderer.cpp
    games/blood_song/src/DesktopSession.cpp
  )
  target_include_directories(blood_song_core
    PUBLIC
      "${CMAKE_CURRENT_SOURCE_DIR}/games/blood_song/include"
  )
  target_link_libraries(blood_song_core
    PUBLIC
      umbra::engine
    PRIVATE
      umbra_compiler_options
      umbra_sanitizers
  )

  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/games/blood_song/src/main.cpp")
    add_executable(blood_song games/blood_song/src/main.cpp)
    target_link_libraries(blood_song PRIVATE blood_song_core)
  endif()

  if(UMBRA_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/games/blood_song/tests/blood_song_tests.cpp")
    add_executable(blood_song_tests games/blood_song/tests/blood_song_tests.cpp)
    target_link_libraries(blood_song_tests PRIVATE blood_song_core)
    add_test(NAME blood_song_tests COMMAND blood_song_tests)
  endif()
endif()

if(UMBRA_BUILD_GAME AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/apps/blood_song_3p_proto/main.cpp")
  add_executable(blood_song_3p_proto apps/blood_song_3p_proto/main.cpp)
  target_link_libraries(blood_song_3p_proto PRIVATE umbra::engine)
endif()

if(UMBRA_BUILD_GAME AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/apps/shadow_hunter_remake/main.cpp")
  add_executable(shadow_hunter_remake apps/shadow_hunter_remake/main.cpp)
  target_link_libraries(shadow_hunter_remake PRIVATE umbra::engine)
endif()

include(Install)

# Configuration summary
message(STATUS "========================================")
message(STATUS "Umbra25D ${PROJECT_VERSION} Configuration")
message(STATUS "  Compiler      : ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "  Build Type    : ${CMAKE_BUILD_TYPE}")
message(STATUS "  Sanitizer     : ${UMBRA_SANITIZER}")
message(STATUS "  Warnings=Err  : ${UMBRA_WARNINGS_AS_ERRORS}")
message(STATUS "  Profiling     : ${UMBRA_ENABLE_PROFILING}")
message(STATUS "  Audit Allocs  : ${UMBRA_AUDIT_ALLOCS}")
message(STATUS "  RHI Headless  : ON (Reference CPU)")
message(STATUS "  RHI Vulkan    : ${UMBRA_HAS_VULKAN} (opt=${UMBRA_ENABLE_VULKAN})")
message(STATUS "  RHI SDL_GPU   : ${UMBRA_HAS_SDL_GPU} (opt=${UMBRA_ENABLE_SDL_GPU})")
message(STATUS "  Window GLFW3  : ${UMBRA_HAS_GLFW} (opt=${UMBRA_ENABLE_GLFW})")
message(STATUS "  Audio ALSA    : ${UMBRA_HAS_ALSA} (opt=${UMBRA_ENABLE_ALSA})")
message(STATUS "  Audio Ogg     : ${UMBRA_HAS_OGG} (opt=${UMBRA_ENABLE_OGG})")
message(STATUS "  Editor ImGui  : ${UMBRA_HAS_IMGUI} (opt=${UMBRA_ENABLE_IMGUI})")
message(STATUS "  Scripting Lua : ${UMBRA_HAS_LUA} (opt=${UMBRA_ENABLE_LUA})")
message(STATUS "  Shaders SPIRV : ${UMBRA_SHADER_COMPILER_DESC} (count=${UMBRA_SHADER_COUNT}, spirv-val=${UMBRA_SPIRV_VAL_STATUS})")
message(STATUS "  Editor Tools  : ${UMBRA_WITH_EDITOR}")
message(STATUS "========================================")
