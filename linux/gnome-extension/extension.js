// SPDX-License-Identifier: MIT
// The part of Freelight that runs inside GNOME Shell, because GNOME lets nobody else draw over a presentation, see where the pointer is or
// which windows fill a screen. What the buttons of the remote do is decided by the app, which talks to it over D-Bus (qt/desktop_gnome.cpp).
//
// It decides nothing and does nothing until the app says hello. There is one app at a time; when that leaves the bus, for whatever
// reason, everything is taken off the screen and given back. The same if anything in here fails: a mistake must not cost more than the effect.
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';
import St from 'gi://St';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';

import {compat} from './compat.js';
import {Effects, each} from './effects.js';

const NAME = 'io.github.naturian.Freelight.Shell';
const PATH = '/io/github/naturian/Freelight/Shell';
const IFACE = 'io.github.naturian.Freelight.Shell1';
const VERSION = 1;  // of what follows. GNOME runs the old code until the next login, so the app may be newer than we are
// The code that runs here, in the numbers with which CMake writes it into the app (FREELIGHT_EXTENSION): after an update they differ until the
// next login, also if VERSION is the same. Read now, for later there may be other files in this place.
const CODE = ['compat', 'effects', 'extension', 'shapes', 'slide', 'steady'].map(name => {
  try {
    const file = Gio.File.new_for_uri(import.meta.url).get_parent().get_child(`${name}.js`);
    return GLib.compute_checksum_for_bytes(GLib.ChecksumType.SHA256, file.load_bytes(null)[0]).slice(0, 8);
  } catch {
    return '';
  }
}).join('');

// What has several parts is JSON; the app and src/ know what it means. Signals go to the app alone, not to everybody on the bus.
const XML = `<node><interface name="${IFACE}">
  <method name="Hello"><arg name="state" type="s" direction="out"/></method>
  <method name="SetLook"><arg name="look" type="s" direction="in"/></method>
  <method name="SetEffect"><arg name="name" type="s" direction="in"/></method>
  <method name="SetArea"><arg name="name" type="s" direction="in"/></method>
  <method name="KeepOn"><arg name="screen" type="i" direction="in"/></method>
  <method name="HidePointer"><arg name="hide" type="b" direction="in"/></method>
  <method name="ClearInk"/>
  <method name="ShowMessage"><arg name="text" type="s" direction="in"/></method>
  <method name="ShowClock"><arg name="clock" type="s" direction="in"/></method>
  <method name="HideClock"/>
  <method name="MovePointer"><arg name="x" type="i" direction="in"/><arg name="y" type="i" direction="in"/></method>
  <method name="SetPresenter"><arg name="show" type="i" direction="in"/><arg name="screen" type="i" direction="in"/><arg name="pid" type="i" direction="in"/></method>
  <method name="IntoShow"><arg name="done" type="b" direction="out"/></method>
  <method name="GetPointer"><arg name="x" type="d" direction="out"/><arg name="y" type="d" direction="out"/></method>
  <method name="TakeEsc"><arg name="take" type="b" direction="in"/><arg name="done" type="b" direction="out"/></method>
  <method name="Bye"/>
  <signal name="Screens"><arg name="screens" type="s"/></signal>
  <signal name="Windows"><arg name="windows" type="s"/></signal>
  <signal name="Animations"><arg name="on" type="b"/></signal>
  <signal name="Ink"><arg name="there" type="b"/></signal>
  <signal name="ClockMoved"><arg name="x" type="i"/><arg name="y" type="i"/></signal>
  <signal name="Escape"/>
  <signal name="Failed"/>
  <property name="Version" type="u" access="read"/>
</interface></node>`;

const EFFECTS = ['none', 'spotlight', 'squarelight', 'magnifier', 'laser', 'draw'];
const ESC_PATIENCE = 3000;  // ms: longer than that nobody holds it by chance, or it will never be let go of

