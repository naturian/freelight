# Freelight

**Spotlight, magnifier, laser and drawing effects for the Logitech Spotlight and Spotlight 2, without Logi Options+.**

*[Deutsche Fassung](README.de.md)*

A small, fully local, open-source Windows app. No account, no telemetry, no cloud. It talks to
the remote directly over Logitech's HID++ protocol.

Freelight grew out of [Limelight](https://github.com/raganapa/limelight) by
**[raganapa](https://github.com/raganapa)**, who built the app this one stands on. See
[Credits](#credits).

![Spotlight](docs/spotlight.png)

| Squarelight | Magnifier |
|---|---|
| ![](docs/squarelight.png) | ![](docs/magnifier.png) |
| **Laser dot** | **Draw** |
| ![](docs/laser.png) | ![](docs/draw.png) |

## Features

- **Both remotes**, Spotlight (1) and Spotlight 2, even at the same time.
- **Five effects** while you hold the highlight button: Spotlight, Squarelight, Magnifier,
  laser dot and Draw. On the Spotlight 2, a light and a hard press each have their own.
- **Every button is yours**: give each short, double and long press an action, such as first
  slide, black screen, volume, or another hold effect.
- **See what it does**: Settings plays every action on a small screen as soon as you point at it, and
  shows what a button does when you press it.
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
- **Breathing exercise**: 75 calm seconds before the talk, guided by vibration.
- **Vibration** strength (Spotlight 1) and **hard press force** (Spotlight 2) can be set.
- **Real laser** of the Spotlight 2: hold its Action button. The remote does this itself.
- Works with the USB receivers, including a shared Logi Bolt receiver, and over Bluetooth.
- English and German, light and dark, several monitors with different scaling.

| Buttons | Talk |
|---|---|
| ![](docs/settings.png) | ![](docs/talk.png) |

## Install

1. Download **`Freelight-Setup.exe`** from [Releases](../../releases), or `Freelight.exe` if you
   prefer a single portable file.
2. Run it. The setup installs for your user only, without administrator rights.
3. Windows SmartScreen may say *"Windows protected your PC"*, because the app is not
   code-signed. Click **More info → Run anyway**.
4. Quit or uninstall **Logi Options+** and **Logitech Presentation**. They would also try to control the remote.

Freelight sits next to the clock. Click its icon for the settings, right-click for the menu. If
you used Limelight before, your settings are taken over on the first start.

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

## Troubleshooting

- **A button does not react:** *Settings → Buttons* shows every button that arrives, and what it does. If one is
  missing, *Settings → Help → Open diagnostics* tests every button and can look for a setup that
  makes the hard press work.
- **"Looking for your Spotlight…":** press any button to wake the remote. Make sure its receiver
  is plugged in, or that it is paired in the Windows Bluetooth settings.
- **Effects flicker or appear twice:** Logi Options+, Logitech Presentation or Limelight is still running.
- **The pointer has disappeared:** start Freelight again, it restores the pointer.
- **Log file:** `%LOCALAPPDATA%\Freelight\freelight.log`. Settings: `%APPDATA%\Freelight\settings.ini`.

## State of testing

The Spotlight 2 (Logi Bolt receiver) and the Spotlight 1 (its own receiver) are tested on real
hardware with PowerPoint on Windows 11, and both over Bluetooth, too. The battery alarm and the blinking
clock at the end of a talk are only covered by automatic tests so far. Reports are welcome.

There is also Freelight for macOS and Linux, still being tried out: see the branch [linux](../../tree/linux) and
its own [releases](../../releases).

## Building from source

Plain C++17 and Win32, no other dependencies.

- **Visual Studio:** `bauen.bat` (adjust the path to `vcvars64.bat` in it). `bauen.bat test` and
  `bauen.bat bilder` build the tests.
- **Linux (cross-compile) or MSYS2 MINGW64:** `./build.sh`, or `./build.sh test` with the tests.
  On Ubuntu: `sudo apt install g++-mingw-w64-x86-64-posix nsis`.

GitHub Actions builds every push, runs the tests on Windows and attaches the files to a release.

| Test | What it covers |
|---|---|
| `test_presenter.exe [bluetooth\|receiver\|quirky\|slow\|one]` | The HID++ code against a simulated remote |
| `test_nav.exe` | Single and double presses, talk timer, breathing exercise |
| `test_steady.exe` | The stabilizer, with a made-up trembling hand |
| `ui_preview.exe <folder>` | Drives the settings window and saves pictures of it |
| `test_diag.exe` | The hard press finder. Writes the real settings file. |

## How it works

| File | What it does |
|---|---|
| `src/presenter.cpp` | Finds a remote, takes over its buttons, vibration, battery |
| `src/hidpp.cpp`, `src/hid.cpp` | HID++ 2.0 messages, Windows HID access |
| `src/main.cpp` | Tray app: what each button does, raw input, timer |
| `src/nav.h`, `src/talk.h` | Press, timer and breathing logic, without Windows calls |
| `src/overlay.cpp`, `src/raster.cpp` | Drawing the effects |
| `src/timerwin.cpp` | The clock on the presenter's own screen |
| `src/ui.cpp` | The settings window |
| `src/demo.cpp` | What it plays for every button, as simple shapes |
| `src/steady.h` | The stabilizer |
| `src/diag.cpp` | `Freelight.exe --diagnostics` |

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
  the original app. The effects, the HID++ foundation, the diagnostics and the installer come from
  there, and its full commit history is part of this repository.
- [spotlight2-linux (foco)](https://github.com/fmesasc/spotlight2-linux) and
  [Projecteur](https://github.com/gbin/Projecteur): findings about the buttons and the pressure levels.
- [Solaar](https://github.com/pwr-Solaar/Solaar): documentation of HID++.

Not affiliated with or endorsed by Logitech. "Logitech", "Spotlight" and "Logi Options+" are
trademarks of Logitech.

## License

MIT, see [LICENSE](LICENSE).
