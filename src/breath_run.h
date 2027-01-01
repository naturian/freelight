// SPDX-License-Identifier: MIT
// What the window of the breathing exercise shows, and for how long. The same on every system; the
// windows themselves are src/breathwin.*, mac/breath_mac.* and qt/breath_qt.*.
#pragma once
#include <algorithm>
#include <string>

#include "common.h"
#include "talk.h"

namespace breath {

// Sizes in units of the window, from its upper left corner.
constexpr int kW = 460, kH = 540, kClose = 48;  // kClose: the corner with the cross
constexpr double kMidX = kW / 2., kMidY = 290, kTitleY = 52, kLineY = 86, kDotsY = 480, kHintY = 500;
constexpr double kDotR = 5, kDotGap = 22, kOuter = 150;
constexpr double kTitle = 24, kSmall = 14, kWord = 20, kCount = 44;  // heights of the letters
constexpr uint32_t kBack = 0x18181C, kWhite = 0xFFFFFF, kSoft = 0xB0B4BE, kDark = 0x102030, kRing = 0xCDE4FF,
                   kMiddle = 0x96C6FF, kFill = 0x409CFF, kRest = 0x545862;

struct Look {
  double middle = 0, fill = 0;  // radii; the outer one is kOuter
  std::wstring word;            // in the circle
  bool count = false;           // ... which is the number of seconds to go
  int lit = 0;                  // dots, 0 = show the hint instead
};

// ms: into the exercise; from Breath::kAll on it is done. still: without animations.
inline Look At(double ms, bool still) {
  const Breath b = Breath::At(ms);
  const auto radius = [](double full) { return kOuter * (0.5 + 0.45 * full); };
  Look p;
  p.middle = radius(Breath::kFirst);
  p.fill = radius(still ? (b.Filling() ? 1 : 0) : b.size);
  p.count = b.phase == Breath::Ready;
  if (!p.count) p.lit = b.phase == Breath::Done ? Breath::kRounds : b.round + 1;
  switch (b.phase) {
    case Breath::Ready: p.word = std::to_wstring(std::max(1, int((Breath::kLead - ms + 999) / 1000))); break;
    case Breath::In: p.word = Tr(L"Breathe in", L"Einatmen"); break;
    case Breath::More: p.word = Tr(L"A little more", L"Noch etwas"); break;
    case Breath::Out: p.word = Tr(L"Breathe out", L"Ausatmen"); break;
    case Breath::Done: p.word = Tr(L"Well done", L"Geschafft"); break;
  }
  return p;
}
inline double DotX(int i) { return kMidX + (i - (Breath::kRounds - 1) / 2.) * kDotGap; }
inline const wchar_t* Title() { return Tr(L"Take a breath", L"Durchatmen"); }
inline const wchar_t* Line() {
  return Tr(L"Breathe in, a little more on top, then out slowly.", L"Einatmen, noch etwas mehr, dann lang ausatmen.");
}
inline const wchar_t* Hint() { return Tr(L"Hold the remote in your hand.", L"Nimm den Spotlight in die Hand."); }
inline bool OnCross(double x, double y) { return x >= kW - kClose && y < kClose; }

// Follows the exercise while the window is open.
class Run {
 public:
  void Begin() { *this = Run(); }
  // now: into the exercise, < 0 = not running. False: the window closes.
  bool Tick(double now, double clock) {
    if (now >= 0) {
      over_ = -1;  // perhaps started again
      ms_ = now;
      return true;
    }
    if (over_ >= 0) return clock - over_ <= 4000;
    if (ms_ < Breath::kAll - 300) return false;  // stopped before the end
    over_ = clock;
    ms_ = Breath::kAll;
    return true;
  }
  double Ms() const { return ms_; }
  bool Over() const { return over_ >= 0; }

 private:
  double ms_ = 0, over_ = -1;  // over_: since when it has been done
};

// Tells when an exercise has begun, from looks at the time into it.
class Start {
 public:
  bool operator()(double ms) {
    const bool begins = ms >= 0 && (seen_ < 0 || ms < seen_);
    seen_ = ms;
    return begins;
  }

 private:
  double seen_ = -1;
};

}  // namespace breath
