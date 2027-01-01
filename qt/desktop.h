// SPDX-License-Identifier: MIT
// Linux: what a way to draw has to do. X11, KDE and GNOME have nothing in common, so each has a class of its own behind this
// interface. It draws the effects, the message and the clock, and as they belong together it also knows the pointer,
// the windows of the others, the picture for the magnifier, and Esc.
//
// Between it and the engine is QtPlatform (platform_qt.*), which does what is the same everywhere: it sends keys and
// clicks, applies the rules (what is a show, which screen gets the clock), decides when Esc is needed and when a click
// has to go through. So a desktop only says what is there and does what it is told; it decides nothing.
//
// Rules for all of them:
// - One thread, the main one. No call may wait for long: the circle stands still meanwhile. A call that waits for an answer
//   of the desktop is only allowed in Start, Stop and Pointer, and only with a short limit.
// - Whatever happens (Stop, a crash, the other side goes): the screen is not left dim, the pointer not hidden, Esc not taken.
//   What outlives our process is taken back by CleanUpDesktops.
// - What it was told last it keeps, also while it cannot do it. When it can again, it does it from there without being asked.
// - It may call the host at any time, even from within a call of the host: that takes effect afterwards.
// - Nothing that is typed gets into the log, and no picture of the screen onto the disk, not even after a crash (KeepMemoryPrivate
//   in main.cpp).
//
// Keys, clicks and wheel of all other devices (Source::Other in the engine): X11 shows all of them to everybody. On Wayland
// no program sees what others are typed. There remains Esc, taken away from the show (TakeEsc), and clicks and the wheel on
// our own window while it has the pointer. /dev/input would show everything everywhere, but only to those who may read all
// keyboards, and a udev rule for that would let every program of the user read every password. What comes from the
// remotes (linux/input_linux.h) and what we send (linux/send_linux.h) is known without any of this. It may be told here
// once more; that does no harm.
#pragma once
#include <memory>

#include "../src/platform.h"
#include "windows_qt.h"

class LinuxSender;

// What works here, right now.
struct Abilities {
  bool draws = false;   // spotlight, squarelight, laser dot, pen, message, clock
  bool lens = false;    // the magnifier
  bool sees = false;    // Windows() is the truth. Else nobody can tell whether a presentation is running
  bool places = false;  // PointerTo works
  enum Esc { NoEsc, SeesEsc, TakesEsc } esc = NoEsc;  // SeesEsc: always, and the show gets it, too. TakesEsc: see TakeEsc
  bool paging = false;  // the keys and clicks of others that turn a slide are told (OtherKey, OtherPointer)
  bool live = false;    // the magnifier always shows what moves, there is nothing to choose
  bool operator==(const Abilities& o) const {
    return draws == o.draws && lens == o.lens && live == o.live && sees == o.sees && places == o.places && esc == o.esc && paging == o.paging;
  }
};

// For the settings window: something that does not work here, and what to do about it.
struct Note {
  enum About { General, Lens, Drawing, Timer } about = General;  // which page it belongs to; General comes first of all
  std::wstring text;
  bool todo = false;            // the user can do something about it: the tray says so, too
  std::wstring commands;        // to be typed in a terminal: shown so that they can be copied. Mostly empty
  std::wstring button;          // empty: none
  std::function<void()> press;
};

// The other side: what a desktop tells and asks. QtPlatform.
class DesktopHost {
 public:
  virtual ~DesktopHost() = default;
  virtual void AbilitiesChanged() = 0;  // Can() or Notes() has changed
  virtual void ScreensChanged() = 0;    // they came, went or moved. (Rebuild what is needed first.) Ends the effect
  virtual void OtherPointer(const PointerReport& r) = 0;    // clicks and the wheel of others, no motion
  virtual void OtherKey(uint16_t vk, bool down) = 0;        // only what CodeToVk (keys_linux.h) knows. Esc: down and up
  virtual void ClockMoved(int x, int y) = 0;                // the user has dragged it: as in ClockView
  virtual void DesktopGone(const char* why) = 0;            // nothing will ever work again (X server): the app ends
  virtual LinuxSender* Sender() = 0;  // our keyboard and mouse, for a click that has to be sent on; null: not allowed
};

