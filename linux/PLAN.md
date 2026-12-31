# Plan for the Linux version

Windows and macOS are done. They share the core (`src/hidpp`, `presenter`, `settings`, `nav`, `talk`), and the engine
(`src/engine.*`) with what the buttons do. It asks a `Platform` (`src/platform.h`) for everything else. Linux gets a third one.

**Done:** all steps below: the remotes and the input side in `linux/`, the app in `qt/` with its settings window, all effects on X11, KDE
and GNOME, and the packages. **Missing:** a real computer and more, see "Not tried yet".

**Tried with both real remotes** on their USB receivers (30 December 2026), in virtual machines with a real desktop: Ubuntu 26.04.1 with GNOME 50.1 and
Fedora 45 with Plasma 6.8.1. Paging, spotlight, laser dot, magnifier, pen, pointer speed and settings window work, without an error in the log.

"Seen" below means: in a nested desktop without a screen, drawn by the processor, with made-up input (Ubuntu 24.04, December
2026). Stacking, focus and where clicks go should be the same on a real one. How smooth it is with real graphics drivers is
not tried at all. "Read" means: in the source of that version. How to see it again: `tests/nested/`, see [README.md](README.md).

## One program, three ways to draw

One Qt 6 program (Widgets, D-Bus), new folder `qt/`. Qt does tray, settings, timers and D-Bus. It does **not** draw the effects:
its windows are black on X11 without a compositor and wrong across two screens with different scaling. Each way to draw is one
class behind `qt/desktop.h`, which also knows the pointer, the show, the picture for the lens and Esc, as these belong together.
It says for each of these whether it works here, and that may change while it runs:

| | X11 | KDE Plasma, Wayland | GNOME, Wayland |
|---|---|---|---|
| Chosen if | no `WAYLAND_DISPLAY` | the compositor has `zwlr_layer_shell_v1`; script, screenshot, Esc and middle only if `org.kde.KWin` is on the bus | GNOME Shell is on the bus, or the desktop calls itself GNOME and has no layer shell (Budgie and Phosh have one) |
| Window | override-redirect, click-through, one per place (see "Mirrored screens"), our own Xlib connection | layer surface on "overlay", one per place, our own connection with `libwayland-client` | none: our GNOME Shell extension draws, told over D-Bus |
| Spotlight, squarelight, dot, pen, message | ARGB window. Without a compositor an opaque one with a live copy of what is below | shared memory; only what changed, at most once per frame callback | actors above everything, the hole and the ink drawn with cairo |
| Magnifier | live: XComposite pictures of the windows below, without us | pictures from KWin without us, see "KDE, lens" | live: a clone of the whole shell, round by a shader |
| Pointer | `XQueryPointer` once a frame, woken by raw motion | our window takes it | the shell's cursor tracker |
| Hidden pointer | `XFixesHideCursor` | no cursor on our window | cursor tracker |
| Clicks during an effect | go through | land on us and are sent on, see below | go through |
| Taps on a touch screen | go through (not tried) | the same as clicks | go through (not tried) |
| The show | window list, by events | small KWin script, by events | the extension, by events |
| Into the middle | `XWarpPointer` | KWin's fake input, absolute | the extension; the app says which screen |
| Esc | seen (XInput2 raw events); the show gets it, too | taken by a global shortcut (`org.kde.kglobalaccel`), the show does not get it | taken by a key binding of the extension, the same |
| Other keyboards and mice paging | seen | clicks and wheel, only during an effect | not seen |
| Crash | the X server cleans up | the window goes; the guard gives Esc back, and if that is gone as well, the KWin script | the extension sees the app leave the bus and clears everything |
| The other side goes | the X server ends: so do we | KWin starts again: build everything anew | the extension leaves the bus, see "GNOME, extension" |

- **Look:** `src/look.h` and `src/overlay_look.h`, so that every system shows the same pixels. X11 and KDE get them from `qt/canvas.*`,
  which knows no window; the extension has to draw by itself and gets the numbers with `SetLook`.
- **The show** is the uppermost window that fills the screen of the audience, by the rules of `src/rules.*`. Impress on two
  screens has two such windows, and the presenter console has the focus. Titles are translated, so they are no rule.
