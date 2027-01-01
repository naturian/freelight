// SPDX-License-Identifier: MIT
// Linux: the app's side of the extension for GNOME. Without arguments: what is sent and understood, without a bus. The rest needs a GNOME
// Shell and is used by tests/nested/gnome.sh:
//   test_qt_gnome drive      the whole app but for the remote, whose reports are made up. Commands come as lines on standard input
//   test_qt_gnome compare BEFORE AFTER SCALE X Y EFFECT [NAME=NUMBER ...]
//                            is AFTER the picture BEFORE with what X11 and KDE would draw over it? Says how far they differ
//   test_qt_gnome port FILE STEADY.JS
//                            writes a script that does with the extension's steady.js what src/hand.h has done, and says how far they differ.
//                            Without arguments this is run, too, if there is gjs or node
//   test_qt_gnome window APP SCREEN|- TITLE [slide|presenter: see fake_slide.h]
//                            plays another program, full-screen on that screen, and says which clicks and keys it gets
#include <QtCore/QAbstractEventDispatcher>
#include <QtCore/QCoreApplication>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QProcess>
#include <QtCore/QSocketNotifier>
#include <QtCore/QStandardPaths>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtGui/QGuiApplication>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QRasterWindow>
#include <QtGui/QScreen>

#include <iostream>
#include <random>

#include "../linux/input_linux.h"
#include "../qt/canvas.h"
#include "../qt/desktop_gnome.h"
#include "../qt/notes_qt.h"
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

namespace {

// -------------------------------------------------------------------------- without a bus
void TestWords() {
  printf("what is sent and understood\n");
  const auto screens = GnomeDesktop::ScreensFrom(
      R"([{"x":0,"y":0,"w":1280,"h":720,"scale":1.5,"perUnit":1.5,"main":true,"area":[0,32,1280,688]},
          {"x":1280,"y":0,"w":1920,"h":1080,"scale":2,"perUnit":1,"main":false,"area":[1280,0,1920,1080]},{"w":0}])");
  CHECK(screens.size() == 2 && screens[0].main && !screens[1].main && screens[1].x == 1280 && screens[0].area[1] == 32 && screens[1].perUnit == 1);
  CHECK(GnomeDesktop::ScreensFrom("[{\"w\":").empty() && GnomeDesktop::ScreensFrom("{}").empty());
  const auto windows = GnomeDesktop::WindowsFrom(
      QString(R"([{"app":"firefox","title":"A – Google Präsentationen","x":1,"y":2,"w":3,"h":4,"pid":%1,"focused":true,"fullscreen":false},{}])").arg(getpid()));
  CHECK(windows.size() == 2 && windows[0].own && windows[0].focused && !windows[0].fullscreen && windows[0].h == 4 && !windows[1].own);
  CHECK(InFront(windows) == ShowApp::GoogleSlides);

  // The sizes are those of the other systems, for each screen in its own pixels.
  const OverlayParams p = OverlayParams::From(Settings());
  const QJsonObject look = GnomeDesktop::LookFor(p, screens);
  const QJsonArray places = look["places"].toArray();
  OverlayParams wide = p;
  wide.lensForm = int(Form::Angular);
  CHECK(GnomeDesktop::LookFor(wide, screens)["places"].toArray()[0].toObject()["glass"].toArray()[1].toInt() == LensFor(wide, float(screens[0].scale)).glass.halfH);
  CHECK(places.size() == 2);
  for (int i = 0; i < 2; ++i) {
    const float unit = float(screens[size_t(i)].scale);
    const QJsonObject o = places[i].toObject();
    const HoleShape spot = HoleFor(p, false, unit), square = HoleFor(p, true, unit);
    CHECK(o["spot"].toArray() == QJsonArray({spot.halfW, spot.halfH, spot.corner, spot.feather}));
    CHECK(o["square"].toArray() == QJsonArray({square.halfW, square.halfH, square.corner, square.feather}));
    CHECK(o["lens"].toArray()[0].toInt() == LensFor(p, unit).glass.halfW && o["laser"].toObject()["side"].toInt() == DotFor(p, false, unit).Side());
    CHECK(o["ink"].toObject()["half"].toDouble() == p.penWidth * unit / 2 && uint32_t(o["ink"].toObject()["rgb"].toDouble()) == p.penColor);
  }
  CHECK(look["dim"].toInt() == DimAlpha(p) && look["zoom"].toDouble() == 2.5 && look["steady"].toInt() == p.steady);

