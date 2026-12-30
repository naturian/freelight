// SPDX-License-Identifier: MIT
#include "settings_views_qt.h"

#include <QtGui/QFontInfo>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtWidgets/QAbstractItemView>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QStyleOptionSlider>

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

#include "../src/talk.h"
#include "settings_chord_qt.h"

QColor Rgb(uint32_t rgb, double alpha) {
  QColor c = QColor::fromRgb(QRgb(rgb));
  c.setAlphaF(float(alpha));
  return c;
}

namespace {
QColor Mix(const QColor& a, const QColor& b, double part) {
  return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * part), float(a.greenF() + (b.greenF() - a.greenF()) * part),
                          float(a.blueF() + (b.blueF() - a.blueF()) * part));
}
QColor With(QColor c, double alpha) {
  c.setAlphaF(float(alpha));
  return c;
}
double Light(const QColor& c) { return 0.299 * c.redF() + 0.587 * c.greenF() + 0.114 * c.blueF(); }
// White or black, whichever can be read on this colour.
QColor On(const QColor& back) { return Light(back) > 0.6 ? QColor(Qt::black) : QColor(Qt::white); }

QPainterPath Lines(std::initializer_list<QPointF> pts) {
  QPainterPath p;
  for (const QPointF& q : pts) p.elementCount() ? p.lineTo(q) : p.moveTo(q);
  return p;
}
QPen Pen(const QColor& c, double w) { return QPen(c, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin); }
void Fill(QPainter& p, const QRectF& r, double rad, const QBrush& b) {
  p.setPen(Qt::NoPen);
  p.setBrush(b);
  p.drawRoundedRect(r, rad, rad);
}
void Frame(QPainter& p, const QRectF& r, double rad, const QColor& c, double w) {
  p.setPen(Pen(c, w));
  p.setBrush(Qt::NoBrush);
  p.drawRoundedRect(r, rad, rad);
}
void Dot(QPainter& p, QPointF m, double r, const QBrush& b) {
  p.setPen(Qt::NoPen);
  p.setBrush(b);
  p.drawEllipse(m, r, r);
}
void Circle(QPainter& p, QPointF m, double r, const QColor& c, double w) {
  p.setPen(Pen(c, w));
  p.setBrush(Qt::NoBrush);
  p.drawEllipse(m, r, r);
}
void Stroke(QPainter& p, const QPainterPath& path, const QColor& c, double w) { p.strokePath(path, Pen(c, w)); }
void Tick(QPainter& p, QPointF m, double r, const QColor& fill, const QColor& mark) {
  Dot(p, m, r, fill);
  Stroke(p, Lines({{m.x() - r * 0.45, m.y() + r * 0.02}, {m.x() - r * 0.1, m.y() + r * 0.38}, {m.x() + r * 0.48, m.y() - r * 0.34}}), mark, r * 0.28);
}

// The same small pictures as on Windows, 48 x 30 (or a little less high).
void DrawEffect(QPainter& p, Effect e, bool dark, uint32_t laser, uint32_t pen, double high = 30) {
  // What is drawn has to stand out: a white pen on dark, a black one on light.
  const bool onDark = e == Effect::Laser ? demo::OnDark(laser, dark) : e == Effect::Draw ? demo::OnDark(pen, dark) : dark;
  const QColor paper = Rgb(onDark ? demo::kDarkPaper : demo::kLightPaper), ink = Rgb(onDark ? 0x8E9AA9 : 0x98A3B1), night = Rgb(dark ? 0x101215 : 0x353B44);
  const QRectF r(0, 0, 48, high);
  const double cx = 24, cy = high / 2;
  if (e == Effect::None) {
    Frame(p, r.adjusted(0.75, 0.75, -0.75, -0.75), 4, ink, 1.5);
    return Stroke(p, Lines({{15, high - 7}, {33, 7}}), ink, 1.5);
  }
  Fill(p, r, 4, e == Effect::Spotlight || e == Effect::Squarelight ? night : paper);
  if (e == Effect::Magnifier || e == Effect::Laser)
    for (int i = 0; i < 3; ++i) Fill(p, {6., 6. + 7 * i, i == 2 ? 20. : 32., 3}, 1.5, ink);
  if (e == Effect::Spotlight) {
    Dot(p, {cx, cy}, 10, Qt::white);
  } else if (e == Effect::Squarelight) {
    Fill(p, {cx - 14, cy - 8, 28, 16}, 2, Qt::white);
  } else if (e == Effect::Magnifier) {
    Dot(p, {cx + 6, cy}, 11, Rgb(dark ? 0x20262D : 0xFFFFFF));
    Fill(p, {cx, cy - 5, 12, 4}, 2, ink);
    Fill(p, {cx, cy + 2, 9, 4}, 2, ink);
    Circle(p, {cx + 6, cy}, 11, dark ? Rgb(0xE6EBF1) : night, 2);
  } else if (e == Effect::Laser) {
    Dot(p, {cx + 9, cy}, 8, Rgb(laser, 0.33));
    Dot(p, {cx + 9, cy}, 4, Rgb(laser));
  } else {
    QPainterPath q({8, 21});
    q.cubicTo(18, -4, 28, 38, 40, 9);
    Stroke(p, q, Rgb(pen), 2.5);
  }
}

