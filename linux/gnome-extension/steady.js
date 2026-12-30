// SPDX-License-Identifier: MIT
// Where the effects are: at the pointer, but without the tremble, which the magnifier would enlarge. src/steady.h and src/hand.h, number for
// number: change them together. test_qt_gnome compares the two.
const CALM = [0, 2.2, 1.0, 0.5], BAND = [0, 6, 13, 24];
const CALM_PEN = [0, 6, 3.6, 2.4], BAND_PEN = [0, 4, 6, 8];
const JUMP = 300, SPEED_HZ = 1.5, TREMBLE = 35, BY_SPEED = 0.014, BY_WAY = 0.45;

const part = (hz, dt) => 1 - Math.exp(-6.2831853 * hz * dt);

class Steady {
  // level: 0 off, 1 light, 2 medium, 3 strong. unit: how large one of 1080 lines is on this screen.
  set(level, effect, unit) {
    const pen = effect === 'draw', lens = effect === 'magnifier';
    this._level = Math.min(Math.max(Math.trunc(level), 0), 3);
    this._calm = pen ? CALM_PEN[this._level] : CALM[this._level] / (lens ? 1.5 : 1);
    this._band = pen ? BAND_PEN[this._level] : BAND[this._level] * (lens ? 1.3 : 1);
    this._unit = Math.max(unit, 0.25);
  }

  reset({x, y}) {
    this.x = this._rawX = x;
    this.y = this._rawY = y;
    this._vx = this._vy = 0;
  }

  next({x, y}, ms) {
    const dx = x - this._rawX, dy = y - this._rawY;
    if (this._level === 0 || Math.hypot(dx, dy) > JUMP * this._unit) {  // put there, not moved there
      this.reset({x, y});
      return;
    }
    this._rawX = x;
    this._rawY = y;
    const dt = Math.max(ms, 0.1) / 1000;
    const a = part(SPEED_HZ, dt);
    this._vx += a * (dx / dt - this._vx);
    this._vy += a * (dy / dt - this._vy);
    const off = Math.hypot(x - this.x, y - this.y) / this._unit, speed = Math.hypot(this._vx, this._vy) / this._unit;
    const b = part(this._calm + BY_SPEED * Math.max(0, speed - TREMBLE) + BY_WAY * Math.max(0, off - this._band), dt);
    this.x += b * (x - this.x);
    this.y += b * (y - this.y);
  }
}

const off = (a, b) => Math.abs(a - b) > 0.65;

export class Hand {
  constructor() {
    this._steady = new Steady();
    this._last = 0;
    this._on = false;
    this._place = null;
    this._pixel = [0, 0];
    this.settling = false;  // would another frame still change something, though the pointer rests?
    this.moved = false;  // it is on another pixel than in the frame before
  }

  // Once per frame. height: of the screen with the pointer. way: where the pointer was since the last frame, if the pen is down.
  // Returns the same without the tremble, for the line of the pen. The last one is where the effects are.
  frame(now, effect, level, height, way, pointer) {
    let ms = now - this._last;
    this._last = now;
    const was = this._on;
    this._on = effect !== 'none';
    const begins = this._on ? !was : ms > 50;  // what fades out goes on as before
    this._pen = effect === 'draw';
    this._fresh = level === 0 || begins;
    this._steady.set(level, effect, height / 1080);
    const raw = this._raw;
    this._raw = pointer;
    if (begins) {
      this._steady.reset(pointer);
      return [pointer];
    }
    if (ms > 50) {  // a break: the hand has rested where it was, and only now goes on
      this._steady.next(raw, ms - 16);
      ms = 16;
    }
    const all = [...way, pointer];
    return all.map(q => {
      this._steady.next(q, ms / all.length);
      return this.at;
    });
  }

  get at() {
    return {x: this._steady.x, y: this._steady.y};
  }

  // After frame: the whole pixel on this screen, and not back and forth between two of them. to(point): in its pixels.
  pixel(place, to) {
    const is = to(this.at), end = to(this._raw), fresh = this._fresh || this._place !== place;
    const before = this._pixel;
    this._place = place;
    this._pixel = before.map((p, i) => (fresh || off(is[i], p) ? Math.floor(is[i] + 0.5) : p));
    this.moved = this._pixel.some((p, i) => p !== before[i]);
    this.settling = this._on && (this._pixel.some((p, i) => off(end[i], p)) ||
      (this._pen && Math.hypot(end[0] - is[0], end[1] - is[1]) >= 0.5));
    return this._pixel;
  }
}
