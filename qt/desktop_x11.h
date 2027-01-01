// SPDX-License-Identifier: MIT
// X11 with any window manager: a click-through window for each place, with and without a compositor. Our own connection.
//
// What is seen comes from Canvas (canvas.h), as on KDE. With a compositor its pixels go into a transparent window. Without one the window
// is opaque and shows a live copy of what is below it, with our pixels on top (desktop_x11_under.h). The picture in the magnifier is
// live in both cases, and all of its way is inside the X server.
//
// The windows belong to nobody (override-redirect), so no window manager moves them, and they never get the keyboard. They
// are there only while something is shown; else nothing here costs anything, but for looking at each key and click of others.
#pragma once
#include "desktop.h"

class X11Desktop : public Desktop {
 public:
  X11Desktop();
  ~X11Desktop() override;
  const char* Name() const override { return "x11"; }
  bool Start(DesktopHost& host) override;
  void Stop() override;

  Abilities Can() const override;
  std::vector<DisplayBox> Screens() const override;
  std::vector<WindowInfo> Windows() const override;
  bool Pointer(double* x, double* y) override;
  bool AnimationsOn() const override;

  void SetLook(const Settings& s) override;
  void SetEffect(Effect e) override;
  void SetArea(Area a) override;
  void HideCursor(bool hide) override;
  void RefreshLens() override {}  // it is live
  void ClearInk() override;
  bool HasInk() const override;
  void Toast(const std::wstring& text) override;
  void ShowClock(const ClockView& v, int screen) override;
  void HideClock() override;

  void PointerTo(int screen) override;
  void KeepOn(int screen) override;
  bool IntoShow() override;

 private:
  struct Impl;
  std::unique_ptr<Impl> d_;  // empty before Start and after Stop
};