// The small screen of a demo, with round corners. Text in the font of the painter.
void DrawScreen(QPainter& p, const std::vector<demo::Shape>& shapes, const QRectF& r, double rad, const Tint& t) {
  using demo::Shape;
  p.save();
  QPainterPath edge;
  edge.addRoundedRect(r, rad, rad);
  p.setClipPath(edge, Qt::IntersectClip);
  p.translate(r.topLeft());
  p.scale(r.width() / demo::kW, r.height() / demo::kH);
  int inside = 0;
  for (const Shape& s : shapes) {
    const QRectF b(s.x, s.y, s.w, s.h);
    const QColor c = Rgb(s.rgb, qBound(0.f, s.a, 1.f));
    QPainterPath path;
    switch (s.kind) {
      case Shape::Box:
      case Shape::Oval:
        if (s.kind == Shape::Oval) path.addEllipse(b);
        else path.addRoundedRect(b, s.r, s.r);
        if (s.stroke > 0) Stroke(p, path, c, s.stroke);
        else p.fillPath(path, c);
        break;
      case Shape::Line:
      case Shape::Area:
        for (const demo::Point& q : s.pts) path.elementCount() ? path.lineTo(q.x, q.y) : path.moveTo(q.x, q.y);
        if (s.kind == Shape::Line) Stroke(p, path, c, s.stroke);
        else p.fillPath(path, c);
        break;
      case Shape::Text: {
        QFont f = p.font();
        const double size = double(s.size) * 72 / p.device()->logicalDpiY();  // in pixels it could only be a whole number
        f.setPointSizeF(size);
        f.setWeight(s.bold ? QFont::DemiBold : QFont::Normal);
        const double w = QFontMetricsF(f, p.device()).horizontalAdvance(Qs(s.text)), room = b.width() - 3;
        if (w > room && room > 20) f.setPointSizeF(size * room / w);  // some fonts are wide
        p.save();
        p.setFont(f);
        p.setPen(c);
        p.drawText(b, Qt::AlignCenter | Qt::TextSingleLine | Qt::TextDontClip, Qs(s.text));
        p.restore();
        break;
      }
      case Shape::Dim:
        path.addRect(-1, -1, demo::kW + 2, demo::kH + 2);
        path.addRoundedRect(b, s.r, s.r);
        p.fillPath(path, c);  // what is inside both stays free
        break;
      case Shape::Clip:
        p.save(), ++inside;
        path.addEllipse(b);
        p.setClipPath(path, Qt::IntersectClip);
        break;
      case Shape::Unclip:
        if (inside) p.restore(), --inside;
        break;
    }
  }
  while (inside--) p.restore();
  p.restore();
  Frame(p, r.adjusted(0.5, 0.5, -0.5, -0.5), rad - 0.5, With(t.text, 0.3), 1);
}

// A sign for each page, 24 x 24. Icon themes have none that say "remote" or "spotlight".
void DrawPane(QPainter& p, int pane, const QColor& c) {
  constexpr double w = 1.6;
  switch (pane) {
    case PANE_BUTTONS:
      Frame(p, {7.5, 2, 9, 20}, 4.5, c, w);
      Circle(p, {12, 7}, 2, c, w);
      for (const double x : {10.3, 13.7}) Dot(p, {x, 12.3}, 1, c);
      break;
    case PANE_EFFECTS:
      Frame(p, {2, 4.5, 20, 15}, 2.5, c, w);
      Dot(p, {12, 12}, 4.2, c);
      break;
    case PANE_POINTER: {
      QPainterPath a = Lines({{7, 3.5}, {7, 18.5}, {10.8, 15.2}, {13.2, 20.5}, {15.8, 19.3}, {13.4, 14.2}, {18.2, 13.7}});
      a.closeSubpath();
      Stroke(p, a, c, w);
      break;
    }
    case PANE_TALK:
      Circle(p, {12, 13.3}, 8, c, w);
      Stroke(p, Lines({{12, 13.3}, {12, 8.8}}), c, w);
      Stroke(p, Lines({{9.8, 2.3}, {14.2, 2.3}}), c, w);
      Stroke(p, Lines({{18.2, 6.2}, {19.4, 5}}), c, w);
      break;
    case PANE_GENERAL: {
      QPainterPath g;
      for (int i = 0; i < 32; ++i) {  // eight teeth
        const double a = (i - 0.5) * M_PI / 16, r = i % 4 < 2 ? 9.8 : 7.3;
        const QPointF q(12 + r * std::cos(a), 12 + r * std::sin(a));
        i ? g.lineTo(q) : g.moveTo(q);
      }
      g.closeSubpath();
      Stroke(p, g, c, w);
      Circle(p, {12, 12}, 3, c, w);
      break;
    }
    default: {
      Circle(p, {12, 12}, 9.5, c, w);
      QPainterPath q({9.2, 9.6});
      q.cubicTo(9.2, 5.6, 14.9, 5.8, 14.9, 9.4);
      q.cubicTo(14.9, 11.8, 12, 11.7, 12, 14);
      Stroke(p, q, c, w);
      Dot(p, {12, 17.2}, 1.1, c);
    }
  }
}

struct Canvas : QPainter {
  explicit Canvas(QWidget* w) : QPainter(w) { setRenderHint(Antialiasing); }
};
int Ceil(double v) { return int(std::ceil(v)); }
bool Hover(const QWidget* w) { return w->isEnabled() && w->underMouse(); }

class Segment : public Choice {
 public:
  explicit Segment(const std::wstring& name) { setText(Qs(name)); }
  QSize sizeHint() const override {
    const double k = Zoom(this);
    const QFontMetrics m(Strong(this));
    return {m.horizontalAdvance(text()) + Ceil(22 * k), m.height() + Ceil(11 * k)};
  }

 protected:
  void paintEvent(QPaintEvent*) override {
    Canvas p(this);
    const Tint t(this);
    const double k = Zoom(this), a = isEnabled() ? 1 : 0.45;
    const QRectF r = QRectF(rect()).adjusted(2, 2, -2, -2);
    if (isChecked()) Fill(p, r, 5 * k, With(isEnabled() ? t.accent : t.text, isEnabled() ? 1 : 0.3));
    else if (Hover(this)) Fill(p, r, 5 * k, With(t.text, isDown() ? 0.12 : 0.06));
    p.setFont(isChecked() ? Strong(this) : font());
    p.setPen(isChecked() && isEnabled() ? t.onAccent : With(t.text, a));
    p.drawText(rect(), Qt::AlignCenter, text());
    Ring(p, r, 5 * k);
  }
};
}  // namespace

