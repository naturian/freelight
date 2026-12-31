// SPDX-License-Identifier: MIT
// Where the slide is in the presenter view: the same search as in src/find_slide.h, in fewer steps, because it runs inside GNOME Shell, and with
// a pause after each few milliseconds. A picture never leaves this file.
import GdkPixbuf from 'gi://GdkPixbuf';
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Shell from 'gi://Shell';

const WIDE = 1440;    // no picture is larger
const ROUGH = 400;    // ... for the first look
const FLAT = 4;       // less contrast: any grey area would do
const SLICE = 4;      // ms, then the shell is on again

// The sum of any rectangle in four reads.
class Sums {
  constructor(grey, w, h) {
    this.w = w;
    this.h = h;
    this.s = new Uint32Array((w + 1) * (h + 1));
    for (let y = 0, i = 0; y < h; ++y) {
      for (let x = 0, row = 0, o = (y + 1) * (w + 1) + 1; x < w; ++x, ++i, ++o) {
        row += grey[i];
        this.s[o] = this.s[o - w - 1] + row;
      }
    }
  }

  mean(x0, y0, x1, y1) {
    const n = this.w + 1, s = this.s;
    return ((s[y1 * n + x1] - s[y1 * n + x0] - s[y0 * n + x1] + s[y0 * n + x0]) >>> 0) / ((x1 - x0) * (y1 - y0));
  }
}

// What a part of a picture looks like from far away.
function lookOf(s, {x, y, w, h}, across, down) {
  const cell = new Float32Array(across * down);
  for (let j = 0, k = 0; j < down; ++j) {
    for (let i = 0; i < across; ++i, ++k) {
      cell[k] = s.mean(x + Math.floor(w * i / across), y + Math.floor(h * j / down),
        x + Math.floor(w * (i + 1) / across), y + Math.floor(h * (j + 1) / down));
    }
  }
  const mean = cell.reduce((a, b) => a + b, 0) / cell.length;
  return {across, down, cell, contrast: cell.reduce((a, b) => a + Math.abs(b - mean), 0) / cell.length};
}

function difference(s, x, y, w, h, look, enough = Infinity) {
  const {across, down, cell} = look, limit = enough * cell.length;
  let sum = 0;
  for (let j = 0, k = 0; j < down; ++j) {
    const y0 = y + Math.floor(h * j / down), y1 = y + Math.floor(h * (j + 1) / down);
    for (let i = 0; i < across; ++i, ++k)
      sum += Math.abs(s.mean(x + Math.floor(w * i / across), y0, x + Math.floor(w * (i + 1) / across), y1) - cell[k]);
    if (sum > limit)
      return Infinity;
  }
  return sum / cell.length;
}

const alike = (d, look) => d < 1.5 + 0.12 * look.contrast;

// Without black bars at both sides: the presenter view shows the slide without them.
function withoutBars(grey, w, h) {
  const dark = (x0, y0, x1, y1) => {
    for (let y = y0; y < y1; ++y) {
      for (let x = x0; x < x1; ++x) {
        if (grey[y * w + x] > 3)
          return false;
      }
    }
    return true;
  };
  let l = 0, r = 0, t = 0, b = 0;
  while (l < w / 3 && dark(l, 0, l + 1, h)) ++l;
  while (r < w / 3 && dark(w - 1 - r, 0, w - r, h)) ++r;
  while (t < h / 3 && dark(0, t, w, t + 1)) ++t;
  while (b < h / 3 && dark(0, h - 1 - b, w, h - b)) ++b;
  const all = {x: 0, y: 0, w, h};
  if (l > 2 && Math.abs(l - r) <= 2 && l < w / 3)
    Object.assign(all, {x: l, w: w - l - r});
  if (t > 2 && Math.abs(t - b) <= 2 && t < h / 3)
    Object.assign(all, {y: t, h: h - t - b});
  return all;
}

const inFractions = (b, s) => ({x: b.x / s.w, y: b.y / s.h, w: b.w / s.w, h: b.h / s.h});

