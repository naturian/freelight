// SPDX-License-Identifier: MIT
#include "platform_qt.h"

#include <ctime>

#include "../linux/layout_linux.h"
#include "../src/slide_watch.h"
#include "guard_linux.h"

namespace {
constexpr int kPatience = 300;  // ms: a desktop that does not answer must not swallow a click or an Esc
constexpr int kArrive = 60;     // until what was sent has been dealt with
}  // namespace

QtPlatform::QtPlatform() {
  timer_.setSingleShot(true);
  timer_.setTimerType(Qt::PreciseTimer);
  QObject::connect(&timer_, &QTimer::timeout, &here_, [this] { RunTimers(); });
  passEnd_.setSingleShot(true);
  passEnd_.setInterval(kArrive);
  QObject::connect(&passEnd_, &QTimer::timeout, &here_, [this] {
    if (pass_ != Pass::Yes || held_ || !clicks_.empty()) return;
    pass_ = Pass::No;
    desktop_->LetThroughEnd();
  });
}

QtPlatform::~QtPlatform() { StopSending(); }

// -------------------------------------------------------------------------- time
int QtPlatform::LocalMinutes() const {
  const time_t now = time(nullptr);
  tm t{};
  localtime_r(&now, &t);
  return t.tm_hour * 60 + t.tm_min;
}

void QtPlatform::StartTimer(TimerId id, int ms) {
  timers_.Start(id, ms, Now());
  ArmTimers();
}

void QtPlatform::StopTimer(TimerId id) { timers_.Stop(id); }  // the wake-up finds nothing to do

// One timer of Qt for all of ours, always for the next one.
void QtPlatform::ArmTimers() {
  const double due = timers_.NextDue();
  if (due >= 0) timer_.start(int(std::ceil(Clamp(due - Now(), 0., 1e9))));
}

void QtPlatform::RunTimers() {
  // What is not due by Now() waits for the next round.
  const double now = Now();
  TimerId id;
  while (timers_.TakeDue(now, &id))
    if (onTimer_) onTimer_(id);
  ArmTimers();
}

// -------------------------------------------------------------------------- sending
void QtPlatform::StartSending() {
  sender_.Start([this](const PointerReport& r) { CameBack(r); }, [this](uint16_t vk, bool down) { CameBack(vk, down); }, FindLetter);
  if (sender_.Fd() >= 0) {
    sent_ = std::make_unique<QSocketNotifier>(sender_.Fd(), QSocketNotifier::Read);
    QObject::connect(sent_.get(), &QSocketNotifier::activated, &here_, [this] { sender_.Dispatch(); });
  }
  speed_ = std::make_unique<linuxspeed::PointerSpeed>();
  speed_->Prepare(speedLevel_);
}

void QtPlatform::StopSending() {
  sent_.reset();
  sender_.Stop();
  speed_.reset();
  clicks_.clear();
  passEnd_.stop();
  if (pass_ != Pass::No) desktop_->LetThroughEnd();
  pass_ = Pass::No;
  if (held_) guard::Button(held_ = false);
}

bool QtPlatform::LookAtSending() { return sender_.Check(); }

void QtPlatform::CameBack(const PointerReport& r) {
  if ((r.leftUp || r.wheel) && pass_ == Pass::Yes && !held_ && clicks_.empty()) passEnd_.start();
  if (sentPointer_) sentPointer_(r);
}
void QtPlatform::CameBack(uint16_t vk, bool down) {
  if (sentKey_) sentKey_(vk, down);
}

void QtPlatform::SendChord(uint16_t chord) { Send(chord, InFront(desktop_->Windows())); }
void QtPlatform::SendOwnKey(uint16_t chord) { Send(chord, ShowApp::Other); }

// "End the show" on a button. While Esc is taken it would only come back to us, so it is given back first, and stays there
// until the show has got it.
void QtPlatform::Send(uint16_t chord, ShowApp front) {
  if (!Ready()) return;
  if (chord != VK_ESCAPE) return Press(chord, front);
  ++escSending_;
  const auto sent = std::make_shared<bool>(false);
  const auto press = [this, sent, chord, front] {
    if (*sent) return;
    *sent = true;
    if (Ready()) Press(chord, front);
    QTimer::singleShot(kPatience, &here_, [this] {
      --escSending_;
      NeedEsc(stays_);
    });
  };
  if (!escTaken_) return press();
  escTaken_ = false;
  desktop_->TakeEsc(false, press);
  if (!*sent) QTimer::singleShot(kPatience, &here_, press);
}

void QtPlatform::NeedEsc(bool stays) {
  guard::Stays(stays_ = stays);
  const bool take = stays && !escSending_ && desktop_->Can().esc == Abilities::TakesEsc;
  if (take == escTaken_) return;
  escTaken_ = take;
  desktop_->TakeEsc(take, [] {});
}

