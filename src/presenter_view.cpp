// SPDX-License-Identifier: MIT
#include "presenter_view.h"

#include "find_slide.h"
#include "raster.h"

namespace {
constexpr int kNoShowMs = 2000, kSearchMs = 1500, kFoundMs = 8000;

struct Windows {
  HWND view = nullptr, show = nullptr;
  RECT v{}, s{};
};

bool Usable(HWND h, RECT& r) {
  return h && IsWindowVisible(h) && !IsIconic(h) && GetWindowRect(h, &r) && r.right > r.left && r.bottom > r.top;
}

// The show and the presenter view, on two screens. (Inside the presenter view is a "screenClass", too, but that is a child.)
bool Both(Windows& w) {
  w.view = FindWindowW(L"PodiumParent", nullptr);
  if (!w.view) return false;
  w.show = FindWindowW(L"screenClass", nullptr);
  if (!Usable(w.view, w.v) || !Usable(w.show, w.s)) return false;
#ifdef FREELIGHT_ONE_SCREEN_TEST
  return true;
#endif
  return MonitorFromWindow(w.view, MONITOR_DEFAULTTONEAREST) != MonitorFromWindow(w.show, MONITOR_DEFAULTTONEAREST);
}

// Nothing in front of its middle. Our own windows do not count, clicks go through them.
bool Uncovered(HWND view, const RECT& r) {
  return GetAncestor(WindowFromPoint(POINT{(r.left + r.right) / 2, (r.top + r.bottom) / 2}), GA_ROOT) == view;
}

bool Picture(const RECT& r, slide::Gray& out) {
  Image img;
  if (!CaptureScreen(img, r)) return false;
  out = slide::Gray(img.w, img.h);
  for (size_t i = 0; i < out.px.size(); ++i) {
    const uint32_t p = img.px[i];
    out.px[i] = uint8_t((((p >> 16) & 255) * 77 + ((p >> 8) & 255) * 151 + (p & 255) * 28) >> 8);
  }
  return true;
}

bool SameSize(const RECT& r, SIZE s) { return r.right - r.left == s.cx && r.bottom - r.top == s.cy; }

RECT Moved(RECT r, const RECT& by) {
  OffsetRect(&r, by.left, by.top);
  return r;
}
}  // namespace

void PresenterView::Start() {
  if (!th_.joinable()) th_ = std::thread([this] { Run(); });
}

void PresenterView::Stop() {
  {
    std::lock_guard<std::mutex> lk(m_);
    quit_ = true;
  }
  wake_.notify_all();
  if (th_.joinable()) th_.join();
}

void PresenterView::Run() {
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
  int misses = 0;
  double next = 0;
  int wait = kNoShowMs;
  for (;;) {
    {
      std::unique_lock<std::mutex> lk(m_);
      if (wake_.wait_for(lk, std::chrono::milliseconds(wait), [this] { return quit_; })) return;
    }
    Windows w;
    if (!Both(w)) {
      std::lock_guard<std::mutex> lk(m_);
      view_ = show_ = nullptr;
      misses = 0, next = 0, wait = kNoShowMs;
      continue;
    }
    wait = kSearchMs;
    {
      std::lock_guard<std::mutex> lk(m_);
      if (w.view != view_ || w.show != show_ || w.v.right - w.v.left != viewSize_.cx || w.v.bottom - w.v.top != viewSize_.cy ||
          !SameSize(w.s, showSize_)) next = 0;
    }
    // Found: only look now and then, reading the screen costs a video in the show some time.
    if (rest_ || NowMs() < next) continue;
    if (Look()) {
      misses = 0, next = NowMs() + kFoundMs;
    } else {
      ++misses;
      next = NowMs() + std::min(kFoundMs, misses * kSearchMs);
      if (misses < 3) continue;  // in the middle of a transition?
      std::lock_guard<std::mutex> lk(m_);
      view_ = show_ = nullptr;
    }
  }
}

bool PresenterView::Look() {
  Windows w;
  slide::Gray v, s;
  if (!Both(w)) return false;
  RECT seen;  // a window may hang over the edge of the screen
  const RECT desktop{GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
                     GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN),
                     GetSystemMetrics(SM_YVIRTUALSCREEN) + GetSystemMetrics(SM_CYVIRTUALSCREEN)};
  if (!IntersectRect(&seen, &w.v, &desktop) || !Picture(w.s, s) || !Picture(seen, v)) return false;
  if (rest_) return true;  // an effect has begun meanwhile: this says nothing
  const slide::Sums view(v), show(s);
  const slide::Box part = slide::WithoutBars(s);
  const SIZE size{w.v.right - w.v.left, w.v.bottom - w.v.top};
  const int dx = seen.left - w.v.left, dy = seen.top - w.v.top;
  {
    std::lock_guard<std::mutex> lk(m_);
    if (view_ == w.view && show_ == w.show && size.cx == viewSize_.cx && size.cy == viewSize_.cy && SameSize(w.s, showSize_)) {
      const slide::Box at{slide_.left - dx, slide_.top - dy, slide_.right - slide_.left, slide_.bottom - slide_.top};
      const slide::Box was{part_.left, part_.top, part_.right - part_.left, part_.bottom - part_.top};
      if (slide::StillThere(view, at, show, was) != slide::Check::Other) return true;
    }
  }
  const double began = NowMs();
  const slide::Box b = slide::Find(view, show, part);
  if (b.Empty()) return false;
  std::lock_guard<std::mutex> lk(m_);
  view_ = w.view, show_ = w.show, viewSize_ = size;
  showSize_ = SIZE{w.s.right - w.s.left, w.s.bottom - w.s.top};
  slide_ = RECT{b.x + dx, b.y + dy, b.x + dx + b.w, b.y + dy + b.h};
  part_ = RECT{part.x, part.y, part.x + part.w, part.y + part.h};
  Log("presenter view: the slide is at %ld,%ld %dx%d (%.0f ms)", slide_.left, slide_.top, b.w, b.h, NowMs() - began);
  return true;
}

bool PresenterView::At(RECT& slide, RECT& show) const {
  std::lock_guard<std::mutex> lk(m_);
  RECT v, s;
  if (!view_ || !Usable(view_, v) || !Usable(show_, s) || v.right - v.left != viewSize_.cx || v.bottom - v.top != viewSize_.cy ||
      !SameSize(s, showSize_)) return false;
  slide = Moved(slide_, v);
  show = Moved(part_, s);
  return Uncovered(view_, slide);
}

bool PresenterView::IntoShow(POINT& p) const {
  Windows w;
  if (!Both(w) || MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST) != MonitorFromWindow(w.view, MONITOR_DEFAULTTONEAREST)) return false;
  RECT slide, show;
  if (At(slide, show) && PtInRect(&slide, p)) {
    p.x = show.left + MulDiv(p.x - slide.left, show.right - show.left, slide.right - slide.left);
    p.y = show.top + MulDiv(p.y - slide.top, show.bottom - show.top, slide.bottom - slide.top);
  } else {
    p = POINT{(w.s.left + w.s.right) / 2, (w.s.top + w.s.bottom) / 2};
  }
  return true;
}
