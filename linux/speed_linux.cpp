// SPDX-License-Identifier: MIT
#include "speed_linux.h"

#include "../src/hid_id.h"
#include "../src/report.h"
#include "uinput_device.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <fstream>
#include <set>
#include <thread>

namespace linuxspeed {
namespace {
constexpr double kDesktopNeeds = 1500;  // ms until every desktop has surely found a new mouse
constexpr double kStill = 1000;         // ms without any motion: the mouse is given back until it moves again
constexpr double kButtonAtMost = 5000;  // ms to wait for the end of a click before giving the mouse back anyway
constexpr size_t kKeyBytes = KEY_MAX / 8 + 1;
constexpr int kLastButton = BTN_LEFT + 15;  // the receiver of the Spotlight 2 says it has 16 buttons
bool Bit(const uint8_t* bits, int n) { return bits[n / 8] >> (n % 8) & 1; }
bool MouseButton(int code) { return code >= BTN_LEFT && code <= kLastButton; }

unsigned Number(const std::string& file) {
  std::ifstream f(file);
  unsigned v = 0;
  f >> std::hex >> v;
  return v;
}

// Does it move the pointer? Known without opening it: the keyboard of a receiver is none of our business, and
// stays closed to us.
bool MovesPointer(const std::string& device) {
  std::ifstream f(device + "capabilities/rel");
  std::string word, last;  // the lowest bits come last
  while (f >> word) last = word;
  const unsigned long both = 1ul << REL_X | 1ul << REL_Y;
  return (strtoul(last.c_str(), nullptr, 16) & both) == both;
}

// The mouse of a remote.
struct Mouse {
  int fd = -1;
  std::string name;
  double restX = 0, restY = 0;  // what was too little for a whole step
  InputFrame frame;             // until its end has arrived
  bool lost = false;            // the kernel had to drop something: skip to the next end
};
}  // namespace

double Factor(int level) {
  static const double f[] = {.3, .45, .6, .8, 1, 1.25, 1.5, 1.8, 2.2, 2.7};
  return f[Clamp(level, 0, 9)];
}

struct PointerSpeed::Impl {
  std::atomic<int> want{-1};  // the level while held, -1 = not held
  std::atomic<bool> prepare{false}, quit{false}, holding{false}, locked{false};
  int wake = -1;
  std::string onlyThis, dev;
  std::thread thread;

  // From here on only the thread.
  VirtualDevice out;
  std::vector<Mouse> mice;
  std::set<int> down;  // buttons we pressed
  double lastMotion = 0, lastTry = -1e9, endSince = -1;
  bool failed = false, told = false;
  bool resting = false;  // the mice are only watched: the hand is still
  bool again = false;    // ... and now it is not any more
  std::set<std::string> refused;

  void Wake() {
    const uint64_t one = 1;
    if (write(wake, &one, sizeof one) < 0) Log("pointer: cannot wake up (%s)", strerror(errno));
  }
  void Start() {
    if (thread.joinable()) return;
    wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (wake >= 0) thread = std::thread([this] { Run(); });
  }

