// SPDX-License-Identifier: MIT
// What Freelight does with the remotes: which effect a press shows, what the buttons do, talk
// timer, breathing exercise, alarm. It knows no window and no thread: the front end (main.cpp on
// Windows) passes on what happens, one thing after the other on a single thread, and the engine
// tells the Platform and the two remotes what to do.
#pragma once
#include "common.h"

#include <utility>

#include "nav.h"
#include "platform.h"
#include "remote_link.h"
#include "settings.h"
#include "talk.h"

// Where a key press or a pointer report came from.
enum class Source : int {
  Other = 0,       // not a Spotlight
  Spotlight2,      // over Bluetooth
  SharedReceiver,  // a receiver that may also carry other devices
  Spotlight1,      // Bluetooth or its own receiver
};

struct PointerReport {
  int dx = 0, dy = 0;
  bool leftDown = false, leftUp = false, wheel = false;
  bool noButtonFlags = false;  // nothing about any button in it, only motion (or not even that)
};

class Engine {
 public:
  Engine(Platform& os, RemoteLink& spotlight2, RemoteLink& spotlight1);
  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  // Once, with the settings loaded into Prefs() and before the remotes start. Then hand each
  // remote its PresenterConfig, and call ApplySettings when tray and screen are ready.
  void Start();
  void Shutdown();  // lets go of a mouse button that is still held
  void AllReleased();  // the PC falls asleep: whatever is held, its release may never arrive

  Settings& Prefs() { return s_; }
  RemoteLink::Config PresenterConfig(Model m) const;
  void ApplySettings();  // they were loaded again
  void PrefsChanged();   // ... or changed by the user: saves them, too
  void SaveSoon();       // something changed that only needs to be saved
  void ResetToDefaults();
  void Replace(const Settings& s);  // by the ones from a file, see Settings::Import
  void TogglePause();
  void Latch(Effect e);  // switches an effect on or off
  Effect Latched() const { return latched_; }
  // An effect is on that no button holds: now Esc has to end it.
  bool Stays() const { return latched_ != Effect::None || frozen_ != Effect::None; }
  void Preview(Effect e) {
    previewEffect_ = e;
    UpdateEffect();
  }
  void ToggleTimer() { talk_.Running() ? StopTimer() : StartTimer(); }
  void ToggleBreath();
  void RefreshClock() { UpdateTimerWindow(); }  // the screens have changed
  void SetOtherApp(const wchar_t* name) { otherApp_ = name; }  // it fights with us for the remote, or null

  // What happens. Keys and pointer reports are needed from every device, not only from the
  // remotes (Source::Other): Esc on any keyboard ends an effect that stays and wipes the drawing,
  // and paging with the keyboard or clicking wipes it and has the magnifier look again.
  void OnRemoteEvent(WPARAM w, LPARAM l);  // PresenterEvent | Model << 8, value
  void OnPointer(Source from, const PointerReport& m);
  void OnKey(Source from, uint16_t vk, bool down);  // releases, too
  void OnTimer(TimerId id);

  // For the settings window and the tray.
  std::wstring StatusLine();
  int StatusLevel();
  bool HasActionButton(Model m) { return r_[m].p.HasActionButton(); }
  bool HasPointerSpeed() { return r_[0].p.HasPointerSpeed() || r_[1].p.HasPointerSpeed(); }
  bool HasPressure(Model m) { return r_[m].p.HasPressure(); }
  LPARAM RemoteButtons(Model m) {
    const Remote& r = r_[m];
    return r.buttons | (r.MotionLight() ? LPARAM(BTN_SOFT) : 0) | (NowMs() < r.navUntil ? r.navLit : 0);
  }
  bool RemoteConnected(Model m) { return r_[m].p.Connected(); }
  std::wstring TimerLine();
  bool TimerRunning() { return talk_.Running(); }
  double BreathMs() { return breathStart_ < 0 ? -1 : NowMs() - breathStart_; }