- **Without a way to see windows** (GNOME without the extension; Sway, Hyprland, COSMIC) `PresentationRunning` is false, which for the engine
  means "cannot tell". Then the timer does not start with the first "next", the pointer is not moved to the middle, and there is no
  presenter's clock. The user has to be told, see the texts.
- **Clock and message** use the same window. The clock is on the screen that `ClockScreen` finds, as on the Mac.
- **Input** is the same everywhere: hidraw in, uinput out. Pointer speed: the grab in `speed_linux.*`, not the matrix of X11, which
  makes the pointer jump after a warp and stays after a crash.

### Who answers what in `src/platform.h`

| | X11 | KDE | GNOME |
|---|---|---|---|
| `Now`, timers | `CLOCK_BOOTTIME`, which goes on during sleep; `Qt::PreciseTimer` | the same | the same |
| `CanSend`, keys, clicks, wheel | `LinuxSender` | the same | the same |
| `SeesMotion` | `LinuxInput::Hears` | the same | the same |
| Pointer speed | `PointerSpeed` | the same, see below | the same |
| `CanShow` | everything | everything; the lens once KWin has given us a first picture | everything while the extension is on the bus |
| `PresentationRunning`, `ShowOpen`, `ShowInFront`, program in front (for `ShowApp`) | window list | script | extension |
| `CanPan` | the window under the pointer is not the show, as `OnShow` on the Mac | the same rule | the same rule |
| `AnimationsOn` | as the desktop has it, without one: yes | `AnimationDurationFactor` in `kdeglobals` is not 0 | `enable-animations` of `org.gnome.desktop.interface` |
| `Notify` | `org.freedesktop.Notifications` | the same | the same |

If nobody can see windows, `CanPan` is false: a mouse button pressed on a running show would turn the slide.

### What to watch out for

- **Mirrored screens** (laptop and projector showing the same) are two screens at the same place for KWin before 6.6 and for
  `XRRGetMonitors`. One window for each makes everything twice as dark (seen on both, with made-up screens; on KDE grey 90 becomes 25
  with one and 7 with two), and only the upper one gets the pointer. So: screens whose rectangle is the same or lies within another one count as one, with one window
  the size of the larger. It counts as `DisplayBox::mirrored`, so there is no presenter's clock on it. A rule without a screen, for
  `src/`, with a test; and the same picture tested in both nested desktops. From 6.6 on KWin makes one of them itself (read).
- **Drawing without a held button:** clicks go through, on KDE too: the window gives up the pointer as long as there is only ink. Paging with
  another mouse then leaves the drawing where it is on Wayland, as with a keyboard; the text says so. (Clicks of the remote are known.)
- **Pointer speed on Wayland** works with the usual settings of GNOME 50 and Plasma 6.8 (tried with real remotes). KDE keeps speed and acceleration for each mouse. If
  the user changed them for the receiver, our own mouse does not have them while the button is held (not tried). If it
  matters, copy them over D-Bus (`org.kde.KWin.InputDevice`). GNOME has one setting for all mice.
- **Esc on Wayland** is taken only while an effect stays or there is ink. The first Esc then ends the effect, the second the show. Impress
  ends its show when Esc is let go of, even if it never got the press (seen), and both desktops pass that on in some versions: GNOME 45 and 46
  always, KWin up to Plasma 6.2 the first time since it runs. So it is kept until the key is up. On X11 everybody gets Esc, as on Windows: one Esc
  ends the effect and the show.
  What we send ourselves is taken as well: give Esc back before sending one ("End the show" on a button), and wait for that.
- **KDE, clicks:** empty the input region, move the pointer by one and back (KWin only looks again when it moves), wait for
  "leave", click, take the pointer back. While we drag, the region stays empty. A drag with another mouse does not get through. Where there is no fake
  input (Sway), the same goes through `/dev/uinput`: all buttons, and the wheel in both directions.
