// SPDX-License-Identifier: MIT
#pragma once
#include "common.h"

enum class Effect : int { None = 0, Spotlight, Magnifier, Laser, Draw, Count };
enum class HapticMode : int { Off = 0, HardPress = 1, EveryPress = 2 };
const wchar_t* EffectName(Effect e);       // "Spotlight", ...
const char* EffectKey(Effect e);           // "spotlight", ... (ini)
Effect EffectFromKey(const std::string& s, Effect fallback);

// The clear part of the spotlight, and the magnifier. Angular: a rectangle, as wide as its ratio says.
enum class Form : int { Round = 0, Angular, Count };

// The spotlight can also be an area that is drawn while the button is held, from one corner to the other, and stays.
enum class Area : int { None = 0, Drag, Stay };  // None: it has its usual shape and follows the pointer

// What a press does. Default = what the remote does by itself (see ActionLabel).
enum class KeyAction : int {
  Default = 0, Nothing, MouseClick,
  HoldSpotlight, HoldMagnifier, HoldLaser, HoldDraw,
  PreviousSlide, NextSlide, FirstSlide, LastSlide, StartShow, ContinueShow, EndShow,
  BlackScreen, WhiteScreen, NextEffect, ClearDrawing, RestartTimer, Breathe,
  VolumeUp, VolumeDown, Mute, PlayPause,
  PageBack, PageForward,             // held back / next only: page on until it is let go
  MoveScroll, MoveVolume, MovePan,   // held back / next only: hold and move the remote
  Custom, Count                      // Custom: the key combination in KeyPrefs::chord
};

// Every press that can be given an action. The highlight button shows its effect while held.
enum Gesture : int {
  G_TAP = 0, G_TAP2, G_BACK, G_BACK2, G_BACK_HOLD, G_NEXT, G_NEXT2, G_NEXT_HOLD,
  G_ACTION, G_ACTION2,  // Spotlight 2 only
  G_COUNT
};
inline bool IsHold(int g) { return g == G_BACK_HOLD || g == G_NEXT_HOLD; }
inline bool IsMove(KeyAction a) { return a >= KeyAction::MoveScroll && a <= KeyAction::MovePan; }
// A key combination: the virtual key, plus these.
enum : uint16_t { CHORD_CTRL = 0x100, CHORD_ALT = 0x200, CHORD_SHIFT = 0x400 };
std::wstring ChordName(uint16_t chord);  // "Ctrl + Shift + F5", in the interface language
inline bool IsShortPress(int g) { return g == G_TAP || g == G_BACK || g == G_NEXT || g == G_ACTION; }

// The effect an action chooses for holding the highlight button (None for every other action).
inline Effect HoldEffect(KeyAction a) {
  const int i = int(a) - int(KeyAction::HoldSpotlight);
  return i >= 0 && i < 4 ? Effect(i + 1) : Effect::None;
}
// Name of an action in the menu of this press.
const wchar_t* ActionLabel(Gesture g, KeyAction a);
// False for actions that would only repeat what Default already does for this press.
bool ActionOffered(Gesture g, KeyAction a);
struct KeyPrefs;
std::wstring ActionText(const KeyPrefs& k, Gesture g);  // what this press is set to do

// What the buttons of one remote do.
struct KeyPrefs {
  Effect light = Effect::Spotlight;  // highlight held (Spotlight 2: lightly)
  Effect second = Effect::Laser;     // highlight pressed hard (Spotlight 2 only)
  KeyAction act[G_COUNT] = {};
  uint16_t chord[G_COUNT] = {};      // for KeyAction::Custom
};

struct Settings {
  // What the highlight button does.
  KeyPrefs keys[MODEL_COUNT];
  int pressure = 2;         // hard press force: 0 lightest, 1 soft, 2 medium, 3 firm
  int hardCid = 0;          // control the hard press arrives as, if not 0x01A8 (found by versions up to 1.0)
  // Leave the light press to the remote and see it as pointer motion (needed for the hard
  // press on the Spotlight 2). 0 = take it over with HID++ like older versions did.
  bool lightFromMotion = true;

