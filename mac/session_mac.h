// SPDX-License-Identifier: MIT
// The app without what can be seen of it: the engine on this Mac, the settings file, and what has to
// happen when a show begins, the Mac falls asleep or Freelight ends. main.mm adds the menu bar item, the
// settings window, the permissions and the real remotes; tests/test_mac_wiring.mm adds made-up ones. Main
// thread only.
#pragma once
#include "../src/engine.h"
#include "platform_mac.h"

NSTimer* Every(double seconds, void (^what)(NSTimer*));  // also while a menu is open

class MacSession : public MacPlatform {
 public:
  MacSession(RemoteLink& spotlight2, RemoteLink& spotlight1) : engine_(*this, spotlight2, spotlight1) {}
  ~MacSession() override { [noticeTimer_ invalidate]; }

  // Platform, as far as it is about the app
  void Notify(const wchar_t* title, const wchar_t* text) override;
  void Toast(const std::wstring& text) override;
  void SaveSettings(const Settings& s) override;

  void TogglePause();

 protected:
  void Begin();  // reads the settings and starts the engine
  void End();    // whatever ends us
  void LookAtSettings();  // reads settings.ini again if somebody has edited it
  void FallAsleep();      // also right after waking up, and when the screen is locked: no effect may be on then
  // To be called every few seconds: the first lens comes sooner after it. wanted: the magnifier is in use.
  void PrepareLens(bool wanted);
  // The magnifier was wanted and macOS does not let us see the screen. Comes once at most, and perhaps
  // in the middle of a talk: here it is only told and remembered.
  void MagnifierMissing();

  virtual void ShowToast(const std::wstring& text) { overlay_.Toast(text); }  // empty: ends it
  virtual void CloseOverlay() { overlay_.Stop(); }
  virtual bool LensPrepared() { return MacOverlay::LensPrepared(); }
  virtual void LookUpScreens() { MacOverlay::PrepareLens(); }
  virtual void ForgetButtons() = 0;  // the remotes: whatever is held, count it as let go
  virtual void StopRemotes() = 0;    // gives them their buttons back

  Engine engine_;
  Settings& s_ = engine_.Prefs();
  bool running_ = false;
  std::wstring notice_;  // the last message, for the menu: title and text, a line each
  double noticeAt_ = -1e9;
  bool magnifierMissing_ = false;

 private:
  NSTimer* noticeTimer_ = nil;
  std::string settingsPath_;
  FileStamp settingsFile_;
};
