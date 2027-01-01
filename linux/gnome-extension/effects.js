// SPDX-License-Identifier: MIT
// Everything Freelight shows: which part is visible how much, where, and when all is over. The same rules as src/fades.h and qt/canvas.cpp.
// It is beside Main.uiGroup and above it, so over full-screen windows, the top bar and dialogs, and not in what the magnifier shows.
// It takes no clicks (but the clock does), and nothing runs while nothing changes.
import Clutter from 'gi://Clutter';
import GLib from 'gi://GLib';
import Meta from 'gi://Meta';
import Pango from 'gi://Pango';
import St from 'gi://St';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';

import {compat} from './compat.js';
import * as shapes from './shapes.js';
import {findSlide} from './slide.js';
import {Hand} from './steady.js';

const {Picture, smooth} = shapes;

const TILE = 256;  // ink: pixels
const FOUND = 8000, AGAIN = 1500;  // ms, until the slide in the presenter view is looked for once more
const LINES = 300;  // ... pieces in one tile, before another one is laid over it
const TILES = 1500;  // ... of them in all. The oldest go first

// One after the other, even if one of them fails: for whatever takes something back.
export function each(...steps) {
  for (const step of steps) {
    try {
      step();
    } catch (e) {
      logError(e, 'Freelight');
    }
  }
}

const rgba = argb => `rgba(${(argb >> 16) & 255}, ${(argb >> 8) & 255}, ${argb & 255}, ${(argb >>> 24) / 255})`;
const opacity = a => Math.round(smooth(a) * 255);

// One screen. Positions in here are in its pixels, from its upper left corner; an actor is moved there by its translation.
class Place {
  constructor(parent, {x, y, w, h, perUnit}, shape) {
    Object.assign(this, {x, y, w, h, perUnit, shape});
    this.across = Math.ceil(w * perUnit / TILE);
    this.down = Math.ceil(h * perUnit / TILE);
    this.actor = new Clutter.Actor({x, y, width: w, height: h, clip_to_allocation: true});
    // The ink fades as one, also where two tiles lie on each other.
    this.ink = new Clutter.Actor({width: w, height: h, offscreen_redirect: Clutter.OffscreenRedirect.AUTOMATIC_FOR_OPACITY});
    this.above = new Clutter.Actor({width: w, height: h});
    this.below = new Clutter.Actor({width: w, height: h});
    this.signs = new Clutter.Actor();  // message and clock
    for (const a of [this.below, this.ink, this.above, this.signs])
      this.actor.add_child(a);
    parent.add_child(this.actor);
    this.dim = 0;
    this.tiles = new Map();
  }

  pixel(x, y) {
    return this.within({x, y}).map(v => Math.floor(v + 0.5));
  }

  within({x, y}) {  // not on a whole pixel: for the ink
    return [(x - this.x) * this.perUnit, (y - this.y) * this.perUnit];
  }

  move(actor, x, y) {
    actor.set_translation(x / this.perUnit, y / this.perUnit, 0);
  }
}

// The dimmed screen: a picture with the hole, and four plain pieces around it that reach beyond the screen, wherever the hole is. So all of it
// only has to be moved.
class Dim {
  constructor(place, rect, alpha) {
    const shape = rect ? place.shape.square : place.shape.spot;
    this.rect = rect;
    this._place = place;
    this.actor = new Clutter.Actor();
    const hole = new Picture(2 * shape[0] + 4, 2 * shape[1] + 4, place.perUnit, (cr, w, h) =>
      shapes.hole(cr, w, h, Math.floor(w / 2), Math.floor(h / 2), shape, alpha / 255));
    this._middle = [Math.floor(hole.w / 2), Math.floor(hole.h / 2)];
    const [w, h] = [hole.width, hole.height], [W, H] = [place.w + 1, place.h + 1];
    for (const [x, y, width, height] of [[-W, -H, 2 * W + w, H], [-W, h, 2 * W + w, H], [-W, 0, W, h], [w, 0, W, h]])
      this.actor.add_child(new St.Widget({x, y, width, height, style: `background-color: ${rgba(alpha * 2 ** 24)};`}));
    this.actor.add_child(hole);
    place.below.add_child(this.actor);
  }

  move(x, y) {
    this._place.move(this.actor, x - this._middle[0], y - this._middle[1]);
  }
}

