// SPDX-License-Identifier: MIT
// Only for the tests in a GNOME Shell of their own: plays the user (mouse and keyboard), takes pictures, and runs any code it is sent.
// Never install it anywhere else.
import Clutter from 'gi://Clutter';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';
import Shell from 'gi://Shell';
import St from 'gi://St';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';

const XML = '<node><interface name="test.Helper"><method name="Do"><arg type="s" direction="in"/><arg type="s" direction="out"/></method></interface></node>';

export default class {
  enable() {
    const context = global.stage.get_context?.();  // from GNOME 47 on; the other way ends with 50
    const seat = (context ? context.get_backend() : Clutter.get_default_backend()).get_default_seat();
    const mouse = seat.create_virtual_device(Clutter.InputDeviceType.POINTER_DEVICE);
    const keys = seat.create_virtual_device(Clutter.InputDeviceType.KEYBOARD_DEVICE);
    const now = () => GLib.get_monotonic_time();
    const wait = ms => new Promise(done => GLib.timeout_add(GLib.PRIORITY_DEFAULT, ms, () => (done(), false)));
    const layer = () => global.stage.get_children().find(a => a.name === 'freelight');
    const tracker = global.backend.get_cursor_tracker?.() ?? Meta.CursorTracker.get_for_display(global.display);
    const t = {
      wait, layer, tracker, seat,
      move: (x, y) => mouse.notify_absolute_motion(now(), x, y),
      by: (x, y) => mouse.notify_relative_motion(now(), x, y),
      button: down => mouse.notify_button(now(), Clutter.BUTTON_PRIMARY, down ? 1 : 0),
      click: async () => { t.button(true); await wait(40); t.button(false); await wait(40); },
      // As the kernel numbers them, for gnome_bridge.py.
      press: (code, down) => mouse.notify_button(now(), code === 0x110 ? Clutter.BUTTON_PRIMARY : code === 0x111 ? Clutter.BUTTON_SECONDARY : Clutter.BUTTON_MIDDLE, down ? 1 : 0),
      type: (code, down) => keys.notify_key(now(), code, down ? 1 : 0),
      scroll: up => mouse.notify_discrete_scroll(now(), up ? Clutter.ScrollDirection.UP : Clutter.ScrollDirection.DOWN, Clutter.ScrollSource.WHEEL),
      down: v => keys.notify_keyval(now(), v, 1),
      up: v => keys.notify_keyval(now(), v, 0),
      key: async v => { t.down(v); await wait(40); t.up(v); await wait(60); },
      shot: async (path, cursor = true) => {
        const out = Gio.File.new_for_path(path).replace(null, false, 0, null), s = new Shell.Screenshot();
        await new Promise(done => s.screenshot(cursor, out, (_o, r) => { s.screenshot_finish(r); done(); }));
        out.close(null);
      },
      windows: () => global.get_window_actors().map(a => a.meta_window).map(w => [w.get_wm_class(), w.get_title(), w.is_fullscreen(), w.has_focus()]),
      // What is tried: null while it is switched off.
      ours: () => (Main.extensionManager.lookup('freelight@naturian.github.io')?.state === 1 ? Main.extensionManager.lookup('freelight@naturian.github.io').stateObj : null),
      // What was taken and has to be given back once each: more than 0 while something is taken.
      taken: {past: 0, focus: 0},
      load: path => import(`file://${path}`),  // a module
      Main, Meta, Clutter, Shell, St, Gio, GLib, global,
    };
    // Everything Freelight takes goes through compat.js, so it is counted there.
    const count = (object, name, key, more) => {
      const real = object[name];
      object[name] = (...args) => (t.taken[key] += more(...args), real.apply(object, args));
    };
    const at = [GLib.get_user_data_dir(), '/usr/share'].map(d => `${d}/gnome-shell/extensions/freelight@naturian.github.io/compat.js`)
      .find(f => GLib.file_test(f, GLib.FileTest.EXISTS));  // our own copy, or that of the package
    at && import(`file://${at}`).then(({compat}) => {
      count(compat, 'letPast', 'past', yes => (yes ? -1 : 1));
      count(compat, 'hidePointer', 'focus', (_t, hide) => (hide ? 1 : -1));
    }).catch(() => {});
    const Async = Object.getPrototypeOf(async function () {}).constructor;
    this._service = Gio.DBusExportedObject.wrapJSObject(XML, {
      DoAsync: async ([code], call) => {
        let r;
        try {
          r = await new Async('t', `with (t) { ${code} }`)(t);
        } catch (e) {
          r = `ERROR ${e} ${e.stack}`;
        }
        call.return_value(new GLib.Variant('(s)', [typeof r === 'string' ? r : JSON.stringify(r) ?? '']));
      },
    });
    this._service.export(Gio.DBus.session, '/test');
  }

  disable() {
    this._service.unexport();
  }
}
