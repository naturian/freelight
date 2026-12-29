// SPDX-License-Identifier: MIT
// Linux: the keys, clicks and the wheel of all other devices (Source::Other). The engine wants them so
// that Esc on any keyboard ends an effect that stays, and so that paging by hand wipes the drawing and
// has the magnifier look again. No other key is of interest.
//
// How to get them depends on the desktop, so each has a class of its own behind this interface:
//
//   X11        XInput2 raw events of the root window show everything, without any permission.
//   Wayland    No program sees what others are typed. What remains:
//              - Esc as a global shortcut: portal "GlobalShortcuts" (KDE 5.27 and later, GNOME 48 and later). It
//                takes the key away from the show, so only while an effect stays (EffectStays).
//              - Clicks and the wheel on our own window that shows the effect, while the pointer is over it.
//              - Paging by keyboard: nothing.
//   evdev      /dev/input shows everything everywhere, but only to those who may read all keyboards. A
//              udev rule for that would let every program of the user read every password typed, so
//              70-freelight.rules does not have one. The way to do it right would be a small service of its
//              own as root that passes on nothing but "Esc" and "a key that pages". Not built.
//
// What comes from the remotes (input_linux.h) and what we send (send_linux.h) is known without any of this.
// It may come here once more; that does no harm (see mac/input_mac.h). Whoever can tell the devices apart
// may leave out those whose name begins with kOurDevices.
#pragma once
#include "../src/engine.h"

constexpr char kOurDevices[] = "Freelight";

class OtherInput {
 public:
  using PointerFn = std::function<void(const PointerReport&)>;       // clicks and wheel, no motion
  using KeyFn = std::function<void(uint16_t vk, bool down)>;         // only what CodeToVk knows
  enum Sees : int { Nothing = 0, Escape = 1, Paging = 2, Clicks = 4, Wheel = 8, Everything = 15 };

  virtual ~OtherInput() = default;
  // Calls back on the thread that calls Start, from its event loop and never from within Start.
  virtual bool Start(PointerFn pointer, KeyFn key) = 0;
  virtual void Stop() = 0;
  // Sees, or-ed. Without Escape no message may promise that Esc ends the effect. May change while running (the user
  // answers the portal).
  virtual int CanSee() const = 0;
  // An effect stays on the screen without a button being held: now Esc is needed, and only now.
  virtual void EffectStays(bool) {}
};
