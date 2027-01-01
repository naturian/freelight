// SPDX-License-Identifier: MIT
// The Linux side of src/platform.h: everything that is the same on X11, KDE and GNOME. The rest is passed on to the Desktop
// (desktop.h), of which this is the other side. Main thread only.
//
// What was sent goes back to the engine from LinuxSender, as Source::Other and after the call.
#pragma once
#include <QtCore/QSocketNotifier>
#include <QtCore/QTimer>

#include "../linux/send_linux.h"
#include "../linux/speed_linux.h"
#include "desktop.h"

class QtPlatform : public Platform, public DesktopHost {
 public:
  QtPlatform();
  ~QtPlatform() override;

  double Now() const override { return NowMs(); }  // CLOCK_BOOTTIME, which goes on in sleep
  int LocalMinutes() const override;
  void StartTimer(TimerId id, int ms) override;
  void StopTimer(TimerId id) override;

  bool CanSend() override { return Ready(); }
  bool CanShow(Effect e) override;
  bool LensLive() const { return desktop_->Can().live; }  // without being asked to
  bool HearsEsc() override { return desktop_->Can().esc != Abilities::NoEsc; }

  void SendChord(uint16_t chord) override;
  void SendOwnKey(uint16_t chord) override;
  void MouseClick() override;
  void MouseButton(bool down) override;
  void MouseMove(int dx, int dy) override;
  void MouseWheel(int steps) override;

  // If nobody can see windows, all of these are false: also CanPan, for a button pressed on a show turns the slide.
  bool PresentationRunning() override { return Show().running; }
  bool ShowOpen() override { return Show().open; }
  bool ShowInFront() override { return Show().inFront; }
  bool ScreenFilled() { return Show().filled; }  // somebody may be looking: for messages
  bool CanPan() override;
  void Recenter() override;
  void IntoShow() override;
  void KeepInShow(bool on) override;
  void HideCursor(bool hide) override { desktop_->HideCursor(hide); }
  void HoldPointerSpeed(int level) override;
  void ReleasePointerSpeed() override;

  void SetLook(const Settings& s) override;
  void SetEffect(Effect e) override;
  void SetArea(Area a) override { desktop_->SetArea(a); }
  void Toast(const std::wstring& text) override { desktop_->Toast(text); }
  void ClearInk() override { desktop_->ClearInk(); }
  bool HasInk() override { return desktop_->HasInk(); }
  void RefreshLens() override { desktop_->RefreshLens(); }
  bool AnimationsOn() override { return desktop_->AnimationsOn(); }
  void ShowClock(const ClockView& v) override;
  void HideClock() override { desktop_->HideClock(); }

  void SaveSettings(const Settings& s) override { s.Save(); }

  LinuxSender* Sender() override { return sender_.CanSend() ? &sender_ : nullptr; }

 protected:
  // To the engine: set by the session before anything else happens, taken away at the end.
  std::function<void(TimerId)> onTimer_;
  std::function<void(const PointerReport&)> sentPointer_;
  std::function<void(uint16_t vk, bool down)> sentKey_;

  void StartSending();       // keyboard, mouse, pointer speed
  void StopSending();        // lets go of everything
  bool LookAtSending();      // every few seconds. True: CanSend has changed
  bool SpeedLocked() const { return speed_ && speed_->Locked(); }
  void ReleaseMouse();       // should a button still be held
  void FinishClicks();       // at the end: whatever still waits is sent now
  void WakeTimers() { ArmTimers(); }  // the timer of Qt stood still while the PC was asleep
  void RunTimers();
  bool Waiting(TimerId id) const { return timers_.Has(id); }
  // An effect or a drawing stays without a button being held, or not any more: only then Esc is taken from the show.
  // To be told whenever something has happened.
  void NeedEsc(bool stays);
  Effect Shown() const { return shown_; }

  // The only way out for keys and clicks. (The tests write them down instead.)
  virtual bool Ready() const { return sender_.CanSend(); }
  virtual void Press(uint16_t chord, ShowApp front) { sender_.Chord(chord, front); }
  virtual void Click() { sender_.MouseClick(); }
  virtual void Button(bool down) { sender_.MouseButton(down); }
  virtual void Move(int dx, int dy) { sender_.MouseMove(dx, dy); }
  virtual void Wheel(int steps) { sender_.MouseWheel(steps); }
  void CameBack(const PointerReport& r);  // what we have sent
  void CameBack(uint16_t vk, bool down);

  QObject here_;  // whatever is to happen later dies with it
  std::unique_ptr<Desktop> desktop_ = std::make_unique<NoDesktop>();  // never null

 private:
  void ArmTimers();
  void Send(uint16_t chord, ShowApp front);
  void Mouse(std::function<void()> what);
  void Through(int round);
  ShowState Show();

  TimerTable timers_;
  QTimer timer_;

  LinuxSender sender_;
  std::unique_ptr<QSocketNotifier> sent_;
  std::unique_ptr<linuxspeed::PointerSpeed> speed_;
  int speedLevel_ = 4;
  bool held_ = false;  // the left button, by us

  // Clicks wait until the desktop lets them through to what is below our window.
  enum class Pass { No, Asked, Yes } pass_ = Pass::No;
  int round_ = 0;
  std::vector<std::function<void()>> clicks_;
  QTimer passEnd_;

  bool stays_ = false, escTaken_ = false;
  int escSending_ = 0;  // our own Esc is on its way to the show
  Effect shown_ = Effect::None;
  bool boxed_ = false;  // see KeepInShow
};
