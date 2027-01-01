#!/bin/bash
# Builds Freelight.app on a Mac with nothing but the command line tools (xcode-select --install).
#   mac/bauen.sh            -> dist/Freelight.app, for Apple and Intel processors
#   mac/bauen.sh test       -> also builds and runs the tests that need neither screen nor remote
#   ARCHS=arm64 mac/bauen.sh   only for one kind, twice as fast
#   OUT=folder mac/bauen.sh    puts the app there instead. For a build that is only a try, let the name
#                              end in .noindex: macOS may otherwise find that copy later and open it
#                              instead of the real one.
# Without an account at Apple the app is signed "ad hoc": macOS then takes every new build for another
# app, and all permissions have to be given again. If its switch in System Settings is on and it still
# does not work, remove Freelight from the list there first. mac/zertifikat.sh makes a certificate of
# your own, once; builds signed with it keep their permissions.
set -euo pipefail
cd "$(dirname "$0")/.."
export LC_ALL=en_US.UTF-8

VERSION=$(sed -n 's/^#define APP_VERSION L"\(.*\)"$/\1/p' src/common.h)
[ -n "$VERSION" ] || { echo "no APP_VERSION in src/common.h"; exit 1; }
FLAGS="-std=c++17 -O2 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -mmacosx-version-min=12.0"
for a in ${ARCHS:-arm64 x86_64}; do FLAGS="$FLAGS -arch $a"; done
LIBS="-framework AppKit -framework ApplicationServices -framework Carbon -framework CoreMedia -framework CoreVideo -framework IOKit -framework IOSurface -framework QuartzCore"
LIBS="$LIBS -framework ServiceManagement"  # (ScreenCaptureKit is loaded while running, macOS 12.0 has none)
SHARED="src/hidpp.cpp src/presenter.cpp src/hid_key.cpp src/log.cpp src/settings.cpp src/ini_posix.cpp src/engine.cpp src/demo.cpp"
CORE="$SHARED src/hid_desc.cpp src/hid_mac.cpp src/report.cpp src/rules.cpp src/slide_watch.cpp"
LOGIC="mac/keys_mac.cpp mac/rules_mac.cpp"

# Compiles the files given, all at the same time.
OBJ=build/mac
DIR=${OUT:-dist}
mkdir -p "$OBJ" "$DIR"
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
BUNDLE=$DIR/Freelight.app
rm -rf "$BUNDLE"
mkdir -p "$BUNDLE/Contents/MacOS" "$BUNDLE/Contents/Resources"
clang++ $FLAGS $(objects $APP) $LIBS -o "$BUNDLE/Contents/MacOS/Freelight"
sed "s/@FREELIGHT_VERSION@/$VERSION/" mac/Info.plist > "$BUNDLE/Contents/Info.plist"
bash mac/symbol.sh res/freelight-512.png "$BUNDLE/Contents/Resources/Freelight.icns"
SIGNING="$HOME/.freelight-signing"
if [ -f "$SIGNING/signing.keychain-db" ]; then
  KEYCHAIN="$SIGNING/signing.keychain-db"
  security unlock-keychain -p "$(cat "$SIGNING/password")" "$KEYCHAIN"
  WHO=$(/usr/bin/openssl x509 -in "$SIGNING/certificate.pem" -noout -fingerprint -sha1 | sed 's/.*=//;s/://g')
  codesign --force --keychain "$KEYCHAIN" --sign "$WHO" "$BUNDLE"
else
  codesign --force --sign - "$BUNDLE"
fi
codesign --verify --strict "$BUNDLE"
echo "built $BUNDLE $VERSION ($(lipo -archs "$BUNDLE/Contents/MacOS/Freelight"))"

if [ "${1:-}" = "test" ]; then
  T=build/mac/tests
  mkdir -p "$T"
  MAC="mac mac_overlay mac_wiring mac_clock mac_breath mac_settings"
  compile tests/test_*.mm tests/test_{presenter,nav,steady,engine,linux,rules}.cpp tests/mock_hid.cpp
  FRONT="$CORE $LOGIC $(ls mac/*.mm | grep -v main.mm)"
  for t in $MAC; do clang++ $FLAGS $(objects tests/test_$t.mm $FRONT) $LIBS -o "$T/$t"; done
  for t in engine linux rules; do clang++ $FLAGS $(objects tests/test_$t.cpp $CORE) $LIBS -o "$T/$t"; done
  clang++ $FLAGS $(objects tests/test_nav.cpp src/log.cpp) $LIBS -o "$T/nav"
  clang++ $FLAGS $(objects tests/test_steady.cpp) $LIBS -o "$T/steady"
  clang++ $FLAGS $(objects tests/test_presenter.cpp tests/mock_hid.cpp $SHARED) $LIBS -o "$T/presenter"
  pids="" bad=""
  run() { local n=$1${2:+-$2}; "$T/$1" ${2:-} >"$T/$n.txt" 2>&1 & pids="$pids $!:$n"; }
  for t in $MAC engine linux rules nav steady; do run $t; done
  for mode in bluetooth receiver quirky slow one; do run presenter $mode; done
  for p in $pids; do
    if wait "${p%%:*}"; then echo "ok      ${p#*:}"; else echo "FAILED  ${p#*:}, see $T/${p#*:}.txt"; bad=1; fi
  done
  [ -z "$bad" ]
fi
