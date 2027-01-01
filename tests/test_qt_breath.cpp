// SPDX-License-Identifier: MIT
// Linux: the window of the breathing exercise, without a desktop.
//   test_qt_breath [folder]   also writes some pictures there
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtWidgets/QApplication>

#include "../qt/breath_qt.h"

static int g_failures = 0;
#define CHECK(...)                                            \
  do {                                                        \
    const bool ok = (__VA_ARGS__);                            \
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", #__VA_ARGS__); \
    if (!ok) ++g_failures;                                    \
  } while (0)

static QWidget* Page() {
  for (QWidget* w : QApplication::topLevelWidgets())
    if (w->isVisible()) return w;
  return nullptr;
}
static void Click(QWidget* w, QPoint at) {
  for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
    QMouseEvent e(type, at, w->mapToGlobal(at), Qt::LeftButton, type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(w, &e);
  }
}

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  g_german = 1;
  double at = 0;
  int stops = 0;
  bool may = true;
  BreathWindow w;
  w.time = [&] { return at; };
  w.mayShow = [&] { return may; };
  w.stop = [&] { ++stops, at = -1; };

  printf("the circle grows and shrinks\n");
  const auto blue = [&](double ms) {  // from the middle to the right, as far as the circle goes
    at = ms;
    w.Tick();
    const QImage i = Page()->grab().toImage();
    if (argc > 1) i.save(QString("%1/breath-%2.png").arg(argv[1]).arg(int(ms)));
    const double k = i.width() / double(breath::kW);
    int x = int((breath::kMidX + 60) * k);
    while (x < i.width() && i.pixelColor(x, int(breath::kMidY * k)).red() < 110) ++x;
    return int(x / k - breath::kMidX);
  };
  w.Open(false);
  CHECK(w.IsOpen() && Page());
  const int ready = blue(2000), in = blue(9500), full = blue(11850), out = blue(21500);
  printf("  %d %d %d %d\n", ready, in, full, out);
  CHECK(std::abs(ready - 75) <= 1 && std::abs(in - 112) <= 2 && std::abs(full - 142) <= 2 && std::abs(out - 75) <= 2);

  printf("it closes with the exercise\n");
  blue(Breath::kAll - 20);
  at = -1;
  w.Tick();
  CHECK(w.IsOpen());  // says that it is done
  blue(3000);         // started again
  at = -1;
  w.Tick();
  CHECK(!w.IsOpen() && !Page() && stops == 0);

  printf("by hand, and for a presentation\n");
  at = 6000;
  w.Open(false);
  w.Tick();
  Click(Page(), {breath::kW / 2, 400});
  CHECK(w.IsOpen());
  Click(Page(), {breath::kW - 20, 20});
  CHECK(!w.IsOpen() && stops == 1);
  at = 6000;
  w.Open(true);
  Page()->close();
  CHECK(!w.IsOpen() && stops == 2);
  at = 6000;
  w.Open(true);
  may = false;
  for (int i = 0; i < 15; ++i) w.Tick();
  CHECK(!w.IsOpen() && stops == 2);

  printf("%s\n", g_failures ? "FAILED" : "PASSED");
  return g_failures ? 1 : 0;
}
