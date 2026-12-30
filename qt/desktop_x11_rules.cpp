// SPDX-License-Identifier: MIT
#include "desktop_x11_rules.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace x11 {
bool RaiseBudget::Take(double now) {
  if (now < pause_) return false;
  while (!last_.empty() && now - last_.front() > kWithin) last_.pop_front();
  if (int(last_.size()) >= kTimes) {
    pause_ = now + kBreak;
    last_.clear();
    return false;
  }
  last_.push_back(now);
  return true;
}
double RaiseBudget::Wait(double now) const { return std::max(0., pause_ - now); }

std::vector<Strut> StrutsOf(const std::vector<uint32_t>& n, QSize desktop) {
  std::vector<Strut> out;
  if (n.size() < 4) return out;
  for (int i = 0; i < 4; ++i) {
    if (!n[size_t(i)]) continue;
    Strut s;
    s.edge = Strut::Edge(i);
    s.size = int(std::min(n[size_t(i)], 32767u));
    s.to = (i < 2 ? desktop.height() : desktop.width()) - 1;
    if (n.size() >= 12) s.from = int(std::min(n[size_t(4 + 2 * i)], 32767u)), s.to = int(std::min(n[size_t(5 + 2 * i)], 32767u));
    out.push_back(s);
  }
  return out;
}

QRect FreePart(const QRect& place, QSize desktop, const std::vector<Strut>& struts, const std::vector<QRect>& areas) {
  // The window manager knows best. Its areas are in no order that we know, but each belongs to one screen.
  QRect best;
  for (const QRect& a : areas) {
    const QRect r = a & place;
    if (r.width() * r.height() > best.width() * best.height()) best = r;
  }
  if (best.width() * 2 > place.width() && best.height() * 2 > place.height()) return best;

  QRect r = place;
  for (const Strut& s : struts) {
    const int w = desktop.width(), h = desktop.height(), along = s.to - s.from + 1;
    const QRect panel = s.edge == Strut::Left    ? QRect(0, s.from, s.size, along)
                        : s.edge == Strut::Right ? QRect(w - s.size, s.from, s.size, along)
                        : s.edge == Strut::Top   ? QRect(s.from, 0, along, s.size)
                                                 : QRect(s.from, h - s.size, along, s.size);
    const QRect on = panel & place;
    // One that seems to cover half of the screen belongs to the inner edge of another one, and its strut only passes here.
    const bool upright = s.edge == Strut::Left || s.edge == Strut::Right;
    if (on.isEmpty() || (upright ? on.width() * 2 > place.width() : on.height() * 2 > place.height())) continue;
    if (s.edge == Strut::Left) r.setLeft(std::max(r.left(), on.right() + 1));
    if (s.edge == Strut::Right) r.setRight(std::min(r.right(), on.left() - 1));
    if (s.edge == Strut::Top) r.setTop(std::max(r.top(), on.bottom() + 1));
    if (s.edge == Strut::Bottom) r.setBottom(std::min(r.bottom(), on.top() - 1));
  }
  return r.width() > 0 && r.height() > 0 ? r : place;
}

double UnitOf(const std::string& resources) {
  const char name[] = "Xft.dpi:";
  size_t at = resources.compare(0, sizeof name - 1, name) == 0 ? 0 : resources.find(std::string("\n") + name);
  if (at == std::string::npos) return 1;
  at = resources.find(':', at) + 1;
  char* end = nullptr;
  const double dpi = strtod(resources.c_str() + at, &end);
  return dpi > 96 && dpi < 1000 ? std::min(dpi / 96, 4.) : 1;
}

// Byte order, three unused bytes, serial, number of settings; each: type, unused, length of the name, the name filled up to four bytes, serial, value.
bool XSetting(const std::string& b, const std::string& name, int* value) {
  if (b.size() < 12) return false;
  const bool big = b[0] == 1;
  const auto byte = [&b](size_t i) { return uint32_t(uint8_t(b[i])); };
  const auto two = [&](size_t i) { return big ? byte(i) << 8 | byte(i + 1) : byte(i + 1) << 8 | byte(i); };
  const auto four = [&](size_t i) { return big ? two(i) << 16 | two(i + 2) : two(i + 2) << 16 | two(i); };
  const auto padded = [](size_t n) { return (n + 3) & ~size_t(3); };
  size_t at = 12;
  for (uint32_t left = four(8); left > 0; --left) {
    if (at + 4 > b.size()) return false;
    const uint32_t type = byte(at);
    const size_t length = two(at + 2), text = at + 4;
    at = text + padded(length) + 4;  // behind the serial
    if (type > 2 || at + 4 > b.size()) return false;
    if (type == 0) {
      if (b.compare(text, length, name) == 0) return *value = int(four(at)), true;
      at += 4;
    } else if (type == 1) {
      const size_t n = four(at);
      if (n > b.size()) return false;
      at += 4 + padded(n);
    } else {
      at += 8;
    }
  }
  return false;
}

bool LooksLikeLocker(const std::string& app) {
  std::string a = app;
  for (char& c : a)
    if (c >= 'A' && c <= 'Z') c = char(c + 32);
  for (const char* part : {"screensaver", "saver", "locker", "i3lock", "slock", "securelock", "xlock", "xtrlock", "light-lock", "greeter", "screenlock"})
    if (a.find(part) != std::string::npos) return true;
  return false;
}
}  // namespace x11
