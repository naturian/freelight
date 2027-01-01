// SPDX-License-Identifier: MIT
#include "desktop_layer.h"

#include <linux/input-event-codes.h>

#include <QtCore/QFile>
#include <QtCore/QStandardPaths>

#include "../linux/send_linux.h"
#include "notes_qt.h"

namespace {
constexpr int kStall = 250;       // ms without a sign from the screen: it is off, or covered
constexpr int kLook = 30;         // while nothing moves but something is about to happen
constexpr int kTidy = 10000;      // the memory of the windows is given back after that
constexpr int kUnknown = 120;     // so long an effect waits for the place of the pointer
constexpr int kJump = 60;         // ... and so long what we hear may be older than where we moved it to
constexpr int kArrive = 80, kScroll = 250, kGiveUp = 400;  // a click or the wheel on its way through
constexpr int kLens = 500;        // a new picture: nobody tells us when a slide moves
constexpr int kLive = 100;        // ... if the user wants it live. Each is a whole screen through a pipe
constexpr int kAgain = 500, kPatience = 60000;             // the compositor starts again

constexpr int kMouse = -1;        // drags the clock. Else the number of a finger

bool Dims(Effect e) { return e == Effect::Spotlight || e == Effect::Squarelight; }

// "AnimationDurationFactor=0" in the group [KDE]: the user wants none.
std::optional<bool> Animations(const QString& file) {
  QFile f(file);
  if (!f.open(QIODevice::ReadOnly)) return {};
  std::optional<bool> on;
  for (bool ours = false; !f.atEnd();) {
    const QByteArray line = f.readLine().trimmed();
    if (line.startsWith('[')) ours = line == "[KDE]";
    else if (ours && line.startsWith("AnimationDurationFactor=")) on = line.mid(line.indexOf('=') + 1).toDouble() > 0;
  }
  return on;
}
}  // namespace

LayerDesktop::LayerDesktop() : wire_(*this) {
  const auto once = [](QTimer& t, int ms, std::function<void()> what) {
    t.setSingleShot(true);
    t.setInterval(ms);
    QObject::connect(&t, &QTimer::timeout, &t, what);
  };
  once(outputs_, 100, [this] {
    if (!Look(false)) return;
    host_->ScreensChanged();
    Soon();
  });
  once(again_, kAgain, [this] {
    if (Open()) {
      Log("layer: the compositor is there again");
      host_->ScreensChanged();
      return host_->AbilitiesChanged();
    }
    NowMs() - lostAt_ < kPatience ? again_.start() : host_->DesktopGone("the desktop is gone");
  });
  once(stalled_, kStall, [this] {
    Tick(std::any_of(windows_.begin(), windows_.end(), [](const auto& w) { return w->Waits(); }));
  });
  stalled_.setTimerType(Qt::PreciseTimer);
  once(tidy_, kTidy, [this] {
    for (auto& w : windows_)
      if (!w->Open()) w->Forget();
  });
  once(unknown_, kUnknown, [this] {
    if (atSince_ < 0 && !screens_.empty()) {
      const auto main = std::find_if(screens_.begin(), screens_.end(), [](const DisplayBox& d) { return d.main; });
      at_ = {main->x + main->w / 2, main->y + main->h / 2};
    }
    Known();
  });
  once(back_, kArrive, [this] {
    sent_.clear();
    ours_ = false;
    Input();
  });
  lens_.setInterval(kLens);
  QObject::connect(&lens_, &QTimer::timeout, &lens_, [this] { RefreshLens(); });
}

LayerDesktop::~LayerDesktop() { Stop(); }

// -------------------------------------------------------------------------- begin and end
bool LayerDesktop::Start(DesktopHost& host) {
  host_ = &host;
  if (!Open()) return false;
  if (wire_.Kde()) {
    kwin::CleanUp();
    kwin_.reset(new kwin::Link(*this));
    kwin_->Settle(700);  // else the buttons of the remote would be set up twice
  }
  const Abilities can = Can();
  Log("layer: %zu places, windows %d, pictures %d, into the middle %d, Esc %d", screens_.size(), can.sees, can.lens, can.places,
      can.esc != Abilities::NoEsc);
  return true;
}

