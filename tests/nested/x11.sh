#!/bin/bash
# The effects on X11: the real app with a made-up remote (tests/test_qt_x11.cpp) on an X server without a screen, looked at pixel by pixel.
#   tests/nested/x11.sh <folder with test_qt_x11> none|picom|xcompmgr|xfwm4|xfwm4-off|marco|muffin|kwin [folder for pictures]
# none: openbox without a compositor. The others are window managers with a compositor of their own, but for picom and xcompmgr.
set -u
T=$1/test_qt_x11; what=$2
D=${D:-51}
NEST=${NEST:-x11} . "$(dirname "$0")/env.sh"
SHOTS=${3:-$N/shots}; mkdir -p "$SHOTS" "$N/fb"
rm -rf "$XDG_CONFIG_HOME/freelight" "$XDG_STATE_HOME/freelight"
trap nest_stop EXIT
nest_start
bg x Xvfb :$D -screen 0 1920x1080x24 -nolisten tcp -noreset -fbdir "$N/fb" +extension GLX
export DISPLAY=:$D
for i in $(seq 50); do xprop -root >/dev/null 2>&1 && break; sleep 0.1; done
comp() {
  case $what in
    none|xfwm4-off) ;;
    picom) bg comp picom --backend xrender --config /dev/null;;
    xcompmgr) bg comp xcompmgr;;
  esac
}
case $what in
  none|picom|xcompmgr) bg wm openbox;;
  xfwm4) bg wm xfwm4 --compositor=on;;
  xfwm4-off) bg wm xfwm4 --compositor=off;;
  marco) bg wm marco --composite;;
  muffin) bg wm muffin --x11;;
  kwin) KWIN_COMPOSE=O2 XDG_CURRENT_DESKTOP=KDE bg wm kwin_x11 --no-kactivities;;