- **KDE, touch:** a tap lands on us, too, and is sent on with fake input, at the same place. A swipe becomes a tap where it began. The clock can be dragged
  with a finger. Without fake input a tap is lost while an effect is on, and the settings say so if there is a touch screen. **A stylus** is lost as well: fake
  input has none. (KWin 5.27 and up to 6.2 turn it into a mouse for a window like ours, which works; from 6.3 on they do not. Read, not tried.)
- **KDE, locked screen:** for the first seconds any motion of the mouse opens a lock that came by itself. So once the screen is locked, the pointer is not moved by one
  any more until the next effect.
- **KDE, keyboard:** in Plasma 5 a click on our clock takes the keyboard away from the show; the script gives it back at once.
- **KDE, start:** KWin's screenshot service comes a moment after KWin itself, so wait for it.
- **KDE, window:** needs `fractional-scale-v1` and `viewporter`, else everything is blurred at 125 or 150 %. While it has the pointer
  and "hide pointer" is off, it has to set a visible one itself (`cursor-shape-v1`, or the cursor theme).
- **KDE, permission:** up to Plasma 6.7 screenshots and fake input need an installed `.desktop` file with the real path of the program in `Exec` and
  `X-KDE-DBUS-Restricted-Interfaces=org.kde.KWin.ScreenShot2`, `X-KDE-Wayland-Interfaces=org_kde_kwin_fake_input`. No question is asked.
  From 6.8 on neither is needed (read; only programs in a sandbox get no fake input). So never decide by the file or by the version, but by what KWin
  answers: `NoAuthorized` from a real call, or `org_kde_kwin_fake_input` missing in the registry. Without them there is no magnifier
  and no way into the middle; the rest works.
- **KDE, lens:** decided by `Version` of `org.kde.KWin.ScreenShot2`. From 5 on (Plasma 6.6, read) `CaptureScreen` leaves out our own windows
  (`hide-caller-windows`): the same for a show and for anything else. Below that `CaptureWindow` with the window of the show, and without a
  full-screen window one picture of the screen before our window opens. Again after every change and twice a second. A live picture might come
  from `zkde_screencast_unstable_v1`, which up to 6.7 needs the same permission: to be tried on a real Plasma.
- **KDE after a crash:** Esc would stay dead for every program (seen). The guard is a small parent process that lets Esc go,
  starts Freelight again and gives up in the first minute, like `mac/guard_mac.*`. At the start: unload an old script, let Esc go. If both are killed,
  the script inside KWin notices within seconds that Freelight has left the bus, and lets Esc go. The guard also ends an app that hangs, whenever Esc
  may be taken: during an effect, and as long as there is ink.
- **The end of a session:** desktop, app and guard are told to go at the same moment, and an app whose desktop has gone looks like a crash. So the guard remembers that
  it was told, and that the app was ending by itself, and does not start it again.
- **X11:** raise again when something lands above us, but not without end and never over a screen locker. That is a window with the name of one, or one that nobody
  knows and that covers all screens with no known program above it. An animated wallpaper lies below the programs. Rebuild when a compositor
  comes or goes. `BadWindow` and `BadDamage` are normal. Frames from the Present extension, not from a timer.
- **Timers** of the engine: `Qt::PreciseTimer`, see `src/platform.h`.
- **When the compositor or the X server goes,** Qt just ends the program (seen: `_exit(255)` and `exit(1)`). So this counts as a crash, unless we were told to go: the guard
  waits for a new KWin, or gives the remotes their buttons back.
- **The extension decides nothing** and tells only what the rules need, for any program of the user may ask it. What differs
  between the versions of GNOME is in one object. A mistake in it hits the whole desktop: small, and tested.
- **GNOME, extension:** GNOME switches it off with the lock screen, and off and on again whenever one that was started before it is
  switched off or updated (read). It comes back knowing nothing: no effect, and sizes as built in (seen). So the app watches its name on
  the bus. Gone: end the effect, `CanShow` false, `ApplySettings`. There: send look, clock, message and effect again, `ApplySettings`. That is also
  how it goes at login, when the app is first. Test: switch it off and on during an effect.
