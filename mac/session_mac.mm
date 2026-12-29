// SPDX-License-Identifier: MIT
#include "session_mac.h"

NSTimer* Every(double seconds, void (^what)(NSTimer*)) {
  NSTimer* t = [NSTimer timerWithTimeInterval:seconds repeats:YES block:what];
  t.tolerance = seconds / 10;
  [NSRunLoop.mainRunLoop addTimer:t forMode:NSRunLoopCommonModes];
  return t;
}

void MacSession::Begin() {
  settingsPath_ = Narrow(Settings::Path());
  settingsFile_.Take(settingsPath_);
  s_.Load();
  onTimer_ = [this](TimerId id) { engine_.OnTimer(id); };
  sentPointer_ = [this](const PointerReport& p) { engine_.OnPointer(Source::Other, p); };
  sentKey_ = [this](uint16_t vk, bool down) { engine_.OnKey(Source::Other, vk, down); };
  clock_.moved = [this](int x, int y) {
    s_.clockX = x;
    s_.clockY = y;
    engine_.SaveSoon();
  };
  overlay_.needsScreenRecording = [this] { MagnifierMissing(); };
  engine_.Start();
  running_ = true;
}

// The mouse and the screen first: a remote that sleeps may take a while to answer.
void MacSession::End() {
  if (!running_) return;
  engine_.Shutdown();
  ReleaseMouse();
  HideCursor(false);
  ReleasePointerSpeed();
  guard::Effect(false);  // giving the remotes back may take a while
  HideClock();
  running_ = false;
  onTimer_ = nullptr;
  sentPointer_ = nullptr;
  sentKey_ = nullptr;
  [noticeTimer_ invalidate];
  CloseOverlay();
  // Only what the app itself has changed a moment ago. Everything else is in the file, or was
  // written there by the user in the meantime.
  if (Waiting(TIMER_SAVE)) SaveSettings(s_);
  StopRemotes();
}

// Their releases may get lost while the Mac sleeps.
void MacSession::FallAsleep() {
  if (!running_) return;
  if (engine_.Latched() != Effect::None) engine_.Latch(engine_.Latched());  // switches it off
  engine_.AllReleased();
  ReleaseMouse();
  ReleasePointerSpeed();
  ForgetButtons();
}

// See MacOverlay::PrepareLens: macOS may ask the user something then.
void MacSession::PrepareLens(bool wanted) {
  if (running_ && wanted && !LensPrepared() && !ScreenFilled()) LookUpScreens();
}

// -------------------------------------------------------------------------- settings
// settings.ini may also be edited by hand, while we run.
void MacSession::LookAtSettings() {
  if (!running_ || !settingsFile_.Changed(settingsPath_)) return;
  settingsFile_.Take(settingsPath_);  // before reading, so that nothing written meanwhile is missed
  Log("app: settings.ini was edited, reading it again");
  s_.Load();
  engine_.ApplySettings();
}

void MacSession::SaveSettings(const Settings& s) {
  if (settingsFile_.Changed(settingsPath_)) return;  // edited just now: that counts, and is read soon
  s.Save();
  settingsFile_.Take(settingsPath_);
}

void MacSession::TogglePause() {
  LookAtSettings();
  engine_.TogglePause();
}

// -------------------------------------------------------------------------- messages
void MacSession::Toast(const std::wstring& text) {
  [noticeTimer_ invalidate];  // the newer one counts
  ShowToast(text);
}

void MacSession::MagnifierMissing() {
  magnifierMissing_ = true;
  Notify(Tr(L"Freelight may not record the screen", L"Freelight darf den Bildschirm nicht aufnehmen"),
         Tr(L"The magnifier needs that. The menu of Freelight at the top of the screen shows what to allow.",
            L"Die Lupe braucht das. Was zu erlauben ist, steht im Menü von Freelight oben am Bildschirm."));
  StatusChanged();
}

// The toast is made for a word or two and gone after a second: keep it up long enough to read.
// The audience would read along, so while anything fills a screen it is only in the menu.
void MacSession::Notify(const wchar_t* title, const wchar_t* text) {
  notice_ = std::wstring(title) + L"\n" + text;
  noticeAt_ = Now();
  [noticeTimer_ invalidate];
  if (ScreenFilled()) return;
  const std::wstring shown = notice_;
  ShowToast(shown);
  __block int left = 7;
  noticeTimer_ = Every(0.8, ^(NSTimer* t) {
    if (left-- <= 0) return [t invalidate];
    if (!ScreenFilled()) return ShowToast(shown);
    [t invalidate];  // the show has just begun
    ShowToast(L"");
  });
}
