// SPDX-License-Identifier: MIT
// Freelight for Linux: an icon in the tray, if there is one, and the settings window (settings_qt.*).
// It passes on what the remotes and the other devices do to the engine (src/engine.*), and gives the remotes back however it
// ends. What of it can be tested without a screen is in session_qt.cpp; how the effects are drawn is up to the desktop (desktop.h).
//   freelight               also shows the settings. If it runs already, that is all
//   freelight --background  as at login
//   freelight --quit        ends the one that is running, and waits for that
//   freelight --demo=laser  developer aid: shows an effect for 5 seconds
#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <xcb/xcb.h>

#include <QtCore/QAbstractEventDispatcher>
#include <QtCore/QFileInfo>
#include <QtCore/QUrl>
#include <QtGui/QDesktopServices>
#include <QtGui/QSessionManager>
#include <QtWidgets/QApplication>

#include <utility>

#include "../linux/input_linux.h"
#include "../src/presenter.h"
#include "app_qt.h"
#include "breath_qt.h"
#include "guard_linux.h"
#include "seat_qt.h"
#include "session_qt.h"
#include "settings_qt.h"
#include "tray_qt.h"

namespace {

struct Remotes {  // there before the engine is, and longer
  Presenter p_[MODEL_COUNT] = {Presenter(SPOTLIGHT_2), Presenter(SPOTLIGHT_1)};
};

class App : Remotes, public QtSession, public QtUiHost {
 public:
  App() : QtSession(p_[SPOTLIGHT_2], p_[SPOTLIGHT_1]), tray_(this) {}
  ~App() override { Stop(); }
  void Start(bool background, Effect demo);
  void Stop();
  void ShowSettings() { ShowSettingsWindow(this); }

  // QtUiHost
  Settings& Prefs() override { return s_; }
  void PrefsChanged() override { engine_.PrefsChanged(); }
  std::wstring StatusLine() override { return engine_.StatusLine(); }
  int StatusLevel() override { return engine_.StatusLevel(); }
  void TryEffect(Effect e) override {
    if (e != Effect::None && CanShow(e)) engine_.Latch(e);
  }
  bool CanTry(Effect e) override { return CanShow(e); }
  bool LensAlwaysLive() override { return LensLive(); }
  void Preview(Effect e) override { engine_.Preview(CanShow(e) ? e : Effect::None); }
  void Escape() override { engine_.OnKey(Source::Other, VK_ESCAPE, true); }
  bool EscEnds() override { return HearsEsc(); }
  bool HasActionButton(Model m) override { return engine_.HasActionButton(m); }
  bool HasPointerSpeed() override { return engine_.HasPointerSpeed(); }
  bool HasPressure(Model m) override { return engine_.HasPressure(m); }
  LPARAM RemoteButtons(Model m) override { return engine_.RemoteButtons(m); }
  bool RemoteConnected(Model m) override { return engine_.RemoteConnected(m); }
  bool AnimationsOn() override { return QtSession::AnimationsOn(); }  // for the engine as well
  bool Typing() override { return Now() - typed_ < 300; }
  std::wstring TimerLine() override { return engine_.TimerLine(); }
  bool TimerRunning() override { return engine_.TimerRunning(); }
  void ToggleTimer() override { engine_.ToggleTimer(); }
  double BreathMs() override { return engine_.BreathMs(); }
  void ToggleBreath() override { engine_.ToggleBreath(); }
  void ResetSettings() override { engine_.ResetToDefaults(); }
  bool Autostart() override { return AutostartEnabled(); }
  void SetAutostartPref(bool on) override {
    SetAutostart(on);
    if (AutostartEnabled() != on) Log("app: could not change starting at login");
  }
  void OpenLogFolder() override { QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdWString(AppDataDir(false)))); }
  std::vector<Note> Notes() override;
  std::wstring Message() override { return Now() - noticeAt_ < 10 * 60000 ? notice_ : L""; }
  bool HasInk() override { return QtSession::HasInk(); }
  void ClearInk() override { QtSession::ClearInk(); }  // for the engine as well
  void TogglePause() override { QtSession::TogglePause(); }
  bool HasTray() override { return tray_.Shown(); }
  void Quit() override { QCoreApplication::quit(); }

  // Platform and DesktopHost, as far as they are about the app
  void StatusChanged() override {
    tray_.Refresh();
    RefreshSettingsWindow();
  }
  void LiveChanged() override {
    RepaintSettingsWindow();
    if (!breathBegins_(engine_.BreathMs()) || PresentationRunning()) return;  // never over the slides
    breath_.time = [this] { return engine_.BreathMs(); };
    breath_.mayShow = [this] { return !PresentationRunning(); };
    breath_.stop = [this] {
      if (engine_.BreathMs() >= 0) engine_.ToggleBreath();
    };
    breath_.Open(!AnimationsOn());
  }
  void Pressed(const demo::What& w) override { SettingsWindowPressed(w); }
  bool SeesMotion(Model m) override {
    if (m == SPOTLIGHT_1) return input_.Hears(Source::Spotlight1);
    return input_.Hears(Source::Spotlight2) || input_.Hears(Source::SharedReceiver);
  }
  void DesktopGone(const char* why) override {
    Log("app: %s, so this is the end", why);
    QMetaObject::invokeMethod(&here_, [] { QCoreApplication::quit(); }, Qt::QueuedConnection);
  }

 private:
  BreathWindow breath_;
  breath::Start breathBegins_;
  void Press(uint16_t chord, ShowApp front) override {
    typed_ = Now();
    QtSession::Press(chord, front);
  }
  void StartDevices() override;
  void StopDevices(bool forGood) override;
  void ForgetButtons() override {
    for (Presenter& p : p_) p.LetGo(~LPARAM(0));
  }
  void Every(int seconds, std::function<void()> what);
  void WakeUp();
  void LookAround();
  void CheckOtherApp(bool first);
  bool Locked() const { return input_.Locked() || SpeedLocked() || !sendingAllowed_; }

  LinuxInput input_;
  std::unique_ptr<QSocketNotifier> heard_;
  SeatWatch seat_;
  Tray tray_;
  const wchar_t* otherApp_ = nullptr;
  double typed_ = -1e9;  // when we sent a key last
  bool started_ = false, otherAppWarned_ = false, sendingAllowed_ = true, locked_ = false;
};