 private:
  // What the steps of the Spotlight 2 are for the remote, 1 to 100.
  static constexpr int kStepLevel[] = {30, 60, 100};
  // Haptic waveforms of feature 0x19B0.
  static constexpr uint8_t kWaveSharp = 0x00;
  static constexpr uint8_t kWaveSubtle = 0x04;
  // A finger leaving a hard press passes through the light one for up to this long (ms).
  static constexpr double kLettingGo = 350;

  // One of the two remotes: its connection and what its buttons are doing right now.
  struct Remote {
    Remote(Model m, const Platform& os, RemoteLink& link) : model(m), p(link), os_(os) {}
    const Model model;
    RemoteLink& p;
    PressLogic presses;
    LPARAM buttons = 0;
    double lastButtonChange = -1e9;
    double motionUntil = 0;  // the pointer is moving: the highlight button is held
    double motionBurstStart = 0;
    int motionBurst = 0;
    double holdHardUntil = 0;
    double hardUp = -1e9;    // when the hard press ended
    double heldSince = 0;
    int heldPath = 0;        // how far the pointer was moved in it
    int heldMotion = 0;      // pointer reports during this hold
    bool movedInHold = false;  // the remote does move the pointer while we take the hold over
    int stillHolds = 0;
    int repeats = 0;
    double lastNudge = -1e9;
    LPARAM navLit = 0;
    double navUntil = 0;
    KeyAction repeat = KeyAction::Default;
    // Back or next is held and the remote's motion does something.
    KeyAction move = KeyAction::Default;
    int moveX = 0, moveY = 0;    // not yet turned into a step
    int movedX = 0, movedY = 0;  // in all, for the log
    int moves = 0;
    bool dragging = false;       // the left mouse button is down for panning
    bool batteryLow = false;     // told about it since the last charge
    bool batteryBuzz = false;    // ... but not yet felt: with the next press
    double swallowTaps = 0;      // a tap just ended a frozen effect, so this one does nothing
    // Set by a press: holding the highlight button shows this instead of the usual effect.
    Effect holdFx = Effect::None;
    Effect usual = Effect::None;  // the usual effect, to notice when it is changed in Settings
    // For the settings window, which shows what a press does.
    int holdTold = -1;            // demo::kLight or kHard: told that this is held
    double lastPress = 0;         // when a press that may wait for a second one came in

    // The light press, when it is left to the remote: it is held while the remote moves the
    // pointer (its gyro reports constantly while the button is down).
    bool MotionLight() const { return p.LightFromMotion() && NowMs() < motionUntil; }
    bool Held() const { return (buttons & (BTN_SOFT | BTN_HARD)) || MotionLight(); }
    // Letting go of a hard press passes through the light press for a moment.
    // Left to the remote, the light press only counts once motion arrives after that.
    bool StillHard(double now) const {
      return now < holdHardUntil || (!(buttons & BTN_SOFT) && motionUntil - 250 < hardUp + kLettingGo);
    }

   private:
    double NowMs() const { return os_.Now(); }
    const Platform& os_;
  };

