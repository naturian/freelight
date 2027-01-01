// SPDX-License-Identifier: MIT
// What the buttons, the timer and the effects do, on a made-up desktop with two made-up remotes.
// Time only moves when a test says so: a talk of half an hour is over at once.
#include <cstdio>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../src/demo.h"
#include "../src/engine.h"

namespace {

int g_bad = 0;

// What happened, one word each. The letter in front says what kind of thing it was, so that a
// test can ask for only what it is about:
//   k keys and mouse   e effect   c clock   p pointer   v vibration   t told   d drawing, lens   s saved
//   w what a real press does (for the settings window)
//   r connection   u status (tray and settings window)   l live part of the settings window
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
  // What a desktop may not be able to do.
  bool send = true, motion = true, esc = true;
  std::set<Effect> missing;
  std::string clock, clockAt;
  Settings look, saved;  // as last handed over

  bool CanSend() override { return send; }
  bool CanShow(Effect e) override { return !missing.count(e); }
  bool SeesMotion(Model) override { return motion; }
  bool HearsEsc() override { return esc; }

  double Now() const override { return log.now; }
  int LocalMinutes() const override { return (10 * 60 + int(log.now / 60000) - 100) % 1440; }  // it is 10:00
  void StartTimer(TimerId id, int ms) override { timers[id] = {double(ms), log.now + ms}; }
  void StopTimer(TimerId id) override { timers.erase(id); }

  void SendChord(uint16_t c) override {
    static const std::map<int, const char*> names = {
        {VK_RIGHT, "right"}, {VK_LEFT, "left"}, {VK_HOME, "home"}, {VK_END, "end"}, {VK_F5, "F5"},
        {VK_VOLUME_UP, "louder"}, {VK_VOLUME_DOWN, "quieter"}, {'B', "B"}, {VK_ESCAPE, "esc"}};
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
  void IntoShow() override { ++into; }
  int into = 0;  // asked to leave the presenter view
  void KeepInShow(bool on) override {
    if (on != kept) log.AddAt('b', on ? "kept" : "free");
    kept = on;
  }
  bool kept = false;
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

  void SetLook(const Settings& s) override { look = s; }
  void SetEffect(Effect e) override { log.AddAt('e', EffectKey(e)); }
  void SetArea(Area a) override { log.AddAt('a', a == Area::Drag ? "drag" : a == Area::Stay ? "stay" : "usual"); }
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
    clockAt = std::to_string(v.x) + "," + std::to_string(v.y);
    Clock(std::string(1, (v.big ? "PSOF" : "psof")[int(v.look)]) + Narrow(v.text));
  }
  void HideClock() override { Clock("-"); }
  void Clock(const std::string& c) {
    if (c != clock) log.Add('c', c);
    clock = c;
  }

