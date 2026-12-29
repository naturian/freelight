// SPDX-License-Identifier: MIT
#include "rules_mac.h"

#include <sys/stat.h>

namespace {
constexpr double kSlack = 2;  // points

bool MenuBarOn(const std::vector<WindowBox>& windows, const DisplayBox& s) {
  for (const WindowBox& w : windows)
    if (w.menuBar && w.alpha > 0 && w.x < s.x + s.w && w.x + w.w > s.x && w.y >= s.y - kSlack && w.y < s.y + 10) return true;
  return false;
}

// A full-screen window leaves the strip beside the camera free. So does a normal window that is
// as large as it can be, but then the menu bar is there.
bool Fills(const WindowBox& w, const DisplayBox& s, const std::vector<WindowBox>& windows) {
  if (!w.program || w.own || w.menuBar || w.layer < 0 || w.alpha < 0.05) return false;
  if (w.x > s.x + kSlack || w.x + w.w < s.x + s.w - kSlack || w.y + w.h < s.y + s.h - kSlack) return false;
  if (w.y <= s.y + kSlack) return true;
  return s.notch > 0 && w.y <= s.y + s.notch + kSlack && !MenuBarOn(windows, s);
}

bool IsShow(const WindowBox& w) { return w.app == ShowApp::PowerPoint || w.app == ShowApp::Keynote; }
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
        if (IsShow(w)) {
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
    if (IsShow(w) && Fills(w, screens[size_t(at)], windows)) return true;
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
      if (Fills(w, screens[i], windows)) (IsShow(w) ? show : other)[i] = true;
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

PermissionFlow::Ask PermissionFlow::Step(bool inputGranted, bool answered, bool accessGranted, bool screenMissing,
                                         double now, const std::function<bool()>& show) {
  // One question at a time. (Should macOS not tell that it was answered, go on after a while.)
  constexpr double kPatience = 45000;
  Ask next = Nothing;
  if (!inputGranted && asked_[InputMonitoring] < 0) next = InputMonitoring;
  else if (!inputGranted && !answered && now - asked_[InputMonitoring] < kPatience) return Nothing;
  else if (!accessGranted && asked_[Accessibility] < 0) next = Accessibility;
  else if (!accessGranted && now - asked_[Accessibility] < kPatience) return Nothing;
  else if (screenMissing && asked_[ScreenRecording] < 0) next = ScreenRecording;
  if (next == Nothing || show()) return Nothing;
  asked_[next] = now;
  return next;
}

bool PermissionFlow::First(Ask what, double now) {
  if (asked_[what] >= 0) return false;
  asked_[what] = now;
  return true;
}

PermissionRounds::Look PermissionRounds::Next(bool input, bool send, bool screen, bool magnifier, bool seen) {
  const bool all = round_ == 0 || seen;
  round_ = (round_ + 1) % 30;
  return {all || !input, all || !send, all || (magnifier && !screen)};
}

std::vector<long long> FileStamp::Of(const std::string& path) {
  struct stat st {};
  if (stat(path.c_str(), &st) != 0) return {};
  return {(long long)st.st_ino, st.st_size, st.st_mtimespec.tv_sec, st.st_mtimespec.tv_nsec};
}

bool FileStamp::Changed(const std::string& path) const {
  const std::vector<long long> now = Of(path);
  return !now.empty() && now != seen_;
}

const wchar_t* OtherRemoteApp(const std::string& process) {
  std::string p;
  for (const char c : process)
    if (c != ' ' && c != '_' && c != '-') p += char(tolower(uint8_t(c)));
  const auto begins = [&p](const char* with) { return p.compare(0, strlen(with), with) == 0; };
  if (begins("logioptionsplus") || begins("logioptions+")) return L"Logi Options+";
  if (begins("logimgr") || begins("logioptions") || begins("logitechoptions")) return L"Logitech Options";
  if (begins("logipresentation") || begins("logitechpresentation")) return L"Logitech Presentation";
  return nullptr;
}
