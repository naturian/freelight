#!/bin/bash
. $HOME/freelight-gnome/env.sh; : > $B/pids
bg() { l=$1; shift; setsid "$@" >$B/logs/$l.log 2>&1 </dev/null & echo $! >> $B/pids; }
bg bus dbus-daemon --session --address=$DBUS_SESSION_BUS_ADDRESS --nofork --nopidfile
sleep .3
gsettings set org.gnome.desktop.interface enable-animations true
gsettings set org.gnome.shell welcome-dialog-last-shown-version 99
gsettings set org.gnome.desktop.session idle-delay 0
gsettings set org.gnome.desktop.screensaver lock-enabled false
bg pw pipewire; bg wp wireplumber; sleep .5
SOPT="--headless"
bg shell env $SHELLENV gnome-shell --headless --wayland --wayland-display=freelight-g "$@"
tail -1 $B/pids > $B/shell.pid