// The same with an area of any size. Its corners and edges are pictures of their own, of which only as much is shown as is needed: so it
// can be drawn without a new picture for every frame. The arithmetic of HoleForArea and SmallHole in src/look.h.
class DrawnDim {
  constructor(place, alpha) {
    this.rect = 'area';
    this._place = place;
    this._alpha = alpha;
    this.actor = new Clutter.Actor();
    this._plain = [0, 1, 2, 3].map(() => new St.Widget({style: `background-color: ${rgba(alpha * 2 ** 24)};`}));
    this._plain.forEach(a => this.actor.add_child(a));
    this._edges = [];
    place.below.add_child(this.actor);
  }

  // From one corner to the other, in pixels of the screen.
  draw([x0, y0], [x1, y1]) {
    const place = this._place, [least, corner, feather] = place.shape.area;
    const [W, H] = [Math.round(place.w * place.perUnit), Math.round(place.h * place.perUnit)];
    x1 = Math.max(0, Math.min(x1, W));
    y1 = Math.max(0, Math.min(y1, H));
    const halfW = Math.max(Math.floor((Math.abs(x1 - x0) + 1) / 2), least), halfH = Math.max(Math.floor((Math.abs(y1 - y0) + 1) / 2), least);
    const inner = Math.min(halfW, halfH), r = Math.min(corner, inner), f = Math.min(feather, Math.floor(inner * 2 / 3));
    const m = Math.max(r, f) + 1, mw = Math.min(halfW, m), mh = Math.min(halfH, m);
    const left = x1 < x0 ? x0 - 2 * halfW : x0, top = y1 < y0 ? y0 - 2 * halfH : y0, w = 2 * halfW, h = 2 * halfH;
    this._shapes([mw, mh, r, f], W, H);
    const right = left + w, bottom = top + h, across = w - 2 * mw, down = h - 2 * mh;
    const at = (actor, x, y, width, height) => {
      actor.visible = width > 0 && height > 0;
      if (actor.visible)
        actor.set_clip(0, 0, width / place.perUnit, height / place.perUnit);
      place.move(actor, x, y);
    };
    [[left, top, mw, mh], [right - mw, top, mw, mh], [left, bottom - mh, mw, mh], [right - mw, bottom - mh, mw, mh],
      [left + mw, top, across, mh], [left + mw, bottom - mh, across, mh], [left, top + mh, mw, down], [right - mw, top + mh, mw, down],
    ].forEach((a, i) => at(this._edges[i], ...a));
    [[0, 0, W + 1, top], [0, bottom, W + 1, H + 1 - bottom], [0, top, left, h], [right, top, W + 1 - right, h]].forEach(([x, y, width, height], i) => {
      const a = this._plain[i];
      a.visible = width > 0 && height > 0;
      a.set_size(Math.max(width, 0) / place.perUnit, Math.max(height, 0) / place.perUnit);
      place.move(a, x, y);
    });
  }

  _shapes(shape, W, H) {
    if (`${shape}` === this._shape)
      return;
    this._shape = `${shape}`;
    this._edges.forEach(a => a.destroy());
    const [mw, mh, r, f] = shape, dim = this._alpha / 255;
    const wide = [2 * W, mh, r, f], high = [mw, 2 * H, r, f];  // edges that go on beyond the picture
    this._edges = [[mw, mh, mw, mh, shape], [mw, mh, 0, mh, shape], [mw, mh, mw, 0, shape], [mw, mh, 0, 0, shape],
      [W, mh, W / 2, mh, wide], [W, mh, W / 2, 0, wide], [mw, H, mw, H / 2, high], [mw, H, 0, H / 2, high],
    ].map(([w, h, x, y, s]) => new Picture(w, h, this._place.perUnit, (cr, pw, ph) => shapes.hole(cr, pw, ph, x, y, s, dim)));
    this._edges.forEach(a => this.actor.add_child(a));
  }
}

