// SPDX-License-Identifier: MIT
// Linux: X11. Without arguments what needs no X server: how often we raise our windows, panels, sizes, settings of the desktop, whose device
// it is.
//
// With --drive the app on the X server in DISPLAY, for tests/nested/x11.sh: the real QtSession, engine, timers, reader of the
// remotes and X11Desktop. Only the remote is made up: its reports come from here. Commands are lines on standard input:
//   light 1|0         the highlight button is held lightly: reports of motion without any motion, 125 a second
//   hard 1|0          pressed hard
//   first E, second E the effects of the two, as in settings.ini (spotlight, squarelight, magnifier, laser, draw)
//   latch E           switches an effect on or off, as from the menu
//   next | back       a slide button
//   look K=V          a number of the look: dim, zoom, radius, steady
//   clock 1|0         the timer runs, with the clock on the screen of the presenter
//   say TEXT          a message
//   middle            the pointer into the middle of the show
//   click | page      sends a click or "next" with our own mouse and keyboard
//   sleep             the PC falls asleep
//   state             what is known: effect, ink, show, windows, screens, pointer
//   quit | crash
// It prints what it hears of the keys and clicks of others.
//
// And the others: a window with a pattern that says which keys and clicks reach it.
//   --show CLASS WxH+X+Y [full] [moving] [slide|presenter] [locker|wall]   slide, presenter: see fake_slide.h. locker: as screen lockers do it, without the window manager and always on top.
//                    wall: without it, too, but below everything
//
// And devices, for an X server that reads real ones: a keyboard and a mouse of somebody, and those of a receiver of Logitech.
//   --devices         prints where they are. Commands: key|rkey CODE, click|rclick, wheel|rwheel N, move|rmove DX DY. r: of the receiver
#include <QtCore/QAbstractEventDispatcher>
#include <QtCore/QSocketNotifier>
#include <QtGui/QGuiApplication>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtWidgets/QApplication>
#include <QtWidgets/QWidget>

#include "../linux/input_linux.h"
#include "../linux/uinput_device.h"
#include "../qt/desktop_x11.h"
#include "../qt/desktop_x11_rules.h"
#include "../qt/other_x11.h"
#include "../qt/session_qt.h"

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
#include <linux/input-event-codes.h>  // last: it has names of ours as macros

