// SPDX-License-Identifier: MIT
// Stands for a full-screen program below the overlay: a picture with a grid, and everything it gets is written down.
#include <QtWidgets>
#include <time.h>
static double Now() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
class Show : public QWidget {
 public:
  int slide = 1;
  bool quiet = false;
  Show() { setMouseTracking(true); setWindowTitle("Versuch Show"); setAttribute(Qt::WA_AcceptTouchEvents); }
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    QLinearGradient g(0, 0, width(), height());
    g.setColorAt(0, QColor(250, 250, 245)); g.setColorAt(1, slide % 2 ? QColor(150, 190, 240) : QColor(240, 190, 150));
    p.fillRect(rect(), g);
    p.setPen(QColor(90, 90, 90));
    for (int x = 0; x < width(); x += 100) p.drawLine(x, 0, x, height()), p.drawText(x + 3, 12, QString::number(x));
    for (int y = 0; y < height(); y += 100) p.drawLine(0, y, width(), y), p.drawText(3, y - 3, QString::number(y));
    p.setPen(Qt::black); p.setFont(QFont("DejaVu Sans", 60, QFont::Bold));
    p.drawText(rect(), Qt::AlignCenter, QString("Slide %1\nThe quick brown fox").arg(slide));
  }
  bool event(QEvent* e) override {
    const char* n = nullptr;
    QString more;
    switch (e->type()) {
      case QEvent::Enter: n = "enter"; break;
      case QEvent::Leave: n = "leave"; break;
      case QEvent::WindowActivate: n = "ACTIVE"; break;
      case QEvent::WindowDeactivate: n = "INACTIVE"; break;
      case QEvent::MouseButtonPress: n = "press"; ++slide; update(); break;
      case QEvent::MouseButtonRelease: n = "release"; break;
      case QEvent::Wheel: n = "wheel"; break;
      case QEvent::MouseMove: if (!quiet) n = "motion"; break;
      case QEvent::KeyPress: n = "key"; more = QString::number(static_cast<QKeyEvent*>(e)->key(), 16); ++slide; update(); break;
      default: break;
    }
    if (auto* m = dynamic_cast<QMouseEvent*>(e)) more = QString("%1 %2").arg(m->position().x()).arg(m->position().y());
    if (n) printf("%.1f show %s %s\n", Now(), n, qPrintable(more)), fflush(stdout);
    return QWidget::event(e);
  }
};
int main(int argc, char** argv) {
  QApplication a(argc, argv);
  Show s;
  s.quiet = a.arguments().contains("quiet");
  s.showFullScreen();
  return a.exec();
}
