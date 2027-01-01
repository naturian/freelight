// SPDX-License-Identifier: MIT
#include "desktop_gnome.h"

#include <unistd.h>

#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QTimer>
#include <QtDBus/QDBusArgument>
#include <QtDBus/QDBusConnectionInterface>
#include <QtDBus/QDBusPendingCallWatcher>
#include <QtDBus/QDBusServiceWatcher>
#include <QtDBus/QDBusVariant>

#include <utility>

#include "../src/overlay_look.h"
#include "../src/slide_watch.h"
#include "notes_qt.h"
#include "signs.h"

namespace {
const QString kName = "io.github.naturian.Freelight.Shell", kPath = "/io/github/naturian/Freelight/Shell",
              kIface = "io.github.naturian.Freelight.Shell1", kUuid = "freelight@naturian.github.io";
const QString kShell = "org.gnome.Shell", kShellPath = "/org/gnome/Shell", kExtensions = "org.gnome.Shell.Extensions",
              kProperties = "org.freedesktop.DBus.Properties";
constexpr char kCode[] = FREELIGHT_EXTENSION;  // the extension that comes with this Freelight, see CODE in extension.js. An older one still has to do
constexpr int kStart = 800;        // ms, while nothing is shown yet
constexpr int kPointer = 100;      // ... in the middle of everything
constexpr int kLimit = 5000;       // ... when nobody waits
constexpr int kAgain = 5000;       // ... until we ask for Esc once more, if somebody else has it
constexpr int kTries = 5;          // to say hello, one a second. After that it is no matter of a moment any more:
constexpr int kLater = 10000;      // ms, until the next one
constexpr int kBack = 1500;        // GNOME switches it off and on again: that is no reason to complain

QString Json(const QJsonObject& o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }
QJsonObject Object(const QString& json) { return QJsonDocument::fromJson(json.toUtf8()).object(); }
QJsonArray List(const QString& json) { return QJsonDocument::fromJson(json.toUtf8()).array(); }
QString Text(const QJsonValue& v) { return QString::fromUtf8(QJsonDocument(v.toArray()).toJson(QJsonDocument::Compact)); }

QDBusMessage To(const QString& service, const QString& path, const QString& iface, const QString& method, const QVariantList& args = {}) {
  QDBusMessage m = QDBusMessage::createMethodCall(service, path, iface, method);
  m.setAutoStartService(false);
  m.setArguments(args);
  return m;
}
QString First(const QDBusMessage& m) { return m.arguments().value(0).toString(); }

// GNOME looks for new extensions only when it starts.
bool Installed() {
  const QString home = qEnvironmentVariable("XDG_DATA_HOME"), all = qEnvironmentVariable("XDG_DATA_DIRS");
  QStringList dirs = (all.isEmpty() ? QString("/usr/local/share:/usr/share") : all).split(':', Qt::SkipEmptyParts);
  dirs.prepend(home.isEmpty() ? QDir::homePath() + "/.local/share" : home);
  for (const QString& d : dirs)
    if (QFileInfo::exists(d + "/gnome-shell/extensions/" + kUuid + "/metadata.json")) return true;
  return false;
}

const char* AreaKey(Area a) { return a == Area::Drag ? "drag" : a == Area::Stay ? "stay" : "none"; }

QJsonArray Hole(const HoleShape& h) { return {h.halfW, h.halfH, h.corner, h.feather}; }
QJsonObject Dot(const DotShape& d) {
  return {{"radius", d.radius}, {"halo", d.Halo()}, {"side", d.Side()}, {"glow", d.glow}, {"rgb", double(d.rgb)}};
}

// Where the clock may be, in pixels of the screen.
QRect AreaOf(const GnomeDesktop::Screen& s) {
  const auto px = [&s](double units) { return int(std::lround(units * s.perUnit)); };
  return {px(s.area[0] - s.x), px(s.area[1] - s.y), px(s.area[2]), px(s.area[3])};
}
}  // namespace