void App::Every(int seconds, std::function<void()> what) {
  auto* t = new QTimer(&here_);
  QObject::connect(t, &QTimer::timeout, &here_, [this, what] {
    if (running_) what();
  });
  t->start(seconds * 1000);
}

void App::Start(bool background, Effect demo) {
  Begin(StartDesktop(*this));
  engine_.ApplySettings();  // also starts what depends on the time: alarm, clock
  QObject::connect(QAbstractEventDispatcher::instance(), &QAbstractEventDispatcher::aboutToBlock, &here_, [this] { AfterEvents(); });
  tray_.Start();
  RefreshAutostart();

  seat_.sleep = [this](bool begins) { begins ? FallAsleep() : WakeUp(); };
  seat_.locked = [this] { FallAsleep(); };
  seat_.active = [this](bool ours) { SetActive(ours); };
  seat_.Start();

  // As on Windows: not when it was started at login. And never by itself over a show.
  const bool firstRun = !s_.welcomed;
  if ((firstRun || !background) && !PresentationRunning()) ShowSettings();
  if (firstRun) {
    s_.welcomed = true;
    SaveSettings(s_);
    Notify(Tr(L"Freelight is running", L"Freelight läuft"),
           Locked() ? Tr(L"Linux does not let it use the Spotlight yet. The settings show what to do.",
                         L"Linux lässt es noch nicht an den Spotlight. Was zu tun ist, steht in den Einstellungen.")
                    : Tr(L"Hold the highlight button for the spotlight, press it hard (Spotlight 1: press twice, then hold) for the "
                         L"second one. For the settings, start Freelight again.",
                         L"Highlight-Taste halten für den ersten Effekt, fest drücken (Spotlight 1: doppelt drücken, dann halten) für "
                         L"den zweiten. Für die Einstellungen starte Freelight noch einmal."));
  }
  locked_ = Locked();
  CheckOtherApp(true);
  Every(2, [this] { LookAround(); });
  Every(30, [this] { CheckOtherApp(false); });

  if (demo != Effect::None) {
    engine_.Latch(demo);
    QTimer::singleShot(5000, &here_, [this, demo] {
      if (running_ && engine_.Latched() == demo) engine_.Latch(demo);
    });
  }
}

void App::Stop() {
  if (!running_) return;
  guard::Leaving();
  breath_.Close();
  CloseSettingsWindow();  // a slider may still show its preview
  End();
}

