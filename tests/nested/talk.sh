#!/bin/bash
# A small talk with the real program, real LibreOffice Impress and a played remote (tests/played_remote.cpp), on two screens inside a desktop
# without a screen: start, next, back, all effects, message, Esc, the clock, the end. What the remote does by itself and what Freelight types
# and clicks goes through the kernel (/dev/uinput), as with a real one.
#   tests/nested/talk.sh <build folder> x11|kde|gnome [folder for pictures] [console|clock|settings|crash]
# console: with Impress's own presenter console on the first screen. clock: without it, so there is room for our clock. settings:
# no Impress, but the settings window: its previews while the mouse holds a slider. crash: the program is killed in the middle
# of the show. All if none is named.
# Run it alone: every desktop here reads the same made-up devices. Needs LibreOffice Impress, ImageMagick, that you may open /dev/uinput and
# /dev/input/event*, and what the other tests of that desktop need. x11: $COMPOSITOR=picom (else: none).
set -u
B=$(cd "$1" && pwd); what=$2
export NEST=${NEST:-talk-$what}
. "$(dirname "$0")/gnome_env.sh" 2>/dev/null; unset XDG_CURRENT_DESKTOP XDG_SESSION_TYPE GSETTINGS_BACKEND
SHOTS=${3:-$N/shots}; mkdir -p "$SHOTS" "$N/tmp"; SHOTS=$(cd "$SHOTS" && pwd); export TMPDIR=$N/tmp
PARTS=${4:-console clock settings crash}
D=${D:-29}
trap nest_stop EXIT
# What KWin allows is in these files, and it keeps a list of them that it does not renew when only their content has changed.
rm -f "$XDG_DATA_HOME"/applications/test-*.desktop "$XDG_CACHE_HOME"/ksycoca5*
prlimit --core=1:1 --pid $$ 2>/dev/null  # one byte: the kernel then keeps no memory of what crashes in here
export LANG=de_DE.UTF-8
W=1280 H=720                              # of each screen
COLOURS=(- a03030 30a030 3030a0 a0a030 a030a0)  # of the slides, see slides.sh
F=$B/freelight_played

# ---- the three desktops: begin, bridge NODES (for what the desktop does not read by itself), picture FILE (both screens side by side)
begin_x11() {
  {
    for s in Device:card:'Driver "dummy"':'VideoRam 256000' Monitor:monitor:'HorizSync 5-1000':'VertRefresh 5-200':'Modeline "1280x720" 74.25 1280 1390 1430 1650 720 725 730 750'; do
      IFS=: read -ra p <<<"$s"; echo "Section \"${p[0]}\""; echo "Identifier \"${p[1]}\""; printf '%s\n' "${p[@]:2}"; echo EndSection
    done
    printf '%s\n' 'Section "Screen"' 'Identifier "screen"' 'Device "card"' 'Monitor "monitor"' 'DefaultDepth 24' 'SubSection "Display"' 'Depth 24' \
      'Modes "1280x720"' 'Virtual 2560 720' EndSubSection EndSection 'Section "InputClass"' 'Identifier "all"' 'MatchDevicePath "/dev/input/event*"' \
      'Driver "libinput"' 'Option "AccelProfile" "flat"' EndSection 'Section "ServerFlags"' 'Option "DontVTSwitch" "true"' EndSection
  } >"$N/xorg.conf"
  nest_start tray
  bg x /usr/lib/xorg/Xorg :$D -config "$N/xorg.conf" -logfile "$N/log/xorg.log" -noreset -nolisten tcp -novtswitch -sharevts
  export DISPLAY=:$D
  for i in $(seq 80); do xprop -root >/dev/null 2>&1 && break; sleep 0.1; done
  xrandr --output DUMMY0 --mode 1280x720 --pos 0x0 --primary
  xrandr --addmode DUMMY1 1280x720; xrandr --output DUMMY1 --mode 1280x720 --pos 1280x0
  xrandr >/dev/null  # asks for the screens anew; without it Impress may know of only one
  bg wm openbox; sleep 0.5
  [ "${COMPOSITOR:-picom}" = none ] || bg comp picom --backend xrender --config /dev/null
  sleep 0.7
}
bridge_x11() { :; }  # this X server reads them
picture_x11() { import -window root "$1"; }

