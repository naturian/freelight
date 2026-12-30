# What X11Desktop needs. Included by CMakeLists.txt, after the target freelight_qt.
#   sudo apt install libx11-xcb-dev libxcb-present-dev libxcomposite-dev libxdamage-dev libxfixes-dev libxi-dev libxrandr-dev libxrender-dev
pkg_check_modules(X11FX REQUIRED IMPORTED_TARGET x11 x11-xcb xcb xcb-present xcomposite xdamage xext xfixes xi xrandr xrender)
target_link_libraries(freelight_qt PUBLIC PkgConfig::X11FX)