- **GNOME, Esc:** a key binding, not `grab_accelerator`. Whoever gives an accelerator back while GNOME tells of the key makes it write into memory that is
  gone (seen in 48 to 51), and while a virtual machine or a remote desktop in front has switched off the shortcuts, an accelerator does not count at all.
  A binding needs a setting with its keys: this one is in memory only, and changes nothing of the user's. It is made when the app comes and only switched on and off then.
- **GNOME, late frames:** a frame counts for at most 50 ms of a fade, so a slow PC fades in a few steps and not in slow motion (`src/fades.h`, the
  same in `effects.js`). The very first magnifier may take a second where there is no graphics card: its shader has to be made.
- **The tremble of the hand:** `src/steady.h` takes it out, `src/hand.h` adds what macOS and Linux need for it, and `steady.js` is the same once more
  for GNOME. `test_qt_gnome port` compares the two number for number. An effect is still on its way after the last event of the pointer.
- **The presenter view:** no program says where its slide is, so `src/find_slide.h` looks for a smaller copy of the show in it. X11 and KDE
  take pictures of both windows (`qt/slide_copy.*`), and `Canvas` draws what is on the show once more, smaller. In GNOME the extension does both by
  itself (`slide.js`): a picture never goes over the bus, or any program could ask for one. It looks when an effect begins, not in the middle.
- **GNOME, versions:** after an update GNOME runs the old code until the next login. So `Hello` answers with a sum of the files it was loaded from, and
  the app has been built with that of its own. If they differ, it says what to do, and has to get along with the version before until then.
- **GNOME, another program is faster:** the extension serves one at a time. If it does not answer us, the settings say so, and we go on asking every ten seconds.
- **Locked screen, sleep, screens that change:** end the effect (`Engine::AllReleased`), as on the Mac.
- **Another user takes over the screen** without the first one logging out: `uaccess` decides who may open the files, not who keeps them. Our
  open hidraw and uinput go on working, so the first Freelight would still hear the remote and type into the session of the second
  (from the documentation; WSL has no seats). So, as with `NSWorkspaceSessionDidResignActiveNotification` on the Mac: when `Active` of our
  `org.freedesktop.login1.Session` becomes false, `Engine::AllReleased`, then stop `LinuxInput`, `LinuxSender`, `PointerSpeed` and both `Presenter`. True again: start them.
  To be tried with two users on a real computer.

## What each desktop cannot do, and what the user is told

The settings window says it on the page "General", where the Mac has its permissions, only when it applies. Not on the screen in
the middle of a talk. An effect that cannot be shown says so with `CanShow`: its button then stays with the remote.

| When | Text |
|---|---|
| remote there but not to be opened, or no `/dev/uinput` | `LinuxInput::HowToUnlock()`: commands with a button that copies them, or, with the rule installed, to plug in again |
| GNOME on Wayland, no extension | "GNOME only lets its own extensions draw over a presentation. Install the Freelight extension, then log out and in again once. Until then the buttons work, but start the timer by hand." / „GNOME lässt nur eigene Erweiterungen über eine Präsentation zeichnen. Installiere die Freelight-Erweiterung und melde dich danach einmal ab und wieder an. Bis dahin gehen die Tasten, aber starte den Timer von Hand.“ |
| ... installed, but this GNOME does not know it yet | "Log out and in again once, then Freelight can show its effects." / „Melde dich einmal ab und wieder an, dann kann Freelight seine Effekte zeigen.“ |
| ... older than the app | "Freelight was updated. Please log out and in again once." / „Freelight wurde aktualisiert. Bitte melde dich einmal ab und wieder an.“ |
| ... does not answer | "The Freelight extension does not answer, perhaps because another program is using it. Freelight goes on trying." / „Die Freelight-Erweiterung antwortet nicht, vielleicht weil ein anderes Programm sie benutzt. Freelight versucht es weiter.“ |
| ... too old or too new for it | "The extension does not know this version of GNOME yet. The buttons work, the effects do not. Start the timer by hand." / „Die Erweiterung kennt diese GNOME-Version noch nicht. Die Tasten gehen, die Effekte nicht. Starte den Timer von Hand.“ |
| KDE says `NoAuthorized` | "The magnifier needs Freelight to be installed as a package." / „Für die Lupe muss Freelight als Paket installiert sein.“ |
| a touch screen, but no fake input (Sway) | "While an effect is on, tapping on the touch screen does nothing here." / „Während ein Effekt an ist, bewirkt Tippen auf dem Touchscreen hier nichts.“ |
| Wayland, drawing | "Paging on the keyboard or with another mouse does not clear the drawing here." / „Beim Blättern auf der Tastatur oder mit einer anderen Maus bleibt die Zeichnung hier stehen.“ |
| effects, but windows cannot be seen (Sway, Hyprland, COSMIC) | "Freelight cannot tell here whether a presentation is running. Start the timer by hand." / „Freelight erkennt hier nicht, ob eine Präsentation läuft. Starte den Timer von Hand.“ |
| no way to draw | "Freelight cannot show effects on this desktop. The buttons work. Start the timer by hand." / „Auf diesem Desktop kann Freelight keine Effekte zeigen. Die Tasten gehen. Starte den Timer von Hand.“ |

