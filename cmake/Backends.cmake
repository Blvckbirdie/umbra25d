include_guard(GLOBAL)

set(UMBRA_ENABLE_VULKAN "AUTO" CACHE STRING "Enable Vulkan RHI backend: AUTO, ON, OFF")
set_property(CACHE UMBRA_ENABLE_VULKAN PROPERTY STRINGS "AUTO" "ON" "OFF")

set(UMBRA_ENABLE_SDL_GPU "AUTO" CACHE STRING "Enable SDL3 GPU RHI backend: AUTO, ON, OFF")
set_property(CACHE UMBRA_ENABLE_SDL_GPU PROPERTY STRINGS "AUTO" "ON" "OFF")

string(TOUPPER "${UMBRA_ENABLE_VULKAN}" _umbra_vk_opt)
string(TOUPPER "${UMBRA_ENABLE_SDL_GPU}" _umbra_sdl_opt)

if(NOT _umbra_vk_opt MATCHES "^(AUTO|ON|OFF)$")
  message(FATAL_ERROR "Umbra25D: Invalid UMBRA_ENABLE_VULKAN='${UMBRA_ENABLE_VULKAN}'. Expected AUTO, ON, or OFF.")
endif()

if(NOT _umbra_sdl_opt MATCHES "^(AUTO|ON|OFF)$")
  message(FATAL_ERROR "Umbra25D: Invalid UMBRA_ENABLE_SDL_GPU='${UMBRA_ENABLE_SDL_GPU}'. Expected AUTO, ON, or OFF.")
endif()

add_library(umbra_backends INTERFACE)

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

target_compile_definitions(umbra_backends INTERFACE
  UMBRA_HAS_VULKAN=${UMBRA_HAS_VULKAN}
  UMBRA_HAS_SDL_GPU=${UMBRA_HAS_SDL_GPU}
)
