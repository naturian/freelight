// SPDX-License-Identifier: MIT
// Linux: how fast the pointer follows the remotes while the highlight button is held. Their own setting
// (Presenter) changes it only a little.
//
// The desktops have a speed for each mouse, but each keeps it elsewhere, GNOME has only one for all mice, and
// a crash would leave it changed. So, only while the button is held and only if the speed is not the
// usual one: we take the mouse of the remote for ourselves (EVIOCGRAB) and pass on what it does through a
// mouse of our own, with the motion scaled.
//
// The remote must never be left without function:
// - However we end, the kernel gives the mouse back at once, and our own is gone with its buttons.
// - A thread of its own does it, so a front end that hangs changes nothing.
// - Nothing is taken before our own mouse is old enough for the desktop to know it, nor while a button is
//   down, nor from a device that has other keys as well. Any error: given back. A second without motion: given back
//   until it moves again, so should the end of a hold ever get lost, a still mouse is not ours.
// Only if the whole process is stopped (a debugger, SIGSTOP) in the middle of a hold, the pointer of the
// remote stands still until it goes on or is ended.
//
// What else is connected to the same receiver is faster or slower for that moment, too.
#pragma once
#include <memory>
#include <string>

namespace linuxspeed {
// What the motion is multiplied with at a level of Freelight (0..9, 4 = unchanged). As on Windows.
double Factor(int level);

class PointerSpeed {
 public:
  // For the tests: the name of the only device to take, and where the files are.
  explicit PointerSpeed(const std::string& onlyThis = "", const std::string& dev = "/dev/input");
  PointerSpeed(const PointerSpeed&) = delete;
  PointerSpeed& operator=(const PointerSpeed&) = delete;
  ~PointerSpeed();  // gives everything back

  // None of them waits. Prepare: at the start and when the settings change, so that our mouse is known to the
  // desktop by the first hold. Without it the first hold does it, and is as fast as ever.
  void Prepare(int level);
  void Hold(int level);  // the button is held; again and again does no harm
  void Release();
  bool Holding() const;  // the mouse of a remote is ours right now
  bool Locked() const;   // the mouse of a remote is there, but may not be opened: the udev rule is missing

  struct Impl;

 private:
  std::unique_ptr<Impl> impl_;
};
}  // namespace linuxspeed
