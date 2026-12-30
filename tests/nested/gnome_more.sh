#!/bin/bash
# What gnome.sh leaves out: why there is no extension and what the user is told, other scales, long strokes, how fast it follows, and that
# it does not matter who is there first. Each part has a GNOME Shell of its own.
#   tests/nested/gnome_more.sh <folder with test_qt_gnome> [folder for pictures] [notes|scales|pen|impress]
set -u
B=$(cd "$1" && pwd); T=$B/test_qt_gnome
[ -n "${2:-}" ] && SHOTS=$2
part=${3:-all}
NEST=${NEST:-gnome} . "$(dirname "$0")/gnome_env.sh"
trap nest_stop EXIT
export LANG=de_DE.UTF-8
says() { is "$1" 'say notes | head -1' "$2"; }

if [ "$part" = all ] || [ "$part" = notes ]; then
  echo "--- without the extension"
  nest_start; desk tray
  WITHOUT=1 shell_start --virtual-monitor 1920x1080
  drive; sleep 0.5
  says "not installed" 'note ! *Installiere die Freelight-Erweiterung*'
  is "nothing works, nothing breaks" 'say state | head -1' 'can animations'
  say light laser >/dev/null; say hold 900 >/dev/null; wait_ 300; say message Hallo >/dev/null
  is "the remote does not show what cannot be shown" 'say state | grep "^show"' '*effect none*'
  cp -r "$HERE/../../linux/gnome-extension" "$EXT/$UUID"
  say quit; gone "$(pid drive)"; drive; sleep 0.5
  says "installed, but GNOME has not looked since" 'note ! Melde dich einmal ab*'

  echo "--- the shell starts again, the app is there"
  # As at login, when the app is faster. It cannot stay without a compositor, so it is asked over X11, where there is none: only the bus counts.
  say quit; gone "$(pid drive)"
  kill "$(pid gnome)"; gone "$(pid gnome)"; unset WAYLAND_DISPLAY
  export QT_QPA_PLATFORM=offscreen FREELIGHT_DESKTOP=gnome
  drive; sleep 0.3
  is "no GNOME yet" 'say state | head -1' 'can animations'
  shell_again --virtual-monitor 1920x1080
  is "GNOME comes: everything works" 'say state | head -1' 'can draws lens sees places esc'
  say latch spotlight >/dev/null; wait_ 400
  is "... really" light 'spotlight 1.0'
  kill "$(pid gnome)"; gone "$(pid gnome)"; sleep 2
  is "GNOME goes: nothing works" 'say state | sed -n "1p;\$p"' $'can\n*effect none*'
  sed -i 's/"45".*"51"/"12"/' "$EXT/$UUID/metadata.json"
  shell_again --virtual-monitor 1920x1080; sleep 1.7
  says "a GNOME it is not made for" 'note - Die Erweiterung kennt diese GNOME-Version noch nicht*'
  cp "$HERE/../../linux/gnome-extension/metadata.json" "$EXT/$UUID/"; echo '// as it was before an update' >>"$EXT/$UUID/effects.js"
  kill "$(pid gnome)"; gone "$(pid gnome)"; shell_again --virtual-monitor 1920x1080
  is "an older one still works" 'say state | head -1' 'can draws*'
  says "... and the user is told" 'note ! Freelight wurde aktualisiert*'
  cp "$HERE/../../linux/gnome-extension/effects.js" "$EXT/$UUID/"  # the package brings the new one, and Freelight starts again
  export QT_QPA_PLATFORM=offscreen  # or it would go with the shell
  say quit; gone "$(pid drive)"; drive; sleep 0.3
  says "... until the next login, for GNOME has the old code still" 'note ! Freelight wurde aktualisiert*'
  kill "$(pid gnome)"; gone "$(pid gnome)"; shell_again --virtual-monitor 1920x1080
  is "... then no more" 'say state | head -1; say notes | grep -c aktualisiert' $'can draws*\n0'

  echo "--- another program is faster"
  as_other() { js "Gio.DBus.session.call('io.github.naturian.Freelight.Shell', '/io/github/naturian/Freelight/Shell', 'io.github.naturian.Freelight.Shell1', '$1', null, null, 0, -1, null, null); await wait(300)" >/dev/null; }
  say quit; gone "$(pid drive)"; as_other Hello; drive; sleep 5
  says "it has the extension" 'note - Die Freelight-Erweiterung antwortet nicht*'
  as_other Bye; sleep 10.5
  is "it leaves: everything works" 'say state | head -1' 'can draws lens sees places esc'
  say quit; unset FREELIGHT_DESKTOP; export QT_QPA_PLATFORM=wayland
