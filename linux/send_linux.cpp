// SPDX-License-Identifier: MIT
#include "send_linux.h"

#include <errno.h>
#include <linux/input-event-codes.h>
#include <sys/timerfd.h>
#include <unistd.h>

namespace {
// The keys of a usual keyboard. (Without the whole first row udev does not take it for one, and codes
// from 248 on do not exist on X11.)
std::vector<uint16_t> AllKeys() {
  std::vector<uint16_t> k;
  const auto add = [&k](int from, int to) {
    for (int c = from; c <= to; ++c) k.push_back(uint16_t(c));
  };
  add(KEY_ESC, KEY_KPDOT);
  add(KEY_102ND, KEY_F12);
  add(KEY_KPENTER, KEY_DELETE);
  add(KEY_MUTE, KEY_VOLUMEUP);
  add(KEY_NEXTSONG, KEY_STOPCD);
  add(KEY_F13, KEY_F24);
  return k;
}

constexpr double kClick = 40;  // ms
}  // namespace

void LinuxSender::Start(PointerFn pointer, KeyFn key, FindKey find) {
  pointer_ = std::move(pointer);
  key_ = std::move(key);
  find_ = std::move(find);
  if (timer_ < 0) timer_ = timerfd_create(CLOCK_BOOTTIME, TFD_CLOEXEC | TFD_NONBLOCK);  // the clock of NowMs
  Check();
}

void LinuxSender::Stop() {
  Post(mouse_, {{{EV_KEY, BTN_LEFT, 0}}});  // nothing, if it is not down
  keyboard_.Close();
  mouse_.Close();
  if (timer_ >= 0) close(timer_);
  timer_ = -1;
  held_ = false;
  echoes_.clear();
  steps_.clear();
}

bool LinuxSender::Check() {
  if (timer_ < 0 || CanSend()) return false;
  if (keyboard_.Open(kOurKeyboard, 1, AllKeys(), {}) &&
      mouse_.Open("Freelight mouse", 2, {BTN_LEFT, BTN_RIGHT, BTN_MIDDLE},
                  {REL_X, REL_Y, REL_WHEEL, REL_WHEEL_HI_RES, REL_HWHEEL, REL_HWHEEL_HI_RES})) {
    Log("platform: keys and clicks can be sent");
    told_ = false;
    return true;
  }
  if (!told_)
    Log("platform: cannot send keys and clicks: /dev/uinput: %s%s", strerror(errno),
        errno == EACCES ? ", the udev rule is missing, see linux/README.md" : "");
  told_ = true;
  keyboard_.Close();
  return false;
}

bool LinuxSender::Post(VirtualDevice& to, const std::vector<InputFrame>& frames) {
  if (!CanSend()) return false;
  if (to.Send(frames)) return true;
  Log("platform: sending failed (%s)", strerror(errno));
  return false;
}

// -------------------------------------------------------------------------- what comes back
void LinuxSender::Came(const Echo& e) {
  echoes_.push_back(e);
  Arm();
}

// Wakes the front end for what comes next.
void LinuxSender::Arm() {
  if (timer_ < 0) return;
  itimerspec t{};
  if (!echoes_.empty() || !steps_.empty()) {
    const double wait = echoes_.empty() ? std::max(steps_.front().at - NowMs(), 0.) : 0;
    t.it_value.tv_sec = time_t(wait / 1000);
    t.it_value.tv_nsec = long(std::fmod(wait, 1000) * 1e6) + 1;  // 0 would switch it off
  }
  if (timerfd_settime(timer_, 0, &t, nullptr) < 0) Log("platform: cannot wake up (%s)", strerror(errno));
}

void LinuxSender::Dispatch() {
  uint64_t n = 0;
  if (timer_ < 0 || read(timer_, &n, sizeof n) < 0) return;
  SendDue();
  // The engine may send something new meanwhile: that comes with the next round.
  std::vector<Echo> now;
  now.swap(echoes_);
  for (const Echo& e : now) {
    if (timer_ < 0) return;
    if (e.vk && key_) key_(e.vk, e.down);
    if (!e.vk && pointer_) pointer_(e.pointer);
  }
  Arm();
}