// ---------------------------------------------------------------- colours and sizes
Tint::Tint(const QWidget* w) {
  // Always those of the window in front: a chosen effect stays chosen while the show has the keyboard.
  const QPalette p = w->palette();
  back = p.color(QPalette::Active, QPalette::Window);
  text = p.color(QPalette::Active, QPalette::WindowText);
  dark = Light(back) < Light(text);
  soft = Mix(text, back, dark ? 0.3 : 0.35);
  faint = Mix(text, back, 0.6);
  const QColor base = p.color(QPalette::Active, QPalette::Base);
  card = dark ? Mix(back, text, 0.05) : Light(base) > Light(back) ? base : Mix(back, text, 0.03);
  edge = Mix(back, text, dark ? 0.16 : 0.13);
  accent = p.color(QPalette::Active, QPalette::Highlight);
  onAccent = p.color(QPalette::Active, QPalette::HighlightedText);
  if (dark && Light(accent) - Light(card) < 0.15) accent = Mix(accent, Qt::white, 0.25);  // some dark themes keep it very dark
  if (std::abs(Light(accent) - Light(onAccent)) < 0.3) onAccent = On(accent);
  good = Rgb(dark ? 0x4CC38A : 0x238551);
  warn = Rgb(dark ? 0xF0A33C : 0xC46A00);
}

double Zoom(const QWidget* w) { return qBound(0.8, QFontInfo(w->window()->font()).pixelSize() / 13., 4.); }
QFont Small(const QWidget* w) {
  QFont f = w->window()->font();
  if (f.pointSizeF() > 0) f.setPointSizeF(f.pointSizeF() * 0.88);
  else f.setPixelSize(qMax(8, qRound(f.pixelSize() * 0.88)));
  return f;
}
QFont Strong(const QWidget* w) {
  QFont f = w->window()->font();
  f.setWeight(QFont::DemiBold);
  return f;
}
QFont Digits(QFont f) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
  f.setFeature("tnum", 1);
#endif
  return f;
}

void DrawSign(QPainter& p, QRectF r, Sign s, const Tint& t) {
  const double u = r.width() / 16;
  const QPointF m = r.center();
  switch (s) {
    case Sign::Good: return Tick(p, m, 7 * u, t.good, t.dark ? Qt::black : Qt::white);
    case Sign::Warn: {
      QPainterPath a = Lines({{m.x(), m.y() - 5.8 * u}, {m.x() + 6.6 * u, m.y() + 5.6 * u}, {m.x() - 6.6 * u, m.y() + 5.6 * u}});
      a.closeSubpath();
      p.fillPath(a, t.warn);
      Stroke(p, a, t.warn, 1.6 * u);
      const QColor c = t.dark ? Qt::black : Qt::white;
      Stroke(p, Lines({{m.x(), m.y() - 2.2 * u}, {m.x(), m.y() + 1.4 * u}}), c, 1.6 * u);
      return Dot(p, {m.x(), m.y() + 4 * u}, 0.95 * u, c);
    }
    case Sign::Search:
      Circle(p, {m.x() - 1.2 * u, m.y() - 1.2 * u}, 4.6 * u, t.soft, 1.5 * u);
      return Stroke(p, Lines({{m.x() + 2.3 * u, m.y() + 2.3 * u}, {m.x() + 6 * u, m.y() + 6 * u}}), t.soft, 1.8 * u);
    case Sign::Info:
      Circle(p, m, 6.6 * u, t.soft, 1.3 * u);
      Dot(p, {m.x(), m.y() - 3 * u}, 0.95 * u, t.soft);
      Stroke(p, Lines({{m.x(), m.y() - 0.4 * u}, {m.x(), m.y() + 3.3 * u}}), t.soft, 1.5 * u);
  }
}
SignView::SignView(double size) { setFixedSize(Ceil(size), Ceil(size)); }
void SignView::Set(Sign s) {
  if (sign_ != s) sign_ = s, update();
}
void SignView::paintEvent(QPaintEvent*) {
  Canvas p(this);
  DrawSign(p, QRectF(0, (height() - width()) / 2., width(), width()), sign_, Tint(this));
}

void DrawPicture(QPainter& p, const QRectF& r, const demo::What& w, const Settings& s, const Tint& t) {
  const std::vector<demo::Shape> shapes = demo::Picture(w, s, t.dark);
  if (!shapes.empty()) return DrawScreen(p, shapes, r, r.width() / 12, t);
  p.save();
  p.translate(r.topLeft());
  p.scale(r.width() / 48, r.width() / 48);
  DrawEffect(p, demo::Held(w), t.dark, s.laserColor, s.penColor, 48 * r.height() / r.width());
  p.restore();
}
PictureView::PictureView(const Settings& s) : s_(s) { setFixedSize(qRound(48 * Zoom(this)), qRound(27 * Zoom(this))); }
void PictureView::Set(const demo::What& w) {
  what_ = w;  // the colours of an effect may be others now
  update();
}
void PictureView::paintEvent(QPaintEvent*) {
  Canvas p(this);
  if (!isEnabled()) p.setOpacity(0.43);
  DrawPicture(p, rect(), what_, s_, Tint(this));
}

void Card::paintEvent(QPaintEvent*) {
  Canvas p(this);
  const Tint t(this);
  p.setBrush(t.card);
  p.setPen(QPen(t.edge, 1));
  const double r = 9 * Zoom(this);
  p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), r, r);
}
Line::Line() { setFixedHeight(1); }
void Line::paintEvent(QPaintEvent*) { QPainter(this).fillRect(rect(), Tint(this).edge); }

