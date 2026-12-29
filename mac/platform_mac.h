// SPDX-License-Identifier: MIT
// The macOS side of platform.h: everything but the app around it (menu bar, permissions). Main
// thread only.
//
// Sending keys and clicks needs the permission "Accessibility". What was sent goes back to the
// engine from here, as Source::Other and after the call: so it does not depend on the event tap,
// and the engine hears of the key it asked for, not of the shortcut a Mac has for it.
#pragma once
#include "../src/platform.h"

#import <AppKit/AppKit.h>

#include "clock_mac.h"
#include "guard_mac.h"
#include "overlay_mac.h"
#include "rules_mac.h"

class MacPlatform : public Platform {
 public:
  MacPlatform();
  ~MacPlatform() override;

  double Now() const override { return NowMs(); }  // CLOCK_MONOTONIC, which goes on in sleep here
  int LocalMinutes() const override;
  void StartTimer(TimerId id, int ms) override;
  void StopTimer(TimerId id) override;

  bool CanSend() override { return source_ && MaySend(); }
  bool CanShow(Effect e) override { return overlay_.CanShow(e); }

  void SendChord(uint16_t chord) override;
  void SendOwnKey(uint16_t chord) override;
  void MouseClick() override;
  void MouseButton(bool down) override;
  void MouseMove(int dx, int dy) override;
  void MouseWheel(int steps) override;

  bool PresentationRunning() override;
  bool ShowOpen() override;
  bool ShowInFront() override;
  // Dragging in a show turns the slide. On Windows the pointer tells whether the slide is zoomed in.
  // On a Mac the pointer of other programs could be asked for (NSCursor.currentSystemCursor), but
  // Apple is taking that away, and we hide it anyway: so there is no panning in a show.
  bool CanPan() override;
  // Some program fills a screen, in front or not: the audience may be looking. For messages and questions; the
  // timer goes by PresentationRunning.
  virtual bool ScreenFilled();
  void Recenter() override;
  void HideCursor(bool hide) override { overlay_.HideCursor(hide); }
  // Both remotes have a setting of their own for it (Presenter), which changes it by about a half. Windows
  // adds to that by changing its own speed while the button is held. macOS has no public way to do
  // so, and none that would be undone after a crash, so the setting does a little less here.
  void HoldPointerSpeed(int) override {}
  void ReleasePointerSpeed() override {}

  void SetLook(const Settings& s) override { overlay_.SetLook(s); }
  void SetEffect(Effect e) override {
    guard::Effect(e != Effect::None);
    overlay_.SetEffect(e);
  }
  void Toast(const std::wstring& text) override { overlay_.Toast(text); }
  void ClearInk() override { overlay_.ClearInk(); }
  bool HasInk() override { return overlay_.HasInk(); }
  void RefreshLens() override { overlay_.RefreshLens(); }
  bool AnimationsOn() override;
  void ShowClock(const ClockView& v) override;
  void HideClock() override { clock_.Hide(); }

  void SaveSettings(const Settings& s) override { s.Save(); }

  static bool MaySend();  // Accessibility

 protected:
  // To the engine: set by the app before anything else happens, taken away at the end.
  std::function<void(TimerId)> onTimer_;
  std::function<void(const PointerReport&)> sentPointer_;
  std::function<void(uint16_t vk, bool down)> sentKey_;
  void ReleaseMouse();  // should a button still be held
  bool Waiting(TimerId id) const { return timers_.Has(id); }
  // The only way out for keys and clicks. (The tests write them down instead.)
  virtual void Post(CGEventRef e) { CGEventPost(kCGHIDEventTap, e); }
  MacOverlay overlay_;
  MacClock clock_;

 private:
  void ArmTimers();
  void OnTimers();
  bool Ready();
  void Send(uint16_t chord, ShowApp front);
  void PostMouse(CGEventType type, CGPoint at, int clicks, int dx = 0, int dy = 0);
  void PostKey(uint16_t code, CGEventFlags flags, char letter);
  void PostMedia(int type);
  void Came(const PointerReport& p);
  void Look(std::vector<WindowBox>* windows, std::vector<DisplayBox>* screens, int* front) const;
  ShowState Show() const;

  TimerTable timers_;
  dispatch_source_t timer_ = nil;
  CGEventSourceRef source_ = nullptr;
  bool told_ = false;       // that sending is not allowed
  bool held_ = false;       // the left button, by us
  double movedAt_ = -1e9;   // when we last moved the pointer, and where to
  CGPoint movedTo_{};
  double clickedAt_ = -1e9; // for double clicks
  CGPoint clickAt_{};
  int clicks_ = 0;
};
