include_guard(GLOBAL)

option(UMBRA_COMPILE_SHADERS "Compile GLSL shaders to SPIR-V at build time when a compiler is available" ON)

set(UMBRA_SHADER_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
set(UMBRA_SHADER_SPV_DIR "${CMAKE_CURRENT_BINARY_DIR}/shaders")

find_program(UMBRA_GLSLANG_VALIDATOR NAMES glslangValidator)
find_program(UMBRA_GLSLC NAMES glslc)
find_program(UMBRA_SPIRV_VAL NAMES spirv-val)

if(UMBRA_SPIRV_VAL)
  set(UMBRA_SPIRV_VAL_STATUS "ON")
else()
  set(UMBRA_SPIRV_VAL_STATUS "OFF")
endif()

set(UMBRA_HAS_SHADER_COMPILER 0)
set(UMBRA_SHADER_COMPILER_DESC "NONE")
set(UMBRA_SHADER_SPV_OUTPUTS "")

if(UMBRA_COMPILE_SHADERS)
  if(UMBRA_GLSLANG_VALIDATOR)
    set(UMBRA_HAS_SHADER_COMPILER 1)
    set(UMBRA_SHADER_COMPILER_DESC "glslangValidator")
  elseif(UMBRA_GLSLC)
    set(UMBRA_HAS_SHADER_COMPILER 1)
    set(UMBRA_SHADER_COMPILER_DESC "glslc")
  endif()
endif()

if(UMBRA_HAS_SHADER_COMPILER)
  file(GLOB UMBRA_SHADER_SOURCES CONFIGURE_DEPENDS
    "${UMBRA_SHADER_SRC_DIR}/*.vert"
    "${UMBRA_SHADER_SRC_DIR}/*.frag"
    "${UMBRA_SHADER_SRC_DIR}/*.comp"
  )
  list(SORT UMBRA_SHADER_SOURCES)

  file(MAKE_DIRECTORY "${UMBRA_SHADER_SPV_DIR}")

  foreach(_shader_src IN LISTS UMBRA_SHADER_SOURCES)
    get_filename_component(_shader_name "${_shader_src}" NAME)
    set(_shader_spv "${UMBRA_SHADER_SPV_DIR}/${_shader_name}.spv")

    if(UMBRA_GLSLANG_VALIDATOR)
      set(_compile_cmd
        "${UMBRA_GLSLANG_VALIDATOR}" -V --target-env vulkan1.3
        -o "${_shader_spv}" "${_shader_src}"
      )
    else()
      set(_compile_cmd
        "${UMBRA_GLSLC}" --target-env=vulkan1.3
        -o "${_shader_spv}" "${_shader_src}"
      )
    endif()

    if(UMBRA_SPIRV_VAL)
      add_custom_command(
        OUTPUT "${_shader_spv}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${UMBRA_SHADER_SPV_DIR}"
        COMMAND ${_compile_cmd}
        COMMAND "${UMBRA_SPIRV_VAL}" --target-env vulkan1.3 "${_shader_spv}"
        DEPENDS "${_shader_src}"
        COMMENT "Compiling & validating GLSL shader ${_shader_name} -> ${_shader_name}.spv"
        VERBATIM
      )
    else()
      add_custom_command(
        OUTPUT "${_shader_spv}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${UMBRA_SHADER_SPV_DIR}"
        COMMAND ${_compile_cmd}
        DEPENDS "${_shader_src}"
        COMMENT "Compiling GLSL shader ${_shader_name} -> ${_shader_name}.spv"
        VERBATIM
      )
    endif()

    list(APPEND UMBRA_SHADER_SPV_OUTPUTS "${_shader_spv}")
  endforeach()

  list(LENGTH UMBRA_SHADER_SPV_OUTPUTS UMBRA_SHADER_COUNT)
  add_custom_target(umbra_shaders ALL DEPENDS ${UMBRA_SHADER_SPV_OUTPUTS})
else()
  set(UMBRA_SHADER_COUNT 0)
  if(UMBRA_COMPILE_SHADERS)
    message(STATUS "Umbra25D: No GLSL compiler (glslangValidator/glslc) found; skipping build-time SPIR-V compilation.")
  endif()
endif()