// ---------------------------------------------------------------- one of several
Choice::Choice() {
  setCheckable(true);
  setAutoExclusive(true);
  setAttribute(Qt::WA_Hover);
  setFocusPolicy(Qt::StrongFocus);
  connect(this, &QAbstractButton::toggled, this, [this] {
    const QList<Choice*> all = Row();
    const bool any = std::any_of(all.begin(), all.end(), [](Choice* c) { return c->isChecked(); });
    for (Choice* c : all) c->setFocusPolicy(c->isChecked() || !any ? Qt::StrongFocus : Qt::ClickFocus);
  });
}
QList<Choice*> Choice::Row() const {
  QList<Choice*> l;
  if (parentWidget())
    for (QObject* o : parentWidget()->children())
      if (auto* c = dynamic_cast<Choice*>(o)) l.push_back(c);
  return l;
}
// As with radio buttons: Tab goes to the chosen one, the arrow keys to the next one of the row, and that chooses it.
bool Choice::event(QEvent* e) {
  if (e->type() == QEvent::KeyPress) {
    const int key = static_cast<QKeyEvent*>(e)->key();
    const int by = key == Qt::Key_Right || key == Qt::Key_Down ? 1 : key == Qt::Key_Left || key == Qt::Key_Up ? -1 : 0;
    if (const QList<Choice*> all = Row(); by) {
      const qsizetype to = all.indexOf(this) + by;
      if (to >= 0 && to < all.size() && all[to]->isEnabled()) {
        all[to]->setFocus(by > 0 ? Qt::TabFocusReason : Qt::BacktabFocusReason);
        all[to]->click();  // the page may be another one now
      }
      return true;
    }
  }
  return QAbstractButton::event(e);
}
void Choice::Ring(QPainter& p, const QRectF& r, double radius) {
  if (!hasFocus() || !window()->testAttribute(Qt::WA_KeyboardFocusChange)) return;
  const Tint t(this);
  Frame(p, r.adjusted(0.5, 0.5, -0.5, -0.5), radius, isChecked() ? t.text : t.accent, 1.5);
}

PaneTab::PaneTab(int pane) : pane_(pane) {
  setText(Qs(PaneName(pane)));
  setAccessibleName(text());
}
QSize PaneTab::sizeHint() const {
  const double k = Zoom(this);
  int w = 0;
  for (int i = 0; i < PANE_COUNT; ++i) w = qMax(w, QFontMetrics(Strong(this)).horizontalAdvance(Qs(PaneName(i))));
  return {qMax(w + Ceil(20 * k), Ceil(76 * k)), QFontMetrics(font()).height() + Ceil(42 * k)};
}
QSize PaneTab::minimumSizeHint() const { return {QFontMetrics(Strong(this)).horizontalAdvance(text()) + 6, sizeHint().height()}; }
void PaneTab::paintEvent(QPaintEvent*) {
  Canvas p(this);
  const Tint t(this);
  const double k = Zoom(this);
  const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
  if (isChecked()) Fill(p, r, 8 * k, With(t.accent, t.dark ? 0.28 : 0.14));
  else if (Hover(this)) Fill(p, r, 8 * k, With(t.text, isDown() ? 0.1 : 0.05));
  p.save();
  p.translate(width() / 2. - 12 * k, 7 * k);
  p.scale(k, k);
  DrawPane(p, pane_, isChecked() ? (t.dark ? Mix(t.accent, Qt::white, 0.35) : Mix(t.accent, Qt::black, 0.1)) : t.text);
  p.restore();
  p.setFont(isChecked() ? Strong(this) : font());
  p.setPen(t.text);
  p.drawText(QRectF(0, 33 * k, width(), height() - 36 * k), Qt::AlignCenter, text());
  Ring(p, r, 8 * k);
}

Tile::Tile(Effect e) : effect_(e) { setText(e == Effect::None ? Tr("Off", "Aus") : Qs(EffectName(e))); }
void Tile::Colours(uint32_t laser, uint32_t pen) {
  if (laser == laser_ && pen == pen_) return;
  laser_ = laser;
  pen_ = pen;
  update();
}
QSize Tile::sizeHint() const {
  const double k = Zoom(this);
  const QFontMetrics m(Strong(this));
  return {qMax(Ceil(62 * k), m.horizontalAdvance(text()) + Ceil(8 * k)), m.height() + Ceil(51 * k)};
}
void Tile::paintEvent(QPaintEvent*) {
  Canvas p(this);
  const Tint t(this);
  const double k = Zoom(this);
  const QRectF b = rect();
  if (isChecked()) {
    Fill(p, b, 8 * k, With(t.accent, t.dark ? 0.24 : 0.13));
    Frame(p, b.adjusted(1, 1, -1, -1), 7 * k, t.accent, 2);
  } else if (Hover(this)) {
    Fill(p, b, 8 * k, With(t.text, isDown() ? 0.1 : 0.05));
  }
  p.save();
  p.translate(std::round(b.width() / 2 - 24 * k), 9 * k);
  p.scale(k, k);
  DrawEffect(p, effect_, t.dark, laser_, pen_);
  p.restore();
  p.setFont(isChecked() ? Strong(this) : font());
  p.setPen(t.text);
  p.drawText(QRectF(0, 42 * k, b.width(), b.height() - 46 * k), Qt::AlignCenter, text());
  if (isChecked()) Tick(p, {b.width() - 11 * k, 11 * k}, 7 * k, t.accent, t.onAccent);
  Ring(p, b.adjusted(3, 3, -3, -3), 5 * k);
}

QSize Swatch::sizeHint() const {
  const int d = Ceil(32 * Zoom(this));
  return {d, d};
}
void Swatch::paintEvent(QPaintEvent*) {
  Canvas p(this);
  const Tint t(this);
  const double k = Zoom(this), r = width() / 2. - 4 * k;
  const QPointF m(width() / 2., height() / 2.);
  const QColor c = Rgb(rgb_);
  Dot(p, m, r, c);
  Circle(p, m, r - 0.5, With(t.text, Hover(this) ? 0.6 : 0.3), 1);
  if (isChecked()) {
    Tick(p, m, r - 3 * k, c, On(c));
    Circle(p, m, r + 2.5 * k, t.accent, 2 * k);
  }
  if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange)) Circle(p, m, r + 2.5 * k, t.text, 1.5);
}