  GnomeDesktop without;  // before the start, and where there is no bus: nothing works, nothing breaks
  Abilities none;
  none.live = true;  // it would be
  CHECK(without.Can() == none && without.Notes().empty() && !without.HasInk());
  without.SetEffect(Effect::Laser);
  without.ClearInk();
  bool done = false;
  without.TakeEsc(true, [&done] { done = true; });
  CHECK(done);
  double x, y;
  CHECK(!without.Pointer(&x, &y));
}

// A hand on two screens, with every effect at every level: each frame with what goes into it and what has to come out.
QByteArray PortScript(const QString& js) {
  QFile steady(js);
  if (!steady.open(QIODevice::ReadOnly)) return {};
  struct {
    double x, w, h, perUnit;
  } const screens[] = {{0, 1280, 720, 1.5}, {1280, 1920, 1080, 1}};
  QJsonArray frames;
  Hand hand;
  std::mt19937 r(3);
  const auto any = [&](int n) { return int(r() % unsigned(n)); };
  double now = 1000, x = 640, y = 360, vx = 0, vy = 0;
  int level = 2;
  Effect e = Effect::None;
  for (int i = 0; i < 6000; ++i) {
    now += any(60) ? 5 + any(12) : any(3000);
    if (!any(80)) e = Effect(any(int(Effect::Count)));
    if (!any(200)) level = any(4);
    if (!any(30)) vx = any(3) ? 0 : any(80) - 40, vy = any(3) ? 0 : any(40) - 20;
    if (!any(300)) x = any(3200), y = any(700);
    std::vector<Hand::Point> way;
    for (int k = e == Effect::Draw ? any(4) : 0; k >= 0; --k) {
      x = Clamp(x + vx, 0., 3199.), y = Clamp(y + vy, 0., 719.);
      way.push_back({x + any(9) / 2., y + any(9) / 2.});
    }
    const Hand::Point pointer = way.back();
    way.pop_back();
    QJsonArray given, out;
    for (const auto& p : way) given.append(QJsonArray{p.x, p.y});
    const double height = screens[pointer.x >= 1280].h;
    for (const auto& p : hand.Frame(now, e, level, height, way, pointer)) out.append(p.x), out.append(p.y);
    const int on = hand.At().x >= 1280;
    const auto& s = screens[on];
    const Hand::Point px = hand.Pixel(on, [&s](Hand::Point p) { return Hand::Point{(p.x - s.x) * s.perUnit, p.y * s.perUnit}; });
    frames.append(QJsonArray{now, EffectKey(e), level, height, given, QJsonArray{pointer.x, pointer.y}, out, on, px.x, px.y, hand.Settling()});
  }
  return steady.readAll() + "\nconst FRAMES = " + QJsonDocument(frames).toJson(QJsonDocument::Compact) + R"(;
const hand = new Hand(), point = ([x, y]) => ({x, y});
let most = 0, wrong = 0;
for (const [now, effect, level, height, way, pointer, out, on, px, py, settling] of FRAMES) {
  const is = hand.frame(now, effect, level, height, way.map(point), point(pointer)).flatMap(({x, y}) => [x, y]);
  wrong += is.length !== out.length;
  most = is.reduce((m, v, i) => Math.max(m, Math.abs(v - out[i])), most);
  const x0 = on ? 1280 : 0, perUnit = on ? 1 : 1.5, pixel = hand.pixel(on, ({x, y}) => [(x - x0) * perUnit, y * perUnit]);
  wrong += pixel[0] !== px || pixel[1] !== py || hand.settling !== settling;
}
export const result = `${FRAMES.length} frames, ${wrong} wrong, ${most < 1e-6 ? 'the same' : `differs by ${most}`}`;
(globalThis.print ?? console.log)(result);
)";
}

