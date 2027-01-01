// SPDX-License-Identifier: MIT
// What the engine needs of the desktop it runs on: a clock, timers, keys and the mouse, the
// effects on the screen and the app around them. No Windows calls in here. Whatever a desktop
// cannot do does nothing, or says false.
#pragma once
#include "common.h"
#include "settings.h"

namespace demo {
struct What;
}

// The timers of the engine. The numbers left out belong to the Windows app (main.cpp): both
// share the timers of its hidden window.
enum TimerId : int {
  TIMER_HOLD = 1,
  TIMER_MOTION = 2,
  TIMER_SAVE = 5,
  TIMER_NAV = 9,
  TIMER_NAV_LIT = 10,
  TIMER_REPEAT = 11,
  TIMER_LENS = 12,
  TIMER_TALK = 13,
  TIMER_BREATH = 14,
  TIMER_BUZZ_END = 15,
  TIMER_FEEL = 16,
  TIMER_MOVE = 17,
  TIMER_CLOCK = 18,
  TIMER_SCREEN = 19,
  TIMER_FLASH = 20,
};

// The small clock on the presenter's own screen. Soon: after the first reminder; Flash: Over,
// inverted.
enum class ClockLook { Plain = 0, Soon, Over, Flash };
struct ClockView {
  std::wstring text;
  ClockLook look = ClockLook::Plain;
  bool big = false;
  int x = 0, y = 15;  // where on the screen, see TimerWindow::Place
};

// None of these may call back into the engine in a way that changes it (asking it for something,
// as the settings window does when it is painted, is fine).
class Platform {
 public:
  virtual ~Platform() = default;

  // What does not work here, or not yet. On Windows everything does.
  virtual bool CanSend() { return true; }          // keys and clicks; when it changes, ApplySettings
  virtual bool CanShow(Effect) { return true; }
  virtual bool SeesMotion(Model) { return true; }  // the pointer reports of that remote
  virtual bool HearsEsc() { return true; }         // Esc on any keyboard. Else no message may promise that it ends an effect

  // Time. The timers work like those of a window: they go off every ms milliseconds until they
  // are stopped, and starting one again starts its period again. They may be late, but never early
  // by Now(): some look only a few ms after the moment they wait for, and only once. (Qt's usual
  // timers may be 5 % early, Qt::PreciseTimer is what is needed there.)
  virtual double Now() const = 0;        // ms, never goes back, goes on while the PC sleeps
  virtual int LocalMinutes() const = 0;  // the time of day, in minutes since midnight
  virtual void StartTimer(TimerId id, int ms) = 0;
  virtual void StopTimer(TimerId id) = 0;

  // Keys and mouse. The engine has to see what it sends come back like input from any other
  // device, after the call and not during it: that is how the magnifier and the drawing notice
  // that the slide has changed. Windows does so by itself.
  virtual void SendChord(uint16_t chord) = 0;  // a virtual key with CHORD_* modifiers
  // The own key of the user: exactly this one, where SendChord may choose what the program in front knows.
  virtual void SendOwnKey(uint16_t chord) { SendChord(chord); }
  virtual void MouseClick() = 0;
  virtual void MouseButton(bool down) = 0;     // the left one
  virtual void MouseMove(int dx, int dy) = 0;
  virtual void MouseWheel(int steps) = 0;      // > 0 = up

  // The presentation and the pointer. Where the desktop does not let us see other windows, false
  // means "cannot tell": the talk timer then has to be started by hand.
  virtual bool PresentationRunning() = 0;
  virtual bool ShowOpen() = 0;     // a slide show is open, wherever the presenter view is
  virtual bool ShowInFront() = 0;  // ... and it is what has the keyboard
  virtual bool CanPan() = 0;       // would dragging pan here?
  virtual void Recenter() = 0;     // the pointer into the middle of the show
  virtual void IntoShow() {}       // ... out of the presenter view, to the same place of the slide
  // With a show on one of several screens the pointer does not leave that one; if it is elsewhere, it is put into the middle.
  // Said again and again while the button is held, until false.
  virtual void KeepInShow(bool) {}
  virtual void HideCursor(bool hide) = 0;
  virtual void HoldPointerSpeed(int level) = 0;  // the button is held (0..9)
  virtual void ReleasePointerSpeed() = 0;

  // The effects and the clock.
  virtual void SetLook(const Settings& s) = 0;
  virtual void SetEffect(Effect e) = 0;
  // Only for the squarelight: said before SetEffect, and again while it is shown. Drag: a new area begins where the pointer
  // is, and its other corner follows. Stay: it remains as it is now.
  virtual void SetArea(Area) {}
  virtual void Toast(const std::wstring& text) = 0;
  virtual void ClearInk() = 0;
  virtual bool HasInk() = 0;
  virtual void RefreshLens() = 0;
  virtual bool AnimationsOn() = 0;
  virtual void ShowClock(const ClockView& v) = 0;  // if there is a screen only the presenter sees
  virtual void HideClock() = 0;

  // The app.
  virtual void StatusChanged() = 0;  // tray and settings window
  virtual void LiveChanged() = 0;    // only the live parts of the settings window
  virtual void Pressed(const demo::What&) {}  // a button was really pressed: what it does, for the settings window
  virtual void Notify(const wchar_t* title, const wchar_t* text) = 0;
  virtual void SaveSettings(const Settings& s) = 0;
};