esac
for i in $(seq 60); do xprop -root _NET_SUPPORTING_WM_CHECK 2>/dev/null | grep -q "window id" && break; sleep 0.1; done
comp; sleep 1.5
FB=$N/fb/Xvfb_screen0
bad=0
yes() { if eval "$2"; then echo "ok    $1"; else echo "FAIL  $1"; bad=1; fi; }
see() { python3 "$(dirname "$0")/x11_screen.py" "$1" "$FB" "${@:2}"; }
grey() { see grey "$@"; }
near() { local d=$(($1 - $2)); [ ${d#-} -le ${3:-3} ]; }
shot() { convert "xwd:$FB" "$SHOTS/$what-$1.png"; }
say() { echo "$*" >&9; sleep "${W:-0.5}"; }
heard() { grep -c -- "$1" "$N/log/drive.log"; }
other() { bg "$1" "$T" --show "${@:2}"; for i in $(seq 40); do grep -q there "$N/log/$1.log" && break; sleep 0.1; done; sleep 0.5; }
drive() {
  rm -f "$N/in"; mkfifo "$N/in"
  bg drive bash -c 'exec "$0" --drive <"$1"' "$T" "$N/in"
  exec 9>"$N/in"
  for i in $(seq 50); do grep -q ready "$N/log/drive.log" && break; sleep 0.1; done
  sleep 0.5
}
state() { say state; grep "^state" "$N/log/drive.log" | tail -1; }
move() { xdotool mousemove "$@"; sleep 0.3; }

other show libreoffice-impress 1920x1080+0+0 full
drive
xdotool mousemove 960 540; sleep 0.3
see copy "$N/before"
s=$(state); yes "the show is known" '[[ "$s" == *"show=1 open=1 front=1"*"sees=1 esc=1 paging=1"* ]]'
[ "$(xprop -root | grep -c _NET_WM_CM)" ] || true
light=$(grey 300 300)

# ---- spotlight
say light 1
yes "the spotlight dims the rest" 'near $(grey 300 300) $((light * 73 / 255 + 1))'
yes "... and not the circle" 'near $(grey 960 540) $light 0'
yes "the pointer is hidden" '[ "$(see px 960 541)" = "$(python3 "$(dirname "$0")/x11_screen.py" px "$N/before" 966 541)" ] || near $(grey 960 540) $light 0'
shot spotlight
move 400 400
yes "it follows the pointer" 'near $(grey 400 400) $light 0 && near $(grey 960 540) $((light * 73 / 255 + 1))'
sleep 1.2; xdotool mousemove_relative 1100 300; sleep 0.1
yes "... at once also after a while without motion" 'near $(grey 1500 700) $light 0'
xdotool click 1; sleep 0.3
yes "clicks go through" 'grep -q "got click 1 at 1500,700" "$N/log/show.log"'
yes "... and are seen, once" '[ $(heard "other press") = 1 ] && [ $(heard "other release") = 1 ]'
xdotool click 4; sleep 0.2
yes "the wheel too" 'grep -q "got wheel" "$N/log/show.log" && [ $(heard "other wheel") = 1 ]'
say light 0; move 960 540
yes "nothing is left of it" '[ "$(see differ "$N/before" | cut -d" " -f1)" = 0 ]'

# ---- magnifier: live
other moving other 800x300+100+700 moving
xdotool mousemove 500 830; sleep 0.3
say latch magnifier; sleep 1.2; shot magnifier
see copy "$N/a"; sleep 0.2
red() { convert "xwd:$FB" -crop 300x300+$1+$2 +repage -fill black +opaque red -fill white -opaque red -format '%[fx:int(mean*w*h)]' info:; }
yes "the lens is live" '[ "$(see differ "$N/a" | cut -d" " -f1)" -gt 3000 ]'
kill $(pid moving); sleep 0.4
xdotool mousemove 960 540; sleep 0.4
yes "it enlarges: the squares are 100 pixels now" '[ "$(see px 965 545)" = "$(see px 1055 585)" ] && [ "$(see px 965 545)" != "$(see px 1065 545)" ] && [ "$(see px 965 545)" != "$(see px 955 545)" ]'
say look f=20; sleep 0.4; shot magnifier-wide
yes "as a flat rectangle it is wider and lower" '[ "$(see px 1190 560)" != "$(see px 1230 560)" ] && [ "$(see px 1201 540)" = "$(see px 960 661)" ] && [ "$(see px 1201 540)" != "$(see px 1190 560)" ]'
say look f=0; sleep 0.2
xdotool key Escape; sleep 0.4
s=$(state); yes "Esc ends it, and the show gets it, too" '[[ "$s" == *latched=none* ]] && grep -q "got key 1000000" "$N/log/show.log" && [ $(heard "other key 1B down") = 1 ]'

# ---- pen
draw() {
  xdotool mousemove 500 300; say light 1
  # As a mouse does it. (xdotool mousemove puts the pointer somewhere, of which nobody is told.)
  for i in $(seq 60); do xdotool mousemove_relative -- 10 $((i % 20 < 10 ? 4 : -4)); sleep 0.01; done; sleep 0.3
  say light 0
}
say first draw; draw
s=$(state); yes "ink stays" '[[ "$s" == *ink=1* ]]'
shot ink; see copy "$N/ink"
n=$(see differ "$N/before" | cut -d" " -f1)
yes "about as much as was drawn" '[ $n -gt 3000 ] && [ $n -lt 15000 ]'
reds() { convert "xwd:$FB" -crop 200x200+$1+$2 +repage -fuzz 12% -fill black +opaque '#ff3b30' -fill white -opaque '#ff3b30' -format '%[fx:int(mean*w*h)]' info:; }
xdotool mousemove 1100 300; before=$(reds 600 240); say latch magnifier; xdotool mousemove 700 340; sleep 0.4; shot ink-magnified
yes "the lens enlarges it, too" '[ $(reds 600 240) -gt $((before * 3 / 2)) ]'
say latch magnifier
xdotool click 1; sleep 0.5; s=$(state)
yes "a click goes through a drawing, and as it turns the slide, wipes it" '[ $(grep -c "got click" "$N/log/show.log") = 2 ] && [[ "$s" == *ink=0* ]]'
draw; s=$(state); yes "drawn again" '[[ "$s" == *ink=1* ]]'
xdotool key Right; sleep 0.5; xdotool mousemove 960 540; sleep 0.3
s=$(state); yes "paging with another keyboard wipes it" '[[ "$s" == *ink=0* ]] && [ "$(see differ "$N/before" | cut -d" " -f1)" = 0 ]'

# ---- a hand that trembles
differs() { see differ "$N/there" | cut -d" " -f1; }
say look steady=3
xdotool mousemove 709 420; say latch laser; sleep 1.5; see copy "$N/there"; say latch laser  # without the message
xdotool mousemove 700 420; say latch laser; sleep 1.5; xdotool mousemove 709 420; sleep 0.1; n=$(differs); sleep 2.5
yes "a small step: it takes its time, and gets there without anybody moving anything" '[ $n -gt 0 ] && [ $(differs) = 0 ]'
for i in $(seq 40); do xdotool mousemove $((708 + RANDOM % 3)) 420; sleep 0.01; done
yes "... and there it rests, though the pointer does not" '[ $(differs) = 0 ]'
say look steady=0; xdotool mousemove 712 420; sleep 0.4; n=$(differs); xdotool mousemove 709 420; sleep 0.4  # nobody tells us of these
yes "off: where the pointer is" '[ $n -gt 0 ] && [ $(differs) = 0 ]'
say latch laser; say look steady=2; xdotool mousemove 960 540

# ---- above others
say first spotlight; say light 1
other small other 600x400+200+200
yes "a window that opens does not cover it" 'near $(grey 500 400) $((light * 73 / 255 + 1)) 20 && [ $(grey 500 400) -lt 100 ]'
kill $(pid small); sleep 0.4
yes "... and when it is closed all is as before" 'near $(grey 500 400) $((light * 73 / 255 + 1))'
bg lock "$T" --show i3lock 1920x1080+0+0 locker; sleep 1.2; shot locked
yes "nothing above a screen locker" '[ $(grey 300 300) = $light ] && near $(grey 1500 900) $light 0 && grep -q "taken for a screen lock" "$XDG_STATE_HOME/freelight/freelight.log"'
kill $(pid lock); sleep 0.6
yes "... and it is there again afterwards" 'near $(grey 300 300) $((light * 73 / 255 + 1))'

# ---- the compositor comes and goes
case $what in
  picom|xcompmgr)
    kill $(pid comp); sleep 1
    yes "the compositor goes: as before" 'near $(grey 300 300) $((light * 73 / 255 + 1)) && near $(grey 960 540) $light 0'
    comp; sleep 1.5
    yes "... and comes" 'near $(grey 300 300) $((light * 73 / 255 + 1)) && near $(grey 960 540) $light 0';;
esac
say light 0

# ---- two screens
# The server says "no" to the second kind, and does it.
xrandr --setmonitor eDP-1 960/300x1080/300+0+0 screen; xrandr --setmonitor HDMI-1 960/300x1080/300+960+0 none 2>/dev/null
sleep 0.8
kill $(pid show); sleep 0.3
other show libreoffice-impress 960x1080+960+0 full
xdotool mousemove 1400 500
s=$(state); yes "two screens" 'grep -q "^screens changed" "$N/log/drive.log" && [ "$(grep "^screen " "$N/log/drive.log" | tail -2 | grep -c "960x1080")" = 2 ]'
see copy "$N/before2"
say light 1; shot two
yes "only the one with the pointer is dimmed" '[ $(grey 1100 200) -lt 80 ] && [ -z "$(see differ "$N/before2" | awk "\$2 < 960")" ]'
say light 0
# On the first screen there is nothing but a wallpaper that the window manager does not know. That is no screen lock.
# (Not over both: with a wallpaper as big as the desktop, xfwm4 drew nothing any more here, and muffin seems to put it on top.)
other wall xwinwrap 960x1080+0+0 wall
say light 1; shot wall
yes "... also with an animated wallpaper on the other one" '[ $(grey 1100 200) -lt 80 ] && [ $(grep -c "taken for a screen lock" "$XDG_STATE_HOME/freelight/freelight.log") = 1 ]'
say light 0; kill $(pid wall); sleep 0.6
say clock 1; sleep 0.5; shot clock
read -r n x0 y0 x1 y1 <<<"$(see differ "$N/before2")"
yes "the clock is on the laptop" '[ $n -gt 5000 ] && [ $x1 -lt 960 ]'
x=$(((x0 + x1) / 2)); y=$(((y0 + y1) / 2)); clicks=$(grep -c "got click" "$N/log/show.log")
xdotool mousemove $x $y mousedown 1; for i in $(seq 15); do xdotool mousemove $((x - i * 10)) $((y + i * 30)); sleep 0.02; done; xdotool mouseup 1; sleep 0.5
shot clock-dragged
yes "it can be dragged" 'grep -q "^clock moved" "$N/log/drive.log" && [ "$(see differ "$N/before2" | cut -d" " -f3)" -gt $((y + 300)) ]'
say clock 0
xdotool mousemove 1400 500; sleep 0.3
yes "it goes" '[ "$(see differ "$N/before2" | cut -d" " -f1)" = 0 ]'

# ---- the presenter view: the slide is at 48,90 in it, half as large
kill $(pid show); sleep 0.3
other desk libreoffice-impress 960x1080+0+0 full presenter
other show libreoffice-impress 960x1080+960+0 full slide
at() { see px "$((960 + 960 * $1 / 1000))" "$((1080 * $2 / 1000))"; }       # thousandths of the slide, on the show
small() { see px "$((48 + 480 * $1 / 1000))" "$((90 + 540 * $2 / 1000))"; }  # ... in the presenter view
to() { xdotool mousemove "$((960 + 960 * $1 / 1000))" "$((1080 * $2 / 1000))"; sleep 0.4; }
found() { grep -c "the slide was found" "$XDG_STATE_HOME/freelight/freelight.log"; }
to 500 230; see copy "$N/before3"
say light 1; for i in $(seq 30); do [ $(found) -gt 0 ] && break; sleep 0.1; done; to 500 230; shot presenter
yes "the slide in the presenter view is found" '[ $(found) = 1 ]'
yes "it is dimmed as well, but around the same place" '[ $(small 500 230) = f0f0f0 ] && [ $(small 950 950) = $(at 950 950) ] && [ $(at 950 950) != f0f0f0 ] && [ $(small 20 20) = $(at 20 20) ]'
yes "... and nothing beside it" '[ "$(see px 30 80)" = 1a1a1a ] && [ "$(see px 700 800)" = 1a1a1a ]'
to 800 880
yes "it goes along" '[ $(small 800 880) = f0f0f0 ] && [ $(small 500 230) != f0f0f0 ]'
say light 0
yes "... and away" '[ -z "$(see differ "$N/before3" | awk "\$2 < 960 && \$1 > 0")" ]'
to 760 520; say latch magnifier; sleep 0.5; shot presenter-lens
yes "the magnifier" '[ $(small 830 520) = e6b428 ] && [ $(at 830 520) = e6b428 ] && [ $(small 890 520) = e6b428 ] && [ $(small 925 520) = 3c965a ]'
say latch magnifier; sleep 0.3
xdotool mousemove $((48 + 480 * 200 / 1000)) $((90 + 540 * 220 / 1000)); say first laser; say light 1; sleep 0.3; s=$(state)
yes "an effect that begins on the slide in the presenter view begins at the same place of the show" '[[ "$s" == *pointer=115[0-3],23[6-9]* ]]'
xdotool mousemove 1200 500; sleep 0.1; xdotool mousemove 300 510; sleep 0.2; s=$(state)
yes "while the button is held it stays on the show" '[[ "$s" == *pointer=960,510* ]]'
say light 0; xdotool mousemove 300 510; sleep 0.2; s=$(state)
yes "... and then it may leave" '[[ "$s" == *pointer=300,510* ]]'
to 200 230; say first draw; say light 1
for i in $(seq 30); do xdotool mousemove_relative -- 10 0; sleep 0.01; done; sleep 0.3; say light 0; sleep 0.4; shot presenter-ink
yes "a drawing, too" '[ $(at 350 230) = ff3b30 ] && [ $(small 350 230) = ff3b30 ]'
other note other 400x500+100+150; sleep 0.8
yes "but not on a window that lies on it" '[ "$(see px 216 214)" != ff3b30 ]'
kill $(pid note); sleep 1
yes "... until it is gone" '[ $(small 350 230) = ff3b30 ]'
xdotool click 1; sleep 0.8; to 500 230
yes "wiped" '[ "$(see differ "$N/before3" | cut -d" " -f1)" = 0 ]'
say first spotlight; kill $(pid desk) $(pid show); sleep 0.3

xrandr --delmonitor HDMI-1; xrandr --delmonitor eDP-1
xrandr --setmonitor eDP-1 1920/500x1080/300+0+0 screen; xrandr --setmonitor HDMI-1 1920/500x1080/300+0+0 none 2>/dev/null
sleep 0.8; kill $(pid show); sleep 0.2
other show libreoffice-impress 1920x1080+0+0 full
xdotool mousemove 960 540; s=$(state)
yes "mirrored screens are one" 'grep "^screen " "$N/log/drive.log" | tail -1 | grep -q "1920x1080+0+0.*mirrored=1"'
say light 1
yes "... and not darker" 'near $(grey 300 300) $((light * 73 / 255 + 1))'
say middle

# ---- the end
kill -KILL "$(pid drive)"; sleep 0.5
xdotool mousemove 960 540; sleep 0.2
yes "killed in the middle: nothing stays" '[ "$(see differ "$N/before" | cut -d" " -f1)" = 0 ]'
cp "$N/log/drive.log" "$N/log/drive1.log"
drive; say light 1; kill $(pid x); p=$(pid drive)
yes "the X server goes: so do we" 'gone $p && grep -q "X server has ended\|connection broke" "$N/log/drive.log" "$XDG_STATE_HOME/freelight/freelight.log"'
exec 9>&-
[ -n "${VERBOSE:-}" ] && { cat "$N/log/drive1.log" "$N/log/drive.log"; cat "$XDG_STATE_HOME/freelight/freelight.log"; }
[ $bad = 0 ] && echo "all good"
exit $bad
