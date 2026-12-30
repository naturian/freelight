#!/bin/bash
# X11 with real devices: an Xorg without a screen that reads a keyboard, a mouse and a receiver made with /dev/uinput, and what the app
# itself sends. Also screens that come, move and go, a window that fights for the top, another scale, and what it costs.
#   tests/nested/x11_devices.sh <folder with test_qt_x11> [folder for pictures]
# Needs xserver-xorg-video-dummy, xserver-xorg-input-libinput, and that you may open /dev/uinput and /dev/input/event*.
set -u
T=$1/test_qt_x11
D=${D:-59}
NEST=${NEST:-x11-devices} . "$(dirname "$0")/env.sh"
SHOTS=${2:-$N/shots}; mkdir -p "$SHOTS"
rm -rf "$XDG_CONFIG_HOME/freelight" "$XDG_STATE_HOME/freelight"
trap nest_stop EXIT
nest_start
# (Devices that somebody else makes at the same moment are heard here, too. If something comes twice, try again.)
cat >"$N/xorg.conf" <<'E'
Section "ServerFlags"
  Option "DontVTSwitch" "true"
  Option "AllowMouseOpenFail" "true"
EndSection
Section "Device"
  Identifier "card"
  Driver "dummy"
  VideoRam 256000
EndSection
Section "Monitor"
  Identifier "monitor"
  HorizSync 5-1000
  VertRefresh 5-200
  Modeline "1920x1080" 148.50 1920 2008 2052 2200 1080 1084 1089 1125
EndSection
Section "Screen"
  Identifier "screen"
  Device "card"
  Monitor "monitor"
  DefaultDepth 24
  SubSection "Display"
    Depth 24
    Modes "1920x1080"
    Virtual 3840 2160
  EndSubSection
EndSection
Section "InputClass"
  Identifier "all"
  MatchDevicePath "/dev/input/event*"
  Driver "libinput"
  Option "AccelProfile" "flat"
