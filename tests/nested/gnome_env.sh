# For the tests in a GNOME Shell without a screen. To be sourced:  NEST=name . gnome_env.sh
# shell_start [options of gnome-shell]; js 'code' runs it in the shell, see gnome_helper/extension.js; shot NAME
. "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/env.sh"
UUID=freelight@naturian.github.io
EXT=$XDG_DATA_HOME/gnome-shell/extensions
SHOTS=${SHOTS:-$N/shots}; mkdir -p "$SHOTS"; SHOTS=$(cd "$SHOTS" && pwd)  # the shell has another folder than we
export XDG_SESSION_TYPE=wayland XDG_CURRENT_DESKTOP=ubuntu:GNOME GSK_RENDERER=cairo GSETTINGS_BACKEND=keyfile
W=freelight-$NEST

# The extensions as they are in the worktree. WITHOUT=1: ours not.
shell_files() {
  rm -rf "$EXT"; mkdir -p "$EXT"
  cp -r "$HERE/gnome_helper" "$EXT/helper@freelight.test"
  mkdir "$EXT/other@freelight.test"  # somebody else's, started before ours
  echo 'export default class { enable() {} disable() {} }' >"$EXT/other@freelight.test/extension.js"
  echo '{"uuid": "other@freelight.test", "name": "Other", "description": "Somebody else", "shell-version": ["45", "46", "47", "48", "49", "50", "51"]}' >"$EXT/other@freelight.test/metadata.json"
  [ -n "${WITHOUT:-}" ] || cp -r "$HERE/../../linux/gnome-extension" "$EXT/$UUID"
}
shell_start() {
  shell_files
  rm -rf "$XDG_CONFIG_HOME/glib-2.0"
  gsettings set org.gnome.shell welcome-dialog-last-shown-version 99
  gsettings set org.gnome.desktop.session idle-delay 0
  gsettings set org.gnome.desktop.notifications show-banners false  # at the first start of a new user there is one, right in our picture
  gsettings set org.gnome.shell enabled-extensions "['helper@freelight.test', 'other@freelight.test'${ENABLED-, '$UUID'}]"
  [ -n "${BEFORE:-}" ] && eval "$BEFORE"
  shell_again "$@"
}
shell_again() {
  rm -f "$XDG_RUNTIME_DIR/$W"*
  bg gnome gnome-shell --headless --wayland --no-x11 --wayland-display=$W "$@"
  for i in $(seq 150); do gdbus call --session -d org.gnome.Shell -o /test -m test.Helper.Do 'return 1' >/dev/null 2>&1 && break; sleep 0.1; done
  js 'await wait(1200); Main.overview.hide(); await wait(600)' >/dev/null
  export WAYLAND_DISPLAY=$W QT_QPA_PLATFORM=wayland
}
js() { gdbus call --session --timeout 60 -d org.gnome.Shell -o /test -m test.Helper.Do "$1" 2>&1 | python3 -c 'import sys, ast
t = sys.stdin.read()
try: print(ast.literal_eval(t)[0])
except Exception: print("NO ANSWER", t)'; }
shot() { js "await shot('$SHOTS/$1.png', ${2:-true})"; }

# What the app does with a made-up remote: drive starts it, say COMMAND tells it something and prints what it answers, heard TEXT looks at
# all it has said. See tests/test_qt_gnome.cpp.
drive() {
  rm -f "$N/in"; mkfifo "$N/in"
  bg drive bash -c "exec '$T' drive <>'$N/in'"
  for i in $(seq 60); do grep -q '^ready' "$N/log/drive.log" && break; sleep 0.1; done
}
say() {
  local n; n=$(wc -l <"$N/log/drive.log")
  echo "$*" >"$N/in"
  for i in $(seq 60); do tail -n +$((n + 1)) "$N/log/drive.log" | grep -q '^done' && break; sleep 0.05; done
  tail -n +$((n + 1)) "$N/log/drive.log" | grep -v '^done'
}
# play NAME APP SCREEN TITLE [PICTURE]: another program, see there. Qt 6.4 leaves it to GNOME on which screen it is full.
play() {
  bg "$1" "$T" window "$2" "$3" "$4" ${5:-}; sleep 1
  [ "$3" = - ] || js "const w = global.get_window_actors().map(a => a.meta_window).find(w => w.get_title() === '$4');
    if (w.get_monitor() !== $3) { w.unmake_fullscreen(); await wait(300); w.move_to_monitor($3); await wait(300); w.make_fullscreen(); } await wait(300)" >/dev/null
}
screens() { python3 "$HERE/gnome_screens.py" "$@"; js 'await wait(700)' >/dev/null; }

# ---- checks. bad: 1 after the first that fails
bad=0
yes() { if eval "$2"; then echo "ok    $1"; else echo "FAIL  $1"; bad=1; fi; }
is() { local got; got=$(eval "$2"); if [[ "$got" == $3 ]]; then echo "ok    $1"; else echo "FAIL  $1: $got"; bad=1; fi; }
# The same, but it may take a while: without a graphics card and with few cores the shell is busy for a second or two after many pictures.
soon() { local got i; for i in $(seq 40); do got=$(eval "$2"); [[ "$got" == $3 ]] && { echo "ok    $1"; return; }; sleep 0.1; done; echo "FAIL  $1: $got"; bad=1; }
wait_() { js "await wait($1)" >/dev/null; }
NOTHING='{"seen":false,"hidden":false,"esc":false}'
# Nothing may be left, nor be taken more often than it was given back.
none_left() { [ "$(left)" = "$NOTHING" ] && [ "$(js 'return taken')" = '{"past":0,"focus":0}' ]; }
left() { js "const e = ours(); return {seen: !!layer()?.visible, hidden: !tracker.get_pointer_visible(), esc: !!e?._esc}"; }
light() { js "const e = ours()._effects; return e._effect + ' ' + e._places.map(p => p.dim.toFixed(1)).join(' ')"; }
# Is the picture what the other systems would draw? near NAME EFFECT X Y [most pixels that differ a little]
near() {
  local name=$1 fx=$2 x=$3 y=$4 few=${5:-20} r i; local much=${6:-$((few / 20))}
  js "move($x > 600 ? 20 : 1000, $y); await wait(50)" >/dev/null  # from afar: after a small step it may rest on the pixel beside
  say show "$fx"
  for i in 1 2 3; do  # a slow PC may need longer until it looks as it should
    js "move($x, $y); await wait($((i * 500)))" >/dev/null; shot "$name" false >/dev/null
    r=$("$T" compare "$SHOTS/before.png" "$SHOTS/$name.png" "$scale" "$x" "$y" "$fx" "wide=$wide" ${7:-})
    [[ $r =~ more\ than\ 2:\ ([0-9]+).*24:\ ([0-9]+) ]] && [ "${BASH_REMATCH[1]}" -le "$few" ] && [ "${BASH_REMATCH[2]}" -le "$much" ] && break
  done
  say show none; wait_ 350
  if [[ $r =~ more\ than\ 2:\ ([0-9]+).*24:\ ([0-9]+) ]] && [ "${BASH_REMATCH[1]}" -le "$few" ] && [ "${BASH_REMATCH[2]}" -le "$much" ]; then
    echo "ok    $name: as on X11 and KDE ($r)"
  else echo "FAIL  $name: $r"; bad=1; fi
}
before() { js 'move(1000, 700); await wait(300)' >/dev/null; shot before false >/dev/null; }

