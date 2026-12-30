// SPDX-License-Identifier: MIT
// Linux: the whole program (qt/main.cpp) with a remote that is played, for tests/nested/talk.sh. All the rest is real: the HID++ side
// (src/presenter.*, against mock_hid.cpp in place of src/hid_linux.cpp), the reader of the reports, the engine, the desktop, and what is
// typed and clicked with /dev/uinput. So never start it on the desktop you sit at.
//
// As with a real remote, what it does by itself also reaches the desktop, as a keyboard and a mouse of Logitech in the kernel. There are
// a keyboard and a mouse of somebody else, too. It is behind a receiver, or with $BLUETOOTH connected directly: then the light press is only
// seen as motion. It obeys lines in the pipe $PLAYED:
//   light 1|0             the highlight button is held lightly: 125 reports of motion a second, also with a still hand
//   hard 1|0              ... pressed hard
//   move X Y MS           the hand moves; only while the button is held
//   next | back | action  pressed for a moment.  hold next | hold back: longer
//   key CODE | mouse X Y | click | down | up   of somebody else
//   gone | there          out of range, and back
#include "mock_hid.h"

#include <thread>
#include <utility>

#include "../linux/input_linux.h"
#include "../linux/uinput_device.h"
#define CHECK(...) (void)(__VA_ARGS__)
#include "fake_hidraw.h"
#include "test_reports.h"

namespace {
class Remote {
 public:
  Files files;
  Remote() {
    const bool bluetooth = getenv("BLUETOOTH") != nullptr;
    const char* id = bluetooth ? "0005:0000046D:0000B506" : "0003:0000046D:0000C548";
    files.Plug("hidraw0", id, kKeyboard);
    files.Plug("hidraw1", id, kMouse);
    mock::SetReceiverMode(!bluetooth);
  }
  void Go() {
    const char* pipe = getenv("PLAYED");
    if (!pipe || std::exchange(going_, true)) return;
    std::vector<uint16_t> keys;
    for (uint16_t k = 1; k < 120; ++k) keys.push_back(k);
    const std::vector<uint16_t> buttons{kLeft, kLeft + 1, kLeft + 2}, motions{kX, kY, 8};
    if (!keys_.Open("Logitech USB Receiver", 0xC548, keys, {}, 0x046D) || !mouse_.Open("Logitech USB Receiver Mouse", 0xC548, buttons, motions, 0x046D) ||
        !otherKeys_.Open("Somebody's Keyboard", 0x2113, keys, {}, 0x413C) || !otherMouse_.Open("Somebody's Mouse", 0x301A, buttons, motions, 0x413C))
      perror("uinput");
    std::thread([this] { Hand(); }).detach();
    std::thread([this, pipe] {
      const int f = open(pipe, O_RDWR | O_CLOEXEC);
      std::string line;
      for (char c; read(f, &c, 1) == 1;)
        if (c == '\n') Obey(std::exchange(line, ""));
        else line += c;
    }).detach();
  }

 private:
  static constexpr uint16_t kKey = 1, kRel = 2, kX = 0, kY = 1, kLeft = 0x110;

  // The highlight button is held: a report every 8 ms.
  void Hand() {
    for (double at = NowMs();; Sleep(std::max(0, int(at - NowMs())))) {
      at += 8;
      if (!light_ && !hard_) continue;
      int dx = 0, dy = 0;
      {
        std::lock_guard<std::mutex> lk(m_);
        if (steps_ > 0) {
          dx = int(std::lround(toX_ / steps_)), dy = int(std::lround(toY_ / steps_));
          toX_ -= dx, toY_ -= dy, --steps_;
        }
      }
      Report("hidraw1", {2, 0, 0, uint8_t(dx), uint8_t(dx >> 8), uint8_t(dy), uint8_t(dy >> 8), 0, 0});
      if (dx || dy) mouse_.Send({{{kRel, kX, dx}, {kRel, kY, dy}}});
    }
  }

