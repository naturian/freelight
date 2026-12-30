// SPDX-License-Identifier: MIT
// For the tests on Linux: /dev/hidraw* and what /sys knows about them, played by pipes with a name in a folder of their own.
#pragma once
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

namespace {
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
  void Plug(const std::string& name, const char* id, const char* descriptor, mode_t mode = 0600, const char* called = "Test") {
    const std::string d = sys + "/" + name;
    mkdir(d.c_str(), 0700);
    mkdir((d + "/device").c_str(), 0700);
    std::ofstream(d + "/device/uevent") << "DRIVER=hid-generic\nHID_ID=" << id << "\nHID_NAME=" << called << "\n";
    std::vector<uint8_t> bytes;
    for (unsigned v; sscanf(descriptor, "%2x", &v) == 1; descriptor += 2) bytes.push_back(uint8_t(v));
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

inline bool Ready(int fd, int ms) {
  pollfd p = {fd, POLLIN, 0};
  return poll(&p, 1, ms) > 0 && p.revents & POLLIN;
}
}  // namespace