Segments::Segments(const std::vector<std::wstring>& names, const std::wstring& label, bool equal) {
  auto* row = new QHBoxLayout(this);
  row->setContentsMargins(0, 0, 0, 0);
  row->setSpacing(0);
  for (const std::wstring& n : names) {
    auto* s = new Segment(n);
    s->setAccessibleName(Qs(label + L": " + n));
    const int i = int(parts_.size());
    connect(s, &QAbstractButton::clicked, this, [this, i] {
      if (chosen) chosen(i);
    });
    parts_.push_back(s);
    row->addWidget(s, equal ? 1 : 0);
  }
  setSizePolicy(equal ? QSizePolicy::Preferred : QSizePolicy::Fixed, QSizePolicy::Fixed);
}
int Segments::Chosen() const {
  for (size_t i = 0; i < parts_.size(); ++i)
    if (parts_[i]->isChecked()) return int(i);
  return -1;
}
void Segments::Choose(int i) {
  if (i >= 0 && i < Count()) parts_[size_t(i)]->setChecked(true);
}
void Segments::paintEvent(QPaintEvent*) {
  Canvas p(this);
  Fill(p, rect(), 7 * Zoom(this), With(Tint(this).text, 0.08));
}

// ---------------------------------------------------------------- switch, slider, menu
Switch::Switch() {
  setAttribute(Qt::WA_Hover);
  setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}
QSize Switch::sizeHint() const {
  const double k = Zoom(this);
  return {Ceil(40 * k), Ceil(22 * k)};
}
void Switch::paintEvent(QPaintEvent*) {
  Canvas p(this);
  const Tint t(this);
  const double h = height(), r = h / 2;
  if (!isEnabled()) p.setOpacity(0.45);
  Fill(p, rect(), r, isChecked() ? t.accent : With(t.text, Hover(this) ? 0.38 : 0.3));
  Dot(p, {isChecked() ? width() - r : r, r}, r - 2.5 * Zoom(this), isChecked() ? t.onAccent : QColor(Qt::white));
  if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange))
    Frame(p, QRectF(rect()).adjusted(1, 1, -1, -1), r - 1, t.text, 1.5);
}

void Slider::mousePressEvent(QMouseEvent* e) {
  if (e->button() != Qt::LeftButton) return e->ignore();
  QStyleOptionSlider o;
  initStyleOption(&o);
  const QRect groove = style()->subControlRect(QStyle::CC_Slider, &o, QStyle::SC_SliderGroove, this);
  const QRect handle = style()->subControlRect(QStyle::CC_Slider, &o, QStyle::SC_SliderHandle, this);
  if (!handle.contains(e->position().toPoint()))
    setValue(QStyle::sliderValueFromPosition(minimum(), maximum(), int(e->position().x()) - groove.x() - handle.width() / 2,
                                             groove.width() - handle.width(), o.upsideDown));
  QSlider::mousePressEvent(e);  // now it has hit the handle, and drags it
}
void Slider::wheelEvent(QWheelEvent* e) { e->ignore(); }

void Menu::showPopup() {
  if (!open_) Pictures(true);
  QComboBox::showPopup();
  QWidget* list = view()->window();
  if (open_ || !list->isVisible()) return;
  open_ = true;
  list->installEventFilter(this);
  if (open) open(true);
}
bool Menu::eventFilter(QObject* o, QEvent* e) {
  if (open_ && e->type() == QEvent::Hide) {
    open_ = false;
    Pictures(false);
    if (open) open(false);
  }
  return QComboBox::eventFilter(o, e);
}
void Menu::initStyleOption(QStyleOptionComboBox* o) const {
  QComboBox::initStyleOption(o);
  o->currentIcon = {};  // it stands beside the list
}
// The chosen one has a frame and a tick, as not every style marks it.
void Menu::Pictures(bool on) {
  if (!picture) return;
  const Tint t(this);
  const double k = Zoom(this), dpr = devicePixelRatioF();
  const QSize size(Ceil(45 * k), Ceil(25 * k));
  const QColor back = palette().color(QPalette::Active, QPalette::Base);
  int wide = 0;
  if (on) setIconSize(size);
  for (int i = 0; i < count(); ++i) {
    if (!itemData(i).isValid()) continue;  // a line
    wide = qMax(wide, fontMetrics().horizontalAdvance(itemText(i)));
    QIcon icon;
    if (on) {
      QPixmap pic((QSizeF(size) * dpr).toSize());
      pic.setDevicePixelRatio(dpr);
      pic.fill(Qt::transparent);
      QPainter p(&pic);
      p.setRenderHint(QPainter::Antialiasing);
      p.setFont(font());
      const QRectF r(2 * k, 2 * k, 36 * k, 20.25 * k);
      Fill(p, r, 3 * k, back);  // "nothing" is only an outline
      picture(p, r, i);
      if (i == currentIndex()) {
        const QPointF m(r.right() - 0.5 * k, r.bottom() - 4 * k);
        Frame(p, r.adjusted(-k, -k, k, k), 4 * k, t.accent, 2 * k);
        Dot(p, m, 6.7 * k, t.onAccent);  // the list may have the colour of the tick there
        Tick(p, m, 5.5 * k, t.accent, t.onAccent);
      }
      p.end();
      for (const auto mode : {QIcon::Normal, QIcon::Selected}) icon.addPixmap(pic, mode);  // else some styles tint it
    }
    setItemIcon(i, icon);
  }
  if (on) view()->setMinimumWidth(wide + size.width() + Ceil(30 * k));
}
void Menu::wheelEvent(QWheelEvent* e) { e->ignore(); }

