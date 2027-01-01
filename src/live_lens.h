// SPDX-License-Identifier: MIT
// What the magnifier shows, live: a window in the shape of the glass, in which Windows itself enlarges what is below it, without the effects of
// Freelight. The ring around it is a layer of the overlay, above this window. A screen that is shared shows both: a window that
// is only kept out of captures (WDA_EXCLUDEFROMCAPTURE) would be missing there. Render thread only.
#pragma once
#include "common.h"
#include "look.h"

#include <vector>

class LiveLens {
 public:
  ~LiveLens() { Stop(); }
  // False if this Windows cannot do it: then the overlay takes still pictures.
  bool Start();
  void Stop();
  bool Running() const { return mag_ != nullptr; }
  HWND Window() const { return host_; }
  bool Visible() const { return visible_; }

  // These windows are not in the picture.
  void LeaveOut(const std::vector<HWND>& windows);
  // Around this point of the desktop. False: it did not work, and it has been stopped.
  bool Show(POINT centre, const Outline& glass, float zoom, BYTE alpha);
  void Hide();

 private:
  HMODULE dll_ = nullptr;
  bool failed_ = false, ready_ = false, visible_ = false;
  HWND host_ = nullptr, mag_ = nullptr;
  Outline glass_;
  float zoom_ = 0;
  int alpha_ = -1;
  std::vector<HWND> out_;
};
