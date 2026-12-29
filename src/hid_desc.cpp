// SPDX-License-Identifier: MIT
// Reads HID report descriptors, for the systems that do not split a device into collections.
#ifndef _WIN32
#include "hid.h"

// One entry per report number of every top-level collection, with the lengths Windows would
// give: the number itself counts.
std::vector<HidInfo> ParseReportDescriptor(const uint8_t* d, size_t n) {
  std::vector<HidInfo> out;
  struct Global {
    uint32_t page = 0, size = 0, count = 0, id = 0;
  } g;
  std::vector<Global> stack;
  uint32_t usage = 0;
  bool haveUsage = false;
  int depth = 0;
  uint16_t topPage = 0, topUsage = 0;
  struct Bits {
    uint32_t id, in, out;
  };
  std::vector<Bits> bits;
  auto of = [&](uint32_t id) -> Bits& {
    for (Bits& b : bits)
      if (b.id == id) return b;
    bits.push_back({id, 0, 0});
    return bits.back();
  };
  for (size_t i = 0; i < n;) {
    const uint8_t head = d[i++];
    if (head == 0xFE) {  // long item: skip
      if (i + 1 >= n) break;
      i += 2 + size_t(d[i]);
      continue;
    }
    const size_t len = (head & 3) == 3 ? 4 : (head & 3);
    if (i + len > n) break;
    uint32_t v = 0;
    for (size_t k = 0; k < len; ++k) v |= uint32_t(d[i + k]) << (8 * k);
    i += len;
    switch (head & 0xFC) {
      case 0x04: g.page = v; break;
      case 0x74: g.size = v; break;
      case 0x94: g.count = v; break;
      case 0x84: g.id = v; break;
      case 0xA4: stack.push_back(g); break;
      case 0xB4:
        if (!stack.empty()) g = stack.back(), stack.pop_back();
        break;
      case 0x08:
        if (!haveUsage) usage = len == 4 ? v : (g.page << 16) | v, haveUsage = true;
        break;
      case 0xA0:  // collection
        if (depth++ == 0) {
          topPage = uint16_t(usage >> 16);
          topUsage = uint16_t(usage);
          bits.clear();
        }
        usage = 0, haveUsage = false;
        break;
      case 0xC0:  // end of a collection
        if (depth > 0 && --depth == 0)
          for (const Bits& b : bits) {
            HidInfo h;
            h.usagePage = topPage;
            h.usage = topUsage;
            h.reportId = uint8_t(b.id);
            h.inLen = b.in ? uint16_t((b.in + 7) / 8 + 1) : uint16_t(0);
            h.outLen = b.out ? uint16_t((b.out + 7) / 8 + 1) : uint16_t(0);
            out.push_back(h);
          }
        usage = 0, haveUsage = false;
        break;
      case 0x80: of(g.id).in += g.size * g.count; usage = 0, haveUsage = false; break;
      case 0x90: of(g.id).out += g.size * g.count; usage = 0, haveUsage = false; break;
      case 0xB0: usage = 0, haveUsage = false; break;
    }
  }
  return out;
}
#endif