// -------------------------------------------------------------------------- mouse
// In the order in which they came, and only once the desktop lets them through.
void QtPlatform::Mouse(std::function<void()> what) {
  passEnd_.stop();
  clicks_.push_back(std::move(what));
  if (pass_ == Pass::Asked) return;
  if (pass_ == Pass::Yes) return Through(round_);
  pass_ = Pass::Asked;
  const int round = ++round_;
  desktop_->LetThrough([this, round] { Through(round); });
  if (pass_ == Pass::Asked) QTimer::singleShot(kPatience, &here_, [this, round] { Through(round); });
}

void QtPlatform::Through(int round) {
  if (round != round_ || pass_ == Pass::No) return;  // too late, or for the second time
  pass_ = Pass::Yes;
  std::vector<std::function<void()>> now;
  now.swap(clicks_);
  for (const auto& f : now) f();
}

void QtPlatform::MouseClick() {
  if (Ready()) Mouse([this] { Click(); });
}

void QtPlatform::MouseButton(bool down) {
  if (down == held_ || (down && !Ready())) return;
  guard::Button(held_ = down);
  Mouse([this, down] { Button(down); });
}

void QtPlatform::ReleaseMouse() {
  if (held_) MouseButton(false);
}

void QtPlatform::FinishClicks() {
  Through(round_);
  passEnd_.stop();
  pass_ = Pass::No;
}

void QtPlatform::MouseMove(int dx, int dy) {
  if (!Ready()) return;
  if (held_) Mouse([this, dx, dy] { Move(dx, dy); });
  else Move(dx, dy);
}

void QtPlatform::MouseWheel(int steps) {
  if (steps && Ready()) Mouse([this, steps] { Wheel(steps); });
}

void QtPlatform::HoldPointerSpeed(int level) {
  if (speed_) speed_->Hold(level);
}
void QtPlatform::ReleasePointerSpeed() {
  if (speed_) speed_->Release();
}

// -------------------------------------------------------------------------- presentation, pointer
ShowState QtPlatform::Show() {
  if (!desktop_->Can().sees) return {};
  return FindShow(desktop_->Windows(), desktop_->Screens());
}

// As on a Mac: not where a show is under the pointer. If nobody knows where that is: not while there is one.
bool QtPlatform::CanPan() {
  if (!desktop_->Can().sees) return false;
  const std::vector<DisplayBox> places = desktop_->Screens();
  const std::vector<WindowInfo> windows = desktop_->Windows();
  if (!FindShow(windows, places).open) return true;
  double x = 0, y = 0;
  return desktop_->Pointer(&x, &y) && !OnShow(Boxes(windows, places), places, x, y);
}

void QtPlatform::Recenter() {
  const Abilities can = desktop_->Can();
  if (!can.sees || !can.places) return;
  const std::vector<DisplayBox> places = desktop_->Screens();
  int at = Show().screen;
  for (size_t i = 0; i < places.size() && at < 0; ++i)
    if (places[i].main) at = int(i);
  if (at < 0 && places.size() == 1) at = 0;
  if (at >= 0) desktop_->PointerTo(at);
}

// An effect that starts where the pointer is, but that is in the presenter view: the audience would not see it.
void QtPlatform::IntoShow() {
  const Abilities can = desktop_->Can();
  if (!can.sees || !can.places) return;
  const std::vector<DisplayBox> places = desktop_->Screens();
  const std::vector<WindowBox> boxes = Boxes(desktop_->Windows(), places);
  const int view = PresenterWindow(boxes, places, Show().screen);
  double x = 0, y = 0;
  if (view < 0 || !desktop_->Pointer(&x, &y)) return;
  const WindowBox& w = boxes[size_t(view)];
  if (DisplayAt(places, x, y) == DisplayAt(places, w.x + w.w / 2, w.y + w.h / 2) && !desktop_->IntoShow()) Recenter();
}

void QtPlatform::KeepInShow(bool on) {
  if (on == std::exchange(boxed_, on)) return;
  const Abilities can = desktop_->Can();
  const std::vector<DisplayBox> places = desktop_->Screens();
  const int at = on && can.sees && places.size() > 1 ? Show().screen : -1;
  double x = 0, y = 0;
  if (at >= 0 && can.places && desktop_->Pointer(&x, &y) && DisplayAt(places, x, y) != at) desktop_->PointerTo(at);
  desktop_->KeepOn(at);
}

// -------------------------------------------------------------------------- screen
bool QtPlatform::CanShow(Effect e) {
  const Abilities can = desktop_->Can();
  return e == Effect::Magnifier ? can.lens : can.draws;
}

void QtPlatform::SetLook(const Settings& s) {
  desktop_->SetLook(s);
  speedLevel_ = s.pointerSpeed;
  if (speed_) speed_->Prepare(speedLevel_);
}

void QtPlatform::SetEffect(Effect e) {
  shown_ = e;
  guard::Effect(e != Effect::None);
  desktop_->SetEffect(e);
}

// Only with a second screen, and never on one the audience sees.
void QtPlatform::ShowClock(const ClockView& v) {
  const Abilities can = desktop_->Can();
  const std::vector<DisplayBox> places = desktop_->Screens();
  const int at = can.draws && can.sees && places.size() > 1 ? ClockScreen(Boxes(desktop_->Windows(), places), places) : -1;
  if (at < 0) return desktop_->HideClock();
  desktop_->ShowClock(v, at);
}
