// SPDX-License-Identifier: MIT
#include "breath_qt.h"

#include <QtGui/QCloseEvent>
#include <QtGui/QCursor>
#include <QtGui/QGuiApplication>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QScreen>
#include <QtGui/QWindow>

void DrawBreath(QPainter& p, double ms, bool still) {
  using namespace breath;
  const Look at = At(ms, still);
  p.setRenderHint(QPainter::Antialiasing);
  const auto text = [&](const std::wstring& t, double size, bool bold, double y, uint32_t c) {
    QFont f = QGuiApplication::font();
    f.setPixelSize(int(size));
    f.setWeight(bold ? QFont::DemiBold : QFont::Normal);
    p.setFont(f);
    p.setPen(QColor::fromRgb(QRgb(c)));
    p.drawText(QRectF(20, y - 30, kW - 40, 60), Qt::AlignCenter, QString::fromStdWString(t));
  };
  const auto disc = [&](double x, double y, double r, uint32_t c) {
    p.setPen(Qt::NoPen);
    p.setBrush(QColor::fromRgb(QRgb(c)));
    p.drawEllipse(QPointF(x, y), r, r);
  };
  p.setPen(Qt::NoPen);
  p.setBrush(QColor::fromRgb(QRgb(kBack)));
  p.drawRoundedRect(QRectF(0, 0, kW, kH), 10, 10);
  text(Title(), kTitle, true, kTitleY, kWhite);
  text(Line(), kSmall, false, kLineY, kSoft);
  disc(kMidX, kMidY, kOuter, kRing);
  disc(kMidX, kMidY, at.middle, kMiddle);
  disc(kMidX, kMidY, at.fill, kFill);
  text(at.word, at.count ? kCount : kWord, true, kMidY, kDark);
  if (!at.lit) text(Hint(), kSmall, false, kHintY, kSoft);
  for (int i = 0; at.lit && i < Breath::kRounds; ++i) disc(DotX(i), kDotsY, kDotR, i < at.lit ? kFill : kRest);
  p.setPen(QPen(QColor::fromRgb(QRgb(kSoft)), 1.6));
  const double x = kW - kClose / 2., y = kClose / 2.;
  p.drawLine(QPointF(x - 6, y - 6), QPointF(x + 6, y + 6));
  p.drawLine(QPointF(x - 6, y + 6), QPointF(x + 6, y - 6));
}

class BreathPage : public QWidget {
 public:
  explicit BreathPage(BreathWindow* of)
      : QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus), of_(of) {
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TranslucentBackground);  // for the round corners
    setAttribute(Qt::WA_QuitOnClose, false);
    setWindowTitle(QString::fromStdWString(breath::Title()));
    setAccessibleName(windowTitle());
  }

 private:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.scale(width() / double(breath::kW), height() / double(breath::kH));
    DrawBreath(p, of_->run_.Ms(), of_->still_);
  }
  bool Cross(const QMouseEvent* e) const {
    return breath::OnCross(e->position().x() * breath::kW / width(), e->position().y() * breath::kH / height());
  }
  void mousePressEvent(QMouseEvent* e) override {
    onCross_ = Cross(e);
    if (!onCross_ && e->button() == Qt::LeftButton && windowHandle()) windowHandle()->startSystemMove();
  }
  void mouseReleaseEvent(QMouseEvent* e) override {
    if (onCross_ && Cross(e)) of_->ByHand();
  }
  void closeEvent(QCloseEvent* e) override {  // by the desktop
    e->ignore();
    of_->ByHand();
  }
  BreathWindow* of_;
  bool onCross_ = false;
};

void BreathWindow::Open(bool still) {
  if (view_) return;
  still_ = still;
  ticks_ = 0;
  run_.Begin();
  view_ = new BreathPage(this);
  const QScreen* s = QGuiApplication::screenAt(QCursor::pos());
  if (!s) s = QGuiApplication::primaryScreen();
  if (s) {
    const QRect a = s->availableGeometry();
    const int h = std::min(breath::kH, a.height()), w = h * breath::kW / breath::kH;
    view_->setFixedSize(w, h);
    view_->move(a.x() + (a.width() - w) / 2, a.y() + (a.height() - h) / 2);  // Wayland places it itself
  }
  auto* t = new QTimer(view_);
  QObject::connect(t, &QTimer::timeout, view_, [this] { Tick(); });
  t->start(33);
  view_->show();
}

void BreathWindow::Tick() {
  if (!view_) return;
  if (++ticks_ % 15 == 0 && mayShow && !mayShow()) return Close();
  if (!run_.Tick(time ? time() : -1, NowMs())) return Close();
  view_->update();
}

void BreathWindow::ByHand() {
  if (!run_.Over() && stop) stop();
  Close();
}

void BreathWindow::Close() {
  if (!view_) return;
  view_->hide();
  view_->deleteLater();  // it may be its own event that closes it
  view_ = nullptr;
}
