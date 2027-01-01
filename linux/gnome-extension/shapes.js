// SPDX-License-Identifier: MIT
// The pictures of Freelight, drawn with cairo: the hole of the spotlight, dot and pen tip, the ring of the magnifier, ink, clock. All
// sizes in pixels of the screen; they come from the app, which has them from src/look.h and src/overlay_look.h, so that everything looks as
// on the other systems. The arithmetic of those two is behind every drawing in here: change both together.
import Cairo from 'cairo';
import GObject from 'gi://GObject';
import Pango from 'gi://Pango';
import PangoCairo from 'gi://PangoCairo';
import St from 'gi://St';

export const smooth = t => t * t * (3 - 2 * t);

const TURN = 2 * Math.PI;

function colour(cr, rgb, a) {
  cr.setSourceRGBA(((rgb >> 16) & 255) / 255, ((rgb >> 8) & 255) / 255, (rgb & 255) / 255, a);
}

function disc(cr, x, y, r) {
  cr.newPath();
  cr.arc(x, y, r, 0, TURN);
  cr.fill();
}

function plate(cr, x, y, w, h, r) {
  cr.newSubPath();
  cr.arc(x + w - r, y + r, r, -TURN / 4, 0);
  cr.arc(x + w - r, y + h - r, r, 0, TURN / 4);
  cr.arc(x + r, y + h - r, r, TURN / 4, TURN / 2);
  cr.arc(x + r, y + r, r, TURN / 2, TURN * 3 / 4);
  cr.closePath();
}

// A picture of at least w x h pixels. An St.DrawingArea is as large as whole units of the stage, and begins anew whenever it gets another
// place. So this one is made a little larger, until its pixels are those of the screen, and is only moved by its translation.
export const Picture = GObject.registerClass(class FreelightPicture extends St.DrawingArea {
  _init(w, h, perUnit, draw, params = {}) {
    const units = n => {
      const least = Math.ceil(n / perUnit - 0.001);
      for (let u = least; u < least + 64; ++u) {
        if (Math.abs(u * perUnit - Math.round(u * perUnit)) < 0.002)
          return u;
      }
      return least;
    };
    super._init({width: units(w), height: units(h), reactive: false, ...params});
    this.w = Math.round(this.width * perUnit);
    this.h = Math.round(this.height * perUnit);
    this._perUnit = perUnit;
    this._draw = draw;
  }

  vfunc_repaint() {
    const cr = this.get_context();
    try {
      cr.scale(1 / this._perUnit, 1 / this._perUnit);
      this._draw?.(cr, this.w, this.h);
    } catch (e) {
      this._draw = null;  // once is enough
      logError(e, 'Freelight');
    } finally {
      cr.$dispose();
    }
  }
});

// The dimming around a clear shape, a rounded rectangle, whose middle is at x, y. It gets darker over `feather` pixels, up to its edge.
export function hole(cr, w, h, x, y, [halfW, halfH, corner, feather], dim) {
  const shape = (inset, r) => plate(cr, x - halfW + inset, y - halfH + inset, 2 * (halfW - inset), 2 * (halfH - inset), Math.max(r - inset, 0));
  const r = Math.min(corner, halfW, halfH);
  cr.setOperator(Cairo.Operator.ADD);  // where two pieces meet, each covers its part of the pixel
  cr.setFillRule(Cairo.FillRule.EVEN_ODD);
  cr.setSourceRGBA(0, 0, 0, dim);
  cr.rectangle(0, 0, w, h);
  shape(0, r);
  cr.fill();
  if (feather < 1)
    return;
  if (halfW === halfH && r === halfW) {
    const g = new Cairo.RadialGradient(x, y, r - feather, x, y, r);
    for (let i = 0; i <= 32; ++i)
      g.addColorStopRGBA(i / 32, 0, 0, 0, dim * smooth(i / 32));
    cr.setSource(g);
    shape(0, r);
    cr.fill();
    return;
  }
  for (let i = 0; i < feather; ++i) {
    cr.setSourceRGBA(0, 0, 0, dim * smooth(1 - (i + 0.5) / feather));
    shape(i, r);
    shape(i + 1, r);
    cr.fill();
  }
}

// The laser dot with its glow, or the tip of the pen with its white edge.
export function dot(cr, x, y, {radius, halo, rgb, glow}) {
  if (glow) {
    const g = new Cairo.RadialGradient(x, y, 0, x, y, halo);
    const [red, green, blue] = [16, 8, 0].map(shift => ((rgb >> shift) & 255) / 255);
    for (const [at, a] of [[0, 0.58], [0.5, 0.26], [1, 0]])
      g.addColorStopRGBA(at, red, green, blue, a);
    cr.setSource(g);
    disc(cr, x, y, halo);
  } else {
    cr.setSourceRGBA(1, 1, 1, 0.92);
    disc(cr, x, y, radius + 1.8);
  }
  colour(cr, rgb, 0.96);
  disc(cr, x, y, radius);
  if (glow) {
    const lighter = c => (c + (255 - c) * 0.72) / 255;
    cr.setSourceRGBA(lighter((rgb >> 16) & 255), lighter((rgb >> 8) & 255), lighter(rgb & 255), 0.98);
    disc(cr, x, y, radius * 0.38);
  }
}

