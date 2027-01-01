// SPDX-License-Identifier: MIT
// macOS: from the raw reports of a Spotlight 2 to what the screen is told, through the real report
// decoder and the real MacSession with its engine and timers. What would touch the Mac (posting
// events, the pointer, the overlay, the list of windows) is only written down, and the connection to
// the remote is made up. Time moves when the test says so, so a busy Mac cannot spoil it. The
// settings are in a folder of their own.
#include <mach/mach.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>

#include "../mac/guard_mac.h"
#include "../mac/input_mac.h"
#include "../mac/session_mac.h"
#include "../src/demo.h"

extern char** environ;
static int g_failures = 0;
#define CHECK(c)                                    \
  do {                                              \
    const bool ok = (c);                            \
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", #c); \
    if (!ok) ++g_failures;                          \
  } while (0)

namespace {

std::vector<uint8_t> Hex(const char* s) {
  std::vector<uint8_t> out;
  for (unsigned v; sscanf(s, "%2x", &v) == 1; s += 2) out.push_back(uint8_t(v));
  return out;
}

// The two interfaces of the receiver of a Spotlight 2 (046D:C548), as in test_mac.mm.
const char kKeyboard[] =
    "05010906a1019508750115002501050719e029e7810281039505050819012905910295017503910395067508150026ff00050719002aff008100c0";
const char kMouse[] =
    "05010902a10185020901a100951075011500250105091901291081029502751016018026ff7f0501093009318106950175081581257f0938"
    "81069501050c0a38028106c0c0050c0901a101850395027510150126ff0219012aff028100c005010980a101850495017502150125030982"
    "098109838100750115002501099b810675058103c005010913a101850b950175011500250109e18106750f8103c0";

struct Link : RemoteLink {
  bool connected = true;
  int asked = 0;  // how often it was told to look for the remote or to set it up
  Config cfg;
  void Configure(const Config& c) override { cfg = c; }
  void PlayHaptic(uint8_t) override {}
  void PlayAlarm(int, bool) override {}
  void StopAlarm() override {}
  void Rescan() override { ++asked; }
  void Reconfigure() override { ++asked; }
  void Activity() override {}
  bool Connected() const override { return connected; }
  bool Paused() const override { return false; }
  int Transport() const override { return 1; }
  int Battery() const override { return 80; }
  bool Charging() const override { return false; }
  std::wstring DeviceName() const override { return L"Spotlight 2"; }
  bool LightFromMotion() const override { return true; }
  bool ReceiverShared() const override { return false; }
  bool HasActionButton() const override { return true; }
  bool HasPointerSpeed() const override { return true; }
  bool HasPressure() const override { return true; }
};

struct Links {
  Link two, one;
};
struct Desk : Links, MacSession {
  Desk() : MacSession(two, one) {}
  using MacSession::Begin;
  using MacSession::End;
  using MacSession::engine_;
  using MacSession::FallAsleep;
  using MacSession::LookAtSettings;
  using MacSession::MagnifierMissing;
  using MacSession::magnifierMissing_;
  using MacSession::notice_;
  using MacSession::overlay_;
  using MacSession::PrepareLens;
  using MacSession::clock_;
  std::string log;
  double now = 1000;
  bool send = true, show = true, other = false, looked = false, pan = false, hidden = false, clock = false, ink = false;
  int look = 0;  // of the clock, ClockLook + 10 if it is large
  std::set<Effect> missing;
  double Now() const override { return now; }
  bool CanSend() override { return send; }
  void Post(CGEventRef e) override {  // never to the system
    switch (CGEventGetType(e)) {
      case kCGEventLeftMouseDown: log += " down"; break;
      case kCGEventLeftMouseUp: log += " up"; break;
      case kCGEventLeftMouseDragged: log += " drag"; break;
      case kCGEventMouseMoved: log += " move"; break;
      case kCGEventScrollWheel: log += " wheel"; break;
      case kCGEventKeyDown: log += " key" + std::to_string(CGEventGetIntegerValueField(e, kCGKeyboardEventKeycode)); break;
      case kCGEventKeyUp: break;
      default: log += " other";
    }
  }
  bool PresentationRunning() override { return show; }
  bool ShowOpen() override { return show; }
  bool ShowInFront() override { return show; }
  bool ScreenFilled() override { return show || other; }
  bool LensPrepared() override { return looked; }
  void LookUpScreens() override { log += " looked up", looked = true; }
  bool CanPan() override { return pan; }
  void Recenter() override { log += " centre"; }
  // Not the real pointer, and no clock on the real screen.
  void HideCursor(bool hide) override {
    if (hide != hidden) log += hide ? " hidden" : " visible";
    hidden = hide;
  }
  // Nor the speed of the real one.
  int speed = -1;
  void HoldPointerSpeed(int level) override { speed = level; }
  void ReleasePointerSpeed() override { speed = -1; }
  void ShowClock(const ClockView& v) override {
    if (!clock) log += " clock" + Narrow(v.text);
    static const char* const looks[] = {" plain", " soon", " over", " flash"};
    const int now = int(v.look) + (v.big ? 10 : 0);
    if (clock && now != look) log += std::string(now >= 10 ? " BIG" : "") + looks[int(v.look)];
    clock = true;
    look = now;
  }
  void HideClock() override {
    if (clock) log += " noclock";
    clock = false;
  }
  bool CanShow(Effect e) override { return !missing.count(e); }
  void SetLook(const Settings&) override {}
  void SetEffect(Effect e) override { log += std::string(" ") + EffectKey(e); }
  void ClearInk() override { log += " wiped", ink = false; }
  bool HasInk() override { return ink; }
  void RefreshLens() override { log += " lens"; }
  void StatusChanged() override {}
  void LiveChanged() override {}
  void Pressed(const demo::What& w) override {
    if (w.press >= G_COUNT) pressed += std::string(w.press == demo::kLight ? " light " : " hard ") + EffectKey(w.effect);
    else pressed += " " + std::to_string(w.press) + ":" + std::to_string(int(w.action));
  }
  std::string pressed;  // what the settings window is told
  void ShowToast(const std::wstring& t) override { log += t.empty() ? " quiet" : " message"; }
  void CloseOverlay() override { log += " closed"; }
  void ForgetButtons() override { log += " forgotten"; }
  void StopRemotes() override { log += " returned"; }
};

std::string File() { return Narrow(Settings::Path()); }
std::string Content() {
  std::ifstream f(File());
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
// As a text editor does it.
void Edit(const std::string& from, const std::string& to) {
  std::string t = Content();
  const size_t at = t.find(from);
  CHECK(at != std::string::npos);
  if (at != std::string::npos) t.replace(at, from.size(), to);
  std::ofstream(File()) << t;
}
bool Has(const char* line) { return Content().find(std::string(line) + "\n") != std::string::npos; }

// Put together as in App::Start (main.mm).
struct Setup {
  Desk os;
  Link &two = os.two, &one = os.one;
  Engine& engine = os.engine_;
  ReportDecoder mouse, keyboard;
  double nextIdle = 0;
  int keys = 0;  // key events the engine was told

  Setup() {
    const auto m = Hex(kMouse), k = Hex(kKeyboard);
    mouse = ReportDecoder(m.data(), m.size());
    keyboard = ReportDecoder(k.data(), k.size());
    one.connected = false;
    unlink(File().c_str());
    os.Begin();
    engine.ApplySettings();
    os.SaveSettings(engine.Prefs());
    os.log.clear();
  }
  ~Setup() { os.End(); }

  void Report(ReportDecoder& d, const std::vector<uint8_t>& r) {
    MacInput::PassOn(
        Source::SharedReceiver, d, r.data(), r.size(), [this](Source s, const PointerReport& p) { engine.OnPointer(s, p); },
        [this](Source s, uint16_t vk, bool down) { ++keys, engine.OnKey(s, vk, down); });
  }
  void Motion(int dx, int dy) {
    Report(mouse, {2, 0, 0, uint8_t(dx), uint8_t(dx >> 8), uint8_t(dy), uint8_t(dy >> 8), 0, 0});
  }
  void Key(uint8_t usage) { Report(keyboard, {0, 0, usage, 0, 0, 0, 0, 0}); }

  // Time goes on in steps of 10 ms, and the receiver says every 24 ms that no key is pressed.
  void Step(bool idle = true) {
    os.now += 10;
    if (idle && os.now >= nextIdle) {
      Key(0);
      nextIdle = os.now + 24;
    }
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.001, false);
  }
  void Wait(double ms) {
    for (const double until = os.now + ms; os.now < until;) Step();
  }
  // The timers of the system run on real time: give them as long as they need.
  bool Until(const char* what) {
    for (int i = 0; i < 5000 && os.log != what; ++i) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.001, false);
    if (os.log != what) printf("  wanted:%s\n  got:   %s\n", what, os.log.c_str());
    return os.log == what;
  }
};

void TestIdle() {
  printf("nobody touches the remote\n");
  Setup s;
  s.two.asked = 0;
  s.Wait(5000);
  CHECK(s.os.log.empty() && s.keys == 0);
  CHECK(s.two.asked == 0);
  s.two.connected = false;  // ... and it is asleep: that is no reason to look for it, either
  s.Wait(5000);
  CHECK(s.os.log.empty() && s.two.asked == 0);
}

void TestHold() {
  printf("a light hold\n");
  Setup s;
  s.Motion(1, 0);  // one or two reports are no hold
  s.Step();
  s.Motion(1, 0);
  s.Wait(600);
  CHECK(s.os.log.empty());
  for (int i = 0; i < 100; ++i) {
    s.Motion(i % 7 - 3, i % 5 - 2);
    s.Step();
    if (i == 2) CHECK(s.os.log == " centre spotlight hidden");  // at once, not when it ends
  }
  CHECK(s.os.log == " centre spotlight hidden");
  CHECK(s.os.speed == 4);
  for (int i = 0; i < 100; ++i) s.Motion(0, 0), s.Step();  // a steady hand: still held
  CHECK(s.os.log == " centre spotlight hidden");
  s.Wait(200);
  CHECK(s.os.log == " centre spotlight hidden");  // motion may stop for a moment
  s.Wait(100);
  CHECK(s.Until(" centre spotlight hidden none visible"));  // let go: only a timer can tell
  CHECK(s.os.speed == -1);
  s.Wait(2000);
  CHECK(s.os.log == " centre spotlight hidden none visible");
  for (int i = 0; i < 20; ++i) s.Motion(2, 1), s.Step();  // again soon: the pointer stays where it is
  CHECK(s.os.log == " centre spotlight hidden none visible spotlight hidden");
  s.Wait(300);
  CHECK(s.Until(" centre spotlight hidden none visible spotlight hidden none visible"));
}

void TestHardAndKeys() {
  printf("a hard press, and the slide buttons\n");
  Setup s;
  const WPARAM buttons = PE_BUTTONS | SPOTLIGHT_2 << 8;
  for (int i = 0; i < 10; ++i) s.Motion(1, 1), s.Step();
  s.engine.OnRemoteEvent(buttons, BTN_HARD);  // over HID++
  for (int i = 0; i < 10; ++i) s.Motion(1, 1), s.Step();
  CHECK(s.os.log == " centre spotlight hidden laser");
  s.engine.OnRemoteEvent(buttons, 0);
  s.Wait(700);
  CHECK(s.Until(" centre spotlight hidden laser none visible"));
  s.os.missing = {Effect::Magnifier};  // without the permission for it
  s.engine.Prefs().keys[SPOTLIGHT_2].second = Effect::Magnifier;
  s.os.log.clear();
  s.engine.OnRemoteEvent(buttons, BTN_HARD);
  s.engine.OnRemoteEvent(buttons, 0);
  s.Wait(700);
  CHECK(s.os.log.empty());
  s.engine.Prefs().keys[SPOTLIGHT_2].second = Effect::Squarelight;
  s.os.log.clear();
  s.engine.OnRemoteEvent(buttons, BTN_HARD);
  s.engine.OnRemoteEvent(buttons, 0);
  s.Wait(700);
  CHECK(s.Until(" squarelight hidden none visible"));

  Setup k;  // Next is typed by the remote itself: the engine only takes note
  k.engine.Prefs().timerOn = true;
  k.engine.ApplySettings();
  k.os.log.clear();
  CHECK(!k.engine.TimerRunning());
  for (int i = 0; i < 100; ++i) k.Key(0x4F), k.Step(false);  // held, and repeated by the receiver
  CHECK(k.keys == 1);
  k.Wait(100);
  CHECK(k.keys == 2);  // let go
  CHECK(k.engine.TimerRunning() && k.os.log == " clock30:00");
  k.os.log.clear();
  k.os.End();
  CHECK(k.os.log == " noclock closed returned");
}

// The settings window hears of every real press, at once.
void TestPressed() {
  printf("what the settings window is told\n");
  const WPARAM buttons = PE_BUTTONS | SPOTLIGHT_2 << 8;
  Setup s;
  for (int i = 0; i < 40; ++i) s.Motion(1, 1), s.Step();
  CHECK(s.os.pressed == " light spotlight");
  s.engine.OnRemoteEvent(buttons, BTN_HARD);
  CHECK(s.os.pressed == " light spotlight hard laser");
  s.engine.OnRemoteEvent(buttons, 0);
  s.Wait(700);
  CHECK(s.os.pressed == " light spotlight hard laser");

  Setup k;  // typed by the remote itself
  k.Key(0x4F);
  k.Wait(100);
  CHECK(k.os.pressed == " " + std::to_string(G_NEXT) + ":0");
  k.os.pressed.clear();
  k.engine.OnRemoteEvent(buttons, BTN_BACK_HOLD);
  k.engine.OnRemoteEvent(buttons, 0);
  CHECK(k.os.pressed == " " + std::to_string(G_BACK_HOLD) + ":" + std::to_string(int(KeyAction::FirstSlide)));
  k.os.pressed.clear();
  k.os.TogglePause();
  k.engine.OnRemoteEvent(buttons, BTN_HARD);
  k.engine.OnRemoteEvent(buttons, 0);
  CHECK(k.os.pressed.empty());
}

// A quick firm press never was a light one. How long it lasted is only in the log, which only some builds have.
void TestHardAtOnce() {
  printf("pressed all the way at once\n");
  Setup s;
  s.engine.OnRemoteEvent(PE_BUTTONS | SPOTLIGHT_2 << 8, BTN_HARD);
  for (int i = 0; i < 80; ++i) s.Motion(1, 1), s.Step();
  s.engine.OnRemoteEvent(PE_BUTTONS | SPOTLIGHT_2 << 8, 0);
  s.Wait(700);
  CHECK(s.Until(" centre laser hidden none visible"));
#ifdef FREELIGHT_LOG
  std::ifstream f(Narrow(AppDataDir(false)) + "/freelight.log");
  std::string line, last;
  while (std::getline(f, line))
    if (line.find("moved the pointer by") != std::string::npos) last = line;
  int by = 0;
  double ms = 0;
  const size_t at = last.find("pointer by ");
  CHECK(at != std::string::npos && sscanf(last.c_str() + at, "pointer by %d in %lf ms", &by, &ms) == 2);
  CHECK(by == 160 && ms > 700 && ms < 900);
#endif
}

// Every effect, whichever way the engine comes to it, reaches the screen and hides the pointer.
void TestEveryEffect() {
  printf("each effect, held lightly, pressed hard, chosen by a press and from the settings\n");
  const WPARAM buttons = PE_BUTTONS | SPOTLIGHT_2 << 8;
  for (Effect e : {Effect::Spotlight, Effect::Squarelight, Effect::Magnifier, Effect::Laser, Effect::Draw}) {
    const std::string on = std::string(" ") + EffectKey(e) + " hidden", off = on + " none visible";
    // A stroke of the pen begins where the pointer is.
    const std::string centre = e == Effect::Draw ? "" : " centre";
    printf("  %s\n", EffectKey(e));
    Setup light;
    light.engine.Prefs().keys[SPOTLIGHT_2].light = e;
    for (int i = 0; i < 10; ++i) light.Motion(1, 1), light.Step();
    CHECK(light.os.log == centre + on);
    light.Wait(300);
    CHECK(light.Until((centre + off).c_str()));

    Setup hard;
    hard.engine.Prefs().keys[SPOTLIGHT_2].second = e;
    hard.engine.OnRemoteEvent(buttons, BTN_HARD);
    CHECK(hard.os.log == centre + on);
    hard.engine.OnRemoteEvent(buttons, 0);
    CHECK(hard.os.log == centre + off);

    Setup chosen;  // back held: from now on holding lightly shows this
    chosen.engine.Prefs().keys[SPOTLIGHT_2].light = e == Effect::Laser ? Effect::Spotlight : Effect::Laser;
    chosen.engine.Prefs().keys[SPOTLIGHT_2].act[G_BACK_HOLD] = KeyAction(int(KeyAction::HoldSpotlight) + int(e) - 1);
    chosen.engine.ApplySettings();
    chosen.engine.OnRemoteEvent(buttons, BTN_BACK_HOLD);
    chosen.engine.OnRemoteEvent(buttons, 0);
    chosen.os.log.clear();
    chosen.engine.OnRemoteEvent(buttons, BTN_SOFT);
    CHECK(chosen.os.log == centre + on);
    chosen.os.FallAsleep();
    CHECK(chosen.os.log == centre + off + " forgotten");

    Setup tried;  // the button in the settings window, and Esc on any keyboard
    tried.engine.Latch(e);
    CHECK(tried.os.log == " message" + on);  // says how to end it
    tried.engine.OnKey(Source::Other, VK_ESCAPE, true);
    CHECK(tried.os.log == " message" + off);
    tried.engine.Latch(e);
    tried.os.log.clear();
    tried.os.TogglePause();
    CHECK(tried.os.log == " none visible");

    Setup ended;  // quitting in the middle
    ended.engine.Latch(e);
    ended.os.log.clear();
    ended.os.End();
    CHECK(ended.os.log.find(" visible") != std::string::npos && !ended.os.hidden);
  }
}

void TestPointerStays() {
  printf("the pointer stays where it is wanted\n");
  Setup s;
  s.engine.Prefs().hideCursor = false;
  s.engine.Latch(Effect::Spotlight);
  s.engine.Latch(Effect::Spotlight);
  CHECK(s.os.log == " message spotlight none");
  s.engine.Prefs().hideCursor = true;
  s.os.log.clear();
  s.engine.Preview(Effect::Laser);  // a slider is dragged: with what, if not the pointer?
  s.engine.Preview(Effect::None);
  CHECK(s.os.log == " laser none");
}

void TestLensAndInk() {
  printf("the next slide: the magnifier looks again, the drawing goes\n");
  Setup s;
  s.engine.Latch(Effect::Magnifier);
  s.os.log.clear();
  s.engine.OnKey(Source::Other, VK_NEXT, true);
  for (int i = 0; i < 40; ++i) s.Step(false);
  CHECK(s.Until(" lens"));
  s.os.now += 800;
  CHECK(s.Until(" lens lens"));
  s.engine.OnKey(Source::Other, VK_ESCAPE, true);
  s.os.log.clear();
  s.engine.OnKey(Source::Other, VK_NEXT, true);
  s.Wait(3000);
  CHECK(s.os.log.empty());  // no pictures without the magnifier

  s.os.ink = true;
  s.engine.OnKey(Source::Other, 'A', true);
  CHECK(s.os.log.empty());
  s.engine.OnKey(Source::Other, VK_NEXT, true);
  CHECK(s.os.log == " wiped");
  s.os.ink = true;
  s.engine.OnKey(Source::Other, VK_ESCAPE, true);
  CHECK(s.os.log == " wiped wiped");
  s.os.ink = true;
  PointerReport click;
  click.leftUp = true;
  s.engine.OnPointer(Source::Other, click);
  CHECK(s.os.log == " wiped wiped wiped");
}

// The magnifier without its permission: told once, and nothing is asked of the user here.
void TestMagnifierMissing() {
  printf("the magnifier is not allowed\n");
  Setup s;
  CHECK(!s.os.magnifierMissing_ && s.os.overlay_.needsScreenRecording);
  s.os.overlay_.needsScreenRecording();
  CHECK(s.os.magnifierMissing_ && s.os.log.empty());  // a show is on: only in the menu
  CHECK(s.os.notice_.find(Tr(L"record", L"aufnehmen")) != std::wstring::npos);
}

// Time goes on slowly until the clock has this look.
bool Looks(Setup& s, ClockLook look, bool big) {
  const int want = int(look) + (big ? 10 : 0);
  for (int i = 0; i < 5000 && s.os.look != want; ++i) {
    s.os.now += 1;
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.001, false);
  }
  return s.os.clock && s.os.look == want;
}

