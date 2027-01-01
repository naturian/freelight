#!/bin/bash
# The settings window on a bare X server without a screen, with real keys: in the app, and with a made-up remote.
#   tests/nested/settings.sh <folder with freelight and test_qt_settings> [folder for pictures]
set -u
NEST=${NEST:-fenster} . "$(dirname "$0")/env.sh"
F=$1; SHOTS=${2:-$N/shots}; D=${D:-61}
mkdir -p "$SHOTS"
rm -rf "$XDG_CONFIG_HOME/freelight" "$XDG_STATE_HOME/freelight" "$XDG_CONFIG_HOME/autostart"
trap nest_stop EXIT
nest_start
bg x Xvfb :$D -screen 0 1920x1080x24 -nolisten tcp -noreset
export DISPLAY=:$D LANG=de_DE.UTF-8
for i in $(seq 50); do xprop -root >/dev/null 2>&1 && break; sleep 0.1; done
setxkbmap de
bg wm openbox
sleep 0.5
bad=0
yes() { if eval "$2"; then echo "ok    $1"; else echo "FAIL  $1"; bad=1; fi; }
shot() { import -window root "$SHOTS/$1.png"; }
window() { xdotool search --onlyvisible --name 'Freelight.*Einstellungen' 2>/dev/null | tail -1; }
ini() { grep -q "^$1" "$XDG_CONFIG_HOME/freelight/settings.ini"; }
key() { xdotool key --delay 60 "$@"; sleep 0.4; }

bg app "$F/freelight"
sleep 2
w=$(window)
yes "the first start opens the window" '[ -n "$w" ]'
shot settings-app
key ctrl+Tab
sleep 1.2
yes "Ctrl+Tab: the next page, and it is remembered" 'ini Pane=1 || ini SettingsTab=1'
key ctrl+Tab ctrl+Tab ctrl+Tab
sleep 0.5; shot settings-app-general
key Escape
yes "Esc leaves it open" '[ -n "$(window)" ]'
key ctrl+w
yes "Ctrl+W closes it, and the app goes on" '[ -z "$(window)" ] && kill -0 "$(pid app)"'
"$F/freelight"; sleep 0.6
yes "started again it is there again" '[ -n "$(window)" ]'
p=$(pid app); key ctrl+q
yes "Ctrl+Q ends the app" 'gone "$p"'

said() { grep -q -- "$1" "$N/log/show.log"; }
SHOW=1 bg show stdbuf -oL "$F/test_qt_settings"
sleep 1.2
shot settings-remote
# With the keyboard: from the page to the choice of the button, there to "Zurück & Weiter", then down to "Weiter, kurz drücken" and to
# the last entry of its list, the own key.
key Tab Right
shot settings-paging
key Tab Tab Tab Tab
key End
sleep 0.3; shot settings-waits
key ctrl+shift+z
yes "an own key by its place on the German keyboard" 'said "next: Strg + Umschalt + Z"'
shot settings-ownkey
key Escape
[ -n "${VERBOSE:-}" ] && cat "$N/log/show.log"
[ $bad = 0 ] && echo "all good"
exit $bad
