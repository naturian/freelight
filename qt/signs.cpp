// SPDX-License-Identifier: MIT
#include "signs.h"

#include <QtGui/QFont>
#include <QtGui/QFontMetricsF>
#include <QtGui/QPainter>
#include <QtGui/QTextOption>

namespace {
QFont FontOf(double px) {
  QFont f;
  f.setPixelSize(std::max(1, int(px + 0.5)));
  f.setWeight(QFont::DemiBold);
  return f;
}

QImage Clear(QSize s) {
  QImage i(s, QImage::Format_ARGB32_Premultiplied);
  i.fill(0);
  return i;
}

void Plate(QPainter& p, QSizeF s, double r, uint32_t rgba) {
  p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
  p.setPen(Qt::NoPen);
  p.setBrush(QColor::fromRgba(rgba));
  p.drawRoundedRect(QRectF(QPointF(), s), r, r);
}
}  // namespace

QImage signs::Toast(const std::wstring& text, QSize screen, double unit) {
  const QFont font = FontOf(kToastText * unit);
  const QString t = QString::fromStdWString(text);
  const double maxW = std::max(40 * unit, std::min(kToastWidest * unit, screen.width() - (2 * kToastPadX + 40) * unit));
  const double maxH = std::max(20 * unit, screen.height() - (kToastAbove + 2 * kToastPadY + 40) * unit);
  const QRectF box = QFontMetricsF(font).boundingRect(QRectF(0, 0, maxW, maxH), Qt::AlignHCenter | Qt::TextWordWrap, t);
  const double tw = std::ceil(box.width()) + 1, th = std::min(std::ceil(box.height()), maxH);
  QImage i = Clear(QSize(int(std::ceil(tw + 2 * kToastPadX * unit)), int(std::ceil(th + 2 * kToastPadY * unit))));
  QPainter p(&i);
  Plate(p, i.size(), std::min(i.height() / 2., kToastCorner * unit), kToastBack);
  p.setFont(font);
  p.setPen(QColor::fromRgba(kToastFore));
  p.drawText(QRectF((i.width() - tw) / 2, (i.height() - th) / 2, tw, th), Qt::AlignHCenter | Qt::TextWordWrap, t);
  return i;
}

QRect signs::ToastPlace(QSize toast, QSize screen, double unit) {
  return {QPoint((screen.width() - toast.width()) / 2, std::max(0, screen.height() - toast.height() - int(kToastAbove * unit))), toast};
}

// Digits of the same width, so that the text stands still while the seconds go by. Long texts ("+1:02:15") get a smaller
// font instead of being cut off.
QImage signs::Clock(QSize size, const std::wstring& text, ClockLook look) {
  QImage i = Clear(size);
  QPainter p(&i);
  const ClockColours c = ColoursOf(look);
  Plate(p, size, size.height() * kClockCorner, c.back);
  const QString t = QString::fromStdWString(text);
  for (double px = size.height() * kClockText;; px *= 0.9) {
    const QFont font = FontOf(px);
    const QFontMetricsF m(font);
    double digit = 0, all = 0;
    for (char d = '0'; d <= '9'; ++d) digit = std::max(digit, m.horizontalAdvance(QChar(d)));
    const auto width = [&](QChar ch) { return ch.isDigit() ? digit : m.horizontalAdvance(ch); };
    for (const QChar ch : t) all += width(ch);
    if (all > size.width() * 0.9 && px > 8) continue;
    p.setFont(font);
    p.setPen(QColor::fromRgba(c.fore));
    double x = (size.width() - all) / 2;
    const double y = (size.height() + m.capHeight()) / 2;  // by the height of the digits
    for (const QChar ch : t) {
      p.drawText(QPointF(x + (width(ch) - m.horizontalAdvance(ch)) / 2, y), QString(ch));
      x += width(ch);
    }
    return i;
  }
}

QRect signs::KeepInside(QRect r, const QRect& a) {
  r.moveLeft(std::max(a.x(), std::min(r.x(), a.x() + a.width() - r.width())));
  r.moveTop(std::max(a.y(), std::min(r.y(), a.y() + a.height() - r.height())));
  return r;
}

QRect signs::ClockPlace(const QRect& a, const ClockView& v, double unit) {
  const int h = int(std::lround(std::max(kClockLeast * unit, a.height() / kClockPart))) * (v.big ? 2 : 1), w = int(std::lround(h * kClockW / kClockH));
  return KeepInside(QRect(int(std::lround(a.x() + a.width() / 2. - w / 2. + v.x * a.width() / 1000.)),
                          int(std::lround(a.y() + v.y * a.height() / 1000.)), w, h), a);
}

void signs::ClockNumbers(const QRect& a, const QRect& r, int* x, int* y) {
  *x = int(std::lround((r.x() + r.width() / 2. - a.x() - a.width() / 2.) * 1000 / std::max(1, a.width())));
  *y = int(std::lround((r.y() - a.y()) * 1000. / std::max(1, a.height())));
}