// -------------------------------------------------------------------------- what is said and understood
QJsonObject GnomeDesktop::LookFor(const OverlayParams& p, const std::vector<Screen>& screens) {
  QJsonArray places;
  for (const Screen& s : screens) {
    const float unit = float(s.scale);
    const LensShape lens = LensFor(p, unit);
    const AreaLook area = AreaLookFor(p, unit);
    places.append(QJsonObject{{"spot", Hole(HoleFor(p, false, unit))},
                              {"square", Hole(HoleFor(p, true, unit))},
                              {"area", QJsonArray{area.least, area.corner, area.feather}},
                              {"laser", Dot(DotFor(p, false, unit))},
                              {"tip", Dot(DotFor(p, true, unit))},
                              {"lens", QJsonArray{lens.glass.halfW, lens.ring, lens.shadow}},
                              {"glass", QJsonArray{lens.glass.halfW, lens.glass.halfH, lens.glass.corner}},
                              {"ink", QJsonObject{{"half", p.penWidth * s.scale * 0.5}, {"rgb", double(p.penColor)}}}});
  }
  return {{"places", places},
          {"dim", DimAlpha(p)},
          {"zoom", std::max(p.zoomTenths / 10., 1.)},
          {"steady", p.steady},
          {"fadeIn", kFadeInMs},
          {"fadeOut", kFadeOutMs},
          {"toast", QJsonObject{{"ms", signs::kToastMs},
                                {"size", signs::kToastText},
                                {"padX", signs::kToastPadX},
                                {"padY", signs::kToastPadY},
                                {"above", signs::kToastAbove},
                                {"widest", signs::kToastWidest},
                                {"corner", signs::kToastCorner},
                                {"back", double(signs::kToastBack)},
                                {"fore", double(signs::kToastFore)}}}};
}

std::vector<GnomeDesktop::Screen> GnomeDesktop::ScreensFrom(const QString& json) {
  std::vector<Screen> all;
  for (const QJsonValue& v : List(json)) {
    const QJsonObject o = v.toObject();
    Screen s;
    s.x = o["x"].toDouble(), s.y = o["y"].toDouble(), s.w = o["w"].toDouble(), s.h = o["h"].toDouble();
    s.scale = Clamp(o["scale"].toDouble(1), 0.5, 8.), s.perUnit = Clamp(o["perUnit"].toDouble(1), 0.5, 8.);
    s.main = o["main"].toBool();
    const QJsonArray a = o["area"].toArray();
    for (int i = 0; i < 4; ++i) s.area[i] = a.at(i).toDouble();
    if (s.w > 0 && s.h > 0) all.push_back(s);
  }
  return all;
}

std::vector<WindowInfo> GnomeDesktop::WindowsFrom(const QString& json) {
  std::vector<WindowInfo> all;
  for (const QJsonValue& v : List(json)) {
    const QJsonObject o = v.toObject();
    WindowInfo w;
    w.app = o["app"].toString().toStdString();
    w.title = o["title"].toString().toStdString();
    w.x = o["x"].toDouble(), w.y = o["y"].toDouble(), w.w = o["w"].toDouble(), w.h = o["h"].toDouble();
    w.pid = o["pid"].toInt();
    w.focused = o["focused"].toBool();
    w.fullscreen = o["fullscreen"].toBool();
    w.own = w.pid == getpid();
    all.push_back(std::move(w));
  }
  return all;
}

// -------------------------------------------------------------------------- there and gone
GnomeDesktop::GnomeDesktop() : bus_(QDBusConnection::sessionBus()) {}

bool GnomeDesktop::Start(DesktopHost& host) {
  if (!bus_.isConnected()) return false;
  host_ = &host;
  auto* watcher = new QDBusServiceWatcher(kName, bus_, QDBusServiceWatcher::WatchForOwnerChange, this);
  watcher->addWatchedService(kShell);
  connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, &GnomeDesktop::OwnerChanged);
  for (const auto& [signal, slot] : {std::pair{"Screens", SLOT(ExtensionScreens(QString))},
                                     {"Windows", SLOT(ExtensionWindows(QString))},
                                     {"Animations", SLOT(ExtensionAnimations(bool))},
                                     {"Ink", SLOT(ExtensionInk(bool))},
                                     {"ClockMoved", SLOT(ExtensionClock(int, int))},
                                     {"Escape", SLOT(ExtensionEscape())},
                                     {"Failed", SLOT(ExtensionFailed())}})
    bus_.connect(kName, kPath, kIface, signal, this, slot);
  bus_.connect(kShell, kShellPath, kExtensions, "ExtensionStateChanged", this, SLOT(ExtensionState(QString, QVariantMap)));
  // At once, as whether a presentation is running is asked before anything else.
  if (bus_.interface()->isServiceRegistered(kName)) Greet(true);
  else AskGnome();
  return true;
}