// ---------------------------------------------------------------- remote
namespace {
constexpr double kBelow = 246, kEdge = 14, kTitle = 23;  // the remote ends there; beside and above the small screen

// The most room the sentence below the small screen needs, whatever is chosen.
int SaysHigh(const QFont& font, int wide) {
  static QString known;
  static int high = 0;
  const QString key = font.toString() + QString("|%1|%2").arg(wide).arg(g_german);
  if (known == key) return high;
  std::set<std::wstring> all;
  Settings s;
  for (s.ownScreen = 0; s.ownScreen < 2; ++s.ownScreen)
    for (demo::What w{SPOTLIGHT_2, 0}; w.press <= demo::kLaserHold; ++w.press)
      for (int i = 0; i < int(KeyAction::Count); ++i) {
        w.action = KeyAction(i);
        w.effect = Effect(i % int(Effect::Count));
        for (const int chord : {0, CHORD_CTRL | CHORD_ALT | CHORD_SHIFT | VK_MEDIA_PREV_TRACK})
          w.chord = uint16_t(chord), all.insert(demo::Says(w, s));
      }
  high = 0;
  for (const std::wstring& t : all) high = qMax(high, QFontMetrics(font).boundingRect(QRect(0, 0, wide, 9999), Qt::TextWordWrap, Qs(t)).height());
  known = key;
  return high;
}
QString Hint() {
  return Tr("Press a button on the remote or point at an action to see here what it does.",
            "Drück eine Taste am Spotlight oder zeig auf eine Aktion, dann siehst du hier, was passiert.");
}
QString Gone() { return Tr("Not connected. Press a button on the remote.", "Nicht verbunden. Drück eine Taste am Spotlight."); }
}  // namespace