void TestClockLooks() {
  printf("the clock through a talk\n");
  Setup s;
  const bool blinks = s.os.AnimationsOn();  // the user may have switched that off
  s.engine.ToggleTimer();
  CHECK(s.os.log == " clock30:00" && s.os.look == int(ClockLook::Plain));
  s.os.now += 25 * 60000 + 100;  // five minutes left: large for four seconds, and blinks
  CHECK(Looks(s, ClockLook::Soon, true) && (!blinks || Looks(s, ClockLook::Plain, true)));
  s.os.now += 4000;
  CHECK(Looks(s, ClockLook::Soon, false));
  s.os.now += 5 * 60000;  // time is up
  CHECK(Looks(s, ClockLook::Over, true) && (!blinks || Looks(s, ClockLook::Flash, true)));
  s.os.now += 10000;
  CHECK(Looks(s, ClockLook::Over, false));
  s.os.log.clear();
  s.engine.ToggleTimer();
  CHECK(s.os.log == " noclock");

  Setup t;  // the time of day, and nothing at all
  t.engine.Prefs().ownScreen = 2;
  t.engine.ApplySettings();
  CHECK(t.os.clock && t.os.log.find(" clock") == 0);
  t.os.log.clear();
  t.engine.Prefs().ownScreen = 0;
  t.engine.ApplySettings();
  CHECK(t.os.log == " noclock");
}

