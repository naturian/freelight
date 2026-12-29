# Plan for the Linux version

Windows and macOS are done. They share the core (`src/hidpp`, `presenter`, `settings`, `nav`, `talk`), and the engine
(`src/engine.*`) with what the buttons do. It asks a `Platform` (`src/platform.h`) for everything else. Linux gets a third one.

**Done:** access to the remotes (`src/hid_linux.cpp`, udev rule, `freelight-probe`) and the whole input side in `linux/`:
motion and keys of the remotes, sending with the right keyboard layout, pointer speed. It has no thread the front end has to
know of: that watches two files and calls `Dispatch`. **Missing:** everything one can see. That is this plan.

"Seen" below means: in a nested desktop without a screen, drawn by the processor, with made-up input (Ubuntu 24.04, December
2026). Stacking, focus and where clicks go should be the same on a real one. How smooth it is, real graphics drivers and real
remotes are not tried at all.

## One program, three ways to draw

One Qt 6 program (Widgets, D-Bus), new folder `qt/`. Qt does tray, settings, timers and D-Bus. It does **not** draw the effects:
its windows are black on X11 without a compositor and wrong across two screens with different scaling. Each way to draw is one
class behind `qt/desktop.h`, which also knows the pointer, the show, the picture for the lens and Esc, as these belong together:

| | X11 | KDE Plasma, Wayland | GNOME, Wayland |
|---|---|---|---|
| Chosen if | no `WAYLAND_DISPLAY` | the compositor has `zwlr_layer_shell_v1` | GNOME Shell is on the bus |
| Window | override-redirect, click-through, one per screen, our own Xlib connection | layer surface on "overlay", one per screen, our own connection with `libwayland-client` | none: our GNOME Shell extension draws, told over D-Bus |
| Spotlight, squarelight, dot, pen, message | ARGB window. Without a compositor an opaque one with a live copy of what is below | shared memory; only what changed, at most once per frame callback | actors above everything, the hole and the ink drawn with cairo |
| Magnifier | live: XComposite pictures of the windows below, without us | picture of the show's window alone (`ScreenShot2.CaptureWindow`), again after every change and twice a second | live: a clone of the whole shell, round by a shader |
| Pointer | `XQueryPointer` once a frame, woken by raw motion | our window takes it | the shell's cursor tracker |
| Hidden pointer | `XFixesHideCursor` | no cursor on our window | cursor tracker |
| Clicks during an effect | go through | land on us and are sent on, see below | go through |
| The show | window list, by events | small KWin script, by events | the extension, by events |
| Into the middle | `XWarpPointer` | KWin's fake input, absolute | the extension; the app says which screen |
| Esc | seen (XInput2 raw events); the show gets it, too | taken by a global shortcut (`org.kde.kglobalaccel`), the show does not get it | taken by the extension, the same |
| Other keyboards and mice paging | seen | clicks and wheel only | not seen |
| Crash | the X server cleans up | the window goes; the guard gives Esc back | the extension sees the app leave the bus and clears everything |

- **Look:** `src/look.h` and what is now `mac/overlay_look.h`, so that every system shows the same pixels. The extension has to
  draw by itself and gets the numbers with `SetLook`.
- **The show** is the uppermost window that fills the screen of the audience, by the rules of `mac/rules_mac.*`. Impress on two
  screens has two such windows, and the presenter console has the focus. Titles are translated, so they are no rule. All three
  ways know whether a show is running: the engine needs no "cannot tell".
- **Clock and message** use the same window. The clock is on the screen that `ClockScreen` finds, as on the Mac.
- **Input** is the same everywhere: hidraw in, uinput out. Pointer speed: the grab in `speed_linux.*`, not the matrix of X11, which
  makes the pointer jump after a warp and stays after a crash.

### What to watch out for

- **Esc on Wayland** is taken only while an effect stays or there is ink. The first Esc then ends the effect, the second the show.
  What we send ourselves is taken as well: give Esc back before sending one ("End the show" on a button), and wait for that.
