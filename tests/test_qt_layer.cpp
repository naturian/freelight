// SPDX-License-Identifier: MIT
// Linux: the effects on KDE and other compositors with a layer shell (qt/desktop_layer.*, qt/kwin.*). Without arguments only what needs
// no compositor. The rest is for tests/nested/kde.sh, in a KWin without a screen, never on the desktop you sit at:
//   test_qt_layer live           the app without tray and settings: the real session, engine, timers and desktop. The remote is played (its
//                                reports go through pipes), and what it types and clicks goes into KWin as made-up input. Obeys
//                                lines on standard input, see Live::Obey, and says on standard output what happens
//   test_qt_layer play           somebody at another mouse and keyboard, see Play
//   test_qt_layer bridge NODE... brings what our real mouse and keyboard (/dev/uinput) send into the nested desktop, which does not read
//                                them itself. For "live" with FREELIGHT_TEST_UINPUT=1, which then sends as the app does and says NODE
//   test_qt_layer show [N] [app] [slide|presenter] a full-screen window on screen N that writes down everything it gets
//   test_qt_layer window         an ordinary one
//   test_qt_layer shot NAME FILE a picture of that screen, with everything on it
//   test_qt_layer px FILE X Y    how bright it is there, 0 to 255, and the colour
#include <QtCore/QAbstractEventDispatcher>
#include <QtCore/QSocketNotifier>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusReply>
#include <QtDBus/QDBusUnixFileDescriptor>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QScreen>
#include <QtGui/QWheelEvent>
#include <QtWidgets/QApplication>
#include <QtWidgets/QWidget>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <wayland-client.h>

#include "../linux/input_linux.h"
#include "../qt/desktop_layer.h"
#include "../qt/guard_linux.h"
#include "../qt/notes_qt.h"
#include "../qt/seat_qt.h"
#include "../qt/session_qt.h"
#include "fake-input.h"