RemoteView::RemoteView(QtUiHost* host, Model model, int key) : host_(host), model_(model), key_(key) {
  setMouseTracking(true);
  Look();
  Say();
}
// Proportions as on the real remotes, in the numbers of the other systems. The Spotlight 1 has no action button.
QRectF RemoteView::Body() const {
  const double w = model_ == SPOTLIGHT_1 ? 50 : 54;
  return {(width() / Zoom(this) - w) / 2, 22, w, 210};
}
std::vector<QRectF> RemoteView::Keys() const {
  const QRectF b = Body();
  const auto round = [&](double cx, double cy, double d) { return QRectF(b.x() + cx - d / 2, b.y() + cy - d / 2, d, d); };
  if (model_ == SPOTLIGHT_1) return {round(25, 31, 23), round(25, 100, 23), round(25, 65.5, 39)};
  return {round(27, 39, 49), round(13.8, 78.5, 23), round(40.2, 78.5, 23), QRectF(b.x() + 51, b.y() + 26, 7, 27)};
}
int RemoteView::PartAt(QPointF p) const {
  p /= Zoom(this);
  const std::vector<QRectF> keys = Keys();
  for (size_t i = 0; i < keys.size(); ++i) {
    const double more = keys[i].width() < 10 ? 7 : keys[i].width() < 30 ? 1.5 : 0;
    if (keys[i].adjusted(-more, -more, more, more).contains(p)) return int(i);
  }
  return -1;
}
int RemoteView::KeyAt(QPointF p) const {
  const int part = PartAt(p);
  return part < 2 ? part : part - 1;
}
void RemoteView::mouseReleaseEvent(QMouseEvent* e) {
  const int k = KeyAt(e->position());
  if (e->button() == Qt::LeftButton && k >= 0 && picked) picked(k);
}
void RemoteView::mouseMoveEvent(QMouseEvent* e) {
  if (PartAt(e->position()) >= 0) setCursor(Qt::PointingHandCursor);
  else unsetCursor();
}
void RemoteView::Look() {
  const bool on = host_->RemoteConnected(model_);
  const LPARAM now = on ? host_->RemoteButtons(model_) : 0;
  if (on == on_ && now == now_) return;
  on_ = on;
  now_ = now;
  Say();
  update();
}
void RemoteView::Show(const demo::What& w, const demo::Frame& f, bool told, double shake) {
  if (!w && !what_) return;
  const bool other = w != what_;
  what_ = w;
  frame_ = f;
  told_ = told;
  shake_ = shake;
  if (other) Say();
  update();
}
void RemoteView::Say() {
  std::wstring t = model_ == SPOTLIGHT_1 ? L"Spotlight 1" : L"Spotlight 2";
  if (!on_) t += std::wstring(L", ") + Tr(L"not connected", L"nicht verbunden");
  else if (const wchar_t* name = PressedName(now_, model_ == SPOTLIGHT_1)) t += std::wstring(L", ") + name + Tr(L": pressed", L": gedrückt");
  if (accessibleName() != Qs(t)) setAccessibleName(Qs(t));
  const QString more = what_ ? Qs(demo::Title(what_) + L": " + demo::Says(what_, host_->Prefs())) : QString();
  if (accessibleDescription() != more) setAccessibleDescription(more);
}
QSize RemoteView::sizeHint() const {
  const double k = Zoom(this);
  int w = 0;
  for (demo::What d{model_, 0}; d.press <= demo::kLaserHold; ++d.press) w = qMax(w, QFontMetrics(Strong(this)).horizontalAdvance(Qs(demo::Title(d))));
  w = qMax(Ceil(186 * k), w + Ceil(2 * kEdge * k) + 2);
  const int wide = w - 2 * Ceil(kEdge * k);
  const double demo = (kTitle + 7) * k + wide * demo::kH / demo::kW + SaysHigh(Small(this), wide);
  const QFontMetrics m(Small(this));
  double hint = 8 * k;
  for (const QString& t : {Hint(), Gone()}) hint += m.boundingRect(QRect(0, 0, wide, 9999), Qt::TextWordWrap, t).height();
  return {w, Ceil(kBelow * k + qMax(demo, hint)) + 2};
}
QRectF RemoteView::Screen() const {  // no larger than there is room for below it
  const double k = Zoom(this), wide = sizeHint().width() - 2 * Ceil(kEdge * k);
  return {std::round((width() - wide) / 2), std::round((kBelow + kTitle) * k), wide, std::round(wide * demo::kH / demo::kW)};
}
void RemoteView::paintEvent(QPaintEvent*) {
  Canvas p(this);
  const Tint t(this);
  const double k = Zoom(this), top = kBelow * k;
  DrawRemote(p, t);
  const QRectF s = Screen();
  if (what_) {
    p.setFont(Strong(this));
    p.setPen(t.text);
    p.drawText(QRectF(s.x(), top - 3 * k, width() - s.x(), kTitle * k), Qt::AlignLeft | Qt::AlignVCenter, Qs(demo::Title(what_)));
    p.setFont(font());
    DrawScreen(p, frame_.shapes, s, 5 * k, t);
    p.setFont(Small(this));
    p.setPen(t.soft);
    p.drawText(QRectF(s.x(), s.bottom() + 7 * k, s.width(), 9999), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, Qs(demo::Says(what_, host_->Prefs())));
    return;
  }
  // Below it what is pressed right now, by its name: light and hard look much the same.
  if (const wchar_t* name = PressedName(now_, model_ == SPOTLIGHT_1)) {
    p.setFont(Strong(this));
    p.setPen(t.text);
    p.drawText(QRectF(0, top - 3 * k, width(), kTitle * k), Qt::AlignCenter, Qs(name));
    return;
  }
  p.setFont(Small(this));
  QRectF r(s.x(), top, s.width(), 9999), used;
  if (!on_) {
    p.setPen(t.text);
    p.drawText(r, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, Gone(), &used);
    r.setTop(used.bottom() + 8 * k);
  }
  p.setPen(t.soft);
  p.drawText(r, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, Hint());
}
void RemoteView::DrawRemote(QPainter& p, const Tint& t) const {
  const double k = Zoom(this), a = on_ ? 1 : 0.43;
  const LPARAM now = what_ && !told_ ? frame_.buttons : now_;
  const bool one = model_ == SPOTLIGHT_1, hard = now & BTN_HARD, soft = (now & BTN_SOFT) && !hard;
  const QColor chosen = QColor::fromRgbF(1, 1, 1, on_ ? 0.94f : 0.6f);  // the button whose settings are shown
  const auto metal = [&](const QRectF& r, double rad, uint32_t edge, uint32_t middle) {
    QLinearGradient g(r.topLeft(), r.topRight());
    g.setColorAt(0, Rgb(edge, a));
    g.setColorAt(0.55, Rgb(middle, a));
    g.setColorAt(1, Rgb(edge, a));
    p.setBrush(g);
    p.setPen(QPen(Rgb(t.dark ? 0x8A8D92 : 0x55585C, a), 1));
    p.drawRoundedRect(r, rad, rad);
  };
  const auto roundKey = [&](const QRectF& r, uint32_t top, uint32_t bottom, bool lit, bool marked) {
    if (lit) return Dot(p, r.center(), r.width() / 2, t.accent);
    QLinearGradient g(r.topLeft(), r.bottomLeft());
    g.setColorAt(0, Rgb(top, a));
    g.setColorAt(1, Rgb(bottom, a));
    Dot(p, r.center(), r.width() / 2, g);
    Circle(p, r.center(), r.width() / 2 - (marked ? 1 : 0), marked ? chosen : Rgb(0x1A1A1A, a * 0.75), marked ? 2 : 1);
  };
  const auto arrow = [&](const QRectF& r, double d, double size, const QColor& c) {
    const QPointF m = r.center();
    Stroke(p, Lines({{m.x() - d * size * 0.5, m.y() - size}, {m.x() + d * size * 0.6, m.y()}, {m.x() - d * size * 0.5, m.y() + size}}), c, 1.8);
  };

  p.save();
  p.setClipRect(rect().adjusted(1, 1, -1, 0));
  p.scale(k, k);
  const QRectF body = Body();
  const std::vector<QRectF> keys = Keys();
  p.save();
  // Held at its lower end and moved.
  const QPointF hand(body.center().x(), body.bottom());
  p.translate(hand.x() + frame_.swayX * 6 + shake_, hand.y() + frame_.swayY * 7 - std::fabs(frame_.swayX) * 2);
  p.rotate(double(frame_.swayX) * 8);
  p.translate(-hand);
  if (frame_.laser)
    for (const double w : {7., 2.}) Stroke(p, Lines({{hand.x(), body.y() + 1}, {hand.x(), body.y() - 59}}), Rgb(0xFF2020, w > 3 ? 0.27 : 1), w);
  if (one) {
    metal(body, 4, 0x5E6063, 0x8E9094);
  } else {
    const bool lit = now & (BTN_ACTION | BTN_ACTION_SHORT);
    Fill(p, keys[3], 2, lit ? t.accent : Rgb(t.dark ? 0x9A9DA2 : 0x1C1C1C, a));  // sticks out of the side
    if (lit || key_ == 2) Frame(p, keys[3].adjusted(-2.5, -2.5, 2.5, 2.5), 4, lit ? t.accent : t.text, 2);
    metal(body, 18, 0x262626, 0x4C4C4C);
    Fill(p, {body.center().x() - 2, body.y() + body.height() * 0.752 - 1, 4, 2}, 1, Rgb(0xFFFFFF, a));  // the status light
  }
  const QRectF pad = keys[0];
  if (hard)
    for (const int i : {1, 2}) Circle(p, pad.center(), pad.width() / 2 + (i == 1 ? 9 : 15), With(t.accent, i == 1 ? 0.5 : 0.27), 2);
  roundKey(pad, one ? 0x7C7E82 : 0x2C2C2C, one ? 0x86888C : 0x7E7E7E, hard, key_ == 0);
  if (soft || (now & (BTN_TAP | BTN_DOUBLETAP))) {
    Dot(p, pad.center(), pad.width() / 2, With(t.accent, 0.47));
    Circle(p, pad.center(), pad.width() / 2 - 1.5, t.accent, 3);
  }
  if (one) {  // its symbol: a dot in a circle
    const QColor c = hard || soft ? QColor(Qt::white) : Rgb(0x2E2F31, a);
    Circle(p, pad.center(), 4, c, 1.6);
    Dot(p, pad.center(), 1.5, c);
  }
  const LPARAM bits[] = {0, BTN_BACK | BTN_BACK_HOLD, BTN_NEXT | BTN_NEXT_HOLD};
  for (size_t i = 1; i < 3; ++i) {
    const bool lit = now & bits[i], big = one && i == 2;
    if (one && !big) roundKey(keys[i], 0x7C7E82, 0x86888C, lit, key_ == 1);
    else roundKey(keys[i], 0x2A2A2A, big ? 0x3C3E40 : 0x333333, lit, key_ == 1);
    arrow(keys[i], i == 2 ? 1 : -1, big ? 6 : 4, lit ? t.onAccent : one && !big ? Rgb(0x2E2F31, a) : Rgb(0xC8C8C8, a));
  }
  if (frame_.ring >= 0) {
    const bool side = (frame_.ringAt & (BTN_ACTION | BTN_ACTION_SHORT)) && !one;
    const QRectF& r = keys[frame_.ringAt & bits[1] ? 1 : frame_.ringAt & bits[2] ? 2 : side ? 3 : 0];
    Circle(p, r.center(), qMin(r.width(), r.height()) / 2 + 3 + 16 * double(frame_.ring), With(t.accent, 0.86 * (1 - double(frame_.ring))), 2.5);
  }
  p.restore();

  if (frame_.buzz > 0)  // it vibrates: arcs on both sides
    for (const int i : {0, 1}) {
      const double rad = body.width() / 2 + 13 + 9 * i;
      const QRectF r(body.center() - QPointF(rad, rad), QSizeF(2 * rad, 2 * rad));
      p.setPen(Pen(With(t.accent, i ? 0.5 : 0.94), 2.6));
      for (const int from : {-28, 152}) p.drawArc(r, from * 16, 56 * 16);
    }
  if (frame_.upDown) {  // beside it: which way it is moved
    const QPointF m(body.x() - (frame_.around ? 38 : 32), body.y() + body.height() * 0.62);
    const auto head = [&](double dx, double dy, double way) {
      const QPointF at = m + QPointF(dx, dy) * 13, back = at - QPointF(dx, dy) * 5, side = QPointF(dy, dx) * 5;
      Stroke(p, Lines({back - side, at, back + side}), way > 0.12 ? t.accent : With(t.text, 0.3), way > 0.12 ? 2.6 : 2);
    };
    head(0, -1, -double(frame_.swayY));
    head(0, 1, double(frame_.swayY));
    if (frame_.around) {
      head(-1, 0, -double(frame_.swayX));
      head(1, 0, double(frame_.swayX));
    }
  }
  p.restore();
}