// The magnifier: a live copy of everything the shell shows, as in GNOME's own, and the ink on top, as it belongs to the slide.
class Lens {
  constructor(place, zoom) {
    const [radius, ring, width] = place.shape.lens;
    const [halfW, halfH, corner] = place.shape.glass ?? [radius, radius, radius];  // the app may be older than we are
    this._place = place;
    this._zoom = zoom;
    this.actor = new Clutter.Actor();
    const around = 2 * (ring + width) + 4;
    const shadow = new Picture(2 * halfW + around, 2 * halfH + around, place.perUnit, (cr, w, h) =>
      shapes.shadow(cr, w, h, Math.floor(w / 2), Math.floor(h / 2), [halfW + ring, halfH + ring, corner + ring], width));
    place.move(shadow, -Math.floor(shadow.w / 2), -Math.floor(shadow.h / 2));
    this.actor.add_child(shadow);

    const half = this._half = [halfW, halfH].map(n => Math.ceil((n + ring + 1) / place.perUnit));
    const glass = new Clutter.Actor({width: 2 * half[0], height: 2 * half[1], clip_to_allocation: true});
    // Mutter does not see that what is behind an effect is enlarged, and would make squares of its pixels. A hair beside a whole one it smooths.
    glass.set_translation(1 / 64 - half[0], 1 / 64 - half[1], 0);
    this._copies = [[Main.uiGroup, place.x, place.y], [place.ink, 0, 0]].map(([source, x, y]) => {
      const actor = new Clutter.Clone({source});
      actor.set_pivot_point(0, 0);
      actor.set_scale(zoom, zoom);
      glass.add_child(actor);
      return {actor, x, y};
    });
    glass.add_effect(compat.lensEffect([2 * half[0] + 3, 2 * half[1] + 3, ring / place.perUnit, place.perUnit],
      [halfW / place.perUnit, halfH / place.perUnit, corner / place.perUnit, 0]));
    this.actor.add_child(glass);
    place.above.insert_child_at_index(this.actor, 0);
  }

  move(x, y) {
    this._place.move(this.actor, x, y);
    for (const c of this._copies) {
      c.actor.set_translation(this._half[0] - (c.x + x / this._place.perUnit) * this._zoom,
        this._half[1] - (c.y + y / this._place.perUnit) * this._zoom, 0);
    }
  }
}

class Dot {
  constructor(place, pen) {
    const shape = pen ? place.shape.tip : place.shape.laser;
    this.pen = pen;
    this._place = place;
    this._half = Math.floor(shape.side / 2);
    this.actor = new Picture(shape.side, shape.side, place.perUnit, cr => shapes.dot(cr, shape.side / 2, shape.side / 2, shape));
    place.above.insert_child_at_index(this.actor, 0);
  }

  move(x, y) {
    this._place.move(this.actor, x - this._half, y - this._half);
  }
}

// All but message and clock once more, smaller, on the slide in the presenter view.
class Copy {
  constructor(layer, place) {
    this.place = place;
    this.actor = new Clutter.Actor({clip_to_allocation: true});
    this._all = new Clutter.Actor();
    this._all.set_pivot_point(0, 0);
    for (const source of [place.below, place.ink, place.above])
      this._all.add_child(new Clutter.Clone({source}));
    this.actor.add_child(this._all);
    layer.insert_child_at_index(this.actor, 0);
  }

  // slide, show: the same part of both, on the stage.
  move(slide, show) {
    const sx = slide.w / show.w, sy = slide.h / show.h;
    this.actor.set_position(slide.x, slide.y);
    this.actor.set_size(slide.w, slide.h);
    this._all.set_scale(sx, sy);
    this._all.set_translation((this.place.x - show.x) * sx, (this.place.y - show.y) * sy, 0);
  }
}

export class Effects {
  // tell: {ink(there), clockMoved(x, y), failed(error)}
  constructor(tell) {
    this._tell = tell;
    this._tracker = compat.tracker();
    this._layer = new Clutter.Actor({name: 'freelight', reactive: false, visible: false});
    global.stage.add_child(this._layer);
    this._places = [];
    this._timers = {};
    this._effect = 'none';
    this._area = {is: 'none'};
    this._reset();
  }

  destroy() {
    each(
      () => this.clear(),
      () => this._later && global.compositor.get_laters().remove(this._later),
      () => this._layer.destroy());
    this._later = 0;
    this._layer = null;
  }

  // Everything off the screen, at once.
  clear() {
    this._effect = 'none';
    this._area = {is: 'none'};
    this._keep = -1;
    this._hide = false;
    each(() => this._pointer(), () => this._reset());
  }