Where the timer has to be started by hand, the page "Timer" says so as well, in place of "As soon as a presentation is running".

"Esc to stop" in `Engine::Latch` is true on all three. Where Esc cannot be had (labwc), it is left out, also on the page "Help": `Platform::HearsEsc()`.

**Not planned:** GNOME on Wayland without the extension. A window through Xwayland lies above the show, but its circle does not move
over a Wayland program (seen); an ordinary window takes the keyboard away from the show (seen). Also not planned: a rule that opens all
keyboards, because then every program of the user could read passwords.

## Tray and settings

- **Tray:** `QSystemTrayIcon`, the menu of the other two. Qt asks only once per process whether there is a tray (read, 6.4.2), and at login we
  may be faster than it: so make the icon only when `org.kde.StatusNotifierWatcher` says that a host is there, and wait for that. Try the start
  at login on a real Plasma and Ubuntu. Plain GNOME has none, so starting Freelight again always opens the settings (one instance,
  found over D-Bus).
- **Notifications** ("battery low", the alarm) go straight to `org.freedesktop.Notifications`, never through the tray icon: without a tray
  Qt drops them silently.
- **Settings:** an ordinary Qt window with the pages, names, limits and texts of `src/options.h`, laid out like
  `mac/settings_mac.mm`, German and English, light and dark. It opens at the first start and when asked for, never by itself during
  a show. No diagnostics, as on the Mac.
- **Start at login:** `~/.config/autostart/freelight.desktop`. **Settings file and log:** as now, `~/.config` and `~/.local/state`.
- **Who else wants the remote:** Solaar, Projecteur, logiops. Say so, as for Logitech Options.

## Minimum

Qt 6.4: Ubuntu 24.04, Debian 13, a current Fedora. KDE Plasma 5.27. GNOME 45 on Wayland. X11 with any window manager, which mostly means
Xfce, Cinnamon, MATE and older Plasma or GNOME: GNOME 50 and Plasma 6.8 have no X11 session any more. Debian 12 (GNOME 43, older
libraries) is left out: it would need a package of its own.

Run here: KWin 5.27, GNOME 46, 48.7, 50.1, 50.7 and 51.2, all of `gnome.sh` on each. With real remotes: GNOME 50.1, Plasma 6.8.1. **Only read
about:** Plasma 6.0 to 6.7 and GNOME 45, 47 and 49. GNOME 51 needs another shader for the round lens (`vfunc_get_static_snippet`), and it works. Sway and Hyprland may get the KDE way without KWin's parts; nothing is promised.

## Packages

