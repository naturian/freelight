// SPDX-License-Identifier: MIT
// Linux and macOS: settings.ini, the report descriptor reader, and (Linux, as root) the real hidraw code with
// the simulated remote plugged into the kernel.
//   test_linux [path of virtual_remote]
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>

#include "../src/presenter.h"
#include "../src/look.h"
#include "../src/settings.h"

std::string DesktopExec(const std::string& path);

static int g_failures = 0;
#define CHECK(c)                                                    \
  do {                                                              \
    const bool ok = (c);                                            \
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", #c);                 \
    fflush(stdout);                                                 \
    if (!ok) ++g_failures;                                          \
  } while (0)

static void TestText() {
  printf("text and keys\n");
  CHECK(Narrow(L"Größe 14:50 – „Weiter“ 😀") == "Größe 14:50 – „Weiter“ 😀");
  CHECK(Widen("Größe – 😀") == L"Größe – 😀");
  CHECK(Widen("a\xFFz") == L"a\uFFFDz" && Widen("\xE2\x82") == L"\uFFFD\uFFFD");
  g_german = 1;
  CHECK(ChordName(CHORD_CTRL | CHORD_SHIFT | VK_F5) == L"Strg + Umschalt + F5" && ChordName(VK_PRIOR) == L"Bild auf");
  CHECK(ChordName('K') == L"K" && ChordName(CHORD_ALT | '7') == L"Alt + 7");
  g_german = -1;
#ifndef __APPLE__  // which asks the system instead
  setenv("LC_ALL", "de_AT.UTF-8", 1);
  CHECK(German());
  g_german = -1;
  setenv("LC_ALL", "en_US.UTF-8", 1);
  CHECK(!German());
#endif
}

#ifdef __APPLE__
static const char kConfig[] = "/Library/Application Support/Freelight", kState[] = "/Library/Logs/Freelight";
#else
static const char kConfig[] = "/config/freelight", kState[] = "/state/freelight";
#endif

// The rectangle was an effect of its own up to 1.1.
static void TestSquarelight(const std::string& home) {
  printf("settings.ini with the old rectangle\n");
  const std::string ini = home + kConfig + "/settings.ini";
  const auto from = [&](const char* text) {
    { std::ofstream(ini) << text; }
    Settings s;
    s.Load();
    return s;
  };
  Settings s = from("[Buttons]\nLightPress=squarelight\n[Look]\nSquareWidth=560\nSpotlightSize=300\n");
  CHECK(s.keys[0].light == Effect::Spotlight && s.keys[0].second == Effect::Laser && !s.spotDraw);
  CHECK(s.spotForm == int(Form::Angular) && s.spotRatio == 18 && s.spotRadius == 210);
  const HoleShape h = HoleFor(OverlayParams::From(s), 1);
  CHECK(std::abs(h.halfW - 280) <= 3 && std::abs(h.halfH - 157) <= 3);  // as large as it was
  s.Save();
  s.spotForm = 0, s.Save(), s.Load();
  CHECK(s.spotForm == 0);  // only once
  // With the spotlight on the same remote that one stays as it was, and no button is left without an effect.
  s = from("[Buttons]\nHardPress=squarelight\nActionDouble=squarelight\n[Look]\nSquareDraw=1\nSpotlightSize=300\n");
  CHECK(s.keys[0].light == Effect::Spotlight && s.keys[0].second == Effect::Spotlight && s.keys[0].act[G_ACTION2] == KeyAction::HoldSpotlight);
  CHECK(s.spotForm == int(Form::Round) && s.spotRadius == 300 && s.spotDraw && !s.Draws(SPOTLIGHT_2, false) && s.Draws(SPOTLIGHT_2, true));
  s = from("[Look]\nSquareDraw=1\nSquareWidth=900\n");  // never used
  CHECK(s.spotForm == int(Form::Round) && s.spotRadius == Settings().spotRadius && !s.spotDraw);
  unlink(ini.c_str());
}

static void TestSettings(const std::string& home) {
  printf("settings.ini\n");
  CHECK(Narrow(Settings::Path()) == home + kConfig + "/settings.ini");
  Settings s;
  s.keys[0].act[G_NEXT_HOLD] = KeyAction::MoveScroll;
  s.keys[1].act[G_TAP2] = KeyAction::Custom;
  s.keys[1].chord[G_TAP2] = CHORD_CTRL | (VK_F1 + 8);
  s.keys[1].light = Effect::Draw;
  s.laserColor = 0x12AB9F;
  s.alarmAt = 890;
  s.clockX = -120;
  s.freeze = true;
  s.lensForm = int(Form::Angular), s.spotRatio = 13, s.lensRatio = 35;
  s.Save();
  {  // what somebody else wrote into it must survive
    std::ofstream f(home + kConfig + "/settings.ini", std::ios::app);
    f << "\n; a comment\n[Mine]\nkey = \"quoted value\"\n";
  }
  s.talkMinutes = 47;
  s.Save();
  Settings r;
  r.Load();
  CHECK(r.keys[0].act[G_NEXT_HOLD] == KeyAction::MoveScroll && r.keys[1].act[G_TAP2] == KeyAction::Custom);
  CHECK(r.keys[1].chord[G_TAP2] == (CHORD_CTRL | (VK_F1 + 8)) && r.keys[1].light == Effect::Draw);
  CHECK(r.laserColor == 0x12AB9F && r.alarmAt == 890 && r.clockX == -120 && r.freeze && r.talkMinutes == 47);
  CHECK(r.spotForm == int(Form::Round) && r.lensForm == int(Form::Angular) && r.spotRatio == 13 && r.lensRatio == 35);
  r.spotForm = 7, r.lensForm = -1, r.spotRatio = 0, r.lensRatio = 99, r.Sanitize();
  CHECK(r.spotForm == 0 && r.lensForm == 0 && r.spotRatio == 10 && r.lensRatio == 40);
  std::ifstream f(home + kConfig + "/settings.ini");
  const std::string all((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  CHECK(all.find("; a comment\n[Mine]\nkey = \"quoted value\"\n") != std::string::npos);
  size_t talk = 0;
  for (size_t at = 0; (at = all.find("[Talk]", at)) != std::string::npos; ++at) ++talk;
  CHECK(talk == 1);
  wchar_t v[64];
  GetPrivateProfileStringW(L"mine", L"KEY", L"", v, 64, Settings::Path().c_str());
  CHECK(std::wstring(v) == L"quoted value");
  GetPrivateProfileStringW(L"Mine", L"key", L"", v, 7, Settings::Path().c_str());
  CHECK(std::wstring(v) == L"quoted");
  CHECK(int(GetPrivateProfileIntW(L"Mine", L"missing", -1, Settings::Path().c_str())) == -1);
  // A link to a file somewhere else stays a link.
  const std::string ini = home + kConfig + "/settings.ini", other = home + "/mine.ini";
  CHECK(rename(ini.c_str(), other.c_str()) == 0 && symlink(other.c_str(), ini.c_str()) == 0);
  s.talkMinutes = 12;
  s.Save();
  char target[256] = {};
  CHECK(readlink(ini.c_str(), target, sizeof target - 1) > 0 && other == target);
  r.Load();
  CHECK(r.talkMinutes == 12);
  Settings fresh;
  unlink((home + kConfig + "/settings.ini").c_str());
  fresh.Load();
  CHECK(fresh.keys[0].act[G_ACTION2] == KeyAction::Breathe && fresh.alarmAt == -1);
  CHECK(!AutostartEnabled());
  SetAutostart(true);
  CHECK(AutostartEnabled());
#ifndef __APPLE__
  CHECK(DesktopExec("/opt/100% my \"$apps\"/a`b\\c") ==
        "\"/opt/100%% my \\\\\"\\\\$apps\\\\\"/a\\\\`b\\\\\\\\c\"");
#endif
  SetAutostart(false);
  CHECK(!AutostartEnabled());
}

// No room left while the file for another computer is made: that is said, and what was there stays.
static void TestNoRoom(const std::string& home) {
  printf("no room for the file\n");
  const std::wstring file = Widen(home + "/there.ini");
  Settings s;
  s.talkMinutes = 47;
  CHECK(s.Export(file));
  rlimit was{};
  getrlimit(RLIMIT_FSIZE, &was);
  rlimit small = was;
  small.rlim_cur = 1100;
  signal(SIGXFSZ, SIG_IGN);
  setrlimit(RLIMIT_FSIZE, &small);
  const bool written = Settings().Export(file);
  setrlimit(RLIMIT_FSIZE, &was);
  CHECK(!written);
  Settings r;
  CHECK(r.Import(file) && r.talkMinutes == 47);
  const std::string fresh = home + "/there.ini.new";  // the same where it is saved
  CHECK(access(fresh.c_str(), F_OK) != 0 && mkdir(fresh.c_str(), 0700) == 0);
  CHECK(!Settings().Export(file) && r.Import(file) && r.talkMinutes == 47);
  rmdir(fresh.c_str());
  CHECK(symlink((home + "/there.ini").c_str(), (home + "/link.ini").c_str()) == 0);
  CHECK(Settings().Export(Widen(home + "/link.ini")) && r.Import(file) && r.talkMinutes == Settings().talkMinutes);
}

static void TestDescriptor() {
  printf("report descriptors\n");
  const uint8_t two[] = {0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x85, 0x02, 0x05, 0x09, 0x19, 0x01,
                         0x29, 0x10, 0x75, 0x01, 0x95, 0x10, 0x81, 0x02, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x75, 0x0C,
                         0x95, 0x02, 0x81, 0x06, 0xC0, 0xC0,  // a mouse: 16 buttons, 2 x 12 bits
                         0x06, 0x00, 0xFF, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x11, 0x75, 0x08, 0x95, 0x13, 0x09, 0x02, 0x81,
                         0x00, 0x09, 0x02, 0x91, 0x00, 0xC0};
  const auto v = ParseReportDescriptor(two, sizeof two);
  CHECK(v.size() == 2);
  if (v.size() == 2) {
    CHECK(v[0].usagePage == 1 && v[0].usage == 2 && v[0].reportId == 2 && v[0].inLen == 6 && v[0].outLen == 0);
    CHECK(v[1].usagePage == 0xFF00 && v[1].usage == 2 && v[1].reportId == 0x11 && v[1].inLen == 20 && v[1].outLen == 20);
  }
  for (size_t n = 0; n < sizeof two; ++n) ParseReportDescriptor(two, n);  // cut off anywhere: no crash
}

// ------------------------------------------------------------------ through the kernel
#ifdef __linux__
static std::mutex g_m;
static std::vector<std::pair<WPARAM, LPARAM>> g_events;
static void Collect(WPARAM w, LPARAM l) {
  std::lock_guard<std::mutex> lk(g_m);
  g_events.push_back({w, l});
}
static bool Seen(WPARAM w, LPARAM l, bool any = false) {
  std::lock_guard<std::mutex> lk(g_m);
  for (auto& e : g_events)
    if (e.first == w && (any || e.second == l)) return true;
  return false;
}
static bool Wait(const std::function<bool()>& what, int ms) {
  for (const double end = NowMs() + ms; NowMs() < end; Sleep(20))
    if (what()) return true;
  return what();
}

struct Remote {
  pid_t pid = 0;
  int in = -1;
  bool Plug(const std::string& exe, const char* mode) {
    int p[2];
    if (pipe(p)) return false;
    pid = fork();
    if (pid == 0) {
      dup2(p[0], 0);
      close(p[0]);
      close(p[1]);
      execl(exe.c_str(), exe.c_str(), mode, nullptr);
      _exit(127);
    }
    close(p[0]);
    in = p[1];
    Sleep(300);
    int st = 0;
    if (waitpid(pid, &st, WNOHANG) == pid) {
      printf("  the virtual remote did not start (code %d)\n", WEXITSTATUS(st));
      close(in);
      return false;
    }
    return true;
  }
  void Say(const std::string& s) {
    const std::string l = s + "\n";
    if (write(in, l.data(), l.size()) < 0) perror("write");
  }
  void Unplug() {
    close(in);
    waitpid(pid, nullptr, 0);
  }
};

static void TestKernel(const std::string& exe, const char* mode) {
  printf("through the kernel: %s\n", mode);
  const Model model = std::string(mode) == "one" ? SPOTLIGHT_1 : SPOTLIGHT_2;
  const WPARAM tag = WPARAM(model) << 8;
  Remote r;
  if (!r.Plug(exe, mode)) {
    ++g_failures;
    return;
  }
  CHECK(Wait([] { return !EnumerateHid(0x046D, true).empty(); }, 3000));
  for (auto& i : EnumerateHid(0x046D, true))
    printf("        %s %04X:%04X usage %04X:%04X report %02X in %d out %d '%s'\n", Narrow(i.path).c_str(), i.vid, i.pid,
           i.usagePage, i.usage, i.reportId, i.inLen, i.outLen, Narrow(i.product).c_str());
  g_events.clear();
  Presenter p(model), other(model == SPOTLIGHT_1 ? SPOTLIGHT_2 : SPOTLIGHT_1);
  Presenter::Config c;
  c.divertTap = true;
  c.divertKeys = {0x00DC, 0x00DA};
  c.moveKeys = {0x00DA};
  p.Configure(c);
  p.Start(Collect);
  other.Start(Presenter::Sink());
  CHECK(Wait([&] { return p.Connected(); }, 15000));
  CHECK(p.Battery() == (model == SPOTLIGHT_1 ? 70 : 83));
  CHECK(p.Transport() == (std::string(mode) == "bluetooth" ? 2 : 1));
  CHECK(p.HasHaptics() && p.HasPointerSpeed() && !other.Connected());
  r.Say("press 00DC");
  CHECK(Wait([&] { return Seen(PE_BUTTONS | tag, BTN_BACK_HOLD); }, 2000));
  r.Say("press");
  CHECK(Wait([&] { return Seen(PE_BUTTONS | tag, 0); }, 2000));
  r.Say("press 00DA");
  Wait([&] { return Seen(PE_BUTTONS | tag, BTN_NEXT_HOLD); }, 2000);
  r.Say("move -5 700");
  CHECK(Wait([&] {
    std::lock_guard<std::mutex> lk(g_m);
    for (auto& e : g_events)
      if (e.first == (PE_MOVE | tag) && GET_X_LPARAM(e.second) == -5 && GET_Y_LPARAM(e.second) == 700) return true;
    return false;
  }, 2000));
  r.Say("press");
  if (model == SPOTLIGHT_2) {
    r.Say("force 300");
    CHECK(Wait([&] { return Seen(PE_BUTTONS | tag, BTN_HARD); }, 2000));
    r.Say("force 0");
  }
  Sleep(200);
  r.Unplug();
  CHECK(Wait([&] { return !p.Connected() && Seen(PE_DISCONNECTED | tag, 0, true); }, 5000));
  {
    std::lock_guard<std::mutex> lk(g_m);
    g_events.clear();
  }
  if (!r.Plug(exe, mode)) {
    ++g_failures;
    return;
  }
  CHECK(Wait([&] { return p.Connected(); }, 20000));  // noticed without being told
  r.Say("press 00DC");
  CHECK(Wait([&] { return Seen(PE_BUTTONS | tag, BTN_BACK_HOLD); }, 2000));
  p.Stop();
  other.Stop();
  r.Unplug();
}

#endif

// What up to 1.1.0 wrote is gone, and its folder only if nothing else is in there.
void TestOldLog(const std::string& home) {
#ifndef FREELIGHT_LOG
  printf("the log of an earlier version\n");
  const std::string dir = home + kState, log = dir + "/freelight.log", other = dir + "/other";
  const auto there = [](const std::string& f) { return access(f.c_str(), F_OK) == 0; };
  RemoveOldLog();
  CHECK(!there(dir));
  AppDataDir(false);
  std::ofstream(log) << "old";
  std::ofstream(other) << "not ours";
  CHECK(there(log));
  RemoveOldLog();
  CHECK(!there(log) && there(other));
  unlink(other.c_str());
  LogInit();
  Log("said to nobody");
  CHECK(!there(log));
  RemoveOldLog();
  CHECK(!there(dir));
#endif
}

int main(int argc, char** argv) {
  signal(SIGPIPE, SIG_IGN);
  const char* place = getenv("TMPDIR");
  std::string home = std::string(place && *place ? place : "/tmp") + "/freelight-test-XXXXXX";
  if (!mkdtemp(&home[0])) return 1;
  setenv("HOME", home.c_str(), 1);
  setenv("XDG_CONFIG_HOME", (home + "/config").c_str(), 1);
  setenv("XDG_STATE_HOME", (home + "/state").c_str(), 1);
  TestText();
  TestSettings(home);
  TestNoRoom(home);
  TestSquarelight(home);
  TestDescriptor();
  TestOldLog(home);
#ifdef __linux__
  if (argc > 1) {
    LogInit();
    for (const char* mode : {"receiver", "one", "bluetooth"}) TestKernel(argv[1], mode);
    if (g_failures) {
      std::ifstream f(home + kState + "/freelight.log");
      printf("--- log\n%s", std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()).c_str());
    }
  }
#endif
  printf("\n%s (%d failures)\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
