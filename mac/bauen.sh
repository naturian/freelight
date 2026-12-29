#!/bin/bash
# Builds Freelight.app on a Mac with nothing but the command line tools (xcode-select --install).
#   mac/bauen.sh            -> dist/Freelight.app, for Apple and Intel processors
#   mac/bauen.sh test       -> also builds and runs the tests that need neither screen nor remote
#   ARCHS=arm64 mac/bauen.sh   only for one kind, twice as fast
# The app is signed "ad hoc", without an account at Apple: macOS then takes every new build for
# another app, and Input Monitoring and Accessibility have to be allowed again. If its switch in
# System Settings is on and it still does not work, remove Freelight from the list there first.
set -euo pipefail
cd "$(dirname "$0")/.."
export LC_ALL=en_US.UTF-8

VERSION=$(sed -n 's/^#define APP_VERSION L"\(.*\)"$/\1/p' src/common.h)
[ -n "$VERSION" ] || { echo "no APP_VERSION in src/common.h"; exit 1; }
FLAGS="-std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -mmacosx-version-min=12.0"
for a in ${ARCHS:-arm64 x86_64}; do FLAGS="$FLAGS -arch $a"; done
LIBS="-framework AppKit -framework ApplicationServices -framework Carbon -framework CoreVideo -framework IOKit -framework QuartzCore"
SHARED="src/hidpp.cpp src/presenter.cpp src/hid_key.cpp src/log.cpp src/settings.cpp src/ini_posix.cpp src/engine.cpp"
CORE="$SHARED src/hid_desc.cpp src/hid_mac.cpp"
LOGIC="mac/report.cpp mac/keys_mac.cpp mac/rules_mac.cpp"

# Compiles the files given, all at the same time.
OBJ=build/mac
mkdir -p "$OBJ" dist
compile() {
  local pids="" f p ok=0
  for f in "$@"; do
    case $f in *.mm) clang++ $FLAGS -fobjc-arc -c "$f" -o "$OBJ/$(basename "$f").o" & ;;
      *) clang++ $FLAGS -c "$f" -o "$OBJ/$(basename "$f").o" & ;; esac
    pids="$pids $!"
  done
  for p in $pids; do wait "$p" || ok=1; done
  return $ok
}
objects() { for f in "$@"; do echo "$OBJ/$(basename "$f").o"; done; }

# Everything in mac/ that is Objective-C++ belongs to the app.
APP="$CORE $LOGIC $(ls mac/*.mm)"
compile $APP
OUT=dist/Freelight.app
rm -rf "$OUT"
mkdir -p "$OUT/Contents/MacOS" "$OUT/Contents/Resources"
clang++ $FLAGS $(objects $APP) $LIBS -o "$OUT/Contents/MacOS/Freelight"
sed "s/@FREELIGHT_VERSION@/$VERSION/" mac/Info.plist > "$OUT/Contents/Info.plist"
bash mac/symbol.sh res/freelight-512.png "$OUT/Contents/Resources/Freelight.icns"
codesign --force --sign - "$OUT"
codesign --verify --strict "$OUT"
echo "built $OUT $VERSION ($(lipo -archs "$OUT/Contents/MacOS/Freelight"))"

if [ "${1:-}" = "test" ]; then
  T=build/mac/tests
  mkdir -p "$T"
  compile tests/test_*.mm tests/test_{presenter,nav,engine,linux}.cpp tests/mock_hid.cpp
  FRONT="$CORE $LOGIC $(ls mac/*.mm | grep -v main.mm)"
  for t in mac mac_overlay mac_wiring; do clang++ $FLAGS $(objects tests/test_$t.mm $FRONT) $LIBS -o "$T/$t"; done
  for t in engine linux; do clang++ $FLAGS $(objects tests/test_$t.cpp $CORE) $LIBS -o "$T/$t"; done
  clang++ $FLAGS $(objects tests/test_nav.cpp src/log.cpp) $LIBS -o "$T/nav"
  clang++ $FLAGS $(objects tests/test_presenter.cpp tests/mock_hid.cpp $SHARED) $LIBS -o "$T/presenter"
  pids="" bad=""
  run() { local n=$1${2:+-$2}; "$T/$1" ${2:-} >"$T/$n.txt" 2>&1 & pids="$pids $!:$n"; }
  for t in mac mac_overlay mac_wiring engine linux nav; do run $t; done
  for mode in bluetooth receiver quirky slow one; do run presenter $mode; done
  for p in $pids; do
    if wait "${p%%:*}"; then echo "ok      ${p#*:}"; else echo "FAILED  ${p#*:}, see $T/${p#*:}.txt"; bad=1; fi
  done
  [ -z "$bad" ]
fi
