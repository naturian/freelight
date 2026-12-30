# Freelight on Linux

**Still being tried out.** Both remotes, on their USB receivers and over Bluetooth, work in virtual machines with Ubuntu 26.04 (GNOME 50) and Fedora 45 (Plasma 6.8):
paging, spotlight, laser dot, magnifier, pen, pointer speed, settings window. Not tried: how smooth it is on a real computer
([how to try that from a USB stick](ERSTER-TEST.md), in German). Everything else ran with a played remote in desktops without a screen, see [PLAN.md](PLAN.md).

How to install the package: [README.md](../README.md#install-on-linux). The app, `freelight`, has everything the others have: paging, clicking and starting a show,
all effects, message, timer with its clock, tray and settings. `freelight-probe` shows whether the remotes are found and what their buttons send.

| Desktop | What works | Seen in |
|---|---|---|
| X11, any window manager | everything. Esc ends an effect and also reaches the show | openbox, picom, xcompmgr, xfwm4, marco, muffin, kwin, all without a screen |
| KDE Plasma on Wayland | everything. The magnifier shows a still picture, renewed twice a second and after each page; it needs the `.desktop` file, which the package has. While an effect is on, a swipe on a touch screen becomes a tap, and a stylus does nothing from Plasma 6.3 on (read) | Plasma 6.8 with real remotes, KWin 5.27 without a screen. 6.0 to 6.7: only the source was read |
| GNOME on Wayland | everything, with the Freelight extension (`gnome-extension/`), which the package has | GNOME 50 with real remotes; 46, 48, 50 and 51 without a screen. 45, 47 and 49: only the source was read |
| Sway and others with a layer shell | effects but no magnifier; no Esc; it does not know whether a show is running, so start the timer by hand | sway 1.9 |

The settings window says on the page "General" what does not work where you are, and what to do about it.

## Access to the remotes

Linux only lets root talk to them until a rule is installed. The package brings it. Without the package:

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

When Freelight itself types Esc, to end the show, it first gives Esc back, should it have taken it for an effect.

F5 starts a show in LibreOffice Impress and in the PDF viewer of GNOME; Okular, PowerPoint in the browser and Google Slides
get their own shortcuts (table in `keys_linux.cpp`), if the desktop tells which program is in front.

## Build and try

```bash
sudo apt install cmake g++ pkg-config libxkbcommon-dev libxkbcommon-x11-dev libxcb-xinput-dev libwayland-dev
sudo apt install qt6-base-dev qt6-wayland libx11-xcb-dev libxcb-present-dev libxcomposite-dev libxdamage-dev libxfixes-dev libxi-dev libxrandr-dev libxrender-dev
cmake -B build && cmake --build build -j
build/freelight-probe
build/freelight
```

`freelight-probe`: press the buttons of the remote; `Ctrl+C` ends it and gives all buttons back to the remote. `freelight` stays in the
tray; started again it shows its settings, `freelight --quit` ends it. Without the second line of packages only the parts below
the app are built. The log is `~/.local/state/freelight/freelight.log`.

Without a package two desktops need something more:

```bash
# GNOME: then log out and in again once, and switch it on in the settings of Freelight
cp -r linux/gnome-extension ~/.local/share/gnome-shell/extensions/freelight@naturian.github.io
# KDE, for the magnifier: with the full path of the program
sed "s#^Exec=.*#Exec=$PWD/build/freelight#" linux/freelight.desktop > ~/.local/share/applications/freelight.desktop
```

## Packages

```bash
sudo apt install dpkg-dev                       # besides what is needed to build it, see above. Fedora: sudo dnf install rpm-build redhat-rpm-config
linux/package.sh                                # makes build-package/packages/freelight_..._amd64.deb or freelight-....x86_64.rpm
```

Each is for the system it was built on and newer ones, so the .deb is built on Ubuntu 24.04 and the .rpm on the oldest Fedora that is still
cared for. What Fedora needs to build it is in `.github/workflows/build.yml`. `cmake/packages.cmake` says what is in them, `linux/package/`
has the rest: licences, man page, the entry for the software centre, and what runs after installing and removing.

`tests/nested/package.sh PACKAGE [gnome]` installs one, looks at its files, starts the app on an X server without a screen and in the GNOME of that
system, and removes it. Only for a container: it installs and removes packages.

**No AppImage yet.** It would bring its own Qt, some 30 MB instead of 0.6 (estimated), and cannot bring the rule, the extension or a program that stays
where it is, so three things would be left to the user that the package does by itself. Missing for it: the rule from inside the image in
`LinuxInput::HowToUnlock`, writing the `.desktop` file at each start, and copying the extension to `~/.local/share`.

## Tests

`ctest --test-dir build` runs everything against a simulated remote; none of it needs a desktop. `test_qt_wiring` is the app without
one: from the reports of a remote to what the desktop is told. `test_qt_canvas` compares the pixels with those of Windows.

`tests/nested/` tries the app on real desktops without a screen, never on the one you sit at. Each begins with what it needs and says "ok" or
"FAIL" for everything it looks at, mostly pixels. `$NEST` is the name of its folder in `~/linux-bau`, `$D` the number of its X server, so that several
can run at the same time. The ones with a star make devices in `/dev/uinput` and have to run alone.

| Test | What |
|---|---|
| `app.sh`, `wayland.sh kde\|gnome` | tray, notifications, one instance, sleep, another user, start and end. `desk.py` plays tray, notifications and logind |
| `settings.sh` | the settings window with real keys |
| `x11.sh ... none\|picom\|xcompmgr\|xfwm4\|xfwm4-off\|marco\|muffin\|kwin` | all effects on X11 |
| `x11_devices.sh` * | who has pressed what, screens that come and go, what it costs |
| `kde.sh` * | all effects in KWin, and in sway; without `refused` and `sway` it needs no devices. `kde.sh ... minute` and `lock` only run when they are named: they wait for a minute and longer |
| `gnome.sh`, `gnome_more.sh` | the extension in GNOME Shell, other scales, what the user is told |
| `talk.sh ... x11\|kde\|gnome` * | a small talk with LibreOffice Impress on two screens, with the whole program and a played remote (`tests/played_remote.cpp`), the settings window, and a crash |

As root: `sudo build/test_linux build/virtual_remote` also plugs that remote into the kernel (needs the `uhid` module).

`test_linux_input` sends keys and clicks through the kernel and reads them back, if it may use `/dev/uinput` and
`/dev/input`; else it says what it skipped. It takes its devices for itself, so nothing is typed on your desktop.
