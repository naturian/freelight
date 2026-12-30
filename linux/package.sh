#!/bin/bash
# Builds the package for the distribution it runs on, a .deb or an .rpm, with the compiler options of that distribution.
#   linux/package.sh [build folder] [jobs]        the package is then in <build folder>/packages
# Build the .deb on Ubuntu 24.04 and the .rpm on the oldest Fedora that is still cared for: they also run on newer ones, not on older ones.
# What it needs: linux/README.md, and dpkg-dev for a .deb, rpm-build for an .rpm.
set -euo pipefail
cd "$(dirname "$0")/.."
build=${1:-build-package}; jobs=${2:-$(nproc)}
. /etc/os-release
case " $ID ${ID_LIKE:-} " in
  *" debian "*)
    kind=deb
    export CXXFLAGS CFLAGS LDFLAGS DEB_BUILD_MAINT_OPTIONS=hardening=+all
    CXXFLAGS="$(dpkg-buildflags --get CXXFLAGS) $(dpkg-buildflags --get CPPFLAGS)"
    CFLAGS="$(dpkg-buildflags --get CFLAGS) $(dpkg-buildflags --get CPPFLAGS)"
    LDFLAGS=$(dpkg-buildflags --get LDFLAGS) ;;
  *" fedora "*)
    kind=rpm
    export CXXFLAGS CFLAGS LDFLAGS
    CXXFLAGS=$(rpm -E '%{?build_cxxflags}%{!?build_cxxflags:%{optflags}}')
    CFLAGS=$(rpm -E '%{?build_cflags}%{!?build_cflags:%{optflags}}')
    LDFLAGS=$(rpm -E '%{?build_ldflags}') ;;
  *) echo "No package for $ID" >&2; exit 1 ;;
esac
CXXFLAGS+=" -ffile-prefix-map=$PWD=."; CFLAGS+=" -ffile-prefix-map=$PWD=."
rm -rf "$build/packages"
cmake -B "$build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DFREELIGHT_PACKAGE=$kind
cmake --build "$build" -j"$jobs" --target freelight freelight-probe
(cd "$build" && cpack)
rm -rf "$build/packages/_CPack_Packages"
ls -l "$build"/packages/*."$kind"
