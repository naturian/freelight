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

Done: core and access to the remotes through IOKit, folders, language, autostart; builds and tests on
a Mac at GitHub, for Apple and Intel processors. Next, after a try with a real remote on a MacBook:
input (CGEvent, needs "Accessibility"), motion and keys of the remotes, effects with the same Qt front
end, the magnifier (needs "Screen Recording"), signing. Without a paid Apple developer account macOS
warns before the first start.