  _reset() {
    const inked = this._hasInk;
    this._wakeLater('message', 0);
    this._wakeLater('hand', 0);
    this._places = [];
    this._look = null;
    this._lens = this._dot = this._toast = this._clock = this._copy = this._slide = null;
    this._wakeLater('slide', 0);
    this._stroke = new shapes.Stroke();
    this._trail = [];
    this._hand = new Hand();
    this._penDown = this._clearing = false;
    this._drawing = [];
    this._inkFade = 1;
    this._last = 0;
    this._hasInk = false;
    this._show();
    this._layer.destroy_all_children();
    if (inked)
      this._tell.ink(false);
  }

  // The sizes and colours, look.places: for each of the screens {x, y, w, h, perUnit}. An older app has no look.steady.
  setLook(look, screens) {
    if (look.places.length !== screens.length)
      return;  // from before the screens have changed; the right one is on its way
    if (!this._look) {
      this._places = screens.map((s, i) => new Place(this._layer, s, look.places[i]));
    } else {
      // What is there stays until its next picture, and then is made anew.
      this._places.forEach((p, i) => {
        p.shape = look.places[i];
        if (p.dimmed)
          p.dimmed.rect = null;
      });
      for (const thing of [this._lens, this._dot]) {
        if (thing)
          thing.place = null;
      }
    }
    this._look = look;
    this._wake();
  }

  // Other screens: everything begins anew, with the next look.
  forgetScreens() {
    const {_effect: effect, _hide: hide, _area: area} = this;
    this.clear();
    this._area = area;
    this._effect = effect;
    this._hide = hide;
    this._pointer();
  }

  setEffect(name) {
    if (this._effect === 'none')
      this._begun = {};
    this._effect = name;
    this._pointer();
    this._wake();
  }

  // See Platform::SetArea in src/platform.h.
  setArea(name) {
    this._area = name === 'drag' ? {is: name} : {...this._area, is: name};
    this._wake();
  }

  keepOn(screen) {
    this._keep = screen;
  }

  // Where the pointer is. Not beyond the edge of the screen that it is not to leave: then it is put back.
  _where() {
    const [{x, y}] = this._tracker.get_pointer(), p = this._effect === 'none' ? null : this._places[this._keep];
    if (!p || (x >= p.x && y >= p.y && x < p.x + p.w && y < p.y + p.h))
      return {x, y};
    const to = {x: Math.max(p.x, Math.min(x, p.x + p.w - 1)), y: Math.max(p.y, Math.min(y, p.y + p.h - 1))};
    compat.seat().warp_pointer(Math.round(to.x), Math.round(to.y));
    return to;
  }

  hidePointer(hide) {
    this._hide = hide;
    this._pointer();
  }

  // Only while there is an effect, whatever we were told.
  _pointer() {
    const hide = !!this._hide && this._effect !== 'none';
    if (hide === !!this._hidden)
      return;
    this._hidden = hide;
    const seat = compat.seat();
    hide ? seat.inhibit_unfocus() : seat.uninhibit_unfocus();  // the window below goes on hearing it
    compat.hidePointer(this._tracker, hide);
  }

  // The pointer was moved, or may be seen again.
  pointerMoved() {
    if (this._effect === 'none')
      return;
    if (this._penDown && this._trail.length < 256)  // so that fast strokes stay round
      this._trail.push(this._where());
    this._wake();
  }

  pointerShown() {
    if (this._hidden)
      compat.keepHidden(this._tracker);
  }

  // What GNOME calls. If it fails, everything is taken back.
  _try(act) {
    try {
      return act();
    } catch (e) {
      this._tell.failed(e);
      return undefined;
    }
  }

  // However often the mouse reports: once for each picture, right before it is drawn.
  _wake() {
    if (this._later || !this._look)
      return;
    this._later = global.compositor.get_laters().add(Meta.LaterType.BEFORE_REDRAW, () => {
      if (this._try(() => this._frame()))
        return GLib.SOURCE_CONTINUE;
      this._later = 0;
      this._last = 0;
      return GLib.SOURCE_REMOVE;
    });
  }