namespace {
void TestRaise() {
  printf("going back to the top\n");
  x11::RaiseBudget b;
  int n = 0;
  for (double t = 0; t < 60000; t += 16) n += b.Take(t);  // somebody else always wants to be above us, for a minute
  CHECK(n > 40 && n < 120);
  x11::RaiseBudget now_and_then;
  bool all = true;
  for (double t = 0; t < 600000; t += 400) all &= now_and_then.Take(t);
  CHECK(all);
  CHECK(now_and_then.Wait(1e6) == 0);
  while (b.Take(1e6)) {}
  CHECK(b.Wait(1e6) > 1000 && !b.Take(1e6 + 1000) && b.Take(1e6 + b.Wait(1e6)));
}

void TestPanels() {
  printf("where the clock may be\n");
  const QSize two(3840, 1080);
  const QRect left(0, 0, 1920, 1080), right(1920, 0, 1920, 1080);
  // A panel at the bottom of the left screen, one at the right edge of all.
  const auto a = x11::StrutsOf({0, 0, 0, 40, 0, 0, 0, 0, 0, 0, 0, 1919}, two), b = x11::StrutsOf({0, 60, 0, 0, 0, 0, 0, 1079, 0, 0, 0, 0}, two);
  CHECK(a.size() == 1 && a[0].edge == x11::Strut::Bottom && a[0].size == 40 && a[0].to == 1919);
  CHECK(x11::FreePart(left, two, a, {}) == QRect(0, 0, 1920, 1040));
  CHECK(x11::FreePart(right, two, a, {}) == right);
  CHECK(x11::FreePart(right, two, b, {}) == QRect(1920, 0, 1860, 1080));
  // A panel at the left of the right screen is counted from the edge of the desktop: that is all of the left one.
  const auto inner = x11::StrutsOf({1970, 0, 0, 0, 0, 1079, 0, 0, 0, 0, 0, 0}, two);
  CHECK(x11::FreePart(left, two, inner, {}) == left);
  CHECK(x11::FreePart(right, two, inner, {}) == QRect(1970, 0, 1870, 1080));
  CHECK(x11::StrutsOf({0, 0, 30, 0}, two)[0].to == 3839);  // the old property goes all along
  CHECK(x11::StrutsOf({}, two).empty() && x11::StrutsOf({1, 2}, two).empty());
  // The window manager says it.
  CHECK(x11::FreePart(right, two, a, {QRect(0, 0, 1920, 1000), QRect(1920, 25, 1920, 1055)}) == QRect(1920, 25, 1920, 1055));
  CHECK(x11::FreePart(left, two, a, {QRect(1920, 25, 1920, 1055)}) == QRect(0, 0, 1920, 1040));
}

void TestSettings() {
  printf("what the desktop has set\n");
  CHECK(x11::UnitOf("") == 1 && x11::UnitOf("Xcursor.size:\t24\n") == 1);
  CHECK(x11::UnitOf("Xcursor.size:\t24\nXft.dpi:\t144\n") == 1.5);
  CHECK(x11::UnitOf("Xft.dpi:\t192\nXft.rgba:\trgb\n") == 2);
  CHECK(x11::UnitOf("Xft.dpi: 85") == 1 && x11::UnitOf("Xft.dpi: nonsense") == 1 && x11::UnitOf("NotXft.dpi: 144") == 1);
  const auto wire = [](bool big) {
    std::string s(1, char(big));
    s += std::string(3, '\0');
    const auto n4 = [&](uint32_t v) {
      for (int i = 0; i < 4; ++i) s += char(v >> (big ? 24 - 8 * i : 8 * i));
    };
    const auto head = [&](int type, const std::string& name) {
      s += char(type), s += '\0';
      s += big ? std::string{'\0', char(name.size())} : std::string{char(name.size()), '\0'};
      s += name + std::string((4 - name.size() % 4) % 4, '\0');
      n4(7);
    };
    n4(3), n4(4);
    head(1, "Net/ThemeName"), n4(6), s += std::string("Greybi") + std::string(2, '\0');
    head(2, "Some/Color"), n4(1), n4(2);
    head(0, "Gtk/EnableAnimations"), n4(0);
    head(0, "Xft/DPI"), n4(98304);
    return s;
  };
  for (const bool big : {false, true}) {
    int v = -1;
    const std::string s = wire(big);
    CHECK(x11::XSetting(s, "Gtk/EnableAnimations", &v) && v == 0);
    CHECK(x11::XSetting(s, "Xft/DPI", &v) && v == 98304);
    CHECK(!x11::XSetting(s, "Net/ThemeName", &v) && !x11::XSetting(s, "Other", &v));
    for (size_t n = 0; n < s.size(); ++n) x11::XSetting(s.substr(0, n), "Xft/DPI", &v);  // cut off anywhere: must not hurt
  }
  CHECK(x11::LooksLikeLocker("i3lock") && x11::LooksLikeLocker("XScreenSaver") && x11::LooksLikeLocker("kscreenlocker_greet"));
  CHECK(!x11::LooksLikeLocker("libreoffice-impress") && !x11::LooksLikeLocker("") && !x11::LooksLikeLocker("Block-breaker"));
}

void TestDevices() {
  printf("whose key and click\n");
  using x11::Whose;
  CHECK(x11::WhoseDevice("Freelight keyboard", 0x4672, 1) == Whose::Ours && x11::WhoseDevice("Freelight pointer", 0, 0) == Whose::Ours);
  CHECK(x11::WhoseDevice("SPOTLIGHT", 0x046D, 0xB503) == Whose::Remote || SourceOf(0x046D, 0xB503) == Source::Other);
  CHECK(x11::WhoseDevice("Logitech USB Receiver", 0x046D, 0xC548) == Whose::Remote);
  CHECK(x11::WhoseDevice("Logitech USB Receiver", 0x046D, 0xC53E) == Whose::Remote);
  CHECK(x11::WhoseDevice("Dell Keyboard", 0x413C, 0x2113) == Whose::Others && x11::WhoseDevice("Virtual core XTEST pointer", 0, 0) == Whose::Others);
  PointerReport r;
  CHECK(x11::PointerOf(1, true, &r) && r.leftDown && !r.leftUp && !r.wheel);
  CHECK(x11::PointerOf(1, false, &r) && r.leftUp && !r.leftDown);
  CHECK(x11::PointerOf(5, true, &r) && r.wheel && !x11::PointerOf(5, false, &r));
  CHECK(!x11::PointerOf(3, true, &r) && !x11::PointerOf(7, true, &r));
}

// -------------------------------------------------------------------------- the app
struct Remote : RemoteLink {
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
struct Remotes {
  Remote two, one;
  Files files;
};

#define SAY(...) (printf(__VA_ARGS__), puts(""), fflush(stdout))

struct Drive : Remotes, QtSession {
  Drive() : QtSession(two, one), input_(files.dev, files.sys) {
    one.connected = false;
    files.Plug("hidraw0", "0003:0000046D:0000C548", kKeyboard);
    files.Plug("hidraw1", "0003:0000046D:0000C548", kMouse);
  }
  ~Drive() override { End(); }
  using QtSession::AfterEvents;
  using QtSession::End;
  bool SeesMotion(Model) override { return true; }
  void StatusChanged() override {}
  void LiveChanged() override {}
  void DesktopGone(const char* why) override {
    SAY("gone: %s", why);
    QMetaObject::invokeMethod(&here_, [] { QCoreApplication::quit(); }, Qt::QueuedConnection);
  }
  void OtherKey(uint16_t vk, bool down) override {
    SAY("other key %02X %s", vk, down ? "down" : "up");
    QtSession::OtherKey(vk, down);
  }
  void OtherPointer(const PointerReport& r) override {
    SAY("other %s", r.wheel ? "wheel" : r.leftDown ? "press" : "release");
    QtSession::OtherPointer(r);
  }
  void ClockMoved(int x, int y) override {
    SAY("clock moved to %d %d", x, y);
    QtSession::ClockMoved(x, y);
  }
  void ScreensChanged() override {
    SAY("screens changed");
    QtSession::ScreensChanged();
  }
  void AbilitiesChanged() override {
    SAY("abilities changed");
    QtSession::AbilitiesChanged();
  }
  void SendNotice(const std::wstring&, const std::wstring&) override {}
  void StartDevices() override {
    StartSending();
    input_.Start([this](Source s, const PointerReport& r) { engine_.OnPointer(s, r); },
                 [this](Source s, uint16_t vk, bool down) { engine_.OnKey(s, vk, down); });
    heard_ = std::make_unique<QSocketNotifier>(input_.Fd(), QSocketNotifier::Read);
    QObject::connect(heard_.get(), &QSocketNotifier::activated, &here_, [this] { input_.Dispatch(); });
  }
  void StopDevices(bool) override {
    heard_.reset();
    input_.Stop();
    StopSending();
  }
  void ForgetButtons() override {}

