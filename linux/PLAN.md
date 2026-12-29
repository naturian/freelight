# Plan for the Linux version

The Windows app stays as it is. Both share the core (`src/hidpp`, `presenter`, `settings`, `nav`, `talk`).

1. **Done:** core without Windows, access to the remotes through hidraw, udev rule, `freelight-probe`,
   tests with a simulated remote, also through the Linux kernel.
2. **Shared behaviour:** move what the buttons do from `src/main.cpp` into an engine without any
   window (`src/engine.*`) with a small platform interface (timers, sending keys, pointer, effects,
   clock, notifications). The Windows app must behave exactly as before; tests with made-up time.
   Check on Windows with both real remotes before merging.
3. **Input on Linux:** motion and keys of the remotes from hidraw (evdev drops reports without
   motion, which is how a light hold is seen), sending through uinput, pointer speed by scaling.
   The engine also needs the keys and clicks of all other devices, which the udev rule does not
   open: without them Esc does not end an effect (the message on the screen promises it does), and
   paging with the keyboard leaves the drawing and the magnifier's picture as they were. On X11
   XInput2 raw events show them. On Wayland at least Esc is needed, as a global shortcut (desktop
   portal) or typed into our own window; where neither works, the message has to say something else.
4. **Try first, build later:** a small transparent window that follows the pointer over a
   full-screen show, on X11, KDE Plasma (Wayland) and GNOME (Wayland). Also whether we can see
   that a show is running at all (see the limits).
5. **Qt 6 front end** in `qt/`: effects (X11 first, then KDE with layer-shell), tray, settings, clock.
   Its timers must be `Qt::PreciseTimer`, see `src/platform.h`.
6. **Packages:** .deb, AppImage; experimental until tried with real remotes on real desktops.

## Known limits

- Wayland tells a window the pointer position only while the pointer is over it. While an effect
  follows the pointer, clicks do not reach the show. (Projecteur has the same limit.)
- GNOME on Wayland has no official way to put something above a full-screen show. It may work
  through XWayland; otherwise only X11 and KDE will be supported.
- GNOME on Wayland does not tell a program whether another window fills the screen. Without that
  the talk timer does not start with the first Next, only by hand; the pointer does not go to the
  middle on a new slide; and the alarm shows its message over a running show. Before the front end
  is built, the engine needs a way to hear "cannot tell", so that Next can start the timer there.
- The magnifier needs a picture of the screen. GNOME may ask for permission each time.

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
