// SPDX-License-Identifier: MIT
// Finding the current slide in made-up pictures of a presenter view.
#include "../src/find_slide.h"

#include <chrono>
#include <cstdio>

using namespace slide;

static int g_bad = 0;
#define CHECK(x) \
  do { \
    if (!(x)) printf("FAIL line %d: %s\n", __LINE__, #x), ++g_bad; \
  } while (0)

static void Fill(Gray& g, int x0, int y0, int x1, int y1, int v) {
  for (int y = std::max(y0, 0); y < std::min(y1, g.h); ++y)
    for (int x = std::max(x0, 0); x < std::min(x1, g.w); ++x) g.At(x, y) = uint8_t(v);
}

// A slide with a title, lines of text and a picture. `n` makes another one of it.
static Gray Slide(int w, int h, int n, int back = 245, int ink = 40) {
  Gray g(w, h);
  Fill(g, 0, 0, w, h, back);
  Fill(g, w / 16, h / 12, w / 16 + w * (5 + n % 4) / 12, h / 6, ink);
  for (int i = 0; i < 5; ++i) {
    const int y = h * (30 + 12 * i) / 100, len = w * (20 + (i * 37 + n * 23) % 25) / 100;
    for (int x = w / 14; x < w / 14 + len; x += 14) Fill(g, x, y, x + 9, y + h / 40, ink + 20);
  }
  for (int y = h * 3 / 10; y < h * 8 / 10; ++y)
    for (int x = w * 6 / 10; x < w * 9 / 10; ++x) g.At(x, y) = uint8_t((x * (3 + n) / 9 + y * (2 + n) / 7) % 200 + 20);
  return g;
}

static void Paste(Gray& view, const Gray& s, const Box& part, const Box& at) {
  const Sums sums(s);
  for (int y = 0; y < at.h; ++y)
    for (int x = 0; x < at.w; ++x) {
      const int x0 = part.x + part.w * x / at.w, y0 = part.y + part.h * y / at.h;
      const int x1 = std::max(x0 + 1, part.x + part.w * (x + 1) / at.w), y1 = std::max(y0 + 1, part.y + part.h * (y + 1) / at.h);
      view.At(at.x + x, at.y + y) = uint8_t(sums.Mean(x0, y0, x1, y1) + .5f);
    }
}

static bool Near(const Box& a, const Box& b, int by = 2) {
  const bool same = std::abs(a.x - b.x) <= by && std::abs(a.y - b.y) <= by && std::abs(a.w - b.w) <= by && std::abs(a.h - b.h) <= by;
  if (!same) printf("      %d,%d %dx%d is not %d,%d %dx%d\n", a.x, a.y, a.w, a.h, b.x, b.y, b.w, b.h);
  return same;
}

static Box Timed(const Gray& view, const Gray& show, const Box& part) {
  const auto t = std::chrono::steady_clock::now();
  const Box b = Find(Sums(view), Sums(show), part);
  printf("%dx%d: %.0f ms\n", view.w, view.h, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count());
  return b;
}

int main() {
  const Gray show = Slide(1920, 1080, 1), next = Slide(1920, 1080, 2);
  const Box all{0, 0, 1920, 1080};
  {  // as measured in PowerPoint 16.0.20625: a window, and notes below
    Gray v(1278, 1360);
    Fill(v, 0, 0, v.w, v.h, 26);
    const Box at{20, 123, 567, 319};
    Paste(v, show, all, at);
    Paste(v, next, all, {640, 123, 400, 225});
    for (int i = 0; i < 20; ++i) Fill(v, 640, 420 + 40 * i, 1000 + 13 * (i % 5), 436 + 40 * i, 220);
    CHECK(Near(Timed(v, show, all), at));
    CHECK(StillThere(Sums(v), at, Sums(show), all) == Check::Same);
    CHECK(StillThere(Sums(v), at, Sums(next), all) == Check::Other);
    CHECK(StillThere(Sums(v), {40, 123, 567, 319}, Sums(show), all) == Check::Other);
    CHECK(StillThere(Sums(v), {900, 123, 567, 319}, Sums(show), all) == Check::Other);
    CHECK(StillThere(Sums(v), at, Sums(show), {0, 0, show.w + 1, show.h}) == Check::Other);  // the show was larger then
    // Nothing like it there.
    CHECK(Timed(v, Slide(1920, 1080, 3, 20, 230), all).Empty());
    // One colour: no search, and what was found before may stay.
    Gray black(1920, 1080);
    CHECK(Timed(v, black, all).Empty());
    CHECK(StillThere(Sums(v), at, Sums(black), all) == Check::Unclear);
  }
  {  // full screen, and the next slide is the same one
    Gray v(2560, 1440);
    Fill(v, 0, 0, v.w, v.h, 26);
    const Box at{30, 150, 1640, 923};
    Paste(v, show, all, at);
    Paste(v, show, all, {1750, 150, 760, 428});
    CHECK(Near(Timed(v, show, all), at));
  }
  {  // a dark slide, as dark as what is around it
    const Gray dark = Slide(1920, 1080, 1, 26, 210);
    Gray v(1900, 1000);
    Fill(v, 0, 0, v.w, v.h, 26);
    const Box at{25, 130, 1011, 569};
    Paste(v, dark, all, at);
    Paste(v, next, all, {1200, 130, 600, 338});
    CHECK(Near(Timed(v, dark, all), at));
  }
  {  // 4:3 on a wide screen: bars in the show, none in the presenter view
    Gray s(1920, 1080);
    const Box part{240, 0, 1440, 1080};
    Paste(s, Slide(1440, 1080, 4), {0, 0, 1440, 1080}, part);
    CHECK(Near(WithoutBars(s), part));
    Gray v(1278, 1000);
    Fill(v, 0, 0, v.w, v.h, 26);
    const Box at{20, 123, 560, 420};
    Paste(v, s, part, at);
    CHECK(Near(Timed(v, s, WithoutBars(s)), at));
    CHECK(Near(WithoutBars(show), all, 0));
  }
  printf(g_bad ? "%d failed\n" : "all good\n", g_bad);
  return g_bad != 0;
}
