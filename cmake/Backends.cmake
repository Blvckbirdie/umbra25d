include_guard(GLOBAL)

set(UMBRA_ENABLE_VULKAN "AUTO" CACHE STRING "Enable Vulkan RHI backend: AUTO, ON, OFF")
set_property(CACHE UMBRA_ENABLE_VULKAN PROPERTY STRINGS "AUTO" "ON" "OFF")

set(UMBRA_ENABLE_SDL_GPU "AUTO" CACHE STRING "Enable SDL3 GPU RHI backend: AUTO, ON, OFF")
set_property(CACHE UMBRA_ENABLE_SDL_GPU PROPERTY STRINGS "AUTO" "ON" "OFF")

set(UMBRA_ENABLE_GLFW "AUTO" CACHE STRING "Enable GLFW3 windowing backend: AUTO, ON, OFF")
set_property(CACHE UMBRA_ENABLE_GLFW PROPERTY STRINGS "AUTO" "ON" "OFF")

set(UMBRA_ENABLE_ALSA "AUTO" CACHE STRING "Enable ALSA audio output backend: AUTO, ON, OFF")
set_property(CACHE UMBRA_ENABLE_ALSA PROPERTY STRINGS "AUTO" "ON" "OFF")

set(UMBRA_ENABLE_OGG "AUTO" CACHE STRING "Enable Ogg Vorbis BGM streaming backend: AUTO, ON, OFF")
set_property(CACHE UMBRA_ENABLE_OGG PROPERTY STRINGS "AUTO" "ON" "OFF")

set(UMBRA_ENABLE_IMGUI "AUTO" CACHE STRING "Enable optional Dear ImGui editor backend: AUTO, ON, OFF")
set_property(CACHE UMBRA_ENABLE_IMGUI PROPERTY STRINGS "AUTO" "ON" "OFF")

string(TOUPPER "${UMBRA_ENABLE_VULKAN}" _umbra_vk_opt)
string(TOUPPER "${UMBRA_ENABLE_SDL_GPU}" _umbra_sdl_opt)
string(TOUPPER "${UMBRA_ENABLE_GLFW}" _umbra_glfw_opt)
string(TOUPPER "${UMBRA_ENABLE_ALSA}" _umbra_alsa_opt)
string(TOUPPER "${UMBRA_ENABLE_OGG}" _umbra_ogg_opt)
string(TOUPPER "${UMBRA_ENABLE_IMGUI}" _umbra_imgui_opt)

if(NOT _umbra_vk_opt MATCHES "^(AUTO|ON|OFF)$")
  message(FATAL_ERROR "Umbra25D: Invalid UMBRA_ENABLE_VULKAN='${UMBRA_ENABLE_VULKAN}'. Expected AUTO, ON, or OFF.")
endif()

if(NOT _umbra_sdl_opt MATCHES "^(AUTO|ON|OFF)$")
  message(FATAL_ERROR "Umbra25D: Invalid UMBRA_ENABLE_SDL_GPU='${UMBRA_ENABLE_SDL_GPU}'. Expected AUTO, ON, or OFF.")
endif()

if(NOT _umbra_glfw_opt MATCHES "^(AUTO|ON|OFF)$")
  message(FATAL_ERROR "Umbra25D: Invalid UMBRA_ENABLE_GLFW='${UMBRA_ENABLE_GLFW}'. Expected AUTO, ON, or OFF.")
endif()

if(NOT _umbra_alsa_opt MATCHES "^(AUTO|ON|OFF)$")
  message(FATAL_ERROR "Umbra25D: Invalid UMBRA_ENABLE_ALSA='${UMBRA_ENABLE_ALSA}'. Expected AUTO, ON, or OFF.")
endif()

if(NOT _umbra_ogg_opt MATCHES "^(AUTO|ON|OFF)$")
  message(FATAL_ERROR "Umbra25D: Invalid UMBRA_ENABLE_OGG='${UMBRA_ENABLE_OGG}'. Expected AUTO, ON, or OFF.")
