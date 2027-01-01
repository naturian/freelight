// SPDX-License-Identifier: MIT
// The breathing exercise in a window of its own, see src/breath_run.h. Main thread only.
#pragma once
#import <AppKit/AppKit.h>

#include <functional>

#include "../src/breath_run.h"

@class FLBreathPanel;

class MacBreath {
 public:
  ~MacBreath() { Close(); }
  // On the screen with the pointer. It follows the exercise by itself and closes with it.
  void Open();
  void Close();
  void Tick();
  void ByHand();
  std::function<double()> time;   // into the exercise, in ms; < 0 = not running
  std::function<bool()> mayShow;  // false once a presentation is on the screen
  std::function<void()> stop;     // closed by hand
  double Ms() const { return run_.Ms(); }
  bool Still() const { return still_; }

 private:
  FLBreathPanel* panel_ = nil;
  NSTimer* timer_ = nil;
  breath::Run run_;
  int ticks_ = 0;
  bool still_ = false;
};

// Draws it into the current graphics context, y going downwards, in units of the window.
void DrawBreath(double ms, bool still);