void TestClockMoved() {
  printf("the clock is dragged somewhere else\n");
  Setup s;
  s.os.clock_.moved(-120, 700);
  CHECK(s.engine.Prefs().clockX == -120 && s.engine.Prefs().clockY == 700);
  s.os.End();
  CHECK(Has("ClockX=-120") && Has("ClockY=700"));
}

constexpr WPARAM kButtons = PE_BUTTONS | SPOTLIGHT_2 << 8;

// Next is held and the remote moved, with that set to dragging: the left mouse button is down.
struct Drag : Setup {
  Drag() {
    os.show = false;
    os.pan = true;
    engine.Prefs().keys[SPOTLIGHT_2].act[G_NEXT_HOLD] = KeyAction::MovePan;
    engine.OnRemoteEvent(kButtons, BTN_NEXT_HOLD);
    engine.OnRemoteEvent(PE_MOVE | SPOTLIGHT_2 << 8, MAKELPARAM(40, 0));
    CHECK(os.log == " down drag" && guard::Holding());
    os.log.clear();
  }
};

void TestMouseButton() {
  printf("the mouse button never stays down\n");
  Drag let;
  let.engine.OnRemoteEvent(kButtons, 0);
  CHECK(let.os.log == " up" && !guard::Holding());
  Drag gone;
  gone.two.connected = false;
  gone.engine.OnRemoteEvent(PE_DISCONNECTED | SPOTLIGHT_2 << 8, 0);
  CHECK(gone.os.log == " up");
  Drag paused;
  paused.os.TogglePause();
  CHECK(paused.os.log == " up");
  Drag still;  // the end of the hold got lost
  still.Wait(3100);
  CHECK(still.Until(" up"));
  Drag forbidden;  // the permission was taken away meanwhile
  forbidden.os.send = false;
  forbidden.engine.OnRemoteEvent(kButtons, 0);
  CHECK(forbidden.os.log == " up");
  forbidden.engine.OnRemoteEvent(kButtons, BTN_NEXT_HOLD);
  forbidden.engine.OnRemoteEvent(PE_MOVE | SPOTLIGHT_2 << 8, MAKELPARAM(40, 0));
  forbidden.engine.OnRemoteEvent(kButtons, 0);
  CHECK(forbidden.os.log == " up message");
}