// ---------------------------------------------------------------- breathing
BreathView::BreathView() {}
void BreathView::Set(double ms) {
  const int d = Ceil(84 * Zoom(this));
  if (width() != d || height() != d) setFixedSize(d, d);
  if (ms < 0 && ms_ < 0) return;
  ms_ = ms;
  update();
}
void BreathView::paintEvent(QPaintEvent*) {
  Canvas p(this);
  const Tint t(this);
  const Breath b = Breath::At(ms_);
  // Without animations the circle only changes between breathing in and out.
  const bool still = style()->styleHint(QStyle::SH_Widget_Animation_Duration, nullptr, this) == 0;
  const double full = still ? (b.phase == Breath::In || b.phase == Breath::Hold ? 1 : 0) : double(b.size);
  const double most = width() / 2. - 1, r = most * (14 + 28 * full) / 42;
  const QPointF m(width() / 2., height() / 2.);
  Circle(p, m, most, With(t.text, 0.18), 1.5);
  Dot(p, m, r, With(t.accent, 0.2));
  Dot(p, m, r * 0.72, t.accent);
}

// ---------------------------------------------------------------- own key
Recorder::Recorder() {
  setFocusPolicy(Qt::StrongFocus);
  setAttribute(Qt::WA_InputMethodEnabled, false);
  setText(Tr("Press the key now…", "Jetzt Taste drücken …"));
}
QSize Recorder::sizeHint() const { return {0, QFontMetrics(font()).height() + Ceil(12 * Zoom(this))}; }
bool Recorder::event(QEvent* e) {
  switch (e->type()) {
    case QEvent::ShortcutOverride:  // Ctrl+W is a key like any other now
      e->accept();
      return true;
    case QEvent::KeyPress:
    case QEvent::KeyRelease: {
      const auto* k = static_cast<QKeyEvent*>(e);
      const bool down = e->type() == QEvent::KeyPress;
      if (k->key() == Qt::Key_AltGr && !k->isAutoRepeat()) altGr_ = down;
      // Of the modifiers only what is held afterwards.
      const int key = k->key();
      const Qt::KeyboardModifier m = key == Qt::Key_Control ? Qt::ControlModifier : key == Qt::Key_Alt ? Qt::AltModifier
                                     : key == Qt::Key_Shift ? Qt::ShiftModifier : Qt::NoModifier;
      mods_ = k->modifiers();
      mods_.setFlag(m, down && m != Qt::NoModifier);
      update();
      e->accept();
      // 0x80: how X11 and Wayland count the third level of a key.
      if (down && !k->isAutoRepeat() && pressed) pressed(*k, altGr_ || (k->nativeModifiers() & 0x80));
      return true;
    }
    default: return QLabel::event(e);
  }
}
void Recorder::focusOutEvent(QFocusEvent* e) {
  QLabel::focusOutEvent(e);
  if (left) left();
}
void Recorder::paintEvent(QPaintEvent*) {
  Canvas p(this);
  const Tint t(this);
  const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
  Fill(p, r, 6 * Zoom(this), With(t.accent, t.dark ? 0.24 : 0.13));
  Frame(p, r, 6 * Zoom(this), t.accent, 2);
  const std::wstring mods = LinuxModifiers(uint16_t((mods_ & Qt::ControlModifier ? CHORD_CTRL : 0) | (mods_ & Qt::AltModifier ? CHORD_ALT : 0) |
                                                    (mods_ & Qt::ShiftModifier ? CHORD_SHIFT : 0)));
  p.setPen(t.text);
  p.drawText(rect(), Qt::AlignCenter, mods.empty() ? text() : Qs(mods + L"…"));
}

void Elided::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setPen(palette().color(foregroundRole()));
  p.drawText(rect(), Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(text(), Qt::ElideRight, width()));
}