  // Once more after so many ms, for nothing moves until then. 0: not any more. why: each reason has a timer of its own.
  _wakeLater(why, ms) {
    if (this._timers[why])
      GLib.Source.remove(this._timers[why]);
    this._timers[why] = ms && GLib.timeout_add(GLib.PRIORITY_DEFAULT, ms, () => {
      this._timers[why] = 0;
      this._wake();
      return GLib.SOURCE_REMOVE;
    });
  }

  _at(x, y) {
    let best = null, nearest = Infinity;
    for (const p of this._places) {
      const dx = x - Math.min(Math.max(x, p.x), p.x + p.w - 1), dy = y - Math.min(Math.max(y, p.y), p.y + p.h - 1);
      if (dx * dx + dy * dy < nearest)
        [best, nearest] = [p, dx * dx + dy * dy];
    }
    return best;
  }

  // One picture of the screen. False: nothing moves any more.
  _frame() {
    const now = GLib.get_monotonic_time() / 1000, look = this._look;
    const dt = this._last ? Math.min(now - this._last, 50) : 16;
    this._last = now;
    const {x, y} = this._where(), below = this._at(x, y);
    if (!below || !look)
      return false;
    const effect = this._effect, hand = this._hand;
    const way = hand.frame(now, effect, look.steady ?? 0, below.h, this._trail.splice(0), {x, y});
    let at = this._at(hand.at.x, hand.at.y);
    const area = effect === 'squarelight' && this._area.is !== 'none' && look.places[0].area ? this._area : null;
    if (area) {  // its screen is the one where it began
      area.from ??= hand.at;
      if (!area.to || area.is === 'drag')
        area.to = hand.at;
      at = this._at(area.from.x, area.from.y);
    }
    const [px, py] = hand.pixel(at, q => at.within(q));
    let more = hand.settling && hand.moved;
    const fade = (a, on) => {
      const to = on ? 1 : 0;
      a = to > a ? Math.min(to, a + dt / look.fadeIn) : Math.max(to, a - dt / look.fadeOut);
      more ||= a !== to;
      return a;
    };

    this._draw(at, way, {x, y}, effect === 'draw');

    // Only the screen with the pointer is dimmed. One that it has left fades out as it was.
    const dims = effect === 'spotlight' || effect === 'squarelight', rect = area ? 'area' : effect === 'squarelight';
    for (const p of this._places) {
      p.dim = fade(p.dim, dims && p === at);
      if (dims && p === at) {
        if (p.dimmed?.rect !== rect) {
          p.dimmed?.actor.destroy();
          p.dimmed = area ? new DrawnDim(p, look.dim) : new Dim(p, rect, look.dim);
        }
        if (area)
          p.dimmed.draw(p.pixel(area.from.x, area.from.y), p.pixel(area.to.x, area.to.y));
        else
          p.dimmed.move(px, py);
      }
      if (p.dimmed) {
        p.dimmed.actor.visible = p.dim > 0;
        p.dimmed.actor.opacity = opacity(p.dim);
      }
    }

    if (effect === 'magnifier') {
      if (this._lens?.place !== at) {
        this._lens?.actor.destroy();
        this._lens = {place: at, shown: this._lens?.shown ?? 0, ...this._make(new Lens(at, look.zoom))};
      }
      this._lens.move(px, py);
    }
    if (this._lens) {
      this._lens.shown = fade(this._lens.shown, effect === 'magnifier');
      this._lens.actor.opacity = opacity(this._lens.shown);
      if (this._lens.shown <= 0) {  // copying the screen costs something
        this._lens.actor.destroy();
        this._lens = null;
      }
    }

    const dot = effect === 'laser' || effect === 'draw', pen = effect === 'draw';
    if (dot) {
      if (this._dot?.place !== at || this._dot.pen !== pen) {
        this._dot?.actor.destroy();
        this._dot = {place: at, pen, shown: this._dot?.shown ?? 0, ...this._make(new Dot(at, pen))};
      }
      this._dot.move(px, py);
    }
    if (this._dot) {
      this._dot.shown = fade(this._dot.shown, dot);
      this._dot.actor.opacity = opacity(this._dot.shown);
      this._dot.actor.visible = this._dot.shown > 0;
    }

    if (this._clearing) {
      this._inkFade = fade(this._inkFade, false);
      if (this._inkFade <= 0)
        this._dropInk();
      else
        this._places.forEach(p => p.ink.set_opacity(opacity(this._inkFade)));
    }

    if (this._toast) {
      const wanted = now < this._toast.until;
      this._toast.shown = fade(this._toast.shown, wanted);
      this._toast.actor.opacity = opacity(this._toast.shown);
      if (this._toast.shown <= 0 && !wanted) {
        this._toast.actor.destroy();
        this._toast = null;
      }
    }
    this._show();
    this._present(at);
    // On its way between two pixels. GNOME only waits for the screen when there is something new to draw, else we would be asked without a pause.
    this._wakeLater('hand', hand.settling && !more ? 16 : 0);
    return more;
  }