// The shadow around the magnifier, which with its ring is as large as the rounded rectangle [halfW, halfH, corner]. Light from above.
export function shadow(cr, w, h, x, y, [halfW, halfH, corner], width) {
  const below = y + width * 0.18;
  if (halfW !== halfH || corner !== halfW) {
    const shape = (middle, more) =>
      plate(cr, x - halfW - more, middle - halfH - more, 2 * (halfW + more), 2 * (halfH + more), corner + more);
    cr.setFillRule(Cairo.FillRule.EVEN_ODD);
    cr.rectangle(0, 0, w, h);
    shape(y, -1);
    cr.clip();
    cr.setOperator(Cairo.Operator.ADD);
    cr.setSourceRGBA(0, 0, 0, 0.34);
    shape(below, 0);
    cr.fill();
    for (let i = 0; i < width; ++i) {
      cr.setSourceRGBA(0, 0, 0, 0.34 * (1 - (i + 0.5) / width) ** 2);
      shape(below, i);
      shape(below, i + 1);
      cr.fill();
    }
    return;
  }
  const outer = halfW;
  const g = new Cairo.RadialGradient(x, below, outer, x, below, outer + width);
  for (let i = 0; i <= 16; ++i)
    g.addColorStopRGBA(i / 16, 0, 0, 0, 0.34 * (1 - i / 16) ** 2);
  cr.setSource(g);
  cr.setFillRule(Cairo.FillRule.EVEN_ODD);
  cr.rectangle(0, 0, w, h);
  cr.newSubPath();
  cr.arc(x, y, outer - 1, 0, TURN);
  cr.fill();
}

// Pieces of strokes with round ends: [x0, y0, x1, y1] each. All in one go, so that they do not get darker where they overlap.
export function ink(cr, lines, x, y, half, rgb) {
  colour(cr, rgb, 1);
  cr.setLineWidth(2 * half);
  cr.setLineCap(Cairo.LineCap.ROUND);
  for (const [x0, y0, x1, y1] of lines) {
    cr.moveTo(x0 - x, y0 - y);
    cr.lineTo(x1 - x, y1 - y);
  }
  cr.stroke();
}

function fill(cr, argb) {
  colour(cr, argb & 0xffffff, (argb >>> 24) / 255);
}

// The presenter's clock. Digits of the same width, so that the text stands still while the seconds go by. A long text gets smaller.
export function clock(cr, w, h, {text, back, fore, corner, size}, font) {
  fill(cr, back);
  plate(cr, 0, 0, w, h, h * corner);
  cr.fill();
  const layout = PangoCairo.create_layout(cr);
  const width = s => {
    layout.set_text(s, -1);
    return layout.get_size()[0] / Pango.SCALE;
  };
  const isDigit = s => s >= '0' && s <= '9';
  const signs = [...text];
  for (let px = h * size; ; px *= 0.9) {
    const f = font.copy();
    f.set_weight(Pango.Weight.SEMIBOLD);
    f.set_absolute_size(Math.max(1, Math.round(px)) * Pango.SCALE);
    layout.set_font_description(f);
    const digit = Math.max(...[...'0123456789'].map(width));
    const all = signs.reduce((sum, s) => sum + (isDigit(s) ? digit : width(s)), 0);
    if (all > w * 0.9 && px > 8)
      continue;
    // In the middle by the height of the digits.
    layout.set_text('0', -1);
    const [seen] = layout.get_pixel_extents();
    const y = (h - seen.height) / 2 - seen.y;
    let x = (w - all) / 2;
    fill(cr, fore);
    for (const s of signs) {
      const own = width(s), room = isDigit(s) ? digit : own;
      cr.moveTo(x + (room - own) / 2, y);
      PangoCairo.show_layout(cr, layout);
      x += room;
    }
    return;
  }
}

// Turns positions of the pointer into smooth lines: curves through the middles between them. PenStroke in src/overlay_look.h.
export class Stroke {
  constructor() {
    this._last = [];
  }

  add(q, line) {
    const p = this._last, n = p.length;
    if (n && Math.abs(p[n - 1][0] - q[0]) < 0.5 && Math.abs(p[n - 1][1] - q[1]) < 0.5)
      return;
    if (n === 3)
      p.shift();
    p.push(q);
    if (p.length === 1)
      line(q, q);
    else if (p.length === 2)
      line(p[0], Stroke.middle(p[0], p[1]));
    else
      Stroke.curve(Stroke.middle(p[0], p[1]), p[1], Stroke.middle(p[1], p[2]), line);
  }

  end(line) {
    const [a, b] = this._last.slice(-2);
    if (b)
      line(Stroke.middle(a, b), b);
    this._last = [];
  }

  static middle(a, b) {
    return [(a[0] + b[0]) / 2, (a[1] + b[1]) / 2];
  }

  static curve(a, c, b, line) {
    const length = Math.hypot(c[0] - a[0], c[1] - a[1]) + Math.hypot(b[0] - c[0], b[1] - c[1]);
    const steps = Math.min(64, Math.max(1, Math.floor(length / 2.5)));
    let before = a;
    for (let i = 1; i <= steps; ++i) {
      const t = i / steps, u = 1 - t;
      const p = [0, 1].map(k => u * u * a[k] + 2 * u * t * c[k] + t * t * b[k]);
      line(before, p);
      before = p;
    }
  }
}