int WritePort(const QString& name, const QString& js) {
  QFile f(name);
  const QByteArray script = PortScript(js);
  return script.isEmpty() || !f.open(QIODevice::WriteOnly) || f.write(script) != script.size();
}

void TestPort() {
  printf("the stabilizer of the extension\n");
  const QString gjs = QStandardPaths::findExecutable("gjs"), node = QStandardPaths::findExecutable("node");
  QTemporaryDir dir;
  const QString script = dir.filePath("port.mjs");
  CHECK(WritePort(script, QFileInfo(__FILE__).path() + "/../linux/gnome-extension/steady.js") == 0);
  if (gjs.isEmpty() && node.isEmpty()) return void(printf("  neither gjs nor node here: not compared with ours\n"));
  QProcess p;
  p.start(gjs.isEmpty() ? node : gjs, gjs.isEmpty() ? QStringList{script} : QStringList{"-m", script});
  p.waitForFinished();
  const QByteArray said = p.readAllStandardOutput().trimmed();
  printf("  %s%s\n", said.constData(), p.readAllStandardError().constData());
  CHECK(said == "6000 frames, 0 wrong, the same");
}

// -------------------------------------------------------------------------- two pictures
int Compare(const QStringList& a) {
  QImage before(a[0]), after(a[1]);
  if (before.isNull() || before.size() != after.size()) return printf("no pictures, or not of the same size\n"), 1;
  // wide=1920: only the screen on the left.
  for (const QString& o : a.mid(6))
    if (o.startsWith("wide=")) before = before.copy(0, 0, o.mid(5).toInt(), before.height()), after = after.copy(0, 0, o.mid(5).toInt(), after.height());
  before = before.convertToFormat(QImage::Format_ARGB32_Premultiplied), after = after.convertToFormat(QImage::Format_ARGB32_Premultiplied);
  const double scale = a[2].toDouble();
  OverlayParams p = OverlayParams::From(Settings());
  int drawn = 0;
  double units = 1 / scale;  // of the stage for each pixel
  long few = -1, enough = 0;
  QString save;
  Area area = Area::None;
  for (const QString& o : a.mid(6)) {
    const QString name = o.section('=', 0, 0), value = o.section('=', 1);
    if (name == "spot") p.spotRadius = value.toInt();
    if (name == "square") p.squareWidth = value.toInt();
    if (name == "soft") p.softness = value.toInt();
    if (name == "dim") p.dimPercent = value.toInt();
    if (name == "lens") p.lensRadius = value.toInt();
    if (name == "ratio") p.spotForm = p.lensForm = int(Form::Angular), p.spotRatio = p.lensRatio = value.toInt();
    if (name == "zoom") p.zoomTenths = value.toInt();
    if (name == "pen") p.penWidth = value.toInt();
    if (name == "units") units = value.toDouble();
    if (name == "few") few = value.toLong();
    if (name == "much") enough = value.toLong();
    if (name == "stroke") drawn = value.toInt();
    if (name == "save") save = value;
    if (name == "area") area = Area::Drag;
  }
  Canvas c;
  Canvas::Place place;
  place.w = before.width() * units, place.h = before.height() * units, place.size = before.size(), place.unit = scale;
  c.SetPlaces({place});
  c.SetLook(p);
  c.SetArea(area);
  c.SetEffect(EffectFromKey(a[5].toStdString(), Effect::None));
  double x = a[3].toDouble(), y = a[4].toDouble(), now = 1000;
  for (int i = 0; i < 40; ++i) {
    // As the test moves the pen: `stroke` steps of 20, 10.
    const double at = std::max(0, drawn - i);
    c.Frame(now += 16, {x - at * 20, y - at * 10});
    int where, number;
    if (c.WantsPicture(&where, &number)) c.PictureCame(number, before);
  }
  QImage want = before.copy();
  QImage top(before.size(), QImage::Format_ARGB32_Premultiplied);
  c.Paint(0, QRect(QPoint(), top.size()), reinterpret_cast<uint32_t*>(top.bits()), top.width());
  long more = 0, much = 0;
  int most = 0;
  QPoint worst;
  QImage show(before.size(), QImage::Format_RGB32);
  for (int iy = 0; iy < top.height(); ++iy)
    for (int ix = 0; ix < top.width(); ++ix) {
      const uint32_t w = Over(top.pixel(ix, iy), before.pixel(ix, iy)), is = after.pixel(ix, iy);
      want.setPixel(ix, iy, w);
      int d = 0;
      for (int s = 0; s < 24; s += 8) d = std::max(d, std::abs(int((w >> s) & 255) - int((is >> s) & 255)));
      more += d > 2, much += d > 24;
      if (d > most) most = d, worst = {ix, iy};
      show.setPixel(ix, iy, qRgb(std::min(255, d * 8), std::min(255, d * 8), std::min(255, d * 8)));
    }
  if (!save.isEmpty()) want.save(save + "-want.png"), show.save(save + "-differ.png");
  if (few >= 0) printf(more <= few && much <= enough ? "as wanted: " : "not as wanted: ");
  printf("most %d at %d,%d; more than 2: %ld pixels, more than 24: %ld\n", most, worst.x(), worst.y(), more, much);
  return 0;
}

