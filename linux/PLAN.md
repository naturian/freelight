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

**Written, and tested without a screen:**

- core and access to the remotes through IOKit, folders, language, autostart (no switch for it yet);
- motion and keys of the remotes, device by device (IOKit), and the keys, clicks and wheel of
  everything else (an event tap that only listens): needs "Input Monitoring";
- sending keys, clicks, wheel and pointer: needs "Accessibility". Starting a show uses the shortcuts
  of PowerPoint and Keynote for the Mac;
- spotlight, squarelight and the short message, in a click-through window on each screen;
- a menu bar item: state, missing permissions, pause, start again, quit.

`tests/test_mac_wiring.mm` sends recorded-style reports through the real decoder, engine and timers,
and checks what is left when the Mac falls asleep, the remote goes away or the app ends.

Until "Accessibility" is allowed, buttons whose action has to be typed or clicked by Freelight stay with
the remote, so they go on working as without the app.

**Not tried yet:** nobody has started the app. To look at first: both permissions, the circle over a
full-screen PowerPoint and Keynote show, the light hold with a real remote, clicks through the
overlay, two screens, sleep, Bluetooth, the Spotlight 1.

**Not built yet:** magnifier (needs "Screen Recording"), laser dot (what a hard press shows by
default, so for now that shows nothing), pen, presenter clock, settings window, installer. They log
one line and show nothing; a press that would only choose one of them does what the remote does by
itself. The settings can only be changed in `settings.ini`, also while the app runs: it reads the file
again within two seconds.

**Limits:** the pointer stays visible (hiding it from the background has no public way), a Mac has no
public pointer speed for the Spotlight 1, no panning inside a show, and a document edited in full
screen counts as a show. The app is only signed ad hoc: macOS warns before the first start, and after
every new build both permissions have to be given again. Better needs a paid Apple developer account.
