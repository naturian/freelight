// SPDX-License-Identifier: MIT
// The window below: fills a screen, says which clicks and keys reach it, and shows a counter that moves.
#include <QtWidgets>
#include <cstdio>
class Ziel : public QWidget {
 public:
  int n = 0, clicks = 0, keys = 0;
  bool still;
  explicit Ziel(bool s) : still(s) {
    setWindowTitle("Ziel");
    if (!still) {
      auto* t = new QTimer(this);
      connect(t, &QTimer::timeout, this, [this] { ++n; update(); });
      t->start(33);
    }
  }
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.fillRect(rect(), QColor(245, 245, 235));
    for (int y = 0; y < height(); y += 60)
      for (int x = (y / 60 % 2) * 60; x < width(); x += 120) p.fillRect(x, y, 60, 60, QColor(120, 170, 220));
    p.setFont(QFont("DejaVu Sans", 40, QFont::Bold));
    p.fillRect(100, 100, 900, 80, Qt::white);
    p.drawText(110, 160, QString("frame %1 click %2 key %3").arg(n).arg(clicks).arg(keys));
    p.setFont(QFont("DejaVu Sans", 14));
    for (int y = 220; y < height(); y += 24) p.drawText(20, y, QString("line %1 the quick brown fox jumps over the lazy dog, small text to magnify 0123456789").arg(y));
  }
  void mousePressEvent(QMouseEvent* e) override {
    ++clicks;
    printf("ZIEL click %d at %d,%d\n", int(e->button()), int(e->globalPosition().x()), int(e->globalPosition().y()));
    fflush(stdout);
    update();
  }
  void wheelEvent(QWheelEvent*) override { puts("ZIEL wheel"); fflush(stdout); }
  void keyPressEvent(QKeyEvent* e) override {
    ++keys;
    printf("ZIEL key %d\n", e->key() == Qt::Key_Escape ? -1 : keys);
    fflush(stdout);
    update();
  }
  void changeEvent(QEvent* e) override {
    if (e->type() == QEvent::ActivationChange) { printf("ZIEL active=%d\n", isActiveWindow()); fflush(stdout); }
  }
};
int main(int c, char** v) {
  QApplication a(c, v);
  Ziel z(a.arguments().contains("--still"));
  z.showFullScreen();
  return a.exec();
}