bool LayerDesktop::Open() {
  if (!wire_.Connect()) return false;
  heard_ = std::make_unique<QSocketNotifier>(wire_.Fd(), QSocketNotifier::Read);
  QObject::connect(heard_.get(), &QSocketNotifier::activated, heard_.get(), [this] {
    if (!wire_.Dispatch()) Lost();
  });
  Look(true);
  return true;
}

void LayerDesktop::Stop() {
  if (!host_) return;
  host_ = nullptr;
  for (QTimer* t : {&outputs_, &again_, &stalled_, &tidy_, &unknown_, &back_, &lens_}) t->stop();
  go_.clear(), sent_.clear(), message_.reset();
  windows_.clear();  // off the screen
  heard_.reset();
  wire_.Close();
  if (kwin_) kwin_->Stop();
}

void LayerDesktop::Lost() {
  heard_->setEnabled(false);
  heard_.release()->deleteLater();  // it is what has called us
  wire_.Close();
  for (QTimer* t : {&outputs_, &stalled_, &tidy_, &back_}) t->stop();
  windows_.clear();
  wire_.Tidy();
  screens_.clear(), names_.clear();
  canvas_.SetPlaces({});
  clockOn_ = -1;
  on_ = dragging_ = ours_ = more_ = dirty_ = false;
  sent_.clear(), fingers_.clear();
  if (!host_) return;
  Went();
  host_->ScreensChanged();
  host_->AbilitiesChanged();
  const double now = NowMs();
  if (now - lostAt_ > kPatience) lostAt_ = now, losses_ = 0;
  if (++losses_ > 3) return Log("layer: that was too often, no more effects");
  again_.start();
}

// -------------------------------------------------------------------------- screens
bool LayerDesktop::Look(bool always) {
  std::vector<DisplayBox> all;
  std::vector<LayerWire::Output*> outputs;
  for (const auto& o : wire_.Outputs()) {
    if (o->at.isEmpty()) continue;
    DisplayBox d;
    d.x = o->at.x(), d.y = o->at.y(), d.w = o->at.width(), d.h = o->at.height();
    d.builtin = BuiltinConnector(o->name);
    d.main = wire_.First().empty() ? all.empty() : o->name == wire_.First();
    all.push_back(d);
    outputs.push_back(o.get());
  }
  std::vector<int> place;
  std::vector<DisplayBox> screens = OnePerPlace(all, &place);
  if (!screens.empty() && std::none_of(screens.begin(), screens.end(), [](const DisplayBox& d) { return d.main; })) screens[0].main = true;
  // Of several that show the same: one as large as the place, and the finest of these.
  std::vector<LayerWire::Output*> chosen(screens.size());
  for (size_t i = 0; i < all.size(); ++i) {
    LayerWire::Output*& c = chosen[size_t(place[i])];
    const DisplayBox& p = screens[size_t(place[i])];
    if (all[i].w == p.w && all[i].h == p.h && (!c || outputs[i]->Guess() > c->Guess())) c = outputs[i];
  }
  std::vector<std::string> names;
  for (size_t i = 0; i < chosen.size(); ++i) {
    if (!chosen[i]) chosen[i] = outputs[size_t(std::find(place.begin(), place.end(), int(i)) - place.begin())];
    names.push_back(chosen[i]->name + "/" + std::to_string(chosen[i]->id));
  }
  const auto same = [](const DisplayBox& a, const DisplayBox& b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h && a.main == b.main && a.builtin == b.builtin && a.mirrored == b.mirrored;
  };
  bool others = always || names != names_ || !std::equal(screens.begin(), screens.end(), screens_.begin(), screens_.end(), same);
  for (size_t i = 0; i < windows_.size() && !others; ++i) others = !windows_[i]->Open() && windows_[i]->Guess() != canvas_.Places()[i].size;
  if (!others) return false;
  windows_.clear();
  screens_ = std::move(screens);
  names_ = std::move(names);
  for (size_t i = 0; i < screens_.size(); ++i) windows_.push_back(std::make_unique<LayerWindow>(wire_, *chosen[i], int(i)));
  wire_.Tidy();
  on_ = dragging_ = false;
  fingers_.clear();
  clockOn_ = -1;
  for (size_t i = 0; i < screens_.size(); ++i)
    Log("layer: %s at %g,%g %gx%g, %d %%%s%s", chosen[i]->name.c_str(), screens_[i].x, screens_[i].y, screens_[i].w, screens_[i].h,
        int(std::lround(windows_[i]->Scale() * 100)), screens_[i].main ? ", main" : "", screens_[i].mirrored ? ", mirrored" : "");
  SetPlaces();
  return true;
}