begin_kde() {
  export XDG_SESSION_TYPE=wayland XDG_CURRENT_DESKTOP=KDE KDE_FULL_SESSION=true KDE_SESSION_VERSION=5 WAYLAND_DISPLAY=freelight-$NEST QT_QPA_PLATFORM=wayland
  local n; for n in freelight_played test_qt_layer; do
    [ -f "$XDG_DATA_HOME/applications/test-$n.desktop" ] || printf '[Desktop Entry]\nType=Application\nName=%s\nExec=%s\nNoDisplay=true\n%s\n%s\n' $n "$B/$n" \
      X-KDE-DBUS-Restricted-Interfaces=org.kde.KWin.ScreenShot2 X-KDE-Wayland-Interfaces=org_kde_kwin_fake_input >"$XDG_DATA_HOME/applications/test-$n.desktop"
  done
  nest_start tray
  bg kwin kwin_wayland --virtual --width $W --height $H --output-count 2 --socket "$WAYLAND_DISPLAY" --no-lockscreen --no-kactivities
  for i in $(seq 100); do [ -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY" ] && break; sleep 0.1; done
  sleep 1.5
}
bridge_kde() { bg bridge "$B/test_qt_layer" bridge "$@"; }
picture_kde() {
  "$B/test_qt_layer" shot Virtual-0 "$N/tmp/0.png" && "$B/test_qt_layer" shot Virtual-1 "$N/tmp/1.png" && im convert "$N/tmp/0.png" "$N/tmp/1.png" +append "$1"
}

begin_gnome() {
  export XDG_SESSION_TYPE=wayland XDG_CURRENT_DESKTOP=ubuntu:GNOME GSETTINGS_BACKEND=keyfile
  nest_start tray; shell_start --virtual-monitor ${W}x$H --virtual-monitor ${W}x$H
  screens 0,0,1,0 $W,0,1,1 >/dev/null
}
bridge_gnome() { bg bridge python3 -u "$HERE/gnome_bridge.py" "$@"; }
picture_gnome() { js "await shot('$1', false)" >/dev/null; }

# place X Y: the mouse, wherever it was
place_x11() { remote "mouse -5000 5000" "mouse $1 $(($2 + 1 - H))"; }
place_kde() { place_x11 "$@"; }
place_gnome() { js "Main.overview.hide(); await wait(400); move($1, $2)" >/dev/null; }

# Esc from a keyboard that is not ours, so it is still there when the program is gone.
esc_x11() { xdotool key Escape; }
esc_kde() { echo "key 1" | "$B/test_qt_layer" play; }
esc_gnome() { js 'await key(Clutter.KEY_Escape)' >/dev/null; }

# ---- what is done and seen
yes() { if eval "$2"; then echo "ok    $1"; else echo "FAIL  $1"; bad=1; return 1; fi; }
remote() { local i; for i in "$@"; do echo "$i" >&8; sleep 0.12; done; }
L=$XDG_STATE_HOME/freelight/freelight.log
logged() { grep -q -- "$1" "$L"; }
now=
# Without a picture there is nothing to look at, least of all an old one.
shot() { now=$SHOTS/$what-$part-$1.png; rm -f "$now"; "picture_$what" "$now"; [ -s "$now" ] || { echo "FAIL  no picture: $1"; bad=1; }; }
im() { "$@" 2>/dev/null || "$@" 2>/dev/null || "$@"; }  # it gives up when the clock of a virtual machine jumps
at() { im convert "$now[1x1+$1+$2]" -alpha off -depth 8 -format '%[hex:u.p{0,0}]' info: | tr A-F a-f; }
like() {  # like COLOUR X Y [PERCENT]: is it that, dimmed to so many percent?
  python3 - "$(at "$2" "$3")" "$1" "${4:-100}" <<'P'
import sys
a, b = (bytes.fromhex(s[:6]) for s in sys.argv[1:3])
sys.exit(len(a) < 3 or len(b) < 3 or any(abs(x - y * int(sys.argv[3]) / 100) > 5 for x, y in zip(a, b)))
P
}
slide() { local n; for n in 1 2 3 4 5; do like ${COLOURS[$n]} $((S + 1240)) 690 && { echo $n; return; }; done; echo none; }
# A corner of the slides, away from every effect, and their middle.
shown() { for i in $(seq 25); do shot "$2"; [ "$(slide)" = "$1" ] && return; sleep 0.2; done; echo "      it is slide $(slide)"; false; }
differs() { [ "$(compare -metric AE -fuzz 2% -extract "$3" "$1" "$2" null: 2>&1 | cut -d. -f1)" -gt "${4:-200}" ]; }

impress() {  # impress CONSOLE(true|false)
  rm -rf "$N/lo" "$N/.~lock"*; mkdir -p "$N/lo/user" "$N/home"
  "$HERE/slides.sh" "$N/talk.fodp"
  local item='<item oor:path="/org.openoffice.%s"><prop oor:name="%s" oor:op="fuse"><value>%s</value></prop></item>\n'
  {
    echo '<?xml version="1.0" encoding="UTF-8"?><oor:items xmlns:oor="http://openoffice.org/2001/registry" xmlns:xs="http://www.w3.org/2001/XMLSchema" xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance">'
    printf "$item" Office.Common/Misc ShowTipOfTheDay false Office.Common/Misc FirstRun false Setup/Product ooSetupLastVersion 24.2 \
      Office.Impress/Misc/Start EnablePresenterScreen "$1"
    echo '</oor:items>'
  } >"$N/lo/user/registrymodifications.xcu"
  bg office env HOME="$N/home" SAL_USE_VCLPLUGIN=gtk3 GDK_BACKEND=$([ $what = x11 ] && echo x11 || echo wayland) \
    soffice "-env:UserInstallation=file://$N/lo" --norestore --nologo --nofirststartwizard --impress "$N/talk.fodp"
}
app() {  # app TEXT: with these settings
  rm -rf "$XDG_CONFIG_HOME/freelight" "$XDG_STATE_HOME/freelight"; mkdir -p "$XDG_CONFIG_HOME/freelight"
  INI=$XDG_CONFIG_HOME/freelight/settings.ini
  printf '[Behaviour]\nWelcomed=1\n%b' "$1" >"$INI"
  rm -f "$N/played"; mkfifo "$N/played"; exec 8<>"$N/played"
  PLAYED=$N/played bg app env $([ $part = clock ] && echo BLUETOOTH=1) "$F" --background
  for i in $(seq 60); do grep -q "listening to hidraw1" "$L" 2>/dev/null && break; sleep 0.1; done
  sleep 1
  local d nodes=(); for d in /sys/class/input/event*; do
    case $(cat "$d/device/name") in Freelight*|Logitech*|Somebody*) nodes+=("/dev/input/$(basename "$d")");; esac
  done
  "bridge_$what" "${nodes[@]}"
  sleep 1.5
}
start_show() {  # by the action button. S: where the slides are
  local i s; remote action
  for i in $(seq 40); do
    sleep 0.4; shot start
    for s in 0 $W; do like ${COLOURS[1]} $((s + 1240)) 690 && like ${COLOURS[1]} $((s + 20)) 300 && { S=$s; sleep 1.5; shot start; return 0; }; done
  done
  S=$W; false
}
over() { for i in $(seq 25); do shot "$1"; like ${COLOURS[$2]} $((S + 1240)) 690 && like ${COLOURS[$2]} $((S + 1240)) 30 || return 0; sleep 0.2; done; false; }

