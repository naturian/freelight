# Read by cpack just before it makes the .deb: what the package depends on.
# dpkg-shlibdeps finds the libraries, but with the names of the system it runs on. Ubuntu 24.04 calls Qt's libqt6gui6t64; Debian 13 and later
# Ubuntus went back to libqt6gui6, and nothing there answers to the other name. So both are allowed.
if(CPACK_GENERATOR STREQUAL "DEB")
  set(dir ${CPACK_PACKAGE_DIRECTORY}/depends)
  file(MAKE_DIRECTORY ${dir}/debian)
  file(WRITE ${dir}/debian/control "")
  execute_process(COMMAND dpkg-shlibdeps -O ${CPACK_PACKAGE_DIRECTORY}/../freelight ${CPACK_PACKAGE_DIRECTORY}/../freelight-probe
                  WORKING_DIRECTORY ${dir} OUTPUT_VARIABLE found OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE bad)
  file(REMOVE_RECURSE ${dir})
  if(bad OR NOT found MATCHES "^shlibs:Depends=.*libqt6gui6")
    message(FATAL_ERROR "dpkg-shlibdeps did not work: ${bad} ${found}")
  endif()
  string(REPLACE "shlibs:Depends=" "" found "${found}")
  string(REGEX REPLACE "(libqt6[a-z]+6)t64( \\([^)]*\\))?" "\\1t64\\2 | \\1\\2" found "${found}")
  # Without it Qt has no Wayland, and no other package brings it.
  set(CPACK_DEBIAN_PACKAGE_DEPENDS "${found}, qt6-wayland")
  message(STATUS "Depends: ${CPACK_DEBIAN_PACKAGE_DEPENDS}")
endif()
