// SPDX-License-Identifier: MIT
// The small clock on the presenter's own screen: time left, or the time of day.
#pragma once
#include "common.h"

#include <functional>

namespace Gdiplus {
class Graphics;
}

class TimerWindow {
 public:
  enum Look { Plain = 0, Soon, Over, Flash };  // Soon: after the first reminder; Flash: Over, inverted
  ~TimerWindow() { Hide(); }
  void Show(HMONITOR mon, const std::wstring& text, Look look, bool big = false);
  void Hide();
  // Where it sits: its centre from the middle of the screen, and its top from the top edge, in
  // thousandths of the screen. moved is called when the user has dragged it somewhere else.
  void Place(int x, int y) { x_ = x, y_ = y; }
  std::function<void(int x, int y)> moved;

 private:
  static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM w, LPARAM l);
  HWND hwnd_ = nullptr;
  HMONITOR mon_ = nullptr;
  std::wstring text_;
  Look look_ = Plain;
  bool big_ = false;
  int dpi_ = 0;
  RECT area_{};
  bool moving_ = false;  // being dragged
  RECT before_{};        // where it was when that began
  int x_ = 0, y_ = 15;
};

void DrawTimer(Gdiplus::Graphics& g, int w, int h, const std::wstring& text, TimerWindow::Look look);