void TestSleepAndEnd() {
  printf("falling asleep, and the end\n");
  Drag sleep;
  for (int i = 0; i < 10; ++i) sleep.Motion(1, 1), sleep.Step();
  sleep.engine.OnRemoteEvent(kButtons, BTN_NEXT_HOLD | BTN_SOFT);
  CHECK(sleep.os.log.find("spotlight") != std::string::npos);
  sleep.os.log.clear();
  sleep.os.FallAsleep();
  CHECK(sleep.os.log == " up none visible forgotten" && sleep.os.speed == -1);
  sleep.os.log.clear();
  sleep.Wait(5000);
  CHECK(sleep.os.log.empty());
  Setup stays;  // one that was switched on in the settings: nobody could see the pointer on a locked Mac
  stays.engine.Latch(Effect::Spotlight);
  stays.os.log.clear();
  stays.os.FallAsleep();
  CHECK(stays.os.log == " none visible forgotten" && stays.engine.Latched() == Effect::None);

  Setup held;  // the end while the button is held
  held.engine.OnRemoteEvent(kButtons, BTN_SOFT);
  CHECK(held.os.speed == 4);
  held.os.End();
  CHECK(held.os.speed == -1);

  Drag end;
  end.os.End();
  CHECK(end.os.log == " up closed returned");  // the remotes last: they may take a while
  end.os.End();
  CHECK(end.os.log == " up closed returned");
  // Nothing comes after it, even if a timer was still running.
  end.Wait(5000);
  CHECK(end.os.log == " up closed returned");
}

