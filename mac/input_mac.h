// SPDX-License-Identifier: MIT
// macOS: what the remotes and all other devices send, for the engine. Two ways side by side:
//
// - The mouse and the keyboard of the remotes (or their receivers) are read through IOKit, one by
//   one, while the system goes on getting their input. Only here it is known where a motion came
//   from, and only here a motion report without any motion can be seen.
// - An event tap that only listens sees the keys, clicks and the wheel of everything, trackpads
//   included. It cannot tell the devices apart, so all of it is Source::Other.
//
// What a remote types or clicks therefore arrives twice, once as the remote and once as Other. That
// does no harm: for Other the engine only ends an effect that stays, wipes the drawing and looks at
// the slide again, and doing that twice within milliseconds is the same as once. What counts
// presses, starts the timer or sees a hold needs a remote as the source. (tests/test_mac.mm
// checks it.) So nothing has to be guessed away here. Motion is not taken from the tap at all.
//
// Both need the permission "Input Monitoring". Everything runs on the main thread.
#pragma once
#include "../src/engine.h"
#include "../src/report.h"

class MacInput {
 public:
  using PointerFn = std::function<void(Source, const PointerReport&)>;
  using KeyFn = std::function<void(Source, uint16_t vk, bool down)>;
  void Start(PointerFn pointer, KeyFn key);
  void Stop();
  // To be called every few seconds: opens what could not be opened yet (no permission, a device
  // that was still waking up), and switches the tap on again should macOS have switched it off.
  void Check();
  // The permission is there, but macOS still refuses: it wants the app to be started again.
  bool NeedsRestart() const;
  bool Hears(Source from) const;  // is a mouse of this kind being listened to?
  bool HearsKeys() const;         // of every keyboard: Esc

  static bool Allowed();   // Input Monitoring
  static bool Answered();  // the user has decided about it

  // What one raw report of a remote says, told to the engine. (Here for the tests, too.)
  static void PassOn(Source from, ReportDecoder& decoder, const uint8_t* report, size_t n, const PointerFn& pointer,
                     const KeyFn& key);

  struct Impl;

 private:
  Impl* impl_ = nullptr;
};