- **KDE, clicks:** empty the input region, move the pointer by one and back (KWin only looks again when it moves), wait for
  "leave", click, take the pointer back. While we drag, the region stays empty. A drag with another mouse does not get through.
- **KDE, permission:** screenshots and fake input need an installed `.desktop` file with the real path of the program in `Exec` and
  `X-KDE-DBUS-Restricted-Interfaces=org.kde.KWin.ScreenShot2`, `X-KDE-Wayland-Interfaces=org_kde_kwin_fake_input`. No question is asked.
  Without them there is no magnifier and no way into the middle; the rest works.
- **KDE, lens without a full-screen window:** one picture of the screen before our window opens.
- **KDE after a crash:** Esc would stay dead for every program (seen). The guard is a small parent process that lets Esc go,
  starts Freelight again and gives up in the first minute, like `mac/guard_mac.*`. At the start: unload an old script, let Esc go.
- **X11:** raise again when something lands above us, but not without end and never over a screen locker. Rebuild when a compositor
  comes or goes. `BadWindow` and `BadDamage` are normal. Frames from the Present extension, not from a timer.
- **Timers** of the engine: `Qt::PreciseTimer`, see `src/platform.h`.
- **The extension decides nothing** and tells only what the rules need, for any program of the user may ask it. What differs
  between the versions of GNOME is in one object. A mistake in it hits the whole desktop: small, and tested.
- **Locked screen, sleep, screens that change:** end the effect (`Engine::AllReleased`), as on the Mac.

## What each desktop cannot do, and what the user is told

The settings window says it on the page "General", where the Mac has its permissions, only when it applies. Not on the screen in
the middle of a talk. An effect that cannot be shown says so with `CanShow`: its button then stays with the remote.

| When | Text |
|---|---|
| udev rule missing | `LinuxInput::HowToUnlock()`, with a button that copies the commands |
| GNOME on Wayland, no extension | "GNOME only lets its own extensions draw over a presentation. Install the Freelight extension, then log out and in again once." / „GNOME lässt nur eigene Erweiterungen über eine Präsentation zeichnen. Installiere die Freelight-Erweiterung und melde dich danach einmal ab und wieder an.“ |
| ... too old or too new for it | "The extension does not know this version of GNOME yet. The buttons work, the effects do not." / „Die Erweiterung kennt diese GNOME-Version noch nicht. Die Tasten gehen, die Effekte nicht.“ |
| KDE, not installed as a package | "The magnifier needs Freelight to be installed as a package." / „Für die Lupe muss Freelight als Paket installiert sein.“ |
| Wayland, drawing | "Paging on the keyboard does not clear the drawing here." / „Beim Blättern auf der Tastatur bleibt die Zeichnung hier stehen.“ |
| no way to draw | "Freelight cannot show effects on this desktop. The buttons work." / „Auf diesem Desktop kann Freelight keine Effekte zeigen. Die Tasten gehen.“ |

"Esc to stop" in `Engine::Latch` is true on all three. Where Esc cannot be had (labwc), it must be left out: a new
`Platform::HearsEsc()`, true unless it says otherwise.

**Not planned:** GNOME on Wayland without the extension. A window through Xwayland lies above the show, but its circle does not move
over a Wayland program (seen); an ordinary window takes the keyboard away from the show (seen). Also not planned: a rule that opens all
keyboards, because then every program of the user could read passwords.

## Tray and settings

- **Tray:** `QSystemTrayIcon`, the menu of the other two. Plain GNOME has none, so starting Freelight again always opens the settings
  (one instance, found over D-Bus).
- **Settings:** an ordinary Qt window with the pages, names, limits and texts of `src/options.h`, laid out like
  `mac/settings_mac.mm`, German and English, light and dark. It opens at the first start and when asked for, never by itself during
  a show. No diagnostics, as on the Mac.
- **Start at login:** `~/.config/autostart/freelight.desktop`. **Settings file and log:** as now, `~/.config` and `~/.local/state`.
- **Who else wants the remote:** Solaar, Projecteur, logiops. Say so, as for Logitech Options.

## Minimum