// -------------------------------------------------------------------------- somebody else's program
class Show : public QRasterWindow {
 public:
  QString other;

 private:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    if (other == "slide") return PaintSlide(p, QRect(QPoint(), size()));
    if (other == "presenter") return PaintPresenter(p, QRect(QPoint(), size()));
    p.fillRect(QRect(QPoint(), size()), QColor(0xF4, 0xF4, 0xF0));
    for (int y = 0; y * 60 < height(); ++y)
      for (int x = 0; x * 80 < width(); ++x)
        if ((x + y) % 2) p.fillRect(x * 80, y * 60, 80, 60, QColor(40 + x * 7 % 200, 80 + y * 11 % 160, 200));
    p.setPen(Qt::black);
    p.setFont(QFont("DejaVu Sans", 14));
    for (int y = 0; y * 60 < height(); ++y) p.drawText(20, y * 60 + 38, QString("Zeile %1 – The quick brown fox jumps over the lazy dog. 0123456789").arg(y));
  }
  void mousePressEvent(QMouseEvent* e) override { Say("press", e->position()); }
  void mouseReleaseEvent(QMouseEvent* e) override { Say("release", e->position()); }
  void mouseMoveEvent(QMouseEvent* e) override { Say("move", e->position()); }
  void keyPressEvent(QKeyEvent* e) override { printf("key %x\n", e->key()), fflush(stdout); }
  void keyReleaseEvent(QKeyEvent* e) override { printf("letgo %x\n", e->key()), fflush(stdout); }
  static void Say(const char* what, QPointF p) { printf("%s %.0f,%.0f\n", what, p.x(), p.y()), fflush(stdout); }
};

int Play(QGuiApplication& app) {
  const QStringList a = app.arguments();
  QGuiApplication::setDesktopFileName(a.value(2));
  Show w;
  w.setTitle(a.value(4));
  w.other = a.value(5);
  w.resize(700, 400);
  if (a.value(3) == "-") {
    w.show();
  } else {
    w.setScreen(app.screens().value(a.value(3).toInt()));
    w.showFullScreen();
  }
  return app.exec();
}