1. **Done: `.deb` and `.rpm`** from the same CMake file (`cmake/packages.cmake`, CPack): program, udev rule, `.desktop` file, icons, extension in
   `/usr/share/gnome-shell/extensions`. Built in a container of the oldest system promised, Ubuntu 24.04 and Fedora 44 (never `ubuntu-latest`), and
   installed, started and removed on Ubuntu 24.04 and 26.04, Debian 13, Fedora 44 and 45, each with its own GNOME Shell (`tests/nested/package.sh`).
   Also installed by hand in the live systems of Ubuntu 26.04.1 and Fedora 45 KDE, in a virtual machine: see [ERSTER-TEST.md](ERSTER-TEST.md).
   - **The .deb asks for `libqt6gui6t64` or `libqt6gui6`:** Ubuntu 24.04 has only the first name, Debian 13 and Ubuntu 26.04 only the second.
   - **`uinput` needs no file in `modules-load.d`:** the rule makes `/dev/uinput` at every start (`static_node`), and opening it loads the module.
   - **After installing** (`postinst`, `%post`), so that a remote that is plugged in works at once: `udevadm control --reload`, `modprobe uinput`, then
     `udevadm trigger` for `hidraw`, `input` and `misc`. None of them may make the installation fail (containers have no udev).
   - **The extension:** the running GNOME does not know a new one, and `enableExtension` then just returns false (read). So the app looks first
     (`GetExtensionInfo`). Known: it offers to switch it on. Unknown: "log out and in again", and it offers again after that.
   - **Depends on `qt6-wayland`,** which no other package brings: without it Qt finds no Wayland and the app does not start where there is no X server.
     KDE needs the `.desktop` file with the real path of the program, GNOME the extension in a folder with the name from its `metadata.json`.
2. **AppImage**, not begun: some 30 MB with its own Qt instead of 0.6 (estimated), cannot bring the rule, so the app shows the commands (`HowToUnlock` with the rule inside the image); it writes its `.desktop` file at
   each start (the path changes) and copies the extension to `~/.local/share`.
3. **No Flatpak:** it can install neither a udev rule nor an extension, and KWin would not find the program by its path.
4. extensions.gnome.org later: after a review, and its terms (compatible with the GPL; MIT is) are the user's to accept.

X11 and Sway stay experimental until a real remote has been tried there.

## Order of work

Each step ends with something that runs, and with tests in the nested desktops where there is one. Wayland comes first: current Ubuntu
and Fedora have nothing else, and it is where we know least.

0. **On two real desktops:** a current Fedora KDE and a current Ubuntu. Done in virtual machines: the extension loads, the lens and the pointer speed
   work. Still to be done on a real computer, started from a USB stick ([ERSTER-TEST.md](ERSTER-TEST.md)): is it smooth, mirrored screens.
1. **Done. Share more:** `src/overlay_look.h`, `src/fades.h`, `src/rules.*` (show, clock screen, mirrored screens, timers, file stamp),
   `Platform::HearsEsc()`. Built and tested on Windows and on a Mac again.
2. **Done. App without effects:** `qt/main.cpp`, `platform_qt.*` (timers, sending, pointer speed), `session_qt.*`, tray, one instance, guard.
   The remote can page, click and start a show on every desktop. Seen: started in Xvfb, KWin and GNOME Shell without a screen; what the
   buttons do only with made-up reports, for a nested desktop hears no uinput.
3. **Done. GNOME:** `linux/gnome-extension/`, `desktop_gnome.*`. All effects, clock, message, show.
4. **Done. KDE:** `desktop_layer.*`, `kwin.*` (script, screenshot, Esc), `qt/protocols/`. Independent of 3.
5. **Done. Settings window:** `settings_qt.*`. Independent of 3 and 4.
6. **Done. X11:** `desktop_x11.*`, `other_x11.*`. Independent of 3 to 5.
7. **Done. Packages** and CI, README. **Real desktops with real remotes:** GNOME 50 and Plasma 6.8 done, in virtual machines. Left: a real computer,
   X11. Only then a release.

