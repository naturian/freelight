// SPDX-License-Identifier: MIT
// Wayland compositors with zwlr_layer_shell_v1: KDE Plasma, and with less Sway and others. One window of ours on the layer
// "overlay" for each place, on a connection of its own (desktop_layer_wire.*), filled by the Canvas. What only KDE can do is in
// kwin.*: which windows there are, the picture for the magnifier, Esc, and the way into the middle.
//
// While an effect is on, our windows take the pointer, on every screen: only so it is known where it is, and only so it can be
// hidden. Clicks then land on us. They go on to what is below by giving up the pointer: the windows let everything through, the pointer is
// moved by one and back (compositors only look again when it moves), and once it has left us, the click is sent. The same with a finger on a
// touch screen: what it taps gets the tap, at the same place.
// While there is only ink, a message or the clock, everything goes through anyway, but for the clock itself, which can be dragged.
#pragma once
#include <QtCore/QSocketNotifier>
#include <QtCore/QTimer>

#include <optional>

#include "canvas.h"
#include "desktop.h"
#include "desktop_layer_wire.h"
#include "kwin.h"
#include "slide_copy.h"

class LayerDesktop : public Desktop, private LayerWire::Host, private kwin::Link::Host {
 public:
  LayerDesktop();
  ~LayerDesktop() override;
  const char* Name() const override { return "kde"; }
  bool Start(DesktopHost& host) override;  // false: the compositor has no layer shell
  void Stop() override;

  Abilities Can() const override;
  std::vector<Note> Notes() const override;
  std::vector<DisplayBox> Screens() const override { return screens_; }
  std::vector<WindowInfo> Windows() const override;
  bool Pointer(double* x, double* y) override;
  bool AnimationsOn() const override;

  void SetLook(const Settings& s) override;
  void SetEffect(Effect e) override;
  void SetArea(Area a) override;
  void HideCursor(bool hide) override;
  void RefreshLens() override;
  void ClearInk() override;
  bool HasInk() const override { return canvas_.HasInk(); }
  void Toast(const std::wstring& text) override;
  void ShowClock(const ClockView& v, int screen) override;
  void HideClock() override;
  void Rest() override { resting_ = true; }

  void PointerTo(int screen) override;
  void KeepOn(int screen) override;
  bool IntoShow() override;
  void LetThrough(std::function<void()> go) override;
  void LetThroughEnd() override;
  void TakeEsc(bool take, std::function<void()> done) override;

 private:
  // LayerWire::Host
  void OutputsChanged() override { outputs_.start(); }
  void Sized(LayerWindow& w) override;
  void Free(LayerWindow& w) override;
  void Closed(LayerWindow&) override { outputs_.start(); }
  void Entered(LayerWindow& w, double x, double y) override;
  void Moved(LayerWindow& w, double x, double y) override;
  void Left() override;
  void Button(uint32_t code, bool down) override;
  void Wheel(bool sideways, double value) override;
  void Finger(LayerWindow& w, int id, bool down, double x, double y) override;
  void FingerUp(int id) override;
  void FingersGone() override;
  // kwin::Link::Host
  void KWinChanged() override;
  void WindowsChanged() override;
  void PointerAt(double x, double y) override;
  void EscPressed() override;

  bool Open();
  void Lost();  // the compositor is gone, or has thrown us out
  bool Look(bool always);  // at the outputs. True: they are others now
  void SetPlaces();
  void Soon();
  void Tick(bool stalled = false);
  void Paint(LayerWindow& w);
  bool Busy() const;  // the screen has not shown yet what we have drawn
  QRegion TakenOf(size_t place) const;
  void Input();
  void Nudge();
  void At(double x, double y);
  void JumpTo(double x, double y);
  void Known();
  bool Knows() const;
  void Wanted();
  bool Through() const { return theirs_ || ours_; }
  void GiveWay();
  void Went();
  void SendOn();
  void PassOn();
  void Drop();
  void Snap(int place, int number);
  void LookForSlide();

  DesktopHost* host_ = nullptr;
  LayerWire wire_;
  std::unique_ptr<kwin::Link> kwin_;
  std::unique_ptr<QSocketNotifier> heard_;
  std::vector<DisplayBox> screens_;
  std::vector<std::string> names_;  // the output of each place: its name and, after a slash, its number
  std::vector<std::unique_ptr<LayerWindow>> windows_;
  QTimer outputs_, again_;
  double lostAt_ = 0;
  int losses_ = 0;

  Canvas canvas_;
  SlideCopy copy_{[this] { Soon(); }};
  Effect effect_ = Effect::None;
  int keep_ = -1;  // the screen that the pointer is not to leave
  bool started_ = false;  // the canvas knows of the effect: before that we wait for the pointer
  bool more_ = false, dirty_ = false, posted_ = false;
  QTimer stalled_, tidy_, unknown_;
  std::optional<std::wstring> message_;  // waits for the pointer, too
  ClockView clock_;
  int clockOn_ = -1;

  // The pointer
  Canvas::Point at_;
  bool on_ = false;       // it is on a window of ours, which tells all about it
  bool told_ = false;     // the script of KWin tells whenever it moves
  double jumped_ = -1e9;  // when we last moved it ourselves
  double atSince_ = -1e9; // when we last heard of it
  bool dragging_ = false; // the clock
  std::map<int, Canvas::Point> fingers_;  // where they came down
  int dragger_ = -1;      // the finger that drags the clock, or the mouse
  bool resting_ = false;
  bool pointerShown_ = true;

  // Clicks on their way through
  bool theirs_ = false, ours_ = false;  // for the platform; for somebody at another mouse
  std::vector<std::function<void()>> go_;
  struct Sent {
    uint32_t code = 0;  // 0: the wheel; BTN_TOUCH: a tap
    bool sideways = false;
    double value = 0;
    Canvas::Point at;
  };
  std::vector<Sent> sent_;
  QTimer back_;

  // Pictures for the magnifier
  bool live_ = false;  // the magnifier, as far as it can be
  QTimer lens_;
  double dimmedUntil_ = 0;
  mutable FileStamp globals_;
  mutable std::optional<bool> animations_;
};
