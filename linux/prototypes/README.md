# Prototypes

What [PLAN.md](../PLAN.md) was tried with. Not part of the app and not built by CMake above: each goes away once the real thing
is there. They print what happens; commands come as lines on standard input, listed at the top of each source.

| Folder | What | Needs |
|---|---|---|
| `kde/` | `overlay`: layer surface, lens from KWin's screenshots, Esc, clicks, pointer from the script `pos.js`. `fakein` plays the user, `show` is something full-screen that says what it gets | `qt6-base-dev libwayland-dev wayland-protocols plasma-wayland-protocols`, and `-DWLR=` the folder `unstable` of wlr-protocols |
| `x11/` | `x11eff`: the window, with and without a compositor. `watch`: windows, keys and clicks of others. `ziel` is what `show` is for KDE | `qt6-base-dev` and the `-dev` packages of the X libraries in its `CMakeLists.txt` |
| `gnome/` | `extensions/freelight@...`: our extension. `testhelper@freelight` plays the user, only for a nested shell: it runs any code it is sent | GNOME Shell 45 to 49. Newer ones only try it after `gsettings set org.gnome.shell disable-extension-version-validation true` |

## Without a screen

Never on the display you sit at: first `unset DISPLAY WAYLAND_DISPLAY`, and a folder of your own as `XDG_RUNTIME_DIR`.

- **KDE:** a D-Bus of its own, then `python3 kde/kwin.py --width 1920 --height 1080 --output-count 2`; the programs get
  `WAYLAND_DISPLAY=kde-31`. KWin up to 6.7 only allows screenshots to a program with a `.desktop` file, see the plan.
  Mirrored screens: `kscreen-doctor output.2.position.0,0` puts the second one on top of the first.
- **X11:** `Xvfb :21 -screen 0 1920x1080x24`, `openbox`, `picom --backend xrender`. Mirrored: twice `xrandr --setmonitor` with the same
  numbers and different names.
- **GNOME:** copy `gnome/` to `~/freelight-gnome` and `extensions/` to `data/gnome-shell/extensions` in there, with empty folders
  `run` (mode 700), `config`, `cache` and `logs`. `start.sh --virtual-monitor 1920x1080` (needs `sudo`), then `in.sh "gnome-extensions enable ..."` for
  both and `in.sh "./t.sh 'return global.get_pointer()'"`. `stop.sh` ends it.

Two small tests worth keeping for the real thing: the dim part of a grey picture must be as dark with two mirrored screens as with one,
and after switching the extension off and on during an effect everything must look as set.