  void Begin() {
    QtSession::Begin(StartDesktop(*this));
    engine_.ApplySettings();
    QObject::connect(QAbstractEventDispatcher::instance(), &QAbstractEventDispatcher::aboutToBlock, &here_, [this] { AfterEvents(); });
    keyboard = std::make_unique<Pen>(files.dev + "/hidraw0");
    mouse = std::make_unique<Pen>(files.dev + "/hidraw1");
    QObject::connect(&still, &QTimer::timeout, &here_, [this] { mouse->Say({2, 0, 0, 0, 0, 0, 0, 0, 0}); });
    still.setTimerType(Qt::PreciseTimer);
    SAY("ready: %s", desktop_->Name());
  }

  void Buttons(LPARAM buttons) { engine_.OnRemoteEvent(PE_BUTTONS | SPOTLIGHT_2 << 8, buttons); }
  void Command(const std::string& line) {
    const size_t space = line.find(' ');
    const std::string what = line.substr(0, space), arg = space == std::string::npos ? "" : line.substr(space + 1);
    KeyPrefs& k = s_.keys[SPOTLIGHT_2];
    if (what == "light") arg == "1" ? still.start(8) : still.stop();
    else if (what == "hard") Buttons(arg == "1" ? LPARAM(BTN_HARD) : 0), arg == "1" ? still.start(8) : still.stop();
    else if (what == "first") k.light = EffectFromKey(arg, Effect::Spotlight), engine_.ApplySettings();
    else if (what == "second") k.second = EffectFromKey(arg, Effect::Laser), engine_.ApplySettings();
    else if (what == "latch") engine_.Latch(EffectFromKey(arg, Effect::None));
    else if (what == "next" || what == "back") keyboard->Say({0, 0, uint8_t(what == "next" ? 0x4F : 0x50), 0, 0, 0, 0, 0}), keyboard->Say({0, 0, 0, 0, 0, 0, 0, 0});
    else if (what == "look") {
      const int v = atoi(arg.substr(arg.find('=') + 1).c_str());
      if (arg[0] == 'd') s_.dimPercent = v;
      if (arg[0] == 'z') s_.zoomTenths = v;
      if (arg[0] == 's') s_.steady = v;
      if (arg[0] == 'f') s_.lensForm = s_.spotForm = v > 0, s_.lensRatio = s_.spotRatio = v;
      if (arg[0] == 'r') s_.lensRadius = s_.spotRadius = v;
      engine_.ApplySettings();
    } else if (what == "clock") {
      s_.timerOn = arg == "1", s_.ownScreen = arg == "1";
      engine_.ApplySettings();
      if (engine_.TimerRunning() != (arg == "1")) engine_.ToggleTimer();
    } else if (what == "say") Toast(QString::fromStdString(arg).toStdWString());
    else if (what == "middle") Recenter();
    else if (what == "click") MouseClick();
    else if (what == "page") SendChord(VK_NEXT);
    else if (what == "sleep") FallAsleep();
    else if (what == "crash") abort();
    else if (what == "quit") QCoreApplication::quit();
    else if (what == "state") State();
  }
  void State() {
    double x = -1, y = -1;
    desktop_->Pointer(&x, &y);
    const Abilities can = desktop_->Can();
    SAY("state effect=%s latched=%s ink=%d show=%d open=%d front=%d pan=%d pointer=%g,%g draws=%d lens=%d sees=%d esc=%d paging=%d animations=%d timer=%d",
        EffectKey(Shown()), EffectKey(engine_.Latched()), HasInk(), PresentationRunning(), ShowOpen(), ShowInFront(), CanPan(), x, y, can.draws, can.lens,
        can.sees, int(can.esc), can.paging, AnimationsOn(), engine_.TimerRunning());
    for (const DisplayBox& s : desktop_->Screens()) SAY("screen %gx%g+%g+%g main=%d builtin=%d mirrored=%d", s.w, s.h, s.x, s.y, s.main, s.builtin, s.mirrored);
    for (const WindowInfo& w : desktop_->Windows())
      SAY("window %s %gx%g+%g+%g focused=%d fullscreen=%d own=%d pid=%d title=%s", w.app.c_str(), w.w, w.h, w.x, w.y, w.focused, w.fullscreen, w.own, w.pid, w.title.c_str());
    SAY("end");
  }

