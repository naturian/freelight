// SPDX-License-Identifier: MIT
// The settings window on Linux: an ordinary window of Qt. What it offers comes from src/options.h, as on Windows and the Mac. All
// calls on the main thread.
#pragma once
#include "../src/options.h"
#include "desktop.h"

// What the window and the tray want to know of the app, and what they ask it to do: MacUiHost of
// mac/settings_mac.h, with what there is on Linux in place of the permissions.
struct QtUiHost {
  virtual ~QtUiHost() = default;
  virtual Settings& Prefs() = 0;
  virtual void PrefsChanged() = 0;          // apply + schedule save
  virtual std::wstring StatusLine() = 0;    // "Spotlight 2 · Bluetooth · 85%"
  virtual int StatusLevel() = 0;            // 0 = searching, 1 = ok, 2 = warning
  virtual void TryEffect(Effect e) = 0;     // toggle an effect on/off
  virtual bool CanTry(Effect e) = 0;        // false: it cannot be shown here
  virtual bool LensAlwaysLive() { return false; }  // then it is no choice
  virtual void Escape() = 0;                // Esc was pressed in the window: ends such an effect
  virtual bool EscEnds() { return true; }   // Esc anywhere else ends it, too (Platform::HearsEsc)
  virtual void Preview(Effect e) = 0;       // live preview while a slider is dragged (None = stop)
  virtual bool HasActionButton(Model m) = 0;
  virtual bool HasPointerSpeed() = 0;             // a connected remote lets us set its speed
  virtual bool HasPressure(Model m) = 0;          // the remote lets us set how hard the hard press is
  virtual LPARAM RemoteButtons(Model m) = 0;      // BTN_* bits pressed right now
  virtual bool RemoteConnected(Model m) = 0;
  virtual bool AnimationsOn() { return true; }    // false: the user wants none
  virtual bool Typing() { return false; }         // Freelight presses a key at this moment, or has just done so: it is for the slides
  virtual std::wstring TimerLine() = 0;           // "12:34 left", changes every second
  virtual bool TimerRunning() = 0;
  virtual void ToggleTimer() = 0;
  virtual double BreathMs() = 0;                  // time into the breathing exercise, < 0 = off
  virtual void ToggleBreath() = 0;
  virtual void ResetSettings() = 0;               // the window has asked already
  virtual void ReplaceSettings(const Settings& s) = 0;  // by the ones from a file
  virtual bool Autostart() = 0;
  virtual void SetAutostartPref(bool on) = 0;
  virtual bool HasTray() { return true; }         // false: there is no icon, so the window has to offer what is only there

  // What does not work here, or not yet, and what to do about it: a missing udev rule, a missing extension. The most important
  // first. Empty: all is well. Changes come with RefreshSettingsWindow.
  virtual std::vector<Note> Notes() = 0;

  // Only for the tray.
  virtual std::wstring Message() = 0;             // the last message (title, then text) while it is of interest, or empty
  virtual bool HasInk() = 0;
  virtual void ClearInk() = 0;
  virtual void TogglePause() = 0;
  virtual void Quit() = 0;
};

// Opens the window, or brings it to the front. Only when the user asks for it: it would come up over a running show.
void ShowSettingsWindow(QtUiHost* host);
void RefreshSettingsWindow();  // status, notes or settings changed elsewhere
void RepaintSettingsWindow();  // only the live parts changed (remote check, timer, breathing)
void SettingsWindowPressed(const demo::What& w);  // a button was really pressed (Platform::Pressed)
void CloseSettingsWindow();    // also before the host goes away
bool SettingsWindowOpen();