  void Run();
  void MakeMouse();
  void Take(int level);
  void GiveBack(const char* why);
  void Rest();
  enum Result { Fine, Gone, CannotSend };
  Result Read(Mouse& m, double factor);
  bool Pass(Mouse& m, double factor);
};

void PointerSpeed::Impl::MakeMouse() {
  if (out.IsOpen() || failed) return;
  std::vector<uint16_t> buttons;
  for (int b = BTN_LEFT; b <= kLastButton; ++b) buttons.push_back(uint16_t(b));
  if (!out.Open("Freelight pointer", 3, buttons, {REL_X, REL_Y, REL_WHEEL, REL_WHEEL_HI_RES, REL_HWHEEL, REL_HWHEEL_HI_RES}) && !told) {
    told = true;
    Log("pointer: the speed cannot be changed: /dev/uinput: %s", strerror(errno));
  }
}

// Takes the mice of the remotes, those that can be taken now.
void PointerSpeed::Impl::Take(int level) {
  lastTry = NowMs();
  MakeMouse();
  if (!out.IsOpen() || out.Age() < kDesktopNeeds) return;
  DIR* dir = opendir("/sys/class/input");
  if (!dir) return;
  bool noAccess = false, access = false;
  while (dirent* e = readdir(dir)) {
    if (strncmp(e->d_name, "event", 5) != 0) continue;
    const std::string device = std::string("/sys/class/input/") + e->d_name + "/device/";
    std::string name;
    std::getline(std::ifstream(device + "name"), name);
    HidId id{Number(device + "id/bustype"), Number(device + "id/vendor"), Number(device + "id/product")};
    NumbersFromName(id, name);
    if (SourceOf(uint16_t(id.vid), uint16_t(id.pid)) == Source::Other) continue;
    if (!MovesPointer(device)) continue;
    if (!onlyThis.empty() && name != onlyThis) continue;
    Mouse m;
    m.name = dev + "/" + e->d_name;
    m.fd = open(m.name.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (m.fd < 0) {
      noAccess |= errno == EACCES;
      continue;
    }
    access = true;
    uint8_t keys[kKeyBytes] = {}, held[kKeyBytes] = {};
    ioctl(m.fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
    bool other = false;
    for (int k = 0; k <= KEY_MAX; ++k) other |= Bit(keys, k) && !MouseButton(k);
    if (other && refused.insert(m.name).second) Log("pointer: %s has keys, too: its speed stays", m.name.c_str());
    bool ok = !other && ioctl(m.fd, EVIOCGRAB, 1) == 0;
    if (ok) {
      // What came before that the desktop has seen, too. A button it knows to be down must also be let go by
      // that mouse: then not now.
      input_event old[64];
      while (read(m.fd, old, sizeof old) > 0) {}
      ok = ioctl(m.fd, EVIOCGKEY(sizeof held), held) >= 0;
      for (const uint8_t b : held) ok = ok && !b;
    }
    if (ok) mice.push_back(m);
    else close(m.fd);  // which gives it back
  }
  closedir(dir);
  locked = noAccess && !access;
  if (locked && !told) {
    told = true;
    Log("pointer: the speed cannot be changed: the udev rule for the mouse of the remote is missing, see linux/README.md");
  }
  if (mice.empty()) return;
  static int toldLevel = -1;
  if (toldLevel != level) Log("pointer: %.2f times as fast while the button is held", Factor(toldLevel = level));
  lastMotion = NowMs();
  endSince = -1;
  holding = true;
}

void PointerSpeed::Impl::GiveBack(const char* why) {
  if (why) Log("pointer: giving the mouse back: %s", why);
  std::vector<InputFrame> up;
  for (const int b : down) up.push_back({{EV_KEY, uint16_t(b), 0}});
  if (!up.empty()) out.Send(up);
  down.clear();
  for (const Mouse& m : mice) close(m.fd);
  mice.clear();
  holding = resting = again = false;
}

// Gives the mice back, but keeps listening: nobody tells us that the same hold goes on.
void PointerSpeed::Impl::Rest() {
  for (const Mouse& m : mice) ioctl(m.fd, EVIOCGRAB, 0);
  resting = true;
  holding = false;
}

bool PointerSpeed::Impl::Pass(Mouse& m, double factor) {
  InputFrame f;
  for (InputStep s : m.frame) {
    if (s.type == EV_REL && (s.code == REL_X || s.code == REL_Y)) {
      lastMotion = NowMs();
      double& rest = s.code == REL_X ? m.restX : m.restY;
      const double v = s.value * factor + rest;
      s.value = int32_t(std::trunc(v));
      rest = v - s.value;
      if (!s.value) continue;
    } else if (s.type == EV_KEY) {
      if (s.value == 2) continue;
      if (s.value) down.insert(s.code);
      else down.erase(s.code);
    } else if (s.type != EV_REL) {
      continue;
    }
    f.push_back(s);
  }
  m.frame.clear();
  return f.empty() || out.Send({f});
}

PointerSpeed::Impl::Result PointerSpeed::Impl::Read(Mouse& m, double factor) {
  input_event e[64];
  for (;;) {
    const ssize_t n = read(m.fd, e, sizeof e);
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return Fine;
    if (n <= 0) return Gone;
    for (size_t i = 0; i < size_t(n) / sizeof e[0]; ++i) {
      if (resting) {
        again |= e[i].type == EV_REL && (e[i].code == REL_X || e[i].code == REL_Y);
      } else if (e[i].type == EV_SYN && e[i].code == SYN_DROPPED) {
        m.lost = true;
      } else if (e[i].type == EV_SYN && e[i].code == SYN_REPORT) {
        if (m.lost) {  // let go of what is not down any more
          uint8_t held[kKeyBytes] = {};
          ioctl(m.fd, EVIOCGKEY(sizeof held), held);
          m.lost = false;
          m.frame.clear();
          for (const int b : down)
            if (!Bit(held, b)) m.frame.push_back({EV_KEY, uint16_t(b), 0});
        }
        if (!Pass(m, factor)) return CannotSend;
      } else {
        m.frame.push_back({e[i].type, e[i].code, e[i].value});
      }
    }
  }
}

void PointerSpeed::Impl::Run() {
  double factor = 1;
  while (!quit) {
    const int level = want;
    if (prepare.exchange(false)) MakeMouse();
    const bool end = level < 0 || Factor(level) == 1;
    if (mice.empty() && !end && NowMs() - lastTry >= 45) Take(level);
    if (level >= 0) factor = Factor(level);
    if (resting) {
      if (end) GiveBack(nullptr);
    } else if (!mice.empty()) {
      const double now = NowMs();
      if (!end) endSince = -1;
      else if (endSince < 0) endSince = now;
      if (end && (down.empty() || now - endSince > kButtonAtMost)) GiveBack(nullptr);
      else if (!end && down.empty() && now - lastMotion > kStill) Rest();
    }
    std::vector<pollfd> p = {{wake, POLLIN, 0}};
    for (const Mouse& m : mice) p.push_back({m.fd, POLLIN, 0});
    const bool waiting = !resting && (!mice.empty() || (want >= 0 && Factor(want) != 1 && !failed));
    if (poll(p.data(), p.size(), waiting ? 50 : -1) < 0 && errno != EINTR) break;
    uint64_t n;
    if (p[0].revents && read(wake, &n, sizeof n) < 0) continue;
    for (size_t i = 1; i < p.size(); ++i) {
      const Result r = p[i].revents ? Read(mice[i - 1], factor) : Fine;
      if (r == Fine) continue;
      GiveBack(r == Gone ? "it went away" : "our own does not work");
      if (r == CannotSend) {
        out.Close();
        failed = true;  // never again
      }
      break;
    }
    if (again) {  // take them anew, at once
      GiveBack(nullptr);
      lastTry = -1e9;
    }
  }
  GiveBack(nullptr);
  out.Close();
}

PointerSpeed::PointerSpeed(const std::string& onlyThis, const std::string& dev) : impl_(new Impl) {
  impl_->onlyThis = onlyThis;
  impl_->dev = dev;
}
PointerSpeed::~PointerSpeed() {
  if (impl_->thread.joinable()) {
    impl_->quit = true;
    impl_->Wake();
    impl_->thread.join();
  }
  if (impl_->wake >= 0) close(impl_->wake);
}

void PointerSpeed::Prepare(int level) {
  if (Factor(level) == 1) return;
  impl_->Start();
  impl_->prepare = true;
  impl_->Wake();
}

void PointerSpeed::Hold(int level) {
  if (impl_->want == level) return;
  if (Factor(level) == 1 && !impl_->thread.joinable()) return;
  impl_->Start();
  impl_->want = level;
  impl_->Wake();
}

void PointerSpeed::Release() {
  if (impl_->want.exchange(-1) >= 0) impl_->Wake();
}

bool PointerSpeed::Holding() const { return impl_->holding; }
bool PointerSpeed::Locked() const { return impl_->locked; }
}  // namespace linuxspeed
