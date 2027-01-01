#!/usr/bin/env bash
# Cross-compiles Freelight for Windows (x64) on Linux with mingw-w64,
# then builds the installer with NSIS.
#   sudo apt install g++-mingw-w64-x86-64-posix nsis
#   ./build.sh            -> dist/Freelight.exe and dist/Freelight-Setup.exe
#   ./build.sh log        -> also builds build/Freelight-log.exe, the app with a log for the automatic tests
#   ./build.sh test       -> also builds that one, and build/test_presenter.exe (run it on Windows or with wine)
set -euo pipefail
cd "$(dirname "$0")"

# Linux cross-compiler names first; plain names work in an MSYS2 MINGW64 shell on Windows.
pick() { for c in "$@"; do command -v "$c" >/dev/null && { echo "$c"; return; }; done; echo "$1"; }
CXX=${CXX:-$(pick x86_64-w64-mingw32-g++-posix x86_64-w64-mingw32-g++ g++)}
WINDRES=${WINDRES:-$(pick x86_64-w64-mingw32-windres windres)}

mkdir -p build dist
"$WINDRES" -I res res/freelight.rc -O coff -o build/res.o

CXXFLAGS="-std=c++17 -O2 -municode -mwindows -Wall -Wextra -Wno-unused-parameter \
  -Wno-missing-field-initializers -Wno-cast-function-type -DUNICODE -D_UNICODE"
LIBS="-lgdiplus -ldwmapi -luxtheme -lshcore -lhid -lsetupapi -ldxgi -lcomctl32 -lole32 -luuid \
  -lwinmm -lshell32 -luser32 -lgdi32 -ladvapi32"

"$CXX" $CXXFLAGS src/*.cpp build/res.o -o dist/Freelight.exe \
  -static -static-libgcc -static-libstdc++ -s $LIBS

echo "built dist/Freelight.exe ($(du -h dist/Freelight.exe | cut -f1))"

if [ "${1:-}" = "test" ] || [ "${1:-}" = "log" ]; then
  "$CXX" $CXXFLAGS -DFREELIGHT_LOG src/*.cpp build/res.o -o build/Freelight-log.exe \
    -static -static-libgcc -static-libstdc++ -s $LIBS
  echo "built build/Freelight-log.exe"
fi

if [ "${1:-}" = "test" ]; then
  "$CXX" -std=c++17 -O1 -DUNICODE -D_UNICODE tests/test_presenter.cpp tests/mock_hid.cpp \
    src/presenter.cpp src/hidpp.cpp src/hid_key.cpp src/log.cpp -o build/test_presenter.exe \
    -static -lole32 -lshell32 -luser32 -luuid
  echo "built build/test_presenter.exe"
  "$CXX" -std=c++17 -O1 -DUNICODE -D_UNICODE tests/test_nav.cpp src/cursor.cpp src/log.cpp -o build/test_nav.exe \
    -static -lole32 -lshell32 -luser32 -luuid
  "$CXX" -std=c++17 -O1 -DUNICODE -D_UNICODE tests/test_engine.cpp src/engine.cpp src/demo.cpp src/settings.cpp src/log.cpp \
    -o build/test_engine.exe -static -lole32 -lshell32 -luser32 -luuid -ladvapi32
  "$CXX" -std=c++17 -O1 tests/test_steady.cpp -o build/test_steady.exe -static
  "$CXX" -std=c++17 -O1 -municode -DUNICODE -D_UNICODE -DFREELIGHT_UI_PREVIEW tests/ui_preview.cpp \
    src/ui.cpp src/demo.cpp src/timerwin.cpp src/settings.cpp src/log.cpp build/res.o -o build/ui_preview.exe -static $LIBS
  "$CXX" -std=c++17 -O1 -DUNICODE -D_UNICODE tests/test_live_lens.cpp src/overlay.cpp src/presenter_view.cpp src/live_lens.cpp src/raster.cpp src/settings.cpp src/log.cpp \
    -o build/test_live_lens.exe -static $LIBS
  "$CXX" -std=c++17 -O2 tests/test_find_slide.cpp -o build/test_find_slide.exe -static
  "$CXX" -std=c++17 -O1 -DUNICODE -D_UNICODE -DFREELIGHT_ONE_SCREEN_TEST -DFREELIGHT_LOG tests/test_presenter_view.cpp src/overlay.cpp src/presenter_view.cpp src/live_lens.cpp src/raster.cpp \
    src/settings.cpp src/log.cpp -o build/test_presenter_view.exe -static $LIBS
  echo "built build/test_nav.exe, build/test_engine.exe and build/ui_preview.exe"
fi

if command -v makensis >/dev/null; then
  makensis -V2 -NOCD installer/freelight.nsi
  echo "built dist/Freelight-Setup.exe ($(du -h dist/Freelight-Setup.exe | cut -f1))"
fi
