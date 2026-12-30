// SPDX-License-Identifier: MIT
// The app without what can be seen of it: the engine on Linux, the settings file, and what has to happen when the PC falls
// asleep, another user takes over, the desktop can do more or less than before, or Freelight ends. main.cpp adds tray,
// settings window and the real remotes; tests/test_qt_wiring.cpp adds made-up ones. Main thread only.
#pragma once
#include "../src/engine.h"
#include "platform_qt.h"

class QtSession : public QtPlatform {
 public:
  QtSession(RemoteLink& spotlight2, RemoteLink& spotlight1);
  ~QtSession() override;

  // Platform, as far as it is about the app
  void Notify(const wchar_t* title, const wchar_t* text) override;
  void SaveSettings(const Settings& s) override;

  // DesktopHost. All of them take effect a moment later: the desktop may be in the middle of something, or the engine.
  void AbilitiesChanged() override;
  void ScreensChanged() override;
  void OtherPointer(const PointerReport& r) override;
  void OtherKey(uint16_t vk, bool down) override;
  void ClockMoved(int x, int y) override;

  void TogglePause();

 protected:
  void Begin(std::unique_ptr<Desktop> desktop);  // reads the settings and starts the engine. The desktop is started already
  void End();             // whatever ends us
  void LookAtSettings();  // reads settings.ini again if somebody has edited it
  void FallAsleep();      // also right after waking up, and when the screen is locked: no effect may be on then
  void SetActive(bool ours);  // false: another user has the screen. Ours is still there, but must not hear or type anything
  void AfterEvents();     // to be called before the program goes to sleep again: is Esc needed?
  std::vector<Note> Notes() const;  // what does not work here

  virtual void StartDevices() = 0;   // everything that listens to the remotes, sends, or talks to them. Also once more after:
  virtual void StopDevices(bool forGood) = 0;  // lets go of all of it and gives the remotes their buttons back
  virtual void ForgetButtons() = 0;  // the remotes: whatever is held, count it as let go
  virtual void SendNotice(const std::wstring& title, const std::wstring& text);  // to the desktop

  Engine engine_;
  Settings& s_ = engine_.Prefs();
  bool running_ = false, active_ = true;
  std::wstring notice_;  // the last message, for the menu: title and text, a line each
  double noticeAt_ = -1e9;

 private:
  void Later(std::function<void()> what);  // from the event loop, unless we have ended by then
  void EndEffect();
  bool changing_ = false;
  std::string settingsPath_;
  FileStamp settingsFile_;
};