  LinuxInput input_;
  std::unique_ptr<QSocketNotifier> heard_;
  std::unique_ptr<Pen> keyboard, mouse;
  QTimer still;
};

int RunDrive(int argc, char** argv) {
  QApplication a(argc, argv);
  a.setQuitOnLastWindowClosed(false);
  LogInit();
  Drive d;
  d.Begin();
  std::string rest;
  fcntl(0, F_SETFL, O_NONBLOCK);
  QSocketNotifier in(0, QSocketNotifier::Read);
  QObject::connect(&in, &QSocketNotifier::activated, &a, [&] {
    char b[500];
    const ssize_t n = read(0, b, sizeof b);
    if (n == 0) in.setEnabled(false), a.quit();
    if (n > 0) rest.append(b, size_t(n));
    for (size_t end; (end = rest.find('\n')) != std::string::npos; rest.erase(0, end + 1)) d.Command(rest.substr(0, end));
  });
  const int r = a.exec();
  d.End();
  SAY("over");
  return r;
}

class Other : public QWidget {
 public:
  int n = 0;
  bool slide = false, presenter = false;
  void paintEvent(QPaintEvent* e) override {
    QPainter p(this);
    p.setClipRegion(e->region());
    if (slide) return PaintSlide(p, rect());
    if (presenter) return PaintPresenter(p, rect());
    p.fillRect(rect(), QColor(200, 200, 200));
    for (int y = 0; y < height(); y += 40)
      for (int x = (y / 40 % 2) * 40; x < width(); x += 80) p.fillRect(x, y, 40, 40, QColor(120, 170, 220));
    if (n) p.fillRect(100 + n % 60 * 10, 100, 60, 60, Qt::red);
  }
  void mousePressEvent(QMouseEvent* e) override { SAY("got click %d at %d,%d", int(e->button()), int(e->globalPosition().x()), int(e->globalPosition().y())); }
  void mouseReleaseEvent(QMouseEvent*) override { SAY("got release"); }
  void wheelEvent(QWheelEvent*) override { SAY("got wheel"); }
  void keyPressEvent(QKeyEvent* e) override { SAY("got key %x", e->key()); }
};

int RunOther(int argc, char** argv) {
  QApplication a(argc, argv);
  a.setApplicationName(argc > 2 ? argv[2] : "other");
  const QStringList all = a.arguments();
  int w = 800, h = 600, x = 0, y = 0;
  if (argc > 3) sscanf(argv[3], "%dx%d+%d+%d", &w, &h, &x, &y);
  Other o;
  o.slide = all.contains("slide"), o.presenter = all.contains("presenter");
  if (all.contains("locker") || all.contains("wall")) o.setWindowFlags(Qt::X11BypassWindowManagerHint | Qt::FramelessWindowHint);
  o.setGeometry(x, y, w, h);
  QTimer t;
  if (all.contains("moving")) QObject::connect(&t, &QTimer::timeout, &o, [&o] { ++o.n, o.update(QRect(100, 100, 700, 60)); }), t.start(33);
  if (all.contains("locker")) QObject::connect(&t, &QTimer::timeout, &o, [&o] { o.raise(); }), t.start(50);
  all.contains("full") ? o.showFullScreen() : o.show();
  if (all.contains("wall")) o.lower();
  SAY("there");
  return a.exec();
}

int RunDevices() {
  std::vector<uint16_t> keys;
  for (uint16_t k = 1; k < 120; ++k) keys.push_back(k);
  const std::vector<uint16_t> buttons{BTN_LEFT, BTN_RIGHT, BTN_MIDDLE}, motions{REL_X, REL_Y, REL_WHEEL};
  VirtualDevice k, m, rk, rm;
  if (!k.Open("Somebody's Keyboard", 0x2113, keys, {}, 0x413C) || !m.Open("Somebody's Mouse", 0x301A, buttons, motions, 0x413C) ||
      !rk.Open("Logitech USB Receiver", 0xC548, keys, {}, 0x046D) || !rm.Open("Logitech USB Receiver Mouse", 0xC548, buttons, motions, 0x046D))
    return perror("uinput"), 1;
  SAY("there: %s %s %s %s", k.Node().c_str(), m.Node().c_str(), rk.Node().c_str(), rm.Node().c_str());
  char line[100];
  while (fgets(line, sizeof line, stdin)) {
    char what[20] = {};
    int a = 0, b = 0;
    if (sscanf(line, "%19s %d %d", what, &a, &b) < 1) continue;
    const bool remote = what[0] == 'r';
    const std::string w = what + remote;
    VirtualDevice &keyboard = remote ? rk : k, &mouse = remote ? rm : m;
    if (w == "move") mouse.Send({{{EV_REL, REL_X, a}, {EV_REL, REL_Y, b}}});
    if (w == "wheel") mouse.Send({{{EV_REL, REL_WHEEL, a}}});
    for (const int down : {1, 0}) {
      if (w == "key") keyboard.Send({{{EV_KEY, uint16_t(a), down}}});
      if (w == "click") mouse.Send({{{EV_KEY, BTN_LEFT, down}}});
      usleep(40000);
    }
  }
  return 0;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc > 1 && !strcmp(argv[1], "--show")) return RunOther(argc, argv);
  if (argc > 1 && !strcmp(argv[1], "--drive")) return RunDrive(argc, argv);
  if (argc > 1 && !strcmp(argv[1], "--devices")) return RunDevices();
  TestRaise();
  TestPanels();
  TestSettings();
  TestDevices();
  printf(g_failures ? "\n%d FAILED\n" : "\nall good\n", g_failures);
  return g_failures != 0;
}