// Whatever is on the screen starts from the beginning, should anything be different.
void LayerDesktop::SetPlaces() {
  std::vector<Canvas::Place> places;
  for (size_t i = 0; i < windows_.size(); ++i) {
    const DisplayBox& d = screens_[i];
    const LayerWindow& w = *windows_[i];
    Canvas::Place p;
    p.x = d.x, p.y = d.y, p.w = d.w, p.h = d.h;
    p.size = w.Pixels().isEmpty() ? w.Guess() : w.Pixels();
    p.unit = w.Scale();
    const QRectF a = kwin_ ? kwin_->Area(names_[i].substr(0, names_[i].rfind('/')), d.x, d.y) : QRectF();
    if (!a.isEmpty()) p.area = QRectF((a.x() - d.x) * p.unit, (a.y() - d.y) * p.unit, a.width() * p.unit, a.height() * p.unit).toRect();
    places.push_back(p);
  }
  if (places == canvas_.Places()) return;
  canvas_.SetPlaces(places);
  if (clockOn_ >= 0) canvas_.ShowClock(clock_, clockOn_);
}

Abilities LayerDesktop::Can() const {
  Abilities a;
  a.draws = !windows_.empty();
  if (!kwin_) return a;
  a.lens = a.draws && kwin_->TakesPictures();
  a.sees = kwin_->Sees();
  a.places = wire_.CanFake();
  a.esc = kwin_->TakesEsc() ? Abilities::TakesEsc : Abilities::NoEsc;
  return a;
}

std::vector<Note> LayerDesktop::Notes() const {
  std::vector<Note> all;
  if (kwin_ && kwin_->Refused()) all.push_back(notes::LensNeedsPackage());
  if (wire_.HasTouch() && !wire_.CanFake()) {
    if (!Can().sees) all.push_back(notes::NoWindows());  // first what matters more
    all.push_back(notes::NoTouch());
  }
  return all;
}

std::vector<WindowInfo> LayerDesktop::Windows() const {
  if (!kwin_) return {};
  return {kwin_->Windows().begin(), kwin_->Windows().end()};
}

