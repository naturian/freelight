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
4. **Try first, build later:** a small transparent window that follows the pointer over a
   full-screen show, on X11, KDE Plasma (Wayland) and GNOME (Wayland).
5. **Qt 6 front end** in `qt/`: effects (X11 first, then KDE with layer-shell), tray, settings, clock.
6. **Packages:** .deb, AppImage; experimental until tried with real remotes on real desktops.

## Known limits

- Wayland tells a window the pointer position only while the pointer is over it. While an effect
  follows the pointer, clicks do not reach the show. (Projecteur has the same limit.)
- GNOME on Wayland has no official way to put something above a full-screen show. It may work
  through XWayland; otherwise only X11 and KDE will be supported.
- The magnifier needs a picture of the screen. GNOME may ask for permission each time.

## macOS (branch `macos`)

Done: core and access to the remotes through IOKit, folders, language, autostart; builds and tests on
a Mac at GitHub, for Apple and Intel processors. Next, after a try with a real remote on a MacBook:
input (CGEvent, needs "Accessibility"), motion and keys of the remotes, effects with the same Qt front
end, the magnifier (needs "Screen Recording"), signing. Without a paid Apple developer account macOS
warns before the first start.
