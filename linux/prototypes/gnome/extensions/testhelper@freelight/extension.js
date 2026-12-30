// SPDX-License-Identifier: MIT
// Test only: input as if from devices, pictures of the stage, numbers.
import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';
import Shell from 'gi://Shell';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
const I = `<node><interface name="test.H"><method name="Do"><arg type="s" direction="in"/><arg type="s" direction="out"/></method></interface></node>`;
export default class {
  enable() {
    const seat = Clutter.get_default_backend().get_default_seat();
    const mouse = seat.create_virtual_device(Clutter.InputDeviceType.POINTER_DEVICE);
    const kbd = seat.create_virtual_device(Clutter.InputDeviceType.KEYBOARD_DEVICE);
    const now = () => GLib.get_monotonic_time();
    const wait = ms => new Promise(r => GLib.timeout_add(GLib.PRIORITY_DEFAULT, ms, () => { r(); return false; }));
    this.seen = [];
    this.api = {
      move: (x, y) => mouse.notify_absolute_motion(now(), x, y),
      rel: (x, y) => mouse.notify_relative_motion(now(), x, y),
      button: d => mouse.notify_button(now(), 1, d ? 1 : 0),
      click: async () => { mouse.notify_button(now(), 1, 1); await wait(40); mouse.notify_button(now(), 1, 0); },
      key: async v => { kbd.notify_keyval(now(), v, 1); await wait(40); kbd.notify_keyval(now(), v, 0); },
      shot: async (p, cursor = true) => {
        const f = Gio.File.new_for_path(p), s = f.replace(null, false, 0, null), g = new Shell.Screenshot();
        await new Promise(r => g.screenshot(cursor, s, (o, res) => { g.screenshot_finish(res); r(); }));
        s.close(null);
      },
      wins: () => global.get_window_actors().map(a => { const w = a.meta_window, r = w.get_frame_rect();
        return [w.get_wm_class(), w.get_title(), w.get_client_type() ? 'x11' : 'wl', w.is_override_redirect(), w.is_fullscreen(),
          w.has_focus(), w.get_layer(), r.x, r.y, r.width, r.height, a.get_parent() === global.window_group ? 'window_group' : a.get_parent()?.name ?? 'top?']; }),
      wait, seen: this.seen, Main, Meta, Clutter, Shell, Gio, GLib, global,
    };
    const AF = Object.getPrototypeOf(async function () {}).constructor;
    this.DoAsync = async ([js], inv) => {
      let r;
      try { r = await new AF('t', `with (t) { ${js} }`)(this.api); } catch (e) { r = `ERROR ${e} ${e.stack}`; }
      inv.return_value(new GLib.Variant('(s)', [typeof r === 'string' ? r : JSON.stringify(r) ?? '']));
    };
    this.d = Gio.DBusExportedObject.wrapJSObject(I, this);
    this.d.export(Gio.DBus.session, '/test');
  }
  disable() { this.d.unexport(); }
}