fi

# In real pixels: a screen of 3840x2160 at 200 %, both ways GNOME has for it, and the odd scales.
scales() {
  nest_start; desk tray
  BEFORE="gsettings set org.gnome.mutter experimental-features \"[$1]\"" shell_start --virtual-monitor 2880x1620
  screens "0,0,$2,0"
  play slides libreoffice-impress 0 'Folien'
  drive
  scale=$(js 'return global.display.get_monitor_scale(0)')  # 175 % is 1.7476
  u=$(js 'return global.stage.width / 2880')  # units of the stage for each pixel
  at() { python3 -c "print(round($1 * $u))"; }  # near moves the pointer in units, compare counts in pixels
  js 'move(global.stage.width - 5, global.stage.height - 5); await wait(300)' >/dev/null; shot before false >/dev/null
  for e in spotlight:20 squarelight:5000:20 laser:900:40 magnifier:200000:40000; do
    IFS=: read -r fx few much <<<"$e"
    say show "$fx"; js "move($(at 1200), $(at 750)); await wait(500)" >/dev/null; shot "$fx-$3" false >/dev/null
    is "$fx at $3" "'$T' compare '$SHOTS/before.png' '$SHOTS/$fx-$3.png' $scale $(at 1200) $(at 750) $fx few=$few much=${much:-1} units=$u" 'as wanted*'
    say show none; wait_ 350
  done
  say message "Laserpunkt an – Esc beendet"; wait_ 300; shot "message-$3" false >/dev/null
  is "the message at $3 is in one line" 'js "return ours()._effects._toast.actor.clutter_text.get_layout().get_line_count()"' 1
  say quit
}
if [ "$part" = all ] || [ "$part" = scales ]; then
  echo "--- other scales"
  scales "'scale-monitor-framebuffer'" 1.25 125
  scales "'scale-monitor-framebuffer'" 1.75 175
  scales "'scale-monitor-framebuffer'" 2 200
  scales "" 2 200-old
fi

