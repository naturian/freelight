#!/bin/bash
# Installs a package, looks at what is there, starts the app on an X server without a screen and in GNOME Shell, and removes it again.
# Only for a container or chroot, as root: it installs and removes packages of the distribution, too.
#   tests/nested/package.sh <the .deb, .rpm or .pkg.tar.zst> [gnome]       gnome: also starts GNOME Shell, which is a large download
set -u
FILE=$(realpath "$1"); GNOME=${2:-}
HERE=$(cd "$(dirname "$0")" && pwd)
[ "$(id -u)" = 0 ] || { echo "As root, and only where nothing can be broken"; exit 1; }
[ -z "${WSL_DISTRO_NAME:-}${DISPLAY:-}${WAYLAND_DISPLAY:-}" ] || { echo "Not on a computer somebody uses"; exit 1; }
bad=0
yes() { if eval "$2"; then echo "ok    $1"; else echo "FAIL  $1    ($2)"; bad=1; fi; }
export DEBIAN_FRONTEND=noninteractive LC_ALL=C.UTF-8
EXT=/usr/share/gnome-shell/extensions/freelight@naturian.github.io
case $FILE in
  *.deb)
    apt-get update -q >/dev/null
    add() { apt-get install -y -q --no-install-recommends "$@"; }
    del() { apt-get purge -y -q freelight; }
    files() { dpkg -L freelight; }
    check() { dpkg --verify freelight | grep -v -E " /usr/share/(doc|man)/"; }  # images for containers leave those out
    tools="xvfb openbox xdotool imagemagick x11-utils procps dbus dbus-bin python3-dbus python3-gi libglib2.0-bin desktop-file-utils appstream"
    shell="gnome-shell gsettings-desktop-schemas" ;;
  *.pkg.tar.zst)
    pacman -Syu --noconfirm >/dev/null 2>&1
    add() { if [ -e "$1" ]; then pacman -U --noconfirm "$1"; else pacman -S --needed --noconfirm "$@"; fi; }
    del() { pacman -Rn --noconfirm freelight; }
    files() { pacman -Qlq freelight; }
    check() { pacman -Qkkq freelight 2>/dev/null | grep -v -E " /usr/share/(doc|man)(/|$)"; }
    tools="xorg-server-xvfb openbox xdotool imagemagick xorg-xprop procps-ng dbus python-dbus python-gobject glib2 desktop-file-utils appstream"
    shell="gnome-shell" ;;
  *.rpm) if command -v zypper >/dev/null; then
    add() { zypper -n install --no-recommends --allow-unsigned-rpm "$@"; }
    del() { zypper -n remove freelight; }
    files() { rpm -ql freelight; }
    check() { rpm -V freelight | grep -v " d "; }
    tools="xorg-x11-server-Xvfb openbox xdotool ImageMagick xprop procps dejavu-fonts dbus-1-daemon python3 python3-dbus-python python3-gobject glib2-tools desktop-file-utils AppStream util-linux"
    shell="gnome-shell"
  else
    add() { dnf install -y -q --setopt=install_weak_deps=False "$@"; }
    del() { dnf remove -y -q freelight; }
    files() { rpm -ql freelight; }
    check() { rpm -V freelight; }
    tools="xorg-x11-server-Xvfb openbox xdotool ImageMagick xprop procps-ng dbus-daemon python3-dbus python3-gobject-base glib2 desktop-file-utils appstream util-linux"
    shell="gnome-shell"
  fi ;;
esac
log=$(mktemp)

echo "--- installing, with nothing but what it asks for"
yes "it installs" 'add "$FILE" >"$log" 2>&1 || { cat "$log"; false; }'
yes "nothing complains" '! grep -i -E "freelight.*(error|warn)|scriptlet|dependency problems" "$log"'
yes "all files are there" '[ -z "$(check)" ] && files | grep -q "^/usr/lib/udev/rules.d/70-freelight.rules$"'
yes "everybody may read them, and nobody else changes them" \
  '[ -z "$(files | while read -r f; do [ -e "$f" ] && find "$f" -maxdepth 0 \( ! -perm -a+r -o -perm /022 -o -type d ! -perm -a+x \) ! -type l; done)" ]'
yes "the program finds its libraries" '! ldd /usr/bin/freelight | grep "not found"'
for way in xcb wayland; do
  plugin=$(find /usr/lib* -path "*qt6/plugins/platforms/libq$way*.so" | head -1)
  yes "Qt can do $way: ${plugin##*/}" '[ -n "$plugin" ] && ! ldd "$plugin" | grep "not found"'
done
yes "... and has windows there" 'find /usr/lib* -path "*qt6/plugins/wayland-shell-integration/libxdg-shell.so" | grep -q .'
yes "no path of the build" '! grep -a -q -E "/root/|/w/src|/__w/" /usr/bin/freelight'
yes "without a desktop it says so" 'env -u XDG_RUNTIME_DIR freelight 2>&1 | grep -q "needs a desktop"'

echo "--- as a user, on an X server"
add $tools >"$log" 2>&1 || { tail -5 "$log"; bad=1; }
yes "the entry for the menu" 'desktop-file-validate /usr/share/applications/freelight.desktop && grep -q "^Exec=/usr/bin/freelight$" /usr/share/applications/freelight.desktop'
yes "the entry for the software centre" 'appstreamcli validate --no-net /usr/share/metainfo/io.github.naturian.freelight.metainfo.xml >"$log" 2>&1 || { cat "$log"; false; }'
if command -v udevadm >/dev/null && udevadm verify --help >/dev/null 2>&1; then
  yes "udev understands the rule" 'udevadm verify --resolve-names=never /usr/lib/udev/rules.d/70-freelight.rules >"$log" 2>&1 || { cat "$log"; false; }'
fi
id tester >/dev/null 2>&1 || useradd -m -s /bin/bash tester
cp -r "$HERE/.." /home/tester/tests && chown -R tester /home/tester/tests
as_user() { env -u LC_ALL su tester -c "cd; export D=${D:-31}; $*"; }
yes "app.sh" 'as_user "NOLOG=1 bash tests/nested/app.sh /usr/bin" >"$log" 2>&1; grep -q "^all good" "$log" || { grep -v "^ok" "$log"; false; }'

if [ "$GNOME" = gnome ]; then
  echo "--- in GNOME Shell"
  add $shell >"$log" 2>&1 || { tail -5 "$log"; bad=1; }
  gnome-shell --version
  yes "the extension" 'as_user "bash tests/nested/package_gnome.sh" >"$log" 2>&1; cat "$log"; grep -q "^all good" "$log"'
fi

echo "--- removing"
yes "it goes" 'del >"$log" 2>&1 || { cat "$log"; false; }'
yes "nothing is left" '[ -z "$(find /usr /etc /var/lib -iname "*freelight*" ! -path "/var/lib/dpkg/*" ! -path "*/dnf/*" 2>/dev/null)" ]'
[ $bad = 0 ] && echo "all good"
exit $bad
