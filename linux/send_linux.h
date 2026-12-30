// SPDX-License-Identifier: MIT
// Linux: sends keys, clicks, the wheel and motion through a keyboard and a mouse of its own (/dev/uinput),
// which work on X11 and on Wayland alike. Needs the udev rule.
//
// What was sent goes back to the engine from here, as Source::Other and after the call, with the key it
// asked for: see "Keys and mouse" in src/platform.h. The front end watches Fd() for that and calls
// Dispatch. Everything on one thread.
//
// libinput takes a button that changes twice within 25 ms for a worn-out one and swallows the second
// click of two. So a click lasts a moment, and what the mouse does next waits for it: that is sent from
// Dispatch, too. Only the calls are quick, never the clicks.
#pragma once
#include <deque>

#include "keys_linux.h"
#include "uinput_device.h"

class LinuxSender {
 public:
  using PointerFn = std::function<void(const PointerReport&)>;
  using KeyFn = std::function<void(uint16_t vk, bool down)>;

  LinuxSender() = default;
  LinuxSender(const LinuxSender&) = delete;
  LinuxSender& operator=(const LinuxSender&) = delete;
  ~LinuxSender() { Stop(); }

  // As early as possible: the desktop needs a moment to find the two devices. find: where a letter is
  // (FindLetter in layout_linux.h).
  void Start(PointerFn pointer, KeyFn key, FindKey find);
  void Stop();  // lets go of the mouse button
  // To be called every few seconds. True: CanSend has changed, so the engine wants ApplySettings.
  bool Check();
  bool CanSend() const { return keyboard_.IsOpen() && mouse_.IsOpen(); }

  int Fd() const { return timer_; }
  void Dispatch();

  void Chord(uint16_t chord, ShowApp front);  // Other for an own key of the user
  void MouseClick(uint16_t button = kLeft);  // another one is for somebody else's mouse that we pass on: only the left one is told
  void MouseButton(bool down);
  void MouseMove(int dx, int dy);  // the desktop's own acceleration applies, as for any mouse
  void MouseWheel(int steps);      // > 0 = up
  void MouseWheelSideways(int steps);  // > 0 = right. For others, too, and not told
  static constexpr uint16_t kLeft = 0x110;  // BTN_LEFT

  const VirtualDevice& Keyboard() const { return keyboard_; }  // for the tests
  const VirtualDevice& Mouse() const { return mouse_; }

 private:
  struct Echo {
    uint16_t vk = 0;  // 0: the mouse
    bool down = false;
    PointerReport pointer;
  };
  struct MouseStep {
    double at;
    std::vector<InputFrame> frames;
    Echo echo;
    bool tell;
  };
  bool Post(VirtualDevice& to, const std::vector<InputFrame>& frames);
  void Came(const Echo& e);
  void Button(uint16_t button, bool down);
  void Later(bool button, const std::vector<InputFrame>& frames, const Echo* echo);
  void SendDue();
  void Arm();

  VirtualDevice keyboard_, mouse_;
  PointerFn pointer_;
  KeyFn key_;
  FindKey find_;
  int timer_ = -1;
  std::vector<Echo> echoes_;
  std::deque<MouseStep> steps_;  // what the mouse still has to do
  double lastButton_ = -1e9;     // when the button changes or has changed last
  bool held_ = false;            // the left button, once everything is done
  bool told_ = false;  // why it does not work
};
