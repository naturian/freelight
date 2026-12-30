// SPDX-License-Identifier: MIT
// X11Desktop, the part that needs no X server, so that tests/test_qt_x11.cpp can check it: how often our windows may go back to
// the top, where the panels leave room for the clock, and what the desktop has set. Plain C++.
#pragma once
#include <QtCore/QRect>

#include <deque>
#include <string>
#include <vector>

namespace x11 {
// Something has come to lie above us, so we raise our windows. Whoever does the same in return must not keep the desktop busy with
// us: after a few times in a row there is a break.
class RaiseBudget {
 public:
  bool Take(double now);         // may we now?
  double Wait(double now) const;  // ms until it is worth asking again
 private:
  static constexpr int kTimes = 8;
  static constexpr double kWithin = 2000, kBreak = 5000;  // ms
  std::deque<double> last_;
  double pause_ = -1e9;
};

// What a panel keeps for itself at an edge of the whole desktop (_NET_WM_STRUT_PARTIAL): so many pixels, from here to there along the edge.
struct Strut {
  enum Edge { Left = 0, Right, Top, Bottom } edge = Top;
  int size = 0, from = 0, to = 0;
};
std::vector<Strut> StrutsOf(const std::vector<uint32_t>& numbers, QSize desktop);  // of either property: 12 numbers or 4
// The part of a place that no panel covers. areas: what the window manager says itself for each screen; may be empty.
QRect FreePart(const QRect& place, QSize desktop, const std::vector<Strut>& struts, const std::vector<QRect>& areas);

// Pixels per unit of the settings, from the Xft.dpi of the X resources: 1.5 at 150 %. The same for all screens, X11 knows no more.
double UnitOf(const std::string& resources);

// A number from the settings that the desktops hand to all programs (XSETTINGS), as they are on the wire. False: not in there.
bool XSetting(const std::string& bytes, const std::string& name, int* value);

// By the class of its window: a screen locker?
bool LooksLikeLocker(const std::string& app);
}  // namespace x11
