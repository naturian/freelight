// SPDX-License-Identifier: MIT
// Linux: the effects once more on the slide in the presenter view, for X11 and KDE, where Canvas draws them. (On GNOME our extension does
// it.) Finds the slide with src/slide_watch.*, on a thread of its own, and says where the copy goes. How to come by the pictures is up to
// X11Desktop and LayerDesktop.
#pragma once
#include <QtCore/QObject>
#include <QtCore/QThreadPool>
#include <QtCore/QTimer>
#include <QtGui/QImage>

#include <functional>

#include "../src/slide_watch.h"
#include "canvas.h"
#include "windows_qt.h"

class SlideCopy {
 public:
  // again: something is different, or it is time for another look: draw one more frame.
  explicit SlideCopy(std::function<void()> again);

  // Pictures of this window and of what the audience sees, both without anything of ours, for Took.
  struct Order {
    int number = 0;
    int window = 0;  // of those given to Look
    QRect at;        // where that is on the desktop
    int show = 0;    // the place of the audience
  };
  // With every frame. on: the place with the effect, kInk: there is only a drawing. True: Took, please, some time.
  static constexpr int kInk = -1;
  bool Look(const std::vector<WindowInfo>& windows, const std::vector<DisplayBox>& places, int on, Order* order);
  void Took(int number, const QImage& window, const QImage& show);  // null: it did not work

  int Screen() const { return watch_.Screen(); }  // the place of the presenter view, -1: none
  Canvas::Copy Copy(const std::vector<Canvas::Place>& places) const;
  void Forget();

  // From the slide in the presenter view to the same place of the show. False: it is not on it, or that is not known.
  bool IntoShow(double* x, double* y) const;

 private:
  std::function<void()> again_;
  SlideWatch watch_;
  double lookedAt_ = -1e9;
  double asked_ = 0;
  int waits_ = -1;  // for the answer to this order
  QTimer later_;
  QObject here_;       // answers of the search are for it, and void without it
  QThreadPool search_;  // waits for its end when we go
};
