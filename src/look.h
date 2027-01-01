// SPDX-License-Identifier: MIT
// How the effects look: sizes, soft edges and fade times, in one place for every desktop.
// Only arithmetic, no system calls.
#pragma once
#include "common.h"
#include "settings.h"

struct OverlayParams {
  int spotRadius = 190, dimPercent = 72, softness = 30, squareWidth = 560;
  int zoomTenths = 25, lensRadius = 170, laserSize = 14, penWidth = 6;
  uint32_t laserColor = 0xFF2E2E, penColor = 0xFF3B30;
  int steady = 2;
  int live = 0;  // the magnifier
  int spotForm = 0, lensForm = 0, spotRatio = 20, lensRatio = 20;
  static OverlayParams From(const Settings& s) {
    OverlayParams p;
    p.spotRadius = s.spotRadius;
    p.dimPercent = s.dimPercent;
    p.softness = s.softness;
    p.squareWidth = s.squareWidth;
    p.zoomTenths = s.zoomTenths;
    p.lensRadius = s.lensRadius;
    p.laserSize = s.laserSize;
    p.penWidth = s.penWidth;
    p.laserColor = s.laserColor;
    p.penColor = s.penColor;
    p.steady = s.steady;
    p.live = s.liveLens;
    p.spotForm = s.spotForm;
    p.lensForm = s.lensForm;
    p.spotRatio = s.spotRatio;
    p.lensRatio = s.lensRatio;
    return p;
  }
  bool operator==(const OverlayParams& o) const { return memcmp(this, &o, sizeof o) == 0; }
};

constexpr float kFadeInMs = 90.f;
constexpr float kFadeOutMs = 150.f;

// One step of a fade: `alpha` moves evenly towards `target`. What is shown is Smooth01 of it.
inline float FadeStep(float alpha, float target, float dtMs) {
  if (target > alpha) return std::min(target, alpha + dtMs / kFadeInMs);
  if (target < alpha) return std::max(target, alpha - dtMs / kFadeOutMs);
  return alpha;
}

inline float Smooth01(float t) {
  t = Clamp(t, 0.f, 1.f);
  return t * t * (3.f - 2.f * t);
}

// Scale every channel of a premultiplied pixel by c (0..1).
inline uint32_t ScalePx(uint32_t p, float c) {
  if (c <= 0.f) return 0;
  if (c >= 1.f) return p;
  uint32_t k = uint32_t(c * 256.f + 0.5f);
  uint32_t a = ((p >> 24) * k) >> 8, r = (((p >> 16) & 255) * k) >> 8;
  uint32_t g = (((p >> 8) & 255) * k) >> 8, b = ((p & 255) * k) >> 8;
  return (a << 24) | (r << 16) | (g << 8) | b;
}

// How dark the screen around the circle gets, 0..255.
inline int DimAlpha(const OverlayParams& p) { return p.dimPercent * 255 / 100; }

// The outline of an effect, in pixels: a rounded rectangle. A circle is halfW == halfH == corner.
struct Outline {
  int halfW = 0, halfH = 0, corner = 0;
};
constexpr float kFormCorner = 18;  // units of the settings

// size: half the width of the round one, and of a square. A wider one has the same area. ratio: tenths.
inline Outline OutlineFor(int form, int ratio, int size, float scale) {
  if (form != int(Form::Angular)) return {size, size, size};
  const float wide = std::sqrt(float(ratio) / 10.f);
  Outline o{int(float(size) * wide + 0.5f), int(float(size) / wide + 0.5f), int(kFormCorner * scale + 0.5f)};
  o.corner = std::min({o.corner, o.halfW, o.halfH});
  return o;
}

// How far a point is outside of a rounded rectangle, < 0: inside. x, y: from its middle.
inline float FarFrom(float x, float y, float halfW, float halfH, float corner) {
  const float qx = std::fabs(x) - (halfW - corner), qy = std::fabs(y) - (halfH - corner);
  if (qx <= 0.f || qy <= 0.f) return std::max(qx, qy) - corner;
  return std::sqrt(qx * qx + qy * qy) - corner;
}

// The clear shape in the dimmed screen, in pixels: a rounded rectangle. A circle is
// halfW == halfH == corner. The dimming fades in over the outer `feather` pixels.
struct HoleShape {
  int halfW = 0, halfH = 0, corner = 0, feather = 0;
};

// Spotlight, or squarelight (rect). scale: pixels per unit of the settings.
inline HoleShape HoleFor(const OverlayParams& p, bool rect, float scale) {
  HoleShape h;
  if (!rect) {
    const Outline o = OutlineFor(p.spotForm, p.spotRatio, Clamp(int(p.spotRadius * scale + 0.5f), 20, 1100), scale);
    h.halfW = o.halfW, h.halfH = o.halfH, h.corner = o.corner;
    h.feather = int(std::min(h.halfW, h.halfH) * (p.softness / 100.f) * 0.45f);
  } else {
    h.halfW = Clamp(int(p.squareWidth * scale * 0.5f + 0.5f), 40, 1400);
    h.halfH = Clamp(int(h.halfW * 0.5625f + 0.5f), 24, 1000);
    h.corner = int(18 * scale + 0.5f);
    h.feather = int(std::min(h.halfW, h.halfH) * (p.softness / 100.f) * 0.35f);
  }
  return h;
}

