include_guard(GLOBAL)

set(UMBRA_SANITIZER "NONE" CACHE STRING "Sanitizer preset: NONE, ASAN_UBSAN, TSAN")
set_property(CACHE UMBRA_SANITIZER PROPERTY STRINGS "NONE" "ASAN_UBSAN" "TSAN")

string(TOUPPER "${UMBRA_SANITIZER}" _umbra_san_mode)

add_library(umbra_sanitizers INTERFACE)

if(_umbra_san_mode STREQUAL "NONE" OR _umbra_san_mode STREQUAL "")
  # No sanitizer instrumentation
elseif(_umbra_san_mode STREQUAL "ASAN_UBSAN")
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(umbra_sanitizers INTERFACE
      -fsanitize=address,undefined
      -fno-omit-frame-pointer
      -fno-optimize-sibling-calls
    )
    target_link_options(umbra_sanitizers INTERFACE
      -fsanitize=address,undefined
    )
  elseif(MSVC)
    target_compile_options(umbra_sanitizers INTERFACE /fsanitize=address)
  else()
    message(FATAL_ERROR "Umbra25D: ASAN_UBSAN is not supported for compiler '${CMAKE_CXX_COMPILER_ID}'.")
  endif()
elseif(_umbra_san_mode STREQUAL "TSAN")
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(umbra_sanitizers INTERFACE
      -fsanitize=thread
      -fno-omit-frame-pointer
    )
    target_link_options(umbra_sanitizers INTERFACE
      -fsanitize=thread
    )
  else()
    message(FATAL_ERROR "Umbra25D: TSAN is only supported on GCC and Clang.")
  endif()
else()
  message(FATAL_ERROR "Umbra25D: Invalid UMBRA_SANITIZER='${UMBRA_SANITIZER}'. Expected NONE, ASAN_UBSAN, or TSAN.")
endif()