class Desktop {
 public:
  virtual ~Desktop() = default;
  virtual const char* Name() const = 0;  // for the log

  // Once. False: not here, then the next one is tried. What it can do may come later (AbilitiesChanged). Nothing is shown yet.
  virtual bool Start(DesktopHost& host) = 0;
  virtual void Stop() = 0;  // takes everything off the screen at once and gives everything back. Nothing is told after it

  virtual Abilities Can() const = 0;
  virtual std::vector<Note> Notes() const { return {}; }  // texts in notes_qt.h

  // ---- what is there. As last heard of: these are asked often.
  virtual std::vector<DisplayBox> Screens() const = 0;  // the places, see OnePerPlace. A number below is an index into this
  virtual std::vector<WindowInfo> Windows() const { return {}; }  // from front to back; those that fill a screen and the one with the keyboard are enough
  virtual bool Pointer(double*, double*) { return false; }  // on the map of Screens; false: not known right now
  virtual bool AnimationsOn() const { return true; }

  // ---- what is shown
  virtual void SetLook(const Settings& s) = 0;
  virtual void SetEffect(Effect e) = 0;      // follows the pointer until None, which lets it fade out
  virtual void SetArea(Area) {}              // see Platform
  virtual void HideCursor(bool hide) = 0;    // with the magnifier only while there is a lens to see
  virtual void RefreshLens() = 0;            // the slide may have changed. Nothing to do for a live one
  virtual void ClearInk() = 0;               // fades out
  virtual bool HasInk() const = 0;           // false from ClearInk on
  virtual void Toast(const std::wstring& text) = 0;  // a second, on the screen with the pointer. Empty: ends it
  virtual void ShowClock(const ClockView& v, int screen) = 0;  // comes about once a second. Can be dragged with the mouse
  // The screen has just been locked, or the PC goes to sleep: what is on will end now. No made-up input until there is an effect again, for
  // that would be taken for the user, and a screen that has only just been locked would open again.
  virtual void Rest() {}
  virtual void HideClock() = 0;

  // ---- pointer, clicks and Esc
  virtual void PointerTo(int screen) = 0;    // into the middle of it
  // The pointer, or at least the effect, does not leave this screen. -1: it may go everywhere.
  virtual void KeepOn(int) {}
  // From the slide in the presenter view to the same place of the show. False: it is not on that, or nobody knows where that is.
  virtual bool IntoShow() { return false; }
  // A click, a drag or the wheel is about to be sent and has to reach what is below us. Call go once it would, now or
  // later. (After 300 ms it is sent anyway.) LetThroughEnd: that is over, the mouse button is up.
  virtual void LetThrough(std::function<void()> go) { go(); }
  virtual void LetThroughEnd() {}
  // Only with TakesEsc: from now on Esc comes to us (OtherKey) and to nobody else, or is given back. done: as soon as that is
  // so, now or later. (After 300 ms nobody waits any more.)
  virtual void TakeEsc(bool take, std::function<void()> done) { (void)take, done(); }
};

// Where nothing can be drawn. The remote pages, clicks and starts a show all the same.
class NoDesktop : public Desktop {
 public:
  const char* Name() const override { return "none"; }
  bool Start(DesktopHost&) override { return true; }
  void Stop() override {}
  Abilities Can() const override { return {}; }
  std::vector<DisplayBox> Screens() const override { return {}; }
  void SetLook(const Settings&) override {}
  void SetEffect(Effect) override {}
  void HideCursor(bool) override {}
  void RefreshLens() override {}
  void ClearInk() override {}
  bool HasInk() const override { return false; }
  void Toast(const std::wstring&) override {}
  void ShowClock(const ClockView&, int) override {}
  void HideClock() override {}
  void PointerTo(int) override {}
};

// The one for this session, started. Never null. (FREELIGHT_DESKTOP=x11, kde, gnome or none tries only that one.)
std::unique_ptr<Desktop> StartDesktop(DesktopHost& host);
// Takes back what a Freelight that has crashed left behind. Runs in a small process of its own, see guard_linux.h.
void CleanUpDesktops();
