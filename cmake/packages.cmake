# What is installed next to the programs, and the packages: .deb and .rpm. Included by CMakeLists.txt.
# linux/package.sh builds the one for the distribution it runs on, with FREELIGHT_PACKAGE=deb or rpm.
install(FILES linux/freelight.desktop DESTINATION share/applications)
install(FILES linux/package/io.github.naturian.freelight.metainfo.xml DESTINATION share/metainfo)
foreach(size 16 22 24 32 48 64 128 256)
  install(FILES res/icons/freelight-${size}.png DESTINATION share/icons/hicolor/${size}x${size}/apps RENAME freelight.png)
endforeach()
install(FILES res/freelight-512.png DESTINATION share/icons/hicolor/512x512/apps RENAME freelight.png)
# GNOME looks for it in a folder with the name that is in its metadata.json. One file each, so that everybody may read them.
file(GLOB EXTENSION CONFIGURE_DEPENDS linux/gnome-extension/*.js linux/gnome-extension/metadata.json)
# The app has to know whether GNOME already runs this code or still that of before an update, see CODE in extension.js.
set(code)
foreach(part compat effects extension shapes slide steady)
  set(file ${CMAKE_SOURCE_DIR}/linux/gnome-extension/${part}.js)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${file})
  file(SHA256 ${file} hash)
  string(SUBSTRING ${hash} 0 8 hash)
  string(APPEND code ${hash})
endforeach()
target_compile_definitions(freelight_qt PRIVATE FREELIGHT_EXTENSION="${code}")
install(FILES ${EXTENSION} DESTINATION share/gnome-shell/extensions/freelight@naturian.github.io)

if(NOT FREELIGHT_PACKAGE)
  return()
endif()

# ---- what only a package needs
set(CMAKE_SKIP_INSTALL_ALL_DEPENDENCY ON)  # or cpack would build the tests first
configure_file(linux/package/freelight.1 ${CMAKE_BINARY_DIR}/freelight.1 @ONLY)
file(WRITE ${CMAKE_BINARY_DIR}/freelight-probe.1 ".so man1/freelight.1\n")
find_program(GZIP gzip REQUIRED)
execute_process(COMMAND ${GZIP} -9nf ${CMAKE_BINARY_DIR}/freelight.1 ${CMAKE_BINARY_DIR}/freelight-probe.1)
install(FILES ${CMAKE_BINARY_DIR}/freelight.1.gz ${CMAKE_BINARY_DIR}/freelight-probe.1.gz DESTINATION share/man/man1)

set(CPACK_PACKAGE_NAME freelight)
set(CPACK_PACKAGE_VERSION ${FREELIGHT_VERSION})
set(CPACK_PACKAGE_VENDOR naturian)
set(CPACK_PACKAGE_CONTACT "naturian <87489324+naturian@users.noreply.github.com>")
set(CPACK_PACKAGE_HOMEPAGE_URL https://github.com/naturian/freelight)
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Spotlight, magnifier and pen for the Logitech Spotlight remotes")
set(CPACK_PACKAGE_DIRECTORY ${CMAKE_BINARY_DIR}/packages)
set(CPACK_PACKAGING_INSTALL_PREFIX /usr)
set(CPACK_INSTALL_DEFAULT_DIRECTORY_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
set(CPACK_STRIP_FILES ON)
set(CPACK_GENERATOR ${FREELIGHT_PACKAGE})
string(TOUPPER ${CPACK_GENERATOR} CPACK_GENERATOR)
string(CONCAT text "Freelight talks directly to the presenter remotes Logitech Spotlight and\n"
  "Spotlight 2, without the software of the manufacturer and without a network.\n"
  "It has a spotlight, a magnifier, a laser dot and a pen for the screen, an\n"
  "action of your choice for every button, and a timer for your talk.\n\n"
  "On GNOME log out and in again once after installing, then switch the\n"
  "extension on in the settings of Freelight.")
set(CPACK_PACKAGE_DESCRIPTION "${text}")

string(TIMESTAMP now "%s" UTC)  # follows SOURCE_DATE_EPOCH
if(CPACK_GENERATOR STREQUAL DEB)
  set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
  set(CPACK_DEBIAN_PACKAGE_RELEASE 1)
  set(CPACK_DEBIAN_PACKAGE_SECTION utils)
  set(CPACK_DEBIAN_PACKAGE_PRIORITY optional)
  set(CPACK_DEBIAN_COMPRESSION_TYPE xz)
  set(CPACK_DEBIAN_PACKAGE_CONTROL_STRICT_PERMISSION ON)
  set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA ${CMAKE_SOURCE_DIR}/linux/package/postinst ${CMAKE_SOURCE_DIR}/linux/package/postrm)
  set(CPACK_PROJECT_CONFIG_FILE ${CMAKE_SOURCE_DIR}/cmake/deb_depends.cmake)  # fills in what it depends on
  install(FILES linux/package/copyright DESTINATION share/doc/freelight)
  execute_process(COMMAND date -R -d @${now} OUTPUT_VARIABLE date OUTPUT_STRIP_TRAILING_WHITESPACE)
  file(WRITE ${CMAKE_BINARY_DIR}/changelog.Debian "freelight (${FREELIGHT_VERSION}-1) unstable; urgency=medium\n\n"
    "  * What is new: ${CPACK_PACKAGE_HOMEPAGE_URL}/releases\n\n -- ${CPACK_PACKAGE_CONTACT}  ${date}\n")
  execute_process(COMMAND ${GZIP} -9nf ${CMAKE_BINARY_DIR}/changelog.Debian)
  install(FILES ${CMAKE_BINARY_DIR}/changelog.Debian.gz DESTINATION share/doc/freelight)
else()
  set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
  set(CPACK_RPM_PACKAGE_RELEASE 1)
  set(CPACK_RPM_PACKAGE_RELEASE_DIST ON)
  set(CPACK_RPM_PACKAGE_LICENSE "MIT AND MIT-CMU AND HPND-sell-variant")
  set(CPACK_RPM_PACKAGE_DESCRIPTION "${text}")
  set(CPACK_RPM_POST_INSTALL_SCRIPT_FILE ${CMAKE_SOURCE_DIR}/linux/package/postinst)
  set(CPACK_RPM_POST_UNINSTALL_SCRIPT_FILE ${CMAKE_SOURCE_DIR}/linux/package/postrm)
  # What the libraries bring is found by rpm itself. Qt for Wayland is in the same package as its windows (qt6-qtbase-gui).
  install(FILES LICENSE linux/package/copyright DESTINATION share/licenses/freelight)
  set(CPACK_RPM_USER_FILELIST "%license /usr/share/licenses/freelight/LICENSE" "%license /usr/share/licenses/freelight/copyright")
  # Folders of others. The one of the extensions belongs to GNOME, which may not be there.
  set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION /usr/lib/udev /usr/lib/udev/rules.d /usr/share/applications /usr/share/metainfo
    /usr/share/man /usr/share/man/man1 /usr/share/licenses /usr/share/gnome-shell /usr/share/gnome-shell/extensions
    /usr/share/icons /usr/share/icons/hicolor)
  foreach(size 16 22 24 32 48 64 128 256 512)
    list(APPEND CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION /usr/share/icons/hicolor/${size}x${size} /usr/share/icons/hicolor/${size}x${size}/apps)
  endforeach()
  string(TIMESTAMP date "%a %b %d %Y" UTC)
  file(WRITE ${CMAKE_BINARY_DIR}/changelog "* ${date} ${CPACK_PACKAGE_CONTACT} - ${FREELIGHT_VERSION}-1\n"
    "- What is new: ${CPACK_PACKAGE_HOMEPAGE_URL}/releases\n")
  set(CPACK_RPM_CHANGELOG_FILE ${CMAKE_BINARY_DIR}/changelog)
endif()
include(CPack)
