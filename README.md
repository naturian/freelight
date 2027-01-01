# Freelight

**Spotlight, magnifier, laser and drawing effects for the Logitech Spotlight and Spotlight 2, without Logi Options+.**

*[Deutsche Fassung](README.de.md)*

![Freelight in one minute: spotlight, magnifier, laser dot, pen and the settings](docs/demo.gif)

*Recorded with Freelight 1.0.0 on Linux. The remote and the hand are simulated.*

A small, fully local, open-source app for Windows, macOS and Linux. No account, no telemetry, no
cloud: it never goes online. It talks to the remote directly over Logitech's HID++ protocol, and each
version is written for its system, so it stays small: 0.7 MB on Windows, 2 MB on a Mac, a package of
0.6 MB on Linux.

| System | State |
|---|---|
| **Windows 10 and 11** | Ready. [Download](#install-on-windows) |
| **macOS 12 or later**, Apple and Intel | Ready. [Download](#on-a-mac) |
| **Linux**, GNOME, KDE Plasma and X11 | Ready, see [what is tested](#state-of-testing). [Packages](#install-on-linux) for Ubuntu, Debian and Fedora |

Freelight grew out of [Limelight](https://github.com/raganapa/limelight) by
**[raganapa](https://github.com/raganapa)**, who built the app this one stands on. See
[Credits](#credits).

![Spotlight](docs/spotlight.png)

| Spotlight, angular | Magnifier |
|---|---|
| ![](docs/squarelight.png) | ![](docs/magnifier.png) |
| **Laser dot** | **Draw** |
| ![](docs/laser.png) | ![](docs/draw.png) |

## Features

- **Both remotes**, Spotlight (1) and Spotlight 2, even at the same time. With both connected, a list in
  Settings → Buttons chooses which one you set up.
- **Four effects** while you hold the highlight button: Spotlight, Magnifier,
  laser dot and Draw. On the Spotlight 2, a light and a hard press each have their own.
- **Draw an area**, if you want it (Settings → Effects → Spotlight): hold the button and drag. The
  area stays lit until your next press.
- **Round or angular**: choose the shape of the spotlight and of the magnifier (Settings → Effects), from a
  square to a wide strip for lines of text and tables.
- **Every button is yours**: give each short, double and long press an action, such as first
  slide, black screen, volume, or another hold effect.
- **See what it does**: Settings plays every action on a small screen as soon as you point at it, and
  shows what a button does when you press it.
- **Live magnifier**, if you want it (Settings → Effects → Magnifier): videos go on in the lens.
- **Presenter view** (PowerPoint on Windows and Mac, Keynote, LibreOffice Impress on Linux): the effects also show on the current slide in your presenter
  view, so you can point without seeing the show. In a video call share the whole screen, not a window.
- **Stabilizer**: takes the tremble of the hand out of the effects, most of all the magnifier.
- **Hold and move**: hold *Next* or *Back* and move the remote to scroll, change the volume or
  pan (in PowerPoint: while zoomed in). Or keep paging while you hold.
- **Own keys**: put a key on a button, also with Ctrl, Alt or Shift (not Esc or the Windows key).
- **Talk timer**: starts with your first *Next*, vibrates before the end and at the end. With two
  screens it shows the time left on yours: where PowerPoint has its presenter view, otherwise on
  the main screen while the show is on the other one. When it matters it gets large and blinks,
  because the Spotlight 2 only vibrates softly.
- **Alarms**: at a time of day, and when the battery runs low.
- **Pointer**: speed, back to the middle on every slide, or an effect that stays after letting go.
  With two screens it stays on the one with the show while you hold the button. That can be switched off.
- **Breathing exercise**: a calm minute before the talk, guided by vibration.
- **Vibration** strength (in three steps on the Spotlight 2) and **hard press force** (Spotlight 2)
  can be set.
- **Real laser** of the Spotlight 2: hold its Action button. The remote does this itself.
- Works with the USB receivers, including a shared Logi Bolt receiver, and over Bluetooth.
- English and German, light and dark, several monitors with different scaling.

| Buttons (Windows) | Effects (Windows) |
|---|---|
| ![](docs/settings.png) | ![](docs/effects.png) |
| **Talk (Windows)** | **Buttons (macOS)** |
| ![](docs/talk.png) | ![](docs/settings-mac.png) |

## Install on Windows

With winget, in a terminal:

```
winget install naturian.Freelight
```

Then open Freelight from the Start menu.

Or by hand:

1. Download **`Freelight-Setup.exe`** from [Releases](../../releases), or `Freelight.exe` if you
   prefer a single portable file.
2. Run it. The setup installs for your user only, without administrator rights.
3. Windows SmartScreen may say *"Windows protected your PC"*, because the app is not
   code-signed. Click **More info → Run anyway**.

Either way, quit or uninstall **Logi Options+** and **Logitech Presentation**. They would also try to control the remote.

Freelight sits next to the clock. Click its icon for the settings, right-click for the menu. If
you used Limelight before, your settings are taken over on the first start.

## On a Mac

1. Download **`Freelight-mac.zip`** from [Releases](../../releases)
   and unpack it. Or build the app [yourself](#building-from-source).
2. Put `Freelight.app` into your Applications folder and open it. macOS refuses, because Apple does not know
   the app: it is not notarized.
3. Open **System Settings → Privacy & Security**, scroll down, and click **Open Anyway**. Once is enough.

Freelight lives in the menu bar. macOS asks for up to three permissions, and
**Settings → General** shows which one is missing:

| Permission | What for |
|---|---|
| Input Monitoring | Sees the remote move, which is how a light hold is noticed |
| Accessibility | Presses the keys and clicks you have put on a button |
| Screen Recording | Only for the magnifier and the effects in the presenter view. No picture is stored |

- Quit **Logi Options+**, it would also try to control the remote.
- The trackpad stops while the receiver is plugged in? macOS takes the receiver for a mouse. Turn off
  *System Settings → Accessibility → Pointer Control → Ignore built-in trackpad when mouse or wireless
  trackpad is present*, or see [mac/trackpad](mac/trackpad).

## Install on Linux

Download the package from [Releases](../../releases), or make it with
`linux/package.sh`. Then, in the folder where it is:

| System | Command |
|---|---|
| Ubuntu 24.04 or later, Debian 13 | `sudo apt install ./freelight_*_amd64.deb` |
| Fedora 44 or later | `sudo dnf install ./freelight-*.x86_64.rpm` |

It brings a rule that lets the person at the computer use the remotes, and lets that person's programs
send keys and clicks. What that means is in [linux/README.md](linux/README.md#access-to-the-remotes).

| Desktop | What works |
|---|---|
| **GNOME** 45 to 51, Wayland | Everything. **Log out and in again once**, open Freelight, and click "Switch on" for its extension: GNOME lets nothing else draw over a presentation |
| **KDE Plasma** 5.27 and 6, Wayland | Everything, right away. The magnifier shows a still picture that is renewed twice a second, or up to ten times with *Live picture*, so a video jerks in it |
| **X11**: Xfce, Cinnamon, MATE and others | Everything. Esc ends an effect and the show together |
| **Sway** and others like it | The buttons and most effects. No magnifier, no Esc, and the timer has to be started by hand |

Quit **Solaar**, **Projecteur** or **logiops** if one of them runs, they would also try to control the
remote. `sudo apt remove freelight` or `sudo dnf remove freelight` takes everything away again, apart from
your settings.

## Privacy

Freelight has no network code at all. The system tells it about key presses and clicks of every
device, because a drawing has to go away when you turn the slide with the keyboard, and Esc ends an
effect. It never blocks, stores or logs what other devices type. The magnifier's picture of the screen
stays in memory. The whole [privacy policy](PRIVACY.md).

## What the buttons do

| Press | Spotlight 2 | Spotlight (1) |
|---|---|---|
| Hold highlight | Spotlight (lightly), laser dot (hard) | Spotlight |
| Press highlight | Mouse click | Mouse click |
| Double-press highlight | – | Switches between Spotlight and Magnifier for holding |
| Next, Back | Next and previous slide | Next and previous slide |
| Hold Back | First slide | First slide |
| Press Action | Starts or ends the show | – |
| Double-press Action | Breathing exercise | – |
| Hold Action | Real laser. **Never point it at eyes.** | – |

These are the defaults. You can change everything except the real laser in **Settings → Buttons**,
and **Settings → General → Factory settings** brings the defaults back.

To take your settings to another computer, also between Windows, Mac and Linux, use **General → Settings as a file**: save
there, load here. Starting at login, a pause and an alarm that is set stay as they are on each computer.

## Troubleshooting

- **A button does not react:** *Settings → Buttons* shows every button that arrives, and what it does. If one is
  missing, Freelight does not hear it: wake the remote, or take its receiver out and plug it in again.
- **"Looking for your Spotlight…":** press any button to wake the remote. Make sure its receiver
  is plugged in, or that it is paired in the Bluetooth settings of your system.
- **Effects flicker or appear twice:** Logi Options+, Logitech Presentation or Limelight is still running.
- **The pointer has disappeared:** start Freelight again, it restores the pointer.
- **Settings:** on Windows `%APPDATA%\Freelight\settings.ini` (from the Microsoft Store: in
  `%LOCALAPPDATA%\Packages`, in the folder of Freelight, under `LocalCache`), on a Mac
  `~/Library/Application Support/Freelight/settings.ini`, on Linux `~/.config/freelight/settings.ini`.
  Freelight keeps no log.

## State of testing

| | Tried with real remotes | Only automatic tests so far |
|---|---|---|
| **Windows 11** | Spotlight 1 and 2 on their USB receivers, with PowerPoint: effects, shapes, drawing an area, buttons, hold and move, own keys, pointer speed, vibration, breathing, the clock on your own screen. Both over Bluetooth, too | Battery alarm, the blinking clock at the end of a talk |
| **macOS 27** | Spotlight 2 on its USB receiver, with PowerPoint: all buttons, spotlight, magnifier, hidden pointer, pointer speed. Spotlight 1, and both over Bluetooth | Shapes, drawing an area, the new breathing exercise, pen, the clock with two screens, start at login, older macOS versions |
| **Linux** | Spotlight 1 and 2 on their USB receivers and over Bluetooth, in virtual machines with Ubuntu 26.04 (GNOME 50) and Fedora 45 (Plasma 6.8): paging, spotlight, laser dot, magnifier, pen, pointer speed, settings window | Shapes, drawing an area, the new breathing exercise, how smooth it is on a real computer, X11, the clock with two screens, other versions of GNOME (46, 48 and 51 without a screen) and Plasma (5.27 without a screen) |

Reports are welcome.

## Building from source

Plain C++17 without other dependencies: Win32 on Windows, AppKit on a Mac.

**Windows**

- **Visual Studio:** `bauen.bat` (adjust the path to `vcvars64.bat` in it). `bauen.bat test` and
  `bauen.bat bilder` build the tests.
- **Linux (cross-compile) or MSYS2 MINGW64:** `./build.sh`, or `./build.sh test` with the tests.
  On Ubuntu: `sudo apt install g++-mingw-w64-x86-64-posix nsis`.

**macOS**, with the command line tools (`xcode-select --install`)

- `mac/bauen.sh` makes `dist/Freelight.app`, `mac/bauen.sh test` also runs the tests.
- macOS ties the permissions to the signature, so after every build you would have to give them again.
  Run `mac/zertifikat.sh` once before: it makes a certificate for this Mac only, and later builds keep
  their permissions. Its key stays in `~/.freelight-signing` and never belongs in a repository.

**Linux:** `cmake -B build && cmake --build build` makes `freelight`, and `linux/package.sh`
a package for the system it runs on. What they need: see [linux/README.md](linux/README.md).

GitHub Actions builds every push and runs the tests on Windows and Linux, and on a Mac for changes to
the Mac version. Each Linux package is installed, started and removed in five systems. A release
gets the files for all three systems attached once every test has passed.

| Test | What it covers |
|---|---|
| `test_presenter.exe [bluetooth\|receiver\|quirky\|slow\|one]` | The HID++ code against a simulated remote |
| `test_nav.exe` | Single and double presses, talk timer, breathing exercise |
| `test_engine.exe` | What the buttons, effects, timer and alarm do, on a made-up desktop with made-up time |
| `test_steady.exe` | The stabilizer, with a made-up trembling hand |
| `ui_preview.exe <folder>` | Drives the settings window and saves pictures of it |
| `tests/test_mac*.mm` | The Mac version: reports of the remotes, effects, clock, settings window, and what is left after sleep or a crash |

## How it works

| File | What it does |
|---|---|
| `src/presenter.cpp` | Finds a remote, takes over its buttons, vibration, battery |
| `src/hidpp.cpp`, `src/hid.cpp` | HID++ 2.0 messages, Windows HID access |
| `src/engine.cpp` | What each button does, effects, timer, alarm. Without Windows calls |
| `src/platform.h`, `src/platform_win.cpp` | What the engine needs of the desktop, and how Windows does it |
| `src/main.cpp` | Tray app around it: window, menu, raw input |
| `src/nav.h`, `src/talk.h` | Press, timer and breathing logic, without Windows calls |
| `src/overlay.cpp`, `src/raster.cpp` | Drawing the effects |
| `src/timerwin.cpp` | The clock on the presenter's own screen |
| `src/ui.cpp` | The settings window |
| `src/demo.cpp` | What it plays for every button, as simple shapes |
| `src/steady.h` | The stabilizer |
| `mac/` | The Mac version around the same engine: input, effects, clock, settings window, menu |
| `linux/`, `qt/` | The Linux version: remotes and input, app and effects |

What we learned about the remotes (Logitech documents none of it):

- **Spotlight 2** only accepts long HID++ reports. Control `0x00D8` is the light press, `0x01A8`
  the hard press. Taking over the light press stops the hard press from being reported, so
  Freelight leaves it alone and sees the pointer motion as "held".
- Behind a Bolt receiver, the hard press is only reported after feature `0x19C0`, function 6,
  parameters `(0, 3, 0)`. The remote forgets this when the receiver is unplugged.
- Force: `0x19C0` functions 1 (range), 2 (read), 3 (set). Vibration: `0x19B0` functions 2
  (strength) and 4 (play). Most of its waveforms are
  clicks; 6, 14 and 15 to 19 are real vibrations.
- The real laser is control `0x00FC`, Action held. Taking that control over does not switch the
  laser off.
- Pointer speed is feature `0x2205` on both: function 0 reads, 1 sets, `0x10` to `0x19`, delivered
  with `0x14`.
- *Next held* (`0x00DA`) and *Back held* (`0x00DC`) can report the remote's motion: taken over with
  flags `0x33`, it arrives as event 1 of `0x1B04` (dx, dy, 16 bits each).
- **Spotlight 1** reports a quick double press of the highlight button as its own control `0x00DF`
  and vibrates with feature `0x1A00`, function 1 (length, `0xE8`, strength).

## Author

Freelight is made by **[naturian](https://github.com/naturian)**. Questions, ideas and bug reports are
welcome under [Issues](../../issues).

## Credits

- **[raganapa](https://github.com/raganapa) and [Limelight](https://github.com/raganapa/limelight)**:
  the original app. The effects, the HID++ foundation and the installer come from
  there, and its full commit history is part of this repository.
- [spotlight2-linux (foco)](https://github.com/fmesasc/spotlight2-linux) and
  [Projecteur](https://github.com/gbin/Projecteur): findings about the buttons and the pressure levels.
- [Solaar](https://github.com/pwr-Solaar/Solaar): documentation of HID++.

Not affiliated with or endorsed by Logitech. "Logitech", "Spotlight" and "Logi Options+" are
trademarks of Logitech.

## License

MIT, see [LICENSE](LICENSE).
