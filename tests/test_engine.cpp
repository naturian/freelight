// SPDX-License-Identifier: MIT
// What the buttons, the timer and the effects do, on a made-up desktop with two made-up remotes.
// Time only moves when a test says so: a talk of half an hour is over at once.
#include <cstdio>
#include <deque>
#include <map>
#include <string>
#include <vector>

#include "../src/engine.h"

namespace {

int g_bad = 0;

// What happened, one word each. The letter in front says what kind of thing it was, so that a
// test can ask for only what it is about:
//   k keys and mouse   e effect   c clock   p pointer   v vibration   t told   d drawing, lens   s saved
struct Journal {
  std::vector<std::pair<char, std::string>> all;
  double now = 100 * 60000., mark = now;
  void Add(char kind, const std::string& what) { all.push_back({kind, what}); }
  // ... and when, in ms since the last look
  void AddAt(char kind, const std::string& what) { Add(kind, what + "@" + std::to_string(int(now - mark))); }
};

struct FakeLink : RemoteLink {
  FakeLink(Journal& j, const char* n) : log(j), name(n) {}
  Journal& log;
  const std::string name;
  Config cfg;
  bool connected = true, paused = false, charging = false, fromMotion = false, shared = false;
  int battery = 85, transport = 2;

  void Configure(const Config& c) override { cfg = c; }
  void PlayHaptic(uint8_t w) override { log.Add('v', name + ":tick" + std::to_string(w)); }
  void PlayAlarm(int pulses, bool urgent) override {
    log.Add('v', name + (urgent ? ":urgent" : ":pulses") + std::to_string(pulses));
  }
  void StopAlarm() override { log.Add('v', name + ":quiet"); }
  void Rescan() override { log.Add('r', name + ":rescan"); }
  void Reconfigure() override { log.Add('r', name + ":reconfigure"); }
  void Activity() override {}
  bool Connected() const override { return connected; }
  bool Paused() const override { return paused; }
  int Transport() const override { return transport; }
  int Battery() const override { return battery; }
  bool Charging() const override { return charging; }
  std::wstring DeviceName() const override { return L"Spotlight 2"; }
  bool LightFromMotion() const override { return fromMotion; }
  bool ReceiverShared() const override { return shared; }
  bool HasActionButton() const override { return true; }
  bool HasPointerSpeed() const override { return true; }
  bool HasPressure() const override { return true; }
};

struct FakePlatform : Platform {
  explicit FakePlatform(Journal& j) : log(j) {}
  Journal& log;
  struct Timer {
    double period, due;
  };
  std::map<int, Timer> timers;
  // What was sent comes back as input later, as Windows does it.
  struct Echo {
    uint16_t vk;
    PointerReport mouse;
  };
  std::deque<Echo> echo;
  bool running = false, show = false, front = false, pan = true, ink = false, animations = true;
  bool hidden = false;
  int speed = -1;  // -1 = the user's own
  std::string clock;

  double Now() const override { return log.now; }
  int LocalMinutes() const override { return (10 * 60 + int(log.now / 60000) - 100) % 1440; }  // it is 10:00
  void StartTimer(TimerId id, int ms) override { timers[id] = {double(ms), log.now + ms}; }
  void StopTimer(TimerId id) override { timers.erase(id); }

  void SendChord(uint16_t c) override {
    static const std::map<int, const char*> names = {
        {VK_RIGHT, "right"}, {VK_LEFT, "left"}, {VK_HOME, "home"}, {VK_END, "end"}, {VK_F5, "F5"},
        {VK_VOLUME_UP, "louder"}, {VK_VOLUME_DOWN, "quieter"}, {'B', "B"}};
    const auto n = names.find(c & 0xFF);
    log.AddAt('k', std::string(c & CHORD_CTRL ? "Ctrl+" : "") + (c & CHORD_ALT ? "Alt+" : "") +
                       (c & CHORD_SHIFT ? "Shift+" : "") + (n == names.end() ? "?" : n->second));
    echo.push_back({uint16_t(c & 0xFF), {}});
  }
  void MouseClick() override {
    log.AddAt('k', "click");
    PointerReport down, up;
    down.leftDown = up.leftUp = true;
    echo.push_back({0, down});
    echo.push_back({0, up});
  }
  void MouseButton(bool down) override {
    log.AddAt('k', down ? "down" : "up");
    PointerReport r;
    (down ? r.leftDown : r.leftUp) = true;
    echo.push_back({0, r});
  }
  void MouseMove(int dx, int dy) override {
    log.Add('k', "move" + std::to_string(dx) + "," + std::to_string(dy));
    PointerReport r;
    r.dx = dx, r.dy = dy;
    r.noButtonFlags = true;
    echo.push_back({0, r});
  }
  void MouseWheel(int steps) override {
    log.Add('k', steps > 0 ? "wheel+" : "wheel-");
    PointerReport r;
    r.wheel = true;
    echo.push_back({0, r});
  }

