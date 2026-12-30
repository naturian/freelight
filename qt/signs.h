// SPDX-License-Identifier: MIT
// Linux: the short message and the presenter's clock as pictures, with the sizes and colours of the other systems. For X11 and KDE;
// the extension for GNOME draws them by itself from the same numbers. All sizes in pixels; unit: pixels per unit of
// the settings (1.5 at 150 %).
#pragma once
#include <QtCore/QRect>
#include <QtGui/QImage>

#include "../src/platform.h"

namespace signs {
// The message: white on near black, low on the screen, round ends if it is one line.
constexpr double kToastMs = 1100, kToastText = 16, kToastPadX = 22, kToastPadY = 11, kToastAbove = 110, kToastWidest = 640, kToastCorner = 22;
constexpr uint32_t kToastBack = 0xE618181C, kToastFore = 0xFFFFFFFF;  // 0xAARRGGBB, not premultiplied
// The clock: a good tenth of the screen's height, readable from a step away.
constexpr double kClockLeast = 72, kClockPart = 9, kClockW = 21, kClockH = 8, kClockText = 0.56, kClockCorner = 0.25;
struct ClockColours {
  uint32_t back, fore;
};
constexpr ClockColours ColoursOf(ClockLook l) {  // all readable from a step away
  return l == ClockLook::Flash  ? ClockColours{0xFAFFFFFF, 0xFFB01818}
         : l == ClockLook::Over ? ClockColours{0xF0B01818, 0xFFFFFFFF}
         : l == ClockLook::Soon ? ClockColours{0xF0FFBE3C, 0xFF181818}
                                : ClockColours{0xEB1C1C20, 0xFFFFFFFF};
}

QImage Toast(const std::wstring& text, QSize screen, double unit);
QRect ToastPlace(QSize toast, QSize screen, double unit);

QImage Clock(QSize size, const std::wstring& text, ClockLook look);
// Its place in the part of the screen it may be on, and back into the numbers of the settings after it was dragged.
QRect ClockPlace(const QRect& area, const ClockView& v, double unit);
void ClockNumbers(const QRect& area, const QRect& clock, int* x, int* y);
QRect KeepInside(QRect r, const QRect& area);
}  // namespace signs