if [ "$part" = all ] || [ "$part" = pen ]; then
  echo "--- pen, and how fast it follows"
  nest_start; desk tray; shell_start --virtual-monitor 1920x1080 --virtual-monitor 1920x1080
  screens 0,0,1,0 1920,0,1,1
  play slides libreoffice-impress 0 'Folien'
  drive
  say show draw; js 'move(1700, 300); await wait(60); for (let x = 1700; x <= 2300; x += 60) { move(x, 300 + (x % 120)); await wait(16); } await wait(200)' >/dev/null
  shot pen-two-screens false >/dev/null
  is "a stroke over two screens is on both" 'js "return ours()._effects._places.map(p => p.tiles.size > 0)"' '\[true,true\]'
  say show none; say wipe; say latch draw >/dev/null
  js 'move(400, 300); await wait(60); for (let x = 400; x <= 800; x += 40) { move(x, 300 + (x % 80)); await wait(16); } await key(Clutter.KEY_Escape); await wait(1700)' >/dev/null
  is "cleared while drawing: it does not come back" left "$NOTHING"
  say show draw
  js 'for (let i = 0; i < 700; ++i) { move(960 + 700 * Math.cos(i / 7) * i / 700, 540 + 450 * Math.sin(i / 7) * i / 700); await wait(4); } await wait(200)' >/dev/null
  say show none; wait_ 400; shot pen-long false >/dev/null
  js 'const p = ours()._effects._places[0]; return `tiles: ${ours()._effects._drawing.length}, the fullest has ${Math.max(...[...p.tiles.values()].map(t => t.lines.length))} pieces`'
  say show laser
  js 'const e = ours()._effects; let n = 0, worst = 0, took = 0; const f = e._frame; e._frame = function () { const a = GLib.get_monotonic_time(); const r = f.call(this); const d = GLib.get_monotonic_time() - a; took += d; worst = Math.max(worst, d); ++n; return r; };
    let m = 0; const s = tracker.connect("position-invalidated", () => ++m); const from = GLib.get_monotonic_time();
    for (let i = 0; i < 400; ++i) { by(1, 0); await wait(2); }
    tracker.disconnect(s); delete e._frame; const ms = (GLib.get_monotonic_time() - from) / 1000;
    return `${m} moves in ${ms.toFixed(0)} ms, ${n} pictures, ${(took / n).toFixed(0)} us each in our code, at most ${worst}`'
  is "it is where the pointer is" 'js "const [p] = tracker.get_pointer(), d = ours()._effects._dot; await wait(1000); const [x, y] = d.actor.get_transformed_position(); return Math.abs(x + d.actor.width / 2 - p.x) <= 2 && Math.abs(y + d.actor.height / 2 - p.y) <= 2"' true
  n=$(js 'const e = ours()._effects; await wait(500); let n = 0; const f = e._frame; e._frame = function () { ++n; return f.call(this); }; await wait(1000); delete e._frame; return n')
  is "nothing runs while nothing moves" "echo $n" 0
  say show none; say message Hallo >/dev/null
  n=$(js 'const e = ours()._effects; await wait(400); let n = 0; const f = e._frame; e._frame = function () { ++n; return f.call(this); }; await wait(400); delete e._frame; return n')
  is "... nor while a message only stands there" "echo $n" 0
  say wipe; wait_ 1200
  is "nothing is left" left "$NOTHING"
  yes "... and all of it was given back" none_left
  say quit
fi
if { [ "$part" = all ] || [ "$part" = impress ]; } && command -v soffice >/dev/null; then
  echo "--- a real show"
  nest_start; desk tray; shell_start --virtual-monitor 1920x1080 --virtual-monitor 1920x1080
  screens 0,0,1,0 1920,0,1,1
  rm -rf "$N/lo" "$N/.~lock"*
  page='<draw:page draw:name="N"><draw:frame svg:x="2cm" svg:y="2cm" svg:width="20cm" svg:height="3cm"><draw:text-box><text:p>Folie N</text:p></draw:text-box></draw:frame></draw:page>'
  cat >"$N/show.fodp" <<END
<?xml version="1.0" encoding="UTF-8"?>
<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0"
 xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0"
 office:version="1.3" office:mimetype="application/vnd.oasis.opendocument.presentation"><office:body><office:presentation>
${page//N/1}${page//N/2}</office:presentation></office:body></office:document>
END
  bg impress env HOME="$N/home" soffice "-env:UserInstallation=file://$N/lo" --norestore --nologo --show "$N/show.fodp"
  for i in $(seq 30); do sleep 0.5; [ "$(js 'return windows().filter(w => w[2]).length')" = 2 ] && break; done
  drive
  is "Impress on two screens: a show, on the second one" 'say state | grep "^show"' 'show running open infront screen 1*'
  js 'move(2500, 400); await wait(200)' >/dev/null
  say latch magnifier >/dev/null; wait_ 500; shot impress false >/dev/null
  say timer >/dev/null; wait_ 1300
  js 'await key(Clutter.KEY_Escape)' >/dev/null; wait_ 600
  is "the first Esc ends the effect, not the show" 'say state | grep "^show"' 'show running open infront screen 1*effect none*'
  js 'await key(Clutter.KEY_Escape)' >/dev/null; wait_ 1500
  is "the second one ends it" 'say state | grep "^show"' 'show screen*'
  say quit
fi
[ $bad = 0 ] && echo "all good"
exit $bad