void TestSettings() {
  printf("settings.ini, edited while we run\n");
  Setup s;
  Settings& p = s.engine.Prefs();
  CHECK(Has("HardPress=laser") && p.keys[SPOTLIGHT_2].second == Effect::Laser);
  Edit("HardPress=laser", "HardPress=squarelight");
  s.os.LookAtSettings();
  CHECK(p.keys[SPOTLIGHT_2].second == Effect::Squarelight);
  p.dimPercent = 33;
  s.os.LookAtSettings();
  CHECK(p.dimPercent == 33);  // read only when it was edited
  p.dimPercent = 72;

  // Pausing right after an edit keeps both.
  Edit("Dim=72", "Dim=50");
  s.os.TogglePause();
  CHECK(p.dimPercent == 50 && p.paused);
  s.os.SaveSettings(p);
  CHECK(Has("Dim=50") && Has("Paused=1"));
  s.os.LookAtSettings();
  CHECK(p.paused);

  // Quitting does not undo an edit that was not read yet ...
  Edit("Dim=50", "Dim=60");
  s.os.End();
  CHECK(Has("Dim=60"));
  // ... not even while something of our own is waiting to be saved.
  Setup t;
  t.os.TogglePause();
  Edit("Dim=72", "Dim=61");
  t.os.End();
  CHECK(Has("Dim=61") && Has("Paused=0"));
  // Otherwise that is saved now.
  Setup u;
  u.os.TogglePause();
  CHECK(Has("Paused=0"));
  u.os.End();
  CHECK(Has("Paused=1"));
  // Between two versions of the file there may be none.
  Setup v;
  v.engine.Prefs().dimPercent = 44;
  unlink(File().c_str());
  v.os.LookAtSettings();
  CHECK(v.engine.Prefs().dimPercent == 44);
}