void App::StartDevices() {
  StartSending();
  sendingAllowed_ = CanSend();
  input_.Start([this](Source from, const PointerReport& r) { engine_.OnPointer(from, r); },
               [this](Source from, uint16_t vk, bool down) { engine_.OnKey(from, vk, down); });
  if (input_.Fd() >= 0) {
    heard_ = std::make_unique<QSocketNotifier>(input_.Fd(), QSocketNotifier::Read);
    QObject::connect(heard_.get(), &QSocketNotifier::activated, &here_, [this] { input_.Dispatch(); });
  }
  if (std::exchange(started_, true)) {
    for (Presenter& p : p_) p.Pause(false);
    return;
  }
  for (Model m : {SPOTLIGHT_2, SPOTLIGHT_1}) {
    p_[m].Configure(engine_.PresenterConfig(m));
    p_[m].Start([this](WPARAM w, LPARAM l) {  // from its own threads
      QMetaObject::invokeMethod(&here_, [this, w, l] {
        if (running_ && active_) engine_.OnRemoteEvent(w, l);
      }, Qt::QueuedConnection);
    });
  }
}

void App::StopDevices(bool forGood) {
  heard_.reset();
  input_.Stop();
  StopSending();
  if (forGood) {
    for (Presenter& p : p_) p.Stop();
    return;
  }
  for (Presenter& p : p_) p.Pause(true, false);  // both at once: each may take a while
  for (Presenter& p : p_) p.WaitPaused();
}

void App::WakeUp() {
  FallAsleep();  // what still came in on the way
  QTimer::singleShot(1500, &here_, [this] {
    if (!running_ || !active_) return;
    Log("app: awake again, looking for the remotes");
    input_.Check();
    for (Presenter& p : p_) p.Rescan(), p.Reconfigure();  // whichever applies
  });
}

void App::LookAround() {
  LookAtSettings();
  if (!active_) return;
  input_.Check();
  const bool changed = LookAtSending();
  sendingAllowed_ = CanSend();
  if (changed) engine_.ApplySettings();  // which buttons are ours depends on it; also shows it
  else if (Locked() != locked_) StatusChanged();
  locked_ = Locked();
}

std::vector<Note> App::Notes() {
  std::vector<Note> all;
  if (Locked()) {
    const LinuxInput::Unlock how = LinuxInput::HowToUnlock(OwnRule());
    all.push_back({Note::General, how.why, true, how.commands});
  }
  for (Note& n : QtSession::Notes()) all.push_back(std::move(n));
  return all;
}

void App::CheckOtherApp(bool first) {
  const wchar_t* running = RunningRemoteApp();
  if (!first && running == otherApp_) return;
  otherApp_ = running;
  engine_.SetOtherApp(running);
  Log("app: other programs for the remote: %s", running ? Narrow(running).c_str() : "none");
  StatusChanged();
  if (running && !otherAppWarned_) {
    otherAppWarned_ = true;
    Notify((std::wstring(running) + Tr(L" is running", L" läuft")).c_str(),
           Tr(L"It also controls the remote and will fight with Freelight. Quit or uninstall it.",
              L"Es steuert den Spotlight ebenfalls und stört Freelight. Beende oder deinstalliere es."));
  }
  if (!running && !first)
    for (Presenter& p : p_) p.Reconfigure();
}

// Is there a desktop to talk to? KWin may be there again a moment after a crash; an X server never is.
bool HaveDisplay(int patience) {
  const char *wayland = getenv("WAYLAND_DISPLAY"), *dir = getenv("XDG_RUNTIME_DIR");
  if (!wayland || !*wayland) {
    xcb_connection_t* x = xcb_connect(nullptr, nullptr);
    const bool ok = x && !xcb_connection_has_error(x);
    xcb_disconnect(x);
    return ok;
  }
  sockaddr_un to{};
  to.sun_family = AF_UNIX;
  const std::string path = *wayland == '/' || !dir ? wayland : std::string(dir) + "/" + wayland;
  if (path.size() >= sizeof to.sun_path) return true;
  strcpy(to.sun_path, path.c_str());
  for (const double end = NowMs() + patience * 1000.;;) {
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    const bool ok = connect(fd, reinterpret_cast<const sockaddr*>(&to), sizeof to) == 0;
    close(fd);
    if (ok || NowMs() > end) return ok;
    Sleep(300);
  }
}

