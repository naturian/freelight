# SPDX-License-Identifier: MIT
# Plays the desktop around Freelight on a bus of its own, for the nested tests: the tray, the notifications and logind. Says on standard
# output what it is told. Commands are lines written into the pipe given as the first argument:
#   tray            from now on there is a tray (with the second argument "tray" from the beginning)
#   menu            prints the menu of the icon
#   click TEXT      chooses the entry that begins with TEXT; "A > B" for one in a submenu
#   activate        a click on the icon
#   sleep 1|0       the PC falls asleep, is awake again
#   lock            the screen is locked
#   active 1|0      the screen is ours, or belongs to another user
import os, sys, threading
import dbus, dbus.service, dbus.mainloop.glib
from gi.repository import GLib

dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
bus = dbus.SessionBus()
PROPS = "org.freedesktop.DBus.Properties"
WATCHER = "org.kde.StatusNotifierWatcher"
LOGIN = "org.freedesktop.login1"
SESSION = "/org/freedesktop/login1/session/_31"


def say(*what):
    print(*what, flush=True)


class Tray(dbus.service.Object):
    item = None

    def __init__(self):
        self.name = dbus.service.BusName(WATCHER, bus)
        super().__init__(bus, "/StatusNotifierWatcher")
        self.StatusNotifierHostRegistered()

    @dbus.service.signal(WATCHER)
    def StatusNotifierHostRegistered(self):
        pass

    @dbus.service.signal(WATCHER, signature="s")
    def StatusNotifierItemRegistered(self, s):
        pass

    @dbus.service.method(WATCHER, in_signature="s", sender_keyword="sender")
    def RegisterStatusNotifierItem(self, s, sender=None):
        self.item = sender if s.startswith("/") else str(s)
        say("tray: an icon")
        self.StatusNotifierItemRegistered(s)
        GLib.timeout_add(200, self.look)

    @dbus.service.method(PROPS, in_signature="ss", out_signature="v")
    def Get(self, i, p):
        return {"IsStatusNotifierHostRegistered": True, "ProtocolVersion": 0,
                "RegisteredStatusNotifierItems": dbus.Array([], signature="s")}[p]

    @dbus.service.method(PROPS, in_signature="s", out_signature="a{sv}")
    def GetAll(self, i):
        return {"IsStatusNotifierHostRegistered": True, "ProtocolVersion": 0}

    @dbus.service.method("org.freedesktop.DBus.Introspectable", out_signature="s")
    def Introspect(self):  # Qt looks for the properties in here
        return """<node><interface name="org.kde.StatusNotifierWatcher">
<property name="IsStatusNotifierHostRegistered" type="b" access="read"/><property name="ProtocolVersion" type="i" access="read"/>
<property name="RegisteredStatusNotifierItems" type="as" access="read"/>
<method name="RegisterStatusNotifierItem"><arg type="s" direction="in"/></method></interface></node>"""

    def props(self):
        o = bus.get_object(self.item, "/StatusNotifierItem")
        return dbus.Interface(o, PROPS).GetAll("org.kde.StatusNotifierItem")

    def look(self):
        p = self.props()
        say("tray: sizes", [int(i[0]) for i in p["IconPixmap"]], "status", p["Status"], "tip", str(p["ToolTip"][2]))
        with open(os.path.dirname(sys.argv[1]) + "/tray.argb", "wb") as f:  # the largest, for a look
            w, h, data = max(p["IconPixmap"], key=lambda i: i[0])
            f.write(b"%d %d\n" % (w, h) + bytes(bytearray(data)))
        return False

    def entries(self):
        self.dbusmenu = dbus.Interface(bus.get_object(self.item, self.props()["Menu"]), "com.canonical.dbusmenu")
        self.dbusmenu.AboutToShow(0)

        def read(node):
            return [(int(c[0]), c[1], read(c)) for c in node[2]]
        return read(self.dbusmenu.GetLayout(0, -1, [])[1])

    def menu(self, entries=None, depth=0):
        for _, p, sub in self.entries() if entries is None else entries:
            mark = "x" if p.get("toggle-state") == 1 else " " if p.get("enabled", True) else "-"
            say("menu:", "   " * depth + mark, "----" if p.get("type") == "separator" else str(p.get("label")).replace("_", ""))
            self.menu(sub, depth + 1)

    def click(self, text):
        entries = self.entries()
        for part in text.split(" > "):
            found = [e for e in entries if str(e[1].get("label", "")).replace("_", "").startswith(part)]
            if not found:
                return say("menu: there is no", part)
            entries = found[0][2]
        self.dbusmenu.Event(found[0][0], "clicked", "", dbus.UInt32(0))


class Notices(dbus.service.Object):
    I = "org.freedesktop.Notifications"

    def __init__(self):
        self.name = dbus.service.BusName(self.I, bus)
        super().__init__(bus, "/org/freedesktop/Notifications")

    @dbus.service.method(I, in_signature="susssasa{sv}i", out_signature="u")
    def Notify(self, app, old, icon, title, text, actions, hints, ms):
        say("notice:", title, "|", text)
        return 1


class Login(dbus.service.Object):
    def __init__(self):
        self.name = dbus.service.BusName(LOGIN, bus)
        super().__init__(bus, "/org/freedesktop/login1")

    @dbus.service.signal(LOGIN + ".Manager", signature="b")
    def PrepareForSleep(self, begins):
        pass


class User(dbus.service.Object):
    @dbus.service.method(PROPS, in_signature="ss", out_signature="v")
    def Get(self, i, p):
        return dbus.Struct(("1", dbus.ObjectPath(SESSION)), signature="so")


class Session(dbus.service.Object):
    @dbus.service.signal(LOGIN + ".Session")
    def Lock(self):
        pass

    @dbus.service.signal(PROPS, signature="sa{sv}as")
    def PropertiesChanged(self, i, now, gone):
        pass


login, notices = Login(), Notices()
user, session = User(bus, "/org/freedesktop/login1/user/self"), Session(bus, SESSION)
tray = Tray() if "tray" in sys.argv[2:] else None


def command(line):
    global tray
    what, _, rest = line.partition(" ")
    say(">", line)
    try:
        if what == "tray":
            tray = tray or Tray()
        elif what == "menu":
            tray.menu()
        elif what == "click":
            tray.click(rest)
        elif what == "activate":
            dbus.Interface(bus.get_object(tray.item, "/StatusNotifierItem"), "org.kde.StatusNotifierItem").Activate(0, 0)
        elif what == "sleep":
            login.PrepareForSleep(rest == "1")
        elif what == "lock":
            session.Lock()
        elif what == "active":
            session.PropertiesChanged(LOGIN + ".Session", {"Active": rest == "1"}, [])
        else:
            say("what?")
    except Exception as e:
        say("failed:", e)
    return False


def listen():
    while True:
        with open(sys.argv[1]) as pipe:
            for line in pipe:
                GLib.idle_add(command, line.strip())


if os.path.exists(sys.argv[1]):
    os.unlink(sys.argv[1])
os.mkfifo(sys.argv[1])
threading.Thread(target=listen, daemon=True).start()
GLib.MainLoop().run()
