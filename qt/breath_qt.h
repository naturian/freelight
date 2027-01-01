// SPDX-License-Identifier: MIT
// The breathing exercise in a window of its own, see src/breath_run.h.
#pragma once
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtWidgets/QWidget>

#include <functional>

#include "../src/breath_run.h"

// Draws it in units of the window, see breath::kW.
void DrawBreath(QPainter& p, double ms, bool still);

class BreathWindow {
 public:
  ~BreathWindow() { Close(); }
  void Open(bool still);
  void Close();
  bool IsOpen() const { return view_; }
  void Tick();                    // by itself 30 times a second
  std::function<double()> time;   // into the exercise, in ms; < 0 = not running
  std::function<bool()> mayShow;  // false once a presentation is on the screen
  std::function<void()> stop;     // closed by hand

 private:
  friend class BreathPage;
  void ByHand();
  QPointer<QWidget> view_;
  breath::Run run_;
  int ticks_ = 0;
  bool still_ = false;
};
