# A full-screen window that has GNOME's own shortcuts switched off, as a virtual machine or a remote desktop does it (GNOME asks the user once).
# Writes down what is typed. For gnome.sh.
import gi
gi.require_version('Gtk', '4.0')
from gi.repository import Gdk, GLib, Gtk


def begin(app):
    window = Gtk.ApplicationWindow(application=app, title='Inhibit')
    keys = Gtk.EventControllerKey()
    keys.connect('key-pressed', lambda _c, v, _code, _mods: print('press', Gdk.keyval_name(v), flush=True))
    keys.connect('key-released', lambda _c, v, _code, _mods: print('release', Gdk.keyval_name(v), flush=True))
    window.add_controller(keys)
    window.fullscreen()
    window.present()

    def ask():
        surface = window.get_surface()
        surface.connect('notify::shortcuts-inhibited', lambda *_: print('inhibited', surface.props.shortcuts_inhibited, flush=True))
        surface.inhibit_system_shortcuts(None)
        return False
    GLib.timeout_add(500, ask)


app = Gtk.Application(application_id='org.example.inhibit')
app.connect('activate', begin)
app.run([])
