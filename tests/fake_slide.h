// SPDX-License-Identifier: MIT
// Linux tests: a slide that looks the same nowhere twice, and a presenter view that shows it smaller, as Impress does.
#pragma once
#include <QtGui/QPainter>

inline void PaintSlide(QPainter& p, const QRect& in) {
  const auto box = [&](int x, int y, int w, int h, QColor c) {  // in thousandths
    p.fillRect(QRect(QPoint(in.x() + in.width() * x / 1000, in.y() + in.height() * y / 1000),
                     QPoint(in.x() + in.width() * (x + w) / 1000 - 1, in.y() + in.height() * (y + h) / 1000 - 1)), c);
  };
  box(0, 0, 1000, 1000, QColor(240, 240, 240));
  box(60, 80, 600, 100, QColor(30, 30, 90));
  for (int i = 0; i < 5; ++i) box(80, 280 + 120 * i, 250 + (i * 97) % 200, 40, QColor(70, 70, 70));
  box(620, 300, 300, 500, QColor(60, 150, 90));
  box(700, 420, 120, 200, QColor(230, 180, 40));
}

// The slide is at a twentieth and a twelfth of the window, half as large.
inline void PaintPresenter(QPainter& p, const QRect& in) {
  p.fillRect(in, QColor(26, 26, 26));
  p.fillRect(in.x() + in.width() * 3 / 5, in.y() + in.height() / 12, in.width() / 4, in.height() / 4, QColor(90, 90, 90));
  PaintSlide(p, QRect(in.x() + in.width() / 20, in.y() + in.height() / 12, in.width() / 2, in.height() / 2));
}