endif()

if(NOT _umbra_imgui_opt MATCHES "^(AUTO|ON|OFF)$")
  message(FATAL_ERROR "Umbra25D: Invalid UMBRA_ENABLE_IMGUI='${UMBRA_ENABLE_IMGUI}'. Expected AUTO, ON, or OFF.")
endif()

add_library(umbra_backends INTERFACE)

# Windows native audio backend (WinMM)
if(WIN32)
  target_link_libraries(umbra_backends INTERFACE winmm)
endif()

# Vulkan backend detection
set(UMBRA_HAS_VULKAN 0)
if(NOT _umbra_vk_opt STREQUAL "OFF")
  find_package(Vulkan QUIET)
  if(Vulkan_FOUND)
    set(UMBRA_HAS_VULKAN 1)
    target_link_libraries(umbra_backends INTERFACE Vulkan::Vulkan)
  elseif(_umbra_vk_opt STREQUAL "ON")
    message(FATAL_ERROR "Umbra25D: UMBRA_ENABLE_VULKAN=ON, but Vulkan SDK was not found.")
  endif()
endif()

# SDL3 GPU backend detection
set(UMBRA_HAS_SDL_GPU 0)
if(NOT _umbra_sdl_opt STREQUAL "OFF")
  find_package(SDL3 QUIET)
  if(SDL3_FOUND)
    set(UMBRA_HAS_SDL_GPU 1)
    if(TARGET SDL3::SDL3)
      target_link_libraries(umbra_backends INTERFACE SDL3::SDL3)
    elseif(TARGET SDL3::SDL3-static)
      target_link_libraries(umbra_backends INTERFACE SDL3::SDL3-static)
    elseif(TARGET SDL3::Headers)
      target_link_libraries(umbra_backends INTERFACE SDL3::Headers)
    endif()
  elseif(_umbra_sdl_opt STREQUAL "ON")
    message(FATAL_ERROR "Umbra25D: UMBRA_ENABLE_SDL_GPU=ON, but SDL3 was not found.")
  endif()
endif()

# GLFW3 windowing backend detection (CMake package with pkg-config fallback)
set(UMBRA_HAS_GLFW 0)
if(NOT _umbra_glfw_opt STREQUAL "OFF")
  find_package(glfw3 QUIET)
  if(glfw3_FOUND AND TARGET glfw)
    set(UMBRA_HAS_GLFW 1)
    target_link_libraries(umbra_backends INTERFACE glfw)
  else()
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
      pkg_check_modules(GLFW3 QUIET IMPORTED_TARGET glfw3)
      if(GLFW3_FOUND AND TARGET PkgConfig::GLFW3)
        set(UMBRA_HAS_GLFW 1)
        target_link_libraries(umbra_backends INTERFACE PkgConfig::GLFW3)
      endif()
    endif()
  endif()

  if(UMBRA_HAS_GLFW EQUAL 0 AND _umbra_glfw_opt STREQUAL "ON")
    message(FATAL_ERROR "Umbra25D: UMBRA_ENABLE_GLFW=ON, but GLFW3 was not found.")
  endif()
endif()

# ALSA real-time audio output backend detection
set(UMBRA_HAS_ALSA 0)
if(NOT _umbra_alsa_opt STREQUAL "OFF")
  find_package(ALSA QUIET)
  if(ALSA_FOUND)
    set(UMBRA_HAS_ALSA 1)
    if(TARGET ALSA::ALSA)
      target_link_libraries(umbra_backends INTERFACE ALSA::ALSA)
    elseif(ALSA_LIBRARIES)
      target_include_directories(umbra_backends INTERFACE ${ALSA_INCLUDE_DIRS})
      target_link_libraries(umbra_backends INTERFACE ${ALSA_LIBRARIES})
    endif()
  elseif(_umbra_alsa_opt STREQUAL "ON")
    message(FATAL_ERROR "Umbra25D: UMBRA_ENABLE_ALSA=ON, but ALSA was not found.")
  endif()