// An area that is drawn, from one corner to the other, in pixels. The first corner stays exactly where it is, and it is never
// smaller than a finger's width. x, y: its middle. The sides are even, so that is between two pixels.
struct AreaHole {
  HoleShape shape;
  int x = 0, y = 0;
};
constexpr float kAreaLeast = 12, kAreaCorner = 18, kAreaFeather = 56;  // units of the settings

struct AreaLook {
  int least = 0, corner = 0, feather = 0;
};
inline AreaLook AreaLookFor(const OverlayParams& p, float scale) {
  return {std::max(int(kAreaLeast * scale + 0.5f), 2), int(kAreaCorner * scale + 0.5f), int(kAreaFeather * scale * p.softness / 100.f)};
}

// (Again in linux/gnome-extension/effects.js.)
inline AreaHole HoleForArea(const OverlayParams& p, int x0, int y0, int x1, int y1, float scale) {
  const AreaLook l = AreaLookFor(p, scale);
  AreaHole a;
  a.shape.halfW = std::max((std::abs(x1 - x0) + 1) / 2, l.least);
  a.shape.halfH = std::max((std::abs(y1 - y0) + 1) / 2, l.least);
  a.x = x1 < x0 ? x0 - a.shape.halfW : x0 + a.shape.halfW;
  a.y = y1 < y0 ? y0 - a.shape.halfH : y0 + a.shape.halfH;
  const int inner = std::min(a.shape.halfW, a.shape.halfH);
  a.shape.corner = std::min(l.corner, inner);
  a.shape.feather = std::min(l.feather, inner * 2 / 3);
  return a;
}

// Along the straight edges every pixel is like the one beside it. So a small tile does for an area of any size: its
// corners as they are, and the pixels in its middle again and again.
inline HoleShape SmallHole(HoleShape h) {
  const int m = std::max(h.corner, h.feather) + 1;
  h.halfW = std::min(h.halfW, m);
  h.halfH = std::min(h.halfH, m);
  return h;
}
// Which pixel of the small tile belongs to this one of the large one. Sizes of the whole tiles.
inline int SmallAt(int i, int large, int small) {
  return i < small / 2 ? i : i >= large - small / 2 ? i - (large - small) : small / 2;
}

// Where the area is, on the map of all screens: what Area says, one frame after the other.
class AreaCorners {
 public:
  struct Point {
    double x = 0, y = 0;
  };
  void Set(Area a) {
    if (a == Area::Drag) begun_ = false;
    is_ = a;
  }
  bool On() const { return is_ != Area::None; }
  void Frame(Point p) {
    if (!begun_) from_ = p;
    if (!begun_ || is_ == Area::Drag) to_ = p;
    begun_ = true;
  }
  void Forget() { begun_ = false; }
  Point From() const { return from_; }  // its screen is the one that is dimmed
  Point To() const { return to_; }      // may be on another one: the area ends at the edge then

 private:
  Area is_ = Area::None;
  bool begun_ = false;
  Point from_, to_;
};

// The hole is drawn into a tile a little larger than itself. Both sides are even.
constexpr int kHolePad = 2;
inline int HoleTileW(const HoleShape& h) { return 2 * h.halfW + 2 * kHolePad; }
inline int HoleTileH(const HoleShape& h) { return 2 * h.halfH + 2 * kHolePad; }

// Fills a tile (HoleTileW x HoleTileH premultiplied 0xAARRGGBB pixels): dimPx outside the shape,
// clear inside.
inline void DrawHoleTile(uint32_t* px, const HoleShape& h, uint32_t dimPx) {
  const int tw = HoleTileW(h), th = HoleTileH(h);
  const float cx = tw * 0.5f, cy = th * 0.5f;
  const float r = float(std::min({h.corner, h.halfW, h.halfH}));
  const float bx = float(h.halfW) - r, by = float(h.halfH) - r;
  const float f = float(std::max(h.feather, 0));
  // The shape is symmetric: compute the bottom-right quadrant and mirror it.
  const int qw = tw / 2, qh = th / 2;
  for (int y = qh; y < th; ++y) {
    uint32_t* row = px + size_t(y) * tw;
    uint32_t* mrow = px + size_t(th - 1 - y) * tw;
    const float qy = (y + 0.5f - cy) - by;
    for (int x = qw; x < tw; ++x) {
      const float qx = (x + 0.5f - cx) - bx;
      const float ox = std::max(qx, 0.f), oy = std::max(qy, 0.f);
      const float d = std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.f) - r;
      float c;  // how much dim covers this pixel
      if (f < 1.f)
        c = Clamp(d + 0.5f, 0.f, 1.f);
      else
        c = Smooth01((d + f) / f);
      const uint32_t v = ScalePx(dimPx, c);
      row[x] = v;
      row[tw - 1 - x] = v;
      mrow[x] = v;
      mrow[tw - 1 - x] = v;
    }
  }
}
