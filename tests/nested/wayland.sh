#!/bin/bash
# The app inside KWin and GNOME Shell without a screen: does it choose the right desktop, does it start, show its window and end?
#   tests/nested/wayland.sh kde|gnome <folder with the program freelight> [folder for pictures]
set -u
what=$1; F=$2/freelight
NEST=${NEST:-grund} . "$(dirname "$0")/env.sh"
SHOTS=${3:-$N/shots}; mkdir -p "$SHOTS"
rm -rf "$XDG_CONFIG_HOME/freelight" "$XDG_STATE_HOME/freelight"
trap nest_stop EXIT
export XDG_SESSION_TYPE=wayland LANG=de_DE.UTF-8
W=freelight-$NEST
rm -f "$XDG_RUNTIME_DIR/$W"*
if [ "$what" = kde ]; then
  export XDG_CURRENT_DESKTOP=KDE KDE_FULL_SESSION=true KDE_SESSION_VERSION=5
  nest_start tray
  bg kwin kwin_wayland --virtual --width 1920 --height 1080 --socket $W --no-lockscreen --no-kactivities
else
  export XDG_CURRENT_DESKTOP=ubuntu:GNOME GSK_RENDERER=cairo
  nest_start
  gsettings set org.gnome.shell welcome-dialog-last-shown-version 99
  gsettings set org.gnome.desktop.screensaver lock-enabled false
  bg gnome gnome-shell --headless --wayland --no-x11 --wayland-display=$W --virtual-monitor 1920x1080
fi
for i in $(seq 150); do [ -S "$XDG_RUNTIME_DIR/$W" ] && break; sleep 0.1; done
sleep 2
export WAYLAND_DISPLAY=$W QT_QPA_PLATFORM=wayland
bad=0
yes() { if eval "$2"; then echo "ok    $1"; else echo "FAIL  $1"; bad=1; fi; }
L=$XDG_STATE_HOME/freelight/freelight.log
bg app "$F"
sleep 3
if [ "$what" = kde ]; then grim "$SHOTS/app-kde.png" 2>/dev/null; fi
yes "it runs" 'kill -0 "$(pid app)"'
yes "the right desktop is tried" 'grep -q "desktop: $what" "$L"'
"$F" --quit; sleep 0.7
yes "it ends" '[ "$(tail -1 "$L" | cut -d" " -f2-)" = "Freelight exiting" ]'
bg app "$F" --background
sleep 1.5
kill -KILL "$(pid $([ "$what" = kde ] && echo kwin || echo gnome))"
gone "$(pid app)"
yes "the desktop dies: we are gone, and the guard has cleaned up" '! kill -0 "$(pid app)" 2>/dev/null && grep -q "ended in the middle\|Freelight exiting" "$L"'
[ -n "${VERBOSE:-}" ] && { cat "$L"; tail -5 "$N/log/app.log"; tail -5 "$N/log/desk.log"; }
[ $bad = 0 ] && echo "all good"
exit $bad
