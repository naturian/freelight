#!/bin/bash
# The extension inside a GNOME Shell without a screen, and the app that talks to it: everything it shows, the show, Esc, clicks, the clock,
# other screens, and that nothing is left on the screen whatever happens.
#   tests/nested/gnome.sh <folder with test_qt_gnome and freelight> [folder for pictures]
set -u
B=$(cd "$1" && pwd); T=$B/test_qt_gnome
[ -n "${2:-}" ] && SHOTS=$2
NEST=${NEST:-gnome} . "$(dirname "$0")/gnome_env.sh"
trap nest_stop EXIT
export LANG=de_DE.UTF-8
rm -rf "$XDG_CONFIG_HOME/freelight" "$XDG_STATE_HOME/freelight"
nest_start; desk tray
BEFORE="gsettings set org.gnome.mutter experimental-features \"['scale-monitor-framebuffer']\"" shell_start --virtual-monitor 1920x1080 --virtual-monitor 1920x1080
screens 0,0,1,0 1920,0,1,1 >/dev/null
play notes libreoffice-impress 1 'Folien'
play slides libreoffice-impress 0 'Vortragender'   # the last one has the keyboard
drive
echo "--- what is there"
is "everything works" 'say state | head -1' 'can draws lens sees places esc'
js 'St.Settings.get().uninhibit_animations()' >/dev/null  # GNOME has none where the processor draws
is "animations come..." 'say state | head -1' '*esc animations'
js 'St.Settings.get().inhibit_animations()' >/dev/null
is "... and go" 'say state | head -1' '*esc'
yes "both screens" '[ "$(say state | grep -c "^screen")" = 2 ]'
is "the show" 'say state | grep "^show"' 'show running open infront screen 1*'
is "nothing is shown yet" left "$NOTHING"

echo "--- one after the other"
scale=1 wide=1920; before
near spotlight spotlight 700 420
near squarelight squarelight 700 420 60
drawn() {  # NAME, and where it ends
  js "move($2 - 400, $3 - 200); await wait(100)" >/dev/null
  say area drag; say show squarelight
  js "await wait(300); for (let i = 19; i >= 0; --i) { move($2 - i * 20, $3 - i * 10); await wait(20); } await wait(500)" >/dev/null
  say area stay; js 'move(30, 30); await wait(300)' >/dev/null
  shot "$1" false >/dev/null
  is "an area that is drawn, and stays ($1)" '"$T" compare "$SHOTS/before.png" "$SHOTS/'$1'.png" $scale '"$2 $3"' squarelight area=1 stroke=20 wide=$wide' '*more than 24: 0*'
  say show none; say area none; wait_ 350
}
drawn area 900 700
near magnifier magnifier 700 420 900
near magnifier-corner magnifier 20 30 900
say look spotform 1; say look lensform 1; say look spotratio 25; say look lensratio 25
near spotlight-wide spotlight 700 420 60 0 ratio=25
near magnifier-wide magnifier 700 420 900 0 ratio=25
say look lensratio 10; near magnifier-square magnifier 700 420 900 0 ratio=10
say look spotform 0; say look lensform 0
near laser laser 700 420 150
js 'move(500, 500); await wait(100)' >/dev/null
say show draw
js 'for (let i = 20; i >= 0; --i) { move(900 - i * 20, 700 - i * 10); await wait(40); } await wait(200)' >/dev/null
shot pen false >/dev/null
is "the pen" '"$T" compare "$SHOTS/before.png" "$SHOTS/pen.png" 1 900 700 draw stroke=20 wide=1920' '*more than 24: 0*'
say show none; wait_ 400
is "the drawing stays, and takes Esc" left '{"seen":true,"hidden":false,"esc":true}'
is "... the app knows" 'say state | grep "^show"' '*effect none ink'
say show magnifier; js 'move(700, 600); await wait(400)' >/dev/null; shot pen-in-the-lens false >/dev/null; say show none
say wipe; wait_ 500
is "wiped, nothing is left" left "$NOTHING"
is "... and the app knows" 'say state | grep "^show"' '*effect none'
js 'await wait(200)' >/dev/null; shot after false >/dev/null
is "not a single pixel" '"$T" compare "$SHOTS/before.png" "$SHOTS/after.png" 1 900 700 none' 'most 0 *'
say message "Laserpunkt an – Esc beendet"; wait_ 300; shot message false >/dev/null
is "... all of it in one line" 'js "return ours()._effects._toast.actor.clutter_text.get_layout().get_line_count()"' 1
is "a message" left '{"seen":true,"hidden":false,"esc":false}'
wait_ 1500
is "... goes by itself" left "$NOTHING"
js 'move(960, 540); await wait(100)' >/dev/null
say show spotlight; wait_ 300
is "dimmed is the screen with the pointer" light 'spotlight 1.0 0.0'
js 'move(2500, 540); await wait(400)' >/dev/null; shot other-screen false >/dev/null
is "... and only that one" light 'spotlight 0.0 1.0'
say look spot 100; wait_ 200
is "another size in the middle: it stays" light 'spotlight 0.0 1.0'
say look spot 190; say show none; wait_ 350

