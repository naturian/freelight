// SPDX-License-Identifier: MIT
// Finds the Spotlight 2 (Bluetooth or Logi Bolt), keeps it configured across
// sleep/wake, and reports button presses to the main window. All blocking
// HID++ traffic happens on a worker thread; button events are posted to the UI
// straight from the HID reader thread so there is no added latency.
#pragma once
#include "common.h"

#include <condition_variable>
#include <memory>
#include <set>
#include <thread>

#include "hidpp.h"
#include "remote_link.h"

class Presenter : public RemoteLink {
 public:
  explicit Presenter(Model model = SPOTLIGHT_2) : model_(model) {}
  // Events (PresenterEvent | model << 8, value) go to sink, from threads of our own.
  using Sink = std::function<void(WPARAM, LPARAM)>;
  void Start(Sink sink);
#ifdef _WIN32
  void Start(HWND notify) {  // ... or as WM_APP_PRESENTER messages to a window
    if (!notify) return Start(Sink());
    Start([notify](WPARAM w, LPARAM l) { PostMessageW(notify, WM_APP_PRESENTER, w, l); });
  }
#endif
  void Stop();
  void Configure(const Config& c) override;
  void PlayHaptic(uint8_t waveform) override;
  void PlayBreath(int step) override;
  // An alarm: this many strong pulses in a row, even if the remote has been resting. urgent:
  // time is up (the Spotlight 2 has a gentle and an insistent vibration).
  void PlayAlarm(int pulses, bool urgent = false) override;
  void StopAlarm() override;
  void Rescan() override;
  void Reconfigure() override;
  // The remote is being used (the app saw it move the pointer): check its setup now.
  void Activity() override;
  // Release the device so that another program can use it.
  void Pause(bool pause, bool wait = true);
  void WaitPaused();
  void LetGo(LPARAM bits);  // these buttons can no longer report their release

  bool Connected() const override { return connected_.load(); }
  int Transport() const override { return transport_.load(); }  // 0 none, 1 Bolt receiver, 2 Bluetooth
  int Battery() const override { return battery_.load(); }      // -1 unknown
  bool Charging() const override { return charging_.load(); }
  bool HasHaptics() const { return hasHaptics_.load(); }
  bool HasActionButton() const override { return hasAction_.load(); }
  bool HasPointerSpeed() const override { return hasSpeed_.load(); }
  bool HasPressure() const override { return hasPressure_.load(); }  // force needed is adjustable
  // True while the light press is left to the remote: the app treats the remote moving the
  // pointer as "light press held".
  bool LightFromMotion() const override { return lightFromMotion_.load(); }
  // Behind a receiver that other devices also use, pointer motion could be theirs.
  bool ReceiverShared() const override { return receiverShared_.load(); }
  bool Paused() const override { return paused_.load(); }
  std::wstring DeviceName() const override;

 private:
  void Run();
  bool TryConnect();
  void Adopt(std::unique_ptr<hidpp::Device> d, const std::string& name);
  void Disconnect();
  void UndoLaserRemap();
  void ApplyConfig(bool deviceForgot);
  void RestoreDevice();
  void QuickCheck();
  uint8_t DivertFlags(uint16_t cid, bool on, bool motion = false) const;
  void ApplySpeed(int level);
  bool Pulse(uint8_t waveform, bool strong, bool wait);
  uint8_t gentleWave_ = 0, urgentWave_ = 0;  // Spotlight 2: waveforms that really vibrate
  void StepAlarm();
  void StepBreath();
  void StopBreath();
  void StepHum();
  double alarmAt_ = 0;  // when the next pulse is due
  int alarmSent_ = 0, alarmMisses_ = 0;
  bool alarmLoud_ = false;  // Spotlight 2: at full strength for the alarm
  void SetHapticLevel(bool loud);
  void ReadForceButtons();
  bool EnableForceButtons();  // false = could not be delivered, try again
  void ApplyPressure(int level, bool always);
  bool CheckPressure(int level);
  void ReadBattery();
  void OnNotify(const uint8_t* r, size_t n);
  void OnGone();
  void Post(WPARAM ev, LPARAM v) { if (sink_) sink_(ev | WPARAM(model_) << 8, v); }
  bool Mine(uint16_t pid) const;

