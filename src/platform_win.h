// SPDX-License-Identifier: MIT
// The Windows side of platform.h: everything but the app around it (tray, settings window).
#pragma once
#include "overlay.h"
#include "platform.h"
#include "timerwin.h"

class WinPlatform : public Platform {
 public:
  double Now() const override { return NowMs(); }
  int LocalMinutes() const override;
  void StartTimer(TimerId id, int ms) override { SetTimer(hwnd_, UINT_PTR(id), UINT(ms), nullptr); }
  void StopTimer(TimerId id) override { KillTimer(hwnd_, UINT_PTR(id)); }

  void SendChord(uint16_t chord) override;
  void MouseClick() override;
  void MouseButton(bool down) override;
  void MouseMove(int dx, int dy) override;
  void MouseWheel(int steps) override;

  bool PresentationRunning() override;
  bool ShowOpen() override;
  bool ShowInFront() override;
  bool CanPan() override;
  void Recenter() override;
  void IntoShow() override;
  void KeepInShow(bool on) override;
  void HideCursor(bool hide) override;
  void HoldPointerSpeed(int level) override;
  void ReleasePointerSpeed() override;

  void SetLook(const Settings& s) override { overlay_.SetParams(OverlayParams::From(s)); }
  void SetEffect(Effect e) override { overlay_.SetEffect(e); }
  void SetArea(Area a) override { overlay_.SetArea(a); }
  void Toast(const std::wstring& text) override { overlay_.Toast(text); }
  void ClearInk() override { overlay_.ClearInk(); }
  bool HasInk() override { return overlay_.HasInk(); }
  void RefreshLens() override { overlay_.RefreshLens(); }
  bool AnimationsOn() override;
  void ShowClock(const ClockView& v) override;
  void HideClock() override { timerWindow_.Hide(); }

  void SaveSettings(const Settings& s) override { s.Save(); }

 protected:
  HWND hwnd_ = nullptr;  // the hidden window the timers belong to
  Overlay overlay_;
  TimerWindow timerWindow_;
  bool boxed_ = false;  // the pointer stays in box_, if that is not empty
  RECT box_{};
};