| File | What |
|---|---|
| `qt/main.cpp`, `session_qt.*` | the app around the engine, like `mac/main.mm`, `mac/session_mac.*` |
| `qt/platform_qt.*` | `Platform`: timers, `LinuxSender`, `PointerSpeed`, when Esc and clicks go where, and the rest passed on to the desktop |
| `qt/desktop.h`, `desktop.cpp` | what a way to draw has to do, and which one is chosen |
| `qt/windows_qt.*` | from the windows a desktop knows to the rules in `src/rules.*`, for all three |
| `qt/canvas.*`, `signs.*` | for X11 and KDE: all effects, message and clock as pixels, what fades and what has to be drawn again |
| `qt/notes_qt.h` | the texts above |
| `qt/app_qt.*`, `seat_qt.*` | one instance, start at login, Solaar and others; sleep, lock, another user |
| `qt/desktop_x11.*`, `other_x11.*` | X11: window, copy of the screen, lens; keys and clicks of others |
| `qt/desktop_layer.*`, `kwin.*`, `kwin_script.js`, `protocols/*.xml` | layer-shell; what only KWin has |
| `qt/desktop_gnome.*`, `linux/gnome-extension/` | D-Bus side of the app; `extension.js`, `metadata.json` |
| `qt/tray_qt.*`, `settings_qt.*`, `guard_linux.*` | tray, settings, after a crash |
| `linux/freelight.desktop`, `cmake/packages.cmake`, `linux/package/`, `linux/package.sh` | installing, packages |
| `tests/test_qt_*.cpp`, `tests/nested/*` | the app without a desktop; the desktops without a screen |

### Seen together

`tests/nested/talk.sh` holds a small talk with LibreOffice Impress 24.2 on two screens in KWin 5.27, GNOME Shell 46 and Xorg with openbox (with and
without picom). The remote is played, at the level of its reports; all the rest is the real program, and what it types goes through the kernel.
Start, next, back, spotlight, laser, magnifier, pen, message, Esc, "End the show" on a button, the clock beside the slides, the
settings window with its preview while the mouse holds a slider, and a crash in the middle: nothing stays on the screen, Esc is
free, and the remote has its buttons back.

With Impress's presenter console both screens are full, so there is no clock of ours unless one screen is that of a laptop and the main one.

### Not tried yet

- A real computer with a graphics card. So: how smooth it is, tearing without a compositor.
- Bluetooth on a computer's own adapter. Both remotes were tried over Bluetooth in the two virtual machines, with a USB adapter (AIC8800) passed on.
  The connection of the Spotlight 2 timed out now and then there; Freelight found it again each time.
- The first minutes after the pairing with Fedora, with a real remote and the package that has `src/hid_id.h`. BlueZ 5.88 first gave the kernel 0
  for both numbers of both remotes, and the right ones only when they connected again; played with uhid since.
- X11 with a real remote. Plasma 6.0 to 6.7, GNOME 45, 47 and 49: only read. `kde.sh` does not run with Plasma 6: KWin 6.6 and 6.8 crash at
  the start in our containers, with their virtual screen and without a graphics card; why was not looked into.
- Real screen lockers, sleep and a second user while an effect is on (only with a played logind).
- The clock on the screen of a laptop next to a presenter console.
- A real touch screen, and a stylus. Logging out and shutting down on a real GNOME and Plasma. Real virtual machines and remote desktops in front while Esc is taken.
- Budgie and Phosh: only which way to draw is chosen, played in sway.
- PowerPoint in the browser, Google Slides and Okular: only their shortcuts are known.
- labwc, Hyprland, COSMIC; the real Breeze style in the settings window; a screen reader.
- The CI jobs at GitHub. The steps of `linux-app`, `package` and `test-package` ran in fresh systems here, as root and with the rights Docker gives.

## macOS (branch `macos`)

A native app in `mac/` (AppKit, Core Animation), not the Qt front end. Build it with `mac/bauen.sh`
(`mac/bauen.sh test` also runs the tests) or with CMake; both give `Freelight.app` for Apple and Intel
processors, macOS 12 or newer.

**Tried on a MacBook with a Spotlight 2:** motion and keys of the remote, sending keys, both
permissions, and the spotlight, which follows smoothly at 120 Hz above a full-screen PowerPoint show. Later
(macOS 27): the Spotlight 1, too, and both remotes over Bluetooth.

**Written, and tested without a screen:**

- core and access to the remotes through IOKit, folders, language;
- motion and keys of the remotes, device by device (IOKit), and the keys, clicks and wheel of
  everything else (an event tap that only listens): needs "Input Monitoring";
- sending keys, clicks, wheel and pointer: needs "Accessibility". Starting a show uses the shortcuts
  of PowerPoint and Keynote for the Mac;
