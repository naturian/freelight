// SPDX-License-Identifier: MIT
#ifndef _WIN32
#include "slide_watch.h"

int PresenterWindow(const std::vector<WindowBox>& windows, const std::vector<DisplayBox>& screens, int show) {
  if (show < 0 || size_t(show) >= screens.size() || screens.size() < 2) return -1;
  const DisplayBox& s = screens[size_t(show)];
  if (!OnShow(windows, screens, s.x + s.w / 2, s.y + s.h / 2)) return -1;
  for (size_t i = 0; i < windows.size(); ++i) {
    const WindowBox& w = windows[i];
    if (!w.shows || w.own || w.layer < 0 || w.alpha < 0.05 || w.w < 300 || w.h < 200) continue;
    const int on = DisplayAt(screens, w.x + w.w / 2, w.y + w.h / 2);
    if (on >= 0 && on != show) return int(i);
  }
  return -1;
}

bool WindowVisible(const std::vector<WindowBox>& windows, int window, double x, double y) {
  for (size_t i = 0; i < windows.size(); ++i) {
    const WindowBox& w = windows[i];
    if (w.own || w.alpha < 0.05 || w.layer < 0 || x < w.x || x >= w.x + w.w || y < w.y || y >= w.y + w.h) continue;
    return int(i) == window;
  }
  return false;
}

SlideFound LookForSlide(const slide::Gray& window, const slide::Gray& show, const SlideFound& before) {
  if (window.w <= 0 || window.h <= 0 || show.w <= 0 || show.h <= 0) return {};
  const slide::Sums view(window), there(show);
  const auto pixels = [](const SlideRect& r, const slide::Gray& g) {
    return slide::Box{int(std::lround(r.x * g.w)), int(std::lround(r.y * g.h)), int(std::lround(r.w * g.w)), int(std::lround(r.h * g.h))};
  };
  const auto fractions = [](const slide::Box& b, const slide::Gray& g) {
    return SlideRect{double(b.x) / g.w, double(b.y) / g.h, double(b.w) / g.w, double(b.h) / g.h};
  };
  if (before.ok && slide::StillThere(view, pixels(before.slide, window), there, pixels(before.part, show)) != slide::Check::Other) return before;
  const slide::Box part = slide::WithoutBars(show);
  const slide::Box at = slide::Find(view, there, part);
  if (at.Empty()) return {};
  return {true, fractions(at, window), fractions(part, show)};
}

void SlideWatch::Update(const std::vector<WindowBox>& windows, const std::vector<DisplayBox>& screens, int show) {
  const int view = PresenterWindow(windows, screens, show);
  if (view < 0) {
    if (view_ >= 0) Reset();
    return;
  }
  const WindowBox& w = windows[size_t(view)];
  const DisplayBox& s = screens[size_t(show)];
  const SlideRect window{w.x, w.y, w.w, w.h}, audience{s.x, s.y, s.w, s.h};
  // Moved is no matter, but in another size the slide is elsewhere.
  if (view_ < 0 || show != show_ || window.w != window_.w || window.h != window_.h || !(audience == audience_)) Reset();
  view_ = view, show_ = show, window_ = window, audience_ = audience;
  screen_ = DisplayAt(screens, w.x + w.w / 2, w.y + w.h / 2);
  const SlideRect& f = found_.slide;
  visible_ = found_.ok && WindowVisible(windows, view, w.x + (f.x + f.w / 2) * w.w, w.y + (f.y + f.h / 2) * w.h);
}

void SlideWatch::Came(int number, const SlideFound& f, double now) {
  if (number != number_ || !busy_) return;
  busy_ = false;
  if (f.ok) {
    if (!found_.ok) visible_ = true;  // it has just been seen
    found_ = f, misses_ = 0, next_ = now + 8000;
    return;
  }
  next_ = now + std::min(8000, ++misses_ * 1500);
  if (misses_ >= 3) found_ = {};  // not just a transition
}

bool SlideWatch::Where(SlideRect* slide, SlideRect* show) const {
  if (view_ < 0 || !found_.ok || !visible_) return false;
  const auto on = [](const SlideRect& r, const SlideRect& f) { return SlideRect{r.x + f.x * r.w, r.y + f.y * r.h, f.w * r.w, f.h * r.h}; };
  *slide = on(window_, found_.slide);
  *show = on(audience_, found_.part);
  return true;
}
#endif
