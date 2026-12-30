// SPDX-License-Identifier: MIT
#include "session_qt.h"

#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusPendingCallWatcher>
#include <QtDBus/QDBusPendingReply>

#include "guard_linux.h"
#include "notes_qt.h"

QtSession::QtSession(RemoteLink& spotlight2, RemoteLink& spotlight1) : engine_(*this, spotlight2, spotlight1) {}
QtSession::~QtSession() = default;

void QtSession::Later(std::function<void()> what) {
  QMetaObject::invokeMethod(&here_, [this, what] {
    if (running_) what();
  }, Qt::QueuedConnection);
}

void QtSession::Begin(std::unique_ptr<Desktop> desktop) {
  desktop_ = std::move(desktop);
  settingsPath_ = Narrow(Settings::Path());
  settingsFile_.Take(settingsPath_);
  s_.Load();
  onTimer_ = [this](TimerId id) { engine_.OnTimer(id); };
  sentPointer_ = [this](const PointerReport& r) { engine_.OnPointer(Source::Other, r); };
  sentKey_ = [this](uint16_t vk, bool down) { engine_.OnKey(Source::Other, vk, down); };
  engine_.Start();
  running_ = true;
  active_ = true;
  changing_ = false;
  StartDevices();
}

// The mouse and the screen first: a remote that sleeps may take a while to answer.
void QtSession::End() {
  if (!running_) return;
  EndEffect();
  engine_.Shutdown();
  ReleaseMouse();
  FinishClicks();
  HideCursor(false);
  ReleasePointerSpeed();
  NeedEsc(false);
  HideClock();
  running_ = false;
  onTimer_ = nullptr;
  sentPointer_ = nullptr;
  sentKey_ = nullptr;
  desktop_->Stop();
  guard::Effect(false);  // giving the remotes back may take a while
  // Only what the app itself has changed a moment ago. Everything else is in the file, or was
  // written there by the user in the meantime.
  if (Waiting(TIMER_SAVE)) SaveSettings(s_);
  StopDevices(true);
}

void QtSession::EndEffect() {
  if (engine_.Latched() != Effect::None) engine_.Latch(engine_.Latched());  // switches it off
  engine_.AllReleased();
}

// Their releases may get lost while the PC sleeps.
void QtSession::FallAsleep() {
  if (!running_) return;
  desktop_->Rest();
  EndEffect();
  ReleaseMouse();
  ReleasePointerSpeed();
  ForgetButtons();
  WakeTimers();
}

// uaccess decides who may open the devices, not who keeps them: ours would go on working, and we would type into the
// session of somebody else.
void QtSession::SetActive(bool ours) {
  if (!running_ || ours == active_) return;
  Log("app: %s", ours ? "the screen is ours again" : "another user has the screen, letting go of the remotes");
  if (!ours) FallAsleep();
  active_ = ours;
  ours ? StartDevices() : StopDevices(false);
  engine_.ApplySettings();  // whether we can send has changed
}

void QtSession::AfterEvents() {
  if (running_) NeedEsc(engine_.Stays() || HasInk());
}

// -------------------------------------------------------------------------- what the desktop tells
void QtSession::AbilitiesChanged() {
  if (changing_) return;
  changing_ = true;
  Later([this] {
    changing_ = false;
    if (Shown() != Effect::None && !CanShow(Shown())) EndEffect();
    engine_.ApplySettings();  // which buttons are ours depends on it; also shows it
  });
}

void QtSession::ScreensChanged() {
  Later([this] {
    EndEffect();
    HideClock();  // its screen may be gone, or belong to the audience now
    engine_.RefreshClock();
  });
}

void QtSession::OtherPointer(const PointerReport& r) {
  Later([this, r] { engine_.OnPointer(Source::Other, r); });
}
void QtSession::OtherKey(uint16_t vk, bool down) {
  Later([this, vk, down] { engine_.OnKey(Source::Other, vk, down); });
}
void QtSession::ClockMoved(int x, int y) {
  Later([this, x, y] {
    s_.clockX = x;
    s_.clockY = y;
    engine_.SaveSoon();
  });
}

std::vector<Note> QtSession::Notes() const {
  std::vector<Note> all = desktop_->Notes();
  const Abilities can = desktop_->Can();
  const auto about = [&all](Note::About a) {
    return std::any_of(all.begin(), all.end(), [a](const Note& n) { return n.about == a; });
  };
  // What follows from the abilities, unless the desktop has said it better.
  if (!about(Note::General) && !can.draws) all.push_back(notes::NoDrawing());
  if (!about(Note::General) && !can.sees) all.push_back(notes::NoWindows());
  if (!about(Note::Timer) && !can.sees) all.push_back(notes::TimerByHand());
  if (!about(Note::Drawing) && can.draws && !can.paging) all.push_back(notes::PagingUnseen());
  return all;
}

// -------------------------------------------------------------------------- settings
// settings.ini may also be edited by hand, while we run.
void QtSession::LookAtSettings() {
  if (!running_ || !settingsFile_.Changed(settingsPath_)) return;
  settingsFile_.Take(settingsPath_);  // before reading, so that nothing written meanwhile is missed
  Log("app: settings.ini was edited, reading it again");
  s_.Load();
  engine_.ApplySettings();
}

void QtSession::SaveSettings(const Settings& s) {
  if (settingsFile_.Changed(settingsPath_)) return;  // edited just now: that counts, and is read soon
  s.Save();
  settingsFile_.Take(settingsPath_);
}

void QtSession::TogglePause() {
  LookAtSettings();
  engine_.TogglePause();
}

// -------------------------------------------------------------------------- messages
// The audience would read along, so while anything fills a screen it is only in the menu. Where nobody can tell, the
// desktop decides: GNOME holds back what is not urgent over a full screen by itself.
void QtSession::Notify(const wchar_t* title, const wchar_t* text) {
  notice_ = std::wstring(title) + L"\n" + text;
  noticeAt_ = Now();
  if (!ScreenFilled()) SendNotice(title, text);
}

// Not through the tray icon: without a tray Qt drops them silently.
void QtSession::SendNotice(const std::wstring& title, const std::wstring& text) {
  QDBusMessage m = QDBusMessage::createMethodCall("org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                                                  "org.freedesktop.Notifications", "Notify");
  m << "Freelight" << 0u << "freelight" << QString::fromStdWString(title) << QString::fromStdWString(text) << QStringList()
    << QVariantMap{{"desktop-entry", "freelight"}} << -1;
  auto* w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 5000), &here_);
  const std::wstring shown = title + L"\n" + text;
  QObject::connect(w, &QDBusPendingCallWatcher::finished, &here_, [this, w, shown] {
    w->deleteLater();
    if (!w->isError() || !running_) return;
    Log("app: no notifications here (%s)", qPrintable(w->error().name()));
    if (!ScreenFilled()) Toast(shown);  // short, but better than nothing
  });
}