  bool PresentationRunning() override { return running; }
  bool ShowOpen() override { return show; }
  bool ShowInFront() override { return front; }
  bool CanPan() override { return pan; }
  void Recenter() override { log.Add('p', "centre"); }
  void HideCursor(bool hide) override {
    if (hide != hidden) log.Add('p', hide ? "hidden" : "visible");
    hidden = hide;
  }
  void HoldPointerSpeed(int level) override {
    if (level != speed) log.Add('p', "speed" + std::to_string(level));
    speed = level;
  }
  void ReleasePointerSpeed() override {
    if (speed != -1) log.Add('p', "usual");
    speed = -1;
  }

  void SetLook(const Settings&) override {}
  void SetEffect(Effect e) override { log.AddAt('e', EffectKey(e)); }
  void Toast(const std::wstring& text) override { log.Add('t', Narrow(text)); }
  void ClearInk() override {
    log.Add('d', "wiped");
    ink = false;
  }
  bool HasInk() override { return ink; }
  void RefreshLens() override { log.AddAt('d', "lens"); }
  bool AnimationsOn() override { return animations; }
  // A letter for the look (plain, soon, over, flash), a capital one while the clock is large.
  void ShowClock(const ClockView& v) override {
    Clock(std::string(1, (v.big ? "PSOF" : "psof")[int(v.look)]) + Narrow(v.text));
  }
  void HideClock() override { Clock("-"); }
  void Clock(const std::string& c) {
    if (c != clock) log.Add('c', c);
    clock = c;
  }

  void StatusChanged() override {}
  void LiveChanged() override {}
  void Notify(const wchar_t* title, const wchar_t* text) override { log.Add('t', Narrow(title) + "/" + Narrow(text)); }
  void SaveSettings(const Settings&) override { log.AddAt('s', "saved"); }
};

// A desk with both remotes connected, factory settings and nothing else going on.
struct Desk {
  Journal log;
  FakeLink two{log, "two"}, one{log, "one"};
  FakePlatform os{log};
  Engine e{os, two, one};
  Settings& s = e.Prefs();

  Desk() {
    e.Start();
    e.ApplySettings();
    log.all.clear();
  }
  void Echoes() {
    while (!os.echo.empty()) {
      const auto x = os.echo.front();
      os.echo.pop_front();
      if (x.vk) {
        e.OnKey(Source::Other, x.vk, true);
        e.OnKey(Source::Other, x.vk, false);
      } else {
        e.OnPointer(Source::Other, x.mouse);
      }
    }
  }
  void Wait(double ms) {
    const double end = log.now + ms;
    for (;;) {
      Echoes();
      int id = 0;
      double due = end;
      for (const auto& t : os.timers)
        if (t.second.due < due || (t.second.due == due && !id)) id = t.first, due = t.second.due;
      if (!id) break;
      log.now = std::max(log.now, due);  // overdue after a sleep: once, not once for every period
      os.timers[id].due = log.now + os.timers[id].period;
      e.OnTimer(TimerId(id));
    }
    log.now = end;
  }
  void Event(Model m, PresenterEvent ev, LPARAM value = 0) {
    e.OnRemoteEvent(ev | WPARAM(m) << 8, value);
    Echoes();
  }
  void Buttons(Model m, LPARAM mask) { Event(m, PE_BUTTONS, mask); }
  void Press(Model m, LPARAM button) {  // a short one, 45 ms
    Buttons(m, button);
    Wait(45);
    Buttons(m, 0);
  }
  void Move(Model m, int dx, int dy) { Event(m, PE_MOVE, MAKELPARAM(dx, dy)); }
  // The remote moves the pointer: this many reports, 10 ms apart (the first one right now).
  void Motion(Source from, int reports, int dx = 3) {
    for (int i = 0; i < reports; ++i) {
      if (i) Wait(10);
      PointerReport r;
      r.dx = dx;
      r.noButtonFlags = true;
      e.OnPointer(from, r);
    }
  }
  void Key(Source from, uint16_t vk) {
    e.OnKey(from, vk, true);
    e.OnKey(from, vk, false);
    Echoes();
  }
  void Changed() {
    e.PrefsChanged();
    Forget();
  }
  void Forget() {
    log.all.clear();
    log.mark = log.now;
  }