talk() {
  part=$1 bad=0
  echo "== $what, $part"
  "begin_$what"
  impress $([ $part = console ] && echo true || echo false)
  app '[Buttons]\nLightPress=spotlight\nAction=startshow\n[Talk]\nTimer=1\nMinutes=20\n'
  for i in $(seq 60); do sleep 0.5; shot office; [ "$(im convert "$now" -scale 64x18! -unique-colors -format '%w' info:)" -gt 30 ] && break; done; sleep 3; shot office
  yes "the remote is there" 'logged "presenter: connected to"'
  yes "its button starts the show" start_show
  [ $part = clock ] && { talk_clock; talk_end; return; }
  [ $part = crash ] && { talk_crash; return; }

  remote next; yes "next, by the remote itself" 'shown 2 next'
  remote next; yes "... and again" 'shown 3 next2'
  remote back; yes "back" 'shown 2 back'
  cp "$now" "$N/tmp/plain.png"
  sleep 3; remote "light 1"; sleep 0.7; shot spotlight
  yes "held lightly: the spotlight, in the middle of the slides" 'like ${COLOURS[2]} $((S + 1240)) 690 28 && like ${COLOURS[2]} $((S + 640)) 500'
  remote "move 300 120 400"; sleep 0.8; shot spotlight-moved
  yes "... it goes with the hand" 'like ${COLOURS[2]} $((S + 940)) 620 && like ${COLOURS[2]} $((S + 640)) 500 28'
  remote "hard 1"; sleep 0.6; shot laser
  yes "pressed hard: the laser, and nothing is dark" 'like ${COLOURS[2]} $((S + 1240)) 690 && differs "$now" "$N/tmp/plain.png" 60x60+$((S + 910))+450 100'
  remote "hard 0" "light 0"; sleep 1; shot laser-after
  yes "let go: nothing is left" '! differs "$now" "$N/tmp/plain.png" ${W}x$H+$S+0 0'

  printf '[Behaviour]\nWelcomed=1\n[Buttons]\nAction=startshow\nBackDouble=magnifier\nNextDouble=draw\nNextHold=endshow\n[Talk]\nTimer=1\nMinutes=20\n' >"$INI"; sleep 3
  remote back back; sleep 0.5; shot message
  yes "pressed twice: a message, and the same slide" '[ "$(slide)" = 2 ] && differs "$now" "$N/tmp/plain.png" 400x120+$((S + 440))+580 2000'
  sleep 2; remote "light 1" "move -200 -200 300"; sleep 1.2; shot magnifier
  yes "the magnifier" 'like ${COLOURS[2]} $((S + 1240)) 690 && differs "$now" "$N/tmp/plain.png" 340x340+$((S + 270))+0 3000'
  remote next; sleep 1.8; shot magnifier-next; cp "$now" "$N/tmp/lens.png"
  remote "light 0"; sleep 0.8; shown 3 magnifier-after; cp "$now" "$N/tmp/plain.png"
  # In the upper part of the lens there is only the colour of the slide.
  yes "... shows the next slide, too" 'differs "$N/tmp/lens.png" "$now" 340x340+$((S + 270))+0 3000 && now=$N/tmp/lens.png && like ${COLOURS[3]} $((S + 440)) 100 && like ${COLOURS[3]} $((S + 1240)) 690'
  remote next next; sleep 2
  draw() { remote "light 1" "move -300 0 200"; sleep 0.3; remote "move 250 150 400"; sleep 0.5; remote "move 200 -100 300"; sleep 0.5; remote "light 0"; sleep 0.8; }
  draw; shot pen
  yes "the pen: it stays" '[ "$(slide)" = 3 ] && differs "$now" "$N/tmp/plain.png" ${W}x$H+$S+0 800'
  remote "key 1"; sleep 1; shot pen-esc
  if [ $what = x11 ]; then  # there everybody gets it, as on Windows
    yes "Esc clears the drawing and ends the show" 'over pen-esc 3'
    yes "... it is started again, without the drawing" start_show
    remote next; sleep 1.5; remote next; shown 3 pen-again
  else
    yes "Esc clears the drawing, and the show goes on" '! differs "$now" "$N/tmp/plain.png" ${W}x$H+$S+0 0'
  fi
  draw; shot pen2; remote next; yes "typed by us: the next slide" 'shown 4 pen-next'; sleep 0.6; shot pen-next; cp "$now" "$N/tmp/pen-next.png"
  sleep 1; shot pen-next2; yes "... and the drawing is gone" '! differs "$now" "$N/tmp/pen-next.png" ${W}x$H+$S+0 0 && differs "$SHOTS/$what-$part-pen2.png" "$now" 200x200+$((S + 600))+300 200'
  draw; shot pen3; remote "hold next"; yes "a button ends the show, even while Esc is ours" 'over ended 4'
  yes "... it is started again" start_show
  remote next next; sleep 1.5  # holding shows the spotlight again: a dot of the pen would take the first Esc
  remote "light 1"; sleep 0.6; remote "light 0"; sleep 0.8; remote "key 1"
  yes "Esc of the keyboard ends it" 'over ended2 1'
  talk_end
}

