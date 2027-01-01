// SPDX-License-Identifier: MIT
// The breathing exercise in a window of its own: one large circle to follow.
#pragma once
#include "common.h"

#include <functional>

namespace Gdiplus {
class Graphics;
}

class BreathWindow {
 public:
  ~BreathWindow() { Close(); }
  // On the screen with the pointer. It follows the exercise by itself and closes with it.
  void Open();
  void Close();
  std::function<double()> time;   // into the exercise, in ms; < 0 = not running
  std::function<bool()> mayShow;  // false once a presentation is on the screen
  std::function<void()> stop;     // closed by hand

 private:
  static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l);
  void Tick();
  HWND hwnd_ = nullptr;
  double ms_ = 0, over_ = -1;  // over_: since when it has been done
  int ticks_ = 0;
  bool still_ = false;
};

// ms: into the exercise; from Breath::kAll on it is done. still: without animations.
void DrawBreath(Gdiplus::Graphics& g, int w, int h, double ms, bool still);
