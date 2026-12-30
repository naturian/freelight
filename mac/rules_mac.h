// SPDX-License-Identifier: MIT
// macOS: the decisions of the front end that need no screen and that only a Mac has, so that tests/test_mac.mm
// can check them: what to ask the user for, who is in the way. The others are in src/rules.h.
#pragma once
#include "../src/rules.h"
#include "keys_mac.h"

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

// The name of a program that also controls the remote, by the name of its process, or null.
const wchar_t* OtherRemoteApp(const std::string& process);
