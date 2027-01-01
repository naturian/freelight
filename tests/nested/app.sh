#!/bin/bash
# The app on a bare X server without a screen: tray, notifications, one instance, sleep, another user, a crash. Says what happens.
#   tests/nested/app.sh <folder with the program freelight> [folder for pictures]
# Built with -DFREELIGHT_LOG=ON. NOLOG=1: for one without, as in the packages. Then it leaves out what only the log says.
set -u
NEST=${NEST:-grund} . "$(dirname "$0")/env.sh"
F=$1/freelight; SHOTS=${2:-$N/shots}; D=${D:-21}
mkdir -p "$SHOTS"
rm -rf "$XDG_CONFIG_HOME/freelight" "$XDG_STATE_HOME/freelight" "$XDG_CONFIG_HOME/autostart"
trap nest_stop EXIT
nest_start
bg x Xvfb :$D -screen 0 1920x1080x24 -nolisten tcp -noreset
export DISPLAY=:$D
for i in $(seq 50); do xprop -root >/dev/null 2>&1 && break; sleep 0.1; done
bg wm openbox
sleep 0.5
bad=0
yes() { if eval "$2"; then echo "ok    $1"; else echo "FAIL  $1"; bad=1; fi; }
heard() { grep -q -- "$1" "$N/log/desk.log"; }
logged() { [ -n "${NOLOG:-}" ] || grep -q -- "$1" "$XDG_STATE_HOME/freelight/freelight.log"; }
app() { pgrep -P "$(pid app)"; }  # the one behind the guard
shot() { import -window root "$SHOTS/$1.png"; }

export LANG=de_DE.UTF-8
# As an earlier version has left it.
[ -n "${NOLOG:-}" ] && mkdir -p "$XDG_STATE_HOME/freelight" && echo old >"$XDG_STATE_HOME/freelight/freelight.log"
bg app "$F"
sleep 2.5
shot app-first
yes "the first start says hello" 'heard "notice: Freelight läuft"'
yes "no tray yet, so no icon" '! heard "tray: an icon"'
desk tray; sleep 1
yes "the tray comes later" 'heard "tray: an icon"'
desk menu
yes "the menu is there" 'heard "menu:   Freelight beenden"'
"$F"; yes "a second start only tells the first" '[ $? = 0 ] && logged "running already"'
before=$(app)
desk click Effekte pausieren; desk menu
yes "paused from the menu" 'grep -q "^Paused=1" "$XDG_CONFIG_HOME/freelight/settings.ini"'
desk click Effekte pausieren
desk click Beim Anmelden starten
yes "starts at login" 'grep -q "^Exec=.*--background" "$XDG_CONFIG_HOME/autostart/freelight.desktop"'
desk click Leicht halten '>' Laserpunkt
sleep 0.6
yes "another effect from the menu" 'grep -q "^LightPress=laser" "$XDG_CONFIG_HOME/freelight/settings.ini"'
desk sleep 1; WAIT=2 desk sleep 0
yes "awake again" 'logged "awake again"'
desk active 0; yes "another user: everything is let go of" 'logged "another user has the screen"'
desk active 1; yes "... and back" 'logged "the screen is ours again" && { [ -n "${NOLOG:-}" ] || [ "$(grep -c "presenter: resumed" "$XDG_STATE_HOME/freelight/freelight.log")" = 2 ]; }'
p=$(pid app); kill -SEGV "$(app)"; gone "$p"
yes "a crash in the first minute: cleaned up, and not started again" 'logged "ended in the middle" && ! kill -0 "$(pid app)" 2>/dev/null'
yes "nothing of it is left on the bus" '! "$F" --quit'

bg app "$F" --background
sleep 1.5
yes "at login no window" '! xdotool search --onlyvisible --name Freelight >/dev/null 2>&1'
"$F"; sleep 0.8
yes "started again: the settings" 'xdotool search --onlyvisible --name Freelight >/dev/null'
shot app-settings
p=$(pid app); kill -TERM "$p"
yes "told to go, it goes" 'gone "$p" && { [ -n "${NOLOG:-}" ] || [ "$(tail -1 "$XDG_STATE_HOME/freelight/freelight.log" | cut -d" " -f2-)" = "Freelight exiting" ]; }'
bg app "$F" --background
sleep 1.5
p=$(pid app); "$F" --quit
yes "--quit ends it" 'gone "$p"'
bg app "$F" --background; sleep 1.5
"$F" --quit; bg app "$F" --background; sleep 1.5
yes "--quit waits for the end: started again at once, it is there" '[ -n "$(app)" ]'
# The first one is busy with ending: it has the name still, but does not answer any more. Played by stopping it for a while.
p=$(pid app); c=$(app); kill -STOP "$c"
bg app "$F" --background; sleep 4
kill -TERM "$p"; kill -CONT "$c"; gone "$p"; sleep 1.5
yes "a second one waits until the first has ended, and stays" 'logged "is just ending" && [ -n "$(app)" ]'
p=$(pid app); "$F" --quit; gone "$p"
bg app "$F" --background
sleep 1.5
kill "$(pid x)"; p=$(pid app)
yes "the X server goes: so do we" 'gone "$p"'
[ -n "${NOLOG:-}" ] && yes "it keeps no log, and the one of an earlier version is gone" '[ ! -e "$XDG_STATE_HOME/freelight" ]'
[ -n "${VERBOSE:-}" ] && { cat "$N/log/desk.log" "$N/log/app.log"; [ -n "${NOLOG:-}" ] || cat "$XDG_STATE_HOME/freelight/freelight.log"; }
[ $bad = 0 ] && echo "all good"
exit $bad
