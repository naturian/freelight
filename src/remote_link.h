// SPDX-License-Identifier: MIT
// What the engine needs of the connection to one remote. Presenter is the real one; the tests of
// the engine use a made-up one, without threads and without a remote.
#pragma once
#include "common.h"

#include <set>

#include "hidpp.h"

class RemoteLink {
 public:
  struct Config {
    // Leave the light press to the remote and tell it apart by the pointer moving (the
    // app does that): on the Spotlight 2, taking the light press over stops the remote
    // from reporting the hard press at all.
    bool lightFromMotion = true;
    bool divertSoft = true;
    bool divertHard = true;
    bool divertAction = false;
    bool divertTap = false;     // short taps on the highlight button are reported to us
    bool holdFromMotion = false;  // no hard press: leave the hold to the remote all the same
    std::set<uint16_t> divertKeys;  // back / next, short or held, that have an action
    std::set<uint16_t> moveKeys;    // ... of these, held ones that also report motion (PE_MOVE)
    int pointerSpeed = hidpp::kSpeedDefault;  // 0..9
    bool hapticEnabled = true;
    int hapticLevel = 60;
    int pressure = 2;  // hard press force: 0 lightest, 1 soft, 2 medium, 3 firm
    uint16_t hardCid = 0;  // the hard press arrives as this control too (0 = only 0x01A8)
    bool operator==(const Config& o) const {
      return divertSoft == o.divertSoft && divertHard == o.divertHard &&
             divertAction == o.divertAction && divertTap == o.divertTap &&
             holdFromMotion == o.holdFromMotion && divertKeys == o.divertKeys &&
             hapticEnabled == o.hapticEnabled &&
             hapticLevel == o.hapticLevel && pressure == o.pressure && hardCid == o.hardCid &&
             lightFromMotion == o.lightFromMotion && moveKeys == o.moveKeys &&
             pointerSpeed == o.pointerSpeed;
    }
  };

  virtual ~RemoteLink() = default;
  virtual void Configure(const Config& c) = 0;
  virtual void PlayHaptic(uint8_t waveform) = 0;
  virtual void PlayAlarm(int pulses, bool urgent) = 0;
  virtual void StopAlarm() = 0;
  // The breathing exercise, step 0: in, 1: a little more, 2: out, 3: over. Pulses, unless the
  // remote can do better.
  virtual void PlayBreath(int step) {
    if (step < 3) PlayAlarm(step == 2 ? 2 : 1, false);
  }
  virtual void Rescan() = 0;
  virtual void Reconfigure() = 0;
  virtual void Activity() = 0;

  virtual bool Connected() const = 0;
  virtual bool Paused() const = 0;
  virtual int Transport() const = 0;
  virtual int Battery() const = 0;
  virtual bool Charging() const = 0;
  virtual std::wstring DeviceName() const = 0;
  virtual bool LightFromMotion() const = 0;
  virtual bool ReceiverShared() const = 0;
  virtual bool HasActionButton() const = 0;
  virtual bool HasPointerSpeed() const = 0;
  virtual bool HasPressure() const = 0;
};
