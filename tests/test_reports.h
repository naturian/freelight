// SPDX-License-Identifier: MIT
// Recorded descriptors and reports for src/report.*, for the tests on macOS and Linux. Needs their CHECK.
#pragma once
#include "../src/report.h"

namespace {

std::vector<uint8_t> Hex(const char* s) {
  std::vector<uint8_t> out;
  for (unsigned v; sscanf(s, "%2x", &v) == 1; s += 2) out.push_back(uint8_t(v));
  return out;
}
ReportDecoder Decoder(const char* hex) {
  const auto d = Hex(hex);
  return ReportDecoder(d.data(), d.size());
}
ReportDecoder::Result Feed(ReportDecoder& d, std::vector<uint8_t> report) { return d.Decode(report.data(), report.size()); }

// As the receiver of a Spotlight 2 (046D:C548) describes itself on a Mac.
const char kKeyboard[] =
    "05010906a1019508750115002501050719e029e7810281039505050819012905910295017503910395067508150026ff00050719002aff008100c0";
const char kMouse[] =
    "05010902a10185020901a100951075011500250105091901291081029502751016018026ff7f0501093009318106950175081581257f0938"
    "81069501050c0a38028106c0c0050c0901a101850395027510150126ff0219012aff028100c005010980a101850495017502150125030982"
    "098109838100750115002501099b810675058103c005010913a101850b950175011500250109e18106750f8103c0";
const char kVendor[] =
    "0600ff0901a101851095067508150026ff000901810009019100c00600ff0902a101851195137508150026ff000902810009029100c0";
// The simplest mouse there is: three buttons, 8-bit motion, no report number.
const char kBootMouse[] =
    "05010902a1010901a1000509190129031500250195037501810295017505810305010930093109381581257f750895038106c0c0";
// Mouse (report 1) and keyboard (report 2) in one device, as over Bluetooth.
std::string BothInOne() {
  std::string mouse = kBootMouse, keys = kKeyboard;
  mouse.insert(12, "8501");
  keys.insert(12, "8502");
  return mouse + keys;
}

inline void TestReports() {
  printf("reports\n");
  CHECK(!Decoder(kVendor).HasMouse() && !Decoder(kVendor).HasKeys());
  CHECK(!ReportDecoder(nullptr, 0).HasMouse());

  ReportDecoder k = Decoder(kKeyboard);
  CHECK(k.HasKeys() && !k.HasMouse());
  const std::vector<uint8_t> idle(8, 0), right = {0, 0, 0x4F, 0, 0, 0, 0, 0};
  bool quiet = true;
  for (int i = 0; i < 1000; ++i) {
    const auto r = Feed(k, idle);
    quiet = quiet && r.keys.empty() && !r.mouse;
  }
  CHECK(quiet);  // 24 seconds of the receiver talking to itself
  auto r = Feed(k, right);
  CHECK(r.keys.size() == 1 && r.keys[0].usage == 0x4F && r.keys[0].down);
  CHECK(Feed(k, right).keys.empty() && Feed(k, right).keys.empty());  // still the same press
  r = Feed(k, idle);
  CHECK(r.keys.size() == 1 && r.keys[0].usage == 0x4F && !r.keys[0].down);
  CHECK(Feed(k, idle).keys.empty());
  r = Feed(k, {0x02, 0, 0x3E, 0, 0, 0, 0, 0});  // Shift + F5 in one report
  CHECK(r.keys.size() == 2 && r.keys[0].usage == 0x3E && r.keys[1].usage == 0xE1);
  CHECK(Feed(k, {0x02, 0, 1, 1, 1, 1, 1, 1}).keys.empty());  // too many keys: nothing is certain
  CHECK(Feed(k, {0x02, 0, 0x3E, 0, 0, 0, 0, 0}).keys.empty());
  r = Feed(k, {0, 0, 0x50, 0, 0, 0, 0, 0});  // straight from one key to the next
  CHECK(r.keys.size() == 3 && r.keys[2].usage == 0x50 && r.keys[2].down);

  ReportDecoder m = Decoder(kMouse);
  CHECK(m.HasMouse() && !m.HasKeys());
  auto report = [&](uint16_t buttons, int dx, int dy, int wheel = 0, int pan = 0) {
    return Feed(m, {2, uint8_t(buttons), uint8_t(buttons >> 8), uint8_t(dx), uint8_t(dx >> 8), uint8_t(dy), uint8_t(dy >> 8),
                    uint8_t(wheel), uint8_t(pan)});
  };
  r = report(0, -5, 300);
  CHECK(r.mouse && r.pointer.dx == -5 && r.pointer.dy == 300 && r.pointer.noButtonFlags);
  r = report(0, 0, 0);  // the button is held, the hand is still: that is a report, too
  CHECK(r.mouse && r.pointer.dx == 0 && r.pointer.dy == 0 && r.pointer.noButtonFlags);
  r = report(1, 0, 0);
  CHECK(r.pointer.leftDown && !r.pointer.leftUp && !r.pointer.noButtonFlags);
  r = report(1, 3, 0);
  CHECK(!r.pointer.leftDown && !r.pointer.leftUp && r.pointer.noButtonFlags && r.pointer.dx == 3);
  r = report(0, 0, 0);
  CHECK(r.pointer.leftUp && !r.pointer.leftDown && !r.pointer.noButtonFlags);
  r = report(2, 0, 0);  // the right one
  CHECK(!r.pointer.leftDown && !r.pointer.noButtonFlags);
  report(0, 0, 0);
  r = report(0, 0, 0, -1);
  CHECK(r.pointer.wheel && !r.pointer.noButtonFlags);
  r = report(0, 0, 0, 0, 1);
  CHECK(!r.pointer.wheel && !r.pointer.noButtonFlags);
  CHECK(!Feed(m, {3, 0xE9, 0, 0, 0}).mouse);  // the volume keys of the same interface
  CHECK(!Feed(m, {2}).mouse && !Feed(m, {}).mouse && !Feed(m, {2, 0}).mouse);

  ReportDecoder b = Decoder(kBootMouse);
  r = Feed(b, {1, 0xFF, 2, 0});
  CHECK(r.mouse && r.pointer.leftDown && r.pointer.dx == -1 && r.pointer.dy == 2);

  // Each report changes only its own part.
  ReportDecoder bt = Decoder(BothInOne().c_str());
  CHECK(bt.HasMouse() && bt.HasKeys());
  r = Feed(bt, {2, 0, 0, 0x4F, 0, 0, 0, 0, 0});
  CHECK(!r.mouse && r.keys.size() == 1);
  r = Feed(bt, {1, 0, 4, 0, 0});
  CHECK(r.mouse && r.pointer.dx == 4 && r.keys.empty());

  // Broken descriptors must not hurt.
  const auto whole = Hex(kMouse);
  for (size_t n = 0; n < whole.size(); ++n) {
    ReportDecoder d(whole.data(), n);
    Feed(d, {2, 1, 0, 1, 0, 1, 0, 1, 1});
  }
  CHECK(true);
}

}  // namespace