void GnomeDesktop::Stop() {
  if (!host_) return;
  host_ = nullptr;
  if (bus_.interface()->isServiceRegistered(kName)) bus_.call(To(kName, kPath, kIface, "Bye"), QDBus::Block, kStart);
  state_ = State::Asking;
}

void GnomeDesktop::Ask(const QDBusMessage& m, std::function<void(const QDBusMessage&)> answer, int limit) {
  auto* w = new QDBusPendingCallWatcher(bus_.asyncCall(m, limit), this);
  connect(w, &QDBusPendingCallWatcher::finished, this, [this, answer](QDBusPendingCallWatcher* w) {
    w->deleteLater();
    if (host_) answer(w->reply());
  });
}

void GnomeDesktop::Tell(const char* method, const QVariantList& args, std::function<void(const QDBusMessage&)> answer) {
  if (state_ != State::Works) {
    if (answer) answer(QDBusMessage());
    return;
  }
  Ask(To(kName, kPath, kIface, method, args), [this, method = std::string(method), answer](const QDBusMessage& m) {
    if (m.type() == QDBusMessage::ErrorMessage && ++errors_ <= 20) Log("gnome: %s: %s", method.c_str(), qPrintable(m.errorMessage()));
    if (answer) answer(m);
  }, kLimit);
}

void GnomeDesktop::OwnerChanged(const QString& name, const QString&, const QString& now) {
  if (!host_) return;
  if (name == kShell) {
    asked_ = 0;
    if (!now.isEmpty() && state_ != State::Works) AskGnome();
    return;
  }
  tries_ = 0;
  ++round_;
  now.isEmpty() ? Lost() : Greet(false);
}

void GnomeDesktop::Greet(bool wait) {
  const QDBusMessage hello = To(kName, kPath, kIface, "Hello");
  if (wait) return Greeted(bus_.call(hello, QDBus::Block, kStart));
  Ask(hello, [this](const QDBusMessage& m) { Greeted(m); }, kLimit);
}

void GnomeDesktop::Greeted(const QDBusMessage& m) {
  const QJsonObject o = Object(First(m));
  if (m.type() != QDBusMessage::ReplyMessage || !o.contains("version")) {
    if (++tries_ <= kTries) Log("gnome: the extension does not answer: %s", qPrintable(m.errorMessage()));
    QTimer::singleShot(tries_ < kTries ? 1000 : kLater, this, [this, round = round_] {
      if (host_ && round == round_ && state_ != State::Works && !greeted_) Greet(false);  // another round: it has gone, and may have come again
    });
    if (tries_ == kTries) Set(State::Silent);
    return;
  }
  tries_ = 0;
  old_ = o["code"].toString() != kCode;
  animations_ = o["animations"].toBool(true);
  windows_ = WindowsFrom(Text(o["windows"]));
  escFree_ = true;
  ink_ = false;
  Log("gnome: the extension is there, version %d%s", o["version"].toInt(), old_ ? ", but not the code that came with us" : "");
  if (o["failed"].toBool()) return Set(State::Failed);
  greeted_ = true;
  NewScreens(ScreensFrom(Text(o["screens"])), state_ == State::Asking && boxes_.empty());
}

void GnomeDesktop::Lost() {
  Log("gnome: the extension is gone");
  ink_ = greeted_ = false;
  Set(State::Asking);
  asked_ = 0;
  AskSoon();
}

void GnomeDesktop::AskSoon() {
  QTimer::singleShot(kBack, this, [this] {
    if (host_ && state_ == State::Asking && !greeted_) AskGnome();
  });
}

void GnomeDesktop::Set(State s) {
  if (s == std::exchange(state_, s) || !host_) return;
  host_->AbilitiesChanged();
}

// It has forgotten everything, or has never heard it.
void GnomeDesktop::TellAll() {
  toldLook_.clear();
  toldClock_.clear();
  toldPresenter_.clear();
  TellLook();
  TellPresenter();
  Tell("HidePointer", {hide_});
  if (area_ != Area::None) Tell("SetArea", {AreaKey(area_)});
  Tell("SetEffect", {EffectKey(effect_)});
  if (keep_ >= 0) Tell("KeepOn", {keep_});
  if (esc_) TakeEsc(true, [] {});
  if (clockOn_ >= 0) TellClock();
}

