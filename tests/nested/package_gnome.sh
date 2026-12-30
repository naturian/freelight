#!/bin/bash
# Part of package.sh: does GNOME Shell find the extension of the installed package, and does the installed app then draw with it?
set -u
WITHOUT=1 ENABLED=  # no copy of the extension from the worktree, and none switched on
export WITHOUT
NEST=package . "$(dirname "$0")/gnome_env.sh"
trap nest_stop EXIT
rm -rf "$XDG_CONFIG_HOME/freelight" "$XDG_STATE_HOME/freelight"
LOG=$XDG_STATE_HOME/freelight/freelight.log
nest_start tray
shell_start --virtual-monitor 1920x1080
info() { gdbus call --session -d org.gnome.Shell -o /org/gnome/Shell -m org.gnome.Shell.Extensions.GetExtensionInfo "$UUID"; }
yes "GNOME knows it, from the package" 'info | grep -q "/usr/share/gnome-shell/extensions/$UUID"'
bg app freelight --background
for i in $(seq 100); do grep -q "gnome: no extension" "$LOG" 2>/dev/null && break; sleep 0.1; done
yes "it is there and off, and the app says so" 'grep -q "no extension: switched off" "$LOG"'
gnome-extensions enable $UUID 2>/dev/null || gdbus call --session -d org.gnome.Shell -o /org/gnome/Shell -m org.gnome.Shell.Extensions.EnableExtension $UUID >/dev/null
for i in $(seq 50); do grep -q "gnome: the extension is there" "$LOG" && break; sleep 0.1; done
yes "switched on, it answers the app" 'grep -q "gnome: the extension is there" "$LOG"'
freelight --quit; sleep 0.5
bg demo freelight --background --demo=spotlight; sleep 2
yes "the installed app draws a spotlight" '[ "$(light | cut -d" " -f1)" = spotlight ] && js "return !!layer()?.visible" | grep -q true'
shot package
sleep 5
yes "... and nothing is left of it" 'none_left'
freelight --quit
yes "no error in GNOME" '! grep -i "freelight" "$N/log/gnome.log" | grep -i -E "error|fail|TypeError"'
[ $bad = 0 ] && echo "all good" || { cat "$LOG"; info; tail -20 "$N/log/gnome.log"; }
exit $bad