  const Model model_;
  Sink sink_;
  std::thread th_;
  mutable std::mutex m_;
  std::condition_variable cv_;
  // requests (guarded by m_)
  bool quit_ = false, rescan_ = true, reconfigure_ = false, gone_ = false;
  bool checkReq_ = false;  // a light press just started: check the setup now
  bool pauseReq_ = false, resumeReq_ = false, cfgDirty_ = true;
  std::vector<uint8_t> hapticQueue_;
  int alarm_ = 0;  // pulses still to play
  bool alarmUrgent_ = false;
  bool breath_ = false, breathStop_ = false;  // a breath to play; the one playing is to end
  int hum_ = 0;  // Spotlight 1: vibrates on and on this strongly (0 to 100)
  double humAt_ = 0, humUntil_ = 0;
  double breathUntil_ = 0;                     // the remote is playing one, at most until then
  unsigned alarmId_ = 0;  // goes up with every new alarm
  Config cfg_;
  std::wstring name_;
  std::condition_variable pausedCv_;

  // worker thread only
  std::unique_ptr<hidpp::Device> dev_;
  std::vector<hidpp::Control> controls_;
  std::set<uint16_t> diverted_;
  std::set<uint16_t> moving_;  // diverted ones that report motion as well
  int speedApplied_ = -1;
  int speedTries_ = 0;
  bool speedSent_ = false;     // put it back when we let go of the remote
  void SetBattery(uint8_t level, uint8_t status);
  std::set<uint16_t> unsupported_;  // controls the remote said it does not have
  double lastAttempt_ = -1e9, lastBattery_ = 0, lastReconfigure_ = 0;
  double retryAt_ = 0, nextCheck_ = 0;
  int retryRounds_ = 0;
  bool readBackUnreliable_ = false;
  bool needSetup_ = false;  // some button could not be set up yet
  int failedAttempts_ = 0;
  uint64_t presence_ = 0;   // HidPresence at the last look
  int checkLogs_ = 0;       // limits the log lines QuickCheck writes
  // Force sensing (0x19C0): how hard each pressure-sensing button must be pressed.
  struct ForceButton {
    uint8_t index = 0;
    bool changeable = false, curOk = false, appliedOk = false;
    uint16_t def = 0, max = 0, min = 0, cur = 0;
    uint16_t applied = 0;  // what the remote reported back after we set it
  };
  std::vector<ForceButton> force_;
  bool forceReportingOn_ = false;
  int pressureApplied_ = -1;
  // Writes a force value in the layout the remote reads back (fresh = a read just done).
  hidpp::Reply WriteForce(ForceButton& f, uint16_t value, const hidpp::Reply* fresh);

  // read from reader threads
  std::atomic<bool> hasBreath_{false};  // the remote has a waveform for a whole breath
  std::atomic<uint8_t> devIdx_{0xFF}, idxReprog_{0}, idxHaptic_{0}, idxBattery_{0},
      idxWireless_{0}, idxForce_{0}, idxVibrate_{0}, idxSpeed_{0};
  std::atomic<bool> viaReceiver_{false}, unifiedBattery_{true};
  std::atomic<LPARAM> buttons_{0};
  std::atomic<uint16_t> hardCid_{0};  // extra control that means "hard press" (Config::hardCid)
  std::atomic<int> otherMessages_{0};

  // status
  std::atomic<bool> lightFromMotion_{false}, receiverShared_{false};
  std::atomic<bool> connected_{false}, charging_{false}, hasHaptics_{false}, hasAction_{false},
      hasPressure_{false}, hasSpeed_{false}, paused_{false};
  std::atomic<int> transport_{0}, battery_{-1};
};
