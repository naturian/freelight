// SPDX-License-Identifier: MIT
#ifndef _WIN32
#include "rules.h"

#include <sys/stat.h>

namespace {
constexpr double kSlack = 2;

bool MenuBarOn(const std::vector<WindowBox>& windows, const DisplayBox& s) {
  for (const WindowBox& w : windows)
    if (w.menuBar && w.alpha > 0 && w.x < s.x + s.w && w.x + w.w > s.x && w.y >= s.y - kSlack && w.y < s.y + 10) return true;
  return false;
}

// A full-screen window leaves the strip beside the camera free. So does a normal window that is
// as large as it can be, but then the menu bar is there.
bool Fills(const WindowBox& w, const DisplayBox& s, const std::vector<WindowBox>& windows) {
  if (!w.program || w.own || w.menuBar || w.normal || w.layer < 0 || w.alpha < 0.05) return false;
  if (w.x > s.x + kSlack || w.x + w.w < s.x + s.w - kSlack || w.y + w.h < s.y + s.h - kSlack) return false;
  if (w.y <= s.y + kSlack) return true;
  return s.notch > 0 && w.y <= s.y + s.notch + kSlack && !MenuBarOn(windows, s);
}
}  // namespace

ShowState FindShow(const std::vector<WindowBox>& windows, const std::vector<DisplayBox>& screens, int frontPid) {
  ShowState r;
  int best = -1, front = -1;
  double most = 0;
  bool frontSeen = false;
  for (const WindowBox& w : windows) {
    const bool mine = w.pid == frontPid && (w.own ? w.layer == 0 : w.program);
    for (size_t i = 0; i < screens.size(); ++i) {
      const DisplayBox& s = screens[i];
      if (Fills(w, s, windows)) {
        r.filled = true;
        if (mine) r.running = true;
        if (w.shows) {
          r.open = r.running = true;
          if (mine) r.inFront = true;
          // Two screens full: one has the presenter view. That is the laptop's own, or the main one.
          const int score = 4 - 2 * s.builtin - s.main;
          if (score > best) best = score, r.screen = int(i);
        }
      }
      // Where the first window of the program in front mostly is.
      if (mine && !frontSeen && w.layer >= 0) {
        const double ow = std::min(w.x + w.w, s.x + s.w) - std::max(w.x, s.x);
        const double oh = std::min(w.y + w.h, s.y + s.h) - std::max(w.y, s.y);
        if (ow > 0 && oh > 0 && ow * oh > most) most = ow * oh, front = int(i);
      }
    }
    if (mine && front >= 0) frontSeen = true;
  }
  if (r.screen < 0) r.screen = front;
  return r;
}

int FillsScreen(const std::vector<WindowBox>& windows, const DisplayBox& screen) {
  for (size_t i = 0; i < windows.size(); ++i)
    if (Fills(windows[i], screen, windows)) return int(i);
  return -1;
}

int DisplayAt(const std::vector<DisplayBox>& screens, double x, double y) {
  for (size_t i = 0; i < screens.size(); ++i) {
    const DisplayBox& s = screens[i];
    if (x >= s.x && x < s.x + s.w && y >= s.y && y < s.y + s.h) return int(i);
  }
  return -1;
}

bool OnShow(const std::vector<WindowBox>& windows, const std::vector<DisplayBox>& screens, double x, double y) {
  const int at = DisplayAt(screens, x, y);
  if (at < 0) return false;
  for (const WindowBox& w : windows)
    if (w.shows && Fills(w, screens[size_t(at)], windows)) return true;
  return false;
}