// view, show: {grey, w, h}. The place of the slide in fractions of the view, and which part of the show that is; or null. Yields when it may be
// interrupted. before: what was found last.
export function* search(view, show, before = null) {
  const v = new Sums(view.grey, view.w, view.h);
  yield;
  const s = new Sums(show.grey, show.w, show.h), part = withoutBars(show.grey, show.w, show.h);
  yield;
  const fine = lookOf(s, part, 32, 18), rough = lookOf(s, part, 16, 9);
  if (fine.contrast < FLAT)
    return before;  // the show is of one colour just now
  const tall = w => Math.round(w * part.h / part.w);
  if (before) {
    const x = Math.round(before.slide.x * v.w), y = Math.round(before.slide.y * v.h), w = Math.round(before.slide.w * v.w), h = tall(w);
    if (x >= 0 && y >= 0 && x + w <= v.w && y + h <= v.h && alike(difference(v, x, y, w, h, fine), fine))
      return before;
  }

  // First in a small picture: the best place for each width.
  const by = Math.max(1, Math.round(v.w / ROUGH)), sw = Math.floor(v.w / by), sh = Math.floor(v.h / by);
  const little = new Uint8Array(sw * sh);
  for (let y = 0; y < sh; ++y) {
    for (let x = 0; x < sw; ++x)
      little[y * sw + x] = v.mean(x * by, y * by, (x + 1) * by, (y + 1) * by);
  }
  const small = new Sums(little, sw, sh);
  yield;
  let hits = [];
  for (let w = Math.max(48, Math.floor(sw / 7)); w <= sw; w += Math.max(1, Math.floor(w / 24))) {
    const h = tall(w), step = Math.max(1, Math.floor(w / 24));
    let best = {d: 40};
    if (h < 18)
      continue;
    for (let y = 0; y + h <= sh; y += step) {
      for (let x = 0; x + w <= sw; x += step) {
        const d = difference(small, x, y, w, h, rough, best.d);
        if (d < best.d)
          best = {x: x * by, y: y * by, w: w * by, d};
      }
      yield;
    }
    if (best.w)
      hits.push(best);
  }
  hits = hits.sort((a, b) => a.d - b.d).slice(0, 12);

  // Then down to the pixel.
  for (const hit of hits) {
    hit.d = Infinity;
    for (let step = Math.max(4, Math.floor(hit.w / 30)); step >= 1; step = Math.floor(step / 2)) {
      for (let better = true; better;) {
        better = false;
        const {x: x0, y: y0, w: w0} = hit;
        for (let i = 0; i < 27; ++i) {
          const x = x0 + (i % 3 - 1) * step, y = y0 + (Math.floor(i / 3) % 3 - 1) * step, w = w0 + (Math.floor(i / 9) - 1) * step, h = tall(w);
          if (x < 0 || y < 0 || w < 100 || x + w > v.w || y + h > v.h)
            continue;
          const d = difference(v, x, y, w, h, fine, hit.d);
          if (d < hit.d) {
            Object.assign(hit, {x, y, w, d});
            better = true;
          }
        }
        yield;
      }
    }
  }
  // The next slide may look much the same. Of those that fit about as well, the largest is the current one.
  const least = Math.min(...hits.map(h => h.d));
  let found = null;
  for (const h of hits) {
    if (alike(h.d, fine) && h.d <= least * 1.5 + 1 &&
        (!found || h.w > found.w * 1.1 || (h.w * 1.1 >= found.w && h.d < found.d)))
      found = h;
  }
  return found && {slide: inFractions({x: found.x, y: found.y, w: found.w, h: tall(found.w)}, v), part: inFractions(part, s)};
}

// A window as it is, whatever lies on it, and nothing of ours.
async function pictureOf(actor) {
  const texture = actor.paint_to_content(null)?.get_texture(), w = texture?.get_width() ?? 0, h = texture?.get_height() ?? 0;
  if (w < 100 || h < 100)
    throw new Error('no picture of a window');
  const stream = Gio.MemoryOutputStream.new_resizable();
  let picture = await Shell.Screenshot.composite_to_stream(texture, 0, 0, w, h, 1, null, 0, 0, 1, stream);
  stream.close(null);
  if (w > WIDE)
    picture = picture.scale_simple(WIDE, Math.round(h * WIDE / w), GdkPixbuf.InterpType.BILINEAR);
  const px = picture.get_pixels(), line = picture.get_rowstride(), n = picture.get_n_channels();
  const all = {grey: new Uint8Array(picture.get_width() * picture.get_height()), w: picture.get_width(), h: picture.get_height()};
  for (let y = 0, o = 0; y < all.h; ++y) {
    for (let x = 0, i = y * line; x < all.w; ++x, ++o, i += n)
      all.grey[o] = (px[i] * 77 + px[i + 1] * 151 + px[i + 2] * 28) >> 8;
  }
  return all;
}

const pause = () => new Promise(done => GLib.timeout_add(GLib.PRIORITY_DEFAULT_IDLE, 6, () => (done(), GLib.SOURCE_REMOVE)));

// wanted: false as soon as nobody wants to know any more.
export async function findSlide(view, show, before, wanted) {
  const a = await pictureOf(view);
  await pause();
  const b = wanted() && await pictureOf(show);
  if (!b)
    return null;
  await pause();
  const steps = search(a, b, before);
  for (let begin = GLib.get_monotonic_time(); ;) {
    const {done, value} = steps.next();
    if (done)
      return value;
    if (GLib.get_monotonic_time() - begin > SLICE * 1000) {
      await pause();
      if (!wanted())
        return null;
      begin = GLib.get_monotonic_time();
    }
  }
}
