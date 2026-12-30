// SPDX-License-Identifier: MIT
#include "input_linux.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/epoll.h>
#include <sys/inotify.h>
#include <unistd.h>

#include <fstream>
#include <iterator>

namespace {
bool IsNode(const char* name) { return strncmp(name, "hidraw", 6) == 0; }

std::string ReadFile(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

// "HID_ID=0003:0000046D:0000C548": the bus and the two numbers, for USB and Bluetooth alike.
Source SourceOfNode(const std::string& uevent, unsigned* vid, unsigned* pid) {
  unsigned bus = 0;
  const size_t at = uevent.find("HID_ID=");
  if (at == std::string::npos || sscanf(uevent.c_str() + at, "HID_ID=%x:%x:%x", &bus, vid, pid) != 3) return Source::Other;
  return SourceOf(uint16_t(*vid), uint16_t(*pid));
}

constexpr uint64_t kWatch = 0;  // the ids of the devices begin at 1
}  // namespace

bool LinuxInput::Start(PointerFn pointer, KeyFn key) {
  if (epoll_ >= 0) return true;
  epoll_ = epoll_create1(EPOLL_CLOEXEC);
  if (epoll_ < 0) return false;
  pointer_ = std::move(pointer);
  key_ = std::move(key);
  // The files come and go with the devices, and a moment after one has come udev lets us use it.
  watch_ = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
  epoll_event e{};
  e.events = EPOLLIN;
  e.data.u64 = kWatch;
  if (watch_ < 0 || inotify_add_watch(watch_, dev_.c_str(), IN_CREATE | IN_ATTRIB | IN_DELETE) < 0 ||
      epoll_ctl(epoll_, EPOLL_CTL_ADD, watch_, &e) < 0)
    Log("input: cannot watch for devices (%s), looking from time to time", strerror(errno));
  Check();
  return true;
}

void LinuxInput::Stop() {
  if (epoll_ < 0) return;
  while (!devices_.empty()) Remove(devices_.begin()->first);
  if (watch_ >= 0) close(watch_);
  close(epoll_);
  epoll_ = watch_ = -1;
  locked_.clear();
  failed_.clear();
}

void LinuxInput::Remove(uint64_t id) {
  const auto it = devices_.find(id);
  if (it == devices_.end()) return;
  close(it->second->fd);  // which takes it out of the epoll, too
  it->second->fd = -1;    // for whoever is reading it right now
  devices_.erase(it);
}

void LinuxInput::Check() {
  if (epoll_ < 0) return;
  std::set<std::string> there, locked, failed;
  if (DIR* dir = opendir(sys_.c_str())) {
    while (dirent* e = readdir(dir))
      if (IsNode(e->d_name)) there.insert(e->d_name);
    closedir(dir);
  }
  std::vector<uint64_t> gone;
  std::set<std::string> open;
  for (const auto& d : devices_) {
    if (there.count(d.second->name)) open.insert(d.second->name);
    else gone.push_back(d.first);
  }
  for (const uint64_t id : gone) {
    Log("input: %s went away", devices_[id]->name.c_str());
    Remove(id);
  }
  for (const std::string& name : there) {
    if (open.count(name)) continue;
    unsigned vid = 0, pid = 0;
    auto d = std::make_shared<Device>();
    d->name = name;
    d->source = SourceOfNode(ReadFile(sys_ + "/" + name + "/device/uevent"), &vid, &pid);
    if (d->source == Source::Other) continue;
    const std::string desc = ReadFile(sys_ + "/" + name + "/device/report_descriptor");
    d->decoder = ReportDecoder(reinterpret_cast<const uint8_t*>(desc.data()), desc.size());
    if (!d->decoder.HasMouse() && !d->decoder.HasKeys()) continue;
    // Only listening, so it need not be writable.
    d->fd = ::open((dev_ + "/" + name).c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (d->fd < 0) {
      const int why = errno;
      if (why == EACCES || why == EPERM) locked.insert(name);
      failed.insert(name);
      if (!failed_.count(name))
        Log("input: cannot open %s (%s)%s", name.c_str(), strerror(why),
            why == EACCES ? ": the udev rule is missing, see linux/README.md" : "");
      continue;
    }
    epoll_event e{};
    e.events = EPOLLIN;
    e.data.u64 = ++lastId_;
    if (epoll_ctl(epoll_, EPOLL_CTL_ADD, d->fd, &e) < 0) {
      close(d->fd);
      continue;
    }
    Log("input: listening to %s, %04X:%04X, which has%s%s", name.c_str(), vid, pid, d->decoder.HasMouse() ? " a mouse" : "",
        d->decoder.HasKeys() ? " a keyboard" : "");
    devices_[lastId_] = d;
  }
  locked_.swap(locked);
  failed_.swap(failed);
}

// Has anything happened to a hidraw file?
bool LinuxInput::Changed() {
  alignas(inotify_event) char buf[4096];
  bool yes = false;
  for (ssize_t n; (n = read(watch_, buf, sizeof buf)) > 0;)
    for (char* p = buf; p < buf + n;) {
      const auto* e = reinterpret_cast<const inotify_event*>(p);
      yes |= (e->mask & IN_Q_OVERFLOW) || (e->len && IsNode(e->name));
      p += sizeof *e + e->len;
    }
  return yes;
}

void LinuxInput::Dispatch() {
  if (epoll_ < 0) return;
  epoll_event got[16];
  const int n = epoll_wait(epoll_, got, 16, 0);
  bool look = false;
  for (int i = 0; i < n && epoll_ >= 0; ++i) {
    if (got[i].data.u64 == kWatch) {
      look |= Changed();
      continue;
    }
    const auto it = devices_.find(got[i].data.u64);
    if (it == devices_.end()) continue;
    const std::shared_ptr<Device> d = it->second;
    if (got[i].events & EPOLLIN) Read(d);
    if (d->fd >= 0 && (got[i].events & (EPOLLHUP | EPOLLERR))) {
      Log("input: %s went away", d->name.c_str());
      Remove(got[i].data.u64);
      look = true;  // its successor may have the same name
    }
  }
  if (look) Check();
}

// The reports are told one by one. The callbacks may end everything, so look again after each of them.
void LinuxInput::Read(const std::shared_ptr<Device>& d) {
  uint8_t buf[512];
  for (int k = 0; k < 64 && d->fd >= 0; ++k) {  // the others want their turn, too
    const ssize_t n = read(d->fd, buf, sizeof buf);
    if (n <= 0) return;  // nothing more, or gone: then epoll says so
    const ReportDecoder::Result r = d->decoder.Decode(buf, size_t(n));
    if (r.mouse && pointer_) pointer_(d->source, r.pointer);
    for (const ReportDecoder::Key& key : r.keys)
      if (const uint16_t vk = UsageToVk(key.usage))
        if (d->fd >= 0 && key_) key_(d->source, vk, key.down);
  }
}

bool LinuxInput::Hears(Source from) const {
  for (const auto& d : devices_)
    if (d.second->source == from && d.second->decoder.HasMouse()) return true;
  return false;
}

LinuxInput::Unlock LinuxInput::HowToUnlock(const std::string& ownRule, const std::vector<std::string>& places) {
  for (const std::string& p : places)
    if (access((p + "/70-freelight.rules").c_str(), F_OK) == 0)
      return {Tr(L"Freelight is allowed to use the Spotlight, but not yet for what is connected right now. Unplug the receiver and "
                 L"plug it in again. If that does not help, restart the computer once.",
                 L"Freelight darf an den Spotlight, nur noch nicht an das, was gerade angeschlossen ist. Zieh den Empfänger ab und "
                 L"steck ihn wieder ein. Hilft das nicht, starte den Computer einmal neu."),
              {}};
  std::string quoted;  // for the shell
  for (const char c : ownRule) quoted += c == '\'' ? std::string("'\\''") : std::string(1, c);
  // Read by the user and not by root, who may not look into a mounted AppImage.
  return {Tr(L"Linux does not let Freelight use the Spotlight yet. Type this once in a terminal, then unplug the receiver and "
             L"plug it in again:",
             L"Linux lässt Freelight noch nicht an den Spotlight. Gib das einmal in einem Terminal ein, zieh dann den Empfänger "
             L"ab und steck ihn wieder ein:"),
          L"cat '" + Widen(quoted) + L"' | sudo tee /etc/udev/rules.d/70-freelight.rules >/dev/null\n"
          L"sudo modprobe uinput\n"
          L"sudo udevadm control --reload && sudo udevadm trigger\n"};
}
