// SPDX-License-Identifier: MIT
// The effects in the presenter view, for macOS and Linux: which window that is, when to look for the slide in it, and where it is.
// No system calls. (Windows has its own way, src/presenter_view.*.) All on one thread, but LookForSlide, which takes a while.
#pragma once
#include "find_slide.h"
#include "rules.h"

// A rectangle of the desktop, in its units, y downwards.
struct SlideRect {
  double x = 0, y = 0, w = 0, h = 0;
  bool Has(double px, double py) const { return px >= x && px < x + w && py >= y && py < y + h; }
  bool operator==(const SlideRect& o) const { return x == o.x && y == o.y && w == o.w && h == o.h; }
};

// The window with the presenter view while the audience sees this screen: of the program that shows, on another screen. -1: none.
int PresenterWindow(const std::vector<WindowBox>& windows, const std::vector<DisplayBox>& screens, int show);
// Nothing but us lies on this point of the window.
bool WindowVisible(const std::vector<WindowBox>& windows, int window, double x, double y);

// The slide, in fractions of the window, and the part of the show it is, in fractions of the screen: without black bars.
struct SlideFound {
  bool ok = false;
  SlideRect slide, part;
};
// The pictures of the window and of the show's screen. before: where it was, if that is known.
SlideFound LookForSlide(const slide::Gray& window, const slide::Gray& show, const SlideFound& before);

class SlideWatch {
 public:
  // The windows and screens as they are now, and the screen with the effect.
  void Update(const std::vector<WindowBox>& windows, const std::vector<DisplayBox>& screens, int show);
  void Reset() { *this = SlideWatch(number_ + 1); }

  // Time for a look? Then take pictures of Window() and of the screen Show(), and give what LookForSlide says to Came.
  bool Wants(double now) const { return view_ >= 0 && !busy_ && now >= next_; }
  int Began() { return busy_ = true, number_; }
  void Came(int number, const SlideFound& f, double now);
  // No pictures: not allowed, or it went wrong.
  void Failed(int number, double now) { Came(number, {}, now); }

  int Show() const { return show_; }      // the screen of the audience
  int Screen() const { return screen_; }  // the one of the presenter
  const SlideRect& Window() const { return window_; }
  const SlideFound& Found() const { return found_; }

  // Both on the desktop. False: not found (yet), or something lies on it.
  bool Where(SlideRect* slide, SlideRect* show) const;

 private:
  explicit SlideWatch(int number) : number_(number) {}

 public:
  SlideWatch() = default;

 private:
  int number_ = 0;  // answers to older questions are void
  int view_ = -1, show_ = -1, screen_ = -1;
  SlideRect window_, audience_;
  SlideFound found_;
  bool visible_ = false, busy_ = false;
  int misses_ = 0;
  double next_ = 0;
};