echo "--- a hand that trembles"
"$T" port "$N/port.mjs" "$HERE/../../linux/gnome-extension/steady.js"
is "the extension calms it exactly as the app" 'js "return (await load(\"$N/port.mjs\")).result"' '6000 frames, 0 wrong, the same'
# trembles LEVEL: how far the lens moves to and fro meanwhile, and how far it is from the pointer after a step of 9, when the frames have ended
trembles() {
  say look steady "$1"; say show magnifier
  js "const e = ours()._effects, real = e._frame, at = [], T = 2 * Math.PI, lens = () => e._lens.actor.translation_x;
    let frames = 0;
    e._frame = () => { ++frames; return real.call(e); };
    move(600, 420); await wait(200);
    for (let i = 0; i < 150; ++i) {
      move(700 + Math.round(4 * Math.sin(T * 9.3 * i * 0.012) + 1.5 * Math.sin(T * 12.1 * i * 0.012 + 1)), 420); await wait(12);
      if (i > 60) at.push(lens());
    }
    move(700, 420); await wait(2500);
    const still = lens() - 700; frames = 0;
    move(709, 420); await wait(3000);
    const needed = frames; frames = 0; await wait(500);
    delete e._frame;
    return [Math.max(...at) - Math.min(...at) > 7, still, lens() - 709, needed > 200 ? needed : needed > 8, frames, e._later, e._timers.hand]"
  say show none; wait_ 350
}
is "strong: it rests, gets there by itself, and then there are no more frames" 'trembles 3' '\[false,0,0,true,0,0,0\]'
is "off: as the pointer" 'trembles 0' '\[true,0,0,false,0,0,0\]'
say look steady 3
# The line may trail by up to 4, and half a pixel more, because a stroke leaves out points that close to the one before.
is "the line of the pen ends where the hand was" 'js "const e = ours()._effects; move(400, 420); await wait(300); e.setEffect(\"draw\"); await wait(100);
  for (let i = 1; i <= 8; ++i) { move(400 + i * 14, 420); await wait(16); } const behind = 512 - e._hand.at.x; e.setEffect(\"none\"); move(900, 420); await wait(400);
  const end = Math.max(...[...e._places[0].tiles.values()].flatMap(t => t.lines).map(l => l[2])); return [behind > 0, behind > 4 ? end === 512 : Math.abs(end - 512) <= 4.5, behind, end]"' '\[true,true,*\]'
say wipe; wait_ 400
is "an app from before, which says nothing of it: off" 'js "const e = ours()._effects, {steady, ...look} = e._look; e.setLook(look, ours()._screens); e.setEffect(\"laser\");
  move(500, 420); await wait(100); move(506, 421); await wait(60); const {x, y} = e._hand.at; e.setEffect(\"none\"); await wait(300); return [steady, x, y]"' '\[3,506,421\]'
say look steady 2
is "nothing is left" left "$NOTHING"

echo "--- the remote"
say light spotlight; js 'move(100, 100); await wait(50)' >/dev/null
say hold 5000
soon "held: the effect, in the middle of the slides" 'light; js "return tracker.get_pointer()[0].x"' $'spotlight 0.0 1.0\n288?'
is "... the pointer is hidden, Esc still belongs to the show" left '{"seen":true,"hidden":true,"esc":false}'
wait_ 5500
soon "let go: all of it is gone" left "$NOTHING"

echo "--- Esc and clicks"
say latch laser >/dev/null; wait_ 400
is "an effect that stays takes Esc" left '{"seen":true,"hidden":true,"esc":true}'
js 'move(700, 420); await click()' >/dev/null; wait_ 100
yes "a click goes through to the program" 'grep -q "^press 700,420" "$N/log/slides.log"'
js 'await key(Clutter.KEY_Escape)' >/dev/null; wait_ 350
is "the first Esc ends the effect" 'say state | grep "^show"; left' '*effect none*"hidden":false,"esc":false*'
yes "... the show has not got it, nor that it is let go of" '! grep -q "1000000" "$N/log/slides.log"'
say latch laser >/dev/null; js 't.down(Clutter.KEY_Escape); await wait(400)' >/dev/null
is "held down for long" 'js "const e = ours(); return [e._effects._effect, !!e._esc, !!e._escHeld]"' '\["none",true,true\]'
js 't.up(Clutter.KEY_Escape); await wait(100)' >/dev/null
is "... and let go of" 'js "const e = ours(); return [!!e._esc, !!e._escHeld, !!e._escTimer]"' '\[false,false,false\]'
yes "... the show has not got that either" '! grep -q "1000000" "$N/log/slides.log"'
js 'await key(Clutter.KEY_Escape)' >/dev/null; wait_ 200
yes "the second one goes to the show" '[ "$(grep -c "^key 1000000" "$N/log/slides.log")" = 1 ]'
say latch laser >/dev/null; wait_ 300
n=$(wc -l <"$N/log/drive.log"); say end >/dev/null  # the key follows when GNOME has answered, maybe after "done"
soon "Esc from us: given back first" 'tail -n +$((n + 1)) "$N/log/drive.log"; js "return !!ours()._esc"' $'*key 27*false'
js 'await key(Clutter.KEY_Escape)' >/dev/null; wait_ 100
yes "... so the show gets that one" '[ "$(grep -c "^key 1000000" "$N/log/slides.log")" = 2 ]'
say latch laser >/dev/null; wait_ 1900
is "switched off from the settings: nothing is left" left "$NOTHING"
yes "... and all of it was given back" none_left
bg vm python3 "$HERE/gnome_inhibit.py"; sleep 2; js 'await key(Clutter.KEY_Return); await wait(700)' >/dev/null  # "Allow"
yes "a program in front that has switched off GNOME's shortcuts" 'grep -q "inhibited True" "$N/log/vm.log"'
say latch laser >/dev/null; wait_ 400; js 'await key(Clutter.KEY_Escape)' >/dev/null; wait_ 400
is "... Esc ends the effect all the same" 'say state | grep "^show"; left' '*effect none*"hidden":false,"esc":false*'
yes "... and the program has not heard it" '! grep -q Escape "$N/log/vm.log"'
js 'await key(Clutter.KEY_Escape)' >/dev/null; wait_ 100
yes "... the next one is for it" 'grep -q "press Escape" "$N/log/vm.log" && grep -q "release Escape" "$N/log/vm.log"'
kill "$(pid vm)"; wait_ 500
play closes other - 'Closes'
js 'const w = global.display.focus_window, real = w.disconnectObject; global.freed = 0;
  w.disconnectObject = function (o) { if (o === ours()) ++global.freed; return real.call(this, o); }' >/dev/null
kill "$(pid closes)"; wait_ 500
is "a window that is closed is let go of" 'js "return global.freed"' 1
say quit; gone "$(pid drive)"; wait_ 300
is "without the app Esc is nobody's" 'js "return global.display.get_keybinding_action(9, 0)"' 0
js 'global.other = global.display.grab_accelerator("Escape", 0); Main.wm.allowKeybinding(Meta.external_binding_name_for_action(global.other), Shell.ActionMode.ALL)' >/dev/null
drive
before=$(grep -c . "$XDG_STATE_HOME/freelight/freelight.log")
say latch laser >/dev/null; wait_ 800
is "another program has Esc: the effect is there all the same" 'say state | head -1; light' '*places*laser*'
yes "... and nobody quarrels about it" '[ "$(($(grep -c . "$XDG_STATE_HOME/freelight/freelight.log") - before))" -le 6 ]'
say latch laser >/dev/null; js 'global.display.ungrab_accelerator(global.other)' >/dev/null; wait_ 5200
is "... later we ask again" 'say state | head -1' '*esc*'
say latch laser >/dev/null; wait_ 400; js 'await key(Clutter.KEY_Escape)' >/dev/null; wait_ 350
is "... and have it" 'say state | grep "^show"; left' '*effect none*"hidden":false,"esc":false*'
is "dragging is not for a show" 'say pan' 'pan no'

echo "--- the presenter view"  # the slide is at 96,90 in it, half as large
kill "$(pid slides)" "$(pid notes)"; sleep 0.5
play show libreoffice-impress 1 'Folien' slide
play desk libreoffice-impress 0 'Vortragender' presenter
px() { convert "$SHOTS/$1.png" -crop "1x1+$2+$3" -depth 8 txt:- | grep -oi '#[0-9a-f]\{6\}' | head -1 | tr A-F a-f; }
big() { px "$1" $((1920 + 1920 * $2 / 1000)) $((1080 * $3 / 1000)); }  # in thousandths of the slide
small() { px "$1" $((96 + 960 * $2 / 1000)) $((90 + 540 * $3 / 1000)); }
to() { js "move($((1920 + 1920 * $1 / 1000)), $((1080 * $2 / 1000))); await wait(${3:-300})" >/dev/null; }
to 500 230; say show spotlight
soon "the slide is found" 'js "const f = ours()._effects._slide?.found?.slide; return f ? [f.x * 1920, f.y * 1080, f.w * 1920].map(Math.round) : 0"' '\[9[5-7],[89][0-9],9[56][0-9]\]'
to 500 230; shot p-spot false >/dev/null
yes "it is dimmed as well, but around the same place" '[ "$(small p-spot 500 230)" = "#f0f0f0" ] && [ "$(small p-spot 950 950)" = "$(big p-spot 950 950)" ] && [ "$(small p-spot 950 950)" != "#f0f0f0" ]'
yes "... and nothing beside it" '[ "$(px p-spot 60 80)" = "#1a1a1a" ] && [ "$(px p-spot 1500 900)" = "#1a1a1a" ]'
say show magnifier; to 760 520 600; shot p-lens false >/dev/null
yes "the magnifier" '[ "$(small p-lens 825 520)" = "#e6b428" ] && [ "$(big p-lens 825 520)" = "#e6b428" ]'
say show none; wait_ 400
say light laser; say hold 200; wait_ 700  # soon after another one, else it begins in the middle
js 'move(96 + 192, 90 + 124); await wait(100)' >/dev/null; say hold 1500; wait_ 600
is "begins in the presenter view: the same place of the show" 'js "const {x, y} = tracker.get_pointer()[0]; return [Math.abs(x - 2304) < 8, Math.abs(y - 248) < 8]"' '\[true,true\]'
wait_ 1700; say light spotlight
js 'move(700, 600); await wait(100)' >/dev/null; say keep on; say show laser; wait_ 300
is "kept on the presentation: it goes there" 'js "return tracker.get_pointer()[0].x >= 1920"' true
is "... and does not leave it" 'js "move(2500, 600); await wait(100); move(1700, 610); await wait(300); const p = tracker.get_pointer()[0]; return [p.x, p.y].map(Math.round)"' '\[1920,610\]'
say keep off
is "... until it may" 'js "move(1700, 610); await wait(300); return Math.round(tracker.get_pointer()[0].x)"' 1700
say show none; wait_ 350
to 200 230; say show draw; js 'for (let i = 0; i <= 20; ++i) { move(1920 + 384 + 29 * i, 248); await wait(20); } await wait(200)' >/dev/null
say show none; wait_ 400; shot p-ink false >/dev/null
yes "a drawing, too" '[ "$(big p-ink 350 230)" = "#ff3b30" ] && [ "$(small p-ink 350 230)" = "#ff3b30" ]'
bg note "$T" window other - 'Notiz'; sleep 1
js "const w = global.get_window_actors().map(a => a.meta_window).find(w => w.get_title() === 'Notiz'); w.move_frame(true, 200, 100); w.make_above(); await wait(500)" >/dev/null
is "but not on a window that lies on it" 'js "return !!ours()._effects._copy"' false
kill "$(pid note)"
soon "... until it is gone" 'js "return !!ours()._effects._copy"' true
say wipe  # fades out, which takes longer than it should where a frame takes longer than 50 ms
soon "the drawing has faded out" 'js "return ours()._effects._hasInk"' false
wait_ 100; shot p-after false >/dev/null
yes "wiped" '[ "$(small p-after 350 230)" = "#f0f0f0" ] && [ "$(big p-after 350 230)" = "#f0f0f0" ]'
is "nothing is left" left "$NOTHING"
kill "$(pid show)" "$(pid desk)"; sleep 0.5
play notes libreoffice-impress 1 'Folien'
play slides libreoffice-impress 0 'Vortragender'

echo "--- the clock"
kill "$(pid slides)"; sleep 0.5
is "the slides alone, on the other screen" 'say state | grep "^show"' 'show running open infront screen 1*'
say timer >/dev/null; wait_ 1300; shot clock false >/dev/null
is "the clock is on the screen of the presenter" 'js "const c = ours()._effects._clock; return [c.c.screen, c.c.text]"' '\[0,"*:*"\]'
at=$(js "const c = ours()._effects._clock.c; return [c.x + 20, c.y + 20]")
js "const [x, y] = $at; move(x, y); await wait(50); button(true); await wait(50); for (let i = 1; i <= 10; ++i) { move(x + 30 * i, y + 40 * i); await wait(20); } await wait(1100); button(false); await wait(200)" >/dev/null
soon "it can be dragged, also while it goes on" 'js "const c = ours()._effects._clock.c; const [x, y] = $at; return [c.x + 20 - x, c.y + 20 - y]"' '\[30[01],40[01]\]'
js "const [x, y] = $at; move(x + 300, y + 400); await wait(50); button(true); await wait(50); for (let i = 1; i <= 10; ++i) { move(x + 300 + 200 * i, y + 400); await wait(20); } button(false); await wait(200)" >/dev/null
soon "... but not to the audience" 'js "const c = ours()._effects._clock.c; return c.x + c.w"' '1920'
sleep 2.5
yes "its place is kept" 'grep -q "^ClockX=[1-9]" "$XDG_CONFIG_HOME/freelight/settings.ini"'
shot clock-moved false >/dev/null
say timer >/dev/null; wait_ 200
is "and it goes" left "$NOTHING"

echo "--- other screens"
say latch spotlight >/dev/null; wait_ 300
screens 0,0,1.5,0 1280,0,1,1 >/dev/null
is "that ends the effect" left "$NOTHING"
yes "the new ones are known" 'say state | grep -q "^screen 0,0 1280x720 main"'
screens 0,0,1.5,0+1 >/dev/null; wait_ 500
is "mirrored: one place" 'say state | grep "^screen"' 'screen 0,0 1280x720 main mirrored'
play slides libreoffice-impress 0 'Folien'
kill "$(pid notes)"; sleep 0.5
js 'move(1000, 600); await wait(300)' >/dev/null; shot before false >/dev/null; scale=1.5
near spotlight-mirrored-150 spotlight 400 300
near squarelight-150 squarelight 401 301 100
drawn area-150 701 501
near magnifier-150 magnifier 401 300 30000 4000  # GNOME has a sharper picture of the window than the screen shows
near laser-150 laser 401 301 300
screens 0,0,1,0 1920,0,1,1 >/dev/null; wait_ 500

echo "--- whatever happens"
on() { say latch spotlight >/dev/null; wait_ 400; [ "$(left)" = '{"seen":true,"hidden":true,"esc":true}' ] || { echo "FAIL  no effect before: $(left)"; bad=1; }; }
ctl() { gdbus call --session -d org.gnome.Shell -o /org/gnome/Shell -m org.gnome.Shell.Extensions."$1" "$2" >/dev/null; }
bare='return {layer: !!layer(), hidden: !tracker.get_pointer_visible()}'
on; ctl DisableExtension $UUID; wait_ 300
is "switched off in the middle: nothing is left" 'js "$bare"' '{"layer":false,"hidden":false}'
is "... and the app knows" 'say state | head -1' 'can'
js 'await key(Clutter.KEY_Escape)' >/dev/null; wait_ 100
yes "... Esc is free" 'grep -q "^key 1000000" "$N/log/slides.log"'
sleep 1.6
is "... it offers to switch it on" 'say notes | head -1' '*Einschalten\]'
say press; wait_ 700
is "... and does" 'say state | head -1' 'can draws lens sees places esc'
is "somebody else's extension was started before ours" 'js "return Main.extensionManager._extensionOrder.filter(u => u.match(/other|github/))"' '*other*,*github*'
n=$(grep -c 'the extension is gone' "$XDG_STATE_HOME/freelight/freelight.log")
on; ctl DisableExtension other@freelight.test; wait_ 500   # GNOME switches ours off and on again for it
yes "off and on again at once: as before, or ended properly" '[[ "$(left)" == "$NOTHING" || "$(light)" == "spotlight 1.0"* ]]'
yes "... it really was off" '[ "$(grep -c "the extension is gone" "$XDG_STATE_HOME/freelight/freelight.log")" -gt "$n" ]'
echo "      (it was: $(light), $(left))"
say state | grep -q 'effect spotlight' && say latch spotlight >/dev/null; wait_ 400
is "... and then it ends" left "$NOTHING"
scale=1; before; near after-off-and-on spotlight 700 420
on; js 'Main.sessionMode.pushMode("unlock-dialog"); await wait(500)' >/dev/null
is "the screen is locked: nothing is left" 'js "$bare"' '{"layer":false,"hidden":false}'
js 'Main.sessionMode.popMode("unlock-dialog"); await wait(1200)' >/dev/null
is "... and unlocked" 'say state | head -1' 'can draws lens sees places esc'
is "somebody else is refused" 'gdbus call --session -d io.github.naturian.Freelight.Shell -o /io/github/naturian/Freelight/Shell -m io.github.naturian.Freelight.Shell1.SetEffect laser 2>&1; gdbus call --session -d io.github.naturian.Freelight.Shell -o /io/github/naturian/Freelight/Shell -m io.github.naturian.Freelight.Shell1.Hello 2>&1' '*say hello first*another program*'
on; app=$(pid drive); kill -KILL "$app"; wait_ 400
is "the app is killed: nothing is left" left "$NOTHING"
drive
on; js "ours()._effects._frame = () => { throw new Error('a test'); }; move(500, 500); await wait(300)" >/dev/null
is "a mistake in the extension: it takes everything back" left "$NOTHING"
is "... and the app says so" 'say state | head -1; say notes | head -1' $'can\n*kennt diese GNOME-Version noch nicht*'
yes "... GNOME goes on" '[ "$(js "return 1")" = 1 ]'
say quit; gone "$(pid drive)"
ctl DisableExtension $UUID; ctl EnableExtension $UUID; wait_ 400

echo "--- the program itself"
bg app "$B/freelight" --background --demo=spotlight
wait_ 1500; shot program false >/dev/null
is "its effect is there" "light" 'spotlight *1.0*'
sleep 5
is "... and gone after 5 seconds" left "$NOTHING"
"$B/freelight" --quit; gone "$(pid app)"
yes "... and all of it was given back" none_left
bg app "$B/freelight" --background --demo=magnifier
wait_ 1500; js "ours()._effects.setArea('stay')" >/dev/null; kill -KILL "$(pgrep -P "$(pid app)")"; wait_ 500
is "killed in the middle: nothing is left" left "$NOTHING"
is "... and the next one draws its own area" 'js "return ours()._effects._area.is"' none
yes "... and all of it was given back" none_left
gone "$(pid app)"
grep -A6 'CRITICAL.*Extension\|JS ERROR' "$N/log/gnome.log" | grep -v 'a test' >"$N/log/errors.log"
yes "GNOME has nothing to complain about, but for our test" '[ "$(grep -c "JS ERROR\|CRITICAL" "$N/log/errors.log")" -le 1 ]'

[ -n "${VERBOSE:-}" ] && { cat "$N/log/errors.log" "$XDG_STATE_HOME/freelight/freelight.log"; }
[ $bad = 0 ] && echo "all good"
exit $bad
