// SPDX-License-Identifier: MIT
// Prototype. The part of Freelight that runs inside GNOME Shell: it draws, follows the pointer and says what is on
// the screens. What the buttons do is decided by the app, which talks to it over D-Bus.
import Clutter from 'gi://Clutter';
import Cogl from 'gi://Cogl';  // 48: its ShaderType
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import GObject from 'gi://GObject';
import Meta from 'gi://Meta';
import Shell from 'gi://Shell';
import St from 'gi://St';
import Cairo from 'cairo';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';

const IFACE = `<node><interface name="io.github.naturian.Freelight.Shell1">
  <method name="SetLook"><arg type="a{sv}" direction="in"/></method>
  <method name="SetEffect"><arg type="s" direction="in"/></method>
  <method name="SetText"><arg type="s" direction="in"/><arg type="i" direction="in"/></method>
  <method name="ClearInk"/>
  <method name="Recenter"/>
  <method name="GetState"><arg type="s" direction="out"/></method>
  <method name="GetStats"><arg type="s" direction="out"/></method>
  <signal name="StateChanged"><arg type="s"/></signal>
  <signal name="Escape"/>
  <signal name="Clicked"/>
  <property name="Version" type="u" access="read"/>
</interface></node>`;

// What differs between the versions of GNOME, all in one place.
const compat = {
  tracker: () => global.backend.get_cursor_tracker?.() ?? Meta.CursorTracker.get_for_display(global.display),
  unredirect(on) {
    if (global.compositor.disable_unredirect)  // 48
      on ? global.compositor.enable_unredirect() : global.compositor.disable_unredirect();
    else
      on ? Meta.enable_unredirect_for_display(global.display) : Meta.disable_unredirect_for_display(global.display);
  },
  hidePointer(t, hide) {
    if (t.inhibit_cursor_visibility)  // 49
      hide ? t.inhibit_cursor_visibility() : t.uninhibit_cursor_visibility();
    else
      t.set_pointer_visible(!hide);
  },
  seat: () => (global.stage.context?.get_backend?.() ?? Clutter.get_default_backend()).get_default_seat(),
};

const smooth = t => t * t * (3 - 2 * t);

// The dimmed screen: four plain rectangles around a tile with the soft hole. The tile is drawn once.
const Dim = GObject.registerClass(class FreelightDim extends Clutter.Actor {
  _init(look) {
    super._init({reactive: false});
    this._a = look.dimPercent / 100;
    this._r = look.spotRadius;
    this._soft = look.spotRadius * look.softness / 100 * 0.45;
    this._sides = [0, 1, 2, 3].map(() => {
      const s = new St.Widget({style: `background-color: rgba(0,0,0,${this._a});`});
      this.add_child(s);
      return s;
    });
    this._size = 2 * this._r + 4;
    this._tile = new St.DrawingArea({width: this._size, height: this._size});
    this._tile.connect('repaint', a => {
      const cr = a.get_context();
      const [w, h] = a.get_surface_size();
      const c = this._size / 2;
      const g = new Cairo.RadialGradient(c, c, this._r - this._soft, c, c, this._r);
      for (let i = 0; i <= 12; i++) g.addColorStopRGBA(i / 12, 0, 0, 0, this._a * smooth(i / 12));
      cr.setSource(g);
      cr.rectangle(0, 0, w, h);
      cr.fill();
      cr.$dispose();
    });
    this.add_child(this._tile);
  }
  place(x, y) {
    const W = global.stage.width, H = global.stage.height, s = this._size;
    const l = Math.round(x - s / 2), t = Math.round(y - s / 2);
    const box = (a, x0, y0, x1, y1) => {
      a.visible = x1 > x0 && y1 > y0;
      if (a.visible) { a.set_position(x0, y0); a.set_size(x1 - x0, y1 - y0); }
    };
    this._tile.set_position(l, t);
    const ct = Math.max(0, t), cb = Math.min(H, t + s);
    box(this._sides[0], 0, 0, W, ct);
    box(this._sides[1], 0, cb, W, H);
    box(this._sides[2], 0, ct, l, cb);
    box(this._sides[3], l + s, ct, W, cb);
  }
});

