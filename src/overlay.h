// SPDX-License-Identifier: MIT
// The on-screen effects. Everything is drawn by one render thread into
// per-pixel-alpha layered windows that are click-through and never take focus.
// Frames are paced to the display's vertical blank, and only the pixels that
// changed are uploaded, so the effects follow the pointer smoothly.
#pragma once
#include "common.h"
#include "look.h"
#include "presenter_view.h"
#include "settings.h"

class Overlay {
 public:
  bool Start();
  void Stop();
  void SetParams(const OverlayParams& p);
  void SetEffect(Effect e);
  void SetArea(Area a);  // see Platform
  void ClearInk();
  void RefreshLens();  // the screen has changed: take a new picture for the magnifier
  void Toast(const std::wstring& text);
  void DisplayChanged();
  bool HasInk() const { return hasInk_.load(); }
  const PresenterView& View() const { return view_; }

  struct Impl;

 private:
  Impl* impl_ = nullptr;
  PresenterView view_;
  std::atomic<bool> hasInk_{false};
};