  // ---- the presenter view
  // Which screen the audience sees, and on which one this program has its presenter view. null: there is none.
  setPresenter(presenter) {
    if (JSON.stringify(presenter) === JSON.stringify(this._presenter ?? null))
      return;
    this._presenter = presenter;
    this._slide = null;
    this._misses = 0;
    this._wake();
  }

  // Something was moved, opened or closed. Ink stays without any frames, but the presenter view may be elsewhere now.
  windowsChanged() {
    if (this._any && this._presenter)
      this._wake();
  }

  _windowOn(screen, pid = 0) {
    return global.get_window_actors().reverse().find(a => {
      const w = a.meta_window;
      return w && a.visible && !w.minimized && w.get_monitor() === screen && (pid ? w.get_pid() === pid && w.get_frame_rect().width >= 300
        : w.is_fullscreen());
    });
  }

  // Where the slide and the show are on the stage; null: not known, or something lies on it.
  _slideOn(view) {
    const place = this._places[this._presenter?.show], {found, w, h} = this._slide ?? {};
    if (!view || !place || !found)
      return null;
    const r = view.meta_window.get_buffer_rect(), {slide, part} = found;
    if (r.width !== w || r.height !== h)
      return null;
    const at = {x: r.x + slide.x * w, y: r.y + slide.y * h, w: slide.w * w, h: slide.h * h};
    const x = at.x + at.w / 2, y = at.y + at.h / 2;
    const upper = global.get_window_actors().reverse().find(a => {
      const f = a.meta_window?.get_frame_rect();
      return f && a.visible && !a.meta_window.minimized && x >= f.x && x < f.x + f.width && y >= f.y && y < f.y + f.height;
    });
    return upper === view
      ? {slide: at, show: {x: place.x + part.x * place.w, y: place.y + part.y * place.h, w: part.w * place.w, h: part.h * place.h}} : null;
  }

  _present(at) {
    const p = this._presenter, place = this._places[p?.show];
    const view = place && this._any ? this._windowOn(p.screen, p.pid) : null;
    if (view && (this._hasInk || at === place))
      this._lookForSlide(view);
    const both = this._slideOn(view);
    if (!both) {
      this._copy?.actor.destroy();
      this._copy = null;
      return;
    }
    this._copy ??= new Copy(this._layer, place);
    this._copy.move(both.slide, both.show);
  }

  // Only when an effect begins, or if it was not found: taking the pictures costs a moment in which nothing moves.
  _lookForSlide(view) {
    const now = GLib.get_monotonic_time() / 1000, r = view.meta_window.get_buffer_rect(), known = this._slide;
    const same = known && known.w === r.width && known.h === r.height;
    if (this._looking || this._noPictures || (same && (this._lookedFor === this._begun || now < known.next)))
      return;
    const show = this._windowOn(this._presenter.show);
    if (!show)
      return;
    this._lookedFor = this._begun;
    const asked = this._presenter, before = same ? known.found : null, wanted = () => this._layer && this._presenter === asked;
    this._looking = true;
    findSlide(view, show, before, wanted).then(found => {
      if (!wanted())
        return;
      this._misses = found ? 0 : (this._misses ?? 0) + 1;
      const wait = found ? FOUND : Math.min(FOUND, this._misses * AGAIN);
      // Not just in the middle of a transition?
      this._slide = {found: found ?? (this._misses < 3 ? before : null), w: r.width, h: r.height, next: GLib.get_monotonic_time() / 1000 + wait};
      if (!found) {
        this._lookedFor = null;
        this._wakeLater('slide', wait + 1);
      }
    }).catch(e => {
      this._noPictures = true;  // all the rest works without
      logError(e, 'Freelight');
    }).finally(() => {
      this._looking = false;
      if (this._layer)
        this._wake();
    });
  }

