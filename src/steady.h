// SPDX-License-Identifier: MIT
// Takes the tremble out of where the hand points. Nobody holds a remote still, and the magnifier enlarges that
// as well. What rests is held calm, what moves is followed closely: the faster it goes, or the further it is
// already away, the less is smoothed. No system calls, so it can be tested on its own.
#pragma once
#include <algorithm>
#include <cmath>

class Steady {
 public:
  enum Use { Point, Lens, Pen };  // the pen has to follow small letters, the magnifier has to be calmest
  // level: 0 off, 1 light, 2 medium, 3 strong. unit: how many pixels one of 1080 lines is on this screen.
  void Set(int level, Use use, double unit) {
    static const double calm[] = {0, 2.2, 1.0, 0.5}, band[] = {0, 6, 13, 24};
    static const double calmPen[] = {0, 6, 3.6, 2.4}, bandPen[] = {0, 4, 6, 8};
    level_ = level < 0 ? 0 : level > 3 ? 3 : level;
    calm_ = use == Pen ? calmPen[level_] : calm[level_] / (use == Lens ? 1.5 : 1);
    band_ = use == Pen ? bandPen[level_] : band[level_] * (use == Lens ? 1.3 : 1);
    unit_ = std::max(unit, 0.25);
  }
  void Reset(double x, double y) {
    x_ = rawX_ = x;
    y_ = rawY_ = y;
    vx_ = vy_ = 0;
    px_ = std::lround(x);
    py_ = std::lround(y);
  }
  void Next(double x, double y, double ms) {
    const double dx = x - rawX_, dy = y - rawY_;
    if (level_ == 0 || std::hypot(dx, dy) > kJump * unit_) return Reset(x, y);  // put there, not moved there
    rawX_ = x;
    rawY_ = y;
    const double dt = std::max(ms, 0.1) / 1000;
    // The speed with its direction: trembling goes to and fro and adds up to nothing.
    const double a = Part(kSpeedHz, dt);
    vx_ += a * (dx / dt - vx_);
    vy_ += a * (dy / dt - vy_);
    const double off = std::hypot(x - x_, y - y_) / unit_, speed = std::hypot(vx_, vy_) / unit_;
    const double b = Part(calm_ + kBySpeed * std::max(0.0, speed - kTremble) + kByWay * std::max(0.0, off - band_), dt);
    x_ += b * (x - x_);
    y_ += b * (y - y_);
    // Whole pixels, and not back and forth between two of them.
    if (std::fabs(x_ - double(px_)) > 0.65) px_ = std::lround(x_);
    if (std::fabs(y_ - double(py_)) > 0.65) py_ = std::lround(y_);
  }
  double X() const { return x_; }
  double Y() const { return y_; }
  long PixelX() const { return px_; }
  long PixelY() const { return py_; }

 private:
  static constexpr double kJump = 300, kSpeedHz = 1.5, kTremble = 35, kBySpeed = 0.014, kByWay = 0.45;
  static double Part(double hz, double dt) { return 1 - std::exp(-6.2831853 * hz * dt); }

  int level_ = 0;
  double calm_ = 0, band_ = 0, unit_ = 1;
  double x_ = 0, y_ = 0, rawX_ = 0, rawY_ = 0, vx_ = 0, vy_ = 0;
  long px_ = 0, py_ = 0;
};
