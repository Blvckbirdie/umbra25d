include_guard(GLOBAL)

# Optional third-party GitHub libraries connected under third_party/.
# All default OFF so headless, Android NDK, and WebAssembly builds stay minimal.
option(UMBRA_ENABLE_JOLT "Build and link Jolt Physics (third_party/JoltPhysics)" OFF)
option(UMBRA_ENABLE_RECAST "Build and link Recast & Detour Navigation (third_party/recastnavigation)" OFF)
option(UMBRA_ENABLE_EFFEKSEER "Build and link Effekseer core VFX runtime (third_party/Effekseer)" OFF)
option(UMBRA_ENABLE_OZZ "Build and link ozz-animation runtime (third_party/ozz-animation)" OFF)
option(UMBRA_ENABLE_MESHOPT "Build and link meshoptimizer (third_party/meshoptimizer)" OFF)
option(UMBRA_BUILD_GLTFPACK "Build gltfpack CLI when UMBRA_ENABLE_MESHOPT=ON" ON)
option(UMBRA_ENABLE_FASTNOISE "Enable FastNoiseLite header-only noise library (third_party/FastNoiseLite)" OFF)
option(UMBRA_ENABLE_RAYLIB "Build standalone raylib static library (third_party/raylib, not linked into umbra_engine)" OFF)

add_library(umbra_third_party INTERFACE)

set(UMBRA_HAS_JOLT 0)
set(UMBRA_HAS_RECAST 0)
set(UMBRA_HAS_EFFEKSEER 0)
set(UMBRA_HAS_OZZ 0)
set(UMBRA_HAS_MESHOPT 0)
set(UMBRA_HAS_FASTNOISE 0)
set(UMBRA_HAS_RAYLIB 0)
set(UMBRA_HAS_TERRAIN3D_REF 0)
set(UMBRA_HAS_VOXEL_TOOLS_REF 0)
set(UMBRA_HAS_MATERIAL_MAKER_REF 0)