// The magnifier: a live copy of everything the shell shows (GNOME's own magnifier does it like that). Our effects are
// not in it, because they are beside uiGroup and not in it.
const Lens = GObject.registerClass(class FreelightLens extends Clutter.Actor {
  _init(look) {
    super._init({reactive: false});
    this._r = look.lensRadius;
    this._z = look.zoomTenths / 10;
    this.set_size(2 * this._r, 2 * this._r);
    this.clip_to_allocation = true;
    this._clone = new Clutter.Clone({source: Main.uiGroup});
    this._clone.set_pivot_point(0, 0);
    this._clone.set_scale(this._z, this._z);
    this.add_child(this._clone);
    // Round, with a thin ring.
    try {
      const fx = new Clutter.ShaderEffect({shader_type: (Clutter.ShaderType ?? Cogl.ShaderType).FRAGMENT_SHADER});
      fx.set_shader_source(`uniform sampler2D tex;
        void main() {
          vec2 uv = cogl_tex_coord_in[0].xy;
          float d = length(uv - vec2(0.5)) * 2.0;
          float px = 1.5 / ${this._r.toFixed(1)};
          vec4 c = texture2D(tex, uv);
          c = mix(c, vec4(1.0), smoothstep(1.0 - 4.0 * px, 1.0 - 3.0 * px, d) * 0.9);
          cogl_color_out = c * (1.0 - smoothstep(1.0 - px, 1.0, d));
        }`);
      const v = new GObject.Value();
      v.init(GObject.TYPE_INT);
      v.set_int(0);
      fx.set_uniform_value('tex', v);
      this.add_effect(fx);
    } catch (e) {
      logError(e, 'Freelight: the magnifier stays square');
    }
  }
  place(x, y) {
    this.set_position(Math.round(x - this._r), Math.round(y - this._r));
    this._clone.set_position(this._r - x * this._z, this._r - y * this._z);
  }
});

const Dot = GObject.registerClass(class FreelightDot extends St.DrawingArea {
  _init(look) {
    super._init({width: look.laserSize * 4, height: look.laserSize * 4, reactive: false});
    this._s = look.laserSize;
  }
  vfunc_repaint() {
    const cr = this.get_context(), c = this._s * 2;
    const g = new Cairo.RadialGradient(c, c, 0, c, c, this._s * 1.6);
    g.addColorStopRGBA(0, 1, 0.8, 0.8, 1); g.addColorStopRGBA(0.25, 1, 0.18, 0.18, 1);
    g.addColorStopRGBA(0.35, 1, 0.18, 0.18, 0.45); g.addColorStopRGBA(1, 1, 0.18, 0.18, 0);
    cr.setSource(g); cr.paint(); cr.$dispose();
  }
  place(x, y) { this.set_position(Math.round(x - this._s * 2), Math.round(y - this._s * 2)); }
});

// The pen: finished pieces keep their own small texture, only the last piece is drawn again.
const Ink = GObject.registerClass(class FreelightInk extends Clutter.Actor {
  _init(look) { super._init({reactive: false}); this._w = look.penWidth; this._pts = []; this._area = null; }
  place(x, y) {
    if (!this._area || this._pts.length > 40) {
      const last = this._pts.at(-1);
      this._pts = last ? [last] : [];
      this._area = new St.DrawingArea({reactive: false});
      const pts = this._pts, w = this._w;
      this._area.connect('repaint', a => {
        const cr = a.get_context();
        cr.translate(-a.x, -a.y);
        cr.setSourceRGBA(1, 0.23, 0.19, 1); cr.setLineWidth(w);
        cr.setLineCap(Cairo.LineCap.ROUND); cr.setLineJoin(Cairo.LineJoin.ROUND);
        pts.forEach(([px, py], i) => i ? cr.lineTo(px, py) : cr.moveTo(px, py));
        cr.stroke(); cr.$dispose();
      });
      this.add_child(this._area);
    }
    this._pts.push([x, y]);
    const xs = this._pts.map(p => p[0]), ys = this._pts.map(p => p[1]), m = this._w;
    const l = Math.floor(Math.min(...xs) - m), t = Math.floor(Math.min(...ys) - m);
    this._area.set_position(l, t);
    this._area.set_size(Math.ceil(Math.max(...xs) + m) - l, Math.ceil(Math.max(...ys) + m) - t);
    this._area.queue_repaint();
  }
});