  // Look (sizes are in pixels at 100% display scaling).
  int spotRadius = 190;     // 80..500
  int spotForm = 0;         // Form
  int spotRatio = 20;       // 10..40, tenths: how much wider than high, if angular
  bool spotDraw = false;    // or a rectangle as large as it is drawn while the button is held, see Area and Draws
  int dimPercent = 72;      // 20..95
  int softness = 30;        // 0..100
  int zoomTenths = 25;      // 15..50  => 1.5x .. 5.0x
  int lensRadius = 170;     // 80..400
  int lensForm = 0;         // Form
  int lensRatio = 20;       // 10..40
  uint32_t laserColor = 0xFF2E2E;  // 0xRRGGBB
  int laserSize = 14;       // 6..30 (dot radius)
  uint32_t penColor = 0xFF3B30;
  int penWidth = 6;         // 2..24

  // Behaviour.
  bool hideCursor = true;
  bool recenter = true;
  bool centerOnSlide = false;  // put the pointer in the middle when the slide changes
  bool boxIn = true;           // while the button is held the pointer stays on the screen with the show
  bool freeze = false;         // the effect stays where it is after letting go
  int pointerSpeed = 4;        // 0..9, 4 = as delivered
  int steady = 2;              // takes the tremble out of the effects: 0 off .. 3 strong
  bool liveLens = false;       // the magnifier shows what moves, too. (GNOME and X11: it always does)
  bool batteryAlarm = true;    // vibrate when the battery runs low
  bool clearInkOnSlide = true;
  HapticMode haptics = HapticMode::HardPress;
  int hapticStrength = 60;  // Spotlight 1: 0..100
  int hapticStep = 2;       // Spotlight 2: 0 low, 1 medium, 2 high

  // Talk timer: starts with the first Next in a presentation, vibrates before the end and at it.
  bool timerOn = false;
  int talkMinutes = 30;     // 1..120
  int remind1 = 5;          // minutes before the end, 0..30, 0 = off
  int remind2 = 0;
  int alarmAt = -1;         // vibrate at this time of day once (minutes since midnight), -1 = off
  int clockX = 0, clockY = 15;  // where that is, see TimerWindow::Place
  int ownScreen = 1;        // with two screens, on the one without the show: 0 nothing, 1 timer, 2 clock

  bool paused = false;
  bool welcomed = false;    // first-run welcome shown
  int pane = 0;             // settings page shown last
  int model = SPOTLIGHT_2;  // remote shown last in Settings

  Settings() {
    keys[SPOTLIGHT_1].act[G_TAP2] = KeyAction::HoldMagnifier;  // it has no hard press
    keys[SPOTLIGHT_2].act[G_ACTION2] = KeyAction::Breathe;
    for (KeyPrefs& k : keys) k.act[G_BACK_HOLD] = KeyAction::FirstSlide;
  }

  // Whether the spotlight of this press is an area that is drawn. With the spotlight on both presses the light one points, as usual.
  bool Draws(Model m, bool hard) const {
    return spotDraw && (hard || m != SPOTLIGHT_2 || keys[m].second != Effect::Spotlight);
  }

  void Load() { LoadFrom(Path()); }
  void Save() const { SaveTo(Path()); }
  // To take the settings to another computer: a file the user chooses, the same on every system. What only matters here stays as
  // it is when one is loaded: paused or not, an alarm that is set, and what the window showed last.
  // False: it could not be written, or it is no settings file, and nothing has changed.
  bool Export(const std::wstring& file) const;
  bool Import(const std::wstring& file);
  void Sanitize();
  static std::wstring Path();

 private:
  void LoadFrom(const std::wstring& p);
  void SaveTo(const std::wstring& p) const;
};

// First start: take over the settings of Limelight, which this app grew out of.
void AdoptLimelightSettings();

// Start-with-Windows lives in HKCU\...\Run, not in the ini. The app from the Microsoft Store has startup_win.h instead.
bool AutostartEnabled();
void SetAutostart(bool on);