static int g_failures = 0;
#define CHECK(...)                                            \
  do {                                                        \
    const bool ok = (__VA_ARGS__);                            \
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", #__VA_ARGS__); \
    if (!ok) ++g_failures;                                    \
  } while (0)
#include "fake_hidraw.h"
#include "fake_slide.h"
#include "test_reports.h"

namespace {

#define SAY(...) (printf("%.0f ", NowMs()), printf(__VA_ARGS__), putchar('\n'), fflush(stdout), (void)0)

// -------------------------------------------------------------------------- without a compositor
struct NoHost : DesktopHost {
  int told = 0;
  void AbilitiesChanged() override { ++told; }
  void ScreensChanged() override { ++told; }
  void OtherPointer(const PointerReport&) override { ++told; }
  void OtherKey(uint16_t, bool) override { ++told; }
  void ClockMoved(int, int) override { ++told; }
  void DesktopGone(const char*) override { ++told; }
  LinuxSender* Sender() override { return nullptr; }
};

void TestRead() {
  printf("what the script tells\n");
  std::vector<kwin::Window> w;
  std::map<std::string, QRectF> a;
  CHECK(kwin::Read(R"({"windows":[{"app":"libreoffice-impress","title":"","at":[1920,0,1920,1080],"pid":7,"focused":false,"full":true,"id":"{a}"},
                       {"app":"org.kde.kate","title":"\u00e4 \"x\"","at":[10.5,20,300,200],"pid":8,"focused":true,"full":false,"id":"{b}"}],
                       "areas":{"eDP-1":[0,0,1920,1036],"1920,0":[1920,0,1920,1080]}})", &w, &a));
  CHECK(w.size() == 2 && w[0].app == "libreoffice-impress" && w[0].fullscreen && !w[0].focused && w[0].x == 1920 && w[0].pid == 7 && w[0].id == "{a}");
  CHECK(w[1].title == "\xC3\xA4 \"x\"" && w[1].focused && w[1].x == 10.5 && !w[1].own);
  CHECK(a.size() == 2 && a["eDP-1"] == QRectF(0, 0, 1920, 1036));
  CHECK(!kwin::Read("", &w, &a) && !kwin::Read("[]", &w, &a) && !kwin::Read("{\"windows\":3}", &w, &a) && w.size() == 2);
  CHECK(kwin::Read("{\"windows\":[{}, 5]}", &w, &a) && w.size() == 2 && !w[0].fullscreen && a.empty());
}

void TestNobody() {
  printf("no compositor, no KWin\n");
  NoHost host;
  LayerDesktop d;
  CHECK(!d.Start(host));
  CHECK(d.Can() == Abilities() && d.Screens().empty() && d.Windows().empty() && d.Notes().empty());
  d.SetEffect(Effect::Spotlight);  // whatever it is told, it does no harm
  d.HideCursor(true);
  d.Toast(L"x");
  d.ShowClock({L"1:00"}, 0);
  d.HideClock();
  d.PointerTo(0);
  bool went = false, gave = false;
  d.LetThrough([&] { went = true; });
  d.LetThroughEnd();
  d.TakeEsc(true, [&] { gave = true; });
  CHECK(went && gave && !d.HasInk());
  QCoreApplication::processEvents();
  d.Stop();
  CHECK(host.told == 0);
  kwin::CleanUp();
}

// -------------------------------------------------------------------------- made-up input
// Sway and others have no fake input as KWin does, but a "virtual pointer" (wlr-virtual-pointer-unstable-v1). What we need of it,
// written down as it goes over the wire.
extern const wl_interface kVirtualPointer;
const wl_interface* kMake[] = {&wl_seat_interface, &kVirtualPointer};
const wl_interface* kNone[5] = {};
const wl_message kManagerAsks[] = {{"create_virtual_pointer", "?on", kMake}};
const wl_message kPointerAsks[] = {{"motion", "uff", kNone}, {"motion_absolute", "uuuuu", kNone}, {"button", "uuu", kNone}, {"axis", "uuf", kNone}, {"frame", "", kNone}};
const wl_interface kVirtualPointer = {"zwlr_virtual_pointer_v1", 1, 5, kPointerAsks, 0, nullptr};
const wl_interface kVirtualPointers = {"zwlr_virtual_pointer_manager_v1", 1, 1, kManagerAsks, 0, nullptr};

struct Player {
  wl_display* d = nullptr;
  org_kde_kwin_fake_input* fake = nullptr;
  wl_proxy *makes = nullptr, *mouse = nullptr;
  explicit Player() {
    d = wl_display_connect(nullptr);
    if (!d) return;
    static const wl_registry_listener l = {
        [](void* p, wl_registry* r, uint32_t id, const char* what, uint32_t) {
          if (!strcmp(what, "org_kde_kwin_fake_input"))
            static_cast<Player*>(p)->fake = static_cast<org_kde_kwin_fake_input*>(wl_registry_bind(r, id, &org_kde_kwin_fake_input_interface, 4));
          if (!strcmp(what, kVirtualPointers.name)) static_cast<Player*>(p)->makes = static_cast<wl_proxy*>(wl_registry_bind(r, id, &kVirtualPointers, 1));
        },
        [](void*, wl_registry*, uint32_t) {}};
    wl_registry_add_listener(wl_display_get_registry(d), &l, this);
    wl_display_roundtrip(d);
    if (fake) org_kde_kwin_fake_input_authenticate(fake, "test", "test");
    if (makes) mouse = wl_proxy_marshal_constructor(makes, 0, &kVirtualPointer, nullptr, nullptr);
    wl_display_roundtrip(d);
  }
  bool Ok() const { return fake || mouse; }
  void Done() {
    if (mouse) wl_proxy_marshal(mouse, 4);
    wl_display_flush(d);
  }
  static uint32_t At() { return uint32_t(NowMs()); }
  void To(double x, double y) {
    if (mouse) return wl_proxy_marshal(mouse, 1, At(), uint32_t(x), uint32_t(y), 1920u, 1080u), Done();
    org_kde_kwin_fake_input_pointer_motion_absolute(fake, wl_fixed_from_double(x), wl_fixed_from_double(y)), Done();
  }
  void By(double x, double y) {
    if (mouse) return wl_proxy_marshal(mouse, 0, At(), wl_fixed_from_double(x), wl_fixed_from_double(y)), Done();
    org_kde_kwin_fake_input_pointer_motion(fake, wl_fixed_from_double(x), wl_fixed_from_double(y)), Done();
  }
  void Button(uint32_t b, bool down) {
    if (mouse) return wl_proxy_marshal(mouse, 2, At(), b, uint32_t(down)), Done();
    org_kde_kwin_fake_input_button(fake, b, down), Done();
  }
  void Wheel(double v, bool sideways = false) {
    if (mouse) return wl_proxy_marshal(mouse, 3, At(), uint32_t(sideways), wl_fixed_from_double(v)), Done();
    org_kde_kwin_fake_input_axis(fake, sideways, wl_fixed_from_double(v)), Done();
  }
  void Finger(char what, double x, double y, uint32_t id) {  // down, move, up
    if (!fake) return;
    if (what == 'd') org_kde_kwin_fake_input_touch_down(fake, id, wl_fixed_from_double(x), wl_fixed_from_double(y));
    if (what == 'm') org_kde_kwin_fake_input_touch_motion(fake, id, wl_fixed_from_double(x), wl_fixed_from_double(y));
    if (what == 'u') org_kde_kwin_fake_input_touch_up(fake, id);
    org_kde_kwin_fake_input_touch_frame(fake), Done();
  }
  void Key(uint32_t code, bool down) {
    if (fake) org_kde_kwin_fake_input_keyboard_key(fake, code, down), Done();
  }
};

// move X Y | rel X Y | down [B] | up [B] | click [B] | key CODE | keydown CODE | keyup CODE | wheel V | sideways V | sleep MS |
// sweep X0 Y0 X1 Y1 MS HZ | tap X Y [FINGER] | swipe X0 Y0 X1 Y1
int Play() {
  Player p;
  if (!p.Ok()) return puts("no made-up input"), 1;
  for (char line[200]; fgets(line, sizeof line, stdin);) {
    char what[20] = "";
    double a[6] = {};
    const int n = sscanf(line, "%19s %lf %lf %lf %lf %lf %lf", what, a, a + 1, a + 2, a + 3, a + 4, a + 5) - 1;
    const std::string w = what;
    const uint32_t button = n > 0 ? uint32_t(a[0]) : 272;
    if (w == "move") p.To(a[0], a[1]);
    if (w == "rel") p.By(a[0], a[1]);
    if (w == "down" || w == "click") p.Button(button, true);
    if (w == "click") wl_display_roundtrip(p.d), Sleep(30);
    if (w == "up" || w == "click") p.Button(button, false);
    if (w == "keydown" || w == "keyup") p.Key(uint32_t(a[0]), w == "keydown");
    if (w == "key") p.Key(uint32_t(a[0]), true), wl_display_roundtrip(p.d), Sleep(30), p.Key(uint32_t(a[0]), false);
    if (w == "wheel" || w == "sideways") p.Wheel(a[0], w == "sideways");
    if (w == "tap") p.Finger('d', a[0], a[1], uint32_t(a[2])), wl_display_roundtrip(p.d), Sleep(60), p.Finger('u', 0, 0, uint32_t(a[2]));
    if (w == "swipe") {
      p.Finger('d', a[0], a[1], 0);
      for (int i = 1; i <= 10; ++i) Sleep(20), p.Finger('m', a[0] + (a[2] - a[0]) * i / 10, a[1] + (a[3] - a[1]) * i / 10, 0);
      Sleep(20), p.Finger('u', 0, 0, 0);
    }
    if (w == "sleep") Sleep(int(a[0]));
    if (w == "sweep") {
      const double begin = NowMs(), step = 1000 / a[5];
      for (int i = 1; i * step <= a[4]; ++i) {
        const double t = i * step / a[4], wait = begin + i * step - NowMs();
        if (wait > 0) usleep(useconds_t(wait * 1000));
        p.To(a[0] + (a[2] - a[0]) * t, a[1] + (a[3] - a[1]) * t);
      }
      p.To(a[2], a[3]);
    }
    wl_display_roundtrip(p.d);
  }
  return 0;
}

// As in <linux/input.h>, whose names of buttons are ours as well.
int Bridge(int count, char** nodes) {
  enum { SYN, KEY, REL, REL_X = 0, REL_Y = 1, REL_HWHEEL = 6, REL_WHEEL = 8, MOUSE = 0x110 };
  struct Event {
    timeval at;
    uint16_t type, code;
    int32_t value;
  };
  Player p;
  if (!p.Ok()) return puts("no made-up input"), 1;
  std::vector<pollfd> all;
  for (int i = 0; i < count; ++i) {
    all.push_back({open(nodes[i], O_RDONLY | O_CLOEXEC), POLLIN, 0});
    if (all.back().fd < 0) return perror(nodes[i]), 1;
  }
  SAY("bridge: open");
  for (int dx = 0, dy = 0; poll(all.data(), all.size(), -1) > 0;)
    for (const pollfd& f : all) {
      if (f.revents & (POLLERR | POLLHUP)) return 0;
      Event e;
      if (!(f.revents & POLLIN) || read(f.fd, &e, sizeof e) != sizeof e) continue;
      if (e.type == REL && e.code == REL_X) dx += e.value;
      if (e.type == REL && e.code == REL_Y) dy += e.value;
      if (e.type == REL && e.code == REL_WHEEL) p.Wheel(-15. * e.value);
      if (e.type == REL && e.code == REL_HWHEEL) p.Wheel(15. * e.value, true);
      if (e.type == KEY && e.value < 2) e.code >= MOUSE ? p.Button(e.code, e.value) : p.Key(e.code, e.value);
      if (e.type == SYN && (dx || dy)) p.By(dx, dy), dx = dy = 0;
    }
  return 0;
}

// -------------------------------------------------------------------------- the app
struct Link : RemoteLink {
  bool connected = true;
  void Configure(const Config&) override {}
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
  bool HasActionButton() const override { return true; }
  bool HasPointerSpeed() const override { return true; }
  bool HasPressure() const override { return true; }
};
struct Links {
  Link two, one;
  Files files;
};

class Live : Links, public QtSession {
 public:
  Live() : QtSession(two, one), input_(files.dev, files.sys) {
    one.connected = false;
    files.Plug("hidraw1", "0003:0000046D:0000C548", kMouse);
  }
  ~Live() override { End(); }
  void Go() {
    Begin(StartDesktop(*this));
    engine_.ApplySettings();
    if (!real_) Out();  // where it is the only mouse, it has to stay
    mouse_ = std::make_unique<Pen>(files.dev + "/hidraw1");
    QObject::connect(QAbstractEventDispatcher::instance(), &QAbstractEventDispatcher::aboutToBlock, &here_, [this] { AfterEvents(); });
    QObject::connect(&hold_, &QTimer::timeout, &here_, [this] { mouse_->Say({2, 0, 0, 0, 0, 0, 0, 0, 0}); });  // the hand is still
    seat_.locked = [this] { FallAsleep(); };
    seat_.Start();
    if (guarded) guard::Watch(8, [](std::function<void()> beat) { QMetaObject::invokeMethod(QCoreApplication::instance(), beat, Qt::QueuedConnection); });
    if (LinuxSender* s = real_ ? Sender() : nullptr) SAY("nodes: %s %s", s->Mouse().Node().c_str(), s->Keyboard().Node().c_str());
    SAY("ready: %s", desktop_->Name());
  }
  bool guarded = false;

  // light 1|0 | hard 1|0 | press BUTTON [MS] | latch EFFECT | set WHAT=VALUE | timer | toast TEXT | refresh | state | german 1|0 | sleep |
  // crash | hang | quit
  void Obey(const QString& line) {
    const QString what = line.section(' ', 0, 0), rest = line.section(' ', 1);
    if (what == "light") {
      rest == "1" ? hold_.start(8) : hold_.stop();
    } else if (what == "hard") {
      engine_.OnRemoteEvent(PE_BUTTONS | SPOTLIGHT_2 << 8, rest == "1" ? LPARAM(BTN_HARD) : 0);
    } else if (what == "press") {
      const QString b = rest.section(' ', 0, 0);
      const LPARAM code = b == "tap" ? BTN_TAP : b == "action" ? BTN_ACTION_SHORT : b == "back" ? BTN_BACK : b == "nexthold" ? BTN_NEXT_HOLD : BTN_NEXT;
      engine_.OnRemoteEvent(PE_BUTTONS | SPOTLIGHT_2 << 8, code);
      QTimer::singleShot(std::max(rest.section(' ', 1, 1).toInt(), 20), &here_, [this] { engine_.OnRemoteEvent(PE_BUTTONS | SPOTLIGHT_2 << 8, 0); });
    } else if (what == "drag") {  // while nexthold is held
      engine_.OnRemoteEvent(PE_MOVE | SPOTLIGHT_2 << 8, MAKELPARAM(rest.section(' ', 0, 0).toInt(), rest.section(' ', 1, 1).toInt()));
    } else if (what == "latch") {
      const Effect e = EffectFromKey(rest.toStdString(), Effect::None);
      if (CanShow(e)) engine_.Latch(e);  // as main.cpp does it
    } else if (what == "set") {
      const std::string k = rest.section('=', 0, 0).toStdString(), v = rest.section('=', 1).toStdString();
      KeyPrefs& p = s_.keys[SPOTLIGHT_2];
      if (k == "light") p.light = EffectFromKey(v, Effect::None);
      if (k == "second") p.second = EffectFromKey(v, Effect::None);
      if (k == "tap") p.act[G_TAP] = v == "click" ? KeyAction::MouseClick : KeyAction::NextSlide;
      if (k == "action") p.act[G_ACTION] = v == "end" ? KeyAction::EndShow : v == "clear" ? KeyAction::ClearDrawing : KeyAction::StartShow;
      if (k == "nexthold") p.act[G_NEXT_HOLD] = KeyAction::MovePan;
      if (k == "timer") s_.timerOn = v == "1";
      if (k == "centre") s_.recenter = v == "1";
      if (k == "dim") s_.dimPercent = atoi(v.c_str());
      if (k == "steady") s_.steady = atoi(v.c_str());
      engine_.ApplySettings();
    } else if (what == "timer") {
      engine_.ToggleTimer();
    } else if (what == "toast") {
      Toast(rest.toStdWString());
    } else if (what == "refresh") {
      RefreshLens();
    } else if (what == "sleep") {
      FallAsleep();
    } else if (what == "german") {
      g_german = rest == "1";
    } else if (what == "crash") {
      raise(SIGSEGV);
    } else if (what == "hang") {
      Sleep(60000);
    } else if (what == "quit") {
      return QCoreApplication::quit();
    } else if (what == "state") {
      const Abilities c = desktop_->Can();
      double x = -1, y = -1;
      const bool knows = desktop_->Pointer(&x, &y);
      SAY("state: effect=%s ink=%d draws=%d lens=%d sees=%d places=%d esc=%d screens=%zu windows=%zu running=%d open=%d pan=%d pointer=%d,%.1f,%.1f animations=%d notes=%zu",
          EffectKey(Shown()), HasInk(), c.draws, c.lens, c.sees, c.places, int(c.esc), desktop_->Screens().size(), desktop_->Windows().size(),
          PresentationRunning(), ShowOpen(), CanPan(), knows, x, y, AnimationsOn(), Notes().size());
      for (const DisplayBox& d : desktop_->Screens()) SAY("screen: %g,%g %gx%g main=%d mirrored=%d", d.x, d.y, d.w, d.h, d.main, d.mirrored);
      for (const WindowInfo& w : desktop_->Windows()) SAY("window: %s %g,%g %gx%g full=%d focused=%d", w.app.c_str(), w.x, w.y, w.w, w.h, w.fullscreen, w.focused);
      for (const Note& n : Notes()) SAY("note: %s", Narrow(n.text).c_str());
    } else {
      return SAY("what? %s", qPrintable(line));
    }
    SAY("> %s", qPrintable(line));
  }

 private:
  bool SeesMotion(Model) override { return true; }
  void StatusChanged() override {}
  void LiveChanged() override {}
  void DesktopGone(const char* why) override {
    SAY("gone: %s", why);
    QMetaObject::invokeMethod(QCoreApplication::instance(), [] { QCoreApplication::quit(); }, Qt::QueuedConnection);
  }
  void SetEffect(Effect e) override {
    if (e != Shown()) SAY("effect: %s", EffectKey(e));
    QtSession::SetEffect(e);
  }
  void ClockMoved(int x, int y) override {
    SAY("clock moved: %d %d", x, y);
    QtSession::ClockMoved(x, y);
  }
  void OtherKey(uint16_t vk, bool down) override {
    if (down) SAY("other key: %d", vk);
    QtSession::OtherKey(vk, down);
  }
  void OtherPointer(const PointerReport& r) override {
    if (r.leftUp || r.wheel) SAY("other mouse: %s", r.wheel ? "wheel" : "click");
    QtSession::OtherPointer(r);
  }

  // A nested KWin does not read uinput, so what we send comes from its made-up mouse. The way there is the real one.
  Player& Out() {
    if (!player_) player_ = std::make_unique<Player>();
    return *player_;
  }
  bool Ready() const override { return !real_ || QtSession::Ready(); }
  LinuxSender* Sender() override { return real_ ? QtSession::Sender() : nullptr; }
  void Press(uint16_t chord, ShowApp front) override {
    if (real_) return QtSession::Press(chord, front);
    const LinuxKey k = KeyToPress(chord, front, [](char) { return KeySpot(); });
    SAY("sent: key %d", k.code);
    if (k.kind != LinuxKey::Code || !Out().Ok()) return;
    for (const bool down : {true, false}) {
      if (k.shift && down) Out().Key(42, true);
      Out().Key(k.code, down);
      if (k.shift && !down) Out().Key(42, false);
      QMetaObject::invokeMethod(&here_, [this, chord, down] { CameBack(uint16_t(chord & 0xFF), down); }, Qt::QueuedConnection);
    }
  }
  void Click() override {
    if (real_) return QtSession::Click();
    Button(true), Button(false);
  }
  void Button(bool down) override {
    SAY("sent: %s", down ? "down" : "up");
    if (real_) return QtSession::Button(down);
    if (Out().Ok()) Out().Button(272, down);
    PointerReport r;
    (down ? r.leftDown : r.leftUp) = true;
    QMetaObject::invokeMethod(&here_, [this, r] { CameBack(r); }, Qt::QueuedConnection);
  }
  void Move(int dx, int dy) override {
    if (real_) return QtSession::Move(dx, dy);
    if (Out().Ok()) Out().By(dx, dy);
  }
  void Wheel(int steps) override {
    if (real_) return QtSession::Wheel(steps);
    if (Out().Ok()) Out().Wheel(-15 * steps);
  }
  void SendNotice(const std::wstring& title, const std::wstring& text) override { SAY("notice: %s | %s", Narrow(title).c_str(), Narrow(text).c_str()); }
  void StartDevices() override {
    if (real_) StartSending();
    input_.Start([this](Source s, const PointerReport& r) { engine_.OnPointer(s, r); }, [this](Source s, uint16_t vk, bool down) { engine_.OnKey(s, vk, down); });
    heard_ = std::make_unique<QSocketNotifier>(input_.Fd(), QSocketNotifier::Read);
    QObject::connect(heard_.get(), &QSocketNotifier::activated, &here_, [this] { input_.Dispatch(); });
  }
  void StopDevices(bool) override {
    heard_.reset();
    input_.Stop();
    if (real_) StopSending();
  }
  void ForgetButtons() override {}

  const bool real_ = getenv("FREELIGHT_TEST_UINPUT") != nullptr;
  LinuxInput input_;
  std::unique_ptr<QSocketNotifier> heard_;
  std::unique_ptr<Pen> mouse_;
  std::unique_ptr<Player> player_;
  SeatWatch seat_;
  QTimer hold_;
};

int RunLive(int argc, char** argv) {
  // With the guard, as in main.cpp; but it is told that a second is a long life.
  const guard::Role role = guard::Split(1);
  LogInit();
  QGuiApplication app(argc, argv);
  if (role == guard::Role::CleanUp || role == guard::Role::GiveUp) {
    SAY("guard: cleaning up");
    CleanUpDesktops();
    return 0;
  }
  if (role == guard::Role::Again) SAY("guard: again");
  signal(SIGPIPE, SIG_IGN);
  Live live;
  live.guarded = true;
  live.Go();
  setvbuf(stdin, nullptr, _IONBF, 0);
  QSocketNotifier in(0, QSocketNotifier::Read);
  QObject::connect(&in, &QSocketNotifier::activated, [&] {
    char line[300];
    if (!fgets(line, sizeof line, stdin)) return in.setEnabled(false);
    live.Obey(QString::fromUtf8(line).trimmed());
  });
  const int code = app.exec();
  SAY("ends");
  return code;
}

// -------------------------------------------------------------------------- what is below
class Slides : public QWidget {
 public:
  int slide = 1;
  QString other;  // "slide", "presenter": see fake_slide.h
  Slides() { setMouseTracking(true); }
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    if (other == "slide") return PaintSlide(p, rect());
    if (other == "presenter") return PaintPresenter(p, rect());
    p.fillRect(rect(), slide % 2 ? QColor(200, 210, 220) : QColor(230, 200, 170));
    p.setPen(QColor(90, 90, 90));
    for (int x = 0; x < width(); x += 100) p.drawLine(x, 0, x, height()), p.drawText(x + 3, 12, QString::number(x));
    for (int y = 0; y < height(); y += 100) p.drawLine(0, y, width(), y), p.drawText(3, y - 3, QString::number(y));
    p.setPen(Qt::black), p.setFont(QFont("DejaVu Sans", 60, QFont::Bold));
    p.drawText(rect(), Qt::AlignCenter, QString("Slide %1\nThe quick brown fox").arg(slide));
  }
  bool event(QEvent* e) override {
    auto* m = dynamic_cast<QMouseEvent*>(e);
    const QString at = m ? QString(" %1 %2").arg(m->position().x()).arg(m->position().y()) : QString();
    switch (e->type()) {
      case QEvent::MouseButtonPress:
      case QEvent::MouseButtonDblClick:  // the second of two quick ones
        SAY("show: press %d%s", int(m->button()), qPrintable(at)), ++slide, update();
        break;
      case QEvent::MouseButtonRelease: SAY("show: release %d%s", int(m->button()), qPrintable(at)); break;
      case QEvent::MouseMove:
        if (m->buttons()) SAY("show: drag%s", qPrintable(at));
        break;
      case QEvent::Wheel:
        if (const QPoint d = static_cast<QWheelEvent*>(e)->angleDelta(); d.x()) SAY("show: sideways %d", d.x());
        else SAY("show: wheel %d", d.y());
        break;
      case QEvent::KeyPress: SAY("show: key %x", static_cast<QKeyEvent*>(e)->key()), ++slide, update(); break;
      case QEvent::KeyRelease: SAY("show: up %x", static_cast<QKeyEvent*>(e)->key()); break;
      case QEvent::WindowActivate: SAY("show: active"); break;
      case QEvent::WindowDeactivate: SAY("show: inactive"); break;
      default: break;
    }
    return QWidget::event(e);
  }
};

