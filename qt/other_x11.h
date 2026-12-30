// SPDX-License-Identifier: MIT
// X11: the keys, clicks and the wheel of all other devices, from the raw events of XInput2, for X11Desktop. X11 sends them to every
// program that asks, whoever has the keyboard, so Esc, paging and clicks are seen while the show gets them, too.
//
// Two kinds of devices are told apart by their numbers. Our own ones (/dev/uinput): what they send the engine has heard from LinuxSender
// already, and the motion of a remote passed on with another speed it knows from the remote itself. And the remotes and their
// receivers, which linux/input_linux.h reads. Of these only Esc is told once more: where the udev rule is missing nobody else hears the
// keyboard at a shared receiver, and Esc has to end an effect always.
//
// What is typed is looked at and forgotten: nothing of it is kept or logged.
#pragma once
#include <functional>
#include <map>
#include <string>

#include "../linux/layout_linux.h"

class DesktopHost;
typedef struct _XDisplay Display;
typedef union _XEvent XEvent;

namespace x11 {
enum class Whose { Others, Ours, Remote };
Whose WhoseDevice(const std::string& name, uint16_t vendor, uint16_t product);
// Buttons as X11 counts them: 1 is the left one, 4 and 5 are the wheel. False: of no interest.
bool PointerOf(int button, bool down, PointerReport* r);
}  // namespace x11

class OtherX11 {
 public:
  bool Start(Display* d, int opcode, DesktopHost& host);  // false: no raw events here
  void Stop() { d_ = nullptr; }
  void Motion(bool on);  // tells onMotion, which costs something whenever a mouse moves: only while an effect follows it
  bool Handle(XEvent& e);  // false: not for us
  void KeysChanged() { layoutStale_ = true; }  // another layout, or another keyboard

  std::function<void()> onMotion;       // of any device; where the pointer is now has to be asked
  std::function<bool()> onOwnWindow;    // is this click for a window of ours (the clock is dragged)? Then the slides do not hear of it
  std::function<bool()> locked;         // somebody types a password

 private:
  x11::Whose Of(int device);
  uint16_t Key(int code);

  Display* d_ = nullptr;
  int opcode_ = -1;
  bool motion_ = false;
  DesktopHost* host_ = nullptr;
  std::map<int, x11::Whose> devices_;
  KeyLayout layout_;
  bool layoutStale_ = true;
  double layoutAt_ = -1e9;
};