// After a crash that is the end: the remotes still leave their buttons to somebody who is gone. Take them over once more, all
// that Freelight may have had, and give them back properly.
void GiveRemotesBack() {
  if (EnumerateHid(0x046D, false).empty()) return;
  Presenter p[MODEL_COUNT] = {Presenter(SPOTLIGHT_2), Presenter(SPOTLIGHT_1)};
  Presenter::Config c;
  c.divertTap = c.divertAction = true;
  c.divertKeys = {hidpp::CID_BACK, hidpp::CID_BACK_HOLD, hidpp::CID_NEXT, hidpp::CID_NEXT_HOLD, hidpp::CID_LASER_SHORT};
  c.pointerSpeed = hidpp::kSpeedDefault + 1;
  for (Presenter& r : p) r.Configure(c), r.Start([](WPARAM, LPARAM) {});
  for (const double end = NowMs() + 5000; NowMs() < end && !p[0].Connected() && !p[1].Connected();) Sleep(100);
  Sleep(700);
  for (Presenter& r : p) r.Stop();
}

// After a crash the system may keep the memory of a program on the disk. Not ours: the magnifier has a picture of the screen in it.
void KeepMemoryPrivate() {
  if (FILE* f = fopen("/proc/self/coredump_filter", "w")) fputs("0", f), fclose(f);
}

// However we are told to go, it is the same way out: the remotes must get their buttons back.
int g_signal[2] = {-1, -1};
void QuitOnSignals(QCoreApplication& a) {
  if (pipe(g_signal)) return;
  auto* n = new QSocketNotifier(g_signal[0], QSocketNotifier::Read, &a);
  QObject::connect(n, &QSocketNotifier::activated, &a, [] {
    char c;
    if (read(g_signal[0], &c, 1) == 1) Log("app: signal %d", c), QCoreApplication::quit();
  });
  for (const int s : {SIGTERM, SIGINT, SIGHUP})
    if (guard::Heeds(s)) signal(s, [](int sig) {
      const char c = char(sig);
      (void)!write(g_signal[1], &c, 1);
    });
  signal(SIGPIPE, SIG_IGN);
}

int Run(int argc, char** argv, bool background) {
  QApplication a(argc, argv);
  QuitOnSignals(a);
  a.setApplicationName("Freelight");
  QGuiApplication::setDesktopFileName("freelight");
  a.setQuitOnLastWindowClosed(false);
  // Whether it starts at login is decided by its own switch, not by what ran at the last logout.
  QObject::connect(&a, &QGuiApplication::saveStateRequest, &a, [](QSessionManager& s) { s.setRestartHint(QSessionManager::RestartNever); });
  QObject::connect(&a, &QGuiApplication::commitDataRequest, &a, [](QSessionManager& s) { s.setRestartHint(QSessionManager::RestartNever); });

  OneInstance one;
  if (one.Start(background ? "Here" : "ShowSettings") == OneInstance::Told) {
    Log("Freelight is running already");
    return 0;
  }
  Effect demo = Effect::None;
  for (const QString& s : a.arguments())
    if (s.startsWith("--demo=")) demo = EffectFromKey(s.mid(7).toStdString(), Effect::None);
  Log("Freelight %s starting (%s, Qt %s, %s)", Narrow(APP_VERSION).c_str(), qPrintable(QSysInfo::prettyProductName()), qVersion(),
      qPrintable(QGuiApplication::platformName()));
  a.setWindowIcon(AppIcon());
  App app;
  one.show = [&app] { app.ShowSettings(); };
  one.quit = [] { QCoreApplication::quit(); };
  app.Start(background, demo);
  guard::Watch(8, [&a](std::function<void()> beat) { QMetaObject::invokeMethod(&a, beat, Qt::QueuedConnection); });
  const int code = a.exec();
  app.Stop();
  Log("Freelight exiting");
  return code;
}

}  // namespace

int main(int argc, char** argv) {
  const auto has = [&](const char* what) {
    return std::any_of(argv + 1, argv + argc, [what](const char* a) { return !strcmp(a, what); });
  };
  if (has("--quit")) {
    QCoreApplication a(argc, argv);
    return OneInstance::End() ? 0 : 1;
  }
  KeepMemoryPrivate();
  const guard::Role role = guard::Split();
  LogInit();
  if (role == guard::Role::CleanUp || role == guard::Role::GiveUp) {
    Log("guard: Freelight ended in the middle of something, taking back what it left behind");
    {
      QCoreApplication a(argc, argv);
      CleanUpDesktops();
    }
    if (role == guard::Role::GiveUp) GiveRemotesBack();
    return 0;
  }
  if (!HaveDisplay(role == guard::Role::Again ? 10 : 0)) {
    Log("Freelight needs a desktop, and there is none");
    fputs(Tr("Freelight needs a desktop, and there is none here.\n", "Freelight braucht einen Desktop, und hier ist keiner.\n"), stderr);
    if (role == guard::Role::Again) GiveRemotesBack();
    return 0;
  }
  return Run(argc, argv, role == guard::Role::Again || has("--background"));
}