endif()

# Ogg Vorbis streaming backend detection (pkg-config vorbisfile with CMake fallback)
set(UMBRA_HAS_OGG 0)
if(NOT _umbra_ogg_opt STREQUAL "OFF")
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(VORBISFILE QUIET IMPORTED_TARGET vorbisfile)
    if(VORBISFILE_FOUND AND TARGET PkgConfig::VORBISFILE)
      set(UMBRA_HAS_OGG 1)
      target_link_libraries(umbra_backends INTERFACE PkgConfig::VORBISFILE)
    endif()
  endif()

  if(UMBRA_HAS_OGG EQUAL 0)
    find_package(Vorbis QUIET)
    if(Vorbis_FOUND)
      if(TARGET Vorbis::vorbisfile)
        set(UMBRA_HAS_OGG 1)
        target_link_libraries(umbra_backends INTERFACE Vorbis::vorbisfile)
      elseif(Vorbis_vorbisfile_LIBRARY)
        set(UMBRA_HAS_OGG 1)
        target_include_directories(umbra_backends INTERFACE ${Vorbis_INCLUDE_DIRS})
        target_link_libraries(umbra_backends INTERFACE ${Vorbis_vorbisfile_LIBRARY})
      endif()
    endif()
  endif()

  if(UMBRA_HAS_OGG EQUAL 0 AND _umbra_ogg_opt STREQUAL "ON")
    message(FATAL_ERROR "Umbra25D: UMBRA_ENABLE_OGG=ON, but libvorbisfile (Ogg Vorbis) was not found.")
  endif()
endif()

# Optional Dear ImGui backend detection
set(UMBRA_HAS_IMGUI 0)
if(NOT _umbra_imgui_opt STREQUAL "OFF")
  find_package(imgui QUIET)
  if(imgui_FOUND)
    set(UMBRA_HAS_IMGUI 1)
    if(TARGET imgui::imgui)
      target_link_libraries(umbra_backends INTERFACE imgui::imgui)
    endif()
  elseif(_umbra_imgui_opt STREQUAL "ON")
    message(FATAL_ERROR "Umbra25D: UMBRA_ENABLE_IMGUI=ON, but imgui package was not found.")
  endif()
endif()

set(UMBRA_ENABLE_LUA "AUTO" CACHE STRING "Enable optional Lua 5.4 scripting backend: AUTO, ON, OFF")
set_property(CACHE UMBRA_ENABLE_LUA PROPERTY STRINGS "AUTO" "ON" "OFF")
string(TOUPPER "${UMBRA_ENABLE_LUA}" _umbra_lua_opt)

set(UMBRA_HAS_LUA 0)
if(NOT _umbra_lua_opt STREQUAL "OFF")
  find_package(Lua QUIET)
  if(LUA_FOUND)
    set(UMBRA_HAS_LUA 1)
    target_include_directories(umbra_backends INTERFACE ${LUA_INCLUDE_DIR})
    target_link_libraries(umbra_backends INTERFACE ${LUA_LIBRARIES})
  elseif(_umbra_lua_opt STREQUAL "ON")
    message(FATAL_ERROR "Umbra25D: UMBRA_ENABLE_LUA=ON, but Lua was not found.")
  endif()
endif()

target_compile_definitions(umbra_backends INTERFACE
  UMBRA_HAS_VULKAN=${UMBRA_HAS_VULKAN}
  UMBRA_HAS_SDL_GPU=${UMBRA_HAS_SDL_GPU}
  UMBRA_HAS_GLFW=${UMBRA_HAS_GLFW}
  UMBRA_HAS_ALSA=${UMBRA_HAS_ALSA}
  UMBRA_HAS_OGG=${UMBRA_HAS_OGG}
  UMBRA_HAS_IMGUI=${UMBRA_HAS_IMGUI}
  UMBRA_HAS_LUA=${UMBRA_HAS_LUA}
)