# 1. Jolt Physics (standalone C++17, MIT)
if(UMBRA_ENABLE_JOLT)
  set(_jolt_dir "${CMAKE_CURRENT_SOURCE_DIR}/third_party/JoltPhysics/Build")
  if(NOT EXISTS "${_jolt_dir}/CMakeLists.txt")
    message(FATAL_ERROR "Umbra25D: UMBRA_ENABLE_JOLT=ON, but third_party/JoltPhysics is missing. Run: git submodule update --init --depth 1 third_party/JoltPhysics")
  endif()
  set(OVERRIDE_CXX_FLAGS OFF CACHE BOOL "" FORCE)
  set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
  set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
  set(TARGET_UNIT_TESTS OFF CACHE BOOL "" FORCE)
  set(TARGET_HELLO_WORLD OFF CACHE BOOL "" FORCE)
  set(TARGET_PERFORMANCE_TEST OFF CACHE BOOL "" FORCE)
  set(TARGET_SAMPLES OFF CACHE BOOL "" FORCE)
  set(TARGET_VIEWER OFF CACHE BOOL "" FORCE)
  set(ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
  set(USE_ASSERTS OFF CACHE BOOL "" FORCE)
  set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
  set(PROFILER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
  add_subdirectory("${_jolt_dir}" "${CMAKE_BINARY_DIR}/_deps/jolt" EXCLUDE_FROM_ALL)
  if(TARGET Jolt)
    set(UMBRA_HAS_JOLT 1)
    target_link_libraries(umbra_third_party INTERFACE $<BUILD_INTERFACE:Jolt>)
  endif()
endif()

# 2. Recast Navigation (standalone C/C++, ZLib)
if(UMBRA_ENABLE_RECAST)
  set(_recast_dir "${CMAKE_CURRENT_SOURCE_DIR}/third_party/recastnavigation")
  if(NOT EXISTS "${_recast_dir}/CMakeLists.txt")
    message(FATAL_ERROR "Umbra25D: UMBRA_ENABLE_RECAST=ON, but third_party/recastnavigation is missing. Run: git submodule update --init --depth 1 third_party/recastnavigation")
  endif()
  enable_language(C)
  set(RECASTNAVIGATION_DEMO OFF CACHE BOOL "" FORCE)
  set(RECASTNAVIGATION_TESTS OFF CACHE BOOL "" FORCE)
  set(RECASTNAVIGATION_EXAMPLES OFF CACHE BOOL "" FORCE)
  add_subdirectory("${_recast_dir}" "${CMAKE_BINARY_DIR}/_deps/recastnavigation" EXCLUDE_FROM_ALL)
  # Suppress third-party -Werror if parent toolchain raises newer warnings
  foreach(_rc_tgt Recast Detour DetourCrowd DetourTileCache)
    if(TARGET ${_rc_tgt} AND NOT MSVC)
      target_compile_options(${_rc_tgt} PRIVATE -Wno-error)
    endif()
  endforeach()
  if(TARGET Recast AND TARGET Detour AND TARGET DetourCrowd AND TARGET DetourTileCache)
    set(UMBRA_HAS_RECAST 1)
    target_link_libraries(umbra_third_party INTERFACE
      $<BUILD_INTERFACE:RecastNavigation::Recast>
      $<BUILD_INTERFACE:RecastNavigation::Detour>
      $<BUILD_INTERFACE:RecastNavigation::DetourCrowd>
      $<BUILD_INTERFACE:RecastNavigation::DetourTileCache>
    )
  endif()
endif()

# 3. Effekseer core VFX runtime (standalone C++17, MIT)
# NOTE: Links the core simulation runtime without requiring nested LLGI/glslang/TestData submodules.
# For EffekseerRendererVulkan, initialize third_party/Effekseer nested submodules (LLGI, glslang).
if(UMBRA_ENABLE_EFFEKSEER)
  set(_efk_core_dir "${CMAKE_CURRENT_SOURCE_DIR}/third_party/Effekseer/Dev/Cpp/Effekseer")
  if(NOT EXISTS "${_efk_core_dir}/CMakeLists.txt")
    message(FATAL_ERROR "Umbra25D: UMBRA_ENABLE_EFFEKSEER=ON, but third_party/Effekseer is missing. Run: git submodule update --init --depth 1 third_party/Effekseer")
  endif()
  if(NOT COMMAND filterfolder)
    function(filterfolder)
    endfunction()
  endif()
  if(NOT COMMAND warnerror)
    function(warnerror target_name)
    endfunction()
  endif()
  set(NETWORK_ENABLED OFF CACHE BOOL "" FORCE)
  set(BUILD_WITH_EASY_PROFILER OFF CACHE BOOL "" FORCE)
  set(CLANG_FORMAT_ENABLED OFF CACHE BOOL "" FORCE)
  add_subdirectory("${_efk_core_dir}" "${CMAKE_BINARY_DIR}/_deps/effekseer_core" EXCLUDE_FROM_ALL)
  if(TARGET Effekseer)
    set(UMBRA_HAS_EFFEKSEER 1)
    target_link_libraries(umbra_third_party INTERFACE $<BUILD_INTERFACE:Effekseer>)
  endif()
endif()

# 4. ozz-animation runtime (standalone C++, MIT, tag 0.17.0)
# Built directly from upstream runtime sources to stay compatible with CMake 3.28+
# (upstream root CMakeLists.txt requests CMake 3.30 for samples/tools).
if(UMBRA_ENABLE_OZZ)
  set(_ozz_root "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ozz-animation")
  if(NOT EXISTS "${_ozz_root}/src/animation/runtime/skeleton.cc")
    message(FATAL_ERROR "Umbra25D: UMBRA_ENABLE_OZZ=ON, but third_party/ozz-animation is missing. Run: git submodule update --init --depth 1 third_party/ozz-animation")
  endif()
  add_library(ozz_base STATIC EXCLUDE_FROM_ALL
    "${_ozz_root}/src/base/memory/allocator.cc"
    "${_ozz_root}/src/base/platform.cc"
    "${_ozz_root}/src/base/log.cc"
    "${_ozz_root}/src/base/containers/string_archive.cc"
    "${_ozz_root}/src/base/encode/group_varint.cc"
    "${_ozz_root}/src/base/io/archive.cc"
    "${_ozz_root}/src/base/io/stream.cc"
    "${_ozz_root}/src/base/maths/box.cc"
    "${_ozz_root}/src/base/maths/simd_math.cc"
    "${_ozz_root}/src/base/maths/math_archive.cc"
    "${_ozz_root}/src/base/maths/soa_math_archive.cc"
    "${_ozz_root}/src/base/maths/simd_math_archive.cc")
  target_include_directories(ozz_base
    SYSTEM PUBLIC "${_ozz_root}/include"
    PRIVATE "${_ozz_root}/src")
  target_compile_features(ozz_base PUBLIC cxx_std_11)

  add_library(ozz_animation STATIC EXCLUDE_FROM_ALL
    "${_ozz_root}/src/animation/runtime/animation.cc"
    "${_ozz_root}/src/animation/runtime/animation_utils.cc"
    "${_ozz_root}/src/animation/runtime/blending_job.cc"
    "${_ozz_root}/src/animation/runtime/ik_aim_job.cc"
    "${_ozz_root}/src/animation/runtime/ik_two_bone_job.cc"
    "${_ozz_root}/src/animation/runtime/local_to_model_job.cc"
    "${_ozz_root}/src/animation/runtime/motion_blending_job.cc"
    "${_ozz_root}/src/animation/runtime/sampling_job.cc"
    "${_ozz_root}/src/animation/runtime/skeleton.cc"
    "${_ozz_root}/src/animation/runtime/skeleton_utils.cc"
    "${_ozz_root}/src/animation/runtime/track.cc"
    "${_ozz_root}/src/animation/runtime/track_sampling_job.cc"
    "${_ozz_root}/src/animation/runtime/track_triggering_job.cc")
  target_include_directories(ozz_animation
    SYSTEM PUBLIC "${_ozz_root}/include"
    PRIVATE "${_ozz_root}/src")
  target_link_libraries(ozz_animation PUBLIC ozz_base)

  add_library(ozz_geometry STATIC EXCLUDE_FROM_ALL
    "${_ozz_root}/src/geometry/runtime/skinning_job.cc")
  target_include_directories(ozz_geometry
    SYSTEM PUBLIC "${_ozz_root}/include"
    PRIVATE "${_ozz_root}/src")
  target_link_libraries(ozz_geometry PUBLIC ozz_base)

  foreach(_ozz_tgt ozz_base ozz_animation ozz_geometry)
    if(NOT MSVC)
      target_compile_options(${_ozz_tgt} PRIVATE -Wno-error)
    endif()
  endforeach()
  set(UMBRA_HAS_OZZ 1)
  target_link_libraries(umbra_third_party INTERFACE
    $<BUILD_INTERFACE:ozz_animation>
    $<BUILD_INTERFACE:ozz_geometry>
    $<BUILD_INTERFACE:ozz_base>
  )
endif()

# 5. meshoptimizer + gltfpack CLI (standalone C++, MIT)
if(UMBRA_ENABLE_MESHOPT)
  set(_meshopt_dir "${CMAKE_CURRENT_SOURCE_DIR}/third_party/meshoptimizer")
  if(NOT EXISTS "${_meshopt_dir}/CMakeLists.txt")
    message(FATAL_ERROR "Umbra25D: UMBRA_ENABLE_MESHOPT=ON, but third_party/meshoptimizer is missing. Run: git submodule update --init --depth 1 third_party/meshoptimizer")
  endif()
  set(MESHOPT_BUILD_DEMO OFF CACHE BOOL "" FORCE)
  set(MESHOPT_BUILD_GLTFPACK ${UMBRA_BUILD_GLTFPACK} CACHE BOOL "" FORCE)
  set(MESHOPT_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
  set(MESHOPT_WERROR OFF CACHE BOOL "" FORCE)
  set(MESHOPT_INSTALL OFF CACHE BOOL "" FORCE)
  add_subdirectory("${_meshopt_dir}" "${CMAKE_BINARY_DIR}/_deps/meshoptimizer" EXCLUDE_FROM_ALL)
  if(TARGET meshoptimizer)
    set(UMBRA_HAS_MESHOPT 1)
    target_link_libraries(umbra_third_party INTERFACE $<BUILD_INTERFACE:meshoptimizer>)
  endif()
endif()

# 6. FastNoiseLite (header-only C++, MIT)
if(UMBRA_ENABLE_FASTNOISE)
  set(_fnl_dir "${CMAKE_CURRENT_SOURCE_DIR}/third_party/FastNoiseLite/Cpp")
  if(NOT EXISTS "${_fnl_dir}/FastNoiseLite.h")
    message(FATAL_ERROR "Umbra25D: UMBRA_ENABLE_FASTNOISE=ON, but third_party/FastNoiseLite is missing. Run: git submodule update --init --depth 1 third_party/FastNoiseLite")
  endif()
  set(UMBRA_HAS_FASTNOISE 1)
  target_include_directories(umbra_third_party SYSTEM INTERFACE "$<BUILD_INTERFACE:${_fnl_dir}>")
endif()

# 7. raylib (standalone C library, ZLib)
# Deliberately NOT linked into umbra_engine so its GLFW/OpenGL symbols never collide with SDL3/Vulkan 1.3.
if(UMBRA_ENABLE_RAYLIB)
  set(_raylib_dir "${CMAKE_CURRENT_SOURCE_DIR}/third_party/raylib")
  if(NOT EXISTS "${_raylib_dir}/CMakeLists.txt")
    message(FATAL_ERROR "Umbra25D: UMBRA_ENABLE_RAYLIB=ON, but third_party/raylib is missing. Run: git submodule update --init --depth 1 third_party/raylib")
  endif()
  enable_language(C)
  set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
  if(UNIX AND NOT APPLE AND NOT ANDROID AND NOT EMSCRIPTEN AND NOT DEFINED PLATFORM)
    find_path(_xrandr_inc X11/extensions/Xrandr.h)
    if(NOT _xrandr_inc)
      set(PLATFORM "Memory" CACHE STRING "Platform to build for." FORCE)
      set(OPENGL_VERSION "OFF" CACHE STRING "Force a specific OpenGL Version?" FORCE)
    endif()
  endif()
  add_subdirectory("${_raylib_dir}" "${CMAKE_BINARY_DIR}/_deps/raylib" EXCLUDE_FROM_ALL)
  if(TARGET raylib)
    set(UMBRA_HAS_RAYLIB 1)
    if(NOT MSVC)
      target_compile_options(raylib PRIVATE -Wno-error)
    endif()
  endif()
endif()

# 8. Terrain3D (Godot 4 GDExtension, MIT) — reference/interop submodule only
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/Terrain3D/SConstruct")
  set(UMBRA_HAS_TERRAIN3D_REF 1)
endif()

# 9. Voxel Tools / godot_voxel (Godot 4 module/GDExtension, MIT) — reference/interop submodule only
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/godot_voxel/SConstruct")
  set(UMBRA_HAS_VOXEL_TOOLS_REF 1)
endif()

# 10. Material Maker (Godot 4 procedural PBR texture authoring app, MIT) — reference/tool submodule only
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/material-maker/project.godot")
  set(UMBRA_HAS_MATERIAL_MAKER_REF 1)
endif()

target_compile_definitions(umbra_third_party INTERFACE
  UMBRA_HAS_JOLT=${UMBRA_HAS_JOLT}
  UMBRA_HAS_RECAST=${UMBRA_HAS_RECAST}
  UMBRA_HAS_EFFEKSEER=${UMBRA_HAS_EFFEKSEER}
  UMBRA_HAS_OZZ=${UMBRA_HAS_OZZ}
  UMBRA_HAS_MESHOPT=${UMBRA_HAS_MESHOPT}
  UMBRA_HAS_FASTNOISE=${UMBRA_HAS_FASTNOISE}
  UMBRA_HAS_RAYLIB=${UMBRA_HAS_RAYLIB}
)

message(STATUS "Umbra25D Third-Party Tools: Jolt=${UMBRA_HAS_JOLT} Recast=${UMBRA_HAS_RECAST} Effekseer=${UMBRA_HAS_EFFEKSEER} ozz=${UMBRA_HAS_OZZ} meshopt=${UMBRA_HAS_MESHOPT} FastNoiseLite=${UMBRA_HAS_FASTNOISE} raylib=${UMBRA_HAS_RAYLIB} Terrain3D_ref=${UMBRA_HAS_TERRAIN3D_REF} VoxelTools_ref=${UMBRA_HAS_VOXEL_TOOLS_REF} MaterialMaker_ref=${UMBRA_HAS_MATERIAL_MAKER_REF}")
