// SPDX-License-Identifier: MIT
// macOS: what the raw reports of a mouse or a keyboard say. Where the bits are is read from the
// report descriptor of the device, so any receiver and Bluetooth work the same way. Plain C++
// without any call to the system: tests/test_mac.mm feeds it recorded reports.
#pragma once
#include "../src/engine.h"

#include <map>
#include <set>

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

  // A report as IOKit hands it over: numbered ones begin with their number.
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