  // From the slide in the presenter view to the same place of the show. False: the pointer is not on it.
  intoShow() {
    const p = this._presenter, both = p && this._slideOn(this._windowOn(p.screen, p.pid));
    const [{x, y}] = this._tracker.get_pointer(), {slide: a, show: b} = both ?? {};
    if (!both || x < a.x || y < a.y || x >= a.x + a.w || y >= a.y + a.h)
      return false;
    compat.seat().warp_pointer(Math.round(b.x + (x - a.x) / a.w * b.w), Math.round(b.y + (y - a.y) / a.h * b.h));
    return true;
  }

  _make(thing) {
    return {actor: thing.actor, move: (x, y) => thing.move(x, y)};
  }

  // Whether there is anything to see at all. While there is, no window may be shown past us.
  _show() {
    const any = !!(this._lens || this._toast || this._clock || this._hasInk || this._dot?.shown > 0 || this._places.some(p => p.dim > 0));
    if (any === !!this._any)
      return;
    this._any = any;
    this._layer.visible = any;
    compat.letPast(!any);
  }

  // ---- ink
  clearInk() {
    if (!this._hasInk && !this._penDown)
      return;
    this._clearing = this._hasInk;
    if (this._clearing)
      this._tell.ink(false);
    this._wake();
  }

  _dropInk() {
    for (const p of this._places) {
      p.ink.destroy_all_children();
      p.ink.opacity = 255;
      p.tiles.clear();
    }
    this._drawing = [];
    this._clearing = false;
    this._inkFade = 1;
    this._hasInk = false;
  }

  _draw(at, way, pointer, down) {
    if (!down && !this._penDown)
      return;
    if (down && this._clearing)
      this._dropInk();  // no time to fade
    if (this._penAt !== at) {  // a stroke does not go on on another screen
      this._stroke = new shapes.Stroke();
      this._penAt = at;
      this._penLast = null;
    }
    const line = (a, b) => this._line(at, a, b);
    if (down) {
      way.filter(q => this._at(q.x, q.y) === at).forEach(q => this._stroke.add(at.within(q), line));
      this._penLast = [at.within(pointer), at.within(way.at(-1))];
    } else if (this._clearing) {  // Esc ends the pen and clears the drawing at once: the end of the stroke would bring it back
      this._stroke = new shapes.Stroke();
    } else {
      const [hand, ink] = this._penLast ?? [];
      if (hand && Math.hypot(hand[0] - ink[0], hand[1] - ink[1]) > 4)  // the line trails a little behind the hand: end it where that really was
        this._stroke.add(hand, line);
      this._stroke.end(line);
    }
    this._penDown = down;
    for (const t of this._drawing) {
      if (t.changed)
        t.actor.queue_repaint();
      t.changed = false;
    }
  }

  _line(place, a, b) {
    const {half, rgb} = place.shape.ink, pad = half + 1.5;
    const first = i => Math.max(0, Math.floor((Math.min(a[i], b[i]) - pad) / TILE));
    const last = (i, n) => Math.min(n - 1, Math.floor((Math.max(a[i], b[i]) + pad) / TILE));
    for (let row = first(1); row <= last(1, place.down); ++row) {
      for (let column = first(0); column <= last(0, place.across); ++column) {
        const key = row * place.across + column;
        let tile = place.tiles.get(key);
        if (!tile || tile.lines.length >= LINES || tile.half !== half || tile.rgb !== rgb) {
          tile = this._tile(place, column * TILE, row * TILE, half, rgb);
          place.tiles.set(key, tile);
        }
        tile.lines.push([...a, ...b]);
        tile.changed = true;
      }
    }
    if (!this._hasInk) {
      this._hasInk = true;
      this._tell.ink(true);
    }
  }

  _tile(place, x, y, half, rgb) {
    const lines = [];
    const actor = new Picture(TILE, TILE, place.perUnit, cr => {
      cr.rectangle(0, 0, TILE, TILE);
      cr.clip();
      shapes.ink(cr, lines, x, y, half, rgb);
    });
    place.move(actor, x, y);
    place.ink.add_child(actor);
    const tile = {actor, lines, half, rgb, changed: true};
    this._drawing.push(tile);
    if (this._drawing.length > TILES)
      this._drawing.shift().actor.destroy();
    return tile;
  }

