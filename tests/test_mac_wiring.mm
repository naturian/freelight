// SPDX-License-Identifier: MIT
// macOS: from the raw reports of a Spotlight 2 to what the screen is told, through the real report
// decoder, the real engine and the real timers of MacPlatform. What would touch the Mac (keys, the
// pointer, the overlay, the list of windows) is only written down, and the connection to the remote
// is made up. Time moves when the test says so, so a busy Mac cannot spoil it.
#include <cstdio>

#include "../mac/input_mac.h"
#include "../mac/platform_mac.h"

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

struct Desk : MacPlatform {
  std::string log;
  double now = 1000;
  std::function<void(TimerId)>& OnTimerFn() { return onTimer_; }
  double Now() const override { return now; }
  void SendChord(uint16_t c) override { log += " key" + std::to_string(c); }
  void MouseClick() override { log += " click"; }
  void MouseButton(bool d) override { log += d ? " down" : " up"; }
  void MouseMove(int, int) override { log += " move"; }
  void MouseWheel(int) override { log += " wheel"; }
  bool PresentationRunning() override { return true; }
  bool ShowOpen() override { return true; }
  bool ShowInFront() override { return true; }
  bool CanPan() override { return false; }
  void Recenter() override { log += " centre"; }
  void SetLook(const Settings&) override {}
  void SetEffect(Effect e) override { log += std::string(" ") + EffectKey(e); }
  void Toast(const std::wstring&) override { log += " toast"; }
  void ClearInk() override { log += " wiped"; }
  bool HasInk() override { return false; }
  void RefreshLens() override { log += " lens"; }
  void StatusChanged() override {}
  void LiveChanged() override {}
  void Notify(const wchar_t*, const wchar_t*) override { log += " message"; }
  void SaveSettings(const Settings&) override { log += " saved"; }
};

// Put together as in App::Start (main.mm).
struct Setup {
  Desk os;
  Link two, one;
  Engine engine{os, two, one};
  ReportDecoder mouse, keyboard;
  double nextIdle = 0;
  int keys = 0;  // key events the engine was told

  Setup() {
    const auto m = Hex(kMouse), k = Hex(kKeyboard);
    mouse = ReportDecoder(m.data(), m.size());
    keyboard = ReportDecoder(k.data(), k.size());
    one.connected = false;
    os.OnTimerFn() = [this](TimerId id) { engine.OnTimer(id); };
    engine.Start();
    engine.ApplySettings();
    os.log.clear();
  }
  ~Setup() { os.OnTimerFn() = nullptr; }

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
  CHECK(s.os.log == " centre spotlight laser");
  s.engine.OnRemoteEvent(buttons, 0);
  s.Wait(700);
  CHECK(s.Until(" centre spotlight laser none"));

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

}  // namespace

int main() {
  @autoreleasepool {
    TestIdle();
    TestHold();
    TestHardAndKeys();
  }
  printf(g_failures ? "%d FAILED\n" : "all good\n", g_failures);
  return g_failures != 0;
}
