// SPDX-License-Identifier: MIT
// The small clock on the presenter's own screen (src/timerwin.* on Windows): a panel above
// everything that can be dragged, but never takes the keyboard. Which screen that is, decides
// ClockScreen in rules_mac.h. Main thread only.
#pragma once
#import <AppKit/AppKit.h>

#include "../src/platform.h"

@class FLClockPanel;

class MacClock {
 public:
  ~MacClock();
  void Show(NSScreen* screen, const ClockView& v);
  void Hide();
  // It was dragged somewhere else: the new place, as in ClockView.
  std::function<void(int x, int y)> moved;

 private:
  friend struct ClockDrag;
  FLClockPanel* panel_ = nil;
  ClockView view_;
  NSRect area_ = NSZeroRect;
  bool shown_ = false;
  bool moving_ = false;    // being dragged
  NSPoint grabbed_{};      // the pointer and the clock when that began
  NSRect before_ = NSZeroRect;
};

// The parts that need no screen. y goes upwards, as for NSScreen.
// The part of the screen it may be on: below the camera and the menu bar.
NSRect ClockArea(NSRect visible, NSRect whole, double notch);
// Its place, and back: the centre from the middle of the area and the top from the upper edge, in
// thousandths of the area.
NSRect ClockFrame(NSRect area, const ClockView& v);
void ClockPlace(NSRect area, NSRect clock, int* x, int* y);
NSRect KeepInside(NSRect r, NSRect area);
// Where it is while it is dragged: before, when it was grabbed, and now (it may have grown meanwhile).
NSRect DraggedClock(NSRect before, NSRect now, NSPoint from, NSPoint to, NSRect area);
// Draws it into the current graphics context, from 0, 0.
void DrawClock(NSSize size, const std::wstring& text, ClockLook look);
