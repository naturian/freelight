# Freelight on Linux

Work in progress, see [PLAN.md](PLAN.md). There is an app, `freelight`: the remote pages, clicks and starts a show on every desktop,
with timer, tray and notifications. **There are no effects on the screen yet**, and the settings window is only a placeholder. And
there is `freelight-probe`, which shows whether the remotes are found and what their buttons send.

## Access to the remotes

Linux only lets root talk to them until this rule is installed:

```bash
sudo cp linux/70-freelight.rules /etc/udev/rules.d/
sudo modprobe uinput
sudo udevadm control --reload && sudo udevadm trigger
```

Then unplug the receiver and plug it in again.

What the rule allows, only to the person sitting at the computer, but to every program they run. (Whoever sits there may open the files.
A program that has them open keeps them, even when another user takes over the screen without the first one logging out.)

- **`/dev/uinput`, to send keys and clicks:** any program of yours can then type and click as if you did it, into every
  window, also on Wayland, which otherwise keeps programs apart (on X11 every program can do that anyway). Whoever does
  not want that leaves out the last line of the rule: the remote then goes on by itself, and only actions that Freelight
  would have to type or click are missing.
- **The remotes and their receivers:** a program can read what they send. The Bolt receiver of the Spotlight 2 may also
  carry a keyboard, and then that includes what is typed on it; Freelight only looks at the few keys a remote has.
- **Not** the other keyboards and mice. `qt/desktop.h` says what that means for Esc.

## Keys and layouts

We send keys, not letters, so Freelight asks the desktop for its keyboard layout, to find B and W for the black and the
white screen or your own shortcut (`layout_linux.*`). On Wayland with several layouts only the program in front is told which one
is in use: until the app asks KDE or GNOME for it, the first one counts. For B and W that only matters if one of the
layouts is French, Dvorak or the like.

F5 starts a show in LibreOffice Impress and in the PDF viewer of GNOME; Okular, PowerPoint in the browser and Google Slides
get their own shortcuts (table in `keys_linux.cpp`), if the desktop tells which program is in front.

## Build and try

```bash
sudo apt install cmake g++ pkg-config libxkbcommon-dev libxkbcommon-x11-dev libxcb-xinput-dev libwayland-dev
sudo apt install qt6-base-dev libx11-xcb-dev libxcb-present-dev libxcomposite-dev libxdamage-dev libxfixes-dev libxi-dev libxrandr-dev libxrender-dev
cmake -B build && cmake --build build -j
build/freelight-probe
build/freelight
```

`freelight-probe`: press the buttons of the remote; `Ctrl+C` ends it and gives all buttons back to the remote. `freelight` stays in the
tray; started again it shows its settings, `freelight --quit` ends it. Without the second line of packages only the parts below
the app are built. The log is `~/.local/state/freelight/freelight.log`.

## Tests

`ctest --test-dir build` runs everything against a simulated remote; none of it needs a desktop. `test_qt_wiring` is the app without
one: from the reports of a remote to what the desktop is told. `test_qt_canvas` compares the pixels with those of Windows.

`tests/nested/` tries the app on real desktops without a screen, never on the one you sit at: `app.sh` on a bare X server (needs
`xvfb openbox xdotool imagemagick python3-dbus python3-gi`), `wayland.sh kde` and `wayland.sh gnome` inside KWin and GNOME Shell.
`desk.py` plays tray, notifications and logind for them.

As root: `sudo build/test_linux
build/virtual_remote` also plugs that remote into the kernel (needs the `uhid` module).

`test_linux_input` sends keys and clicks through the kernel and reads them back, if it may use `/dev/uinput` and
`/dev/input`; else it says what it skipped. It takes its devices for itself, so nothing is typed on your desktop.
