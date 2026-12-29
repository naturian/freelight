// SPDX-License-Identifier: MIT
// Minimal HID access: enumerate collections and talk to one, with a reader thread of its own.
// hid.cpp for Windows, hid_linux.cpp, hid_mac.cpp, and tests/mock_hid.cpp for the simulated remote.
#pragma once
#include "common.h"

#include <thread>

struct HidInfo {
  std::wstring path;
  uint16_t vid = 0, pid = 0, usagePage = 0, usage = 0;
  uint16_t inLen = 0, outLen = 0;
  std::wstring product;
  uint8_t reportId = 0;  // Linux, macOS: only reports with this number belong to the collection
};

// All present HID collections for a vendor (0 = every vendor).
std::vector<HidInfo> EnumerateHid(uint16_t vid, bool readStrings);

#ifndef _WIN32
std::vector<HidInfo> ParseReportDescriptor(const uint8_t* d, size_t n);
#endif

// Changes whenever a HID device comes or goes. 0 where the app is told in other ways (Windows).
uint64_t HidPresence();

// Path with the collection number removed, so collections of one USB/BLE
// interface compare equal.
std::wstring HidInterfaceKey(const std::wstring& path);

class HidChannel {
 public:
  using ReportFn = std::function<void(const uint8_t*, size_t)>;
  using GoneFn = std::function<void()>;

  HidChannel() = default;
  HidChannel(const HidChannel&) = delete;
  HidChannel& operator=(const HidChannel&) = delete;
  ~HidChannel() { Close(); }

  bool Open(const HidInfo& info, ReportFn onReport, GoneFn onGone);
  void Close();
  bool IsOpen() const { return h_ != INVALID_HANDLE_VALUE; }
  bool Write(const uint8_t* data, size_t len);
  const HidInfo& Info() const { return info_; }

 private:
  void ReaderLoop();
  HANDLE h_ = INVALID_HANDLE_VALUE;
#ifndef __APPLE__
  HANDLE stop_ = nullptr;
#endif
  std::thread reader_;
  HidInfo info_;
  ReportFn onReport_;
  GoneFn onGone_;
  std::mutex writeMutex_;
  std::atomic<bool> closing_{false};
};