talk_clock() {
  local own=$((W - S))
  remote next; shown 2 next; sleep 1.2; shot clock
  yes "the timer runs" 'logged "timer started"'
  yes "the clock is on the other screen" 'differs "$now" "$SHOTS/$what-$part-start.png" 240x110+$((own + 520))+5 1000 && like ${COLOURS[2]} $((S + 640)) 30'
  sleep 1.5; cp "$now" "$N/tmp/clock.png"; shot clock2
  yes "... and goes on" 'differs "$now" "$N/tmp/clock.png" 240x110+$((own + 520))+5 10'
  remote "light 1"; sleep 0.6; shot clock-spotlight
  yes "with the spotlight on the slides, too" 'like ${COLOURS[2]} $((S + 1240)) 690 28'
  remote "light 0"; sleep 0.8
  remote "key 1"; yes "Esc ends the show" 'over ended 2'
}

given_back() { tail -1 "$N/log/app.log" | grep -q "still taken: 0"; }  # the remote itself says so

# With a drawing, so Esc is ours, and with the spotlight, so the pointer is hidden and all is dark.
talk_crash() {
  local p child; p=$(pid app); child=$(pgrep -P "$p")
  shot plain; cp "$now" "$N/tmp/plain.png"
  sed -i 's/^LightPress=.*/LightPress=draw/' "$INI"; sleep 3
  remote "light 1" "move 200 100 300"; sleep 0.6; remote "light 0"; sleep 0.6
  sed -i 's/^LightPress=.*/LightPress=spotlight/' "$INI"; sleep 3
  remote "light 1"; sleep 0.6; shot before
  yes "the spotlight, with a drawing" 'like ${COLOURS[1]} $((S + 1240)) 690 28'
  kill -SEGV "$child"; sleep 1.5; shot crashed
  yes "killed: nothing is left on the screen" '! differs "$now" "$N/tmp/plain.png" ${W}x$H+$S+0 0'
  esc_$what; yes "Esc is free: it ends the show" 'over ended 1'
  yes "the guard ends, too, in the first minute" 'gone "$p" || gone "$p"'
  yes "... it has found the remote and given back the buttons" 'logged "ended in the middle" && given_back'
  nest_stop
  [ $bad = 0 ] || all=1
}

