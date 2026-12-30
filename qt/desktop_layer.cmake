# What LayerDesktop and kwin.* need. Included by CMakeLists.txt, after the target freelight_qt.
#   sudo apt install libwayland-dev
# Every qt/protocols/NAME.xml becomes NAME.h and NAME.c.
pkg_check_modules(WAYLAND REQUIRED IMPORTED_TARGET wayland-client wayland-cursor)
pkg_get_variable(WAYLAND_SCANNER wayland-scanner wayland_scanner)
enable_language(C)
file(GLOB PROTOCOLS CONFIGURE_DEPENDS qt/protocols/*.xml)
set(PROTOCOL_DIR ${CMAKE_BINARY_DIR}/protocols)
file(MAKE_DIRECTORY ${PROTOCOL_DIR})
foreach(xml ${PROTOCOLS})
  get_filename_component(name ${xml} NAME_WE)
  add_custom_command(OUTPUT ${PROTOCOL_DIR}/${name}.h ${PROTOCOL_DIR}/${name}.c DEPENDS ${xml} VERBATIM
                     COMMAND ${WAYLAND_SCANNER} client-header ${xml} ${PROTOCOL_DIR}/${name}.h
                     COMMAND ${WAYLAND_SCANNER} private-code ${xml} ${PROTOCOL_DIR}/${name}.c)
  set_source_files_properties(${PROTOCOL_DIR}/${name}.h ${PROTOCOL_DIR}/${name}.c PROPERTIES SKIP_AUTOMOC ON GENERATED ON)
  target_sources(freelight_qt PRIVATE ${PROTOCOL_DIR}/${name}.h ${PROTOCOL_DIR}/${name}.c)
endforeach()
target_include_directories(freelight_qt PUBLIC ${PROTOCOL_DIR})
target_link_libraries(freelight_qt PUBLIC PkgConfig::WAYLAND)
