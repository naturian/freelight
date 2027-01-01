#!/bin/bash
# The effects inside a KWin without a screen, from the reports of a (played) remote to the pixels: what is seen, where clicks go, Esc, the
# clock, the magnifier, screens that change, KWin that starts again, no permission, a crash.
#   tests/nested/kde.sh <build folder> [folder for pictures] [names of the parts to run]
# Needs: kwin-wayland with its virtual backend, kscreen-doctor (libkf5screen-bin), sudo without a password (to read what our own made-up
# mouse sends); for the last two parts LibreOffice Impress, and sway with grim. The parts "minute" and "lock" take long and only run when they
# are named; "lock" also needs the screen locker (libkscreenlocker5).
# Deletes nothing: every part gets new folders for its settings, in ~/linux-bau/$NEST/nest.
set -u
B=$(cd "$1" && pwd); T=$B/test_qt_layer
export NEST=${NEST:-kde}
. "$(dirname "$0")/env.sh"
SHOTS=${2:-$N/shots}; mkdir -p "$SHOTS"
shift; [ $# -gt 0 ] && shift
PARTS=${*:-effects clicks touch esc clock lens presenter mirrored scaled restart refused crash real impress sway}
export XDG_SESSION_TYPE=wayland XDG_CURRENT_DESKTOP=KDE KDE_FULL_SESSION=true KDE_SESSION_VERSION=5
export WAYLAND_DISPLAY=freelight-${NEST//\//-} LANG=en_US.UTF-8 LANGUAGE= LC_ALL=C.UTF-8
trap nest_stop EXIT
prlimit --core=1:1 --pid $$ 2>/dev/null  # one byte: the kernel then keeps no memory of what crashes in here
bad=0; count=0
yes() { count=$((count + 1)); if eval "$2"; then echo "ok    $1"; else echo "FAIL  $1    ($2)"; bad=$((bad + 1)); fi; }

permit() {  # permit PROGRAM: what KWin up to 6.7 looks for
  printf '[Desktop Entry]\nType=Application\nName=%s\nExec=%s\nNoDisplay=true\n%s\n%s\n' "$(basename "$1")" "$1" \
    X-KDE-DBUS-Restricted-Interfaces=org.kde.KWin.ScreenShot2 X-KDE-Wayland-Interfaces=org_kde_kwin_fake_input \
    >"$XDG_DATA_HOME/applications/test-$(basename "$1").desktop"
}
start_kwin() {  # start_kwin [options of kwin]. A socket left behind by a KWin that was killed is replaced by libwayland
  bg kwin kwin_wayland --virtual --socket "$WAYLAND_DISPLAY" ${LOCKER---no-lockscreen} --no-kactivities "$@"
  for i in $(seq 150); do gdbus introspect --session -d org.kde.KWin -o /Scripting >/dev/null 2>&1 && break; sleep 0.1; done
  sleep 0.5
}
begin() {  # a fresh desktop
  nest_stop; nest_start
  XDG_CONFIG_HOME=$(mktemp -d "$N/config-XXXXXX"); XDG_STATE_HOME=$(mktemp -d "$N/state-XXXXXX")
  start_kwin "$@"
}
live() {  # the app; say COMMAND tells it something. live [PROGRAM]
  SAY=$(mktemp -u "$N/say-XXXXXX"); mkfifo "$SAY"
  L=$N/log/live.log
  QT_QPA_PLATFORM=offscreen setsid "${1:-$T}" live >"$L" 2>&1 <>"$SAY" & echo "$! live" >>"$N/pids"
  exec 7<>"$SAY"
  for i in $(seq 80); do grep -q ready: "$L" && break; sleep 0.05; done
}
bridge() {  # live, sending as the app does. bridge [PROGRAM]
  export FREELIGHT_TEST_UINPUT=1; live "$@"; unset FREELIGHT_TEST_UINPUT
  local nodes; nodes=$(sed -n 's/.*nodes: //p' "$L")
  sudo -n chown "$(id -un)" $nodes  # of our own two, which are gone when live is
  bg bridge "$T" bridge $nodes; for i in $(seq 40); do heard "bridge: open" bridge && break; sleep 0.05; done
}
say() { echo "$*" >&7; sleep "${WAIT:-0.12}"; }
play() { printf '%s\n' "$@" | "$T" play; }
slides() { bg "show$1" env QT_QPA_PLATFORM=wayland "$T" show "$@"; sleep 1; }
editor() { bg edit env QT_QPA_PLATFORM=wayland "$T" window; sleep 1; }
shot() { : >"$SHOTS/$1.png"; "$T" shot "${2:-Virtual-0}" "$SHOTS/$1.png" || echo "FAIL  no picture $1"; }
px() { "$T" px "$SHOTS/$1.png" "$2" "$3" | cut -d' ' -f1; }   # px PICTURE X Y: how bright, 0 to 255
rgb() { "$T" px "$SHOTS/$1.png" "$2" "$3" | cut -d' ' -f2; }
ring() { rgb "$@" | grep -q '^f[ef][2-4]'; }  # the red of the laser, beside its middle
near() { [ "$1" -ge 0 ] && [ $(($1 - $2)) -le "${3:-3}" ] && [ $(($2 - $1)) -le "${3:-3}" ]; }
heard() { grep -q -- "$1" "$N/log/$2.log"; }
times() { grep -c -- "$1" "$N/log/$2.log"; }
state() { WAIT=0.15 say state; grep state: "$L" | tail -1; }
has() { state | grep -q -- "$1"; }
applog() { grep -q -- "$1" "$XDG_STATE_HOME/freelight/freelight.log"; }
ESC="show: key 1000000"
P="show: press"

part_effects() {
  begin --width 1920 --height 1080; slides 0
  play "move 1200 300"
  live
  yes "everything works here" 'has "draws=1 lens=1 sees=1 places=1 esc=2 screens=1 windows=1 running=1 open=1"'
  shot nothing; B0=$(px nothing 60 60)
  for e in spotlight squarelight laser; do
    say set light=$e; say set centre=0
    play "move 700 420"
    say light 1; play "sweep 700 420 760 440 300 125"; sleep 0.3
    shot $e
    say light 0; sleep 0.7; shot $e-after
    yes "$e: gone afterwards" 'near $(px $e-after 60 60) $B0 0 && near $(px $e-after 760 460) $B0 0'
  done
  yes "spotlight: dark around it" 'near $(px spotlight 60 60) $((B0 * 28 / 100)) 2'
  yes "spotlight: clear in the middle" 'near $(px spotlight 760 460) $B0 0'
  yes "squarelight: dark around it, and wide" 'near $(px squarelight 60 60) $((B0 * 28 / 100)) 2 && near $(px squarelight 970 460) $B0 0'
  yes "laser: its light, and nothing else" 'near $(px laser 60 60) $B0 0 && ring laser 769 440 && [ "$(rgb laser 772 440)" != "$(rgb nothing 772 440)" ]'
  # The pointer goes along, and begins in the middle of the slides.
  say set light=spotlight; say set centre=1; play "move 1800 1000"; sleep 3.5
  say light 1; sleep 0.4; shot middle
  yes "begins in the middle of the slides" 'near $(px middle 960 640) $B0 0 && near $(px middle 1850 960) $((B0 * 28 / 100)) 2'
  play "sweep 960 540 300 300 400 125"; sleep 0.1; shot moved
  yes "goes along with the pointer" 'near $(px moved 320 320) $B0 0 && near $(px moved 960 640) $((B0 * 28 / 100)) 2'
  say light 0; sleep 0.6; say set centre=0
  # Drawing
  say set light=draw
  play "move 300 330"
  say light 1; play "sweep 300 330 900 330 500 125"; say light 0; sleep 0.7; shot ink
  yes "the pen leaves a line, and it stays" 'has "effect=none ink=1" && [ "$(rgb ink 600 330)" = ff3b30 ] && near $(px ink 60 60) $B0 0'
  say set action=clear; say press action; sleep 0.5; shot wiped
  yes "wiped" 'has "ink=0" && near $(px wiped 620 330) $B0 0'
  say toast Hello; sleep 0.3; shot toast; sleep 1.3; shot toast-after
  yes "a message, for a second" '[ $(px toast 935 948) -lt 120 ] && near $(px toast-after 935 948) $B0 0'
  # A hand that trembles.
  same() { cmp -s "$SHOTS/there.png" "$SHOTS/$1.png"; }
  say set steady=3; play "move 709 420"; say latch laser; play "move 709 420"; sleep 1.8; shot there; say latch laser; sleep 0.4
  play "move 700 420"; say latch laser; play "move 700 420" "sleep 1800" "move 709 420" "sleep 50"; shot step; sleep 2.5; shot rested
  yes "a small step: it takes its time, and gets there without anybody moving anything" '! same step && same rested'
  for i in $(seq 60); do echo "move $((708 + RANDOM % 3)) 420"; echo "sleep 12"; done | "$T" play; shot trembling
  yes "... and there it rests, though the pointer does not" 'same trembling'
  say set steady=0; play "move 712 420" "sleep 60"; shot off; play "move 709 420" "sleep 60"; shot off-back
  yes "off: at once" '! same off && same off-back'
  say latch laser; say set steady=2; sleep 0.4
  play "click"; sleep 0.2; yes "nothing of ours is left over: a click lands" 'heard "$P 1" show0'
  say quit; sleep 0.5; yes "ends" 'heard ends live'
}

part_clicks() {
  begin --width 1920 --height 1080; slides 0
  live; say set tap=click; say set centre=0; say latch laser; play "move 500 500" "sleep 200"
  say press tap; sleep 0.4
  yes "a click of the remote gets through" '[ $(times "$P 1 500 500" show0) = 1 ] && [ $(times "show: release" show0) = 1 ]'
  play "sweep 500 500 700 500 100 125"; sleep 0.1
  yes "and we have the pointer again" 'has "pointer=1,700.0,500.0"'
  play "click"; sleep 0.3
  yes "a click of another mouse, too" '[ $(times "$P 1 700 500" show0) = 1 ] && heard "other mouse: click" live'
  play "click 273"; sleep 0.3; yes "with the right button" '[ $(times "$P 2 700 500" show0) = 1 ]'
  play "wheel 15" "wheel 15"; sleep 0.5; yes "and the wheel" 'heard "show: wheel" show0 && heard "other mouse: wheel" live'
  play "click" "sleep 40" "click" "sleep 40" "click"; sleep 0.6; yes "three quick ones" '[ $(times "$P 1" show0) = 5 ]'
  yes "each has an end" '[ $(times "$P" show0) = $(times "show: release" show0) ]'
  say latch laser; sleep 0.4; n=$(times "$P" show0)
  play "click"; sleep 0.2; yes "afterwards they go straight there" '[ $(times "$P" show0) = $((n + 1)) ]'
  # Dragging, over a window that is no show.
  kill "$(pid show0)"; sleep 0.3; editor
  say set nexthold=pan; say latch spotlight; play "move 960 540" "sleep 100"
  say press nexthold 900; for i in 1 2 3 4 5; do WAIT=0.05 say drag 20 0; done; sleep 0.15; shot drag; sleep 1
  yes "a drag gets through" 'heard "show: drag" edit && [ $(times "$P 1" edit) = 1 ] && [ $(times "show: release 1" edit) = 1 ]'
  yes "and is over" 'has "effect=spotlight" && [ $(times "sent: down" live) = $(times "sent: up" live) ]'
  say latch spotlight; sleep 0.3
  # A drawing: everything goes through.
  say set light=draw; play "move 900 500"; say light 1; play "sweep 900 500 1000 500 300 125"; say light 0; sleep 0.7
  n=$(times "$P" edit); play "click"; sleep 0.2
  yes "while there is a drawing, clicks go straight through" 'has "ink=1" && [ $(times "$P" edit) = $((n + 1)) ]'
  say quit; sleep 0.4
}

# While an effect is on, taps land on us as well.
part_touch() {
  begin --width 1920 --height 1080; slides 0; live; say set centre=0
  play "tap 600 300"; sleep 0.3; yes "without an effect a tap goes straight to the show" '[ $(times "$P 1 600 300" show0) = 1 ]'
  say latch spotlight; play "move 200 600" "sleep 300" "tap 610 310" "sleep 400" "tap 700 400 1"; sleep 0.5
  yes "with one, too, to where the finger was" '[ $(times "$P 1 610 310" show0) = 1 ] && [ $(times "$P 1 700 400" show0) = 1 ] && [ $(times "$P" show0) = 3 ]'
  yes "each has an end, and counts as a click" '[ $(times "show: release" show0) = 3 ] && [ $(times "other mouse: click" live) = 2 ]'
  yes "the spotlight stays where the mouse is" 'has "effect=spotlight.*pointer=1,200.0,600.0"'
  play "click"; sleep 0.4; yes "and the mouse goes on" '[ $(times "$P 1 200 600" show0) = 1 ]'
  say latch spotlight; sleep 0.5; play "tap 620 320"; sleep 0.3; yes "afterwards they go straight there again" '[ $(times "$P 1 620 320" show0) = 1 ]'
  say quit; sleep 0.4
}

part_esc() {
  begin --width 1920 --height 1080; slides 0; live
  say latch laser; sleep 0.4; play "keydown 1" "sleep 60"; has "effect=none" && play "sleep 300" "keyup 1"; sleep 0.4
  yes "the very first Esc: nothing of it reaches the show, not even its release" 'has "effect=none" && ! heard "show: \(key\|up\)" show0'
  yes "which has the keyboard again" 'has "running=1 open=1" && grep window: "$L" | tail -1 | grep -q focused=1'
  play "key 1"; sleep 0.2; yes "Esc belongs to the show" '[ $(times "$ESC" show0) = 1 ]'
  say latch spotlight; sleep 0.4; play "key 1"; sleep 0.3
  yes "the first Esc ends the effect" 'has "effect=none" && [ $(times "$ESC" show0) = 1 ] && heard "other key: 27" live'
  sleep 0.3; play "key 1"; sleep 0.2; yes "the second one is for the show" '[ $(times "$ESC" show0) = 2 ]'
  say set action=end; say latch spotlight; sleep 0.4; say press action; sleep 0.8
  yes "\"end the show\" on a button gets there" '[ $(times "$ESC" show0) = 3 ]'
  play "key 1"; sleep 0.2; yes "and Esc is free again" '[ $(times "$ESC" show0) = 4 ]'
  sleep 1; yes "nothing of it stays in the settings of KDE" '! grep -q end-effect "$XDG_CONFIG_HOME/kglobalshortcutsrc"'
  say quit; sleep 0.4
}

part_clock() {
  begin --width 1920 --height 1080 --output-count 2; slides 1; live
  yes "two screens, the show on the second" 'has "screens=2 windows=1 running=1 open=1"'
  shot c0; shot c0b Virtual-1; say set centre=0; say set timer=1; say timer; sleep 0.5; shot clock; shot clock2 Virtual-1
  yes "a clock on the first screen" '[ "$(rgb clock 960 125)" = 1a1a1d ]'
  yes "and none on the second" 'near $(px clock2 960 125) $(px c0b 960 125) 0'
  play "move 960 30" "sleep 100" "down" "sweep 960 30 500 600 300 60" "up"; sleep 0.4; shot clock-moved
  yes "it can be dragged" 'heard "clock moved" live && [ "$(rgb clock-moved 960 125)" = "$(rgb c0 960 125)" ] && [ "$(rgb clock-moved 500 695)" = 1a1a1d ]'
  play "swipe 500 600 960 200"; sleep 0.4; shot clock-swiped
  yes "with a finger as well" '[ $(times "clock moved" live) = 2 ] && [ "$(rgb clock-swiped 500 695)" = "$(rgb c0 500 695)" ] && [ "$(rgb clock-swiped 960 295)" = 1a1a1d ]'
  n=$(times "show: key" show1); play "key 109"; sleep 0.2
  yes "and the show keeps the keyboard" '[ $(times "show: key" show1) = $((n + 1)) ]'
  play "move 2500 520" "click"; sleep 0.2; yes "everything else goes through" '[ $(times "$P" show1) = 1 ]'
  say latch laser; play "move 900 300" "sleep 150" "sweep 900 300 2630 440 400 125" "sleep 200"; shot over Virtual-1
  yes "the laser goes over to the other screen" 'ring over 719 440 && has "pointer=1,2630"'
  say latch laser; sleep 0.3
  say toast "On this screen"; sleep 0.4; shot toast2 Virtual-1
  yes "a message on the screen with the pointer" '[ $(px toast2 880 948) -lt 120 ]'
  say quit; sleep 0.4
}

part_lens() {
  begin --width 1920 --height 1080; slides 0; live; say set centre=0
  play "move 960 540"; say latch magnifier; play "sweep 900 500 960 540 200 125"; sleep 0.8; shot lens
  yes "the magnifier is there" 'has "effect=magnifier"'
  play "key 106"; sleep 1.3; shot lens-next
  yes "it shows the next slide a moment later" '[ "$(rgb lens-next 60 60)" = e6c8aa ] && [ "$(rgb lens 940 540)" = c8d2dc ] && [ "$(rgb lens-next 940 540)" = e6c8aa ]'
  say latch magnifier; sleep 0.5; shot lens-after
  yes "gone afterwards" '[ "$(rgb lens-after 60 60)" = e6c8aa ]'
  kill "$(pid show0)"; sleep 0.4; editor
  say latch magnifier; play "sweep 900 500 960 540 200 125"; sleep 0.8; shot lens-desk
  yes "without a show, too" 'has "effect=magnifier"'
  say latch magnifier; sleep 0.4; say quit; sleep 0.4
}

# The effects once more on the slide in the presenter view, which is at 96,90 there and half as large. In thousandths of the slide.
part_presenter() {
  begin --width 1920 --height 1080 --output-count 2; slides 0 libreoffice-impress presenter; slides 1 libreoffice-impress slide; live
  big() { rgb "$1" $((1920 * $2 / 1000)) $((1080 * $3 / 1000)); }
  small() { rgb "$1" $((96 + 960 * $2 / 1000)) $((90 + 540 * $3 / 1000)); }
  to() { echo "$((1920 + 1920 * $1 / 1000)) $((1080 * $2 / 1000))"; }
  say set centre=0; play "move $(to 500 230)"; say latch spotlight; play "sweep $(to 520 240) $(to 500 230) 200 125"
  for i in $(seq 40); do applog "the slide was found" && break; sleep 0.1; done; sleep 0.4; shot p-spot; shot p-spot1 Virtual-1
  yes "the slide in the presenter view is found" 'applog "the slide was found"'
  yes "it is dimmed as well, but around the same place" '[ $(small p-spot 500 230) = f0f0f0 ] && [ $(small p-spot 950 950) = $(big p-spot1 950 950) ] && [ $(small p-spot 950 950) != f0f0f0 ]'
  yes "and nothing beside it" '[ $(rgb p-spot 60 80) = 1a1a1a ] && [ $(rgb p-spot 1500 900) = 1a1a1a ]'
  say latch spotlight; sleep 0.5
  say latch magnifier; play "sweep $(to 740 500) $(to 760 520) 200 125"; sleep 1; shot p-lens; shot p-lens1 Virtual-1
  yes "the magnifier" '[ $(small p-lens 820 520) = 3c965a ] || [ $(small p-lens 825 520) = e6b428 ]'
  yes "as on the show" 'near $(px p-lens $((96 + 960 * 825 / 1000)) $((90 + 540 * 520 / 1000))) $(px p-lens1 $((1920 * 825 / 1000)) $((1080 * 520 / 1000)))'
  say latch magnifier; sleep 0.5
  play "move $((96 + 192)) $((90 + 124))"; say set light=laser; say light 1; sleep 0.4
  yes "begins in the presenter view: the same place of the show" 'state | grep -Eq "pointer=1,23(0[2-9]|1[0-9]).*,(24[4-9]|25[0-2])"'
  play "move 2500 600"; play "move 300 610"; sleep 0.3
  yes "while the button is held it stays on the show" 'state | grep -Eq "pointer=1,19[12][0-9].*,6(09|1[01])"'
  say light 0; sleep 0.4; play "move 300 610"; sleep 0.3
  yes "... and then it may leave" 'state | grep -Eq "pointer=.,300"'
  say set light=draw; play "move $(to 200 230)"; say light 1; play "sweep $(to 200 230) $(to 500 230) 400 125"; say light 0; sleep 0.8; shot p-ink; shot p-ink1 Virtual-1
  yes "a drawing, too" '[ $(big p-ink1 350 230) = ff3b30 ] && [ $(small p-ink 350 230) = ff3b30 ]'
  say set action=clear; say press action; sleep 0.6; shot p-after
  yes "wiped" '[ $(small p-after 350 230) = f0f0f0 ] && [ $(small p-after 950 950) = f0f0f0 ]'
  say quit; sleep 0.4
}

part_mirrored() {
  begin --width 1920 --height 1080 --output-count 2; slides 0; live; say set centre=0
  yes "two screens at first" 'has "screens=2"'
  kscreen-doctor output.2.position.0,0 >/dev/null 2>&1; sleep 1.2
  yes "then they count as one" 'has "screens=1" && grep -q "mirrored=1" "$L"'
  shot m0; say latch spotlight; play "move 960 540" "sleep 300"; shot mirrored; shot mirrored2 Virtual-1
  B0=$(px m0 60 60)
  yes "as dark as with one, on both" 'near $(px mirrored 60 60) $((B0 * 28 / 100)) 2 && near $(px mirrored2 60 60) $((B0 * 28 / 100)) 2'
  kscreen-doctor output.2.position.1920,0 >/dev/null 2>&1; sleep 1.2; shot m1
  yes "a change of the screens ends the effect" 'has "effect=none" && has "screens=2" && near $(px m1 60 60) $B0 0'
  say quit; sleep 0.4
}

part_scaled() {
  begin --width 1920 --height 1080 --scale 1.5; slides 0; live; say set centre=0; say state  # of 2880x1620 pixels
  yes "150 %" 'grep -q "screen: 0,0 1920x1080" "$L" && applog "150 %"'
  shot s0; say latch spotlight; play "move 600 500" "sleep 400"; shot scaled
  B0=$(px s0 60 60)
  yes "as large as it should be" 'near $(px scaled 60 60) $((B0 * 28 / 100)) 2 && near $(px scaled 1120 720) $B0 0 && near $(px scaled 1300 400) $((B0 * 28 / 100)) 2'
  say latch spotlight; sleep 0.4; say latch magnifier; sleep 0.9; shot scaled-lens
  say latch magnifier; sleep 0.4; say latch laser; play "move 710 520" "sleep 200"; shot scaled-laser
  yes "the laser is where the pointer is" 'ring scaled-laser 1079 780'
  yes "KWin did not complain" '! applog "did not like"'
  say quit; sleep 0.4
}

part_restart() {
  begin --width 1920 --height 1080; slides 0; live; say set centre=0; say latch spotlight; play "move 960 540" "sleep 300"
  kill -KILL "$(pid kwin)"; sleep 1.2
  yes "KWin is gone, we are not" 'has "effect=none ink=0 draws=0"'
  start_kwin --width 1920 --height 1080; sleep 1.5; slides 0
  yes "it is there again, and so is everything" 'has "draws=1 lens=1 sees=1 places=1 esc=2 screens=1 windows=1 running=1"'
  shot r0; say latch spotlight; play "move 960 540" "sleep 300"; shot restarted
  yes "the spotlight, too" 'near $(px restarted 60 60) $(($(px r0 60 60) * 28 / 100)) 2'
  play "key 1"; sleep 0.3; yes "and Esc" 'has "effect=none"'
  say quit; sleep 0.4
}

part_refused() {
  begin --width 1920 --height 1080; slides 0
  cp "$T" "$N/unknown"; bridge "$N/unknown"
  yes "no permission: no magnifier, not into the middle, the rest works" 'has "draws=1 lens=0 sees=1 places=0 esc=2"'
  yes "and the user is told" 'grep -q "note: The magnifier needs" "$L"'
  play "move 400 430"; say latch spotlight; sleep 0.4; shot refused
  yes "the spotlight begins where the pointer is" '[ $(px refused 420 460) -gt 180 ] && [ $(px refused 1550 960) -lt 80 ]'
  play "move 700 500" "sleep 100" "click"; sleep 0.5
  yes "a click of another mouse gets through" '[ $(times "$P 1 700 500" show0) = 1 ] && [ $(times "show: release" show0) = 1 ]'
  play "click 273"; sleep 0.5; yes "with the right button, too" '[ $(times "$P 2 700 500" show0) = 1 ] && [ $(times "show: release 2" show0) = 1 ]'
  play "wheel 10"; sleep 0.6; yes "and the wheel" '[ $(times "show: wheel -180" show0) = 1 ]'
  play "sideways 10"; sleep 0.6; yes "also sideways" '[ $(times "show: sideways -180" show0) = 1 ]'
  say set tap=click; say press tap; sleep 0.5; yes "and one of the remote" '[ $(times "$P 1 700 500" show0) = 2 ]'
  yes "the spotlight is still there and ours is the pointer" 'has "effect=spotlight.*pointer=1,700.0,500.0"'
  play "key 1"; sleep 0.4; say latch magnifier; sleep 0.3; yes "the magnifier does nothing" '! has "effect=magnifier"'
  say quit; sleep 0.4
}

part_crash() {
  begin --width 1920 --height 1080; slides 0; live; sleep 1; say set centre=0; say latch spotlight; play "move 960 540" "sleep 300"
  shot c0; say crash; sleep 2.5; shot crashed
  yes "after a crash nothing is left on the screen" '[ $(px c0 60 60) -lt 90 ] && near $(px crashed 60 60) 210 6'
  n=$(times "$ESC" show0); play "key 1"; sleep 0.3
  yes "Esc is free" 'heard "guard: cleaning up" live && [ $(times "$ESC" show0) = $((n + 1)) ]'
  yes "it was started again and works" '[ $(times ready: live) = 2 ] && has "sees=1"'
  say latch laser; sleep 0.4; say hang; sleep 14; play "key 1"; sleep 0.3
  yes "after a hang as well" '[ $(times "guard: again" live) = 2 ] && [ $(times "$ESC" show0) = $((n + 2)) ]'
  say set centre=0; say set light=draw; play "move 300 330"; say light 1; play "sweep 300 330 900 330 300 125"; say light 0; sleep 0.8
  yes "only a drawing" 'has "effect=none ink=1"'
  say hang; sleep 14; play "key 1"; sleep 0.3; shot hung
  yes "... a hang then, too" '[ $(times "guard: again" live) = 3 ] && [ $(times "$ESC" show0) = $((n + 3)) ] && [ "$(rgb hung 600 330)" != ff3b30 ]'
  # The guard as well: then only the script inside KWin is left.
  say latch laser; sleep 1; local p; p=$(pid live); kill -KILL "$p" $(pgrep -P "$p"); sleep 0.5
  play "key 1"; sleep 6.5; play "key 1"; sleep 0.3
  yes "both killed: Esc is free a moment later" '[ $(times "$ESC" show0) -ge $((n + 4)) ]'
}

# The program itself, as it is installed.
part_real() {
  begin --width 1920 --height 1080; slides 0
  bg app env QT_QPA_PLATFORM=wayland "$B/freelight" --background --demo=spotlight
  sleep 2; play "move 800 530" "sleep 200"; shot real
  yes "freelight shows its effect" '[ $(px real 60 60) -lt 90 ] && [ $(px real 740 430) -gt 180 ]'
  yes "with everything" 'applog "windows 1, pictures 1, into the middle 1, Esc 1"'
  play "key 1"; sleep 0.5; shot real-esc; yes "Esc ends it" '[ $(px real-esc 60 60) -gt 180 ]'
  "$B/freelight" --quit; sleep 0.8; yes "it ends" 'applog "Freelight exiting"'
  bg app env QT_QPA_PLATFORM=wayland "$B/freelight" --background --demo=laser
  sleep 1.8; kill -SEGV "$(pgrep -P "$(pid app)")"; sleep 2
  n=$(times "$ESC" show0); play "key 1"; sleep 0.3; yes "after a crash Esc is free" '[ $(times "$ESC" show0) = $((n + 1)) ]'
}

# Qt ends the program when KWin goes. Its guard starts it again as soon as there is a new one, but only if all went well for a minute: so
# this takes long, and only runs when it is asked for.
part_minute() {
  begin --width 1920 --height 1080
  bg app env QT_QPA_PLATFORM=wayland "$B/freelight" --background; sleep 62
  kill -KILL "$(pid kwin)"; sleep 1.5; start_kwin --width 1920 --height 1080; sleep 2
  yes "the program is there again after a new start of KWin" '[ $(grep -c "desktop: kde" "$XDG_STATE_HOME/freelight/freelight.log") = 2 ] && [ -n "$(pgrep -P "$(pid app)")" ]'
  "$B/freelight" --quit; sleep 0.5
}

# KDE locks by itself after a while, and for some seconds any motion opens it again. Ours is none.
part_lock() {
  nest_stop; nest_start
  XDG_CONFIG_HOME=$(mktemp -d "$N/config-XXXXXX"); XDG_STATE_HOME=$(mktemp -d "$N/state-XXXXXX")
  printf '[Daemon]\nAutolock=true\nTimeout=1\nLockGrace=5\n' >"$XDG_CONFIG_HOME/kscreenlockerrc"
  QT_QUICK_BACKEND=software LOCKER= start_kwin --width 1280 --height 720
  locked() { gdbus call --session -d org.freedesktop.ScreenSaver -o /ScreenSaver -m org.freedesktop.ScreenSaver.GetActive 2>/dev/null | grep -q true; }
  live; say set centre=0; play "move 600 300"; say latch spotlight; sleep 1
  yes "a spotlight that stays" 'has "effect=spotlight" && ! locked'
  for i in $(seq 200); do locked && break; [ $i -gt 100 ] && has "effect=none" && break; sleep 0.5; done; sleep 3
  yes "the screen locks: the effect ends, and it stays locked" 'has "effect=none" && locked'
}

# LibreOffice Impress with its presenter console: the slides on one screen, notes and next slide on the other, which has the keyboard.
part_impress() {
  command -v soffice >/dev/null || { echo "skip  no Impress"; return; }
  begin --width 1280 --height 720 --output-count 2
  local home; home=$(mktemp -d "$N/office-XXXXXX")
  cp /usr/lib/libreoffice/share/template/common/presnt/Beehive.otp "$home/a.otp"
  live
  bg office env HOME="$home" QT_QPA_PLATFORM=wayland GDK_BACKEND=wayland SAL_USE_VCLPLUGIN="${VCL:-gtk3}" \
    soffice -env:UserInstallation="file://$home/profile" --norestore --nologo --nofirststartwizard "$home/a.otp"
  for i in $(seq 40); do has "windows=1" && break; sleep 0.5; done; sleep 4
  say set action=start; say press action; sleep 4
  shot i-0; shot i-1 Virtual-1; state >/dev/null; grep window: "$L" | tail -3
  yes "Impress: the show is found" 'has "running=1 open=1"'
  say set timer=1; say timer; sleep 0.5; shot i-clock0; shot i-clock1 Virtual-1
  # Both screens are full and neither is the one of a laptop: then nobody knows who sees what, and there is no clock.
  yes "Impress: no clock over the slides" '[ "$(rgb i-clock1 640 125)" = "$(rgb i-1 640 125)" ]'
  sleep 3; say set light=spotlight; say light 1; sleep 0.6; shot i-spot0; shot i-spot1 Virtual-1; say light 0; sleep 0.5
  yes "Impress: the spotlight begins in the middle of the slides" '[ $(px i-spot1 640 360) -gt 250 ] && [ $(px i-spot1 640 700) -lt 90 ]'
  say latch magnifier; play "sweep 1900 300 1800 100 200 125"; sleep 1; shot i-lens1 Virtual-1
  play "key 1"; sleep 0.5; yes "Impress: Esc only ends the effect" 'has "effect=none" && has "open=1"'
  play "key 1"; sleep 1.5; yes "Impress: and then the show" 'has "open=0"'
  say quit; sleep 0.4
}

# A compositor with a layer shell that is not KWin: what works without KWin.
part_sway() {
  command -v sway >/dev/null && command -v grim >/dev/null || { echo "skip  no sway or no grim"; return; }
  nest_stop; nest_start
  local before=$WAYLAND_DISPLAY
  XDG_STATE_HOME=$(mktemp -d "$N/state-XXXXXX")
  printf 'output HEADLESS-1 resolution 1920x1080 position 0,0\ndefault_border none\nxwayland disable\n' >"$N/sway.conf"
  rm -f "$XDG_RUNTIME_DIR"/wayland-*
  bg sway env -u WAYLAND_DISPLAY XDG_CURRENT_DESKTOP=sway WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1 WLR_RENDERER=pixman sway -c "$N/sway.conf"
  for i in $(seq 50); do WAYLAND_DISPLAY=$(ls "$XDG_RUNTIME_DIR" | grep -E '^wayland-[0-9]+$' | head -1); [ -n "$WAYLAND_DISPLAY" ] && break; sleep 0.1; done
  local of=$XDG_CURRENT_DESKTOP; XDG_CURRENT_DESKTOP=sway
  slides 0
  XDG_CURRENT_DESKTOP=Budgie:GNOME live
  yes "a desktop with a layer shell that also calls itself GNOME" 'heard "ready: kde" live && has "draws=1"'
  say quit; sleep 0.6; bridge
  gshot() { grim "$SHOTS/$1.png"; }
  yes "sway: effects, and what is missing is said" 'has "draws=1 lens=0 sees=0 places=0 esc=0" && grep -q "note: Freelight cannot tell here" "$L"'
  say set centre=0; play "move 700 500"; gshot s-0; say latch spotlight; play "sweep 700 500 900 400 200 125"; sleep 0.4; gshot s-spot
  yes "sway: the spotlight is where the pointer is" '[ $(px s-spot 60 60) -lt 90 ] && [ $(px s-spot 850 360) -gt 180 ] && has "pointer=1,900.0,400.0"'
  yes "sway: no word of Esc" '! has "esc=2"'
  say set tap=click; say press tap; sleep 0.6
  yes "sway: a click of the remote gets through" '[ $(times "$P 1 900 400" show0) = 1 ]'
  play "move 600 500" "sleep 100" "click"; sleep 0.5; yes "sway: a click of another mouse, too" '[ $(times "$P 1 600 500" show0) = 1 ]'
  play "click 273"; sleep 0.5; yes "sway: ... with the right button" '[ $(times "$P 2 600 500" show0) = 1 ]'
  say latch spotlight; sleep 0.6; gshot s-1; n=$(times "$P" show0)
  play "click"; sleep 0.2
  yes "sway: gone afterwards, and clicks go straight there" '[ $(times "$P" show0) = $((n + 1)) ]'
  say latch laser; play "sweep 900 400 510 310 200 125"; sleep 0.2; gshot s-laser
  yes "sway: the laser" 'ring s-laser 519 310'
  say latch laser; say toast Hello; sleep 0.3; gshot s-toast; yes "sway: a message" '[ $(px s-toast 935 948) -lt 120 ]'
  yes "sway did not complain" '! applog "did not like"'
  say quit; sleep 0.4; nest_stop
  WAYLAND_DISPLAY=$before XDG_CURRENT_DESKTOP=$of
}

permit "$T"; permit "$B/freelight"
for p in $PARTS; do echo "== $p"; "part_$p"; done
echo "$count checks, $bad failed"
[ $bad = 0 ] && echo "all good"
exit $((bad > 0))