// -------------------------------------------------------------------------- the app in a real GNOME Shell
struct Link : RemoteLink {
  void Configure(const Config&) override {}
  void PlayHaptic(uint8_t) override {}
  void PlayAlarm(int, bool) override {}
  void StopAlarm() override {}
  void Rescan() override {}
  void Reconfigure() override {}
  void Activity() override {}
  bool there = true;
  bool Connected() const override { return there; }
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

// Time, timers, the bus and the desktop are real. The remote is made up, and keys and clicks are only written down.
class Driven : Links, public QtSession {
 public:
  Driven() : QtSession(two, one), input_(files.dev, files.sys) {
    one.there = false;
    files.Plug("hidraw1", "0003:0000046D:0000C548", kMouse);
    Begin(StartDesktop(*this));
    mouse_ = std::make_unique<Pen>(files.dev + "/hidraw1");
    engine_.ApplySettings();
    QObject::connect(QAbstractEventDispatcher::instance(), &QAbstractEventDispatcher::aboutToBlock, &here_, [this] { AfterEvents(); });
    in_ = std::make_unique<QSocketNotifier>(0, QSocketNotifier::Read);
    QObject::connect(in_.get(), &QSocketNotifier::activated, &here_, [this] { Read(); });
    auto* t = new QTimer(&here_);  // the receiver goes on for as long as the button is held
    t->setTimerType(Qt::PreciseTimer);
    QObject::connect(t, &QTimer::timeout, &here_, [this] {
      if (Now() < holdUntil_) mouse_->Say({2, 0, 0, 1, 0, 1, 0, 0, 0}), input_.Dispatch();
    });
    t->start(8);
    Say("ready");
  }
  ~Driven() override { End(); }

 private:
  static void Say(const std::string& s) { std::cout << s << std::endl; }
  void Read() {
    char c;
    if (read(0, &c, 1) != 1) return QCoreApplication::quit();
    if (c != '\n') return line_.push_back(c);
    const std::string line = std::exchange(line_, "");
    const size_t gap = line.find(' ');
    Do(line.substr(0, gap), gap == std::string::npos ? "" : line.substr(gap + 1));
    Say("done");
  }
  void Do(const std::string& what, const std::string& with) {
    Settings& s = engine_.Prefs();
    if (what == "hold") holdUntil_ = Now() + atof(with.c_str());                // the light press, by its motion
    if (what == "light") s.keys[SPOTLIGHT_2].light = EffectFromKey(with, Effect::None), engine_.PrefsChanged();
    if (what == "latch") engine_.Latch(EffectFromKey(with, Effect::None));      // as from the settings
    if (what == "keep") KeepInShow(with == "on");
    if (what == "area") SetArea(with == "drag" ? Area::Drag : with == "stay" ? Area::Stay : Area::None);
    if (what == "show") SetEffect(EffectFromKey(with, Effect::None)), HideCursor(with != "none");  // past the engine: no message
    if (what == "message") Toast(Widen(with));
    if (what == "wipe") QtSession::ClearInk();
    if (what == "pan") Say(CanPan() ? "pan yes" : "pan no");
    if (what == "centre") Recenter();
    if (what == "click") MouseClick();
    if (what == "end") SendChord(VK_ESCAPE);
    if (what == "timer") engine_.ToggleTimer();
    if (what == "sleep") FallAsleep();
    if (what == "press")
      for (const Note& n : Notes())
        if (n.press) n.press();
    if (what == "look") {
      int v = 0;
      char name[32] = "";
      sscanf(with.c_str(), "%31s %d", name, &v);
      const std::string n = name;
      (n == "spot" ? s.spotRadius : n == "soft" ? s.softness : n == "dim" ? s.dimPercent : n == "square" ? s.squareWidth : n == "lens" ? s.lensRadius
       : n == "spotform" ? s.spotForm : n == "lensform" ? s.lensForm : n == "spotratio" ? s.spotRatio : n == "lensratio" ? s.lensRatio : n == "zoom" ? s.zoomTenths : n == "pen" ? s.penWidth : n == "steady" ? s.steady : s.laserSize) = v;
      engine_.PrefsChanged();
    }
    if (what == "crash") _exit(3);
    if (what == "quit") QCoreApplication::quit();
    if (what == "notes")
      for (const Note& n : Notes()) Say("note " + std::string(n.todo ? "! " : "- ") + Narrow(n.text) + (n.button.empty() ? "" : " [" + Narrow(n.button) + "]"));
    if (what == "state") {
      const Abilities a = desktop_->Can();
      Say(std::string("can") + (a.draws ? " draws" : "") + (a.lens ? " lens" : "") + (a.sees ? " sees" : "") + (a.places ? " places" : "") +
          (a.esc == Abilities::TakesEsc ? " esc" : "") + (desktop_->AnimationsOn() ? " animations" : ""));
      for (const DisplayBox& b : desktop_->Screens())
        printf("screen %.0f,%.0f %.0fx%.0f%s%s%s\n", b.x, b.y, b.w, b.h, b.main ? " main" : "", b.builtin ? " laptop" : "", b.mirrored ? " mirrored" : "");
      for (const WindowInfo& w : desktop_->Windows())
        printf("window %s %.0f,%.0f %.0fx%.0f%s%s%s [%s]\n", w.app.c_str(), w.x, w.y, w.w, w.h, w.fullscreen ? " full" : "", w.focused ? " focused" : "",
               w.own ? " own" : "", w.title.c_str());
      double x = -1, y = -1;
      desktop_->Pointer(&x, &y);
      const ShowState show = FindShow(desktop_->Windows(), desktop_->Screens());
      printf("show%s%s%s screen %d pointer %.1f,%.1f effect %s%s%s\n", show.running ? " running" : "", show.open ? " open" : "", show.inFront ? " infront" : "",
             show.screen, x, y, EffectKey(Shown()), HasInk() ? " ink" : "", engine_.TimerRunning() ? " timer" : "");
      fflush(stdout);
    }
  }

