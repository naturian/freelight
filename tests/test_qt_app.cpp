// SPDX-License-Identifier: MIT
// Linux: the small things around the app, without a desktop: the menu of the tray, starting at login, who else wants the remote,
// and what is left after a crash or a hang. (With a desktop: tests/nested/app.sh.)
#include <QtWidgets/QApplication>

#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <fstream>

#include "../linux/input_linux.h"
#include "../qt/app_qt.h"
#include "../qt/guard_linux.h"
#include "../qt/notes_qt.h"
#include "../qt/tray_qt.h"

static int g_failures = 0;
#define CHECK(...)                                            \
  do {                                                        \
    const bool ok = (__VA_ARGS__);                            \
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", #__VA_ARGS__); \
    if (!ok) ++g_failures;                                    \
  } while (0)

std::string DesktopExec(const std::string& path);  // src/settings.cpp

namespace {

struct Host : QtUiHost {
  Settings s;
  std::string log;
  bool one = false, two = true, ink = false, timer = false, login = false;
  std::vector<Note> notes;
  Settings& Prefs() override { return s; }
  void PrefsChanged() override { log += " changed"; }
  std::wstring StatusLine() override { return L"Spotlight 2 & co"; }
  int StatusLevel() override { return 1; }
  void TryEffect(Effect) override {}
  bool CanTry(Effect) override { return true; }
  void Escape() override {}
  void Preview(Effect) override {}
  bool HasActionButton(Model) override { return true; }
  bool HasPointerSpeed() override { return true; }
  bool HasPressure(Model) override { return true; }
  LPARAM RemoteButtons(Model) override { return 0; }
  LPARAM RemoteSeen(Model) override { return 0; }
  bool RemoteConnected(Model m) override { return m == SPOTLIGHT_1 ? one : two; }
  std::wstring TimerLine() override { return L"12:34 left"; }
  bool TimerRunning() override { return timer; }
  void ToggleTimer() override { timer = !timer, log += " timer"; }
  double BreathMs() override { return -1; }
  void ToggleBreath() override { log += " breath"; }
  void ResetSettings() override {}
  bool Autostart() override { return login; }
  void SetAutostartPref(bool on) override { login = on; }
  void OpenLogFolder() override {}
  std::vector<Note> Notes() override { return notes; }
  std::wstring Message() override { return L"Title\nA longer text that does not fit into a single line of a menu"; }
  bool HasInk() override { return ink; }
  void ClearInk() override { log += " wiped"; }
  void TogglePause() override { s.paused = !s.paused, log += " pause"; }
  void Quit() override { log += " quit"; }
};

QAction* Entry(const QMenu& m, const QString& begin) {
  for (QAction* a : m.actions()) {
    if (a->text().startsWith(begin)) return a;
    if (a->menu())
      if (QAction* b = Entry(*a->menu(), begin)) return b;
  }
  return nullptr;
}

void TestMenu() {
  printf("the menu\n");
  Host h;
  Tray t(&h);
  QMenu m;
  t.Fill(&m);
  const auto has = [&](const char* begin) { return Entry(m, begin) != nullptr; };
  const auto press = [&](const char* begin) {
    if (QAction* a = Entry(m, begin)) a->trigger();
    CHECK(h.log.empty());  // not while the menu is still open
    QCoreApplication::processEvents();
    const std::string log = h.log;
    h.log.clear();
    t.Fill(&m);
    return log;
  };
  CHECK(m.actions()[0]->text() == "Spotlight 2 && co" && !m.actions()[0]->isEnabled() && m.actions()[1]->text() == "Title" && !has("into a single"));
  CHECK(has("Hold lightly") && has("Press hard") && !has("Real laser") && !has("Something") && !Entry(m, "Clear drawing")->isEnabled());
  CHECK(Entry(m, "Hold lightly")->menu()->actions().size() == 6 && Entry(*Entry(m, "Hold lightly")->menu(), "Spotlight")->isChecked());
  CHECK(press("Squarelight") == " changed" && h.s.keys[SPOTLIGHT_2].light == Effect::Squarelight);
  CHECK(Entry(*Entry(m, "Hold lightly")->menu(), "Squarelight")->isChecked());
  CHECK(press("Start the timer") == " timer" && has("Stop the timer (12:34 left)") && press("Stop the timer") == " timer");
  CHECK(press("Pause effects") == " pause" && Entry(m, "Pause effects")->isChecked());
  press("Start at login");
  CHECK(h.login && Entry(m, "Start at login")->isChecked() && press("Quit") == " quit");
  h.one = h.ink = h.s.laserKnown = true;
  h.notes = {notes::PagingUnseen(), notes::ExtensionOld()};
  t.Fill(&m);
  CHECK(has("Spotlight 1: Hold") && has("Spotlight 2: Hold lightly") && has("Real laser") && has("Something does not work yet"));
  CHECK(Entry(m, "Clear drawing")->isEnabled() && press("Clear drawing") == " wiped");
  const int before = int(m.findChildren<QMenu*>().size());
  for (int i = 0; i < 10; ++i) t.Fill(&m);
  CHECK(int(m.findChildren<QMenu*>().size()) == before);
  CHECK(!AppIcon().isNull() && AppIcon(true).pixmap(22).toImage() != AppIcon().pixmap(22).toImage());
  const LinuxInput::Unlock how = LinuxInput::HowToUnlock(OwnRule(), {"/nonexistent"});
  CHECK(how.commands.find(L"/70-freelight.rules'") != std::wstring::npos && access(OwnRule().c_str(), R_OK) == 0);
}

void TestLogin() {
  printf("starting at login\n");
  bool same = true;
  for (const std::string p : {"/usr/bin/freelight", "/home/me/My Apps/Free$light \"2\".AppImage", "/a\\b/100%/`x`"}) {
    same = same && ExecProgram(DesktopExec(p) + " --background") == p;
  }
  CHECK(same && ExecProgram("/usr/bin/freelight --background") == "/usr/bin/freelight");
  const std::string dir = Narrow(AppDataDir(true)), file = dir.substr(0, dir.rfind('/')) + "/autostart/freelight.desktop";
  const auto exec = [&] {
    std::ifstream f(file);
    for (std::string l; std::getline(f, l);)
      if (l.compare(0, 5, "Exec=") == 0) return ExecProgram(l.substr(5));
    return std::string();
  };
  RefreshAutostart();
  CHECK(!AutostartEnabled());
  SetAutostart(true);
  const std::string me = exec();
  CHECK(me.find("test_qt_app") != std::string::npos);
  std::ofstream(file) << "[Desktop Entry]\nExec=\"/bin/true\" --background\n";
  RefreshAutostart();
  CHECK(exec() == "/bin/true");  // the choice of the user
  std::ofstream(file) << "[Desktop Entry]\nExec=\"/gone/Freelight.AppImage\" --background\n";
  RefreshAutostart();
  CHECK(exec() == me);
}

void TestOthers(const std::string& home) {
  printf("other programs\n");
  CHECK(std::wstring(OtherRemoteApp("solaar")) == L"Solaar" && OtherRemoteApp("projecteur") && OtherRemoteApp("logid") && !OtherRemoteApp("login") && !OtherRemoteApp(""));
  const std::string proc = home + "/proc";
  for (const std::string d : {"", "/1", "/7", "/bus"}) mkdir((proc + d).c_str(), 0700);
  std::ofstream(proc + "/1/comm") << "systemd\n";
  std::ofstream(proc + "/bus/comm") << "solaar\n";
  CHECK(!RunningRemoteApp(proc) && !RunningRemoteApp("/nonexistent"));
  std::ofstream(proc + "/7/comm") << "solaar\n";
  CHECK(RunningRemoteApp(proc) != nullptr);
}

// ------------------------------------------------------------------ crash and hang
// This program again as the one that crashes. Each process says what it is.
int BeTheOne(const std::string& how, int young) {
  std::ofstream("/proc/self/coredump_filter") << "0";  // these crashes are no news
  const guard::Role role = guard::Split(young);
  const auto say = [](const char* t) { (void)!write(1, t, strlen(t)); };
  say(role == guard::Role::App ? "app " : role == guard::Role::Again ? "again " : role == guard::Role::CleanUp ? "cleanup " : "giveup ");
  if (how == "goes2" && role == guard::Role::CleanUp) kill(getppid(), SIGTERM), sleep(1);  // told to go while it is being cleaned up
  if (role != guard::Role::App) return 0;
  if (how == "goes") signal(SIGTERM, [](int) {}), kill(getppid(), SIGTERM), sleep(1), _exit(255);  // the session ends: we are told to go, and the desktop goes
  if (how == "goes2") _exit(255);
  if (how == "leaves") guard::Leaving(), raise(SIGSEGV);  // a crash on the way out
  if (how == "crash") signal(SIGSEGV, SIG_DFL), raise(SIGSEGV);
  if (how == "kill") raise(SIGKILL);
  if (how == "hup") return kill(getppid(), SIGHUP), sleep(1), 0;
  if (how == "gone") _exit(255);  // as Qt does it without its compositor
  if (how == "term") {
    signal(SIGTERM, [](int) { (void)!write(1, "told ", 5), _exit(0); });
    kill(getppid(), SIGTERM);
    sleep(10);
  }
  static std::atomic<int> asked{0};
  static std::function<void()> beat;
  static std::mutex m;
  if (how == "hang" || how == "ink" || how == "slow") {
    guard::Watch(how == "slow" ? 5 : 2, [](std::function<void()> b) {
      std::lock_guard<std::mutex> l(m);
      beat = b, ++asked;
    });
    how == "ink" ? guard::Stays(true) : guard::Effect(true);
    if (how != "slow") sleep(20);
    for (int i = 0; i < 6; ++i) {  // it does answer, only late (and a busy PC may make it later still)
      sleep(1);
      std::lock_guard<std::mutex> l(m);
      if (i % 2 && beat) beat();
    }
    guard::Effect(false);
    sleep(7);  // and nothing is on while it does not
  }
  return 0;  // with the thread still waiting
}

struct Child {
  std::string said;
  pid_t pid = 0;
  int out = -1;
  Child(const char* how, const char* young, int ignored = 0) {
    int p[2];
    if (pipe(p)) return;
    fflush(stdout);
    if ((pid = fork()) == 0) {
      dup2(p[1], 1), close(p[0]), close(p[1]);
      if (ignored) signal(ignored, SIG_IGN);  // whoever starts us may have done that, and exec keeps it
      execl("/proc/self/exe", "test_qt_app", "--one", how, young, nullptr);
      _exit(99);
    }
    close(p[1]);
    out = p[0];
  }
  std::string End() {  // what was said, and the exit code
    char b[64];
    for (ssize_t n; (n = read(out, b, sizeof b)) > 0;) said.append(b, size_t(n));
    close(out);
    int status = 0;
    waitpid(pid, &status, 0);
    return said + (WIFSIGNALED(status) ? "signal " + std::to_string(WTERMSIG(status)) : std::to_string(WEXITSTATUS(status)));
  }
};

void TestGuard() {
  printf("a crash, and an app that hangs\n");
  Child fine("fine", "0"), early("crash", "60"), late("crash", "0"), kill("kill", "0"), gone("gone", "0"), term("term", "0"), hang("hang", "0"), slow("slow", "0"),
      goes("goes", "0"), goes2("goes2", "0"), leaves("leaves", "0"), ink("ink", "0"), deaf("crash", "0", SIGCHLD), nohup("hup", "0", SIGHUP), hup("hup", "0");
  const auto is = [](Child& c, const char* want) {
    const std::string got = c.End();
    if (got != want) printf("  wanted: %s\n  got:    %s\n", want, got.c_str());
    return got == want;
  };
  CHECK(is(fine, "app 0"));
  CHECK(is(early, "app giveup 139"));  // or it might go on like that for ever
  CHECK(is(late, "app cleanup again 0"));
  CHECK(is(kill, "app giveup 137"));  // on purpose
  CHECK(is(gone, "app cleanup again 0"));
  CHECK(is(term, "app told 0"));
  CHECK(is(hang, "app cleanup again 0"));
  CHECK(is(slow, "app 0"));
  CHECK(is(goes, "app giveup 255") && is(goes2, "app cleanup giveup 255"));  // no new start in a session that ends, or in the next one
  CHECK(is(leaves, "app giveup 139"));
  CHECK(is(ink, "app cleanup again 0"));
  CHECK(is(deaf, "app cleanup again 0"));
  CHECK(is(nohup, "app 0") && is(hup, "app giveup 129"));
}

}  // namespace

int main(int argc, char** argv) {
  if (argc > 3 && !strcmp(argv[1], "--one")) return BeTheOne(argv[2], atoi(argv[3]));
  std::string home = "/tmp/freelight-app-XXXXXX";
  if (!mkdtemp(&home[0])) return 1;
  setenv("HOME", home.c_str(), 1);
  unsetenv("XDG_CONFIG_HOME");
  unsetenv("XDG_STATE_HOME");
  unsetenv("APPIMAGE");
  g_german = 0;
  LogInit();  // in there
  TestGuard();
  {
    QApplication app(argc, argv);
    TestMenu();
    TestLogin();
    TestOthers(home);
  }
  if (system(("rm -rf '" + home + "'").c_str())) perror("rm");
  printf(g_failures ? "%d FAILED\n" : "all good\n", g_failures);
  return g_failures != 0;
}
