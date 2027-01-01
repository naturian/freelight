// SPDX-License-Identifier: MIT
// The pixels of the laser dot, the pen, the ink and the lens, for macOS and Linux: the arithmetic of
// raster.cpp, which itself needs Windows bitmaps. Change both together. (The tests on a Mac compare them.)
// Everything is in premultiplied 0xAARRGGBB pixels, top row first. Only arithmetic, no system calls.
#pragma once
#include "look.h"

inline uint32_t Premul(uint32_t rgb, int a) {
  if (a <= 0) return 0;
  a = std::min(a, 255);
  auto ch = [&](int sh) { return (((rgb >> sh) & 255) * uint32_t(a) + 127) / 255 << sh; };
  return uint32_t(a) << 24 | ch(16) | ch(8) | ch(0);
}

inline uint32_t Over(uint32_t top, uint32_t bottom) {
  const uint32_t inv = 255 - (top >> 24);
  auto ch = [&](int sh) {
    return std::min(((top >> sh) & 255) + (((bottom >> sh) & 255) * inv + 127) / 255, 255u) << sh;
  };
  return ch(24) | ch(16) | ch(8) | ch(0);
}

// -------------------------------------------------------------------------- laser dot and pen tip
struct DotShape {
  float radius = 0;
  uint32_t rgb = 0;
  bool glow = false, outline = false;
  float Halo() const { return glow ? radius * 3.2f : radius + (outline ? 2.5f : 1.0f); }
  int Side() const { return int(std::ceil(Halo() * 2.f)) + 4; }
};

inline DotShape DotFor(const OverlayParams& p, bool pen, float scale) {
  if (pen) return {std::max(2.f, float(p.penWidth) * scale * 0.5f + 1.f), p.penColor, false, true};
  return {float(p.laserSize) * scale, p.laserColor, true, false};
}

// Fills Side() x Side() pixels.
inline void DrawDot(uint32_t* px, const DotShape& s) {
  const int size = s.Side();
  const float halo = s.Halo(), radius = s.radius, c = float(size) * 0.5f;
  const float rgb[3] = {float((s.rgb >> 16) & 255) / 255.f, float((s.rgb >> 8) & 255) / 255.f, float(s.rgb & 255) / 255.f};
  const float white[3] = {1.f, 1.f, 1.f};
  float core[3];  // bright: mixed with white
  for (int i = 0; i < 3; ++i) core[i] = rgb[i] + (1 - rgb[i]) * 0.72f;
  for (int y = 0; y < size; ++y)
    for (int x = 0; x < size; ++x) {
      const float dx = float(x) + 0.5f - c, dy = float(y) + 0.5f - c;
      const float d = std::sqrt(dx * dx + dy * dy);
      float A = 0, C[3] = {};
      auto over = [&](float a, const float* col) {
        if (a <= 0) return;
        for (int i = 0; i < 3; ++i) C[i] = col[i] * a + C[i] * (1 - a);
        A = a + A * (1 - a);
      };
      if (s.glow) {
        const float t = d / halo;
        float a = 0;
        if (t < 0.5f) a = 0.58f + (0.26f - 0.58f) * (t / 0.5f);
        else if (t < 1.f) a = 0.26f * (1.f - (t - 0.5f) / 0.5f);
        over(a, rgb);
      }
      if (s.outline) over(Clamp(radius + 1.8f + 0.5f - d, 0.f, 1.f) * 0.92f, white);
      over(Clamp(radius + 0.5f - d, 0.f, 1.f) * 0.96f, rgb);
      if (s.glow) over(Clamp(radius * 0.38f + 0.5f - d, 0.f, 1.f) * 0.98f, core);
      auto to8 = [](float v) { return uint32_t(Clamp(v, 0.f, 1.f) * 255.f + 0.5f); };
      const uint32_t a8 = to8(A);
      px[size_t(y) * size_t(size) + size_t(x)] = a8 ? a8 << 24 | to8(C[0]) << 16 | to8(C[1]) << 8 | to8(C[2]) : 0;
    }
}

// -------------------------------------------------------------------------- magnifier
struct LensShape {
  Outline glass;  // what the picture covers
  int ring = 0, shadow = 0;
  int W() const { return 2 * (glass.halfW + ring + shadow) + 4; }  // even: the middle is between pixels
  int H() const { return 2 * (glass.halfH + ring + shadow) + 4; }
  // How much of the pixel in this place, from the middle, the picture covers. 0..1
  float Cover(float x, float y) const { return Clamp(0.5f - FarFrom(x, y, float(glass.halfW), float(glass.halfH), float(glass.corner)), 0.f, 1.f); }
};

inline LensShape LensFor(const OverlayParams& p, float scale) {
  return {OutlineFor(p.lensForm, p.lensRatio, Clamp(int(float(p.lensRadius) * scale + 0.5f), 40, 900), scale), std::max(2, int(2.5f * scale + 0.5f)),
          int(16 * scale + 0.5f)};
}