bool LayerDesktop::AnimationsOn() const {
  if (!wire_.Kde()) return true;
  const QStringList files = QStandardPaths::locateAll(QStandardPaths::GenericConfigLocation, "kdeglobals") +
                            QStandardPaths::locateAll(QStandardPaths::GenericConfigLocation, "kdedefaults/kdeglobals");
  const std::string own = (QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/kdeglobals").toStdString();
  if (animations_ && !globals_.Changed(own)) return *animations_;
  globals_.Take(own);
  animations_ = true;
  for (const QString& f : files)
    if (const auto on = Animations(f)) {  // the first is the user's own
      animations_ = *on;
      break;
    }
  return *animations_;
}

// -------------------------------------------------------------------------- frames
void LayerDesktop::Soon() {
  dirty_ = true;
  if (std::exchange(posted_, true)) return;
  QMetaObject::invokeMethod(&stalled_, [this] {
    posted_ = false;
    if (dirty_ && !Busy()) Tick();
  }, Qt::QueuedConnection);
}

// Everything goes at the pace of the screen with the effect, or else with the pointer.
bool LayerDesktop::Busy() const {
  const int at = canvas_.PlaceAt(started_ ? canvas_.At() : at_);
  if (at >= 0 && windows_[size_t(at)]->Open()) return windows_[size_t(at)]->Waits();
  return std::any_of(windows_.begin(), windows_.end(), [](const auto& w) { return w->Waits(); });
}

void LayerDesktop::Tick(bool stalled) {
  if (!host_) return;
  dirty_ = false;
  const double now = NowMs();
  if (started_ && Dims(effect_)) dimmedUntil_ = now + kFadeOutMs + 50;
  LookForSlide();
  more_ = canvas_.Frame(now, at_, stalled);
  int place = 0, number = 0;
  if (canvas_.WantsPicture(&place, &number)) Snap(place, number);
  bool open = false, waits = false;
  for (size_t i = 0; i < windows_.size(); ++i) {
    LayerWindow& w = *windows_[i];
    if (!canvas_.Shown(i) && effect_ == Effect::None) {
      w.Unmap();
      continue;
    }
    if (stalled) w.StopWaiting();
    if (!w.Open()) w.Take(TakenOf(i)), w.Map();
    if (canvas_.Shown(i)) w.Owe(canvas_.Damage(i));
    Paint(w);
    open = true;
    waits |= w.Waits();
  }
  Input();
  const bool show = !canvas_.PointerHidden();
  if (show != pointerShown_) wire_.ShowPointer(pointerShown_ = show);
  if (more_ && open) stalled_.start(waits ? kStall : kLook);
  else stalled_.stop();
  open ? tidy_.stop() : tidy_.start();
  wire_.Flush();
}

// A drawing, or an effect: once more on the slide in the presenter view.
void LayerDesktop::LookForSlide() {
  if (!kwin_ || !kwin_->TakesPictures()) return;
  const bool drawing = effect_ == Effect::None && canvas_.HasInk();
  SlideCopy::Order order;
  if ((drawing || started_) && copy_.Look(Windows(), screens_, drawing ? SlideCopy::kInk : canvas_.PlaceAt(at_), &order)) {
    // Of the windows alone, so nothing of ours is in it. One after the other: each is a whole screen through a pipe.
    const int show = ShownOn(Windows(), screens_, order.show);
    const auto& all = kwin_->Windows();
    if (show < 0 || size_t(order.window) >= all.size()) {
      copy_.Took(order.number, {}, {});
    } else {
      kwin_->TakePicture(all[size_t(show)].id, {}, [this, number = order.number, view = all[size_t(order.window)].id](const QImage& a) {
        if (a.isNull() || !kwin_) return copy_.Took(number, {}, {});
        kwin_->TakePicture(view, {}, [this, number, a](const QImage& b) { copy_.Took(number, b, a); });
      });
    }
  }
  canvas_.SetCopy(copy_.Copy(canvas_.Places()));
}

void LayerDesktop::Paint(LayerWindow& w) {
  const size_t i = size_t(w.number);
  if (!canvas_.Shown(i)) w.Blank();
  else w.Show([this, i](const QRect& part, uint32_t* out, int stride) { canvas_.Paint(i, part, out, stride); });
}

void LayerDesktop::Sized(LayerWindow&) {
  SetPlaces();
  Soon();
}

void LayerDesktop::Free(LayerWindow& w) {
  if ((dirty_ || more_) && !Busy()) return Tick();
  if (w.Owes()) Paint(w);
}

// -------------------------------------------------------------------------- what is shown
void LayerDesktop::SetLook(const Settings& s) {
  live_ = s.liveLens;
  lens_.setInterval(live_ ? kLive : kLens);
  canvas_.SetLook(OverlayParams::From(s));
  Soon();
}

void LayerDesktop::SetEffect(Effect e) {
  effect_ = e;
  if (e != Effect::None) resting_ = false;
  if (e == Effect::None) started_ = false;
  else if (Knows()) started_ = true;
  // Else it would begin where the pointer was a while ago. Our windows are there already, but show nothing: they are told where it is.
  if (e == Effect::None || started_) canvas_.SetEffect(e);
  else if (!unknown_.isActive()) unknown_.start();
  if (e == Effect::Magnifier) lens_.start();
  else lens_.stop();
  Wanted();
  Soon();
}

void LayerDesktop::SetArea(Area a) {
  canvas_.SetArea(a);
  Soon();
}

void LayerDesktop::HideCursor(bool hide) {
  canvas_.HideCursor(hide);
  Soon();
}

void LayerDesktop::ClearInk() {
  canvas_.ClearInk();
  Soon();
}

void LayerDesktop::Toast(const std::wstring& text) {
  message_.reset();
  if (text.empty() || screens_.size() < 2 || Knows()) {
    canvas_.Toast(text, NowMs(), at_);
  } else {
    message_ = text;
    if (!unknown_.isActive()) unknown_.start();
  }
  Wanted();
  Soon();
}

void LayerDesktop::ShowClock(const ClockView& v, int screen) {
  clock_ = v, clockOn_ = screen;
  canvas_.ShowClock(v, screen);
  Soon();
}

void LayerDesktop::HideClock() {
  if (clockOn_ < 0) return;
  clockOn_ = -1;
  dragging_ = false;
  canvas_.HideClock();
  Soon();
}

// -------------------------------------------------------------------------- magnifier
void LayerDesktop::RefreshLens() {
  canvas_.RefreshLens();
  Soon();
}

void LayerDesktop::Snap(int place, int number) {
  std::string window;
  if (kwin_ && !kwin_->LeavesUsOut()) {  // up to Plasma 6.5
    const int i = ShownOn(Windows(), screens_, place);
    if (i >= 0) {
      window = kwin_->Windows()[size_t(i)].id;
    } else {
      // Nothing fills the screen: a picture of all of it, but only while there is nothing of ours on it. So this lens shows how it was.
      Canvas::LensView v;
      if (canvas_.LensAt(size_t(place), &v)) return canvas_.PictureCame(number, QImage());
      if (const double wait = dimmedUntil_ - NowMs(); wait > 0) {
        QTimer::singleShot(int(wait) + 1, &lens_, [this, place, number] {
          if (size_t(place) < screens_.size()) Snap(place, number);
        });
        return;
      }
    }
  }
  if (!kwin_) return canvas_.PictureCame(number, QImage());
  const std::string& name = names_[size_t(place)];
  kwin_->TakePicture(window, name.substr(0, name.rfind('/')), [this, number, asked = NowMs()](QImage i) {
    canvas_.PictureCame(number, i);
    const double took = NowMs() - asked;  // a large screen, a slow PC
    lens_.setInterval(int(live_ ? Clamp(3 * took, double(kLive), 1. * kLens) : Clamp(8 * took, double(kLens), 4. * kLens)));
    Soon();
  });
}

// -------------------------------------------------------------------------- the pointer
bool LayerDesktop::Knows() const { return on_ || told_ || NowMs() - atSince_ < 30; }

bool LayerDesktop::Pointer(double* x, double* y) {
  if (!Knows()) return false;
  *x = at_.x, *y = at_.y;
  return true;
}

// Does KWin's script have to tell where it is? Every message costs something, so only if it matters.
void LayerDesktop::Wanted() {
  if (!kwin_) return;
  const auto& all = kwin_->Windows();
  const bool show = screens_.size() > 1 && std::any_of(all.begin(), all.end(), [](const WindowInfo& w) { return w.fullscreen; });
  const bool follow = effect_ != Effect::None || message_ || show;
  if (!follow) told_ = false;
  kwin_->Follow(follow);
}

void LayerDesktop::At(double x, double y) {
  if (Canvas::Point p{x, y}; canvas_.KeepOn(keep_, &p)) {
    if (NowMs() - jumped_ < kJump) return;  // from before the jump, which is under way
    x = p.x, y = p.y;
    wire_.FakeMoveTo(x, y);
  }
  canvas_.Passed({x, y});
  at_ = {x, y};
  atSince_ = NowMs();
  if (unknown_.isActive()) Known();
  if (effect_ != Effect::None || dragging_) Soon();
}

void LayerDesktop::Known() {
  unknown_.stop();
  if (effect_ != Effect::None && !std::exchange(started_, true)) canvas_.SetEffect(effect_);
  if (message_) canvas_.Toast(*std::exchange(message_, std::nullopt), NowMs(), at_);
  Wanted();
  Soon();
}

void LayerDesktop::PointerAt(double x, double y) {
  told_ = true;
  if (!on_) At(x, y);  // our own window tells it sooner and finer
}

void LayerDesktop::Entered(LayerWindow& w, double x, double y) {
  on_ = true;
  At(screens_[size_t(w.number)].x + x, screens_[size_t(w.number)].y + y);
}

void LayerDesktop::Moved(LayerWindow& w, double x, double y) {
  At(screens_[size_t(w.number)].x + x, screens_[size_t(w.number)].y + y);
  if (dragging_ && dragger_ == kMouse) canvas_.DragClock(at_);
}

void LayerDesktop::Left() {
  on_ = false;
  if (dragging_ && dragger_ == kMouse) {
    dragging_ = false;
    int x, y;
    canvas_.DropClock(&x, &y);
  }
  if (Through()) Went();
}

// KWin tells only later that it is there. Until then it counts as there, or it would be fetched from where it was.
void LayerDesktop::JumpTo(double x, double y) {
  wire_.FakeMoveTo(x, y);
  at_ = {x, y};
  atSince_ = jumped_ = NowMs();
}

void LayerDesktop::PointerTo(int screen) {
  if (screen < 0 || size_t(screen) >= screens_.size()) return;
  const DisplayBox& d = screens_[size_t(screen)];
  JumpTo(d.x + d.w / 2, d.y + d.h / 2);
}

void LayerDesktop::KeepOn(int screen) { keep_ = screen; }

bool LayerDesktop::IntoShow() {
  Canvas::Point p = at_;
  if (!Knows() || !copy_.IntoShow(&p.x, &p.y)) return false;
  JumpTo(p.x, p.y);
  return true;
}

// Where a window of ours takes the pointer.
QRegion LayerDesktop::TakenOf(size_t i) const {
  if (Through()) return {};
  if (effect_ != Effect::None) return QRect(0, 0, int(std::ceil(screens_[i].w)), int(std::ceil(screens_[i].h)));
  const QRect c = canvas_.ClockOn(i);
  if (c.isEmpty()) return {};
  const double s = windows_[i]->Scale();
  return QRectF(c.x() / s, c.y() / s, c.width() / s, c.height() / s).toAlignedRect();
}

void LayerDesktop::Input() {
  bool news = false;
  for (size_t i = 0; i < windows_.size(); ++i)
    if (!dragging_) news |= windows_[i]->Take(TakenOf(i));
  if (news) Nudge();
}

// Compositors look again who is below the pointer when it moves. Not over the edge, or it would creep.
void LayerDesktop::Nudge() {
  if (resting_) return;
  wire_.After([this] {
    if (!host_ || resting_) return;
    const int at = canvas_.PlaceAt(at_);
    const int d = at >= 0 && at_.x > screens_[size_t(at)].x + screens_[size_t(at)].w / 2 ? -1 : 1;
    if (wire_.CanFake()) wire_.FakeMove(d, 0), wire_.FakeMove(-d, 0);
    else if (LinuxSender* s = host_->Sender()) s->MouseMove(d, 0), s->MouseMove(-d, 0);
  });
}

// -------------------------------------------------------------------------- clicks
void LayerDesktop::LetThrough(std::function<void()> go) {
  theirs_ = true;
  go_.push_back(std::move(go));
  GiveWay();
}

void LayerDesktop::LetThroughEnd() {
  theirs_ = false;
  go_.clear();
  Input();
  wire_.Flush();
}

// The windows give up the pointer. If it is on one of them, Left comes once it has moved; else it is known after a round trip that it is not.
void LayerDesktop::GiveWay() {
  if (!wire_.Connected()) return Went();
  Input();
  wire_.After([this] {
    if (Through() && !on_) Went();
  });
}

void LayerDesktop::Went() {
  std::vector<std::function<void()>> now;
  now.swap(go_);
  for (const auto& f : now) f();
  SendOn();
}

// Somebody at another mouse, while an effect is on. Only whole clicks: at the release it is known that it was one.
void LayerDesktop::Button(uint32_t code, bool down) {
  if (down) {
    if (code == BTN_LEFT && !dragging_ && canvas_.GrabClock(at_)) dragging_ = true, dragger_ = kMouse;
    return;
  }
  if (dragging_ && dragger_ == kMouse) return code == BTN_LEFT ? Drop() : void();
  sent_.push_back({code, false, 0, {}});
  PassOn();
}

void LayerDesktop::Drop() {
  dragging_ = false;
  int x = 0, y = 0;
  if (canvas_.DropClock(&x, &y)) {
    clock_.x = x, clock_.y = y;
    host_->ClockMoved(x, y);
  }
  Soon();
}

void LayerDesktop::PassOn() {
  ours_ = true;
  back_.start(kGiveUp);
  GiveWay();
}

// A touch screen. Only taps are passed on, as with clicks: whoever swipes gets a tap where the swipe began.
void LayerDesktop::Finger(LayerWindow& w, int id, bool down, double x, double y) {
  const Canvas::Point p = {screens_[size_t(w.number)].x + x, screens_[size_t(w.number)].y + y};
  if (!down) {
    if (dragging_ && dragger_ == id) canvas_.DragClock(p), Soon();
    return;
  }
  fingers_[id] = p;
  if (!dragging_ && canvas_.GrabClock(p)) dragging_ = true, dragger_ = id;
}

void LayerDesktop::FingerUp(int id) {
  const auto f = fingers_.find(id);
  if (f == fingers_.end()) return;
  const Canvas::Point p = f->second;
  fingers_.erase(f);
  if (dragging_ && dragger_ == id) return Drop();
  if (!wire_.CanFake()) return;  // there is no way to send it on, see notes::NoTouch
  sent_.push_back({BTN_TOUCH, false, 0, p});
  PassOn();
}

void LayerDesktop::FingersGone() {
  fingers_.clear();
  if (dragging_ && dragger_ != kMouse) Drop();
}

void LayerDesktop::Wheel(bool sideways, double value) {
  if (!sent_.empty() && !sent_.back().code && sent_.back().sideways == sideways) sent_.back().value += value;
  else sent_.push_back({0, sideways, value, {}});
  PassOn();
}

void LayerDesktop::SendOn() {
  if (sent_.empty()) return;
  LinuxSender* sender = wire_.CanFake() ? nullptr : host_->Sender();
  int wait = kArrive;
  for (const Sent& s : std::exchange(sent_, {})) {
    PointerReport r;
    if (!s.code) {
      wait = kScroll;
      r.wheel = true;
      const int notches = std::max(1, int(std::lround(std::abs(s.value) / LayerWire::kNotch)));
      if (wire_.CanFake()) wire_.FakeWheel(s.sideways, s.value);
      else if (sender && s.sideways) sender->MouseWheelSideways(s.value > 0 ? notches : -notches);
      else if (sender) sender->MouseWheel(s.value > 0 ? -notches : notches);
      if (wire_.CanFake() && !s.sideways) host_->OtherPointer(r);  // what the sender sends is told by itself
    } else if (wire_.CanFake()) {
      if (s.code == BTN_TOUCH) {
        wire_.FakeTap(s.at.x, s.at.y);
      } else {
        wire_.FakeButton(s.code, true);
        wire_.FakeButton(s.code, false);
        if (s.code != BTN_LEFT) continue;
      }
      r.leftDown = true;
      host_->OtherPointer(r);
      r.leftDown = false, r.leftUp = true;
      host_->OtherPointer(r);
    } else if (sender && s.code != BTN_TOUCH) {
      sender->MouseClick(uint16_t(s.code));
    }
  }
  back_.start(wait);
}

// -------------------------------------------------------------------------- KWin
void LayerDesktop::TakeEsc(bool take, std::function<void()> done) {
  if (!kwin_) return done();
  kwin_->TakeEsc(take, std::move(done));
}

void LayerDesktop::EscPressed() {
  if (!host_) return;
  for (const bool down : {true, false}) host_->OtherKey(VK_ESCAPE, down);
}

void LayerDesktop::KWinChanged() {
  if (!host_) return;
  if (!kwin_ || !kwin_->Here()) told_ = false;
  Wanted();
  host_->AbilitiesChanged();
}

void LayerDesktop::WindowsChanged() {
  if (!host_) return;
  Wanted();
  // Perhaps a panel is somewhere else now. Not worth ending anything.
  if (effect_ == Effect::None && !canvas_.HasInk() && !more_) SetPlaces(), Soon();
  else if (canvas_.HasInk() && copy_.Screen() >= 0) Soon();  // the presenter view, or something on it
}