  std::string Take(const char* kinds) {
    std::string t;
    for (const auto& x : log.all)
      if (strchr(kinds, x.first)) t += (t.empty() ? "" : " ") + x.second;
    Forget();
    return t;
  }
  void Is(const char* what, const char* kinds, const std::string& want) { Same(what, Take(kinds), want); }
  static void Same(const char* what, const std::string& got, const std::string& want) {
    printf("  %s  %s: %s\n", got == want ? "ok  " : "FAIL", what, got.c_str());
    if (got != want) printf("        wanted: %s\n", want.c_str());
    g_bad += got != want;
  }
  static void Yes(const char* what, bool good) { Same(what, good ? "yes" : "no", "yes"); }
};

constexpr Model S2 = SPOTLIGHT_2, S1 = SPOTLIGHT_1;

void Holding() {
  printf("holding the highlight button\n");
  {
    Desk d;
    d.Buttons(S2, BTN_SOFT);
    d.Is("light press: into the middle, pointer hidden", "ep", "speed4 centre spotlight@0 hidden");
    d.Wait(500);
    d.Buttons(S2, BTN_SOFT | BTN_HARD);
    d.Is("hard press: the other effect, and a tick", "epv", "two:tick0 laser@500");
    d.Wait(500);
    d.Buttons(S2, BTN_SOFT);
    d.Wait(170);
    d.Is("let go through the light press: not at once", "e", "");
    d.Wait(100);
    d.Is("... but when it stays pressed lightly", "e", "spotlight@10");
    d.Buttons(S2, BTN_SOFT | BTN_HARD);
    d.Wait(500);
    d.Forget();
    d.Buttons(S2, BTN_SOFT);
    d.Wait(100);
    d.Buttons(S2, 0);
    d.Wait(1000);
    d.Is("let go for good: the light effect does not flash up", "ep", "usual none@100 visible");
    d.Buttons(S2, BTN_SOFT);
    d.Buttons(S2, 0);
    d.Is("again soon after: the pointer stays where it is", "p", "speed4 hidden usual visible");
  }
  {
    // The light press is left to the remote and only seen as motion.
    Desk d;
    d.two.fromMotion = true;
    d.Motion(Source::Spotlight2, 2);
    d.Wait(1000);
    d.Is("two stray reports are no light press", "e", "");
    d.Motion(Source::Spotlight2, 11);
    d.Wait(1000);
    // The last report came at 100 ms. 250 ms later it is over, noticed by a look every 40 ms.
    d.Is("the third one is, and it ends 250 ms after the last", "e", "spotlight@20 none@380");
    d.Motion(Source::Spotlight2, 5, 0);
    d.Is("reports without any movement count, too", "e", "spotlight@20");
    d.Wait(1000);
    d.Motion(Source::Other, 20);
    d.Is("another mouse does not", "e", "none@280");
    d.two.shared = true;
    d.Motion(Source::SharedReceiver, 20);
    d.Is("nor one behind the same receiver", "e", "");
    d.two.shared = false;
    d.Motion(Source::SharedReceiver, 20);
    d.Is("a receiver of its own is fine", "e", "spotlight@20");
    d.Wait(1000);
    d.Forget();

    d.Buttons(S2, BTN_HARD);
    d.Motion(Source::Spotlight2, 40);
    d.Is("hard press while moving", "e", "laser@0");
    d.Buttons(S2, 0);
    d.Motion(Source::Spotlight2, 51);
    d.Wait(1000);
    d.Is("let go but still held lightly: after 350 ms", "e", "spotlight@350 none@780");
    d.Buttons(S2, BTN_HARD);
    d.Motion(Source::Spotlight2, 40);
    d.Buttons(S2, 0);
    d.Wait(1000);
    d.Is("let go for good: gone without the light effect", "e", "laser@0 none@670");
  }
  {
    Desk d;  // HID++ is not working, so motion means pressed
    d.one.connected = false;
    d.Motion(Source::Spotlight1, 4);
    d.Wait(1000);
    d.Is("a remote that is not set up: motion shows the light effect", "er", "one:rescan spotlight@30 none@330");
  }
  {
    Desk d;
    d.s.keys[S1].light = Effect::Squarelight;
    d.Changed();
    for (int i = 0; i < 3; ++i) {
      d.Yes("the hold of the Spotlight 1 is taken over", !d.one.cfg.holdFromMotion);
      d.Buttons(S1, BTN_SOFT);
      d.Wait(800);
      d.Buttons(S1, 0);
      d.Wait(800);
    }
    d.Yes("... until the pointer stood still in three of them", d.one.cfg.holdFromMotion);
  }
}

void Freezing() {
  printf("effects that stay\n");
  Desk d;
  d.s.freeze = true;
  d.Changed();
  d.Yes("taps are reported to us", d.two.cfg.divertTap);
  d.Buttons(S2, BTN_SOFT);
  d.Wait(400);
  d.Buttons(S2, 0);
  d.Wait(5000);
  d.Is("the effect stays after letting go", "e", "spotlight@0");
  d.Press(S2, BTN_TAP);
  d.Wait(300);
  d.Is("a tap ends it and does nothing else", "ek", "none@0");
  d.Press(S2, BTN_TAP);
  d.Is("nor does a second one right after", "ek", "");
  d.Wait(1000);
  d.Forget();
  d.Press(S2, BTN_TAP);
  d.Is("later a tap clicks again", "ek", "click@0");

  auto hold = [&](int ms) {
    d.Wait(5000);
    d.Buttons(S2, BTN_SOFT);
    d.Wait(ms);
    d.Buttons(S2, 0);
    d.Wait(500);
    d.Forget();
  };
  hold(400);
  d.Press(S2, BTN_NEXT);
  d.Is("turning the slide ends it", "ek", "right@0 none@0");
  hold(400);
  d.Key(Source::Spotlight2, VK_RIGHT);
  d.Is("... also when the remote does it by itself", "ek", "none@0");
  hold(400);
  d.Key(Source::Other, VK_RIGHT);
  d.Is("... but not from the keyboard", "ek", "");
  d.Key(Source::Other, VK_ESCAPE);
  d.Is("Esc ends it", "ek", "none@0");
  hold(400);
  d.two.connected = false;
  d.Event(S2, PE_DISCONNECTED);
  d.Is("and so does losing the remote", "ek", "none@0");
  d.two.connected = true;
  d.Buttons(S2, BTN_SOFT);
  d.Wait(200);
  d.Buttons(S2, 0);
  d.Is("a short press leaves nothing", "e", "spotlight@0 none@200");
  d.Buttons(S2, BTN_SOFT | BTN_HARD);
  d.Buttons(S2, 0);
  d.Wait(1000);
  d.Is("a hard press does, however short", "e", "laser@0");
  d.s.freeze = false;
  d.e.PrefsChanged();
  d.Is("switching this off in Settings ends it", "e", "none@0");
  d.s.freeze = true;
  d.s.keys[S2].light = Effect::Draw;
  d.Changed();
  d.Buttons(S2, BTN_SOFT);
  d.Wait(500);
  d.Buttons(S2, 0);
  d.Is("the pen does not stay", "e", "draw@0 none@500");

  Desk m;  // the light press seen as motion
  m.two.fromMotion = true;
  m.s.freeze = true;
  m.Changed();
  m.Motion(Source::Spotlight2, 50);
  m.Wait(2000);
  m.Is("a hold seen as motion stays, too", "e", "spotlight@20");
  m.Press(S2, BTN_TAP);
  m.Is("... and is ended by a tap", "ek", "none@0");
}

void Presses() {
  printf("presses\n");
  {
    Desk d;
    d.Press(S2, BTN_TAP);
    d.Is("a tap clicks", "k", "click@0");
    d.Press(S1, BTN_TAP);
    d.Wait(2000);
    d.Is("... once no second one can follow", "k", "click@700");
    auto held = [&] {
      d.Buttons(S1, BTN_SOFT);
      d.Wait(400);
      d.Buttons(S1, 0);
      d.Wait(1000);
    };
    d.Press(S1, BTN_TAP);
    d.Wait(400);
    d.Press(S1, BTN_TAP);
    d.Wait(1000);
    d.Is("a double tap chooses another hold effect", "kvt", "one:tick4 Magnifier");
    held();
    d.Is("... which holding then shows", "e", "magnifier@0 none@400");
    d.Press(S1, BTN_DOUBLETAP);
    d.Is("once more, reported by the remote itself: back", "kvt", "one:tick4 Spotlight");
    held();
    d.Is("... to the usual one", "e", "spotlight@0 none@400");
    d.Press(S1, BTN_DOUBLETAP);
    d.s.keys[S1].light = Effect::Laser;
    d.Changed();
    held();
    d.Is("changing the effect in Settings counts more", "e", "laser@0 none@400");
    d.Press(S1, BTN_DOUBLETAP);
    d.s.dimPercent = 50;
    d.Changed();
    held();
    d.Is("... changing something else does not", "e", "magnifier@0 none@400");
    d.Press(S1, BTN_TAP);
    d.Wait(100);
    d.Buttons(S1, BTN_SOFT);
    d.Is("a tap, then a hold: the click does not wait", "k", "click@145");
  }
  {
    Desk d;
    KeyPrefs& k = d.s.keys[S2];
    k.act[G_BACK] = KeyAction::Custom;
    k.chord[G_BACK] = CHORD_CTRL | CHORD_SHIFT | VK_F5;
    k.act[G_NEXT] = KeyAction::Custom;
    k.chord[G_NEXT] = VK_RIGHT;
    d.s.centerOnSlide = true;
    d.os.running = true;
    d.Changed();
    d.Yes("own keys are taken over", d.two.cfg.divertKeys == std::set<uint16_t>{hidpp::CID_BACK, hidpp::CID_NEXT, hidpp::CID_BACK_HOLD});
    d.Press(S2, BTN_BACK);
    d.Is("own key with Ctrl and Shift", "kp", "Ctrl+Shift+F5@0");
    d.Press(S2, BTN_NEXT);
    d.Is("an arrow key as own key turns the slide", "kp", "right@0 centre");
  }
  {
    Desk d;
    d.s.keys[S2].act[G_BACK2] = KeyAction::FirstSlide;
    d.s.keys[S2].act[G_NEXT2] = KeyAction::BlackScreen;
    d.Changed();
    d.Press(S2, BTN_BACK);
    d.Wait(100);
    d.Press(S2, BTN_BACK);
    d.Is("twice for the first slide: the first press need not wait", "k", "left@0 home@145");
    d.Press(S2, BTN_NEXT);
    d.Wait(1000);
    d.Is("twice for a black screen: it has to", "k", "right@360");
    d.Press(S2, BTN_NEXT);
    d.Press(S2, BTN_NEXT);
    d.Wait(1000);
    d.Is("... and then the slide stays", "k", "B@45");
  }
}

void Keeping() {
  printf("back or next held\n");
  Desk d;
  KeyAction& back = d.s.keys[S2].act[G_BACK_HOLD];
  KeyAction& next = d.s.keys[S2].act[G_NEXT_HOLD];
  d.Buttons(S2, BTN_BACK_HOLD);
  d.Wait(2000);
  d.Buttons(S2, 0);
  d.Is("the first slide, once", "kv", "two:tick4 home@0");
  next = KeyAction::PageForward;
  back = KeyAction::VolumeDown;
  d.Changed();
  d.Buttons(S2, BTN_NEXT_HOLD);
  d.Wait(1200);
  d.Buttons(S2, 0);
  d.Wait(1000);
  d.Is("fast paging: one, a pause, then three a second", "kv", "right@0 right@480 right@800 right@1120");
  d.Buttons(S2, BTN_BACK_HOLD);
  d.Wait(500);
  d.Buttons(S2, 0);
  d.Wait(1000);
  d.Is("volume: six a second", "kv", "quieter@0 quieter@160 quieter@320 quieter@480");
  auto forever = [&](LPARAM button) {
    d.Buttons(S2, button);
    d.Wait(60000);
    int n = 0;
    for (const auto& x : d.log.all) n += x.first == 'k';
    const std::string last = d.log.all.back().second;
    d.Buttons(S2, 0);
    d.Forget();
    return std::to_string(n) + " " + last;
  };
  d.Same("never let go: paging stops by itself", forever(BTN_NEXT_HOLD), "75 right@23840");
  d.Same("... and so does the volume", forever(BTN_BACK_HOLD), "150 quieter@23840");

  next = KeyAction::MoveScroll;
  back = KeyAction::MoveVolume;
  d.Changed();
  d.Yes("the remote reports its motion for these", d.two.cfg.moveKeys == std::set<uint16_t>{hidpp::CID_BACK_HOLD, hidpp::CID_NEXT_HOLD});
  d.Buttons(S2, BTN_NEXT_HOLD);
  d.Move(S2, 50, -100);
  d.Is("scrolling: a tick, and nothing before 160", "kv", "two:tick4");
  d.Move(S2, 0, -60);
  d.Is("up", "k", "wheel+");
  d.Move(S2, 0, 330);
  d.Is("down by two, the rest is kept", "k", "wheel- wheel-");
  d.Move(S2, 0, 150);
  d.Is("... for the next step", "k", "wheel-");
  d.Buttons(S2, 0);
  d.Move(S2, 0, 500);
  d.Is("let go: nothing", "k", "");
  d.Buttons(S2, BTN_BACK_HOLD);
  d.Move(S2, 0, -130);
  d.Move(S2, 0, 70);
  d.Buttons(S2, 0);
  d.Is("volume by moving, a step every 60", "k", "louder@0 louder@0 quieter@0");

  next = KeyAction::MovePan;
  d.Changed();
  auto drag = [&] {
    d.Buttons(S2, BTN_NEXT_HOLD);
    d.Move(S2, 8, 5);
  };
  d.Buttons(S2, BTN_NEXT_HOLD);
  d.Move(S2, 5, -6);
  d.Is("panning: a steady hand does not start it", "k", "");
  d.Move(S2, 1, 0);
  d.Move(S2, -3, 2);
  d.Buttons(S2, 0);
  d.Is("dragging", "k", "down@0 move6,-6 move-3,2 up@0");
  drag();
  d.two.connected = false;
  d.Event(S2, PE_DISCONNECTED);
  d.Is("the connection is lost: the button is let go", "k", "down@0 move8,5 up@0");
  d.two.connected = true;
  drag();
  d.Wait(2900);
  d.Move(S2, 1, 1);
  d.Is("still held after 2.9 s", "k", "down@0 move8,5 move1,1");
  d.Wait(10000);
  d.Is("silence for 3 s: let go", "k", "up@3000");
  d.Move(S2, 20, 0);
  d.Buttons(S2, 0);
  d.Is("moving on drags again", "k", "down@0 move20,0 up@0");
  drag();
  d.e.TogglePause();
  d.Is("pausing lets go", "k", "down@0 move8,5 up@0");
  d.e.TogglePause();
  d.Buttons(S2, 0);
  drag();
  d.Forget();
  d.e.Shutdown();
  d.Is("and so does quitting", "k", "up@0");
  d.Buttons(S2, 0);
  d.os.pan = false;
  d.Forget();
  drag();
  d.Buttons(S2, 0);
  d.Is("where dragging would turn the slide, the pointer only moves", "k", "move8,5");
}

void Timer() {
  printf("talk timer\n");
  Desk d;
  d.s.timerOn = true;
  d.s.talkMinutes = 5;
  d.s.remind1 = 1;
  d.s.remind2 = 2;
  d.Changed();
  d.Press(S2, BTN_NEXT);
  d.Yes("Next without a presentation does not start it", !d.e.TimerRunning());
  d.Same("... it waits", Narrow(d.e.TimerLine()), "Waiting for the first Next");
  d.os.running = true;
  d.Forget();
  d.Press(S2, BTN_NEXT);
  d.Is("the first Next does, and is felt in both remotes", "ckv", "p5:00 two:tick4 one:tick4 right@0");
  d.Wait(60000 - 45);
  d.Same("time left", Narrow(d.e.TimerLine()) + " " + d.os.clock, "4:00 left p4:00");
  d.Wait(119900);
  d.Forget();
  d.Wait(5000);
  d.Is("first reminder: the clock turns amber, is large and blinks for 4 s", "cv",
       "s2:00 two:pulses2 one:pulses2 S2:00 P2:00 S1:59 P1:59 S1:58 P1:58 S1:57 P1:57 s1:56");
  d.Wait(54900);
  d.Forget();
  d.os.animations = false;
  d.Wait(5000);
  d.Is("second one, with animations off in the system", "cv",
       "s1:00 two:pulses2 one:pulses2 S1:00 S0:59 S0:58 S0:57 s0:56");
  d.os.animations = true;
  d.Wait(54900);
  d.Forget();
  d.Wait(2000);
  d.Is("the end: insistent, red and inverted in turn", "cv",
       "s0:00 two:urgent4 one:urgent4 S0:00 F+0:00 O+0:01 F+0:01");
  d.Wait(10000);
  d.Same("afterwards", d.os.clock + " " + Narrow(d.e.TimerLine()), "o+0:11 0:11 over time");
  d.os.running = false;
  d.Wait(2 * 60000);
  d.Yes("still running 2 minutes after the presentation was closed", d.e.TimerRunning());
  d.Wait(2 * 60000);
  d.Yes("... but not after 4", !d.e.TimerRunning() && d.os.clock == "-" && !d.os.timers.count(TIMER_TALK));

  d.s.ownScreen = 2;  // the time of day instead
  d.s.talkMinutes = 1;
  d.s.remind1 = d.s.remind2 = 0;
  d.Changed();
  d.e.ToggleTimer();
  d.Wait(59900);
  d.Forget();
  d.Wait(1200);
  d.Is("the end while the clock shows the time of day", "c", "O0:00 F0:00 O0:00");
  d.e.ToggleTimer();
  d.Yes("stopped by hand", !d.e.TimerRunning());
}

void Alarm() {
  printf("alarm\n");
  Desk d;
  d.s.alarmAt = 10 * 60 + 3;
  d.s.haptics = HapticMode::Off;
  d.Changed();
  d.Yes("vibration is off", !d.two.cfg.hapticEnabled);
  d.Wait(3 * 60000 - 100);
  d.Is("not before its time", "cvts", "saved@400");
  d.Wait(1200);
  d.Is("at 10:03, although vibration is off", "cvts",
       "O10:03 It is 10:03/The alarm you set in Freelight. two:urgent4 one:urgent4 saved@500 F10:03 O10:03");
  d.Yes("vibration is on for as long as that takes", d.two.cfg.hapticEnabled && d.s.alarmAt == -1);
  d.Wait(8000);
  d.Yes("... and not longer", !d.two.cfg.hapticEnabled);
  d.Wait(24 * 60 * 60000.);
  d.Is("only once", "vt", "");
  d.s.alarmAt = 10 * 60 + 5;
  d.os.running = true;
  d.Changed();
  d.Wait(2 * 60000);
  d.Is("in a presentation: without a message", "vt", "two:urgent4 one:urgent4");
  d.s.alarmAt = 10 * 60 + 8;
  d.Changed();
  d.log.now += 30 * 60000;  // asleep
  d.Wait(60000);
  d.Is("the PC slept through it: not late", "vt", "");
}

void Battery() {
  printf("battery\n");
  Desk d;
  auto level = [&](int percent) {
    d.two.battery = percent;
    d.Event(S2, PE_BATTERY, percent);
  };
  level(15);
  d.Is("15 %: fine", "tv", "");
  level(14);
  level(13);
  d.Is("14 %: told once", "tv", "Spotlight 2: battery low/Only 14% left. Please charge it soon.");
  d.Buttons(S1, BTN_SOFT);
  d.Buttons(S1, 0);
  d.Is("the other remote does not vibrate for it", "tv", "");
  d.Press(S2, BTN_NEXT);
  d.Press(S2, BTN_NEXT);
  d.Is("this one does, with the next press", "tv", "two:pulses3");
  level(26);
  level(9);
  for (int i = 0; i < 2; ++i) {
    d.Buttons(S2, BTN_SOFT);
    d.Buttons(S2, 0);
  }
  d.Is("charged in between: again", "tv",
       "Spotlight 2: battery low/Only 9% left. Please charge it soon. two:pulses3");
  d.two.charging = true;
  level(9);
  d.two.charging = false;
  d.s.batteryAlarm = false;
  d.Changed();
  level(8);
  d.Press(S2, BTN_NEXT);
  d.Is("switched off", "tv", "");
  d.Same("status", Narrow(d.e.StatusLine()), "Spotlight 2 (battery 8%) · Spotlight 1 (battery 85%)");
}

void Breathing() {
  printf("breathing\n");
  Desk d;
  d.Press(S2, BTN_ACTION);
  d.Wait(3000 - 45);
  d.Is("the action button starts it", "v", "two:tick4");
  d.Wait(100);
  d.Is("breathe in after 3 s", "v", "two:pulses2 one:pulses2");
  d.Wait(5800);
  d.Is("... and hold", "v", "");
  d.Wait(200);
  d.Is("breathe out after 6 more", "v", "two:pulses1 one:pulses1");
  d.one.connected = false;
  d.Wait(66000);
  d.Is("six rounds and a tick at the end", "v",
       "two:pulses2 two:pulses1 two:pulses2 two:pulses1 two:pulses2 two:pulses1 two:pulses2 two:pulses1 "
       "two:pulses2 two:pulses1 two:tick4");
  d.Yes("over", d.e.BreathMs() < 0 && !d.os.timers.count(TIMER_BREATH));
  d.one.connected = true;
  d.e.ToggleBreath();
  d.Wait(4000);
  d.Forget();
  d.Press(S1, BTN_NEXT);
  d.Is("paging on stops it", "vk", "two:quiet one:quiet right@0");
  d.Yes("... at once", d.e.BreathMs() < 0);
  d.Wait(1000);
  d.Press(S2, BTN_ACTION);
  d.Wait(5000);
  d.Press(S2, BTN_ACTION);
  d.Yes("the action button stops it and does not start it again", d.e.BreathMs() < 0);
}

void Pausing() {
  printf("pause\n");
  Desk d;
  d.e.Latch(Effect::Laser);
  d.Is("an effect switched on in Settings", "et", "Laser dot  —  Esc to stop laser@0");
  d.e.TogglePause();
  d.Wait(1000);
  d.Is("pausing ends it and is saved", "es", "none@0 saved@400");
  d.Yes("the remotes work by themselves", !d.two.cfg.divertSoft && !d.two.cfg.divertHard && d.two.cfg.divertKeys.empty());
  d.Buttons(S2, BTN_SOFT);
  d.Buttons(S2, 0);
  d.Press(S2, BTN_NEXT);
  d.Is("nothing happens", "ekp", "");
  d.Same("status", std::to_string(d.e.StatusLevel()) + " " + Narrow(d.e.StatusLine()),
         "2 Spotlight 2 (battery 85%) · Spotlight 1 (battery 85%) · effects paused");
  d.Buttons(S2, BTN_SOFT);
  d.e.TogglePause();
  d.Yes("and back", d.two.cfg.divertSoft && d.two.cfg.divertHard);
  d.Is("a button that is held counts again", "e", "spotlight@0");
}

void Pointer() {
  printf("pointer and screen\n");
  {
    Desk d;
    d.s.pointerSpeed = 7;
    d.s.recenter = false;
    d.Changed();
    d.Buttons(S2, BTN_SOFT);
    d.Wait(500);
    d.Is("its speed changes while the button is held", "p", "speed7 hidden");
    d.Buttons(S2, 0);
    d.Is("and back", "p", "usual visible");
    d.s.hideCursor = false;
    d.Changed();
    d.Buttons(S2, BTN_SOFT);
    d.Buttons(S2, 0);
    d.Is("hiding it is switched off", "p", "speed7 usual");
    d.s.hideCursor = true;
    d.Changed();
    d.e.Preview(Effect::Spotlight);
    d.Is("a preview from Settings leaves it alone", "ep", "spotlight@0");
    d.e.Preview(Effect::None);
    d.Is("... and goes away", "ep", "none@0");
  }
  {
    Desk d;
    d.s.centerOnSlide = true;
    d.Changed();
    d.Press(S2, BTN_NEXT);
    d.Is("into the middle on a new slide: not without a presentation", "kp", "right@0");
    d.os.running = d.os.show = true;
    d.Press(S2, BTN_NEXT);
    d.Is("with one", "kp", "right@0 centre");
    d.Key(Source::Spotlight2, VK_NEXT);
    d.Is("also when the remote pages by itself", "kp", "centre");
    d.Key(Source::Other, VK_NEXT);
    d.Is("not from the keyboard", "kp", "");
    d.Buttons(S2, BTN_SOFT);
    d.Forget();
    d.Buttons(S2, BTN_SOFT | BTN_NEXT);
    d.Is("nor while the highlight button is held", "kp", "right@0");
  }
  {
    Desk d;
    d.os.ink = true;
    d.Press(S2, BTN_NEXT);
    d.Is("the key we send comes back and wipes the drawing", "kd", "right@0 wiped");
    d.os.ink = true;
    d.Press(S2, BTN_TAP);
    d.Is("a click does not", "kd", "click@0");
    d.os.front = true;
    d.Press(S2, BTN_TAP);
    d.Is("... except in a slide show", "kd", "click@0 wiped");
    d.s.keys[S2].light = Effect::Magnifier;
    d.Changed();
    d.Buttons(S2, BTN_SOFT);
    d.Wait(5000);
    d.Forget();
    d.Key(Source::Other, VK_RIGHT);
    d.Wait(10000);
    d.Is("the magnifier looks again after a slide change", "d", "lens@305 lens@1005 lens@2505");
  }
  {
    Desk d;
    d.two.connected = false;
    d.e.OnKey(Source::Spotlight2, VK_RIGHT, false);
    d.Is("a sign of life from a lost remote, even a key let go", "r", "two:rescan");
    d.Motion(Source::Spotlight2, 2);
    d.Is("... is not looked into all the time", "r", "");
    d.two.connected = true;
  }
}

void SettingsSaved() {
  printf("settings\n");
  Desk d;
  d.s.pointerSpeed = 9;
  d.s.pane = 3;
  d.s.haptics = HapticMode::EveryPress;
  d.e.PrefsChanged();
  d.Wait(300);
  d.e.PrefsChanged();
  d.Wait(1000);
  d.Is("saved once things have calmed down", "s", "saved@700");
  d.Buttons(S2, BTN_SOFT);
  d.Buttons(S2, 0);
  d.Is("vibration with every press", "v", "two:tick4");
  d.s.hapticStrength = 90;
  d.Changed();
  d.Wait(1000);
  d.Is("a new strength is felt, only in the remote that has it", "v", "one:pulses1");
  d.e.ResetToDefaults();
  d.Yes("factory settings, but the same page", d.s.pointerSpeed == 4 && d.s.pane == 3 && d.s.welcomed);
}

}  // namespace

int main() {
  g_german = 0;
  Holding();
  Freezing();
  Presses();
  Keeping();
  Timer();
  Alarm();
  Battery();
  Breathing();
  Pausing();
  Pointer();
  SettingsSaved();
  printf("%s\n", g_bad ? "FAILED" : "PASSED");
  return g_bad ? 1 : 0;
}