export default class FreelightExtension extends Extension {
  enable() {
    this._look = {spotRadius: 190, dimPercent: 72, softness: 30, zoomTenths: 25, lensRadius: 170, laserSize: 14, penWidth: 6};
    this._tracker = compat.tracker();
    this._effect = '';
    this._stats = {moves: 0, updates: 0, frames: 0};
    // Beside uiGroup and above it: over full-screen windows, the top bar and dialogs.
    this._layer = new Clutter.Actor({name: 'freelight', reactive: false});
    global.stage.add_child(this._layer);
    this._dbus = Gio.DBusExportedObject.wrapJSObject(IFACE, this);
    this._dbus.export(Gio.DBus.session, '/io/github/naturian/Freelight/Shell');
    this._name = Gio.bus_own_name_on_connection(Gio.DBus.session, 'io.github.naturian.Freelight.Shell',
      Gio.BusNameOwnerFlags.NONE, null, null);
    // Which windows there are: only events, nothing runs while nothing changes.
    global.display.connectObject('in-fullscreen-changed', () => this._look4windows(),
      'notify::focus-window', () => this._look4windows(), 'restacked', () => this._look4windows(), this);
    this._look4windows();
  }

  disable() {
    this._setEffect('');
    this._drop();
    if (this._later) global.compositor.get_laters().remove(this._later);
    this._later = 0;
    global.display.disconnectObject(this);
    Gio.bus_unown_name(this._name);
    this._dbus.unexport();
    this._layer.destroy();
    this._layer = this._dbus = this._tracker = null;
  }

  get Version() { return 1; }

  SetLook(v) {
    for (const k in v) this._look[k] = v[k].deepUnpack();
  }
  SetEffectAsync([name], inv) {
    this._watch(inv.get_sender());
    this._setEffect(name);
    inv.return_value(null);
  }
  SetText(text, monitor) {
    this._label?.destroy();
    this._label = null;
    const m = Main.layoutManager.monitors[monitor];
    if (!text || !m) return;
    this._label = new St.Label({text, style:
      'background-color: rgba(20,20,20,.85); color: white; font-size: 22px; padding: 10px 22px; border-radius: 22px;'});
    this._layer.add_child(this._label);
    this._label.set_position(m.x + Math.round((m.width - this._label.width) / 2), m.y + m.height - 110);
  }
  ClearInk() { this._ink?.destroy(); this._ink = null; }
  Recenter() {
    const m = Main.layoutManager.monitors[Math.max(0, this._state.filled.findIndex(f => f?.focused))];
    compat.seat().warp_pointer(m.x + m.width / 2, m.y + m.height / 2);
  }
  GetState() { return JSON.stringify(this._state); }
  GetStats() { return JSON.stringify({...this._stats, children: this._layer.get_n_children(), effect: this._effect}); }

  // The app has gone: nothing may be left on the screen.
  _watch(sender) {
    if (this._sender === sender) return;
    if (this._watchId) Gio.bus_unwatch_name(this._watchId);
    this._sender = sender;
    this._watchId = Gio.bus_watch_name_on_connection(Gio.DBus.session, sender, Gio.BusNameWatcherFlags.NONE, null,
      () => { this._setEffect(''); this._drop(); });
  }
  _drop() {
    if (this._watchId) Gio.bus_unwatch_name(this._watchId);
    this._watchId = 0; this._sender = null;
    this.ClearInk();
    this._label?.destroy(); this._label = null;
  }

