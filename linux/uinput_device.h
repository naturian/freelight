// SPDX-License-Identifier: MIT
// Linux: a mouse or keyboard that only exists in software (/dev/uinput). The desktop takes it for a real
// one, on X11 and on Wayland. It is gone when we are, however we end; and with a device that goes, libinput
// lets go of every key and button that was still down on it.
#pragma once
#include "../src/common.h"

struct InputStep {
  uint16_t type, code;
  int32_t value;
};
// What happens at the same moment; the kernel is told the end of each.
using InputFrame = std::vector<InputStep>;

class VirtualDevice {
 public:
  VirtualDevice() = default;
  VirtualDevice(const VirtualDevice&) = delete;
  VirtualDevice& operator=(const VirtualDevice&) = delete;
  ~VirtualDevice() { Close(); }

  // keys and motions: EV_KEY and EV_REL codes. vendor: the tests make a "remote" with it.
  bool Open(const char* name, uint16_t product, const std::vector<uint16_t>& keys, const std::vector<uint16_t>& motions,
            uint16_t vendor = kVendor);
  void Close();
  bool IsOpen() const { return fd_ >= 0; }
  // The desktop needs a moment to find a new device; what it sends before is lost.
  double Age() const { return IsOpen() ? NowMs() - since_ : 0; }
  // All frames in one go: nobody can come in between, and we cannot crash halfway.
  bool Send(const std::vector<InputFrame>& frames);
  std::string Node() const;  // /dev/input/eventN, for the tests

  static constexpr uint16_t kVendor = 0x4672;  // "Fr", nobody's number

 private:
  int fd_ = -1;
  double since_ = 0;
};
