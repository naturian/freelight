# SPDX-License-Identifier: MIT
# Arranges the made-up screens of a GNOME Shell without a screen: gnome_screens.py X,Y,SCALE,FIRST[+SECOND] ...
# FIRST and SECOND: which of the screens, counted from 0; two of them show the same. The first group gets the top bar.
import sys

from gi.repository import Gio, GLib

bus = Gio.bus_get_sync(Gio.BusType.SESSION)
where = ("org.gnome.Mutter.DisplayConfig", "/org/gnome/Mutter/DisplayConfig", "org.gnome.Mutter.DisplayConfig")
serial, screens, _, _ = bus.call_sync(*where, "GetCurrentState", None, None, 0, -1, None).unpack()
groups = []
for n, a in enumerate(sys.argv[1:]):
    x, y, scale, which = a.split(",")
    of = [screens[int(i)] for i in which.split("+")]
    scale = min(of[0][1][0][5], key=lambda s: abs(s - float(scale)))  # the nearest that is offered
    groups.append((int(x), int(y), scale, 0, n == 0, [(s[0][0], s[1][0][0], {}) for s in of]))
bus.call_sync(*where, "ApplyMonitorsConfig", GLib.Variant("(uua(iiduba(ssa{sv}))a{sv})", (serial, 1, groups, {})), None, 0, -1, None)
print("screens:", *[f"{g[0]},{g[1]} at {g[2]:.3f}" for g in groups])