  _setEffect(name) {
    if (name === this._effect) return;
    const was = this._effect;
    this._effect = name;
    this._shape?.destroy();
    this._shape = null;
    if (name && !was) {
      compat.unredirect(false);
      this._hide(true);
      this._tracker.connectObject('position-invalidated', () => { this._stats.moves++; this._soon(); },
        'visibility-changed', () => { if (this._hidden && this._tracker.get_pointer_visible()) this._again(); }, this);
      this._grabEsc(true);
    } else if (!name && was) {
      this._tracker.disconnectObject(this);
      this._grabEsc(false);
      this._hide(false);
      compat.unredirect(true);
    }
    if (name === 'spot') this._shape = new Dim(this._look);
    if (name === 'lens') this._shape = new Lens(this._look);
    if (name === 'dot') this._shape = new Dot(this._look);
    if (name === 'pen') this._shape = this._ink ??= new Ink(this._look);
    if (this._shape) {
      if (!this._shape.get_parent()) this._layer.add_child(this._shape);
      this._place();
    }
    if (name === 'pen') this._shape = {place: (x, y) => this._ink?.place(x, y), destroy() {}};
  }
  _hide(h) {
    if (this._hidden === h) return;
    this._hidden = h;
    const seat = compat.seat();
    h ? seat.inhibit_unfocus() : seat.uninhibit_unfocus();
    compat.hidePointer(this._tracker, h);
  }
  _again() { if (!this._tracker.inhibit_cursor_visibility) this._tracker.set_pointer_visible(false); }

  // However often the mouse reports: once for each picture, right before it is drawn.
  _soon() {
    if (this._later) return;
    this._later = global.compositor.get_laters().add(Meta.LaterType.BEFORE_REDRAW, () => {
      this._later = 0;
      this._place();
      return GLib.SOURCE_REMOVE;
    });
  }
  _place() {
    const [x, y] = global.get_pointer();
    this._stats.updates++;
    this._shape?.place(x, y);
  }

  // Esc, only while an effect is on. It is taken from the show; the app decides whether it gets it again.
  _grabEsc(on) {
    if (on) {
      this._esc = global.display.grab_accelerator('Escape', Meta.KeyBindingFlags.IGNORE_AUTOREPEAT);
      if (!this._esc) return;
      Main.wm.allowKeybinding(Meta.external_binding_name_for_action(this._esc), Shell.ActionMode.ALL);
      global.display.connectObject('accelerator-activated', (d, action) => {
        if (action === this._esc) this._dbus.emit_signal('Escape', null);
      }, this._escOwner = {});
    } else if (this._esc) {
      global.display.disconnectObject(this._escOwner);
      global.display.ungrab_accelerator(this._esc);
      this._esc = 0;
    }
  }

  // For each screen the uppermost window, if it fills it.
  _look4windows() {
    const n = global.display.get_n_monitors(), filled = new Array(n).fill(null), seen = new Set();
    const ws = global.workspace_manager.get_active_workspace();
    for (const a of global.get_window_actors().reverse()) {
      const w = a.meta_window, i = w.get_monitor();
      if (seen.has(i) || w.minimized || !w.located_on_workspace(ws) || i < 0) continue;
      if (![Meta.WindowType.NORMAL, Meta.WindowType.DIALOG, Meta.WindowType.MODAL_DIALOG].includes(w.get_window_type())
          && !w.is_fullscreen()) continue;
      seen.add(i);
      if (w.is_fullscreen())
        filled[i] = {class: w.get_wm_class(), app: w.get_gtk_application_id() ?? w.get_sandboxed_app_id(), title: w.get_title(),
          pid: w.get_pid(), focused: w.has_focus(), x11: w.get_client_type() === Meta.WindowClientType.X11};
    }
    const s = {filled, focus: global.display.focus_window?.get_wm_class() ?? null};
    const t = JSON.stringify(s);
    if (t === this._told) return;
    this._told = t;
    this._state = s;
    this._dbus.emit_signal('StateChanged', new GLib.Variant('(s)', [t]));
  }
}