void TestMessage() {
  printf("a message, and a show that begins\n");
  const auto run = [](double seconds) { CFRunLoopRunInMode(kCFRunLoopDefaultMode, seconds, false); };
  Setup s;
  s.os.Notify(L"Title", L"text");
  CHECK(s.os.log.empty() && s.os.notice_ == L"Title\ntext");  // the show is on: only in the menu
  s.os.show = false;
  s.os.other = true;  // Google Slides on the projector, and the notes are in front
  s.os.Notify(L"Title", L"text");
  CHECK(s.os.log.empty());
  s.os.other = false;
  s.os.Notify(L"Title", L"text");
  CHECK(s.os.log == " message");
  run(1);
  CHECK(s.os.log == " message message");
  s.os.show = true;
  run(1);
  CHECK(s.os.log == " message message quiet");
  run(1);
  CHECK(s.os.log == " message message quiet");
  s.os.show = false;
  s.os.Notify(L"Title", L"text");
  s.os.log.clear();
  s.os.End();
  run(1);
  CHECK(s.os.log == " closed returned");
}

// Looking up the screens may be the moment when macOS asks the user something.
void TestPrepareLens() {
  printf("looking up the screens for the magnifier\n");
  Setup s;
  s.os.PrepareLens(true);
  CHECK(s.os.log.empty());  // a show is on
  s.os.show = false;
  s.os.PrepareLens(false);
  CHECK(s.os.log.empty());  // nobody uses it
  s.os.PrepareLens(true);
  s.os.PrepareLens(true);
  CHECK(s.os.log == " looked up");
}

