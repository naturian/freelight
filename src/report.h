// SPDX-License-Identifier: MIT
// Linux and macOS: what the raw reports of a mouse or a keyboard say. Where the bits are is read from
// the report descriptor of the device, so any receiver and Bluetooth work the same way. Plain C++
// without any call to the system: tests/test_mac.mm and tests/test_linux_input.cpp feed it recorded
// reports. (On Windows raw input does all this.)
#pragma once
#include "engine.h"

#include <map>
#include <set>

// Which remote or receiver a device is, by its USB or Bluetooth number (as in main.cpp).
Source SourceOf(uint16_t vid, uint16_t pid);

// A key of the keyboard page of HID, as far as the remotes type it. 0 = not of interest. Letters
// are none of them: behind a shared receiver they would be somebody's typing.
uint16_t UsageToVk(uint16_t usage);

class ReportDecoder {
 public:
  struct Key {
    uint16_t usage;  // of the keyboard page (0x07)
    bool down;
  };
  struct Result {
    bool mouse = false;  // it was a report of a mouse, even if it says that nothing has changed
    PointerReport pointer;
    std::vector<Key> keys;  // only what has changed
  };

  ReportDecoder() = default;
  ReportDecoder(const uint8_t* descriptor, size_t n);
  bool HasMouse() const { return mouse_; }
  bool HasKeys() const { return keys_; }

  // A report as IOKit and hidraw hand it over: numbered ones begin with their number.
  Result Decode(const uint8_t* report, size_t n);

 private:
  struct Field {
    uint8_t id = 0;
    uint32_t bit = 0, size = 0;  // the number of the report does not count
    uint32_t usage = 0;          // page << 16 | usage; of an array: the first one
    uint32_t usageMax = 0;       // of an array: the last one
    int32_t min = 0, max = 0;    // below 0: the value is signed
    bool array = false;
  };
  static bool Read(const Field& f, const uint8_t* data, size_t n, int32_t* v);

  std::vector<Field> fields_;
  bool numbered_ = false, mouse_ = false, keys_ = false;
  // As of the last report with the same number: reports tell a state, events are the difference.
  // (The keyboard of the Bolt receiver repeats its state about 40 times a second for ever.)
  std::map<uint8_t, std::set<uint16_t>> down_;
  std::map<uint8_t, uint32_t> buttons_;
};
