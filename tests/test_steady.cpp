// SPDX-License-Identifier: MIT
// The stabilizer, with a made-up hand: does it calm what trembles without lagging behind what moves?
#include "../src/steady.h"

#include <cstdio>
#include <functional>

struct Seen {
  double range = 0;    // how far it still goes to and fro
  double lag = 0;      // the furthest it was behind where the hand meant to point
  double settled = 0;  // ms after the end of the movement until it is within 4 pixels
  int steps = 0;       // how often the pixel changed
};

static double Tremor(double t) { return 4 * std::sin(6.2832 * 9.3 * t) + 1.5 * std::sin(6.2832 * 12.1 * t + 1); }

// meant: where the hand wants to point, by seconds. Looks at what comes after from.
static Seen Run(int level, Steady::Use use, double hz, std::function<double(double)> meant, double from, double to, double stop = -1) {
  Steady s;
  s.Set(level, use, 1);
  s.Reset(meant(0) + std::round(Tremor(0)), 500);
  Seen out;
  double lo = 1e9, hi = -1e9;
  long last = s.PixelX();
  for (int i = 1; i / hz < to; ++i) {
    const double t = i / hz;
    s.Next(std::round(meant(t) + Tremor(t)), std::round(500 + Tremor(t + 0.4)), 1000 / hz);
    const double off = std::fabs(s.X() - meant(t));
    if (t >= from) {
      lo = std::min(lo, s.X() - meant(t));
      hi = std::max(hi, s.X() - meant(t));
      out.lag = std::max(out.lag, off);
      out.steps += s.PixelX() != last;
    }
    if (stop >= 0 && t > stop && off > 4) out.settled = (t - stop) * 1000;
    last = s.PixelX();
  }
  out.range = hi - lo;
  return out;
}

// How much of a small letter is left: a loop as large as size, written so often a second.
static double Written(int level, double hz, double size, double often) {
  Steady s;
  s.Set(level, Steady::Pen, 1);
  s.Reset(500 + size / 2, 500);
  double lo = 1e9, hi = -1e9;
  for (int i = 1; i / hz < 3; ++i) {
    const double t = i / hz, w = 6.2831853 * often * t;
    s.Next(std::round(500 + size / 2 * std::cos(w)), std::round(500 + size / 2 * std::sin(w)), 1000 / hz);
    if (t > 1) lo = std::min(lo, s.Y()), hi = std::max(hi, s.Y());
  }
  return (hi - lo) / size;
}

int main() {
  int bad = 0;
  auto check = [&](bool ok, const char* what) {
    if (!ok) ++bad;
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
  };
  auto still = [](double) { return 500.0; };
  auto fast = [](double t) { return 200 + 1200 * std::min(1.0, t); };                         // across the slide in a second
  auto slow = [](double t) { return 200 + 120 * t; };                                         // along a line of text
  auto flick = [](double t) { return t < 0.5 ? 300.0 : 300 + 900 * std::min(1.0, (t - 0.5) / 0.2); };  // to the other side
  for (double hz : {60.0, 144.0, 240.0}) {
    double before = 1e9;
    for (int level = 0; level <= 3; ++level) {
      const Seen a = Run(level, Steady::Point, hz, still, 0.5, 4), z = Run(level, Steady::Lens, hz, still, 0.5, 4);
      const Seen b = Run(level, Steady::Point, hz, fast, 0.3, 1.0), c = Run(level, Steady::Point, hz, slow, 0.5, 3);
      const Seen d = Run(level, Steady::Lens, hz, flick, 0.5, 3, 0.7);
      printf("%3.0f Hz level %d: at rest %4.1f px (lens %4.1f, %3d steps), lag fast %4.1f slow %4.1f, lens there after %3.0f ms\n",
             hz, level, a.range, z.range, z.steps, b.lag, c.lag, d.settled);
      if (level == 0) {
        check(a.range > 9, "off: the tremble stays");
      } else {
        check(a.range < before, "calmer than the level before");
        check(z.range <= a.range, "calmest for the magnifier");
        check(b.lag < 30, "keeps up with a fast hand");
        check(c.lag < 16, "keeps up with a slow one");
      }
      if (level == 2) {
        check(z.range < 1.5 && z.steps < 25, "medium: the magnifier rests");
        check(d.settled < 700, "medium: soon where it was pointed");
      }
      const Seen pen = Run(level, Steady::Pen, hz, still, 0.5, 4);
      const double w2 = Written(level, hz, 30, 2), w3 = Written(level, hz, 30, 3), big = Written(level, hz, 100, 2);
      printf("     pen: at rest %4.1f px, letters keep %.0f %% (2 a second), %.0f %% (3), large ones %.0f %%\n", pen.range, w2 * 100,
             w3 * 100, big * 100);
      check(w2 > 0.8 && w3 > 0.7 && big > 0.9, "the pen writes small letters");
      if (level) check(pen.range < 8, "... and trembles less");
      before = a.range;
    }
  }
  Steady s;
  s.Set(3, Steady::Lens, 1);
  s.Reset(10, 10);
  s.Next(960, 540, 7);
  check(s.PixelX() == 960 && s.PixelY() == 540, "put in the middle: there at once");
  printf("%s\n", bad ? "FAILED" : "PASSED");
  return bad != 0;
}
