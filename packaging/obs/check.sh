#!/bin/bash
# Is the version of src/common.h in every file of this folder that names it?   packaging/obs/check.sh [new version: writes it first]
set -eu
cd "$(dirname "$0")"
v=${1:-$(sed -n 's/^#define APP_VERSION L"\(.*\)"$/\1/p' ../../src/common.h)}
if [ -n "${1:-}" ]; then
  sed -i "s/^\(Version: *\).*/\1$v/" freelight.spec freelight.dsc
  sed -i "s/^pkgver=.*/pkgver=$v/" PKGBUILD
  sed -i "1s/(.*)/($v)/; s/^\( -- .*>  \).*/\1$(date -Ru)/" debian.changelog
fi
bad=0
grep -q "^Version: *$v$" freelight.spec || { echo "freelight.spec: not $v"; bad=1; }
grep -q "^Version: *$v$" freelight.dsc || { echo "freelight.dsc: not $v"; bad=1; }
grep -q "^pkgver=$v$" PKGBUILD || { echo "PKGBUILD: not $v"; bad=1; }
head -1 debian.changelog | grep -q "($v)" || { echo "debian.changelog: not $v"; bad=1; }
[ "$(sed -n 's/^Build-Depends: //p' freelight.dsc)" = "$(sed -n 's/^Build-Depends: //p' debian.control)" ] ||
  { echo "Build-Depends: freelight.dsc and debian.control differ"; bad=1; }
[ $bad = 0 ] && echo "ok    $v"
exit $bad