  // The rest of the app.
  void StatusChanged() override {}
  void LiveChanged() override {}
  void SendNotice(const std::wstring& t, const std::wstring&) override { Say("notice " + Narrow(t)); }
  bool SeesMotion(Model) override { return true; }
  void DesktopGone(const char*) override { QCoreApplication::quit(); }
  bool Ready() const override { return true; }
  void Press(uint16_t chord, ShowApp) override { Say("key " + std::to_string(chord)); }
  void Click() override { Say("click"); }
  void Button(bool down) override { Say(down ? "down" : "up"); }
  void Move(int, int) override {}
  void Wheel(int) override { Say("wheel"); }
  void StartDevices() override {
    input_.Start([this](Source s, const PointerReport& r) { engine_.OnPointer(s, r); }, [this](Source s, uint16_t vk, bool down) { engine_.OnKey(s, vk, down); });
  }
  void StopDevices(bool) override { input_.Stop(); }
  void ForgetButtons() override {}

  LinuxInput input_;
  std::unique_ptr<Pen> mouse_;
  std::unique_ptr<QSocketNotifier> in_;
  std::string line_;
  double holdUntil_ = 0;
};

}  // namespace

int main(int argc, char** argv) {
  const std::string what = argc > 1 ? argv[1] : "";
  if (what == "drive" || what == "window") {
    QGuiApplication app(argc, argv);
    if (what == "window") return Play(app);
    LogInit();
    Driven d;
    return app.exec();
  }
  QCoreApplication app(argc, argv);
  if (what == "compare") return Compare(app.arguments().mid(2));
  if (what == "port") return argc > 3 ? WritePort(argv[2], argv[3]) : 1;
  TestWords();
  TestPort();
  printf(g_failures ? "%d FAILURES\n" : "all good\n", g_failures);
  return g_failures ? 1 : 0;
}
