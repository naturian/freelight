// SPDX-License-Identifier: MIT
// The small clock on the presenter's own screen: time left, or the time of day.
#pragma once
#include "common.h"

namespace Gdiplus {
class Graphics;
}

class TimerWindow {
 public:
  enum Look { Plain = 0, Soon, Over };  // Soon: after the first reminder
  ~TimerWindow() { Hide(); }
  void Show(HMONITOR mon, const std::wstring& text, Look look);
  void Hide();

 private:
  static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l);
  HWND hwnd_ = nullptr;
  HMONITOR mon_ = nullptr;
  std::wstring text_;
  Look look_ = Plain;
  int dpi_ = 0;
  RECT area_{};
  bool moving_ = false;  // being dragged
  // Where the user dragged it: distance from the bottom right corner in 1/96 inch.
  int offX_ = 24, offY_ = 24;
};

void DrawTimer(Gdiplus::Graphics& g, int w, int h, const std::wstring& text, TimerWindow::Look look);
