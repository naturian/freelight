// SPDX-License-Identifier: MIT
// Linux: from the raw reports of a Spotlight 2 to what the desktop is told, through the real reader of /dev/hidraw* (played by
// pipes), the real decoder, and the real QtSession with its engine and timers. The desktop only writes down what it is told, keys
// and clicks are not sent, and the connection to the remote is made up. Time moves when the test says so. The settings
// are in a folder of their own.
#include <QtCore/QCoreApplication>
#include <QtCore/QElapsedTimer>

#include <iterator>

#include "../linux/input_linux.h"
#include "../qt/guard_linux.h"
#include "../qt/notes_qt.h"
#include "../qt/session_qt.h"
#include "../src/demo.h"
#include "recording_desktop.h"

static int g_failures = 0;
#define CHECK(...)                                            \
  do {                                                        \
    const bool ok = (__VA_ARGS__);                            \
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", #__VA_ARGS__); \
    if (!ok) ++g_failures;                                    \
  } while (0)
#include "fake_hidraw.h"
#include "test_reports.h"

namespace {

struct Link : RemoteLink {
  bool connected = true, action = true;
  Config cfg;
  void Configure(const Config& c) override { cfg = c; }
  void PlayHaptic(uint8_t) override {}
  void PlayAlarm(int, bool) override {}
  void StopAlarm() override {}
  void Rescan() override {}
  void Reconfigure() override {}
  void Activity() override {}
  bool Connected() const override { return connected; }
  bool Paused() const override { return false; }
  int Transport() const override { return 1; }
  int Battery() const override { return 80; }
  bool Charging() const override { return false; }
  std::wstring DeviceName() const override { return L"Spotlight 2"; }
  bool LightFromMotion() const override { return true; }
  bool ReceiverShared() const override { return false; }
  bool HasActionButton() const override { return action; }
  bool HasPointerSpeed() const override { return true; }
  bool HasPressure() const override { return true; }
};

struct Links {
  Recorder desk;
  Link two, one;
  Files files;
};
struct Desk : Links, QtSession {
  Desk() : QtSession(two, one), input_(files.dev, files.sys) {}
  using QtSession::AfterEvents;
  using QtSession::Begin;
  using QtSession::End;
  using QtSession::engine_;
  using QtSession::FallAsleep;
  using QtSession::LookAtSettings;
  using QtSession::notice_;
  using QtSession::Notes;
  using QtSession::RunTimers;
  using QtSession::SetActive;
  std::string& log = desk.log;
  double now = 1000;
  bool send = true, echo = true;
  int keys = 0;  // key events of the remote
  double Now() const override { return now; }
  bool SeesMotion(Model) override { return true; }
  void StatusChanged() override {}
  void LiveChanged() override {}
  std::string pressed;  // what the settings window would show
  void Pressed(const demo::What& w) override { pressed += " " + std::to_string(w.press) + ":" + EffectKey(w.effect); }
  void DesktopGone(const char*) override {}

  // Never to the system. What was sent comes back a moment later.
  bool Ready() const override { return send; }
  void Press(uint16_t chord, ShowApp front) override {
    log += " key" + std::to_string(chord) + (front == ShowApp::Other ? "" : "for" + std::to_string(int(front)));
    if (desk.escTaken && chord == VK_ESCAPE) log += "LOST";
    for (const bool down : {true, false}) Back([this, chord, down] { CameBack(uint16_t(chord & 0xFF), down); });
  }
  void Click() override { Mouse("click", true, true); }
  void Button(bool down) override { Mouse(down ? "down" : "up", down, !down); }
  void Move(int, int) override { log += " move"; }
  void Wheel(int) override {
    log += " wheel";
    PointerReport r;
    r.wheel = true;
    Back([this, r] { CameBack(r); });
  }
  void Mouse(const char* what, bool down, bool up) {
    log += std::string(" ") + what;
    PointerReport d, u;
    d.leftDown = u.leftUp = true;
    if (down) Back([this, d] { CameBack(d); });
    if (up) Back([this, u] { CameBack(u); });
  }
  void Back(std::function<void()> f) {
    if (echo) QMetaObject::invokeMethod(&here_, f, Qt::QueuedConnection);
  }
  int speed = -1;
  void HoldPointerSpeed(int level) override { speed = level; }
  void ReleasePointerSpeed() override { speed = -1; }
  void SendNotice(const std::wstring&, const std::wstring&) override { log += " notice"; }

  void StartDevices() override {
    log += " devices";
    input_.Start([this](Source s, const PointerReport& r) { engine_.OnPointer(s, r); },
                 [this](Source s, uint16_t vk, bool down) { ++keys, engine_.OnKey(s, vk, down); });
  }
  void StopDevices(bool) override {
    input_.Stop();
    log += " returned";
  }
  void ForgetButtons() override { log += " forgotten"; }
  LinuxInput input_;
};

std::string File() { return Narrow(Settings::Path()); }
std::string Content() {
  std::ifstream f(File());
  return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
// As a text editor does it, and not in the same moment: the time of a file is only good to some milliseconds.
void Edit(const std::string& from, const std::string& to) {
  Sleep(20);
  std::string t = Content();
  const size_t at = t.find(from);
  CHECK(at != std::string::npos);
  if (at != std::string::npos) t.replace(at, from.size(), to);
  std::ofstream(File()) << t;
}
bool Has(const char* line) { return Content().find(std::string(line) + "\n") != std::string::npos; }

constexpr WPARAM kButtons = PE_BUTTONS | SPOTLIGHT_2 << 8;
WindowInfo Impress(double x, bool focused = false) {
  WindowInfo w;
  w.app = "libreoffice-impress", w.x = x, w.w = 1920, w.h = 1080, w.pid = 7, w.fullscreen = true, w.focused = focused;
  return w;
}

// Put together as in App::Start (main.cpp).
struct Setup {
  Desk os;
  Recorder& desk = os.desk;
  Link &two = os.two, &one = os.one;
  Engine& engine = os.engine_;
  std::unique_ptr<Pen> keyboard, mouse;
  double nextIdle = 0;

  Setup() {
    one.connected = false;
    unlink(File().c_str());
    os.files.Plug("hidraw0", "0003:0000046D:0000C548", kKeyboard);
    os.files.Plug("hidraw1", "0003:0000046D:0000C548", kMouse);
    desk.windows = {Impress(0, true), Impress(1920)};  // the presenter's view and the slides
    auto d = std::make_unique<RecordingDesktop>(desk);
    d->Start(os);
    os.Begin(std::move(d));
    keyboard = std::make_unique<Pen>(os.files.dev + "/hidraw0");
    mouse = std::make_unique<Pen>(os.files.dev + "/hidraw1");
    engine.ApplySettings();
    os.SaveSettings(engine.Prefs());
    os.log.clear();
  }
  ~Setup() { os.End(); }

  // One turn of the event loop, and what follows from it.
  void Turn() {
    os.input_.Dispatch();
    QCoreApplication::processEvents(QEventLoop::AllEvents);
    os.AfterEvents();
  }
  void Motion(int dx, int dy) {
    mouse->Say({2, 0, 0, uint8_t(dx), uint8_t(dx >> 8), uint8_t(dy), uint8_t(dy >> 8), 0, 0});
    Turn();
  }
  void Key(uint8_t usage) {
    keyboard->Say({0, 0, usage, 0, 0, 0, 0, 0});
    Turn();
  }
  void Buttons(LPARAM b) {
    engine.OnRemoteEvent(kButtons, b);
    Turn();
  }
  // Time goes on in steps of 10 ms, and the receiver says every 24 ms that no key is pressed.
  void Step(bool idle = true) {
    os.now += 10;
    if (idle && os.now >= nextIdle) {
      Key(0);
      nextIdle = os.now + 24;
    }
    os.RunTimers();
    Turn();
  }
  void Wait(double ms) {
    for (const double until = os.now + ms; os.now < until;) Step();
  }
  // Some timers of Qt run on real time: give them as long as they need.
  bool Until(const char* what) {
    QElapsedTimer t;
    t.start();
    while (os.log != what && t.elapsed() < 3000) Turn();
    return Is(what);
  }
  void Really(int ms) {
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) Turn();
  }
  bool Is(const std::string& what) {
    if (os.log != what) printf("  wanted:%s\n  got:   %s\n", what.c_str(), os.log.c_str());
    const bool same = os.log == what;
    os.log.clear();
    return same;
  }
};

void TestIdle() {
  printf("nobody touches the remote\n");
  Setup s;
  CHECK(s.keyboard->fd >= 0 && s.mouse->fd >= 0);
  s.Wait(5000);
  CHECK(s.Is("") && s.os.keys == 0);
}

void TestHold() {
  printf("a light hold\n");
  Setup s;
  s.Motion(1, 0);  // one or two reports are no hold
  s.Step();
  s.Motion(1, 0);
  s.Wait(600);
  CHECK(s.Is(""));
  for (int i = 0; i < 100; ++i) {
    s.Motion(i % 7 - 3, i % 5 - 2);
    s.Step();
    if (i == 2) CHECK(s.Is(" centre1 spotlight hidden"));  // at once; in the middle of the slides, not of the presenter's view
  }
  CHECK(s.os.speed == 4);
  for (int i = 0; i < 100; ++i) s.Motion(0, 0), s.Step();  // a steady hand: still held
  s.Wait(200);
  CHECK(s.Is("") && !s.desk.escTaken);  // held: Esc belongs to the show
  s.Wait(100);
  CHECK(s.Is(" none visible") && s.os.speed == -1);  // let go: only a timer can tell
  s.Wait(2000);
  for (int i = 0; i < 20; ++i) s.Motion(2, 1), s.Step();  // again soon: the pointer stays where it is
  CHECK(s.Is(" spotlight hidden"));
  s.Wait(300);
  CHECK(s.Is(" none visible"));
}

void TestHardAndKeys() {
  printf("a hard press, and the slide buttons\n");
  Setup s;
  for (int i = 0; i < 10; ++i) s.Motion(1, 1), s.Step();
  s.Buttons(BTN_HARD);  // over HID++
  for (int i = 0; i < 10; ++i) s.Motion(1, 1), s.Step();
  CHECK(s.Is(" centre1 spotlight hidden laser"));
  CHECK(s.os.pressed == " " + std::to_string(demo::kLight) + ":spotlight " + std::to_string(demo::kHard) + ":laser");
  s.Buttons(0);
  s.Wait(700);
  CHECK(s.Is(" none visible"));
  s.desk.can.lens = false;
  s.engine.Prefs().keys[SPOTLIGHT_2].second = Effect::Magnifier;
  s.Buttons(BTN_HARD);
  s.Buttons(0);
  s.Wait(700);
  CHECK(s.Is(""));

  Setup k;  // Next is typed by the remote itself: the engine only takes note
  k.engine.Prefs().timerOn = true;
  k.engine.ApplySettings();
  k.os.log.clear();
  for (int i = 0; i < 100; ++i) k.Key(0x4F), k.Step(false);  // held, and repeated by the receiver
  CHECK(k.os.keys == 1);
  k.Wait(100);
  CHECK(k.os.keys == 2);  // let go
  CHECK(k.engine.TimerRunning() && k.Is(" clock30:00") && k.desk.clockOn == 0);  // on the laptop
  k.os.End();
  CHECK(k.Is(" noclock closed returned"));
}

// The remote pages, clicks and starts a show, also where nothing can be drawn and no window can be seen.
void TestButtonsAlone() {
  printf("a desktop that can do nothing\n");
  Setup s;
  s.desk.can = Abilities();
  s.desk.windows.clear();
  s.desk.screens.clear();
  s.os.AbilitiesChanged();
  s.Turn();
  KeyPrefs& k = s.engine.Prefs().keys[SPOTLIGHT_2];
  k.act[G_NEXT] = KeyAction::NextSlide;
  k.act[G_BACK] = KeyAction::PreviousSlide;
  k.act[G_ACTION] = KeyAction::StartShow;
  k.act[G_TAP] = KeyAction::MouseClick;
  k.act[G_NEXT_HOLD] = KeyAction::MovePan;
  s.engine.ApplySettings();
  s.os.log.clear();
  for (const LPARAM b : {BTN_NEXT, BTN_BACK, BTN_ACTION_SHORT, BTN_TAP}) s.Buttons(b), s.Buttons(0), s.Wait(500);
  CHECK(s.Is(" key39 key37 key116 through click"));
  s.Really(100);
  CHECK(s.Is(" back"));
  s.Buttons(BTN_NEXT_HOLD);
  s.engine.OnRemoteEvent(PE_MOVE | SPOTLIGHT_2 << 8, MAKELPARAM(40, 0));
  CHECK(s.Is(" move"));  // nobody knows what is there: not with the button down
  s.Buttons(0);
  for (int i = 0; i < 10; ++i) s.Motion(1, 1), s.Step();
  CHECK(s.Is("") && !s.engine.TimerRunning());
  s.engine.ToggleTimer();
  CHECK(s.engine.TimerRunning() && s.Is(""));
  // What the user is told.
  const auto notes = s.os.Notes();
  CHECK(notes.size() == 2 && notes[0].text == notes::NoDrawing().text && notes[1].about == Note::Timer);
}

void TestNotes() {
  printf("what the user is told\n");
  Setup s;
  CHECK(s.os.Notes().empty());
  s.desk.can.paging = false;
  CHECK(s.os.Notes().size() == 1 && s.os.Notes()[0].about == Note::Drawing);
  s.desk.can.sees = false;
  CHECK(s.os.Notes().size() == 3 && s.os.Notes()[0].text == notes::NoWindows().text);
  s.desk.can.draws = false;
  s.desk.notes = {notes::ExtensionMissing()};  // the desktop knows better
  CHECK(s.os.Notes().size() == 2 && s.os.Notes()[0].todo && s.os.Notes()[1].about == Note::Timer);
}

// Every effect, whichever way the engine comes to it, reaches the desktop and hides the pointer.
void TestEveryEffect() {
  printf("each effect, held lightly, pressed hard and from the settings\n");
  for (Effect e : {Effect::Spotlight, Effect::Squarelight, Effect::Magnifier, Effect::Laser, Effect::Draw}) {
    const std::string on = std::string(" ") + EffectKey(e) + " hidden", off = " none visible";
    const std::string centre = " centre1";  // the pointer is in the presenter view
    printf("  %s\n", EffectKey(e));
    Setup light;
    light.engine.Prefs().keys[SPOTLIGHT_2].light = e;
    for (int i = 0; i < 10; ++i) light.Motion(1, 1), light.Step();
    CHECK(light.Is(centre + on));
    light.Wait(300);
    CHECK(light.Is(off));
    // Soon again it stays where it is. But if that is in the presenter view, it goes to the same place of the show.
    light.desk.x = 100, light.desk.y = 100, light.desk.onSlide = true;
    for (int i = 0; i < 10; ++i) light.Motion(1, 1), light.Step();
    CHECK(light.Is(" slide" + on) && light.desk.keptOn == 1);
    light.Wait(300);
    CHECK(light.Is(off));
    CHECK(light.desk.keptOn == -1);
    light.desk.x = 100;  // beside the slide
    for (int i = 0; i < 10; ++i) light.Motion(1, 1), light.Step();
    CHECK(light.Is(centre + on) && light.desk.keptOn == 1);
    light.Wait(300);
    CHECK(light.Is(off));
    light.engine.Prefs().boxIn = false, light.desk.x = 100;
    for (int i = 0; i < 10; ++i) light.Motion(1, 1), light.Step();
    CHECK(light.Is(centre + on) && light.desk.keptOn == -1);
    light.Wait(300);
    CHECK(light.Is(off));

    Setup hard;
    hard.engine.Prefs().keys[SPOTLIGHT_2].second = e;
    hard.Buttons(BTN_HARD);
    hard.Buttons(0);
    hard.Wait(700);
    CHECK(hard.Is(centre + on + off));

    Setup tried;  // the button in the settings window, and Esc on any keyboard
    tried.engine.Latch(e);
    tried.Turn();
    CHECK(tried.Is(" message" + on + " esc"));  // says how to end it, and takes Esc from the show
    tried.os.OtherKey(VK_ESCAPE, true);
    tried.Turn();
    CHECK(tried.Is(off + " noesc"));
    tried.engine.Latch(e);
    tried.os.log.clear();
    tried.os.TogglePause();
    CHECK(tried.Is(off));

    Setup ended;  // quitting in the middle
    ended.engine.Latch(e);
    ended.Turn();
    ended.os.log.clear();
    ended.os.End();
    CHECK(ended.Is(off + " noesc closed returned") && !ended.desk.hidden && !ended.desk.escTaken);
  }
}

void TestEsc() {
  printf("Esc is taken only while there is something to end\n");
  Setup s;
  s.desk.ink = true;  // a drawing, nothing is held
  s.Turn();
  CHECK(s.Is(" esc"));
  s.Turn();
  CHECK(s.Is(""));
  s.os.OtherKey(VK_ESCAPE, true);
  s.Turn();
  CHECK(s.Is(" wiped noesc"));

  // "End the show" on a button: Esc has to be given back first, and the show has to get it before it is taken again.
  KeyPrefs& k = s.engine.Prefs().keys[SPOTLIGHT_2];
  k.act[G_ACTION] = KeyAction::EndShow;
  s.engine.ApplySettings();
  s.desk.slow = true;
  s.engine.Latch(Effect::Laser);
  s.Turn();
  CHECK(s.Is(" message laser hidden esc"));
  s.Buttons(BTN_ACTION_SHORT);
  CHECK(s.Is(" noesc"));  // not sent yet
  s.desk.Answer();
  CHECK(s.Is(" key27"));
  s.Turn();
  CHECK(s.Is(" none visible"));  // it ends our effect as well
  s.engine.Latch(Effect::Laser);
  s.Turn();
  CHECK(s.Is(" message laser hidden"));  // ours may still be on its way
  s.Really(400);
  CHECK(s.Is(" esc"));
  s.Buttons(0);
  s.Buttons(BTN_ACTION_SHORT);  // and if nobody answers, it is sent all the same, once
  CHECK(s.Is(" noesc"));
  s.Really(400);
  CHECK(s.Is(" key27 none visible"));
  s.desk.Answer();
  s.Really(400);
  CHECK(s.Is(""));

  Setup x;  // X11: everybody sees Esc, nothing is taken
  x.desk.can.esc = Abilities::SeesEsc;
  x.engine.Latch(Effect::Laser);
  x.Turn();
  x.engine.Prefs().keys[SPOTLIGHT_2].act[G_ACTION] = KeyAction::EndShow;
  x.Buttons(BTN_ACTION_SHORT);
  CHECK(x.Is(" message laser hidden key27 none visible"));
  x.desk.can.esc = Abilities::NoEsc;
  CHECK(!x.os.HearsEsc());
}

void TestClicks() {
  printf("clicks go through our window\n");
  Setup s;
  s.engine.Prefs().keys[SPOTLIGHT_2].act[G_TAP] = KeyAction::MouseClick;
  s.engine.ApplySettings();
  s.desk.slow = true;
  s.engine.Latch(Effect::Spotlight);
  s.os.log.clear();
  s.os.MouseClick();
  s.os.MouseWheel(1);
  s.os.MouseClick();
  CHECK(s.Is(" through"));  // all of them wait
  s.desk.Answer();
  CHECK(s.Is(" click wheel click"));
  s.os.MouseClick();  // still open
  CHECK(s.Is(" click"));
  s.Turn();
  s.Really(100);
  CHECK(s.Is(" esc back"));
  s.os.MouseClick();
  s.Really(400);
  CHECK(s.Is(" through click back"));  // nobody answered
  s.desk.Answer();
  CHECK(s.Is(""));
  // While we drag it stays open.
  s.desk.slow = false;
  s.os.MouseButton(true);
  s.os.MouseMove(1, 1);
  s.Really(100);
  CHECK(s.Is(" through down move") && guard::Holding());
  s.os.MouseMove(1, 1);
  s.os.MouseButton(false);
  CHECK(!guard::Holding());
  s.Really(100);
  CHECK(s.Is(" move up back"));
}

// Next is held and the remote moved, with that set to dragging: the left mouse button is down.
struct Drag : Setup {
  Drag() {
    desk.windows.clear();
    engine.Prefs().keys[SPOTLIGHT_2].act[G_NEXT_HOLD] = KeyAction::MovePan;
    engine.OnRemoteEvent(kButtons, BTN_NEXT_HOLD);
    engine.OnRemoteEvent(PE_MOVE | SPOTLIGHT_2 << 8, MAKELPARAM(40, 0));
    CHECK(Is(" through down move") && guard::Holding());
  }
};

void TestMouseButton() {
  printf("the mouse button never stays down\n");
  Drag let;
  let.engine.OnRemoteEvent(kButtons, 0);
  CHECK(let.Is(" up") && !guard::Holding());
  Drag gone;
  gone.two.connected = false;
  gone.engine.OnRemoteEvent(PE_DISCONNECTED | SPOTLIGHT_2 << 8, 0);
  CHECK(gone.Is(" up"));
  Drag paused;
  paused.os.TogglePause();
  CHECK(paused.Is(" up"));
  Drag still;  // the end of the hold got lost
  still.os.now += 3100;
  still.os.RunTimers();
  CHECK(still.Is(" up"));
  Drag forbidden;  // /dev/uinput has gone meanwhile
  forbidden.os.send = false;
  forbidden.engine.OnRemoteEvent(kButtons, 0);
  CHECK(forbidden.Is(" up") && !guard::Holding());
}

void TestPan() {
  printf("where dragging is allowed\n");
  Setup s;
  s.desk.x = 2500;  // over the slides
  CHECK(!s.os.CanPan());
  s.desk.windows = {Impress(1920)};
  s.desk.x = 100;  // on the other screen
  CHECK(s.os.CanPan());
  s.desk.knowsPointer = false;
  CHECK(!s.os.CanPan());
  s.desk.windows.clear();
  CHECK(s.os.CanPan());
  s.desk.can.sees = false;
  CHECK(!s.os.CanPan());
}

void TestLensAndInk() {
  printf("the next slide: the magnifier looks again, the drawing goes\n");
  Setup s;
  s.engine.Latch(Effect::Magnifier);
  s.Turn();
  s.os.log.clear();
  s.os.OtherKey(VK_NEXT, true);
  s.Turn();
  s.Wait(400);
  CHECK(s.Is(" lens"));
  s.Wait(800);
  CHECK(s.Is(" lens"));
  s.os.OtherKey(VK_ESCAPE, true);
  s.Turn();
  s.os.log.clear();
  s.desk.ink = true;
  s.Turn();
  s.os.OtherKey(VK_NEXT, true);
  s.Turn();
  CHECK(s.Is(" esc wiped noesc"));
  s.desk.ink = true;
  PointerReport click;
  click.leftUp = true;
  s.os.OtherPointer(click);
  s.Turn();
  CHECK(s.Is(" wiped"));
}

void TestDesktopChanges() {
  printf("a desktop that can do less for a while, and other screens\n");
  Setup s;
  s.engine.Latch(Effect::Spotlight);
  s.Turn();
  s.os.log.clear();
  s.desk.can = Abilities();  // the extension was switched off
  s.os.AbilitiesChanged();
  s.os.AbilitiesChanged();
  CHECK(s.Is(""));  // not at once: the desktop may be in the middle of something
  s.Turn();
  CHECK(s.Is(" none visible noesc") && s.engine.Latched() == Effect::None);
  for (int i = 0; i < 10; ++i) s.Motion(1, 1), s.Step();
  CHECK(s.Is(""));
  s.Wait(3500);
  s.desk.can = Recorder().can;  // there again
  s.os.AbilitiesChanged();
  s.Turn();
  for (int i = 0; i < 10; ++i) s.Motion(1, 1), s.Step();
  CHECK(s.Is(" centre1 spotlight hidden"));
  s.desk.can.lens = false;  // only the magnifier: this one goes on
  s.os.AbilitiesChanged();
  s.Turn();
  CHECK(s.Is(""));
  s.os.ScreensChanged();
  s.Turn();
  CHECK(s.Is(" none visible"));
}

void TestClock() {
  printf("the clock through a talk\n");
  Setup s;
  s.engine.ToggleTimer();
  CHECK(s.Is(" clock30:00") && s.desk.look == int(ClockLook::Plain) && s.desk.clockOn == 0);
  s.os.now += 25 * 60000 + 100;  // five minutes left: large for four seconds, and blinks
  s.os.RunTimers();
  bool soon = false, plain = false;
  for (int i = 0; i < 300; ++i) s.Step(), soon |= s.desk.look == int(ClockLook::Soon) + 10, plain |= s.desk.look == int(ClockLook::Plain) + 10;
  CHECK(soon && plain);
  s.Wait(2000);
  CHECK(s.desk.look == int(ClockLook::Soon));
  s.desk.windows = {Impress(0)};  // the slides are on the laptop: everybody would see it
  s.Wait(600);
  CHECK(!s.desk.clock);
  s.desk.windows = {Impress(0, true), Impress(1920)};
  s.Wait(600);
  CHECK(s.desk.clock);
  s.desk.screens = {{0, 0, 1920, 1080, 0, true, true, true}};  // the projector shows the same
  s.os.ScreensChanged();
  s.Turn();
  CHECK(!s.desk.clock);
  s.engine.ToggleTimer();
  s.os.ClockMoved(-120, 700);
  s.Turn();
  CHECK(s.engine.Prefs().clockX == -120 && s.engine.Prefs().clockY == 700);
  s.os.End();
  CHECK(Has("ClockX=-120") && Has("ClockY=700"));
}

void TestSleepAndEnd() {
  printf("falling asleep, another user, and the end\n");
  Drag sleep;
  sleep.engine.OnRemoteEvent(kButtons, BTN_NEXT_HOLD | BTN_SOFT);
  CHECK(sleep.os.log.find("spotlight") != std::string::npos);
  sleep.os.log.clear();
  sleep.os.FallAsleep();
  CHECK(sleep.Is(" up none visible forgotten") && sleep.os.speed == -1);
  sleep.Really(100);
  sleep.os.log.clear();
  sleep.Wait(5000);
  CHECK(sleep.Is(""));
  Setup stays;  // one that was switched on in the settings: nobody could see the pointer on a locked screen
  stays.engine.Latch(Effect::Spotlight);
  stays.Turn();
  stays.os.log.clear();
  stays.os.FallAsleep();
  stays.Turn();
  CHECK(stays.Is(" none visible forgotten noesc") && stays.engine.Latched() == Effect::None);

  Drag other;  // the devices would go on working, and type into the session of somebody else
  other.engine.OnRemoteEvent(kButtons, BTN_SOFT);
  other.os.log.clear();
  other.os.SetActive(false);
  CHECK(other.Is(" none visible forgotten returned"));
  other.os.SetActive(false);
  CHECK(other.Is(""));
  other.os.SetActive(true);
  CHECK(other.Is(" devices"));
  other.os.SetActive(false);
  other.os.log.clear();
  other.os.End();
  CHECK(other.Is(" closed returned"));

  Drag end;
  end.os.End();
  CHECK(end.Is(" up closed returned"));  // the remotes last: they may take a while
  end.os.End();
  end.os.OtherKey(VK_ESCAPE, true);  // nothing comes after it
  end.os.AbilitiesChanged();
  end.Turn();
  end.Really(100);
  CHECK(end.Is(""));
}

void TestSettings() {
  printf("settings.ini, edited while we run\n");
  Setup s;
  Settings& p = s.engine.Prefs();
  CHECK(Has("HardPress=laser") && p.keys[SPOTLIGHT_2].second == Effect::Laser);
  Edit("HardPress=laser", "HardPress=squarelight");
  s.os.LookAtSettings();
  CHECK(p.keys[SPOTLIGHT_2].second == Effect::Squarelight);
  // Pausing right after an edit keeps both.
  Edit("Dim=72", "Dim=50");
  s.os.TogglePause();
  CHECK(p.dimPercent == 50 && p.paused);
  s.os.SaveSettings(p);
  CHECK(Has("Dim=50") && Has("Paused=1"));
  // Quitting does not undo an edit that was not read yet, and saves what is still waiting.
  Edit("Dim=50", "Dim=60");
  s.os.End();
  CHECK(Has("Dim=60"));
  Setup u;
  u.os.TogglePause();
  CHECK(Has("Paused=0"));
  u.os.End();
  CHECK(Has("Paused=1"));
}

void TestMessage() {
  printf("a message\n");
  Setup s;
  s.os.Notify(L"Title", L"text");
  CHECK(s.Is("") && s.os.notice_ == L"Title\ntext");  // a show is on: only in the menu
  s.desk.windows.clear();
  s.os.Notify(L"Title", L"text");
  CHECK(s.Is(" notice"));
}

// An own key is sent as it is. "Start the show" may be another key, depending on the program in front.
void TestOwnKey() {
  printf("an own key\n");
  Setup s;
  KeyPrefs& k = s.engine.Prefs().keys[SPOTLIGHT_2];
  k.act[G_ACTION] = KeyAction::Custom;
  k.chord[G_ACTION] = VK_F5;
  WindowInfo okular;
  okular.app = "org.kde.okular", okular.focused = true, okular.w = okular.h = 500;
  s.desk.windows = {okular};
  s.Buttons(BTN_ACTION_SHORT);
  s.Buttons(0);
  CHECK(s.Is(" key116"));
  k.act[G_ACTION] = KeyAction::StartShow;
  s.Buttons(BTN_ACTION_SHORT);
  CHECK(s.Is(" key116for" + std::to_string(int(ShowApp::Okular))));
}

void TestWindows() {
  printf("which window is a show\n");
  const std::vector<DisplayBox> two = Recorder().screens;
  CHECK(ShowsSlides("libreoffice-impress") && ShowsSlides("soffice") && ShowsSlides("pdfpc") && !ShowsSlides("org.gnome.Evince") && !ShowsSlides(""));
  CHECK(BuiltinConnector("eDP-1") && BuiltinConnector("LVDS1") && !BuiltinConnector("HDMI-A-1") && !BuiltinConnector("DP-1"));
  WindowInfo large = Impress(1920, true);
  large.fullscreen = false;
  CHECK(!FindShow(std::vector<WindowInfo>{large}, two).running && FindShow(std::vector<WindowInfo>{Impress(1920)}, two).open);
  // Two programs that nobody knows the number of are still two.
  WindowInfo pdf = Impress(1920), notes = large;
  pdf.app = "evince", pdf.pid = notes.pid = 0, notes.app = "notes", notes.x = 0;
  CHECK(!FindShow(std::vector<WindowInfo>{notes, pdf}, two).running && FindShow(std::vector<WindowInfo>{notes, pdf}, two).filled);
  notes.focused = false, pdf.focused = true;
  CHECK(FindShow(std::vector<WindowInfo>{notes, pdf}, two).running);
  // Full on the smaller one of two screens that show the same.
  const std::vector<DisplayBox> same = OnePerPlace({{0, 0, 1920, 1080}, {0, 0, 1280, 720}});
  WindowInfo small = Impress(0);
  small.w = 1280, small.h = 720;
  CHECK(FindShow(std::vector<WindowInfo>{small}, same).open && ShownOn({small}, same, 0) == 0 && ShownOn({small}, same, 1) == -1);
}

}  // namespace

int main(int argc, char** argv) {
  std::string home = "/tmp/freelight-test-XXXXXX";
  if (!mkdtemp(&home[0])) return 1;
  setenv("HOME", home.c_str(), 1);
  unsetenv("XDG_CONFIG_HOME");
  unsetenv("XDG_STATE_HOME");
  g_german = 0;
  LogInit();  // in there
  QCoreApplication app(argc, argv);
  TestIdle();
  TestHold();
  TestHardAndKeys();
  TestButtonsAlone();
  TestNotes();
  TestEveryEffect();
  TestEsc();
  TestClicks();
  TestMouseButton();
  TestPan();
  TestLensAndInk();
  TestDesktopChanges();
  TestClock();
  TestSleepAndEnd();
  TestSettings();
  TestMessage();
  TestOwnKey();
  TestWindows();
  if (system(("rm -rf '" + home + "'").c_str())) perror("rm");
  printf(g_failures ? "%d FAILED\n" : "all good\n", g_failures);
  return g_failures != 0;
}
