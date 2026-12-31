// SPDX-License-Identifier: MIT
// Where the current slide is in PowerPoint's presenter view, so that the overlay can show the effects there as well: the presenter
// often cannot see the show itself. A thread of its own compares the two on the screen now and then (see find_slide.h).
#pragma once
#include "common.h"

#include <condition_variable>
#include <thread>

class PresenterView {
 public:
  ~PresenterView() { Stop(); }
  void Start();
  void Stop();

  // While effects or ink are on the screen the two do not look the same: do not compare them.
  void Rest(bool on) { rest_ = on; }

  // The slide in the presenter view and the same slide in the show, both on the desktop. False if there is no presenter view, if
  // something covers the slide there, or if it has not been found (yet).
  bool At(RECT& slide, RECT& show) const;

  // The point of the show that belongs to this point of the slide in the presenter view, or the middle of the show if the pointer is
  // elsewhere on that screen. False: the pointer is not on the screen of the presenter view, or both are on the same.
  bool IntoShow(POINT& p) const;

 private:
  void Run();
  bool Look();  // false: not found

  std::thread th_;
  std::condition_variable wake_;
  mutable std::mutex m_;
  bool quit_ = false;
  std::atomic<bool> rest_{false};
  // Guarded by m_.
  HWND view_ = nullptr, show_ = nullptr;
  SIZE viewSize_{}, showSize_{};  // of the windows, when the slide was found
  RECT slide_{};     // from its upper left corner
  RECT part_{};      // from that of the show: without black bars
};