Qt 6.4: Ubuntu 24.04, Debian 12 or newer. X11 with any window manager. KDE Plasma 5.27. GNOME 45 on Wayland; GNOME 43 and 44 only
with "GNOME on Xorg". GNOME 50 has no X11 session any more, so there the extension is the only way.

Run here: KWin 5.27, GNOME 46. **Only read about:** Plasma 6 and GNOME 47 to 51, which most people have. GNOME 51 needs another
shader for the round lens (`vfunc_get_static_snippet`). Sway and Hyprland may get the KDE way without KWin's parts; nothing is promised.

## Packages

1. **`.deb`** (CPack), first: program, udev rule, `.desktop` file, icon, extension in `/usr/share/gnome-shell/extensions`. The app offers to
   switch the extension on; one new login is needed. **`.rpm`** from the same CMake file, built on Fedora at GitHub.
2. **AppImage**, second: cannot bring the rule, so the app shows the commands; it writes its `.desktop` file at each start (the path
   changes) and copies the extension to `~/.local/share`.
3. **No Flatpak:** it can install neither a udev rule nor an extension, and KWin would not find the program by its path.
4. extensions.gnome.org later: after a review, and its terms (compatible with the GPL; MIT is) are the user's to accept.

Everything is called experimental until a real remote has been tried on that desktop.

## Order of work

Each step ends with something that runs, and with tests in the nested desktops where there is one.

1. **Share more:** `mac/overlay_look.h`, `mac/fades.h` and the plain rules of `mac/rules_mac.*` (show, clock screen, timers, file stamp) to
   `src/`. `Platform::HearsEsc()`. Build on Windows and on a Mac again.
2. **App without effects:** `qt/main.cpp`, `platform_qt.*` (timers, sending, pointer speed), `session_qt.*`, tray, one instance, guard.
   The remote can then page, click and start a show on every desktop.
3. **X11:** `desktop_x11.*`, `other_x11.*`. All effects, clock, message, show.
4. **Settings window:** `settings_qt.*`. Independent of 3.
5. **KDE:** `desktop_layer.*`, `kwin.*` (script, screenshot, Esc), `qt/protocols/`. Independent of 3 and 4.
6. **GNOME:** `linux/gnome-extension/`, `desktop_gnome.*`. The same.
7. **Packages** and CI, README. **Real desktops with real remotes:** X11, Plasma 6, a current GNOME. Only then a release.

| File | What |
|---|---|
| `qt/main.cpp`, `session_qt.*` | the app around the engine, like `mac/main.mm`, `mac/session_mac.*` |
| `qt/platform_qt.*` | `Platform`: timers, `LinuxSender`, `PointerSpeed`, and the rest passed on to the desktop |
| `qt/desktop.h` | what a way to draw has to do; replaces `linux/other_input.h` where Esc and clicks come from it |
| `qt/desktop_x11.*`, `other_x11.*` | X11: window, copy of the screen, lens; keys and clicks of others |
| `qt/desktop_layer.*`, `kwin.*`, `kwin_script.js`, `protocols/*.xml` | layer-shell; what only KWin has |
| `qt/desktop_gnome.*`, `linux/gnome-extension/` | D-Bus side of the app; `extension.js`, `metadata.json` |
| `qt/tray_qt.*`, `settings_qt.*`, `guard_linux.*` | tray, settings, after a crash |
| `linux/freelight.desktop`, `cmake/packages.cmake` | installing |
| `tests/test_qt_wiring.cpp`, `tests/nested/*.sh` | engine and platform without a screen; the desktops without a screen |

## macOS (branch `macos`)

A native app in `mac/` (AppKit, Core Animation), not the Qt front end. Build it with `mac/bauen.sh`
(`mac/bauen.sh test` also runs the tests) or with CMake; both give `Freelight.app` for Apple and Intel
processors, macOS 12 or newer.

**Tried on a MacBook with a Spotlight 2:** motion and keys of the remote, sending keys, both
permissions, and the spotlight, which follows smoothly at 120 Hz above a full-screen PowerPoint show.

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
settings window over a full-screen show; starting at login; sleep; Bluetooth; the Spotlight 1;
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