// The shadow and a white plate. The picture covers all of the plate but its edge, which is the ring.
inline void DrawLensFrame(uint32_t* px, const LensShape& s) {
  const int w = s.W(), h = s.H();
  const float cx = float(w) * 0.5f, cy = float(h) * 0.5f, shadow = float(s.shadow);
  const auto outside = [&s](float x, float y) {
    return FarFrom(x, y, float(s.glass.halfW + s.ring), float(s.glass.halfH + s.ring), float(s.glass.corner + s.ring));
  };
  const float below = shadow * 0.18f;  // light from above
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const float dx = float(x) + 0.5f - cx, dy = float(y) + 0.5f - cy;
      uint32_t p = 0;
      if (s.shadow > 0) {
        const float t = Clamp(1.f - outside(dx, dy - below) / shadow, 0.f, 1.f);
        p = Premul(0x000000, int(0.34f * t * t * 255.f));
      }
      const float ring = Clamp(0.5f - outside(dx, dy), 0.f, 1.f);
      if (ring > 0) p = Over(Premul(0xFFFFFF, int(ring * 255.f + 0.5f)), p);
      px[size_t(y) * size_t(w) + size_t(x)] = p;
    }
}

// -------------------------------------------------------------------------- ink
// A piece of a stroke with round ends, in a bitmap of w x h pixels. The stronger alpha wins, so
// overlapping pieces do not get darker. False: it does not touch this bitmap.
inline bool DrawInk(uint32_t* px, int w, int h, float x0, float y0, float x1, float y1, float halfW, uint32_t rgb) {
  const float pad = halfW + 1.5f;
  const int bx0 = std::max(int(std::floor(std::min(x0, x1) - pad)), 0);
  const int by0 = std::max(int(std::floor(std::min(y0, y1) - pad)), 0);
  const int bx1 = std::min(int(std::ceil(std::max(x0, x1) + pad)), w);
  const int by1 = std::min(int(std::ceil(std::max(y0, y1) + pad)), h);
  const float vx = x1 - x0, vy = y1 - y0, len2 = vx * vx + vy * vy;
  bool any = false;
  for (int y = by0; y < by1; ++y) {
    uint32_t* row = px + size_t(y) * size_t(w);
    const float py = float(y) + 0.5f;
    for (int x = bx0; x < bx1; ++x) {
      const float px_ = float(x) + 0.5f;
      const float t = len2 > 1e-6f ? Clamp(((px_ - x0) * vx + (py - y0) * vy) / len2, 0.f, 1.f) : 0.f;
      const float qx = px_ - (x0 + t * vx), qy = py - (y0 + t * vy);
      const int a = int(Clamp(halfW + 0.5f - std::sqrt(qx * qx + qy * qy), 0.f, 1.f) * 255.f + 0.5f);
      if (uint32_t(a) > row[x] >> 24) row[x] = Premul(rgb, a), any = true;
    }
  }
  return any;
}

// Turns pointer positions into smooth lines, as on Windows: curves through the middles between them.
// Works in points; scale (pixels per point) only decides how fine the pieces are.
class PenStroke {
 public:
  struct Point {
    double x = 0, y = 0;
  };
  template <class Line>  // void(Point from, Point to)
  void Add(Point q, double scale, Line&& line) {
    if (n_ && std::fabs(p_[n_ - 1].x - q.x) * scale < 0.5 && std::fabs(p_[n_ - 1].y - q.y) * scale < 0.5) return;
    if (n_ == 3) p_[0] = p_[1], p_[1] = p_[2], n_ = 2;
    p_[n_++] = q;
    if (n_ == 1) line(q, q);
    else if (n_ == 2) line(p_[0], Mid(p_[0], p_[1]));
    else Curve(Mid(p_[0], p_[1]), p_[1], Mid(p_[1], p_[2]), scale, line);
  }
  template <class Line>
  void End(Line&& line) {
    if (n_ >= 2) line(Mid(p_[n_ - 2], p_[n_ - 1]), p_[n_ - 1]);
    n_ = 0;
  }

 private:
  static Point Mid(Point a, Point b) { return {(a.x + b.x) / 2, (a.y + b.y) / 2}; }
  template <class Line>
  static void Curve(Point a, Point c, Point b, double scale, Line& line) {
    const double len = (std::hypot(c.x - a.x, c.y - a.y) + std::hypot(b.x - c.x, b.y - c.y)) * scale;
    const int steps = Clamp(int(len / 2.5), 1, 64);
    Point prev = a;
    for (int i = 1; i <= steps; ++i) {
      const double t = double(i) / steps, u = 1 - t;
      const Point p{u * u * a.x + 2 * u * t * c.x + t * t * b.x, u * u * a.y + 2 * u * t * c.y + t * t * b.y};
      line(prev, p);
      prev = p;
    }
  }
  Point p_[3];  // the last ones
  int n_ = 0;
};
