// SPDX-License-Identifier: MIT
// macOS: from the raw reports of a Spotlight 2 to what the screen is told, through the real report
// decoder and the real MacSession with its engine and timers. What would touch the Mac (posting
// events, the pointer, the overlay, the list of windows) is only written down, and the connection to
// the remote is made up. Time moves when the test says so, so a busy Mac cannot spoil it. The
// settings are in a folder of their own.
#include <unistd.h>

#include <cstdio>
#include <fstream>
#include <iterator>

#include "../mac/input_mac.h"
#include "../mac/session_mac.h"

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
  using MacSession::notice_;
  std::string log;
  double now = 1000;
  bool send = true, show = true, pan = false;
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
  bool CanPan() override { return pan; }
  void Recenter() override { log += " centre"; }
  void SetLook(const Settings&) override {}
  void SetEffect(Effect e) override { log += std::string(" ") + EffectKey(e); }
  void ClearInk() override { log += " wiped"; }
  bool HasInk() override { return false; }
  void RefreshLens() override { log += " lens"; }
  void StatusChanged() override {}
  void LiveChanged() override {}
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
    if (i == 2) CHECK(s.os.log == " centre spotlight");  // at once, not when it ends
  }
  CHECK(s.os.log == " centre spotlight");
  for (int i = 0; i < 100; ++i) s.Motion(0, 0), s.Step();  // a steady hand: still held
  CHECK(s.os.log == " centre spotlight");
  s.Wait(200);
  CHECK(s.os.log == " centre spotlight");  // motion may stop for a moment
  s.Wait(100);
  CHECK(s.Until(" centre spotlight none"));  // let go: only a timer can tell
  s.Wait(2000);
  CHECK(s.os.log == " centre spotlight none");
  for (int i = 0; i < 20; ++i) s.Motion(2, 1), s.Step();  // again soon: the pointer stays where it is
  CHECK(s.os.log == " centre spotlight none spotlight");
  s.Wait(300);
  CHECK(s.Until(" centre spotlight none spotlight none"));
}

void TestHardAndKeys() {
  printf("a hard press, and the slide buttons\n");
  Setup s;
  const WPARAM buttons = PE_BUTTONS | SPOTLIGHT_2 << 8;
  for (int i = 0; i < 10; ++i) s.Motion(1, 1), s.Step();
  s.engine.OnRemoteEvent(buttons, BTN_HARD);  // over HID++
  for (int i = 0; i < 10; ++i) s.Motion(1, 1), s.Step();
  CHECK(s.os.log == " centre spotlight none");  // the laser dot is not built yet
  s.engine.OnRemoteEvent(buttons, 0);
  s.Wait(700);
  CHECK(s.Until(" centre spotlight none"));
  s.engine.Prefs().keys[SPOTLIGHT_2].second = Effect::Squarelight;
  s.os.log.clear();
  s.engine.OnRemoteEvent(buttons, BTN_HARD);
  s.engine.OnRemoteEvent(buttons, 0);
  s.Wait(700);
  CHECK(s.Until(" squarelight none"));

  Setup k;  // Next is typed by the remote itself: the engine only takes note
  k.engine.Prefs().timerOn = true;
  k.engine.ApplySettings();
  k.os.log.clear();
  CHECK(!k.engine.TimerRunning());
  for (int i = 0; i < 100; ++i) k.Key(0x4F), k.Step(false);  // held, and repeated by the receiver
  CHECK(k.keys == 1);
  k.Wait(100);
  CHECK(k.keys == 2);  // let go
  CHECK(k.engine.TimerRunning() && k.os.log.empty());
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
    CHECK(os.log == " down drag");
    os.log.clear();
  }
};

void TestMouseButton() {
  printf("the mouse button never stays down\n");
  Drag let;
  let.engine.OnRemoteEvent(kButtons, 0);
  CHECK(let.os.log == " up");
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
  CHECK(sleep.os.log == " up none forgotten");
  sleep.os.log.clear();
  sleep.Wait(5000);
  CHECK(sleep.os.log.empty());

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
  CHECK(s.os.log.empty() && s.os.notice_ == L"Title – text");  // the show is on: only in the menu
  s.os.show = false;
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

}  // namespace

int main() {
  @autoreleasepool {
    const char* place = getenv("TMPDIR");
    std::string home = std::string(place && *place ? place : "/tmp") + "/freelight-test-XXXXXX";
    if (!mkdtemp(&home[0])) return 1;
    setenv("HOME", home.c_str(), 1);
    TestIdle();
    TestHold();
    TestHardAndKeys();
    TestMouseButton();
    TestSleepAndEnd();
    TestSettings();
    TestMessage();
    [NSFileManager.defaultManager removeItemAtPath:@(home.c_str()) error:nil];
  }
  printf(g_failures ? "%d FAILED\n" : "all good\n", g_failures);
  return g_failures != 0;
}
