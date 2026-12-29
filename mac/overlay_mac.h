// SPDX-License-Identifier: MIT
// The on-screen effects on macOS: one click-through window per screen that never takes focus.
// Plain C++, so that .cpp and .mm files can include it. All calls on the main thread.
#pragma once
#include "../src/common.h"
#include "../src/settings.h"

class MacOverlay {
 public:
  bool Start();  // after NSApplication exists; false without it. Nothing is shown yet.
  void Stop();   // takes everything off the screen at once
  void SetLook(const Settings& s);
  static bool CanShow(Effect e);  // is it built yet? Logs once if not
  void SetEffect(Effect e);       // Effect::None hides, and so does what is not built
  void Toast(const std::wstring& text);  // an empty one ends it
  void ClearInk() {}
  bool HasInk() const { return false; }
  void RefreshLens() {}
  void DisplayChanged();  // screens came, went or changed

  struct Impl;

 private:
  Impl* impl_ = nullptr;
};