// An own key is sent as it is. "Start the show" may be another key, depending on the program in front.
void TestOwnKey() {
  printf("an own key\n");
  Setup s;
  KeyPrefs& k = s.engine.Prefs().keys[SPOTLIGHT_2];
  k.act[G_ACTION] = KeyAction::Custom;
  k.chord[G_ACTION] = VK_F5;
  s.engine.OnRemoteEvent(kButtons, BTN_ACTION_SHORT);
  s.engine.OnRemoteEvent(kButtons, 0);
  CHECK(s.os.log == " key96");
  s.os.log.clear();
  s.os.SendChord(VK_F5);
  const ShowApp front = ShowAppOf(NSWorkspace.sharedWorkspace.frontmostApplication.bundleIdentifier.UTF8String ?: "");
  CHECK(front == ShowApp::Other ? s.os.log == " key96" : s.os.log != " key96");
}

// The timer looks for a show twice a second, on the thread that draws the circle at 120 Hz.
void TestLookSpeed() {
  printf("looking for a show\n");
  Setup s;
  std::vector<double> ms;
  for (int i = 0; i < 21; ++i) @autoreleasepool {
      const double start = NowMs();
      s.os.MacPlatform::PresentationRunning();
      ms.push_back(NowMs() - start);
      CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, false);
    }
  const double first = ms[0];
  std::sort(ms.begin(), ms.end());
  printf("  the first time %.1f ms, then %.2f ms, at worst %.2f ms\n", first, ms[10], ms[19]);
  CHECK(ms[10] < 4);
}

