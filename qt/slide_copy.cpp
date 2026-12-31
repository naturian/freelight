// SPDX-License-Identifier: MIT
#include "slide_copy.h"

#include "../src/common.h"

namespace {
constexpr int kLook = 200;  // ms: the list of windows needs no more
constexpr int kPatience = 10000;

slide::Gray Brightness(const QImage& picture) {
  const QImage i = picture.convertToFormat(QImage::Format_Grayscale8);
  slide::Gray g(i.width(), i.height());
  for (int y = 0; y < g.h; ++y) std::copy_n(i.constScanLine(y), g.w, &g.At(0, y));
  return g;
}
}  // namespace

SlideCopy::SlideCopy(std::function<void()> again) : again_(std::move(again)) {
  search_.setMaxThreadCount(1);
  later_.setSingleShot(true);
  QObject::connect(&later_, &QTimer::timeout, &here_, [this] { again_(); });
}

bool SlideCopy::Look(const std::vector<WindowInfo>& windows, const std::vector<DisplayBox>& places, int on, Order* order) {
  const double now = NowMs();
  if (places.size() < 2) return false;
  if (now - lookedAt_ < kLook) {
    if (!later_.isActive()) later_.start(kLook);
    return false;
  }
  lookedAt_ = now;
  const ShowState show = FindShow(windows, places);
  // The presenter view may be full-screen as well: what the audience sees is what the rules say, wherever the pointer is.
  if (!show.open || (on >= 0 && on != show.screen && watch_.Show() < 0)) return watch_.Reset(), false;
  const std::vector<WindowBox> boxes = Boxes(windows, places);
  watch_.Update(boxes, places, show.screen);
  if (waits_ >= 0 && now - asked_ > kPatience) watch_.Failed(std::exchange(waits_, -1), now);  // the pictures got lost
  if (!watch_.Wants(now)) return false;
  order->number = waits_ = watch_.Began();
  order->window = PresenterWindow(boxes, places, show.screen);
  const SlideRect& w = watch_.Window();
  order->at = QRectF(w.x, w.y, w.w, w.h).toRect();
  order->show = show.screen;
  asked_ = now;
  return true;
}

void SlideCopy::Took(int number, const QImage& window, const QImage& show) {
  const auto end = [this, number](const SlideFound& f) {
    const bool first = f.ok && !watch_.Found().ok;
    watch_.Came(number, f, NowMs());
    if (number == waits_) waits_ = -1;
    if (first && watch_.Found().ok) Log("presenter view: the slide was found after %.0f ms", NowMs() - asked_);
    if (first) again_();
    else if (!f.ok) later_.start(1600);
  };
  if (window.isNull() || show.isNull()) return end({});
  search_.start([this, end, window, show, before = watch_.Found()] {
    const SlideFound f = LookForSlide(Brightness(window), Brightness(show), before);
    QMetaObject::invokeMethod(&here_, [end, f] { end(f); }, Qt::QueuedConnection);
  });
}

Canvas::Copy SlideCopy::Copy(const std::vector<Canvas::Place>& places) const {
  Canvas::Copy c;
  SlideRect slide, show;
  if (!watch_.Where(&slide, &show) || size_t(watch_.Show()) >= places.size() || size_t(watch_.Screen()) >= places.size()) return c;
  const auto pixels = [](const SlideRect& r, const Canvas::Place& p) {
    const double sx = p.size.width() / std::max(p.w, 1.), sy = p.size.height() / std::max(p.h, 1.);
    const QPoint a(int(std::lround((r.x - p.x) * sx)), int(std::lround((r.y - p.y) * sy)));
    const QPoint b(int(std::lround((r.x + r.w - p.x) * sx)), int(std::lround((r.y + r.h - p.y) * sy)));
    return QRect(a, QSize(b.x() - a.x(), b.y() - a.y()));
  };
  c.from = watch_.Show(), c.to = watch_.Screen();
  c.part = pixels(show, places[size_t(c.from)]), c.at = pixels(slide, places[size_t(c.to)]);
  return c;
}

void SlideCopy::Forget() {
  watch_.Reset();
  later_.stop();
}

bool SlideCopy::IntoShow(double* x, double* y) const {
  SlideRect slide, show;
  if (!watch_.Where(&slide, &show) || !slide.Has(*x, *y)) return false;
  *x = show.x + (*x - slide.x) / slide.w * show.w, *y = show.y + (*y - slide.y) / slide.h * show.h;
  return true;
}
