// SPDX-License-Identifier: MIT
// The settings window on macOS: a window of the system with its own controls. What it offers comes
// from src/options.h, as on Windows. Plain C++, so that .cpp and .mm files can include it. All calls
// on the main thread.
#pragma once
#include "../src/common.h"
#include "../src/settings.h"

namespace demo {
struct What;
}

enum class MacPermission { InputMonitoring = 0, Accessibility, ScreenRecording };

// What the window and the menu want to know of the app, and what they ask it to do: UiHost of
// src/ui.h without the Windows types, and what there is only on a Mac.
struct MacUiHost {
  virtual ~MacUiHost() = default;
  virtual Settings& Prefs() = 0;
  virtual void PrefsChanged() = 0;          // apply + schedule save
  virtual std::wstring StatusLine() = 0;    // "Spotlight 2 · Bluetooth · 85%"
  virtual int StatusLevel() = 0;            // 0 = searching, 1 = ok, 2 = warning
  virtual void TryEffect(Effect e) = 0;     // toggle an effect on/off
  virtual void Escape() = 0;                // Esc was pressed in the window: ends such an effect
  virtual bool HearsKeys() = 0;             // Esc anywhere else ends it, too
  virtual void Preview(Effect e) = 0;       // live preview while a slider is dragged (None = stop)
  virtual bool HasActionButton(Model m) = 0;
  virtual bool HasPointerSpeed() = 0;             // a connected remote lets us set its speed
  virtual bool HasPressure(Model m) = 0;          // the remote lets us set how hard the hard press is
  virtual LPARAM RemoteButtons(Model m) = 0;      // BTN_* bits pressed right now
  virtual bool RemoteConnected(Model m) = 0;
  virtual std::wstring TimerLine() = 0;           // "12:34 left", changes every second
  virtual bool TimerRunning() = 0;
  virtual void ToggleTimer() = 0;
  virtual double BreathMs() = 0;                  // time into the breathing exercise, < 0 = off
  virtual void ToggleBreath() = 0;
  virtual void ResetSettings() = 0;               // the window has asked already
  virtual void ReplaceSettings(const Settings& s) = 0;  // by the ones from a file
  virtual bool Autostart() = 0;
  virtual void SetAutostartPref(bool on) = 0;
  virtual std::wstring AutostartNote() = 0;       // why it does not work although it is on, or empty

  // Permissions. After OpenPermission the user is in System Settings.
  virtual bool Allowed(MacPermission p) = 0;
  virtual void OpenPermission(MacPermission p) = 0;
  virtual bool MagnifierMissing() = 0;            // it was wanted since the start, and not allowed
  virtual bool NeedsRestart() = 0;                // allowed, but macOS wants a new start
  virtual void Restart() = 0;
  virtual bool CanHidePointer() = 0;              // maccursor::Works()

  // Only for the menu.
  virtual std::wstring Message() = 0;             // the last message (title, then text) while it is of interest, or empty
  virtual bool HasInk() = 0;
  virtual void ClearInk() = 0;
  virtual void TogglePause() = 0;
  virtual void Quit() = 0;
};

// As System Settings of this macOS calls it.
const wchar_t* PermissionName(MacPermission p);

// Would the magnifier be used? Only then its permission is missing.
bool WantsMagnifier(MacUiHost* host);

// Opens the window, or brings it to the front, and takes the keyboard. Only when the user asks for
// it: it would come up over a running show.
void ShowSettingsWindow(MacUiHost* host);
void RefreshSettingsWindow();  // status, permissions or settings changed elsewhere
void RepaintSettingsWindow();  // only the live parts changed (pressed buttons, timer, breathing)
void SettingsWindowPressed(const demo::What& w);  // a button was really pressed: shows what that does
void CloseSettingsWindow();    // also before the host goes away
bool SettingsWindowOpen();