  // ---- message and clock
  message(text) {
    if (this._toast && !text)
      this._toast.until = 0;
    const [{x, y}] = this._tracker.get_pointer(), place = text ? this._at(x, y) : null;
    if (place && this._look) {
      const t = this._look.toast, u = St.ThemeContext.get_for_stage(global.stage).scale_factor;  // style sheets are in units of 100 %
      const shown = this._toast?.shown ?? 0;
      this._toast?.actor.destroy();
      const actor = new St.Label({text, style: `background-color: ${rgba(t.back)}; color: ${rgba(t.fore)}; font-size: ${t.size}px;
        font-weight: 600; text-align: center; padding: ${t.padY}px ${t.padX}px; border-radius: ${t.corner}px;`});
      actor.clutter_text.set({line_wrap: true, ellipsize: Pango.EllipsizeMode.NONE});
      place.signs.add_child(actor);
      actor.ensure_style();  // else it is measured in another font as long as nothing is shown yet
      const widest = Math.min((t.widest + 2 * t.padX) * u, place.w - 40 * u);
      const width = Math.min(Math.ceil(actor.get_preferred_width(-1)[1]) + 1, widest);
      const height = Math.ceil(actor.get_preferred_height(width)[1]);
      actor.set_size(width, height);
      const snap = v => Math.round(v * place.perUnit) / place.perUnit;
      actor.set_translation(snap((place.w - width) / 2), snap(Math.max(0, place.h - height - t.above * u)), 0);
      actor.opacity = opacity(shown);
      this._toast = {actor, shown, until: GLib.get_monotonic_time() / 1000 + t.ms};
      this._wakeLater('message', Math.ceil(t.ms) + 1);
      this._show();
    }
    this._wake();
  }

  // c: screen, text, colours, x, y, w, h in pixels of the screen, and the area it has to stay in.
  showClock(c) {
    const place = this._places[c.screen];
    if (!place)
      return this.hideClock();
    const old = this._clock;
    if (old && old.place === place && old.c.w === c.w && old.c.h === c.h) {
      Object.assign(old.c, c, old.held ? {x: old.c.x, y: old.c.y} : {});  // it stays under the hand
      place.move(old.actor, old.c.x, old.c.y);
      old.actor.queue_repaint();
      return;
    }
    this.hideClock();
    const clock = {place, c: {...c}, held: null};
    clock.actor = new Picture(c.w, c.h, place.perUnit, cr =>
      shapes.clock(cr, clock.c.w, clock.c.h, clock.c, clock.actor.get_theme_node().get_font()), {reactive: true});
    clock.actor.connect('button-press-event', (_a, event) => this._try(() => this._grab(clock, event)));
    clock.actor.connect('motion-event', (_a, event) => this._try(() => this._drag(clock, event)));
    clock.actor.connect('button-release-event', () => this._try(() => this._drop(clock)));
    place.signs.add_child(clock.actor);
    place.move(clock.actor, c.x, c.y);
    this._clock = clock;
    this._show();
  }

  hideClock() {
    this._clock?.actor.destroy();
    this._clock = null;
    this._show();
  }

  // It is dragged with the mouse. From the button going down until it is let go of, the actor hears everything.
  _grab(clock, event) {
    if (event.get_button() === Clutter.BUTTON_PRIMARY)
      clock.held = {from: clock.place.pixel(...event.get_coords()), x: clock.c.x, y: clock.c.y};
    return Clutter.EVENT_STOP;
  }

  _drag({place, c, held, actor}, event) {
    if (held) {
      const [x, y] = place.pixel(...event.get_coords()), [ax, ay, aw, ah] = c.area;
      c.x = Math.max(ax, Math.min(held.x + x - held.from[0], ax + aw - c.w));  // not onto the screen of the audience
      c.y = Math.max(ay, Math.min(held.y + y - held.from[1], ay + ah - c.h));
      place.move(actor, c.x, c.y);
    }
    return Clutter.EVENT_STOP;
  }

  _drop(clock) {
    const {c, held} = clock;
    clock.held = null;
    if (held && (c.x !== held.x || c.y !== held.y))
      this._tell.clockMoved(c.x, c.y);
    return Clutter.EVENT_STOP;
  }
}