EndSection
E
bg devices bash -c 'exec "$0" --devices < <(tail -f -n +1 "$1")' "$T" "$N/dev"
: >"$N/dev"
sleep 1
bg x /usr/lib/xorg/Xorg :$D -config "$N/xorg.conf" -logfile "$N/log/xorg.log" -noreset -nolisten tcp -novtswitch -sharevts
export DISPLAY=:$D
for i in $(seq 80); do xprop -root >/dev/null 2>&1 && break; sleep 0.1; done
bg wm openbox; sleep 1
bad=0
yes() { if eval "$2"; then echo "ok    $1"; else echo "FAIL  $1"; bad=1; fi; }
shot() { import -window root "$SHOTS/devices-$1.png"; }
say() { echo "$*" >&9; sleep "${W:-0.5}"; }
dev() { echo "$*" >>"$N/dev"; sleep 0.6; }
heard() { grep -c -- "$1" "$N/log/drive.log"; }
got() { grep -c -- "$1" "$N/log/show.log"; }
state() { say state; grep "^state" "$N/log/drive.log" | tail -1; }
grey() { import -window root -crop 60x60+$1+$2 -colorspace gray -format '%[fx:int(mean*255+0.5)]' info:; }
near() { local d=$(($1 - $2)); [ ${d#-} -le ${3:-3} ]; }
ticks() { awk '{print $14 + $15}' "/proc/$1/stat"; }  # hundredths of a second of the processor
other() { bg "$1" "$T" --show "${@:2}"; for i in $(seq 40); do grep -q there "$N/log/$1.log" && break; sleep 0.1; done; sleep 0.5; }
xrandr --output DUMMY0 --mode 1920x1080 --pos 0x0 --primary 2>/dev/null
echo "      screens: $(xrandr --listmonitors | tail -n +2 | tr -s ' \n' ' ')"
echo "      devices: $(xinput list --name-only | grep -v "^Virtual" | tr '\n' ';')"
yes "the X server has our devices" '[ "$(xinput list --name-only | grep -c "Somebody\|Logitech")" -ge 4 ]'

other show libreoffice-impress 1920x1080+0+0 full
rm -f "$N/in"; mkfifo "$N/in"
bg drive bash -c 'exec "$0" --drive <"$1"' "$T" "$N/in"
exec 9>"$N/in"
for i in $(seq 50); do grep -q ready "$N/log/drive.log" && break; sleep 0.1; done
sleep 2.5
yes "our own mouse and keyboard are there" '[ "$(xinput list --name-only | grep -c "^Freelight")" -ge 2 ]'
xdotool mousemove 960 540; sleep 0.2

# ---- who has done it?
dev key 106
yes "a key of another keyboard is seen, once" '[ $(heard "other key 27 down") = 1 ] && [ $(got "got key 1000014") = 1 ]'
dev click; yes "a click of another mouse, too" '[ $(heard "other press") = 1 ] && [ $(got "got click") = 1 ]'
dev wheel -1; yes "... and its wheel" '[ $(heard "other wheel") = 1 ] && [ $(got "got wheel") = 1 ]'
dev rkey 106; yes "keys of the remote are not told twice" '[ $(heard "other key 27 down") = 1 ] && [ $(got "got key 1000014") = 2 ]'
dev rclick; yes "... nor its clicks" '[ $(heard "other press") = 1 ] && [ $(got "got click") = 2 ]'
dev rwheel 1; yes "... nor its wheel" '[ $(heard "other wheel") = 1 ] && [ $(got "got wheel") = 2 ]'
dev rkey 1; yes "but Esc is, from whatever keyboard" '[ $(heard "other key 1B down") = 1 ] && [ $(got "got key 1000000") -ge 1 ]'
say click; yes "our own click reaches the show and is not told" '[ $(got "got click") = 3 ] && [ $(heard "other press") = 1 ]'
say page; yes "... and so does our own key" '[ $(got "got key 1000017") = 1 ] && [ $(heard "other key 22 down") = 0 ]'
dev key 30; dev key 31
yes "what is typed is not told" '[ $(got "got key 41") = 1 ] && [ "$(grep "other key" "$N/log/drive.log" | grep -vc "27\|1B")" = 0 ]'

# ---- with effects
light=$(grey 300 300)
say light 1; dim=$(grey 300 300)
yes "the spotlight" '[ $dim -lt $((light / 2)) ]'
dev rmove -300 0; sleep 0.2; shot follows
yes "it follows the mouse of the remote" 'near $(grey 640 510) $light 6 && [ $(grey 1000 510) -lt $((light / 2)) ]'
dev click; yes "clicks go through and are seen" '[ $(got "got click") = 4 ] && [ $(heard "other press") = 2 ]'
say click; yes "our own go through, too" '[ $(got "got click") = 5 ] && [ $(heard "other press") = 2 ]'
say light 0
say latch laser; dev key 1; s=$(state)
yes "Esc on another keyboard ends an effect" '[[ "$s" == *latched=none* ]]'
say first draw; say light 1
for i in $(seq 12); do echo "rmove 20 $((i % 2 * 16 - 8))" >>"$N/dev"; done; sleep 1.2; say light 0
s=$(state); shot ink; yes "the pen draws what the remote does" '[[ "$s" == *ink=1* ]]'
dev rclick; s=$(state); echo "      after a click of the remote that the engine did not hear of: $(grep -o "ink=." <<<"$s")"
dev key 106; s=$(state); yes "paging elsewhere wipes it" '[[ "$s" == *ink=0* ]]'

# ---- a window that always wants to be on top, but is no screen locker
say first spotlight; say light 1
bg fight "$T" --show some-panel 500x300+1300+700 locker; sleep 6; shot fight
p=$(pid drive); a=$(ticks $p); sleep 3; b=$(ticks $p)
echo "      processor of the app while somebody fights for the top: $((b - a)) of 300"
yes "no endless fight about the top" '[ $((b - a)) -lt 30 ]'
yes "... and the effect is there" 'near $(grey 300 300) $dim 3'
kill $(pid fight); sleep 6
yes "afterwards all is well" 'near $(grey 1500 800) $dim 6'

# ---- what it costs
a=$(ticks $p); sleep 3; b=$(ticks $p); echo "      processor with an effect and a still pointer: $((b - a)) of 300"
yes "a still effect costs next to nothing" '[ $((b - a)) -le 9 ]'
say light 0; sleep 1
yes "no window of ours is left" '! xdotool search --onlyvisible --name "^Freelight$" >/dev/null 2>&1'
W=0 say state; a=$(ticks $p); for i in $(seq 150); do echo "move $((i % 2 * 10 - 5)) 1" >>"$N/dev"; done; sleep 3; b=$(ticks $p)
echo "      processor without an effect while a mouse moves: $((b - a)) of 300"
yes "without an effect nothing at all" '[ $((b - a)) -le 2 ]'

# ---- screens
xrandr --addmode DUMMY1 1920x1080
xrandr --output DUMMY1 --mode 1920x1080 --right-of DUMMY0 2>/dev/null; sleep 1
echo "      screens: $(xrandr --listmonitors | tail -n +2 | tr -s ' \n' ' ')"
say state; yes "a second screen comes" 'grep "^screen " "$N/log/drive.log" | tail -1 | grep -q "+1920+0"'
say light 1; xdotool mousemove 2900 500; sleep 0.5; shot second
yes "the effect goes over to it" '[ "$(grey 300 300)" = "$light" ]'
xrandr --output DUMMY1 --off; sleep 1; s=$(state)
yes "it goes during an effect: that ends" '[ $(heard "^screens changed") -ge 2 ] && [[ "$s" == *show=1* ]]'
say light 0
xrandr --output DUMMY1 --mode 1920x1080 --same-as DUMMY0; sleep 1; say state
yes "mirrored: one" 'grep "^screen " "$N/log/drive.log" | tail -1 | grep -q "1920x1080+0+0.*mirrored=1"'
xdotool mousemove 960 540; say light 1; yes "... and not darker" 'near $(grey 300 300) $dim'
say light 0; xrandr --output DUMMY1 --off; sleep 0.8

# ---- scale
echo "Xft.dpi: 192" | xrdb -merge; sleep 0.8
say light 1; say say Hallo; shot scale
yes "at 200 % everything is twice as large" 'near $(grey 1100 510) $light 6'
say light 0
say quit; yes "it ends" 'gone $p'
exec 9>&-
cp "$XDG_STATE_HOME/freelight/freelight.log" "$N/log/app.log"
[ -n "${VERBOSE:-}" ] && { cat "$N/log/drive.log"; cat "$XDG_STATE_HOME/freelight/freelight.log"; cat "$N/log/show.log"; }
[ $bad = 0 ] && echo "all good"
exit $bad
