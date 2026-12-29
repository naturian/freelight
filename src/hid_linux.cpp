// SPDX-License-Identifier: MIT
// Linux: talks to the remotes through /dev/hidraw*. Needs the udev rule in linux/, or the files
// belong to root only. A receiver has one such file for all its report types, where Windows
// shows one "collection" each, so the collections are read from the report descriptor and
// share the file: every channel only passes on the reports with its own number.
#ifdef __linux__
#include "hid.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>

namespace {
int Fd(HANDLE h) { return int(reinterpret_cast<intptr_t>(h)); }
HANDLE ToHandle(int fd) { return reinterpret_cast<HANDLE>(intptr_t(fd)); }

std::string ReadAll(const std::string& file) {
  std::string s;
  const int fd = open(file.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) return s;
  char buf[4096];
  for (ssize_t n; (n = read(fd, buf, sizeof buf)) > 0;) s.append(buf, size_t(n));
  close(fd);
  return s;
}

std::string Field(const std::string& uevent, const char* name) {
  const std::string key = std::string(name) + "=";
  size_t at = uevent.compare(0, key.size(), key) == 0 ? 0 : uevent.find("\n" + key);
  if (at == std::string::npos) return {};
  at = uevent.find('=', at) + 1;
  return uevent.substr(at, uevent.find('\n', at) - at);
}
}  // namespace

static std::vector<std::string> Nodes() {
  std::vector<std::string> names;
  DIR* dir = opendir("/sys/class/hidraw");
  if (!dir) return names;
  while (dirent* e = readdir(dir))
    if (strncmp(e->d_name, "hidraw", 6) == 0) names.push_back(e->d_name);
  closedir(dir);
  std::sort(names.begin(), names.end());
  return names;
}

// Also counts whether we may use them: udev grants that a moment after the device appears.
uint64_t HidPresence() {
  uint64_t h = 1469598103934665603u;
  for (const std::string& n : Nodes()) {
    const bool usable = access(("/dev/" + n).c_str(), R_OK | W_OK) == 0;
    for (const char c : n + (usable ? "+" : "-")) h = (h ^ uint8_t(c)) * 1099511628211u;
  }
  return h;
}

std::vector<HidInfo> EnumerateHid(uint16_t vid, bool readStrings) {
  std::vector<HidInfo> out;
  for (const std::string& name : Nodes()) {
    const std::string sys = "/sys/class/hidraw/" + name + "/device/";
    const std::string uevent = ReadAll(sys + "uevent");
    unsigned bus = 0, v = 0, p = 0;
    if (sscanf(Field(uevent, "HID_ID").c_str(), "%x:%x:%x", &bus, &v, &p) != 3) continue;
    if (vid && v != vid) continue;
    const std::string desc = ReadAll(sys + "report_descriptor");
    int col = 0;
    for (HidInfo& h : ParseReportDescriptor(reinterpret_cast<const uint8_t*>(desc.data()), desc.size())) {
      // The same ending as in a Windows path, so that HidInterfaceKey works for both.
      char path[64];
      snprintf(path, sizeof path, "/dev/%s&col%02x", name.c_str(), ++col);
      h.path = Widen(path);
      h.vid = uint16_t(v);
      h.pid = uint16_t(p);
      if (readStrings) h.product = Widen(Field(uevent, "HID_NAME"));
      out.push_back(h);
    }
  }
  return out;
}

bool HidChannel::Open(const HidInfo& info, ReportFn onReport, GoneFn onGone) {
  Close();
  const std::string file = Narrow(info.path.substr(0, info.path.find(L'&')));
  const int fd = open(file.c_str(), O_RDWR | O_CLOEXEC | O_NONBLOCK);
  if (fd < 0) {
    Log("hid: cannot open %s (%s)%s", file.c_str(), strerror(errno),
        errno == EACCES ? ": the udev rule is missing, see linux/README.md" : "");
    return false;
  }
  const int stop = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
  if (stop < 0) {
    close(fd);
    return false;
  }
  h_ = ToHandle(fd);
  stop_ = ToHandle(stop);
  info_ = info;
  onReport_ = std::move(onReport);
  onGone_ = std::move(onGone);
  closing_ = false;
  reader_ = std::thread([this] { ReaderLoop(); });
  return true;
}

void HidChannel::Close() {
  if (h_ == INVALID_HANDLE_VALUE) return;
  closing_ = true;
  const uint64_t one = 1;
  if (write(Fd(stop_), &one, sizeof one) < 0) Log("hid: cannot stop the reader (%s)", strerror(errno));
  if (reader_.joinable()) reader_.join();
  std::lock_guard<std::mutex> lk(writeMutex_);
  close(Fd(h_));
  close(Fd(stop_));
  h_ = INVALID_HANDLE_VALUE;
  stop_ = nullptr;
}

void HidChannel::ReaderLoop() {
  uint8_t buf[256];
  bool gone = false;
  while (!closing_) {
    pollfd p[2] = {{Fd(h_), POLLIN, 0}, {Fd(stop_), POLLIN, 0}};
    if (poll(p, 2, -1) < 0) {
      if (errno == EINTR) continue;
      gone = true;
      break;
    }
    if (p[1].revents) break;
    if (p[0].revents & POLLIN) {
      const ssize_t n = read(Fd(h_), buf, sizeof buf);
      if (n > 0) {
        if ((!info_.reportId || buf[0] == info_.reportId) && onReport_) onReport_(buf, size_t(n));
        continue;
      }
      if (n < 0 && (errno == EAGAIN || errno == EINTR)) continue;
      gone = true;
      break;
    }
    if (p[0].revents) {  // unplugged
      gone = true;
      break;
    }
  }
  if (gone && !closing_ && onGone_) onGone_();
}

bool HidChannel::Write(const uint8_t* data, size_t len) {
  std::lock_guard<std::mutex> lk(writeMutex_);
  if (h_ == INVALID_HANDLE_VALUE || info_.outLen == 0) return false;
  std::vector<uint8_t> b(info_.outLen, 0);
  memcpy(b.data(), data, std::min<size_t>(len, b.size()));
  for (int attempt = 0; attempt < 3; ++attempt) {
    const ssize_t n = write(Fd(h_), b.data(), b.size());
    if (n == ssize_t(b.size())) return true;
    if (n >= 0 || (errno != EAGAIN && errno != EINTR)) return false;
    Sleep(5);
  }
  return false;
}
#endif
