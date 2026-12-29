// SPDX-License-Identifier: MIT
#ifndef _WIN32
#include "report.h"

namespace {
constexpr uint32_t kMouse = 0x00010002, kPointer = 0x00010001, kKeyboard = 0x00010006, kKeypad = 0x00010007;
constexpr uint32_t kX = 0x00010030, kY = 0x00010031, kWheel = 0x00010038, kPan = 0x000C0238;
constexpr uint32_t kButtons = 0x0009, kKeys = 0x0007;  // pages
}  // namespace

Source SourceOf(uint16_t vid, uint16_t pid) {
  if (pid == 0xB506) return Source::Spotlight2;
  if (pid == 0xB503) return Source::Spotlight1;
  if (vid == 0x046D && pid == 0xC548) return Source::SharedReceiver;
  if (vid == 0x046D && pid == 0xC53E) return Source::Spotlight1;
  return Source::Other;
}

uint16_t UsageToVk(uint16_t usage) {
  switch (usage) {
    case 0x29: return VK_ESCAPE;
    case 0x3E: return VK_F5;
    case 0x4A: return VK_HOME;
    case 0x4B: return VK_PRIOR;
    case 0x4D: return VK_END;
    case 0x4E: return VK_NEXT;
    case 0x4F: return VK_RIGHT;
    case 0x50: return VK_LEFT;
  }
  return 0;
}

ReportDecoder::ReportDecoder(const uint8_t* d, size_t n) {
  struct Global {
    uint32_t page = 0, size = 0, count = 0;
    int32_t min = 0, max = 0;
    uint8_t id = 0;
  } g;
  std::vector<Global> stack;
  std::vector<uint32_t> usages;
  uint32_t first = 0, last = 0;  // a range of usages
  bool range = false;
  std::map<uint8_t, uint32_t> at;  // the next free bit of each report
  int depth = 0;
  uint32_t top = 0;  // what the outermost collection is
  auto forget = [&] {
    usages.clear();
    first = last = 0;
    range = false;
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
    const int32_t sv = len == 1 ? int8_t(v) : len == 2 ? int16_t(v) : int32_t(v);
    const uint32_t usage = len == 4 ? v : (g.page << 16) | v;
    i += len;
    switch (head & 0xFC) {
      case 0x04: g.page = v; break;
      case 0x14: g.min = sv; break;
      case 0x24: g.max = g.min >= 0 ? int32_t(v) : sv; break;  // some write 255 in a single byte
      case 0x74: g.size = v; break;
      case 0x94: g.count = v; break;
      case 0x84:
        g.id = uint8_t(v);
        numbered_ = true;
        break;
      case 0xA4: stack.push_back(g); break;
      case 0xB4:
        if (!stack.empty()) g = stack.back(), stack.pop_back();
        break;
      case 0x08: usages.push_back(usage); break;
      case 0x18: first = usage, range = true; break;
      case 0x28: last = usage, range = true; break;
      case 0xA0:  // collection
        if (depth++ == 0) top = usages.empty() ? first : usages[0];
        forget();
        break;
      case 0xC0:
        if (depth > 0) --depth;
        forget();
        break;
      case 0x80: {  // input
        if (g.size > 4096 || g.count > 4096) return;  // no device means that
        uint32_t& bit = at[g.id];
        const bool constant = v & 1, variable = v & 2;
        const bool mouse = top == kMouse || top == kPointer, keyboard = top == kKeyboard || top == kKeypad;
        for (uint32_t k = 0; k < g.count && !constant && g.size && g.size <= 32; ++k) {
          Field f;
          f.id = g.id;
          f.bit = bit + k * g.size;
          f.size = g.size;
          f.min = g.min;
          f.max = g.max;
          if (variable) {
            f.usage = range ? std::min(first + k, last) : usages.empty() ? 0 : usages[std::min<size_t>(k, usages.size() - 1)];
          } else {
            f.array = true;
            if (!range) continue;  // a list of single keys: none of the remotes has that
            f.usage = first;
            f.usageMax = last;
          }
          const uint32_t page = f.usage >> 16;
          if (mouse && variable && (f.usage == kX || f.usage == kY || f.usage == kWheel || f.usage == kPan || page == kButtons)) {
            fields_.push_back(f);
            mouse_ |= f.usage == kX;
          } else if (keyboard && page == kKeys) {
            fields_.push_back(f);
            keys_ = true;
          }
        }
        bit += g.size * g.count;
        forget();
        break;
      }
      case 0x90:
      case 0xB0: forget(); break;  // output, feature
    }
  }
}

bool ReportDecoder::Read(const Field& f, const uint8_t* data, size_t n, int32_t* out) {
  if (size_t(f.bit) + f.size > n * 8) return false;  // a short report does not have it
  uint64_t v = 0;
  for (uint32_t k = 0; k < f.size; ++k) {
    const uint32_t b = f.bit + k;
    v |= uint64_t(data[b / 8] >> (b % 8) & 1) << k;
  }
  if (f.min < 0 && f.size < 32 && (v >> (f.size - 1) & 1)) v |= ~uint64_t(0) << f.size;
  *out = int32_t(uint32_t(v));
  return true;
}

ReportDecoder::Result ReportDecoder::Decode(const uint8_t* report, size_t n) {
  Result r;
  if (n == 0) return r;
  const uint8_t id = numbered_ ? report[0] : 0;
  if (numbered_) ++report, --n;
  std::set<uint16_t> down;
  bool keys = false, unclear = false, wheel = false;
  uint32_t buttons = 0;
  for (const Field& f : fields_) {
    int32_t v = 0;
    if (f.id != id || !Read(f, report, n, &v)) continue;
    const uint32_t page = f.usage >> 16;
    if (page == kKeys) {
      keys = true;
      uint32_t usage = f.usage;
      if (f.array) {
        if (v < f.min || v > f.max || f.usage + uint32_t(v - f.min) > f.usageMax) continue;
        usage += uint32_t(v - f.min);
      } else if (!v) {
        continue;
      }
      usage &= 0xFFFF;
      if (usage >= 1 && usage <= 3) unclear = true;  // too many keys at once
      if (usage > 3) down.insert(uint16_t(usage));
    } else if (page == kButtons) {
      const uint32_t b = (f.usage & 0xFFFF) - 1;
      if (v && b < 32) buttons |= 1u << b;
    } else if (f.usage == kX) {
      r.mouse = true;
      r.pointer.dx = v;
    } else if (f.usage == kY) {
      r.pointer.dy = v;
    } else if (v) {  // a wheel
      wheel = true;
      if (f.usage == kWheel) r.pointer.wheel = true;
    }
  }
  if (keys && !unclear) {
    std::set<uint16_t>& old = down_[id];
    for (uint16_t u : old)
      if (!down.count(u)) r.keys.push_back({u, false});
    for (uint16_t u : down)
      if (!old.count(u)) r.keys.push_back({u, true});
    old.swap(down);
  }
  if (r.mouse) {
    uint32_t& old = buttons_[id];
    r.pointer.leftDown = buttons & ~old & 1;
    r.pointer.leftUp = old & ~buttons & 1;
    // As Windows tells it: a button that simply stays down is not mentioned.
    r.pointer.noButtonFlags = buttons == old && !wheel;
    old = buttons;
  }
  return r;
}
#endif