// -------------------------------------------------------------------------- why it is not there
void GnomeDesktop::AskGnome() {
  Ask(To(kShell, kShellPath, kProperties, "Get", {kExtensions, "UserExtensionsEnabled"}), [this](const QDBusMessage& m) {
    if (m.type() == QDBusMessage::ReplyMessage) user_ = m.arguments().value(0).value<QDBusVariant>().variant().toBool();
  }, kLimit);
  Ask(To(kShell, kShellPath, kExtensions, "GetExtensionInfo", {kUuid}), [this](const QDBusMessage& m) {
    if (state_ == State::Works || state_ == State::Silent || state_ == State::Failed || greeted_) return;
    if (m.type() != QDBusMessage::ReplyMessage) {  // GNOME has only just started, or it is not there: then its name will come
      if (++asked_ <= 20 && bus_.interface()->isServiceRegistered(kShell)) AskSoon();
      return;
    }
    const QVariantMap info = qdbus_cast<QVariantMap>(m.arguments().value(0));
    const int is = info.value("state").toInt();  // ExtensionState in GNOME's extensionUtils.js, the same from 45 to 51
    State s = State::Off;
    if (info.isEmpty() || !info.contains("state")) s = Installed() ? State::Unknown : State::Missing;
    else if (is == 3 || is == 4) s = State::Unfit;                                      // an error, out of date
    else if (is == 1 || is == 8 || (user_ && info.value("enabled").toBool())) s = State::Paused;  // it is on, or will be
    if (s != state_) Log("gnome: no extension: %s (%d)", s == State::Missing ? "not installed" : s == State::Unknown ? "GNOME does not know it yet" : s == State::Unfit ? "GNOME does not take it" : s == State::Off ? "switched off" : "paused", is);
    Set(s);
  }, kLimit);
}

void GnomeDesktop::ExtensionState(const QString& uuid, const QVariantMap&) {
  if (!host_ || uuid != kUuid || state_ == State::Works) return;
  state_ == State::Asking ? AskSoon() : AskGnome();
}

void GnomeDesktop::SwitchOn() {
  if (!host_) return;
  Log("gnome: switching the extension on");
  if (!user_) Ask(To(kShell, kShellPath, kProperties, "Set", {kExtensions, "UserExtensionsEnabled", QVariant::fromValue(QDBusVariant(true))}),
                  [](const QDBusMessage&) {}, kLimit);
  Ask(To(kShell, kShellPath, kExtensions, "EnableExtension", {kUuid}), [this](const QDBusMessage& m) {
    if (!m.arguments().value(0).toBool()) Log("gnome: it cannot be switched on"), AskGnome();
  }, kLimit);
}

Abilities GnomeDesktop::Can() const {
  Abilities a;
  const bool there = state_ == State::Works;
  a.live = true;
  a.draws = a.lens = a.sees = a.places = there;
  if (there && escFree_) a.esc = Abilities::TakesEsc;
  return a;
}

std::vector<Note> GnomeDesktop::Notes() const {
  switch (state_) {
    case State::Works: return old_ ? std::vector<Note>{notes::ExtensionOld()} : std::vector<Note>();
    case State::Silent: return {notes::ExtensionSilent()};
    case State::Failed:
    case State::Unfit: return {notes::ExtensionUnfit()};
    case State::Missing: return {notes::ExtensionMissing()};
    case State::Unknown: return {notes::ExtensionUnknown()};
    case State::Off: {
      Note n = notes::ExtensionOff();
      n.press = [this] { const_cast<GnomeDesktop*>(this)->SwitchOn(); };
      return {n};
    }
    default: return {};
  }
}

// -------------------------------------------------------------------------- what it tells
void GnomeDesktop::ExtensionScreens(const QString& json) {
  if (host_ && state_ == State::Works) NewScreens(ScreensFrom(json), false);
}

// Which of them are the laptop's own or show the same as another one, only the settings of GNOME know.
void GnomeDesktop::NewScreens(const std::vector<Screen>& screens, bool wait) {
  coming_ = screens;
  const QDBusMessage m = To("org.gnome.Mutter.DisplayConfig", "/org/gnome/Mutter/DisplayConfig", "org.gnome.Mutter.DisplayConfig", "GetCurrentState");
  if (wait) return TakeScreens(bus_.call(m, QDBus::Block, kStart));
  Ask(m, [this](const QDBusMessage& r) { TakeScreens(r); }, 1000);
}