// -------------------------------------------------------------------------- keys and mouse
void LinuxSender::Chord(uint16_t chord, ShowApp front) {
  const uint16_t vk = chord & 0xFF;
  if (!vk || !CanSend()) return;
  const LinuxKey k = KeyToPress(chord, front, find_);
  if (k.kind != LinuxKey::Code) {
    Log("platform: this keyboard layout has no key %02X", vk);
    return;
  }
  const struct {
    bool on;
    uint16_t code;
  } mods[] = {{k.ctrl, KEY_LEFTCTRL}, {k.alt, KEY_LEFTALT}, {k.shift, KEY_LEFTSHIFT}};
  std::vector<InputFrame> f;
  for (const auto& m : mods)
    if (m.on) f.push_back({{EV_KEY, m.code, 1}});
  f.push_back({{EV_KEY, k.code, 1}});
  f.push_back({{EV_KEY, k.code, 0}});
  for (int i = 2; i >= 0; --i)
    if (mods[i].on) f.push_back({{EV_KEY, mods[i].code, 0}});
  if (!Post(keyboard_, f)) return;
  Echo e;
  e.vk = vk;
  for (const bool down : {true, false}) {
    e.down = down;
    Came(e);
  }
}

// Now, or once the mouse has done what comes before.
void LinuxSender::Later(bool button, const std::vector<InputFrame>& frames, const Echo* echo) {
  if (!CanSend()) return;
  double at = steps_.empty() ? NowMs() : std::max(NowMs(), steps_.back().at);
  if (button) at = lastButton_ = std::max(at, lastButton_ + kClick);
  steps_.push_back({at, frames, echo ? *echo : Echo(), echo != nullptr});
  SendDue();
  Arm();
}

void LinuxSender::SendDue() {
  while (!steps_.empty() && steps_.front().at <= NowMs()) {
    const MouseStep s = steps_.front();
    steps_.pop_front();
    if (Post(mouse_, s.frames) && s.tell) echoes_.push_back(s.echo);
  }
}

void LinuxSender::Button(uint16_t button, bool down) {
  Echo e;
  (down ? e.pointer.leftDown : e.pointer.leftUp) = true;
  Later(true, {{{EV_KEY, button, down ? 1 : 0}}}, button == kLeft ? &e : nullptr);
}

void LinuxSender::MouseClick(uint16_t button) {
  if (held_ && button == kLeft) return;
  Button(button, true);
  Button(button, false);
}

void LinuxSender::MouseButton(bool down) {
  if (down == held_ || !CanSend()) return;
  held_ = down;
  Button(kLeft, down);
}

// It comes back too, but the engine does nothing with the motion of others: not worth telling.
void LinuxSender::MouseMove(int dx, int dy) {
  InputFrame f;
  if (dx) f.push_back({EV_REL, REL_X, dx});
  if (dy) f.push_back({EV_REL, REL_Y, dy});
  if (!f.empty()) Later(false, {f}, nullptr);
}

void LinuxSender::MouseWheel(int steps) {
  if (!steps) return;
  const int one = steps > 0 ? 1 : -1;
  // Both kinds, as the kernel does for a real wheel: who knows the finer one ignores the other.
  const std::vector<InputFrame> f(size_t(std::abs(steps)), {{EV_REL, REL_WHEEL, one}, {EV_REL, REL_WHEEL_HI_RES, one * 120}});
  Echo e;
  e.pointer.wheel = true;
  Later(false, f, &e);
}

void LinuxSender::MouseWheelSideways(int steps) {
  const int one = steps > 0 ? 1 : -1;
  if (steps) Later(false, std::vector<InputFrame>(size_t(std::abs(steps)), {{EV_REL, REL_HWHEEL, one}, {EV_REL, REL_HWHEEL_HI_RES, one * 120}}), nullptr);
}
