include_guard(GLOBAL)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set_target_properties(umbra_engine PROPERTIES EXPORT_NAME engine)
install(TARGETS umbra_engine umbra_compiler_options umbra_sanitizers umbra_backends umbra_third_party
  EXPORT Umbra25DTargets
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)

if(TARGET umbra_editor)
  set_target_properties(umbra_editor PROPERTIES EXPORT_NAME editor)
  install(TARGETS umbra_editor
    EXPORT Umbra25DTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  )
endif()

foreach(_app umbra_editor_cli umbra_editor_gui umbra_baker umbra_sandbox umbra_game)
  if(TARGET ${_app})
    install(TARGETS ${_app} RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
  endif()
endforeach()

install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/"
  DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
)

install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/templates/"
  DESTINATION "${CMAKE_INSTALL_DATADIR}/umbra25d/templates"
)

if(EXISTS "${UMBRA_SHADER_SPV_DIR}")
  install(DIRECTORY "${UMBRA_SHADER_SPV_DIR}/"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/umbra25d/shaders"
    FILES_MATCHING PATTERN "*.spv"
  )
endif()

configure_package_config_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Umbra25DConfig.cmake.in"
  "${CMAKE_CURRENT_BINARY_DIR}/Umbra25DConfig.cmake"
  INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/Umbra25D"
)

write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/Umbra25DConfigVersion.cmake"
  VERSION "${PROJECT_VERSION}"
  COMPATIBILITY SameMajorVersion
)

install(EXPORT Umbra25DTargets
  FILE Umbra25DTargets.cmake
  NAMESPACE umbra::
  DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/Umbra25D"
)

install(FILES
  "${CMAKE_CURRENT_BINARY_DIR}/Umbra25DConfig.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/Umbra25DConfigVersion.cmake"
  DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/Umbra25D"
)

set(CPACK_PACKAGE_NAME "Umbra25D")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_VENDOR "Umbra25D")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "High-performance 2.5D Action Game Engine in C++23")
set(CPACK_GENERATOR "TGZ")
include(CPack)
