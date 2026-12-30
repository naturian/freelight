// SPDX-License-Identifier: MIT
#include "uinput_device.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>
#include <unistd.h>

bool VirtualDevice::Open(const char* name, uint16_t product, const std::vector<uint16_t>& keys,
                         const std::vector<uint16_t>& motions, uint16_t vendor) {
  Close();
  const int fd = open("/dev/uinput", O_RDWR | O_CLOEXEC | O_NONBLOCK);
  if (fd < 0) return false;  // errno tells why
  bool ok = ioctl(fd, UI_SET_EVBIT, EV_KEY) >= 0 && (motions.empty() || ioctl(fd, UI_SET_EVBIT, EV_REL) >= 0);
  for (const uint16_t k : keys) ok = ok && ioctl(fd, UI_SET_KEYBIT, k) >= 0;
  for (const uint16_t m : motions) ok = ok && ioctl(fd, UI_SET_RELBIT, m) >= 0;
  uinput_setup s{};
  s.id.bustype = BUS_VIRTUAL;
  s.id.vendor = vendor;
  s.id.product = product;
  s.id.version = 1;
  snprintf(s.name, sizeof s.name, "%s", name);
  if (!ok || ioctl(fd, UI_DEV_SETUP, &s) < 0 || ioctl(fd, UI_DEV_CREATE) < 0) {
    const int why = errno;
    close(fd);
    errno = why;
    return false;
  }
  fd_ = fd;
  since_ = NowMs();
  return true;
}

void VirtualDevice::Close() {
  if (fd_ < 0) return;
  close(fd_);  // which also removes it
  fd_ = -1;
}

bool VirtualDevice::Send(const std::vector<InputFrame>& frames) {
  if (fd_ < 0) return false;
  std::vector<input_event> out;
  const auto add = [&out](uint16_t type, uint16_t code, int32_t value) {
    input_event e{};
    e.type = type;
    e.code = code;
    e.value = value;
    out.push_back(e);
  };
  for (const InputFrame& f : frames) {
    if (f.empty()) continue;
    for (const InputStep& s : f) add(s.type, s.code, s.value);
    add(EV_SYN, SYN_REPORT, 0);
  }
  if (out.empty()) return true;
  const size_t n = out.size() * sizeof out[0];
  ssize_t done;
  do done = write(fd_, out.data(), n);
  while (done < 0 && errno == EINTR);
  return done == ssize_t(n);
}

std::string VirtualDevice::Node() const {
  char name[64] = {};
  if (fd_ < 0 || ioctl(fd_, UI_GET_SYSNAME(sizeof name), name) < 0) return {};
  std::string node;
  if (DIR* dir = opendir((std::string("/sys/devices/virtual/input/") + name).c_str())) {
    while (dirent* e = readdir(dir))
      if (strncmp(e->d_name, "event", 5) == 0) node = std::string("/dev/input/") + e->d_name;
    closedir(dir);
  }
  return node;
}