// Whoever talks to us, a wrong number must not become a picture that eats all the memory.
function checked(value, most = 20000) {
  if (typeof value === 'number' && !(Math.abs(value) <= most))
    throw new Error('a number that cannot be');
  if (value && typeof value === 'object')
    Object.entries(value).forEach(([k, v]) => checked(v, ['back', 'fore', 'rgb'].includes(k) ? 0xffffffff : most));
  return value;
}

export default class FreelightExtension extends Extension {
  enable() {
    try {
      this._start();
    } catch (e) {
      this.disable();
      throw e;
    }
  }

  _start() {
    this._failed = false;
    this._effects = new Effects({
      ink: there => this._tell('Ink', '(b)', [there]),
      clockMoved: (x, y) => this._tell('ClockMoved', '(ii)', [x, y]),
      failed: e => this._fail(e),
    });
    this._screens = this._listScreens();

    // Only its events: nothing runs while nothing changes.
    const soon = () => this._lookSoon();
    global.display.connectObject('in-fullscreen-changed', soon, 'restacked', soon, 'notify::focus-window', soon,
      'workareas-changed', () => this._show(() => this._screensChanged()), this);
    global.workspace_manager.connectObject('active-workspace-changed', soon, this);
    Main.layoutManager.connectObject('monitors-changed', () => this._show(() => this._screensChanged()), this);
    St.Settings.get().connectObject('notify::enable-animations', () =>
      this._tell('Animations', '(b)', [St.Settings.get().enable_animations]), this);
    compat.tracker().connectObject('position-invalidated', () => this._show(() => this._effects.pointerMoved()),
      'visibility-changed', () => this._show(() => this._effects.pointerShown()), this);

    const service = {Version: VERSION};
    for (const name of ['SetLook', 'SetEffect', 'SetArea', 'KeepOn', 'HidePointer', 'ClearInk', 'ShowMessage', 'ShowClock', 'HideClock', 'MovePointer',
      'GetPointer', 'SetPresenter', 'IntoShow', 'TakeEsc', 'Bye'])
      service[`${name}Async`] = (args, call) => this._answer(call, () => this[name](...args));
    service.HelloAsync = (_args, call) => this._answer(call, () => this._hello(call.get_sender()), true);
    this._service = Gio.DBusExportedObject.wrapJSObject(XML, service);
    this._service.export(Gio.DBus.session, PATH);
    this._name = Gio.bus_own_name_on_connection(Gio.DBus.session, NAME, Gio.BusNameOwnerFlags.NONE, null, null);  // the app waits for it
  }

  // Also when the screen is locked, and whenever another extension that was started before us is switched off.
  disable() {
    each(
      () => this._forgetApp(),
      () => this._effects?.destroy(),
      () => global.display.disconnectObject(this),
      () => global.workspace_manager.disconnectObject(this),
      () => Main.layoutManager.disconnectObject(this),
      () => St.Settings.get().disconnectObject(this),
      () => compat.tracker().disconnectObject(this),
      () => this._name && Gio.bus_unown_name(this._name),
      () => this._service?.unexport());
    this._effects = this._service = this._screens = null;
    this._name = 0;
  }

  // ---------------------------------------------------------------------- the app
  _hello(sender) {
    if (this._app && this._app !== sender)
      throw new Error('another program is using it');
    if (!this._app) {
      this._app = sender;
      this._watch = Gio.bus_watch_name_on_connection(Gio.DBus.session, sender, Gio.BusNameWatcherFlags.NONE, null, () => this._forgetApp());
    }
    this._bindEsc();
    this._watchWindows(this._windowsThatCount());
    this._toldWindows = JSON.stringify(this._listWindows());
    return ['(s)', [JSON.stringify({
      version: VERSION,
      code: CODE,
      failed: this._failed,
      animations: St.Settings.get().enable_animations,
      screens: this._screens,
      windows: JSON.parse(this._toldWindows),
    })]];
  }

  // It has gone, and may have crashed in the middle of an effect.
  _forgetApp() {
    each(
      () => this._watch && Gio.bus_unwatch_name(this._watch),
      () => this._soon && GLib.Source.remove(this._soon),
      () => this._watchWindows([]),
      () => this._stopEsc(),
      () => this._escBound && compat.unbindEsc(),
      () => this._effects?.clear());
    this._watch = this._soon = 0;
    this._escBound = false;
    this._app = null;
  }

