// SPDX-License-Identifier: MIT
// macOS: the decisions of the front end that need no screen, so that tests/test_mac.mm can check
// them: what counts as a show, when a timer is due, what to ask the user for, who is in the way.
#pragma once
#include "keys_mac.h"

#include <functional>
#include <map>

// All in points, y from the top of the main screen downwards, as the window list has it.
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
  ShowApp app = ShowApp::Other;
};
struct ShowState {
  bool open = false;     // PowerPoint or Keynote fills a screen
  bool inFront = false;  // ... and has the keyboard
  bool running = false;  // that, or the program in front fills a screen (PDF, Google Slides ...)
  bool filled = false;   // some program fills a screen, in front or not
  int screen = -1;       // the one of the audience, else the one of the program in front
};
// windows: from front to back.
ShowState FindShow(const std::vector<WindowBox>& windows, const std::vector<DisplayBox>& screens, int frontPid);
// The screen this point is on, or -1.
int DisplayAt(const std::vector<DisplayBox>& screens, double x, double y);
// Is this point on a screen that PowerPoint or Keynote fills?
bool OnShow(const std::vector<WindowBox>& windows, const std::vector<DisplayBox>& screens, double x, double y);
// The screen that only the presenter sees, for the clock, or -1: with one screen, without a show, and
// whenever it is not clear who sees what.
int ClockScreen(const std::vector<WindowBox>& windows, const std::vector<DisplayBox>& screens);
// Moves a point that is on no screen to the nearest place that is.
void ClampToScreens(const std::vector<DisplayBox>& screens, double* x, double* y);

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

// Asks for the permissions one after the other, each at most once per start. For Screen Recording only
// once the magnifier was wanted: most people never need it.
class PermissionFlow {
 public:
  enum Ask { Nothing = 0, InputMonitoring, Accessibility, ScreenRecording };
  // answered: the user has decided about Input Monitoring, one way or the other.
  // show: is one running? The question then waits for its end. Only called when there is one to ask.
  // screenMissing: the magnifier was wanted and could not be shown.
  Ask Step(bool inputGranted, bool answered, bool accessGranted, bool screenMissing, double now,
           const std::function<bool()>& show);
  // The user wants to allow this one now. True if it was not asked yet; from now on it counts as asked.
  bool First(Ask what, double now);

 private:
  double asked_[4] = {-1, -1, -1, -1};
};

// Which permissions to look up again. Each look keeps another process of macOS busy for some milliseconds, so what
// is allowed is only looked at once a minute, or while the user can see it. Asked every two seconds.
class PermissionRounds {
 public:
  struct Look {
    bool input = false, send = false, screen = false;
    bool Any() const { return input || send || screen; }
  };
  // What is allowed so far; whether the magnifier is wanted; whether the settings window is open.
  Look Next(bool input, bool send, bool screen, bool magnifier, bool seen);
  void Soon() { round_ = 0; }  // everything next time

 private:
  int round_ = 0;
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

// The name of a program that also controls the remote, by the name of its process, or null.
const wchar_t* OtherRemoteApp(const std::string& process);