talk_end() {
  local p; p=$(pid app); "$F" --quit
  yes "Freelight ends" 'gone "$p" && logged "Freelight exiting"'
  yes "... and gives back the buttons" given_back
  exec 8>&-
  cp "$L" "$N/log/app.txt"
  yes "nothing went wrong on the way" '! grep -i "failed\|did not like\|cannot\|ended in the middle" "$L"'
  [ -n "${VERBOSE:-}" ] && cat "$L"
  nest_stop
  [ $bad = 0 ] || all=1
}
# The slider holds the pointer (on Wayland nobody else is told where it goes), and the spotlight has to follow it all the same.
settings() {
  part=settings bad=0
  echo "== $what, settings"
  "begin_$what"; app 'SettingsTab=1\n[Buttons]\nAction=startshow\n'
  "$F"; sleep 1.5; place_$what 1000 700; sleep 0.5; shot window
  local at x y; at=$(slider); read -r x y <<<"$at"
  yes "the window is there, with its sliders ($at)" '[ -n "$at" ]' || return
  cp "$now" "$N/tmp/plain.png"
  # Dark or not is looked at in the lower left corner of the window, and around the pointer.
  dark() { like "$(convert "$N/tmp/plain.png[1x1+295+590]" -alpha off -depth 8 -format '%[hex:u.p{0,0}]' info:)" 295 590 28; }
  bright() { like "$(convert "$N/tmp/plain.png[1x1+$1+$2]" -alpha off -depth 8 -format '%[hex:u.p{0,0}]' info:)" "$1" "$2"; }
  place_$what "$x" "$y"; remote down; sleep 0.8; shot held
  yes "held: the spotlight, around the slider" 'dark && bright $((x + 60)) $((y + 25)) && ! bright 975 590'
  for i in 1 2 3 4 5 6 7 8 9 10; do remote "mouse 14 0"; done; sleep 0.6; shot right
  yes "it follows, and is larger" 'dark && bright $((x + 165)) $((y + 100)) && bright $((x + 165)) $((y - 200)) && ! bright 400 $((y + 25))'
  for i in 1 2 3 4 5 6 7 8 9 10; do remote "mouse -20 3"; done; sleep 0.6; shot left
  yes "... and back, and smaller" 'bright $((x - 40)) $((y + 65)) && ! bright $((x + 200)) $((y + 100))'
  # Beyond the end of the slider and out of the window: still held, so still there.
  for i in 1 2 3 4 5 6 7 8 9 10; do remote "mouse -30 30"; done; sleep 0.6; shot out
  yes "... also out of the window" '! differs "$now" "$N/tmp/plain.png" 20x4+350+603 0 && ! bright 900 590'
  remote up; sleep 1.2; shot up
  yes "let go: it is gone" 'bright 295 590 && bright 975 590 && bright 400 $((y + 25))'
  yes "... and the size is kept" 'sleep 0.5; grep -q "^SpotlightSize=80" "$INI"'
  # The remote is tried while the window is there.
  remote "hard 1"; sleep 0.6; shot tried; remote "hard 0"
  yes "pressed hard: the laser dot, with the window there" 'differs "$now" "$SHOTS/$what-settings-up.png" 1280x720+0+0 100 && bright 295 590'
  sleep 0.8; remote "key 1"; sleep 0.6; shot closed
  yes "Esc closes the window" 'differs "$now" "$SHOTS/$what-settings-up.png" 600x400+340+200 50000'
  talk_end
}
slider() {  # the middle of the first handle: where a long blue line ends
  im convert "$now" -crop ${W}x$H+0+0 -depth 8 rgb:- | python3 -c "
import sys
w, h, d = $W, $H, sys.stdin.buffer.read()
for y in range(250, h):
    run = 0
    for x in range(600, 900):
        r, g, b = d[(y * w + x) * 3:][:3]
        if b > 150 and b - r > 70: run += 1
        elif run > 40: print(x + 6, y + 1); sys.exit()
        else: run = 0"
}

all=0
for p in $PARTS; do if [ $p = settings ]; then settings; else talk "$p"; fi; done
[ $all = 0 ] && echo "all good"
exit $all
