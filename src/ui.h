// SPDX-License-Identifier: MIT
// The settings window: a small custom-drawn, DPI-aware window that follows the
// Windows light/dark theme and accent colour.
#pragma once
#include "common.h"
#include "settings.h"

struct UiHost {
  virtual ~UiHost() = default;
  virtual Settings& Prefs() = 0;
  virtual void PrefsChanged() = 0;          // apply + schedule save
  virtual std::wstring StatusLine() = 0;    // "Spotlight 2 · Bluetooth · 85%"
  virtual int StatusLevel() = 0;            // 0 = searching, 1 = ok, 2 = warning
  virtual void TryEffect(Effect e) = 0;     // toggle an effect on/off (like the hotkeys)
  virtual void Preview(Effect e) = 0;       // live preview while a slider is dragged (None = stop)
  virtual void OpenDiagnostics() = 0;
  virtual bool HasActionButton(Model m) = 0;
  virtual bool HasPointerSpeed() = 0;             // a connected remote lets us set its speed
  virtual bool HasPressure(Model m) = 0;          // the remote lets us set how hard the hard press is
  virtual LPARAM RemoteButtons(Model m) = 0;      // BTN_* bits pressed right now
  virtual LPARAM RemoteSeen(Model m) = 0;         // BTN_* bits pressed at least once so far
  virtual bool RemoteConnected(Model m) = 0;
  virtual std::wstring TimerLine() = 0;           // "12:34 left", changes every second
  virtual bool TimerRunning() = 0;
  virtual void ToggleTimer() = 0;
  virtual double BreathMs() = 0;                  // time into the breathing exercise, < 0 = off
  virtual void ToggleBreath() = 0;
  virtual void ResetSettings(HWND owner) = 0;     // asks first
  virtual bool Autostart() = 0;
  virtual void SetAutostartPref(bool on) = 0;
};

void ShowSettingsWindow(HINSTANCE inst, UiHost* host);
void RefreshSettingsWindow();  // status or settings changed elsewhere
void RepaintSettingsWindow();  // only the live parts changed (remote check)
void CloseSettingsWindow();
bool IsSettingsDialogMessage(MSG* msg);