  void Obey(const std::string& line) {
    char what[20] = "", which[20] = "";
    int a = 0, b = 0, ms = 0;
    sscanf(line.c_str(), "%19s %19s", what, which);
    sscanf(line.c_str(), "%*s %d %d %d", &a, &b, &ms);
    const std::string w = what, n = which;
    if (w == "light") light_ = a;
    if (w == "hard") hard_ = a;
    if (w == "light" || w == "hard") mock::Press(hard_ ? 400 : light_ ? 50 : 0);
    if (w == "move") {
      std::lock_guard<std::mutex> lk(m_);
      toX_ += a, toY_ += b, steps_ = std::max(1, ms / 8);
    }
    if (w == "next") Press(hidpp::CID_NEXT, 0x4F, 106, 45);
    if (w == "back") Press(hidpp::CID_BACK, 0x50, 105, 45);
    if (w == "action") Press(hidpp::CID_LASER_SHORT, 0, 0, 45);
    if (w == "hold") Press(n == "next" ? hidpp::CID_NEXT_HOLD : hidpp::CID_BACK_HOLD, 0, 0, 700);
    if (w == "key") Tap(otherKeys_, uint16_t(a));
    if (w == "mouse") otherMouse_.Send({{{kRel, kX, a}, {kRel, kY, b}}});
    if (w == "click") Tap(otherMouse_, kLeft);
    if (w == "down" || w == "up") otherMouse_.Send({{{kKey, kLeft, w == "down"}}});
    if (w == "gone") mock::SetOutOfRange(true);
    if (w == "there") mock::SetOutOfRange(false), mock::AnnounceReconnect();
    printf("%.0f %s\n", NowMs(), line.c_str());
    fflush(stdout);
  }

  // A button that nobody has taken over does what the remote does with it: a key.
  void Press(uint16_t cid, uint8_t usage, uint16_t code, int ms) {
    bool taken;
    {
      std::lock_guard<std::mutex> lk(mock::m);
      taken = mock::reporting[cid] & 1;
    }
    if (taken) {  // with the highlight button held, both are told
      const bool both = light_ && mock::reporting[hidpp::CID_HIGHLIGHT_SOFT] & 1;
      both ? mock::PressButtons({hidpp::CID_HIGHLIGHT_SOFT, cid}) : mock::PressButtons({cid});
      Sleep(DWORD(ms));
      both ? mock::PressButtons({hidpp::CID_HIGHLIGHT_SOFT}) : mock::PressButtons({});
    } else if (usage) {
      Report("hidraw0", {0, 0, usage, 0, 0, 0, 0, 0});
      Tap(keys_, code);
      Report("hidraw0", {0, 0, 0, 0, 0, 0, 0, 0});
    }
  }
  static void Tap(VirtualDevice& d, uint16_t code) {
    d.Send({{{kKey, code, 1}}});
    Sleep(45);
    d.Send({{{kKey, code, 0}}});
  }
  // Lost if nobody listens. A pipe that is closed would be a remote that is gone, so it stays open.
  void Report(const std::string& node, const std::vector<uint8_t>& r) {
    std::lock_guard<std::mutex> lk(m_);
    std::unique_ptr<Pen>& p = pens_[node];
    if (!p || p->fd < 0 || !p->Say(r)) p = std::make_unique<Pen>(files.dev + "/" + node), p->Say(r);
  }

  std::atomic<bool> light_{false}, hard_{false};
  bool going_ = false;
  std::mutex m_;
  double toX_ = 0, toY_ = 0;
  int steps_ = 0;
  std::map<std::string, std::unique_ptr<Pen>> pens_;
  VirtualDevice keys_, mouse_, otherKeys_, otherMouse_;
};

Remote& Played() {
  static Remote* r = new Remote;  // its threads go on until the very end
  return *r;
}

struct PlayedInput : LinuxInput {
  PlayedInput() : LinuxInput(Played().files.dev, Played().files.sys) { Played().Go(); }
};
}  // namespace

#define LinuxInput PlayedInput
#define main Freelight
#include "../qt/main.cpp"
#undef main

// Afterwards, also in the process that cleans up after a crash, the remote says which of its buttons somebody still has.
int main(int argc, char** argv) {
  const int code = Freelight(argc, argv);
  if (mock::fromHost.empty()) return code;
  int taken = 0;
  for (const auto& [cid, how] : mock::reporting) taken += how & 1;
  printf("the remote was spoken to, buttons still taken: %d\n", taken);
  return code;
}