  void StatusChanged() override { log.Add('u', "status"); }
  void LiveChanged() override { log.Add('l', "live"); }
  // The press, and the action or the effect that goes with it.
  void Pressed(const demo::What& w) override {
    static const char* names[] = {"tap", "tap2", "back", "back2", "backHold", "next", "next2", "nextHold", "action", "action2"};
    const std::string fx = w.effect == Effect::None ? "none" : Narrow(EffectName(w.effect));
    if (w.press == demo::kLight || w.press == demo::kHard) return log.Add('w', (w.press == demo::kLight ? "light:" : "hard:") + fx);
    log.Add('w', names[w.press] + std::string(":") + std::to_string(int(w.action)) + (w.after ? ">" + fx : ""));
  }
  void Notify(const wchar_t* title, const wchar_t* text) override { log.Add('t', Narrow(title) + "/" + Narrow(text)); }
  void SaveSettings(const Settings& s) override {
    log.AddAt('s', "saved");
    saved = s;
  }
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
  // In the end everything is let go and switched off. A timer that still runs then would keep
  // the app awake for good.
  ~Desk() {
    Buttons(SPOTLIGHT_2, 0);
    Buttons(SPOTLIGHT_1, 0);
    if (e.TimerRunning()) e.ToggleTimer();
    if (e.BreathMs() >= 0) e.ToggleBreath();
    os.running = false;
    s.alarmAt = -1;
    s.ownScreen = 1;
    e.PrefsChanged();
    Wait(5 * 60000);
    std::string left;
    for (const auto& t : os.timers) left += (left.empty() ? "" : " ") + std::to_string(t.first);
    Same("no timer is left running", left, "");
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
  void Click(Source from) {
    PointerReport down, up;
    down.leftDown = up.leftUp = true;
    e.OnPointer(from, down);
    e.OnPointer(from, up);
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
    d.Wait(500);
    d.Buttons(S2, 0);
    Desk::Yes("the middle is in the show anyway", d.os.into == 0);
    d.Wait(500);
    d.Buttons(S2, BTN_SOFT);
    Desk::Yes("soon again: where the pointer is, but out of the presenter view", d.os.into == 1);
    d.Buttons(S2, 0);
    d.s.keys[S2].light = Effect::Draw;
    d.Changed();
    d.Wait(5000);
    d.Buttons(S2, BTN_SOFT);
    Desk::Yes("so does the pen", d.os.into == 2);
  }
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
    d.s.keys[S1].light = Effect::Magnifier;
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
  {
    Desk d;  // the same where nobody could have seen it move
    d.os.motion = false;
    for (int i = 0; i < 6; ++i) {
      d.Buttons(S1, BTN_SOFT);
      d.Wait(800);
      d.Buttons(S1, 0);
      d.Wait(800);
    }
    d.Yes("a pointer that cannot be seen has not stood still", !d.one.cfg.holdFromMotion);
    d.os.motion = true;
    d.Forget();
    d.Buttons(S1, BTN_SOFT);
    d.Is("... and the hold still works", "e", "spotlight@0");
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
  m.Wait(2000);
  m.Forget();
  m.Motion(Source::Spotlight2, 50);
  m.Buttons(S2, BTN_HARD);
  m.Motion(Source::Spotlight2, 40);
  m.Buttons(S2, 0);
  m.Motion(Source::Spotlight2, 20);
  m.Wait(5000);
  m.Is("hard press, let go while still moving: that effect stays", "e", "spotlight@20 laser@490");
  m.Press(S2, BTN_TAP);
  m.Wait(2000);
  m.Forget();
  m.Motion(Source::Spotlight2, 20);
  m.Wait(2000);
  m.Is("a short hold leaves nothing", "e", "spotlight@20 none@470");
  m.Motion(Source::Spotlight2, 50);
  m.Key(Source::Other, VK_ESCAPE);
  m.Wait(2000);
  m.Is("ended just after letting go: it does not come back", "e", "spotlight@20 none@490");
  m.Motion(Source::Spotlight2, 40);
  m.Press(S2, BTN_TAP);
  m.Wait(2000);
  m.Is("a slow tap that moved the pointer is no hold", "ek", "spotlight@20 none@390 click@390");

  m.s.keys[S2].second = Effect::None;
  m.Changed();
  m.Buttons(S2, BTN_HARD);  // at once, without a light press before it
  m.Motion(Source::Spotlight2, 50);
  m.Wait(600);  // the hand stands still, the button is still held
  m.Buttons(S2, 0);
  m.Wait(5000);
  m.Is("a hard press that is to show nothing leaves nothing", "e", "");

  Desk n;  // the light press reported by the remote
  n.s.freeze = true;
  n.Changed();
  auto hard = [&](int lightly) {  // and how long it is still held lightly after that
    n.Buttons(S2, BTN_SOFT);
    n.Wait(400);
    n.Buttons(S2, BTN_SOFT | BTN_HARD);
    n.Wait(400);
    n.Buttons(S2, BTN_SOFT);
    n.Wait(lightly);
    n.Buttons(S2, 0);
    n.Wait(5000);
  };
  hard(100);
  n.Is("hard press, let go through the light one: that effect stays", "e", "spotlight@0 laser@400");
  hard(500);
  n.Is("... but the light one, if it was held on lightly", "e", "spotlight@0 laser@400 spotlight@980");
}

void Areas() {
  printf("the spotlight as an area that is drawn\n");
  Desk d;
  d.s.spotDraw = true;
  d.s.keys[S2].light = Effect::Laser;
  d.Changed();
  d.Yes("without a button for it taps stay with the remote", !d.two.cfg.divertTap);
  d.s.keys[S2].second = Effect::Spotlight;
  d.Changed();
  d.Yes("... else they end it", d.two.cfg.divertTap);
  const auto draw = [&](int reports) {  // pressed hard, drawn and let go through the light press
    d.Buttons(S2, BTN_SOFT);
    d.Wait(400);
    d.Buttons(S2, BTN_SOFT | BTN_HARD);
    d.Motion(Source::Spotlight2, reports);
    d.Buttons(S2, BTN_SOFT);
    d.Wait(60);
    d.Buttons(S2, 0);
    d.Wait(5000);
  };
  draw(41);
  d.Is("it is drawn and stays", "ae", "laser@0 drag@400 spotlight@400 stay@800");
  d.Press(S2, BTN_TAP);
  d.Is("a tap ends it and does nothing else", "aek", "none@0");
  d.Wait(2000), d.Forget();
  draw(41), d.Forget();
  draw(41);
  d.Is("the next one begins anew", "ae", "laser@0 drag@400 spotlight@400 stay@800");
  d.Press(S2, BTN_NEXT);
  d.Is("turning the slide ends it", "ek", "right@0 none@0");
  d.Wait(2000), d.Forget();
  draw(3);
  d.Is("only pressed: nothing stays", "ae", "laser@0 drag@400 spotlight@400 stay@420 none@480");
  draw(41), d.Forget();
  d.Key(Source::Other, VK_ESCAPE);
  d.Is("Esc ends it", "ek", "none@0");
  draw(41), d.Forget();
  d.s.spotDraw = false;
  d.e.PrefsChanged();
  d.Is("and so does switching this off", "e", "none@0");
  d.s.spotDraw = true;
  d.Changed();
  d.e.Latch(Effect::Spotlight);
  d.Is("switched on in Settings it follows the pointer", "ae", "usual@0 spotlight@0");
  d.Key(Source::Other, VK_ESCAPE);
  d.Forget();
  d.Buttons(S2, BTN_SOFT);
  d.Wait(500);
  d.Buttons(S2, 0);
  d.Wait(5000);
  d.Is("the other effects do not stay", "ae", "laser@0 none@500");

  // On both presses: the light one points, the hard one draws.
  d.s.keys[S2].light = Effect::Spotlight;
  d.Changed();
  draw(41);
  d.Is("the light press points, the hard one draws", "ae", "spotlight@0 drag@400 stay@800");
  d.Buttons(S2, BTN_SOFT);
  d.Wait(500);
  d.Buttons(S2, 0);
  d.Wait(5000);
  d.Is("pointing again ends the area", "ae", "usual@0 none@500");
  d.Buttons(S2, BTN_SOFT | BTN_HARD);
  d.Motion(Source::Spotlight2, 41);
  d.Buttons(S2, BTN_SOFT);
  d.Wait(1000);
  d.Buttons(S2, 0);
  d.Wait(5000);
  d.Is("held on lightly after drawing: it points", "ae", "drag@0 spotlight@0 stay@400 usual@580 none@1400");
  d.s.freeze = true;
  d.Changed();
  d.Buttons(S2, BTN_SOFT);
  d.Wait(500);
  d.Buttons(S2, 0);
  d.Wait(5000);
  d.Is("one that only points stays in its usual shape", "ae", "spotlight@0");

  Desk m;  // the light press seen as motion
  m.two.fromMotion = true;
  m.s.spotDraw = true;
  m.Changed();
  m.Motion(Source::Spotlight2, 50);
  m.Wait(2000);
  m.Is("a hold seen as motion", "ae", "drag@20 spotlight@20 stay@770");
  m.Motion(Source::Spotlight2, 20);
  m.Press(S2, BTN_TAP);
  m.Wait(2000);
  m.Yes("a slow tap ends it", !m.e.Stays());
  m.Forget();
  m.Motion(Source::Spotlight2, 50);
  m.Key(Source::Other, VK_ESCAPE);
  m.Wait(2000);
  m.Is("ended just after letting go: it does not come back", "e", "spotlight@20 none@490");
}

void Boxed() {
  printf("the pointer stays on the show\n");
  Desk d;
  d.Buttons(S2, BTN_SOFT);
  d.Motion(Source::Spotlight2, 20);
  d.Buttons(S2, BTN_SOFT | BTN_HARD);
  d.Wait(200);
  d.Buttons(S2, 0);
  d.Is("while the button is held", "b", "kept@0 free@390");
  d.Buttons(S2, BTN_SOFT);
  d.Event(S2, PE_DISCONNECTED);
  d.Is("not after the remote has gone", "b", "kept@0 free@0");
  d.e.Latch(Effect::Laser);
  d.Is("nor for an effect that the mouse moves", "b", "");
  d.e.Latch(Effect::Laser), d.Forget();
  d.Buttons(S2, BTN_SOFT);
  d.e.Shutdown();
  d.Is("nor when we are gone", "b", "kept@0 free@0");
  d.Buttons(S2, 0);
  d.s.boxIn = false;
  d.Changed();
  d.Buttons(S2, BTN_SOFT);
  d.Motion(Source::Spotlight2, 20);
  d.Is("switched off", "b", "");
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
    d.Yes("own keys are taken over", d.two.cfg.divertKeys == std::set<uint16_t>{hidpp::CID_BACK, hidpp::CID_NEXT, hidpp::CID_BACK_HOLD, hidpp::CID_LASER_SHORT});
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

void Clock() {
  printf("time of day on the presenter's screen\n");
  Desk d;
  d.s.ownScreen = 2;
  d.s.clockX = 40;
  d.s.clockY = 70;
  d.e.PrefsChanged();
  d.Is("switched on", "c", "p10:00");
  d.Same("where it was dragged to", d.os.clockAt, "40,70");
  d.Wait(120000);
  d.Is("it goes on", "c", "p10:01 p10:02");
  d.os.HideClock();
  d.Forget();
  d.e.RefreshClock();
  d.Is("another screen: shown again at once", "c", "p10:02");
  d.s.ownScreen = 0;
  d.e.PrefsChanged();
  d.Is("switched off", "c", "-");
  d.Yes("... for good", !d.os.timers.count(TIMER_SCREEN));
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

  Desk n;
  n.s.alarmAt = 10 * 60 + 3;
  n.Changed();
  n.Wait(7 * 60000);
  n.s.alarmAt = 10 * 60 + 5;
  n.Changed();
  n.Wait(60 * 60000);
  n.Is("set at 10:07 for 10:05: not today", "vt", "");
  n.Wait(23 * 60 * 60000.);
  n.Is("... but tomorrow", "vt", "It is 10:05/The alarm you set in Freelight. two:urgent4 one:urgent4");
}

void VibrationOff() {
  printf("vibration switched off\n");
  Desk d;
  auto on = [&] { return d.two.cfg.hapticEnabled && d.one.cfg.hapticEnabled; };
  auto off = [&] { return !d.two.cfg.hapticEnabled && !d.one.cfg.hapticEnabled; };
  d.s.haptics = HapticMode::Off;
  d.Changed();
  d.Yes("off in both remotes", off());
  d.s.timerOn = true;
  d.Changed();
  d.Yes("the talk timer needs it, even before it starts", on());
  d.Buttons(S2, BTN_HARD);
  d.Buttons(S2, 0);
  d.Is("... presses still do not vibrate", "v", "");
  d.s.timerOn = false;
  d.Changed();
  d.Yes("off again", off());
  d.e.ToggleTimer();
  d.Wait(10000);
  d.Yes("on while a timer started by hand is running", on());
  d.e.ToggleTimer();
  d.Yes("... and not after that", off());
  d.e.ToggleBreath();
  d.Wait(2000);
  d.Yes("on for the breathing exercise", on());
  d.e.ToggleBreath();
  d.Yes("... and not after that either", off());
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
  level(26);
  level(9);
  d.Forget();
  d.Buttons(S2, BTN_HARD);
  d.Buttons(S2, 0);
  d.Is("a firm press without a light one before it counts, too", "v", "two:pulses3 two:tick0");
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
  d.Wait(5000 - 45);
  d.Is("the action button starts it", "v", "two:tick4");
  d.Wait(100);
  d.Is("breathe in after 5 s", "v", "two:pulses1 one:pulses1");
  d.Wait(4500);
  d.Is("... for a while", "v", "");
  d.Wait(200);
  d.Is("a little more", "v", "two:pulses1 one:pulses1");
  d.Wait(2400);
  d.Is("breathe out", "v", "two:pulses2 one:pulses2");
  d.one.connected = false;
  d.Wait(61500);
  d.Is("four rounds and a tick at the end", "v",
       "two:pulses1 two:pulses1 two:pulses2 two:pulses1 two:pulses1 two:pulses2 two:pulses1 two:pulses1 two:pulses2 two:tick4");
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
  d.e.ToggleBreath();
  d.s.haptics = HapticMode::EveryPress;
  d.Changed();
  d.Buttons(S2, BTN_HARD);
  d.Is("pressing hard at once stops it, with one tick", "v", "two:quiet one:quiet two:tick0");
  d.Yes("... at once, too", d.e.BreathMs() < 0);
  d.Buttons(S2, 0);
  d.s.haptics = HapticMode::HardPress;
  d.e.ToggleBreath();
  d.s.hapticStrength = 90;
  d.Changed();
  d.Wait(1000);
  d.Is("a new strength is not shown in between", "v", "");
  d.e.ToggleBreath();

  Desk n;
  n.s.alarmAt = 10 * 60 + 1;
  n.s.talkMinutes = 5;
  n.s.remind1 = 3;
  n.Changed();
  n.Wait(59000);
  n.e.ToggleBreath();
  n.Wait(20000);
  n.Is("the alarm ends it", "v", "two:quiet one:quiet two:urgent4 one:urgent4");
  n.Yes("... for good", n.e.BreathMs() < 0);
  n.e.ToggleTimer();
  n.Wait(119000);
  n.e.ToggleBreath();
  n.Forget();
  n.Wait(20000);
  n.Is("and so does a reminder", "v", "two:quiet one:quiet two:pulses2 one:pulses2");
  n.Yes("... for good, too", n.e.BreathMs() < 0);
}

// Esc is taken from the show on some desktops, so only while there is something to end; and where nobody
// hears it, no message may promise anything.
void WhatEscEnds() {
  printf("when Esc is needed\n");
  Desk d;
  d.os.esc = false;
  d.e.Latch(Effect::Laser);
  d.Is("without Esc", "et", "Laser dot laser@0");
  d.Yes("switched on: it stays", d.e.Stays());
  d.e.OnKey(Source::Other, VK_ESCAPE, true);
  d.Yes("ended", !d.e.Stays());
  d.Buttons(S2, BTN_SOFT);
  d.Yes("held: the button ends it", !d.e.Stays());
  d.Buttons(S2, 0);
  d.e.Prefs().freeze = true;
  d.e.ApplySettings();
  d.Buttons(S2, BTN_SOFT);
  d.Wait(500);
  d.Buttons(S2, 0);
  d.Yes("left on after letting go: it stays", d.e.Stays());
  d.e.AllReleased();
  d.Yes("the PC falls asleep", !d.e.Stays());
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

void SwitchedOn() {
  printf("effects switched on in Settings\n");
  Desk d;
  d.e.Latch(Effect::Laser);
  d.Wait(60000);
  d.Is("they stay", "e", "laser@0");
  d.Key(Source::Other, VK_ESCAPE);
  d.Is("Esc on any keyboard ends them", "e", "none@0");
  d.e.Latch(Effect::Laser);
  d.e.Latch(Effect::Laser);
  d.Is("the same button in Settings, too", "e", "laser@0 none@0");
  d.e.Latch(Effect::Magnifier);
  d.Buttons(S2, BTN_SOFT);
  d.Wait(100);
  d.Buttons(S2, 0);
  d.Is("the highlight button takes over", "e", "magnifier@0 spotlight@0 none@100");
  d.e.Latch(Effect::Magnifier);
  d.Buttons(S2, BTN_HARD);
  d.Wait(100);
  d.Buttons(S2, 0);
  d.Is("... also when pressed hard", "e", "magnifier@0 laser@0 none@100");
}

// With factory settings the remotes send back, next and the click of a tap by themselves, as any
// keyboard and mouse does. They count all the same.
void ByItself() {
  printf("buttons left to the remote\n");
  Desk d;
  d.Yes("only holding back and the action button are taken over",
        d.two.cfg.divertKeys == std::set<uint16_t>{hidpp::CID_BACK_HOLD, hidpp::CID_LASER_SHORT} && !d.two.cfg.divertTap);
  d.Yes("... which the Spotlight 1 does not have", d.one.cfg.divertKeys == std::set<uint16_t>{hidpp::CID_BACK_HOLD});
  d.s.timerOn = true;
  d.os.running = true;
  d.Changed();
  d.Key(Source::Spotlight2, VK_LEFT);
  d.Yes("back does not start the timer", !d.e.TimerRunning());
  d.Key(Source::Spotlight2, VK_RIGHT);
  d.Is("the first Next does", "ckv", "p30:00 two:tick4 one:tick4");
  auto press = [&](const char* what, Source from, uint16_t vk, LPARAM lit) {
    const Model m = from == Source::Spotlight1 ? S1 : S2;
    d.Wait(1000);
    d.e.ToggleBreath();
    d.Wait(100);
    if (vk) d.Key(from, vk);
    else d.Click(from);
    const bool good = d.e.BreathMs() < 0 && d.e.RemoteButtons(m) == lit;
    d.Wait(300);
    d.Yes(what, good && !d.e.RemoteButtons(m));
  };
  press("Next stops the breathing exercise and lights up", Source::Spotlight2, VK_RIGHT, BTN_NEXT);
  press("back, too", Source::Spotlight2, VK_LEFT, BTN_BACK);
  press("a click, too", Source::Spotlight2, 0, BTN_TAP);
  press("the Spotlight 1: next", Source::Spotlight1, VK_NEXT, BTN_NEXT);
  press("... back", Source::Spotlight1, VK_PRIOR, BTN_BACK);
  press("... click", Source::Spotlight1, 0, BTN_TAP);
  auto low = [&] {
    d.two.battery = 90;
    d.Event(S2, PE_BATTERY, 90);
    d.two.battery = 10;
    d.Event(S2, PE_BATTERY, 10);
    d.Forget();
  };
  low();
  d.Key(Source::Spotlight1, VK_RIGHT);
  d.Is("battery low: not felt in the other remote", "v", "");
  d.Key(Source::Spotlight2, VK_RIGHT);
  d.Key(Source::Spotlight2, VK_RIGHT);
  d.Is("... but in this one, once", "v", "two:pulses3");
  low();
  d.Click(Source::Spotlight2);
  d.Is("... also with a click", "v", "two:pulses3");
}

// Behind a receiver that carries other devices, too, a key may come from an ordinary keyboard.
void Receiver() {
  printf("a receiver with other devices\n");
  Desk d;
  d.two.shared = true;
  d.s.timerOn = d.s.freeze = d.s.centerOnSlide = true;
  d.Changed();
  auto freeze = [&] {
    d.Buttons(S2, BTN_SOFT);
    d.Wait(400);
    d.Buttons(S2, 0);
    d.Wait(5000);
    if (d.e.BreathMs() < 0) d.e.ToggleBreath();
    d.Forget();
  };
  freeze();
  d.Key(Source::SharedReceiver, VK_RIGHT);
  d.Click(Source::SharedReceiver);
  d.Is("a key and a click mean nothing", "epv", "");
  d.Yes("... not to breathing, timer and live test either",
        d.e.BreathMs() >= 0 && !d.e.TimerRunning() && !d.e.RemoteButtons(S2));
  d.os.running = true;
  d.Key(Source::SharedReceiver, VK_LEFT);
  d.Yes("in a presentation: back does nothing", d.e.BreathMs() >= 0 && !d.e.TimerRunning());
  d.Key(Source::SharedReceiver, VK_RIGHT);
  d.Yes("... Next starts the timer, whoever sent it", d.e.BreathMs() < 0 && d.e.TimerRunning());
  d.Is("... and nothing else", "ep", "");
  d.os.show = true;
  d.Key(Source::SharedReceiver, VK_RIGHT);
  d.Is("in a slide show it has turned the slide", "ep", "none@0 visible centre");
  d.os.show = d.os.running = false;
  d.two.shared = false;
  freeze();
  d.Key(Source::SharedReceiver, VK_RIGHT);
  d.Is("a receiver of its own: that was the remote", "e", "none@0");
  d.Yes("... for the rest, too", d.e.BreathMs() < 0 && d.e.RemoteButtons(S2) == BTN_NEXT);
  d.Wait(1000);
  d.e.ToggleBreath();
  d.Click(Source::SharedReceiver);
  d.Yes("... and with a click", d.e.BreathMs() < 0 && d.e.RemoteButtons(S2) == BTN_TAP);

  d.two.connected = false;
  d.Wait(20000);
  d.e.ToggleBreath();
  d.Forget();
  d.Motion(Source::SharedReceiver, 1);
  d.Is("not connected: the remote is looked for", "r", "two:rescan");
  d.Wait(14900);
  d.Motion(Source::SharedReceiver, 1);
  d.Is("a mouse that moves on: not again for 15 s", "r", "");
  d.Wait(200);
  d.Motion(Source::SharedReceiver, 1);
  d.Is("... then it is", "r", "two:rescan");
  d.Wait(1900);
  d.Key(Source::SharedReceiver, VK_RIGHT);
  d.Is("a key: not within 2 s", "r", "");
  d.Wait(200);
  d.Key(Source::SharedReceiver, VK_RIGHT);
  d.Is("... after that it is", "r", "two:rescan");
  d.Yes("whose key it was is not known then", d.e.BreathMs() >= 0);
  d.two.paused = true;
  d.Wait(20000);
  d.Key(Source::Spotlight2, VK_RIGHT);
  d.Motion(Source::SharedReceiver, 1);
  d.Is("not while the remote is let go of", "r", "");
}

void Status() {
  printf("status\n");
  Desk d;
  auto is = [&](const char* what, const std::string& want) {
    d.Same(what, std::to_string(d.e.StatusLevel()) + " " + Narrow(d.e.StatusLine()), want);
  };
  d.one.connected = false;
  d.Event(S1, PE_DISCONNECTED);
  d.Is("a remote is gone: tray and settings window hear of it", "u", "status");
  is("over Bluetooth", "1 Spotlight 2 · Bluetooth · battery 85%");
  d.two.transport = 1;
  d.two.charging = true;
  is("over the receiver, charging", "1 Spotlight 2 · USB receiver · battery 85%, charging");
  d.two.charging = false;
  d.e.SetOtherApp(L"Logi Options+");
  is("another program is in the way", "2 Spotlight 2 · USB receiver · battery 85% · Logi Options+ is running");
  d.e.SetOtherApp(nullptr);
  d.Event(S2, PE_BATTERY, 85);
  d.Is("the battery level", "u", "status");
  d.two.connected = false;
  d.Event(S2, PE_DISCONNECTED);
  d.Is("the other one is gone, too", "u", "status");
  is("no remote", "0 Looking for your Spotlight… press a button on it");
  d.two.paused = true;
  is("let go of, as during sleep", "0 Paused");
  d.two.paused = false;
  d.two.connected = d.one.connected = true;
  d.Event(S2, PE_CONNECTED, 2);
  d.Is("back again", "u", "status");
  d.e.PrefsChanged();
  d.Is("the settings have changed", "u", "status");
  d.e.ToggleTimer();
  d.Wait(1000);
  d.Forget();
  d.Wait(1000);
  d.Is("a running timer: the settings window follows it", "lu", "live live");
  d.Wait(59000);
  d.Is("... the tray only every minute", "u", "status");
  d.e.ToggleTimer();
  d.e.ToggleBreath();
  d.Forget();
  d.Wait(99);
  d.Is("the breathing exercise is drawn 30 times a second", "l", "live live live");
  d.e.ToggleBreath();

  d.Forget();
  d.Buttons(S2, BTN_SOFT);
  d.Is("live test: held", "l", "live");
  d.Buttons(S2, 0);
  d.Is("let go", "l", "live");
  d.Key(Source::Spotlight2, VK_RIGHT);
  d.Is("a key of the remote", "l", "live");
  d.Wait(1000);
  d.Is("... goes out again", "l", "live");
  d.two.fromMotion = true;
  d.Motion(Source::Spotlight2, 3);
  d.Is("a hold seen as motion", "l", "live");
  d.Wait(1000);
  d.Yes("... goes out, too", !d.Take("l").empty() && !d.e.RemoteButtons(S2));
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
    d.Buttons(S2, 0);
    d.e.Latch(Effect::Magnifier);
    d.Wait(5000);
    std::string missed;
    auto looks = [&](const std::string& what) {
      d.Wait(10000);
      if (d.Take("d") != "lens@305 lens@1005 lens@2505") missed += what + " ";
    };
    d.Forget();
    const uint16_t keys[] = {VK_LEFT, VK_RIGHT, VK_PRIOR, VK_NEXT, VK_SPACE, VK_HOME, VK_END,
                             VK_F5, VK_RETURN, VK_UP, VK_DOWN, 'B', 'W'};
    for (uint16_t vk : keys) {
      d.Key(Source::Other, vk);
      looks(std::to_string(vk));
    }
    d.Click(Source::Other);
    looks("click");
    d.os.MouseWheel(1);
    d.Echoes();
    looks("wheel");
    d.Same("... and after everything else that changes the screen", missed, "");
    d.Key(Source::Other, 'X');
    d.Wait(10000);
    d.Is("not after any other key", "d", "");
  }
  {
    Desk d;
    d.os.ink = true;
    d.Key(Source::Other, VK_RETURN);
    d.Is("Enter leaves the drawing alone", "d", "");
    d.os.front = true;
    d.Key(Source::Other, VK_RETURN);
    d.Is("... except in a slide show", "d", "wiped");
    d.os.ink = true;
    d.s.clearInkOnSlide = false;
    d.Changed();
    d.Key(Source::Other, VK_RIGHT);
    d.Key(Source::Other, VK_RETURN);
    d.Click(Source::Other);
    d.Is("it may also stay on the next slide", "d", "");
    d.Key(Source::Other, VK_ESCAPE);
    d.Is("... until Esc", "d", "wiped");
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
  d.Yes("... these settings", d.os.saved.pointerSpeed == 9 && d.os.saved.haptics == HapticMode::EveryPress);
  d.s.clockX = 33;
  d.e.SaveSoon();
  d.Wait(1000);
  d.Is("the clock was dragged: that is saved, too", "s", "saved@400");
  d.Yes("... where it is", d.os.saved.clockX == 33);
  d.s.dimPercent = 50;
  d.Changed();
  d.Yes("the effects get their new look", d.os.look.dimPercent == 50);
  d.Buttons(S2, BTN_SOFT);
  d.Buttons(S2, 0);
  d.Is("vibration with every press", "v", "two:tick4");
  d.s.hapticStrength = 90;
  d.Changed();
  d.Wait(1000);
  d.Is("a new strength is felt, only in the remote that has it", "v", "one:pulses1");
  d.Yes("... the Spotlight 2 has its own, at first the strongest",
        d.one.cfg.hapticLevel == 90 && d.two.cfg.hapticLevel == 100);
  d.s.hapticStep = 0;
  d.Changed();
  d.Wait(1000);
  d.Is("its steps are felt there, as a click of a hard press", "v", "two:tick0");
  const int low = d.two.cfg.hapticLevel;
  d.s.hapticStep = 1;
  d.Changed();
  d.Yes("... each is stronger than the last", low > 0 && low < d.two.cfg.hapticLevel && d.two.cfg.hapticLevel < 100 &&
                                                  d.one.cfg.hapticLevel == 90);
  d.Wait(1000);
  d.Forget();

  d.s.model = S1;
  d.s.keys[S2].act[G_BACK] = KeyAction::BlackScreen;
  d.Changed();
  d.Press(S1, BTN_DOUBLETAP);
  d.e.ToggleTimer();
  d.Wait(1000);
  d.Forget();
  d.e.ResetToDefaults();
  d.Wait(1000);
  d.Is("factory settings are saved", "s", "saved@400");
  d.Yes("... but the same page", d.s.pointerSpeed == 4 && d.s.pane == 3 && d.s.welcomed && d.s.model == S1);
  d.Yes("... that, too", d.os.saved.pointerSpeed == 4 && d.os.saved.pane == 3 && d.os.saved.model == S1);
  d.Yes("the remotes have them", d.two.cfg.divertKeys == std::set<uint16_t>{hidpp::CID_BACK_HOLD, hidpp::CID_LASER_SHORT} &&
                                     d.two.cfg.pointerSpeed == 4 && d.one.cfg.hapticLevel == 60 && d.two.cfg.hapticLevel == 100);
  d.Yes("the timer has stopped", !d.e.TimerRunning());
  d.Forget();
  d.Buttons(S1, BTN_SOFT);
  d.Is("and holding shows the usual effect", "e", "spotlight@0");
}

FILE* OpenHere(const wchar_t* name, const char* mode) {
#ifdef _WIN32
  return _wfopen(name, Widen(mode).c_str());
#else
  return fopen(Narrow(name).c_str(), mode);
#endif
}
std::string Bytes(const wchar_t* name) {
  std::string all;
  if (FILE* f = OpenHere(name, "rb")) {
    for (int c; (c = fgetc(f)) != EOF;) all += char(c);
    fclose(f);
  }
  return all;
}
void Write(const wchar_t* name, const std::string& all) {
  if (FILE* f = OpenHere(name, "wb")) fwrite(all.data(), 1, all.size(), f), fclose(f);
}

// A file for another computer. In the folder where the test runs.
void SettingsFile() {
  printf("settings as a file\n");
  const wchar_t* const name = L"Einstellungen für Köln.ini";
  Desk d;
  Settings s;
  s.keys[S2].act[G_NEXT] = KeyAction::Custom;
  s.keys[S2].chord[G_NEXT] = CHORD_CTRL | CHORD_SHIFT | VK_F5;
  s.keys[S2].second = Effect::Draw;
  s.keys[S1].act[G_TAP2] = KeyAction::BlackScreen;
  s.laserColor = 0x12AB9F;
  s.talkMinutes = 47;
  s.clockX = -120;
  s.freeze = true;
  s.paused = true;
  s.alarmAt = 600;
  Write(name, "something longer than the settings, which must be gone" + std::string(9000, 'x'));
  d.Yes("it is written", s.Export(name));
  const std::string all = Bytes(name);
  d.Yes("... in place of what was there", all.find("xxx") == std::string::npos);
  auto taken = [&](const Settings& r) {
    return r.keys[S2].act[G_NEXT] == KeyAction::Custom && r.keys[S2].chord[G_NEXT] == (CHORD_CTRL | CHORD_SHIFT | VK_F5) &&
           r.keys[S2].second == Effect::Draw && r.keys[S1].act[G_TAP2] == KeyAction::BlackScreen && r.laserColor == 0x12AB9F &&
           r.talkMinutes == 47 && r.clockX == -120 && r.freeze;
  };
  Settings there;
  there.alarmAt = 800;
  there.welcomed = true;
  there.pane = 4;
  there.model = S1;
  const Settings before = there;
  d.Yes("... and read", there.Import(name) && taken(there));
  d.Yes("what only matters there stays", !there.paused && there.alarmAt == 800 && there.welcomed && there.pane == 4 && there.model == S1);

  // As the other systems and some editors write it.
  std::string lf, crlf;
  for (const char c : all)
    if (c != '\r') lf += c, crlf += c == '\n' ? "\r\n" : std::string(1, c);
  for (const std::string& text : {lf, crlf, "\xEF\xBB\xBF" + lf, "\xEF\xBB\xBF" + crlf}) {
    Write(name, text);
    Settings r;
    d.Yes("the line ends and marks of other systems", r.Import(name) && taken(r));
  }
  // From a newer version: what is not known here is left out, and no value is out of bounds.
  std::string newer = lf;
  newer.replace(newer.find("Next=custom"), 11, "Next=teleport");
  newer.replace(newer.find("Minutes=47"), 10, "Minutes=99999\nNew=1");
  Write(name, newer);
  Settings r;
  d.Yes("one of a newer version", r.Import(name) && r.keys[S2].act[G_NEXT] == KeyAction::Default && r.talkMinutes == 120 && r.freeze);

  r = before;
  for (const std::string& text : {std::string(), std::string("[Look]\nSize=3\n"), std::string(3000, '\0'), std::string(2 << 20, 'a') + "\n" + lf}) {
    Write(name, text);
    d.Yes("no settings file: nothing changes", !r.Import(name) && r.talkMinutes == before.talkMinutes && !r.freeze && r.alarmAt == 800);
  }
#ifdef _WIN32
  _wremove(name);
#else
  remove(Narrow(name).c_str());
#endif
  d.Yes("no file", !r.Import(name) && !s.Export(L"no such folder/x.ini"));

  d.Press(S1, BTN_DOUBLETAP);
  d.Wait(1000);
  d.Forget();
  d.e.Replace(there);
  d.Wait(1000);
  d.Is("what was loaded is saved", "s", "saved@400");
  d.Yes("... all of it", taken(d.os.saved));
  d.Buttons(S1, BTN_SOFT);
  d.Is("and holding shows the effect of the file", "e", "spotlight@0");
}

// A desktop where we may not type and click (yet): then those buttons have to stay with the remote.
void NotAllowed() {
  printf("not allowed to type and click\n");
  const auto keys = [](const RemoteLink::Config& c) { return c.divertKeys.size() + c.moveKeys.size(); };
  Desk d;
  d.os.send = false;
  d.e.ApplySettings();
  d.Yes("factory settings: back held and the tap stay with the remote",
        !keys(d.two.cfg) && !keys(d.one.cfg) && !d.one.cfg.divertTap);
  d.Yes("... but not the highlight button", d.two.cfg.divertHard && d.two.cfg.divertSoft && d.one.cfg.divertSoft);
  d.Yes("... nor what needs no key: the breathing exercise", d.two.cfg.divertAction);
  KeyPrefs& k = d.s.keys[S2];
  k.act[G_BACK2] = KeyAction::HoldLaser;  // a single press would have to be typed by us
  k.act[G_NEXT] = KeyAction::Breathe;
  k.act[G_NEXT2] = KeyAction::Nothing;
  k.act[G_NEXT_HOLD] = KeyAction::MoveScroll;
  k.act[G_ACTION] = KeyAction::Custom;
  k.chord[G_ACTION] = 'X';
  d.s.freeze = true;
  d.Changed();
  d.Yes("a button goes as a whole or not at all", d.two.cfg.divertKeys == std::set<uint16_t>{hidpp::CID_NEXT});
  d.Yes("no motion, no tap", d.two.cfg.moveKeys.empty() && !d.two.cfg.divertTap);
  k.act[G_TAP] = KeyAction::RestartTimer;
  d.Changed();
  d.Yes("a tap that needs no click is ours", d.two.cfg.divertTap && !d.one.cfg.divertTap);
  d.os.send = true;
  d.e.ApplySettings();
  d.Yes("allowed: all of them", d.two.cfg.divertKeys.size() == 5 && d.two.cfg.moveKeys.size() == 1 && d.one.cfg.divertTap);
}

// A desktop on which some effects are not built yet.
void NotBuilt() {
  printf("effects that cannot be shown\n");
  Desk d;
  d.os.missing = {Effect::Magnifier, Effect::Laser, Effect::Draw};
  d.e.ApplySettings();
  d.Yes("a tap that would choose one stays with the remote", !d.one.cfg.divertTap);
  d.Press(S1, BTN_DOUBLETAP);
  d.Buttons(S1, BTN_SOFT);
  d.Is("... and holding still shows the light", "e", "spotlight@45");
  d.Buttons(S1, 0);
  d.Wait(5000);
  d.Forget();

  d.s.freeze = true;
  d.Changed();
  d.Buttons(S2, BTN_HARD);
  d.Wait(500);
  d.Buttons(S2, 0);
  d.Wait(1000);
  d.Is("a hard press for one: nothing, not even the pointer jumps", "ep", "speed4 usual");
  d.Press(S2, BTN_TAP);
  d.Is("... and nothing stays that would swallow the next tap", "k", "click@0");

  d.os.missing.erase(Effect::Laser);
  KeyPrefs& k = d.s.keys[S2];
  k.act[G_ACTION2] = KeyAction::NextEffect;
  d.Changed();
  d.Press(S2, BTN_ACTION);
  d.Yes("the next effect is one that can be shown", k.light == Effect::Laser);
  d.Press(S2, BTN_ACTION);
  d.Yes("... and round again", k.light == Effect::Spotlight);
}

// The action button pressed once. The remote itself sends nothing for that, so it is always ours.
void ActionOnce() {
  printf("the action button, once\n");
  Desk d;
  d.Press(S2, BTN_ACTION_SHORT);
  d.Is("no show: it starts one", "k", "F5@0");
  d.os.show = d.os.running = true;
  d.Press(S2, BTN_ACTION_SHORT);
  d.Is("a show: it ends", "k", "esc@0");
  d.os.running = false;
  d.Press(S2, BTN_ACTION_SHORT);
  d.Is("... also behind the presenter view", "k", "esc@0");
  d.os.show = false, d.os.running = true;
  d.Press(S2, BTN_ACTION_SHORT);
  d.Is("slides in a browser that fills the screen: they end, too", "k", "esc@0");
  d.s.keys[S2].act[G_ACTION] = KeyAction::Nothing;
  d.Changed();
  d.Press(S2, BTN_ACTION_SHORT);
  d.Is("set to nothing: nothing", "k", "");
  d.s.keys[S2].act[G_ACTION] = KeyAction::StartShow;
  d.Changed();
  d.Press(S2, BTN_ACTION_SHORT);
  d.Is("set to start: that, also in a show", "k", "F5@0");
}

// What the settings window is told, so that it can show what a real press does.
void Told() {
  printf("told to the settings window\n");
  const std::string light = "light:Spotlight", hard = "hard:Laser dot";
  {
    Desk d;
    d.Buttons(S2, BTN_SOFT);
    d.Wait(500);
    d.Is("held lightly: once", "w", light);
    d.Buttons(S2, BTN_SOFT | BTN_HARD);
    d.Wait(500);
    d.Buttons(S2, BTN_SOFT);
    d.Wait(100);
    d.Is("pressed hard", "w", hard);
    d.Wait(400);
    d.Is("eased into the light press", "w", light);
    d.Buttons(S2, 0);
    d.Wait(1000);
    d.Is("let go: nothing new", "w", "");
    d.Press(S2, BTN_NEXT);
    d.Press(S2, BTN_ACTION_SHORT);
    d.Is("next and action", "w", "next:0 action:0");
  }
  {
    // A tap that still waits for a second one is told before the hold, which is what stays.
    Desk d;
    d.s.keys[S2].act[G_TAP2] = KeyAction::BlackScreen;
    d.Changed();
    d.Press(S2, BTN_TAP);
    d.Wait(200);
    d.Buttons(S2, BTN_SOFT);
    d.Wait(1500);
    d.Is("a tap, then held", "w", "tap:0 " + light);
    d.Press(S2, BTN_NEXT | BTN_SOFT);
    d.Wait(500);
    d.Is("next in the middle of it is not covered up", "w", "next:0");
  }
  {
    Desk d;
    d.two.fromMotion = true;
    d.s.keys[S2].act[G_TAP2] = KeyAction::BlackScreen;
    d.Changed();
    d.Press(S2, BTN_TAP);
    d.Wait(100);
    d.Motion(Source::Spotlight2, 60);
    d.Is("the same with the hold seen as motion", "w", light + " tap:0 " + light);
    d.Wait(1000);
    d.Buttons(S2, BTN_HARD);
    d.Motion(Source::Spotlight2, 30);
    d.Buttons(S2, 0);
    d.Motion(Source::Spotlight2, 80);
    d.Is("... and eased from a hard press", "w", hard + " " + light);
  }
  {
    // Actions that choose the effect: told is what comes of it, not what the next press would do.
    Desk d;
    d.s.keys[S2].act[G_BACK] = KeyAction::NextEffect;
    d.s.keys[S2].act[G_NEXT] = KeyAction::HoldMagnifier;
    d.Changed();
    auto n = [](KeyAction a) { return std::to_string(int(a)); };
    d.Press(S2, BTN_NEXT);
    d.Wait(1000);
    d.Press(S2, BTN_NEXT);
    d.Wait(1000);
    d.Is("there and back", "wt", "next:" + n(KeyAction::HoldMagnifier) + ">Magnifier Magnifier next:" + n(KeyAction::HoldMagnifier) + ">Spotlight Spotlight");
    d.Press(S2, BTN_BACK);
    d.Is("the next effect", "wt", "back:" + n(KeyAction::NextEffect) + ">Magnifier Magnifier");
  }
  {
    // What the remote does by itself is the usual action, whatever is set.
    Desk d;
    d.s.keys[S2].act[G_NEXT] = KeyAction::BlackScreen;
    d.Changed();
    d.Key(Source::Spotlight2, VK_RIGHT);
    d.Click(Source::Spotlight2);
    d.Is("its own key and click", "w", "next:0 tap:0");
    d.s.paused = true;
    d.Changed();
    d.Click(Source::Spotlight2);
    d.Press(S2, BTN_NEXT);
    d.Is("paused: nothing", "w", "");
  }
}

// The PC falls asleep with everything pressed: no release will arrive.
void Asleep() {
  printf("falling asleep\n");
  Desk d;
  d.s.keys[S2].act[G_NEXT_HOLD] = KeyAction::MovePan;
  d.s.keys[S1].act[G_NEXT_HOLD] = KeyAction::PageForward;
  d.Changed();
  d.Buttons(S2, BTN_NEXT_HOLD);
  d.Move(S2, 40, 0);
  d.Buttons(S2, BTN_NEXT_HOLD | BTN_HARD);
  d.Buttons(S1, BTN_NEXT_HOLD);
  d.Forget();
  d.e.AllReleased();
  d.Is("the effect ends and the mouse button comes up", "ek", "up@0 none@0");
  d.Wait(3600000);
  d.Is("an hour later nothing has happened", "ek", "");
  d.Buttons(S2, BTN_SOFT);
  d.Is("and holding works as ever", "e", "spotlight@0");
}

}  // namespace

int main() {
  g_german = 0;
  Holding();
  Freezing();
  Areas();
  Boxed();
  Presses();
  Keeping();
  ByItself();
  Receiver();
  Timer();
  Clock();
  Alarm();
  VibrationOff();
  Battery();
  Breathing();
  WhatEscEnds();
  Pausing();
  SwitchedOn();
  Pointer();
  Status();
  SettingsSaved();
  SettingsFile();
  NotAllowed();
  NotBuilt();
  ActionOnce();
  Told();
  Asleep();
  printf("%s\n", g_bad ? "FAILED" : "PASSED");
  return g_bad ? 1 : 0;
}