int RunSlides(int argc, char** argv, bool full) {
  QApplication app(argc, argv);
  const QStringList a = app.arguments();
  QGuiApplication::setDesktopFileName(a.value(3, full ? "libreoffice-impress" : "org.example.editor"));
  Slides s;
  s.other = a.value(4);
  s.setWindowTitle("Test");
  s.resize(700, 400);
  if (full) {
    const auto screens = QGuiApplication::screens();
    s.setGeometry(screens.value(a.value(2).toInt(), screens[0])->geometry());
    s.showFullScreen();
  } else {
    s.show();
  }
  return app.exec();
}

int Shot(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  int fd[2];
  if (argc < 4 || pipe(fd)) return 2;
  QDBusMessage m = QDBusMessage::createMethodCall("org.kde.KWin", "/org/kde/KWin/ScreenShot2", "org.kde.KWin.ScreenShot2", "CaptureScreen");
  m << QString(argv[2]) << QVariantMap{{"native-resolution", true}, {"include-cursor", argc > 4}} << QVariant::fromValue(QDBusUnixFileDescriptor(fd[1]));
  close(fd[1]);
  const QDBusReply<QVariantMap> r = QDBusConnection::sessionBus().call(m);
  if (!r.isValid()) return printf("no picture: %s\n", qPrintable(r.error().message())), 1;
  const QVariantMap v = r.value();
  QByteArray px(v["stride"].toInt() * v["height"].toInt(), 0);
  for (qsizetype at = 0; at < px.size();) {
    const ssize_t n = read(fd[0], px.data() + at, size_t(px.size() - at));
    if (n <= 0) return 1;
    at += n;
  }
  return QImage(reinterpret_cast<const uchar*>(px.constData()), v["width"].toInt(), v["height"].toInt(), v["stride"].toInt(), QImage::Format(v["format"].toInt()))
             .convertToFormat(QImage::Format_RGB32)
             .save(argv[3])
             ? 0
             : 1;
}

int Pixel(const char* file, int x, int y) {
  const QImage i(file);
  if (!i.valid(x, y)) return puts("-1 none"), 1;
  const QColor c = i.pixelColor(x, y);
  printf("%d %s\n", (c.red() + c.green() + c.blue()) / 3, qPrintable(c.name().mid(1)));
  return 0;
}
}  // namespace

int main(int argc, char** argv) {
  const std::string what = argc > 1 ? argv[1] : "";
  if (what == "live") return RunLive(argc, argv);
  if (what == "play") return Play();
  if (what == "bridge") return Bridge(argc - 2, argv + 2);
  if (what == "show" || what == "window") return RunSlides(argc, argv, what == "show");
  if (what == "shot") return Shot(argc, argv);
  if (what == "px" && argc > 4) return Pixel(argv[2], atoi(argv[3]), atoi(argv[4]));
  QGuiApplication app(argc, argv);
  TestRead();
  TestNobody();
  printf(g_failures ? "%d FAILED\n" : "all good\n", g_failures);
  return g_failures != 0;
}