void GnomeDesktop::TakeScreens(const QDBusMessage& m) {
  if (state_ != State::Works && !std::exchange(greeted_, false)) return;  // it has gone again
  std::vector<DisplayBox> boxes;
  for (const Screen& s : coming_) {
    DisplayBox b;
    b.x = s.x, b.y = s.y, b.w = s.w, b.h = s.h, b.main = s.main;
    boxes.push_back(b);
  }
  if (m.type() == QDBusMessage::ReplyMessage && m.signature() == "ua((ssss)a(siiddada{sv})a{sv})a(iiduba(ssss)a{sv})a{sv}") {
    const QDBusArgument a = m.arguments().at(2).value<QDBusArgument>();
    a.beginArray();
    while (!a.atEnd()) {
      int x = 0, y = 0, count = 0;
      double scale = 1;
      uint transform = 0;
      bool primary = false, builtin = false;
      a.beginStructure();
      a >> x >> y >> scale >> transform >> primary;
      a.beginArray();
      while (!a.atEnd()) {
        QString connector, vendor, product, serial;
        a.beginStructure();
        a >> connector >> vendor >> product >> serial;
        a.endStructure();
        ++count;
        builtin |= BuiltinConnector(connector.toStdString());
      }
      a.endArray();
      QVariantMap more;
      a >> more;
      a.endStructure();
      for (DisplayBox& b : boxes)
        if (b.x == x && b.y == y) b.builtin = builtin, b.mirrored = count > 1;
    }
    a.endArray();
  } else {
    Log("gnome: the screens are not known better: %s", qPrintable(m.errorMessage()));
  }
  const auto same = [](const DisplayBox& p, const DisplayBox& q) {
    return p.x == q.x && p.y == q.y && p.w == q.w && p.h == q.h && p.builtin == q.builtin && p.main == q.main && p.mirrored == q.mirrored;
  };
  const bool changed = !boxes_.empty() && !(boxes.size() == boxes_.size() && std::equal(boxes.begin(), boxes.end(), boxes_.begin(), same));
  screens_ = coming_;
  boxes_ = boxes;
  for (const Screen& s : screens_) Log("gnome: a screen of %.0fx%.0f at %.0f,%.0f, %.0f %%", s.w, s.h, s.x, s.y, s.scale * 100);
  if (changed) host_->ScreensChanged();
  if (state_ == State::Works) {  // it has drawn nothing since, for want of the right sizes
    toldLook_.clear();
    TellPresenter();
    return TellLook();
  }
  Set(State::Works);
  TellAll();
}

void GnomeDesktop::ExtensionWindows(const QString& json) {
  windows_ = WindowsFrom(json);
  if (host_) TellPresenter();
}

// Where the audience looks, and where the presenter view of that program is. The extension finds the slide in it by itself.
void GnomeDesktop::TellPresenter() {
  if (state_ != State::Works || old_) return;  // the code from before would not know what that is
  const std::vector<WindowBox> boxes = Boxes(windows_, boxes_);
  const int show = FindShow(windows_, boxes_).screen, view = PresenterWindow(boxes, boxes_, show);
  QVariantList now{-1, -1, 0};
  if (view >= 0) {
    const WindowBox& w = boxes[size_t(view)];
    now = {show, DisplayAt(boxes_, w.x + w.w / 2, w.y + w.h / 2), windows_[size_t(view)].pid};
  }
  if (now != std::exchange(toldPresenter_, now)) Tell("SetPresenter", now);
}

bool GnomeDesktop::IntoShow() {
  if (state_ != State::Works || old_ || toldPresenter_.value(0).toInt() < 0) return false;
  const QDBusMessage m = bus_.call(To(kName, kPath, kIface, "IntoShow"), QDBus::Block, kPointer);
  return m.type() == QDBusMessage::ReplyMessage && m.arguments().value(0).toBool();
}

void GnomeDesktop::ExtensionAnimations(bool on) { animations_ = on; }

void GnomeDesktop::ExtensionInk(bool there) {
  if (!wiping_ || !there) ink_ = there;
}

void GnomeDesktop::ExtensionClock(int x, int y) {
  if (!host_ || clockOn_ < 0 || size_t(clockOn_) >= screens_.size()) return;
  const Screen& s = screens_[size_t(clockOn_)];
  const QRect area = AreaOf(s), at(QPoint(x, y), signs::ClockPlace(area, clock_, s.scale).size());
  signs::ClockNumbers(area, at, &clock_.x, &clock_.y);
  host_->ClockMoved(clock_.x, clock_.y);
}

void GnomeDesktop::ExtensionEscape() {
  if (!host_) return;
  host_->OtherKey(VK_ESCAPE, true);
  host_->OtherKey(VK_ESCAPE, false);
}