  _tell(name, type = null, values = []) {
    if (this._app)
      Gio.DBus.session.emit_signal(this._app, PATH, IFACE, name, type && new GLib.Variant(type, values));
  }

  _answer(call, act, anybody = false) {
    try {
      if (!anybody && call.get_sender() !== this._app)
        throw new Error('say hello first');
      const [type, values] = act() ?? [];
      call.return_value(type ? new GLib.Variant(type, values) : null);
    } catch (e) {
      call.return_dbus_error(`${IFACE}.Error`, `${e.message}`);
    }
  }

  // Something in here does not work, perhaps because this GNOME is too new. Then nothing is shown any more, and the app says so.
  _fail(e) {
    logError(e, 'Freelight');
    this._failed = true;
    each(() => this._effects.clear(), () => this._stopEsc(), () => this._tell('Failed'));
  }

  // Whatever the app or GNOME calls.
  _show(act) {
    if (this._failed)
      return;
    try {
      act();
    } catch (e) {
      this._fail(e);
    }
  }

  SetLook(look) {
    const all = checked(JSON.parse(look));
    this._show(() => this._effects.setLook(all, this._screens));
  }

  SetEffect(name) {
    if (!EFFECTS.includes(name))
      throw new Error('no such effect');
    this._show(() => this._effects.setEffect(name));
  }

  SetArea(name) {
    if (!['none', 'drag', 'stay'].includes(name))
      throw new Error('no such area');
    this._show(() => this._effects.setArea(name));
  }

  // The number of the screen that the pointer is not to leave. -1: it may go everywhere.
  KeepOn(screen) {
    this._show(() => this._effects.keepOn(screen));
  }

  HidePointer(hide) {
    this._show(() => this._effects.hidePointer(hide));
  }

  ClearInk() {
    this._show(() => this._effects.clearInk());
  }

  ShowMessage(text) {
    this._show(() => this._effects.message(text.slice(0, 1000)));
  }

  ShowClock(clock) {
    const all = checked(JSON.parse(clock));
    this._show(() => this._effects.showClock({...all, text: `${all.text}`.slice(0, 20)}));
  }

  HideClock() {
    this._show(() => this._effects.hideClock());
  }

  MovePointer(x, y) {
    compat.seat().warp_pointer(x, y);
  }

  GetPointer() {
    const [{x, y}] = compat.tracker().get_pointer();
    return ['(dd)', [x, y]];
  }

  // Both are numbers of screens. show: -1 if there is no presenter view.
  SetPresenter(show, screen, pid) {
    this._show(() => this._effects.setPresenter(show < 0 || pid <= 0 ? null : {show, screen, pid}));
  }

  IntoShow() {
    let done = false;
    this._show(() => (done = this._effects.intoShow()));
    return ['(b)', [done]];
  }

  Bye() {
    this._forgetApp();
  }

  // ---------------------------------------------------------------------- Esc
  // Taken from the show, so that the first one ends the effect and not the talk. Ours as long as the app is there, but only while _esc is set
  // GNOME stops at it; else it goes on to the program as if we were not here. False: another program has it already.
  TakeEsc(take) {
    this._escUnwanted = !take;
    if (take)
      this._setEsc(!this._failed && this._bindEsc());
    else if (!this._escHeld)  // while it is held the show would get it after all, or hear it being let go of
      this._setEsc(false);
    return ['(b)', [!take || this._esc]];
  }

  _bindEsc() {
    this._escBound ||= compat.bindEsc(() => this._show(() => this._escPressed()), () => this._show(() => this._escReleased()));
    return this._escBound;
  }

  _setEsc(on) {
    this._esc = on;
    compat.allowEsc(on);
  }

  _stopEsc() {
    this._letGoOfEsc();
    this._setEsc(false);
  }

