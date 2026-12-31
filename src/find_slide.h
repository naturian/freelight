// SPDX-License-Identifier: MIT
// Finds the current slide in PowerPoint's presenter view. PowerPoint tells nobody where it is (no window, no accessible element), so
// the presenter view is searched for a smaller copy of what the show looks like. Only arithmetic, no system calls.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace slide {

struct Gray {
  int w = 0, h = 0;
  std::vector<uint8_t> px;
  Gray() = default;
  Gray(int width, int height) : w(width), h(height), px(size_t(width) * size_t(height)) {}
  uint8_t& At(int x, int y) { return px[size_t(y) * size_t(w) + size_t(x)]; }
  uint8_t At(int x, int y) const { return px[size_t(y) * size_t(w) + size_t(x)]; }
};

struct Box {
  int x = 0, y = 0, w = 0, h = 0;
  bool Empty() const { return w <= 0 || h <= 0; }
};

// The sum of any rectangle in four reads.
class Sums {
 public:
  explicit Sums(const Gray& g) : w_(g.w), h_(g.h), s_(size_t(g.w + 1) * size_t(g.h + 1)) {
    for (int y = 0; y < h_; ++y) {
      uint32_t row = 0;
      for (int x = 0; x < w_; ++x) {
        row += g.At(x, y);
        s_[I(x + 1, y + 1)] = s_[I(x + 1, y)] + row;
      }
    }
  }
  int W() const { return w_; }
  int H() const { return h_; }
  // The mean of [x0, x1) x [y0, y1), which must not be empty and lie inside. (Differences are right even after an overflow.)
  float Mean(int x0, int y0, int x1, int y1) const {
    const uint32_t sum = s_[I(x1, y1)] - s_[I(x0, y1)] - s_[I(x1, y0)] + s_[I(x0, y0)];
    return float(sum) / float((x1 - x0) * (y1 - y0));
  }

 private:
  size_t I(int x, int y) const { return size_t(y) * size_t(w_ + 1) + size_t(x); }
  int w_, h_;
  std::vector<uint32_t> s_;
};

// What a picture looks like from far away.
struct Look {
  int across = 0, down = 0;
  std::vector<float> cell;
  float contrast = 0;  // how far the cells are from their mean, on average
};

inline Look LookOf(const Sums& s, const Box& b, int across, int down) {
  Look l{across, down, std::vector<float>(size_t(across * down)), 0};
  float mean = 0;
  for (int j = 0; j < down; ++j)
    for (int i = 0; i < across; ++i) {
      const float v = s.Mean(b.x + b.w * i / across, b.y + b.h * j / down, b.x + b.w * (i + 1) / across, b.y + b.h * (j + 1) / down);
      l.cell[size_t(j * across + i)] = v;
      mean += v;
    }
  mean /= float(across * down);
  for (float v : l.cell) l.contrast += std::fabs(v - mean);
  l.contrast /= float(across * down);
  return l;
}

// How different this part of a picture looks, 0..255. Gives up above `enough`.
inline float Difference(const Sums& s, const Box& b, const Look& l, float enough = 1e9f) {
  const float limit = enough * float(l.across * l.down);
  float sum = 0;
  for (int j = 0; j < l.down; ++j) {
    const int y0 = b.y + b.h * j / l.down, y1 = b.y + b.h * (j + 1) / l.down;
    for (int i = 0; i < l.across; ++i)
      sum += std::fabs(s.Mean(b.x + b.w * i / l.across, y0, b.x + b.w * (i + 1) / l.across, y1) - l.cell[size_t(j * l.across + i)]);
    if (sum > limit) return 1e9f;
  }
  return sum / float(l.across * l.down);
}

constexpr int kAcross = 32, kDown = 18, kSmallest = 160;  // cells, and the narrowest slide worth a search
constexpr float kFlat = 4.f;                             // less contrast: any grey area would do

inline bool Alike(float difference, const Look& l) { return difference < 1.5f + 0.12f * l.contrast; }

