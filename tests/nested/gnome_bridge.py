# SPDX-License-Identifier: MIT
# A GNOME Shell without a screen does not read the mice and keyboards of the kernel. This brings what made-up ones do (/dev/uinput: a
# played remote, and what Freelight sends) into it, through gnome_helper. Never on the desktop you sit at.
#   gnome_bridge.py /dev/input/eventN...
import json, os, selectors, struct, sys
import dbus

EVENT = struct.Struct("llHHi")
SYN, KEY, REL = 0, 1, 2
bus = dbus.SessionBus()
helper = dbus.Interface(bus.get_object("org.gnome.Shell", "/test", introspect=False), "test.Helper")
wait = selectors.DefaultSelector()
for node in sys.argv[1:]:
    wait.register(os.open(node, os.O_RDONLY | os.O_NONBLOCK), selectors.EVENT_READ, [0, 0])
print("bridge: open", flush=True)


def do(code):
    helper.Do(code, ignore_reply=True)
    bus.flush()


while wait.get_map():
    for key, _ in wait.select():
        moved = key.data
        try:
            data = os.read(key.fd, EVENT.size * 64)
        except OSError:  # it was taken away
            wait.unregister(key.fd)
            continue
        for _, _, kind, code, value in EVENT.iter_unpack(data):
            if kind == REL and code < 2:
                moved[code] += value
            elif kind == REL and code == 8:
                do(f"scroll({json.dumps(value > 0)})")
            elif kind == KEY and value < 2:
                do(f"{'press' if code >= 0x110 else 'type'}({code}, {json.dumps(value == 1)})")
            elif kind == SYN and any(moved):
                do(f"by({moved[0]}, {moved[1]})")
                moved[:] = [0, 0]