void GnomeDesktop::ExtensionFailed() {
  Log("gnome: the extension has failed, see the log of GNOME Shell");
  ink_ = false;
  Set(State::Failed);
}

// Only for a moment, and only when a button is pressed: may one drag here?
bool GnomeDesktop::Pointer(double* x, double* y) {
  if (state_ != State::Works) return false;
  const QDBusMessage m = bus_.call(To(kName, kPath, kIface, "GetPointer"), QDBus::Block, kPointer);
  if (m.type() != QDBusMessage::ReplyMessage || m.arguments().size() != 2) return false;
  *x = m.arguments().at(0).toDouble(), *y = m.arguments().at(1).toDouble();
  return true;
}

// -------------------------------------------------------------------------- what it is told
void GnomeDesktop::SetLook(const Settings& s) {
  look_ = OverlayParams::From(s);
  TellLook();
}

void GnomeDesktop::TellLook() {
  if (state_ != State::Works) return;
  const QString look = Json(LookFor(look_, screens_));
  if (look != std::exchange(toldLook_, look)) Tell("SetLook", {look});
}

void GnomeDesktop::SetEffect(Effect e) {
  effect_ = e;
  Tell("SetEffect", {EffectKey(e)});
}

// An extension from before there were areas does not know this, and need not hear of it.
void GnomeDesktop::SetArea(Area a) {
  if (a == Area::None && area_ == a) return;
  area_ = a;
  Tell("SetArea", {AreaKey(a)});
}

void GnomeDesktop::HideCursor(bool hide) {
  if (hide == std::exchange(hide_, hide)) return;
  Tell("HidePointer", {hide});
}

void GnomeDesktop::ClearInk() {
  ink_ = false;
  ++wiping_;
  Tell("ClearInk", {}, [this](const QDBusMessage&) { --wiping_; });
}

void GnomeDesktop::Toast(const std::wstring& text) { Tell("ShowMessage", {QString::fromStdWString(text)}); }

void GnomeDesktop::ShowClock(const ClockView& v, int screen) {
  clock_ = v;
  clockOn_ = screen;
  TellClock();
}

void GnomeDesktop::TellClock() {
  if (state_ != State::Works || clockOn_ < 0 || size_t(clockOn_) >= screens_.size()) return;
  const Screen& s = screens_[size_t(clockOn_)];
  const QRect area = AreaOf(s), r = signs::ClockPlace(area, clock_, s.scale);
  const signs::ClockColours c = signs::ColoursOf(clock_.look);
  const QString clock = Json({{"screen", clockOn_}, {"text", QString::fromStdWString(clock_.text)}, {"back", double(c.back)},
                              {"fore", double(c.fore)}, {"corner", signs::kClockCorner}, {"size", signs::kClockText}, {"x", r.x()},
                              {"y", r.y()}, {"w", r.width()}, {"h", r.height()},
                              {"area", QJsonArray{area.x(), area.y(), area.width(), area.height()}}});
  if (clock != std::exchange(toldClock_, clock)) Tell("ShowClock", {clock});
}

void GnomeDesktop::HideClock() {
  clockOn_ = -1;
  if (!std::exchange(toldClock_, QString()).isEmpty()) Tell("HideClock");
}

void GnomeDesktop::PointerTo(int screen) {
  if (screen < 0 || size_t(screen) >= boxes_.size()) return;
  const DisplayBox& b = boxes_[size_t(screen)];
  Tell("MovePointer", {int(b.x + b.w / 2), int(b.y + b.h / 2)});
}

void GnomeDesktop::KeepOn(int screen) {
  if (screen != std::exchange(keep_, screen)) Tell("KeepOn", {screen});
}

void GnomeDesktop::TakeEsc(bool take, std::function<void()> done) {
  esc_ = take;
  Tell("TakeEsc", {take}, [this, take, done](const QDBusMessage& m) {
    // Another program may have it already. Then it counts as something that cannot be done, for a while.
    if (take && host_ && escFree_ && m.type() == QDBusMessage::ReplyMessage && !m.arguments().value(0).toBool()) {
      Log("gnome: another program has Esc");
      escFree_ = false;
      host_->AbilitiesChanged();
      QTimer::singleShot(kAgain, this, [this] {
        if (!std::exchange(escFree_, true) && host_) host_->AbilitiesChanged();
      });
    }
    done();
  });
}