// ------------------------------------------------------------------ crash and hang
// This program again as the one that crashes. It must let go of the button, end, and be started again.
int BeTheOne(const std::string& how) {
  // No crash report for the user.
  task_set_exception_ports(mach_task_self(), EXC_MASK_CRASH | EXC_MASK_CORPSE_NOTIFY, MACH_PORT_NULL, EXCEPTION_DEFAULT, THREAD_STATE_NONE);
  guard::letGo = [] { (void)!write(1, "let go\n", 7); };
  guard::again = [] { (void)!write(1, "again\n", 6); };
  if (how == "late") guard::Start(2, 0);
  else guard::Start(2);
  guard::Effect(true);
  if (how != "effect") guard::Button(true);
  if (how == "crash" || how == "late") *(volatile int*)8 = 1;
  if (how == "abort") abort();
  const auto turn = [](double seconds) { CFRunLoopRunInMode(kCFRunLoopDefaultMode, seconds, false); };
  if (how == "fine") {  // slow, but it does answer; and nothing is on while it does not
    for (int i = 0; i < 4; ++i) sleep(1), turn(0.05);
    guard::Button(false);
    guard::Effect(false);
    turn(0.05);
    sleep(4);
    return 0;
  }
  sleep(20);  // hangs
  return 0;
}

struct Child {
  std::string how, said;
  pid_t pid = 0;
  int out = -1, status = 0;
  explicit Child(const char* what) : how(what) {
    int p[2];
    if (pipe(p)) return;
    posix_spawn_file_actions_t a;
    posix_spawn_file_actions_init(&a);
    posix_spawn_file_actions_adddup2(&a, p[1], 1);
    posix_spawn_file_actions_addclose(&a, p[0]);
    const char* me = NSProcessInfo.processInfo.arguments[0].fileSystemRepresentation;
    char* args[] = {const_cast<char*>(me), const_cast<char*>("--one"), &how[0], nullptr};
    posix_spawn(&pid, me, &a, nullptr, args, environ);
    posix_spawn_file_actions_destroy(&a);
    close(p[1]);
    out = p[0];
  }
  int Signal() {  // it ended by, 0 = normally
    char b[64];
    for (ssize_t n; (n = read(out, b, sizeof b)) > 0;) said.append(b, size_t(n));
    close(out);
    waitpid(pid, &status, 0);
    return WIFSIGNALED(status) ? WTERMSIG(status) : 0;
  }
};

void TestCrash() {
  printf("a crash, and an app that hangs\n");
  Child crash("crash"), late("late"), end("abort"), hang("hang"), effect("effect"), fine("fine");  // all at once
  const int by = crash.Signal();
  CHECK((by == SIGSEGV || by == SIGBUS) && crash.said == "let go\n");
  CHECK(late.Signal() == by && late.said == "let go\nagain\n");  // it had run for a while: worth a new start
  CHECK(end.Signal() == SIGABRT && end.said == "let go\n");
  // One that hangs is no crash for macOS, which would show a window about it over the slides.
  CHECK(hang.Signal() == 0 && WEXITSTATUS(hang.status) == 1 && hang.said == "let go\nagain\n");
  CHECK(effect.Signal() == 0 && WEXITSTATUS(effect.status) == 1 && effect.said == "again\n");  // no button to let go of
  CHECK(fine.Signal() == 0 && WEXITSTATUS(fine.status) == 0 && fine.said.empty());
}

}  // namespace

int main(int argc, char** argv) {
  @autoreleasepool {
    if (argc > 2 && !strcmp(argv[1], "--one")) return BeTheOne(argv[2]);
    const char* place = getenv("TMPDIR");
    std::string home = std::string(place && *place ? place : "/tmp") + "/freelight-test-XXXXXX";
    if (!mkdtemp(&home[0])) return 1;
    setenv("HOME", home.c_str(), 1);
    LogInit();  // in there
    TestIdle();
    TestHold();
    TestHardAndKeys();
    TestPressed();
    TestHardAtOnce();
    TestEveryEffect();
    TestPointerStays();
    TestLensAndInk();
    TestMagnifierMissing();
    TestClockLooks();
    TestClockMoved();
    TestMouseButton();
    TestSleepAndEnd();
    TestSettings();
    TestMessage();
    TestPrepareLens();
    TestOwnKey();
    TestLookSpeed();
    TestCrash();
    [NSFileManager.defaultManager removeItemAtPath:@(home.c_str()) error:nil];
  }
  printf(g_failures ? "%d FAILED\n" : "all good\n", g_failures);
  return g_failures != 0;
}
