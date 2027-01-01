// SPDX-License-Identifier: MIT
// For the tests: a desktop that writes down what it is told, one word each, and can do what the test says.
#pragma once
#include <set>

#include "../qt/desktop.h"

struct Recorder {
  std::string log;
  Abilities can{true, true, true, true, Abilities::TakesEsc, true};
  std::vector<DisplayBox> screens = {{0, 0, 1920, 1080, 0, true, true}, {1920, 0, 1920, 1080}};
  std::vector<WindowInfo> windows;
  std::vector<Note> notes;
  double x = 100, y = 100;
  bool knowsPointer = true, ink = false, hidden = false, clock = false, animations = true;
  int look = 0;  // of the clock, ClockLook + 10 if it is large
  int clockOn = -1;
  bool onSlide = false;  // the pointer is on the slide in the presenter view
  int keptOn = -1;  // the screen that the pointer is to stay on
  bool escTaken = false, slow = false;  // slow: the answers come when the test calls them
  std::vector<std::function<void()>> open;
  DesktopHost* host = nullptr;
  void Answer() {
    std::vector<std::function<void()>> now;
    now.swap(open);
    for (const auto& f : now) f();
  }
};

class RecordingDesktop : public Desktop {
 public:
  explicit RecordingDesktop(Recorder& r) : r_(r) {}
  const char* Name() const override { return "recording"; }
  bool Start(DesktopHost& host) override {
    r_.host = &host;
    return true;
  }
  void Stop() override { r_.log += " closed"; }
  Abilities Can() const override { return r_.can; }
  std::vector<Note> Notes() const override { return r_.notes; }
  std::vector<DisplayBox> Screens() const override { return r_.screens; }
  std::vector<WindowInfo> Windows() const override { return r_.windows; }
  bool Pointer(double* x, double* y) override {
    *x = r_.x, *y = r_.y;
    return r_.knowsPointer;
  }
  bool AnimationsOn() const override { return r_.animations; }
  void SetLook(const Settings&) override {}
  void SetEffect(Effect e) override { r_.log += std::string(" ") + EffectKey(e); }
  void HideCursor(bool hide) override {
    if (hide != r_.hidden) r_.log += hide ? " hidden" : " visible";
    r_.hidden = hide;
  }
  void RefreshLens() override { r_.log += " lens"; }
  void ClearInk() override { r_.log += " wiped", r_.ink = false; }
  bool HasInk() const override { return r_.ink; }
  void Toast(const std::wstring& t) override { r_.log += t.empty() ? " quiet" : " message"; }
  void ShowClock(const ClockView& v, int screen) override {
    if (!r_.clock) r_.log += " clock" + Narrow(v.text);
    r_.clock = true, r_.clockOn = screen;
    r_.look = int(v.look) + (v.big ? 10 : 0);
  }
  void HideClock() override {
    if (r_.clock) r_.log += " noclock";
    r_.clock = false, r_.clockOn = -1;
  }
  void PointerTo(int screen) override {
    r_.log += " centre" + std::to_string(screen);
    const DisplayBox& s = r_.screens[size_t(screen)];
    r_.x = s.x + s.w / 2, r_.y = s.y + s.h / 2;
  }
  void KeepOn(int screen) override { r_.keptOn = screen; }
  bool IntoShow() override {
    if (r_.onSlide) r_.log += " slide", r_.x = r_.screens.back().x + 100;  // where the show is in the tests
    return std::exchange(r_.onSlide, false);
  }
  void LetThrough(std::function<void()> go) override {
    r_.log += " through";
    r_.slow ? r_.open.push_back(go) : go();
  }
  void LetThroughEnd() override { r_.log += " back"; }
  void TakeEsc(bool take, std::function<void()> done) override {
    r_.log += take ? " esc" : " noesc";
    r_.escTaken = take;
    r_.slow ? r_.open.push_back(done) : done();
  }

 private:
  Recorder& r_;
};
