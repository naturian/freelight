// SPDX-License-Identifier: MIT
// The decisions of the front ends on macOS and Linux that need no screen, so that the tests can check them:
// what counts as a show, which screen only the presenter sees, which screens show the same, when a
// timer is due, whether a file has changed. No system calls but for the file. (Windows has its own ways.)
#pragma once
#include "platform.h"

#include <map>

// All in the units of the desktop, y from the top of the main screen downwards, as the list of windows has it.
struct DisplayBox {
  double x = 0, y = 0, w = 0, h = 0;
  double notch = 0;  // height of the strip beside the camera that full-screen windows leave free
  bool builtin = false, main = false;
  bool mirrored = false;  // another screen shows the same
};
struct WindowBox {
  double x = 0, y = 0, w = 0, h = 0;
  double alpha = 1;
  int layer = 0;  // 0 = normal window, below 0 = the desktop
  int pid = 0;
  bool menuBar = false;  // the menu bar itself
  bool program = false;  // of a program with an icon in the Dock: overlays and the like have none
  bool own = false;      // ours: the settings window is no show, whatever its size
  bool shows = false;    // of a program that shows slides and fills no screen otherwise (PowerPoint, Keynote, Impress)
  bool normal = false;   // the desktop says that it is not in full-screen mode, however large it is
};
struct ShowState {
  bool open = false;     // the window of such a program fills a screen
  bool inFront = false;  // ... and has the keyboard
  bool running = false;  // that, or the program in front fills a screen (PDF, Google Slides ...)
  bool filled = false;   // some program fills a screen, in front or not
  int screen = -1;       // the one of the audience, else the one of the program in front
};
// windows: from front to back.
ShowState FindShow(const std::vector<WindowBox>& windows, const std::vector<DisplayBox>& screens, int frontPid);
// The uppermost window that fills this screen, or -1.
int FillsScreen(const std::vector<WindowBox>& windows, const DisplayBox& screen);
// The screen this point is on, or -1.
int DisplayAt(const std::vector<DisplayBox>& screens, double x, double y);
// Is this point on a screen that a show fills?
bool OnShow(const std::vector<WindowBox>& windows, const std::vector<DisplayBox>& screens, double x, double y);
// The screen that only the presenter sees, for the clock, or -1: with one screen, without a show, and
// whenever it is not clear who sees what.
int ClockScreen(const std::vector<WindowBox>& windows, const std::vector<DisplayBox>& screens);
// Moves a point that is on no screen to the nearest place that is.
void ClampToScreens(const std::vector<DisplayBox>& screens, double* x, double* y);

// Screens that show the same, as X11 and many versions of KDE list them: the same rectangle twice, or one within
// the other. They count as one, as large as the larger, and are marked as mirrored. An effect needs one
// window for each of these places: with two, everything would be twice as dark. place: where each of the
// screens went. (Screens that only overlap stay as they are.)
std::vector<DisplayBox> OnePerPlace(const std::vector<DisplayBox>& screens, std::vector<int>* place = nullptr);

// The timers of platform.h on one clock: each goes off every ms until it is stopped, late at most,
// never early. After a pause (sleep) it goes off once, not once for every time it has missed.
class TimerTable {
 public:
  void Start(TimerId id, int ms, double now) { all_[id] = {std::max(ms, 1) * 1., now + std::max(ms, 1)}; }
  void Stop(TimerId id) { all_.erase(id); }
  bool Has(TimerId id) const { return all_.count(id) != 0; }
  double NextDue() const;  // below 0: no timer is running
  bool TakeDue(double now, TimerId* id);  // call until it says false, with the same now

 private:
  struct Timer {
    double period, due;
  };
  std::map<TimerId, Timer> all_;
};

// Whether somebody else has changed a file since we last read or wrote it.
class FileStamp {
 public:
  void Take(const std::string& path) { seen_ = Of(path); }
  // Not when it is gone: some editors put the new one there a moment later.
  bool Changed(const std::string& path) const;

 private:
  static std::vector<long long> Of(const std::string& path);  // empty if there is none
  std::vector<long long> seen_;
};