- all effects in a click-through window on each screen: spotlight, squarelight, magnifier (needs "Screen
  Recording"), laser dot, pen, and the short message;
- the mouse pointer is hidden while an effect is on, with the magnifier only while there is a lens to see. It
  comes back with the end of the effect, with sleep, with locking the Mac and with the end of the app;
- the presenter's clock on the screen that only the presenter sees;
- the settings window and the menu in the menu bar, with the words of the Windows app (`src/options.h`),
  starting at login, and the three permissions with their state. The window opens on the first start and
  whenever Freelight is opened, as on Windows; not at login, and not by itself over a running show;
- should Freelight stop reacting during an effect, or crash, it ends, lets go of the mouse button and is started
  again, so that the remote does not keep buttons that nobody listens to (`mac/guard_mac.*`). After a crash
  in the first minute it stays off.

Screen Recording is only asked for once the magnifier was wanted, or from the settings, and never by itself
while any program fills a screen. Until it is allowed, the magnifier shows nothing and the pointer stays.

`tests/test_mac_wiring.mm` sends recorded-style reports through the real decoder, engine and timers,
and checks what the screen, the pointer and the clock are told, and what is left when the Mac falls
asleep, the remote goes away or the app ends or crashes.

Until "Accessibility" is allowed, buttons whose action has to be typed or clicked by Freelight stay with
the remote, so they go on working as without the app.

**Not tried yet on a real screen:** whether the pointer really stays hidden over PowerPoint and Keynote,
and is back after `kill -9`; the magnifier (no real picture was ever taken: how long it takes, whether
our own effects stay out of it, its colours); the pen with fast strokes; the clock with two screens; the
settings window over a full-screen show; starting at login; sleep;
the new start after a hang; VoiceOver; macOS 12 to 26.

**Not built:** the installer, and the diagnostics of the Windows app.

**Limits:**

- Hiding the pointer from the background has no public way. Freelight uses a property of the window
  server that other programs have used for years; without it the pointer just stays. Over the Dock it
  always shows.
- macOS 15 and later may ask again from time to time whether Freelight may go on recording the screen,
  perhaps in the middle of a talk. Whoever does not use the magnifier need not allow it.
- The pointer speed changes the tracking speed of the remote alone while the button is held (`mac/speed_mac.*`).
  No panning inside a show.
- A document edited in full screen counts as a show.
- The list of windows does not tell the presenter view from the slides. With both swapped in PowerPoint or
  Keynote the clock is on the wrong screen; if it is not clear who sees what, there is none. With a show on
  both screens it only shows on a laptop that is also the main screen (the one with the menu bar).
- While any program fills a screen, messages are only in the menu, and permissions are only asked for from there or
  from the settings.
- In Keynote "from the start" begins at the selected slide.
- Without a paid Apple developer account macOS warns before the first start, see below.
- macOS may open a forgotten copy of the app from a build folder. Build for a try with
  `OUT=folder.noindex mac/bauen.sh`, and delete it afterwards.

### Signing

macOS ties the permissions to the signature. Keys never belong in the repository (`.gitignore` has the
usual endings).

- **Building it yourself:** ad hoc, and every build needs its permissions again. `mac/zertifikat.sh` makes a
  certificate of your own in `~/.freelight-signing`, once; `mac/bauen.sh` then signs with it. Everybody has
  another one, so such a build is only for one's own Mac.
- **Builds at GitHub for every push:** ad hoc, only to see that it builds.
- **Releases, to be done before the first one:** all of them signed with one and the same certificate, so
  that an update keeps the permissions. Its key goes into an encrypted secret of a GitHub environment that
  only a release may use, after approval, never pull requests; a copy of it is kept offline, for without it
  every user has to give the permissions again.
  1. Self-made certificate: free, but macOS warns before the first start and the user has to allow the app
     under Privacy & Security.
  2. "Developer ID" with notarization, 99 US dollars a year: no warning. Changing to it later costs
     every user one more round of permissions.

`mac/trackpad/` is a small program of its own that keeps the built-in trackpad working while the receiver
of the Spotlight is plugged in. It is not part of the app yet.