// The window list does not tell the presenter view from the slides: both fill a screen and belong to
// the same program. What is known is that nobody but the presenter sits at the screen of a laptop.
int ClockScreen(const std::vector<WindowBox>& windows, const std::vector<DisplayBox>& screens) {
  if (screens.size() < 2) return -1;
  int mine = -1;
  bool laptop = false;
  for (size_t i = 0; i < screens.size(); ++i)
    if (screens[i].builtin) mine = int(i), laptop = true;
  // Without one: where the menu bar is, as on Windows, but only while no show is on it.
  for (size_t i = 0; i < screens.size(); ++i)
    if (!laptop && screens[i].main) mine = int(i);
  if (mine < 0 || screens[size_t(mine)].mirrored) return -1;

  std::vector<bool> show(screens.size()), other(screens.size());
  for (const WindowBox& w : windows)
    for (size_t i = 0; i < screens.size(); ++i)
      if (Fills(w, screens[i], windows)) (w.shows ? show : other)[i] = true;
  const auto count = [](const std::vector<bool>& v) { return std::count(v.begin(), v.end(), true); };
  if (count(show)) {
    // Both full: the slides and the presenter view. That is on the laptop, but only surely so if that is also the
    // main screen: at a desk with a large monitor the slides may be on the laptop.
    if (show[size_t(mine)] && !(laptop && screens[size_t(mine)].main && count(show) > 1)) return -1;
    return mine;
  }
  // A PDF, Google Slides ...: one program fills one screen, and it is not this one.
  return count(other) == 1 && !other[size_t(mine)] ? mine : -1;
}

void ClampToScreens(const std::vector<DisplayBox>& screens, double* x, double* y) {
  if (screens.empty() || DisplayAt(screens, *x, *y) >= 0) return;
  double bx = *x, by = *y, best = 1e18;
  for (const DisplayBox& s : screens) {
    const double cx = Clamp(*x, s.x, s.x + s.w - 1), cy = Clamp(*y, s.y, s.y + s.h - 1);
    const double d = (cx - *x) * (cx - *x) + (cy - *y) * (cy - *y);
    if (d < best) best = d, bx = cx, by = cy;
  }
  *x = bx;
  *y = by;
}

std::vector<DisplayBox> OnePerPlace(const std::vector<DisplayBox>& screens, std::vector<int>* place) {
  const auto within = [](const DisplayBox& a, const DisplayBox& b) {
    return a.x >= b.x - kSlack && a.y >= b.y - kSlack && a.x + a.w <= b.x + b.w + kSlack && a.y + a.h <= b.y + b.h + kSlack;
  };
  // Each goes to the largest that has room for it, of equal ones to the first.
  std::vector<size_t> to(screens.size());
  for (size_t i = 0; i < screens.size(); ++i) {
    to[i] = i;
    for (size_t k = 0; k < screens.size(); ++k) {
      const double have = screens[to[i]].w * screens[to[i]].h, more = screens[k].w * screens[k].h;
      if (within(screens[i], screens[k]) && (more > have || (more == have && k < to[i]))) to[i] = k;
    }
  }
  std::vector<DisplayBox> out;
  std::vector<int> at(screens.size(), -1);
  for (size_t i = 0; i < screens.size(); ++i)
    if (to[i] == i) at[i] = int(out.size()), out.push_back(screens[i]);
  for (size_t i = 0; i < screens.size(); ++i) {
    if (to[i] == i) continue;
    DisplayBox& p = out[size_t(at[i] = at[to[i]])];
    p.mirrored = true;
    p.builtin |= screens[i].builtin;
    p.main |= screens[i].main;
  }
  if (place) *place = at;
  return out;
}

double TimerTable::NextDue() const {
  double due = -1;
  for (const auto& t : all_)
    if (due < 0 || t.second.due < due) due = t.second.due;
  return due;
}

bool TimerTable::TakeDue(double now, TimerId* id) {
  auto first = all_.end();
  for (auto t = all_.begin(); t != all_.end(); ++t)
    if (t->second.due <= now && (first == all_.end() || t->second.due < first->second.due)) first = t;
  if (first == all_.end()) return false;
  *id = first->first;
  Timer& t = first->second;
  t.due += t.period;
  if (t.due <= now) t.due = now + t.period;
  return true;
}

std::vector<long long> FileStamp::Of(const std::string& path) {
  struct stat st {};
  if (stat(path.c_str(), &st) != 0) return {};
#ifdef __APPLE__
  const timespec& t = st.st_mtimespec;
#else
  const timespec& t = st.st_mtim;
#endif
  return {(long long)st.st_ino, (long long)st.st_size, (long long)t.tv_sec, (long long)t.tv_nsec};
}

bool FileStamp::Changed(const std::string& path) const {
  const std::vector<long long> now = Of(path);
  return !now.empty() && now != seen_;
}

#endif