  double NowMs() const { return os_.Now(); }  // hides the real clock: the tests have their own
  bool AnyHeld() const { return r_[0].Held() || r_[1].Held(); }
  // What a press does. One that chooses an effect that cannot be shown here counts as not set: the
  // remote goes on doing what it does by itself.
  KeyAction ActionOf(Model m, Gesture g) const {
    const KeyAction a = s_.keys[m].act[g];
    return HoldEffect(a) == Showable(HoldEffect(a)) ? a : KeyAction::Default;
  }
  Effect Showable(Effect e) const { return e == Effect::None || os_.CanShow(e) ? e : Effect::None; }
  Effect Desired(const Remote** by = nullptr, bool* hard = nullptr) const;  // by: whose button, if one is held
  void UpdateEffect();
  void KeepInShow();
  void OnButtons(Remote& r, LPARAM mask);
  void OnHold(Remote& r);
  void OnHoldEnd(Remote& r);
  void Released(Remote& r);
  void OnPresses(Remote& r, LPARAM mask, LPARAM old);
  void ShowNav(Remote& r, LPARAM bits);
  void Tell(const Remote& r, Gesture g, KeyAction a);
  void TellHolds();
  Effect HoldAfter(const Remote& r, KeyAction a) const;
  void Do(Remote& r, KeyAction a, Gesture g);
  void OnMove(Remote& r, int dx, int dy);
  void EndMove(Remote& r);
  void SlideTurned();
  bool Unfreeze();
  void Freeze(Remote& r, bool hard);
  void MotionEnded();
  bool Keeps(Effect e) const { return s_.freeze || (e == Effect::Spotlight && frozenArea_ && s_.spotDraw); }  // after letting go
  bool DrawsArea(Model m) const;  // a button of this remote does
  Area AreaNow() const;
  // What holding lightly / pressing hard shows.
  Effect LightEffect(const Remote& r) const { return Showable(r.holdFx != Effect::None ? r.holdFx : s_.keys[r.model].light); }
  Effect HardEffect(const Remote& r) const { return Showable(s_.keys[r.model].second); }
  void CheckBattery(Remote& r);
  void OnClock();
  void UpdateTimerWindow();
  void FlashClock(int ms, const std::wstring& text = L"");
  void ArmLens();
  void StartTimer();
  void TimerStarted();
  void StopTimer();
  void OnTalkTick();
  void OnBreathTick();
  void StopBreath();
  void OnSlideButton(bool next);
  void Buzz(int pulses, uint8_t wave = kWaveSharp, Remote* only = nullptr, bool asSet = false);
  void OnRemoteMotion(Remote& r);
  Remote* Heard(Source from, bool pointer);
  bool Sure(const Remote* r, Source from) const;
  void ScreenChanges();
  void MaybeNextSlide();
  void Haptic(Remote& r, uint8_t wf) {
    if (s_.haptics != HapticMode::Off) r.p.PlayHaptic(wf);
  }
  void SendKeyTap(WORD vk) { os_.SendChord(vk); }

  Platform& os_;
  Settings s_;
  Remote r_[MODEL_COUNT];

  TalkTimer talk_;
  int talkShown_ = 0;         // minute shown in the tray
  double breathStart_ = -1, breathEnd_ = -1e9;
  Breath::Phase breathPhase_ = Breath::Done;
  double flashUntil_ = 0;      // the clock is large and blinks
  std::wstring flashText_;     // ... showing this, if it would not show the time left
  int alarmSet_ = -1, lastClock_ = 0;  // the alarm as last seen, and the minute of the last look
  Effect frozen_ = Effect::None;       // stays on the screen after letting go
  bool frozenArea_ = false;    // ... and is an area that was drawn
  Area area_ = Area::None;     // as last told
  bool boxed_ = false;         // the pointer is kept on the show
  bool areaDone_ = false;      // the area of this hold is drawn, though the button may still be held lightly
  int areaPath_ = 0;           // how far the pointer was moved for it
  double buzzUntil_ = -1;     // vibration stays on in the remote for the pulses
  int feltStrength_ = -1, feltStep_ = -1;  // vibration strengths the remotes last demonstrated
  double screenChanged_ = -1e9;  // when a key or click last changed what is on the screen
  int keyLogs_ = 0;
  bool oneFromMotion_ = false;  // Spotlight 1: see the hold as pointer motion (until restart)
  Effect latched_ = Effect::None;  // switched on, stays without holding a button
  Effect previewEffect_ = Effect::None;
  Effect shown_ = Effect::None;
  bool shownFromRemote_ = false;
  double lastEffectEnd_ = -1e9;
  const wchar_t* otherApp_ = nullptr;
};
