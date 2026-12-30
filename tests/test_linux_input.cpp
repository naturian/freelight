// SPDX-License-Identifier: MIT
// Linux: input and sending. With recorded reports everywhere; and where /dev/uinput may be used, through the
// kernel: what we send is read back from it. Those devices are taken for ourselves first (EVIOCGRAB), so
// nothing is typed or clicked on the desktop this runs on.
//   test_linux_input            all tests; says what it had to skip
//   test_linux_input session    where the letters are in the desktop this is started in
//   test_linux_input type WAIT [KEY ...]
//                               really sends keys (virtual keys with CHORD_*, as hex numbers) or a click ("click") after
//                               WAIT ms, WAIT ms apart: only for a nested desktop
//   test_linux_input hold       (for the tests: holds the mouse of the remote until it is killed)
#include "../linux/input_linux.h"
#include "../linux/layout_linux.h"
#include "../linux/other_input.h"
#include "../linux/send_linux.h"
#include "../linux/speed_linux.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <fstream>

static int g_failures = 0;
#define CHECK(c)                                    \
  do {                                              \
    const bool ok = (c);                            \
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", #c); \
    fflush(stdout);                                 \
    if (!ok) ++g_failures;                          \
  } while (0)
#include "test_reports.h"  // uses CHECK

namespace {

void TestKeys() {
  printf("keys\n");
  const FindKey american = [](char c) { return KeyLayout::FromNames("us").Find(c); };
  bool same = true;
  for (uint16_t vk : {VK_ESCAPE, VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN, VK_PRIOR, VK_NEXT, VK_HOME, VK_END, VK_SPACE, VK_RETURN, VK_F5}) {
    const LinuxKey k = TranslateChord(vk, ShowApp::Other);
    same = same && k.kind == LinuxKey::Code && CodeToVk(k.code, american) == vk && !k.ctrl && !k.alt && !k.shift;
  }
  CHECK(same);  // there and back again
  CHECK(CodeToVk(KEY_KPENTER, american) == VK_RETURN && CodeToVk(KEY_B, american) == 'B' && CodeToVk(KEY_W, american) == 'W');
  int known = 0;
  for (uint16_t c = 0; c < 768; ++c) known += CodeToVk(c, american) != 0;
  CHECK(known == 15);  // no other key is anybody's business
  CHECK(CodeToVk(KEY_B, nullptr) == 0);

  CHECK(ShowAppOf("libreoffice-impress", "a.odp") == ShowApp::Other && ShowAppOf("", "") == ShowApp::Other);
  CHECK(ShowAppOf("org.kde.okular", "") == ShowApp::Okular && ShowAppOf("org.gnome.Evince", "") == ShowApp::Other);
  CHECK(ShowAppOf("Google-chrome", "Talk.pptx - Google Chrome") == ShowApp::Browser);
  CHECK(ShowAppOf("firefox_firefox", "Talk - Google Slides — Mozilla Firefox") == ShowApp::GoogleSlides);
  const auto is = [](LinuxKey k, uint16_t code, bool ctrl, bool alt, bool shift) {
    return k.kind == LinuxKey::Code && k.code == code && k.ctrl == ctrl && k.alt == alt && k.shift == shift;
  };
  const uint16_t go = CHORD_SHIFT | VK_F5;
  CHECK(is(TranslateChord(VK_F5, ShowApp::Other), KEY_F5, 0, 0, 0) && is(TranslateChord(go, ShowApp::Other), KEY_F5, 0, 0, 1));
  CHECK(is(TranslateChord(VK_F5, ShowApp::Browser), KEY_F5, 1, 0, 0) && is(TranslateChord(go, ShowApp::Browser), KEY_F5, 1, 0, 1));
  CHECK(is(TranslateChord(VK_F5, ShowApp::GoogleSlides), KEY_F5, 1, 0, 1) && is(TranslateChord(go, ShowApp::GoogleSlides), KEY_F5, 1, 0, 0));
  CHECK(is(KeyToPress(VK_F5, ShowApp::Okular, american), KEY_P, 1, 0, 1));
  CHECK(is(TranslateChord(CHORD_ALT | VK_F5, ShowApp::Browser), KEY_F5, 0, 1, 0));  // somebody's own shortcut
  CHECK(is(KeyToPress(CHORD_CTRL | CHORD_ALT | '7', ShowApp::Other, american), KEY_7, 1, 1, 0));
  CHECK(is(KeyToPress(VK_OEM_PLUS, ShowApp::Other, american), KEY_EQUAL, 0, 0, 1) && is(KeyToPress(VK_ADD, ShowApp::Other, american), KEY_KPPLUS, 0, 0, 0));
  CHECK(TranslateChord(VK_F1 + 9, ShowApp::Other).code == KEY_F10 && TranslateChord(VK_F1 + 10, ShowApp::Other).code == KEY_F11);
  CHECK(TranslateChord(VK_F12, ShowApp::Other).code == KEY_F12 && TranslateChord(VK_F24, ShowApp::Other).code == KEY_F24);
  CHECK(TranslateChord(VK_VOLUME_UP, ShowApp::Other).code == KEY_VOLUMEUP && TranslateChord(VK_MEDIA_PLAY_PAUSE, ShowApp::Other).code == KEY_PLAYPAUSE);
  CHECK(TranslateChord(0xFF, ShowApp::Other).kind == LinuxKey::None && KeyToPress('B', ShowApp::Other, nullptr).kind == LinuxKey::None);
}

void TestLayouts() {
  printf("keyboard layouts\n");
  const KeyLayout us = KeyLayout::FromNames("us"), de = KeyLayout::FromNames("de"), fr = KeyLayout::FromNames("fr");
  if (!us || !de || !fr) {
    printf("  --    no keyboard layouts on this machine (package xkb-data), not tested\n");
    return;
  }
  const auto at = [](const KeyLayout& l, char c, uint16_t code, bool shift = false) {
    const KeySpot k = l.Find(c);
    return k.found && k.code == code && k.shift == shift;
  };
  CHECK(at(us, 'B', KEY_B) && at(us, 'W', KEY_W) && at(us, 'Z', KEY_Z) && at(us, '7', KEY_7) && at(us, '+', KEY_EQUAL, true));
  CHECK(at(de, 'B', KEY_B) && at(de, 'Z', KEY_Y) && at(de, 'Y', KEY_Z) && at(de, '+', KEY_RIGHTBRACE) && at(de, '-', KEY_SLASH));
  CHECK(at(fr, 'W', KEY_Z) && at(fr, 'A', KEY_Q) && at(fr, '7', KEY_7, true) && at(fr, '.', KEY_COMMA, true));
  // Several: the one in use counts, and without letters of ours the next one.
  CHECK(at(KeyLayout::FromNames("us,de", "", 1), 'Z', KEY_Y) && at(KeyLayout::FromNames("us,de", "", 0), 'Z', KEY_Z));
  CHECK(at(KeyLayout::FromNames("ru,us", "", 0), 'B', KEY_B) && at(KeyLayout::FromNames("ru,us"), 'W', KEY_W));
  CHECK(!KeyLayout::FromNames("ru").Find('B').found && at(KeyLayout::FromNames("us", "dvorak"), 'B', KEY_N));
  CHECK(de.Label(KEY_Y) == L"Z" && de.Label(KEY_SEMICOLON) == L"Ö" && de.Label(KEY_MINUS) == L"ß" && us.Label(KEY_1) == L"1");
  CHECK(de.Label(KEY_ENTER).empty() && de.Label(KEY_F5).empty() && de.Label(KEY_KP7).empty() && KeyLayout().Label(KEY_A).empty());
  CHECK(!KeyLayout() && !KeyLayout().Find('B').found && !KeyLayout::FromText("nonsense"));
  // Neither Wayland nor X11 here: the place on an American keyboard.
  CHECK(!KeyLayout::OfSession() && FindLetter('B').code == KEY_B && KeyLabel(KEY_W) == L"W");
}

// ------------------------------------------------------------------ hidraw, played by a pipe with a name
struct Files {
  std::string root, dev, sys;
  Files() {
    const char* place = getenv("TMPDIR");
    root = std::string(place && *place ? place : "/tmp") + "/freelight-input-XXXXXX";
    if (!mkdtemp(&root[0])) perror("mkdtemp");
    dev = root + "/dev", sys = root + "/sys";
    mkdir(dev.c_str(), 0700);
    mkdir(sys.c_str(), 0700);
  }
  ~Files() {
    if (system(("rm -rf '" + root + "'").c_str())) perror("rm");
  }
  // As the kernel does it: first what is known about it, then the file.
  void Plug(const std::string& name, const char* id, const char* descriptor, mode_t mode = 0600) {
    const std::string d = sys + "/" + name;
    mkdir(d.c_str(), 0700);
    mkdir((d + "/device").c_str(), 0700);
    std::ofstream(d + "/device/uevent") << "DRIVER=hid-generic\nHID_ID=" << id << "\nHID_NAME=Test\n";
    const auto bytes = Hex(descriptor);
    std::ofstream(d + "/device/report_descriptor", std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    const std::string node = dev + "/" + name;
    if (mkfifo(node.c_str(), 0600)) perror("mkfifo");
    chmod(node.c_str(), mode);
  }
  void Unplug(const std::string& name) {
    if (system(("rm -rf '" + sys + "/" + name + "'").c_str())) perror("rm");
    unlink((dev + "/" + name).c_str());
  }
};

struct Pen {  // writes into such a file
  int fd;
  explicit Pen(const std::string& file) : fd(open(file.c_str(), O_WRONLY | O_NONBLOCK | O_CLOEXEC)) {}
  ~Pen() { Close(); }
  void Close() {
    if (fd >= 0) close(fd);
    fd = -1;
  }
  bool Say(const std::vector<uint8_t>& r) { return write(fd, r.data(), r.size()) == ssize_t(r.size()); }
};

bool Ready(int fd, int ms) {
  pollfd p = {fd, POLLIN, 0};
  return poll(&p, 1, ms) > 0 && p.revents & POLLIN;
}

void TestHidraw() {
  printf("the remotes, file by file\n");
  Files f;
  std::string log;
  LinuxInput in(f.dev, f.sys);
  const auto pointer = [&](Source s, const PointerReport& p) {
    log += " " + std::to_string(int(s)) + ":" + std::to_string(p.dx) + "," + std::to_string(p.dy) + (p.leftDown ? "v" : "") + (p.leftUp ? "^" : "") +
           (p.noButtonFlags ? "" : "!");
  };
  const auto key = [&](Source s, uint16_t vk, bool down) { log += " " + std::to_string(int(s)) + (down ? "+" : "-") + std::to_string(vk); };
  // One is there already: the receiver of a Spotlight 2, three files. And one of somebody else.
  f.Plug("hidraw0", "0003:0000046D:0000C548", kKeyboard);
  f.Plug("hidraw1", "0003:0000046D:0000C548", kMouse);
  f.Plug("hidraw2", "0003:0000046D:0000C548", kVendor);
  f.Plug("hidraw3", "0003:0000046D:0000C52B", kMouse);
  CHECK(in.Start(pointer, key) && in.Fd() >= 0);
  CHECK(in.Hears(Source::SharedReceiver) && !in.Hears(Source::Spotlight1) && !in.Locked());
  Pen keys(f.dev + "/hidraw0"), mouse(f.dev + "/hidraw1"), vendor(f.dev + "/hidraw2"), other(f.dev + "/hidraw3");
  CHECK(keys.fd >= 0 && mouse.fd >= 0 && vendor.fd < 0 && other.fd < 0);  // nobody listens to those two
  const auto say = [&](Pen& p, const std::vector<uint8_t>& r) {
    log.clear();
    if (!p.Say(r) || !Ready(in.Fd(), 1000)) return std::string("nothing came");
    in.Dispatch();
    return log;
  };
  CHECK(say(mouse, {2, 0, 0, 5, 0, 0xFE, 0xFF, 0, 0}) == " 2:5,-2");
  CHECK(say(mouse, {2, 0, 0, 0, 0, 0, 0, 0, 0}) == " 2:0,0");  // a still hand is told, too
  CHECK(say(mouse, {2, 1, 0, 0, 0, 0, 0, 0, 0}) == " 2:0,0v!" && say(mouse, {2, 0, 0, 0, 0, 0, 0, 0, 0}) == " 2:0,0^!");
  CHECK(say(mouse, {3, 0xE9, 0, 0, 0}).empty());
  CHECK(say(keys, {0, 0, 0x4F, 0, 0, 0, 0, 0}) == " 2+39" && say(keys, {0, 0, 0x4F, 0, 0, 0, 0, 0}).empty());
  CHECK(say(keys, {0, 0, 0, 0, 0, 0, 0, 0}) == " 2-39");
  bool quiet = true;
  for (int i = 0; i < 100; ++i) quiet = quiet && say(keys, {0, 0, 0, 0, 0, 0, 0, 0}).empty();
  CHECK(quiet);                                                          // the receiver repeats that for ever
  CHECK(say(keys, {0, 0, 0x04, 0, 0, 0, 0, 0}).empty() && say(keys, {0, 0, 0, 0, 0, 0, 0, 0}).empty());  // an A: not ours to know

  // A remote on Bluetooth comes: a single file for everything.
  f.Plug("hidraw4", "0005:0000046D:0000B503", BothInOne().c_str());
  CHECK(Ready(in.Fd(), 1000));
  in.Dispatch();
  CHECK(in.Hears(Source::Spotlight1));
  {
    Pen both(f.dev + "/hidraw4");
    CHECK(say(both, {1, 0, 0xFC, 3, 0}) == " 3:-4,3" && say(both, {2, 0, 0, 0x4B, 0, 0, 0, 0, 0}) == " 3+33");
    CHECK(say(both, {1, 1, 0, 0, 0}) == " 3:0,0v!" && say(both, {2, 0, 0, 0, 0, 0, 0, 0, 0}) == " 3-33");
    CHECK(say(both, {0x11, 1, 2, 3, 4}).empty());  // HID++ is for the presenter
  }
  // It goes; and another one takes its name.
  f.Unplug("hidraw4");
  Ready(in.Fd(), 1000);
  in.Dispatch();
  in.Dispatch();
  CHECK(!in.Hears(Source::Spotlight1) && in.Hears(Source::SharedReceiver));
  f.Plug("hidraw4", "0005:0000046D:0000B506", BothInOne().c_str());
  Ready(in.Fd(), 1000);
  in.Dispatch();
  CHECK(in.Hears(Source::Spotlight2));

  // Not allowed yet; a moment later udev has run.
  if (geteuid() == 0) {
    printf("  --    root may do everything: the missing permission is not tested\n");
  } else {
    f.Plug("hidraw5", "0003:0000046D:0000C53E", kMouse, 0);
    Ready(in.Fd(), 1000);
    in.Dispatch();
    CHECK(in.Locked() && !in.Hears(Source::Spotlight1));
    chmod((f.dev + "/hidraw5").c_str(), 0600);
    Ready(in.Fd(), 1000);
    in.Dispatch();
    CHECK(!in.Locked() && in.Hears(Source::Spotlight1));
  }
  // What the user is told: what to type, or that the rule is there and only has to come into effect.
  const std::string own = f.root + "/it's mine.rules", etc = f.root + "/etc";
  mkdir(etc.c_str(), 0700);
  std::ofstream(own) << "the rule\n";
  const std::wstring type = LinuxInput::HowToUnlock(own, {f.root, etc}).commands;
  std::string first(type.begin(), type.begin() + std::ptrdiff_t(type.find(L" | sudo")));
  std::string said(16, 0);
  if (FILE* p = popen(first.c_str(), "r")) {
    said.resize(fread(&said[0], 1, said.size(), p));
    pclose(p);
  }
  CHECK(said == "the rule\n" && type.find(L"/etc/udev/rules.d/70-freelight.rules") != std::wstring::npos);
  std::ofstream(etc + "/70-freelight.rules") << "the rule\n";
  const LinuxInput::Unlock there = LinuxInput::HowToUnlock(own, {f.root, etc});
  CHECK(there.commands.empty() && !there.why.empty());

  // Nobody watched and something was missed: Check finds it.
  f.Unplug("hidraw1");
  in.Check();
  CHECK(!in.Hears(Source::SharedReceiver));
  in.Stop();
  CHECK(in.Fd() < 0 && !in.Hears(Source::Spotlight2));

  // Ended from within a callback, with more to come.
  int calls = 0;
  LinuxInput once(f.dev, f.sys);
  once.Start([&](Source, const PointerReport&) {}, [&](Source, uint16_t, bool) { ++calls, once.Stop(); });
  Pen last(f.dev + "/hidraw0");
  last.Say({0, 0, 0x4F, 0x50, 0, 0, 0, 0});
  Ready(once.Fd(), 1000);
  once.Dispatch();
  CHECK(calls == 1 && once.Fd() < 0);
}

// ------------------------------------------------------------------ through the kernel
// Reads what a device says.
struct Ear {
  int fd = -1;
  std::string last;
  // alone: nobody else hears it.
  bool Open(const std::string& node, bool alone) {
    for (const double end = NowMs() + 3000; NowMs() < end; Sleep(20)) {  // udev is at work
      fd = open(node.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
      if (fd >= 0) break;
    }
    if (fd >= 0 && alone && ioctl(fd, EVIOCGRAB, 1) < 0) return false;
    return fd >= 0;
  }
  ~Ear() {
    if (fd >= 0) close(fd);
  }
  // Everything until it has been quiet for a moment: "k48+ | k48- |", a bar for each end.
  std::string Hear(int ms = 150) {
    std::string& s = last;
    s.clear();
    input_event e;
    while (Ready(fd, ms))
      while (read(fd, &e, sizeof e) == ssize_t(sizeof e)) {  // (gone: that fails, and Ready says no)
        if (e.type == EV_SYN) s += "| ";
        if (e.type == EV_KEY) s += "k" + std::to_string(e.code) + (e.value ? "+ " : "- ");
        if (e.type == EV_REL) s += "r" + std::to_string(e.code) + ":" + std::to_string(e.value) + " ";
      }
    return s;
  }
};

bool HaveUinput() {
  const int fd = open("/dev/uinput", O_RDWR | O_CLOEXEC);
  if (fd < 0) {
    printf("  --    /dev/uinput: %s. SKIPPED: sending and pointer speed through the kernel\n", strerror(errno));
    return false;
  }
  close(fd);
  VirtualDevice d;
  Ear e;
  if (d.Open("Freelight test", 9, {KEY_F24}, {}) && !d.Node().empty() && e.Open(d.Node(), true)) return true;
  printf("  --    cannot read %s back: %s. SKIPPED: sending and pointer speed through the kernel\n", d.Node().c_str(), strerror(errno));
  return false;
}

void TestSending() {
  printf("sending\n");
  std::string log;
  LinuxSender s;
  s.Chord(VK_F5, ShowApp::Other);  // before the start: nothing
  s.Start([&](const PointerReport& p) { log += p.leftDown ? " down" : p.leftUp ? " up" : p.wheel ? " wheel" : " ?"; },
          [&](uint16_t vk, bool down) { log += (down ? " +" : " -") + std::to_string(vk); },
          [](char c) { return KeyLayout::FromNames("de").Find(c); });
  CHECK(s.CanSend() && !s.Check());
  Ear keys, mouse;
  CHECK(keys.Open(s.Keyboard().Node(), true) && mouse.Open(s.Mouse().Node(), true));
  if (!s.CanSend() || keys.fd < 0 || mouse.fd < 0) return;
  const auto back = [&] {
    const std::string during = log;
    while (Ready(s.Fd(), 60)) s.Dispatch();
    std::string all;
    all.swap(log);
    return during.empty() ? all : "too early";
  };
  s.Chord(VK_RIGHT, ShowApp::Other);
  CHECK(keys.Hear() == "k106+ | k106- | " && back() == " +39 -39");
  s.Chord(CHORD_SHIFT | VK_F5, ShowApp::Other);
  CHECK(keys.Hear() == "k42+ | k63+ | k63- | k42- | " && back() == " +116 -116");
  s.Chord(VK_F5, ShowApp::Okular);  // the engine hears of the key it asked for
  CHECK(keys.Hear() == "k29+ | k42+ | k25+ | k25- | k42- | k29- | " && back() == " +116 -116");
  s.Chord('Z', ShowApp::Other);  // on a German keyboard
  CHECK(keys.Hear() == "k21+ | k21- | " && back() == " +90 -90");
  s.Chord(VK_VOLUME_UP, ShowApp::Other);
  s.Chord(VK_F24, ShowApp::Other);
  CHECK(keys.Hear() == "k115+ | k115- | k194+ | k194- | " && !back().empty());
  s.Chord(0xFF, ShowApp::Other);
  CHECK(keys.Hear(50).empty() && back().empty());
  s.MouseClick();
  s.MouseWheel(1);  // waits for the click
  CHECK(back() == " down up wheel" && mouse.Hear() == "k272+ | k272- | r8:1 r11:120 | ");
  s.MouseButton(true);
  s.MouseButton(true);
  s.MouseMove(30, -4);
  s.MouseMove(0, 0);
  CHECK(mouse.Hear() == "k272+ | r0:30 r1:-4 | ");  // at once
  s.MouseButton(false);
  CHECK(mouse.Hear() == "k272- | " && back() == " down up");
  s.MouseWheel(-2);
  CHECK(mouse.Hear() == "r8:-1 r11:-120 | r8:-1 r11:-120 | " && back() == " wheel");
  // Two clicks at the same moment, as for a quick double tap: far enough apart that libinput believes them.
  s.MouseClick();
  s.MouseClick();
  back();
  input_event e;
  std::vector<double> at;
  while (Ready(mouse.fd, 50) && read(mouse.fd, &e, sizeof e) == ssize_t(sizeof e))
    if (e.type == EV_KEY) at.push_back(double(e.time.tv_sec) * 1000 + double(e.time.tv_usec) / 1000);
  bool apart = at.size() == 4;
  for (size_t i = 1; i < at.size(); ++i) apart = apart && at[i] - at[i - 1] > 26;
  CHECK(apart);
  s.MouseButton(true);
  mouse.Hear(50);
  const std::string node = s.Mouse().Node();
  s.Stop();
  CHECK(!s.CanSend() && access(node.c_str(), F_OK) != 0);
}

// Our own mouse for the scaled motion: found by its name.
std::string NodeOf(const char* name) {
  for (int i = 0; i < 256; ++i) {
    std::ifstream f("/sys/class/input/event" + std::to_string(i) + "/device/name");
    std::string n;
    if (std::getline(f, n) && n == name) return "/dev/input/event" + std::to_string(i);
  }
  return {};
}
bool WaitFor(const std::function<bool()>& what, int ms) {
  for (const double end = NowMs() + ms; NowMs() < end; Sleep(5))
    if (what()) return true;
  return what();
}
// Only this one is taken: a real remote may be connected, or somebody else be testing.
const char kRemote[] = "Test remote mouse";
bool MakeRemote(VirtualDevice* d) {
  // What the kernel makes of kMouse in test_reports.h: 16 buttons and two wheels.
  std::vector<uint16_t> buttons;
  for (uint16_t b = 0; b < 16; ++b) buttons.push_back(uint16_t(BTN_LEFT + b));
  return d->Open(kRemote, 0xC548, buttons, {REL_X, REL_Y, REL_WHEEL, REL_HWHEEL}, 0x046D);
}
std::vector<InputFrame> Motion(int dx, int dy) { return {{{EV_REL, REL_X, dx}, {EV_REL, REL_Y, dy}}}; }

void TestSpeed() {
  printf("pointer speed\n");
  using linuxspeed::Factor;
  bool rises = true;
  for (int l = 0; l < 9; ++l) rises = rises && Factor(l) < Factor(l + 1);
  CHECK(rises && Factor(4) == 1);
  VirtualDevice remote;
  Ear desktop;  // hears what the desktop would hear of the remote itself
  CHECK(MakeRemote(&remote) && desktop.Open(remote.Node(), false));
  if (desktop.fd < 0) return;
  Sleep(100);
  linuxspeed::PointerSpeed speed(kRemote);
  speed.Prepare(4);
  CHECK(NodeOf("Freelight pointer").empty());  // nothing to do at the usual speed
  speed.Hold(4);
  CHECK(!speed.Holding());
  speed.Release();
  speed.Prepare(9);
  Ear ours;
  CHECK(WaitFor([] { return !NodeOf("Freelight pointer").empty(); }, 2000) && ours.Open(NodeOf("Freelight pointer"), true));
  if (ours.fd < 0) return;
  speed.Hold(6);
  Sleep(100);
  CHECK(!speed.Holding());  // too early for the desktop: the remote goes on by itself
  remote.Send(Motion(7, 0));
  CHECK(desktop.Hear() == "r0:7 | " && ours.Hear(50).empty());
  CHECK(WaitFor([&] { return speed.Holding(); }, 2500));
  remote.Send(Motion(10, -10));
  CHECK(ours.Hear() == "r0:15 r1:-15 | " && desktop.Hear(50).empty());
  for (int i = 0; i < 5; ++i) remote.Send(Motion(1, 0));  // nothing gets lost: 7.5
  CHECK(ours.Hear() == "r0:1 | r0:2 | r0:1 | r0:2 | r0:1 | ");
  speed.Hold(0);
  Sleep(80);
  remote.Send(Motion(100, 0));
  CHECK(ours.Hear() == "r0:30 | ");
  remote.Send({{{EV_KEY, BTN_LEFT, 1}}, {{EV_REL, REL_WHEEL, 1}}});
  speed.Release();
  Sleep(150);
  CHECK(speed.Holding());  // a button is down: it has to be let go on the same mouse
  remote.Send({{{EV_KEY, BTN_LEFT, 0}}});
  CHECK(ours.Hear() == "k272+ | r8:1 | k272- | " && desktop.Hear(50).empty());
  speed.Hold(0);
  CHECK(WaitFor([&] { return speed.Holding(); }, 500));
  remote.Send({{{EV_KEY, BTN_LEFT + 15, 1}}, {{EV_KEY, BTN_LEFT + 15, 0}}, {{EV_REL, REL_HWHEEL, -1}}});
  CHECK(ours.Hear() == "k287+ | k287- | r6:-1 | ");  // whatever else it has
  speed.Release();
  CHECK(WaitFor([&] { return !speed.Holding(); }, 500));
  remote.Send(Motion(3, 3));
  CHECK(desktop.Hear() == "r0:3 r1:3 | " && ours.Hear(50).empty());

  // A button of the remote is down before the hold: not now, but as soon as it is up.
  remote.Send({{{EV_KEY, BTN_LEFT, 1}}});
  speed.Hold(9);
  Sleep(200);
  CHECK(!speed.Holding());
  remote.Send({{{EV_KEY, BTN_LEFT, 0}}});
  CHECK(WaitFor([&] { return speed.Holding(); }, 500) && desktop.Hear(50) == "k272+ | k272- | ");
  // The hand is still, or nobody ever says that the hold is over: given back. It moves again: the speed is as
  // before, without another Hold.
  CHECK(WaitFor([&] { return !speed.Holding(); }, 1500));
  remote.Send({{{EV_KEY, BTN_RIGHT, 1}}, {{EV_KEY, BTN_RIGHT, 0}}});
  CHECK(desktop.Hear(50) == "k273+ | k273- | " && !speed.Holding());
  remote.Send(Motion(2, 0));
  CHECK(WaitFor([&] { return speed.Holding(); }, 500) && desktop.Hear(50) == "r0:2 | " && ours.Hear(50).empty());
  remote.Send(Motion(10, 0));
  CHECK(ours.Hear() == "r0:27 | " && desktop.Hear(50).empty());
  CHECK(WaitFor([&] { return !speed.Holding(); }, 1500));
  speed.Release();  // while it is still
  Sleep(60);
  remote.Send(Motion(2, 0));
  Sleep(100);
  CHECK(!speed.Holding() && desktop.Hear(50) == "r0:2 | " && ours.Hear(50).empty());
  speed.Hold(9);
  CHECK(WaitFor([&] { return speed.Holding(); }, 500));
  // The receiver is pulled out in the middle of it, and comes back.
  close(desktop.fd);
  desktop.fd = -1;
  remote.Close();
  CHECK(WaitFor([&] { return !speed.Holding(); }, 500));
  speed.Release();
  // A device that has keys as well stays as it is, and so does every other mouse.
  VirtualDevice combined, other;
  combined.Open(kRemote, 0xC548, {BTN_LEFT, KEY_VOLUMEUP}, {REL_X, REL_Y}, 0x046D);
  other.Open(kRemote, 0xC52B, {BTN_LEFT}, {REL_X, REL_Y}, 0x046D);
  Sleep(300);
  speed.Hold(9);
  Sleep(300);
  CHECK(!speed.Holding());
}

// Who may not open the mouse is told so, and nobody else.
void TestLocked() {
  printf("the rule for the mouse\n");
  if (geteuid() == 0) {
    printf("  --    root may do everything: the missing permission is not tested\n");
    return;
  }
  Files f;
  VirtualDevice keyboard, mouse;  // of the same receiver
  CHECK(keyboard.Open(kRemote, 0xC548, {KEY_A}, {}, 0x046D) && MakeRemote(&mouse));
  const auto place = [&](const VirtualDevice& d) { return f.dev + d.Node().substr(d.Node().rfind('/')); };
  const auto closed = [&](const VirtualDevice& d) {
    unlink(place(d).c_str());
    close(open(place(d).c_str(), O_CREAT | O_WRONLY | O_CLOEXEC, 0));
  };
  const auto opened = [&](const VirtualDevice& d) {
    unlink(place(d).c_str());
    if (symlink(d.Node().c_str(), place(d).c_str())) perror("symlink");
  };
  CHECK(WaitFor([&] { return access(mouse.Node().c_str(), R_OK) == 0; }, 3000));
  closed(keyboard);  // as with our rule
  opened(mouse);
  linuxspeed::PointerSpeed speed(kRemote, f.dev);
  mouse.Send({{{EV_KEY, BTN_LEFT, 1}}});
  speed.Hold(9);
  Sleep(1900);
  CHECK(!speed.Holding() && !speed.Locked());  // a button is down, that is all
  mouse.Send({{{EV_KEY, BTN_LEFT, 0}}});
  CHECK(WaitFor([&] { return speed.Holding(); }, 500) && !speed.Locked());
  speed.Release();
  CHECK(WaitFor([&] { return !speed.Holding(); }, 500));
  closed(mouse);
  speed.Hold(9);
  CHECK(WaitFor([&] { return speed.Locked(); }, 500) && !speed.Holding());
  opened(mouse);
  CHECK(WaitFor([&] { return speed.Holding(); }, 500) && !speed.Locked());
}

// kill -9 in the middle of a hold, with a button down.
void TestCrash(const char* self) {
  printf("a crash while the speed is changed\n");
  VirtualDevice remote;
  Ear desktop, ours;
  CHECK(MakeRemote(&remote) && desktop.Open(remote.Node(), false));
  if (desktop.fd < 0) return;
  Sleep(100);
  const pid_t pid = fork();
  if (pid == 0) {
    execl(self, self, "hold", nullptr);
    _exit(127);
  }
  CHECK(WaitFor([] { return !NodeOf("Freelight pointer").empty(); }, 2000) && ours.Open(NodeOf("Freelight pointer"), true));
  bool taken = false;
  for (int i = 0; i < 60 && !taken; ++i) {
    remote.Send(Motion(2, 0));
    taken = ours.fd >= 0 && !ours.Hear(50).empty();
  }
  CHECK(taken);
  remote.Send({{{EV_KEY, BTN_LEFT, 1}}});
  CHECK(ours.Hear() == "k272+ | ");
  desktop.Hear(50);
  remote.Send(Motion(5, 5));
  CHECK(desktop.Hear(50).empty());
  kill(pid, SIGKILL);
  waitpid(pid, nullptr, 0);
  remote.Send({{{EV_KEY, BTN_LEFT, 0}}, {{EV_REL, REL_X, 5}, {EV_REL, REL_Y, 5}}});
  CHECK(desktop.Hear() == "k272- | r0:5 r1:5 | " && NodeOf("Freelight pointer").empty());
}

int Hold() {
  linuxspeed::PointerSpeed speed(kRemote);
  for (;; Sleep(40)) speed.Hold(9);  // as the engine does it
}

int ShowSession() {
  const double start = NowMs();
  const KeyLayout l = KeyLayout::OfSession();
  printf("layout: %s (%.0f ms)\n", l ? l.Name().c_str() : "nobody tells", NowMs() - start);
  for (const char c : {'B', 'W', 'Z', 'P', '7', '+'}) {
    const KeySpot k = FindLetter(c);
    printf("%c: key %d%s\n", c, k.found ? k.code : -1, k.shift ? " with Shift" : "");
  }
  return !l;
}

int Type(int wait, const std::vector<std::string>& keys) {
  LinuxSender s;
  s.Start([](const PointerReport&) {}, [](uint16_t, bool) {}, FindLetter);
  Sleep(DWORD(wait));
  for (const std::string& k : keys) {
    if (k == "click") s.MouseClick();
    else s.Chord(uint16_t(strtoul(k.c_str(), nullptr, 16)), ShowApp::Other);
    for (const double end = NowMs() + wait; NowMs() < end;)
      if (Ready(s.Fd(), 10)) s.Dispatch();
  }
  if (!keys.empty()) return !s.CanSend();
  for (const uint16_t c : {uint16_t(VK_F5), uint16_t(CHORD_SHIFT | VK_F5), uint16_t('B'), uint16_t('Z'), uint16_t(VK_OEM_PLUS), uint16_t(VK_VOLUME_UP)}) {
    s.Chord(c, ShowApp::Other);
    Sleep(200);
  }
  s.MouseMove(40, 20);
  s.MouseClick();
  s.MouseClick();
  s.MouseWheel(1);
  while (Ready(s.Fd(), 300)) s.Dispatch();
  return !s.CanSend();
}

}  // namespace

int main(int argc, char** argv) {
  const std::string what = argc > 1 ? argv[1] : "";
  if (what == "hold") return Hold();
  if (what == "session") return ShowSession();
  if (what == "type") return Type(argc > 2 ? atoi(argv[2]) : 2000, std::vector<std::string>(argv + std::min(argc, 3), argv + argc));
  signal(SIGPIPE, SIG_IGN);
  unsetenv("DISPLAY");  // nothing of the desktop this runs on
  unsetenv("WAYLAND_DISPLAY");
  unsetenv("WAYLAND_SOCKET");
  setenv("XDG_RUNTIME_DIR", "/nonexistent", 1);
  unsetenv("XKB_DEFAULT_LAYOUT");
  unsetenv("XKB_DEFAULT_VARIANT");
  TestReports();
  TestKeys();
  TestLayouts();
  TestHidraw();
  if (HaveUinput()) {
    TestSending();
    TestSpeed();
    TestLocked();
    TestCrash("/proc/self/exe");
  }
  printf(g_failures ? "%d FAILED\n" : "all good\n", g_failures);
  return g_failures != 0;
}
