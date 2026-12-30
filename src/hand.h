// SPDX-License-Identifier: MIT
// Where the effects are on macOS and Linux: at the pointer, but without the tremble (steady.h). Other than on Windows, positions are on
// the map of all screens, not in pixels, and there may be no frames at all while nothing moves: so this also says whether the effects are
// still on their way to where the pointer rests. No system calls. GNOME has its own, linux/gnome-extension/steady.js: change both together.
#pragma once
#include <utility>

#include "look.h"
#include "steady.h"

class Hand {
 public:
  struct Point {
    double x = 0, y = 0;  // on the map
  };

  // Once per frame. height: of the screen with the pointer. way: where the pointer was since the last frame, if the pen is down.
  // Returns the same without the tremble, for the line of the pen. The last one is where the effects are.
  std::vector<Point> Frame(double now, Effect e, int level, double height, std::vector<Point> way, Point pointer) {
    double ms = now - std::exchange(last_, now);
    const bool was = std::exchange(on_, e != Effect::None);
    const bool begins = on_ ? !was : ms > 50;  // what fades out goes on as before
    pen_ = e == Effect::Draw;
    fresh_ = level == 0 || begins;
    steady_.Set(level, e == Effect::Magnifier ? Steady::Lens : pen_ ? Steady::Pen : Steady::Point, height / 1080);
    way.push_back(pointer);
    if (begins) {
      steady_.Reset(pointer.x, pointer.y);
      raw_ = pointer;
      return {pointer};
    }
    // A break: the hand has rested where it was, and only now goes on.
    if (ms > 50) steady_.Next(raw_.x, raw_.y, ms - 16), ms = 16;
    for (Point& p : way) {
      steady_.Next(p.x, p.y, ms / double(way.size()));
      p = At();
    }
    raw_ = pointer;
    return way;
  }
  Point At() const { return {steady_.X(), steady_.Y()}; }

  // After Frame: the whole pixel on this screen, and not back and forth between two of them. to(Point): in its pixels.
  template <class To>
  Point Pixel(int screen, To&& to) {
    const Point is = to(At()), end = to(raw_);
    const auto off = [](double a, double b) { return std::fabs(a - b) > 0.65; };
    const bool fresh = std::exchange(screen_, screen) != screen || fresh_;
    if (fresh || off(is.x, px_.x)) px_.x = std::floor(is.x + 0.5);
    if (fresh || off(is.y, px_.y)) px_.y = std::floor(is.y + 0.5);
    settling_ = on_ && (off(end.x, px_.x) || off(end.y, px_.y) || (pen_ && std::hypot(end.x - is.x, end.y - is.y) >= 0.5));
    return px_;
  }
  // Would another frame still change something, though the pointer rests?
  bool Settling() const { return settling_; }

 private:
  Steady steady_;
  Point raw_, px_;
  double last_ = 0;
  int screen_ = -1;
  bool on_ = false, pen_ = false, fresh_ = true, settling_ = false;
};