  _escPressed() {
    if (!this._esc)
      return;
    this._letGoOfEsc();
    this._escHeld = compat.untilRelease(() => this._escReleased());
    this._escTimer = GLib.timeout_add(GLib.PRIORITY_DEFAULT, ESC_PATIENCE, () => {
      this._escTimer = 0;
      this._escReleased();
      return GLib.SOURCE_REMOVE;
    });
    this._tell('Escape');
  }

  _letGoOfEsc() {
    const held = this._escHeld, timer = this._escTimer;
    this._escHeld = null;
    this._escTimer = 0;
    if (timer)
      GLib.Source.remove(timer);
    held?.();
  }

  _escReleased() {
    this._letGoOfEsc();
    if (this._escUnwanted)
      this._setEsc(false);
  }

  // ---------------------------------------------------------------------- what is on the screens
  // All in the units of the stage. scale: pixels per unit of the settings. perUnit: pixels per unit of the stage; the two differ where
  // GNOME draws everything twice as large by itself ("scale-monitor-framebuffer" is off).
  _listScreens() {
    const whole = St.ThemeContext.get_for_stage(global.stage).scale_factor > 1;
    return Main.layoutManager.monitors.map((m, i) => {
      const scale = global.display.get_monitor_scale(i), area = Main.layoutManager.getWorkAreaForMonitor(i);
      return {
        x: m.x, y: m.y, w: m.width, h: m.height, scale, perUnit: whole ? 1 : scale,
        main: i === Main.layoutManager.primaryIndex, area: [area.x, area.y, area.width, area.height],
      };
    });
  }

  _screensChanged() {
    const screens = this._listScreens();
    if (JSON.stringify(screens) === JSON.stringify(this._screens))
      return;
    this._screens = screens;
    this._effects.forgetScreens();
    this._tell('Screens', '(s)', [JSON.stringify(screens)]);
    this._lookSoon();
  }

  // From front to back, but only what the app needs to find the show: full-screen windows, and the one with the keyboard. The title
  // of that tells Google Slides from other pages.
  _listWindows() {
    return this._windowsThatCount().map(w => {
      const r = w.get_frame_rect(), focused = w.has_focus();
      return {
        app: w.get_wm_class() ?? w.get_sandboxed_app_id() ?? '', title: focused ? w.get_title() ?? '' : '',
        x: r.x, y: r.y, w: r.width, h: r.height, pid: w.get_pid(), focused, fullscreen: w.is_fullscreen(),
      };
    });
  }

  _windowsThatCount() {
    const {NORMAL, DIALOG, MODAL_DIALOG, UTILITY} = Meta.WindowType;
    const workspace = global.workspace_manager.get_active_workspace();
    return global.get_window_actors().reverse().map(actor => actor.meta_window).filter(w =>
      w && !w.minimized && w.located_on_workspace(workspace) && [NORMAL, DIALOG, MODAL_DIALOG, UTILITY].includes(w.get_window_type()) &&
      (w.has_focus() || w.is_fullscreen()));
  }

  // A moment later: several events come at once, and windows are not where they belong yet.
  _lookSoon() {
    if (!this._app || this._soon)
      return;
    this._soon = GLib.idle_add(GLib.PRIORITY_DEFAULT, () => {
      this._soon = 0;
      this._show(() => {
        this._effects.windowsChanged();
        this._watchWindows(this._windowsThatCount());
        const windows = JSON.stringify(this._listWindows());
        if (windows !== this._toldWindows)
          this._tell('Windows', '(s)', [this._toldWindows = windows]);
      });
      return GLib.SOURCE_REMOVE;
    });
  }

  // These may get another title, or another place after the screens have changed.
  _watchWindows(windows) {
    for (const w of this._watched ?? []) {
      if (!windows.includes(w))
        w.disconnectObject(this);
    }
    for (const w of windows) {
      if (!this._watched?.includes(w)) {
        const soon = () => this._lookSoon();
        w.connectObject('notify::title', soon, 'position-changed', soon, 'size-changed', soon,
          'unmanaged', () => this._watchWindows(this._watched.filter(other => other !== w)), this);  // or GNOME would keep it for good
      }
    }
    this._watched = windows;
  }
}
