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
  void SetEffect(Effect e);  // Effect::None hides; not built yet = shows nothing, logs once
  void Toast(const std::wstring& text);
  void ClearInk() {}
  bool HasInk() const { return false; }
  void RefreshLens() {}
  void DisplayChanged();  // screens came, went or changed

  struct Impl;

 private:
  Impl* impl_ = nullptr;
};