// The part of the show that is not a black bar: a 4:3 slide on a wide screen has them, the presenter view shows it without.
// Bars are as wide on both sides, else it is a dark slide.
inline Box WithoutBars(const Gray& g) {
  const auto dark = [&](int x0, int y0, int x1, int y1) {
    for (int y = y0; y < y1; ++y)
      for (int x = x0; x < x1; ++x)
        if (g.At(x, y) > 3) return false;
    return true;
  };
  int l = 0, r = 0, t = 0, b = 0;
  while (l < g.w / 3 && dark(l, 0, l + 1, g.h)) ++l;
  while (r < g.w / 3 && dark(g.w - 1 - r, 0, g.w - r, g.h)) ++r;
  while (t < g.h / 3 && dark(0, t, g.w, t + 1)) ++t;
  while (b < g.h / 3 && dark(0, g.h - 1 - b, g.w, g.h - b)) ++b;
  Box all{0, 0, g.w, g.h};
  if (l > 2 && std::abs(l - r) <= 2 && l < g.w / 3) all.x = l, all.w = g.w - l - r;
  if (t > 2 && std::abs(t - b) <= 2 && t < g.h / 3) all.y = t, all.h = g.h - t - b;
  return all;
}

enum class Check { Same, Other, Unclear };

// Is the slide still there? Unclear: the show is of one colour just now.
inline Check StillThere(const Sums& view, const Box& at, const Sums& show, const Box& part) {
  // Either picture may have another size than when it was found.
  const auto in = [](const Box& b, const Sums& s) { return !b.Empty() && b.x >= 0 && b.y >= 0 && b.x + b.w <= s.W() && b.y + b.h <= s.H(); };
  if (!in(at, view) || !in(part, show)) return Check::Other;
  const Look l = LookOf(show, part, kAcross, kDown);
  if (l.contrast < kFlat) return Check::Unclear;
  return Alike(Difference(view, at, l), l) ? Check::Same : Check::Other;
}

// Where in the presenter view this part of the show is to be seen. Empty: nowhere. The next slide may look much the same; of those
// that fit about as well, the largest is the current one.
inline Box Find(const Sums& view, const Sums& show, const Box& part) {
  const Look fine = LookOf(show, part, kAcross, kDown), rough = LookOf(show, part, 16, 9);
  if (part.Empty() || fine.contrast < kFlat || view.W() < kSmallest || view.H() < kSmallest / 2) return {};
  const auto box = [&](int x, int y, int w) { return Box{x, y, w, int(std::lround(double(w) * part.h / part.w))}; };
  const auto inside = [&](const Box& b) { return b.x >= 0 && b.y >= 0 && b.w >= kSmallest && b.h >= kDown && b.x + b.w <= view.W() && b.y + b.h <= view.H(); };

  struct Hit {
    Box b;
    float d;
  };
  // Coarse: the best place for each width.
  std::vector<Hit> hits;
  for (int w = kSmallest; w <= view.W(); w += std::max(4, w / 40)) {
    const int step = std::max(4, w / 50);
    Hit best{{}, 40.f};
    for (int y = 0; inside(box(0, y, w)); y += step)
      for (int x = 0; x + w <= view.W(); x += step) {
        const float d = Difference(view, box(x, y, w), rough, best.d);
        if (d < best.d) best = {box(x, y, w), d};
      }
    if (!best.b.Empty()) hits.push_back(best);
  }
  std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.d < b.d; });
  if (hits.size() > 12) hits.resize(12);

  // Fine: down to the pixel.
  for (Hit& h : hits) {
    h.d = Difference(view, h.b, fine);
    for (int step = std::max(4, h.b.w / 40); step >= 1; step /= 2)
      for (bool better = true; better;) {
        better = false;
        const Box at = h.b;
        for (int dw = -1; dw <= 1; ++dw)
          for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
              const Box b = box(at.x + dx * step, at.y + dy * step, at.w + dw * step);
              if (!inside(b)) continue;
              const float d = Difference(view, b, fine, h.d);
              if (d < h.d) h = {b, d}, better = true;
            }
      }
  }
  float least = 1e9f;
  for (const Hit& h : hits) least = std::min(least, h.d);
  Hit found{{}, 0};
  for (const Hit& h : hits)
    if (Alike(h.d, fine) && h.d <= least * 1.5f + 1.f && (h.b.w > found.b.w * 11 / 10 || (h.b.w * 11 / 10 >= found.b.w && h.d < found.d))) found = h;
  return found.b;
}

}  // namespace slide
