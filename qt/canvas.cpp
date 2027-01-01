// SPDX-License-Identifier: MIT
#include "canvas.h"

#include "signs.h"

namespace {
bool Dims(Effect e) { return e == Effect::Spotlight || e == Effect::Squarelight; }

QRect Around(QPoint c, int w, int h) { return QRect(c.x() - w / 2, c.y() - h / 2, w, h); }

// Lays a picture whose upper left corner is at `at` over this part.
void Lay(const uint32_t* px, int w, int h, QPoint at, float opacity, const QRect& part, uint32_t* out, int stride) {
  const QRect r = QRect(at, QSize(w, h)) & part;
  if (r.isEmpty() || opacity <= 0.f) return;
  for (int y = r.top(); y <= r.bottom(); ++y) {
    const uint32_t* from = px + size_t(y - at.y()) * size_t(w) + (r.left() - at.x());
    uint32_t* to = out + ptrdiff_t(y - part.top()) * stride + (r.left() - part.left());
    for (int x = 0; x < r.width(); ++x)
      if (from[x]) to[x] = Over(ScalePx(from[x], opacity), to[x]);
  }
}
void Lay(const QImage& i, QPoint at, float opacity, const QRect& part, uint32_t* out, int stride) {
  Lay(reinterpret_cast<const uint32_t*>(i.constBits()), int(i.bytesPerLine() / 4), i.height(), at, opacity, part, out, stride);
}
}  // namespace

// -------------------------------------------------------------------------- places
void Canvas::SetPlaces(const std::vector<Place>& places) {
  if (places == places_) return;
  places_ = places;
  const size_t n = places.size();
  fades_.Reset(n);
  hand_ = Hand();
  holeAt_.assign(n, QPoint());
  drawn_.assign(n, HoleShape());
  area_.Forget();
  seen_.assign(n, Seen());
  damage_.assign(n, QRegion());
  inked_.assign(n, QRegion());
  DropSheets();
  all_ = true;
  stroke_ = PenStroke();
  penDown_ = false;
  trail_.clear();
  wish_.Forget();
  ask_ = false;
  picture_ = QImage();
  copy_ = shown_ = Copy();
  HideClock();
}

bool Canvas::KeepOn(int place, Point* p) const {
  if (place < 0 || size_t(place) >= places_.size()) return false;
  const Place& s = places_[size_t(place)];
  const Point q{Clamp(p->x, s.x, s.x + s.w - 1), Clamp(p->y, s.y, s.y + s.h - 1)};
  const bool out = p->x < s.x || p->y < s.y || p->x >= s.x + s.w || p->y >= s.y + s.h;
  if (out) *p = q;
  return out;
}

int Canvas::PlaceAt(Point p) const {
  int best = -1;
  double nearest = 0;
  for (size_t i = 0; i < places_.size(); ++i) {
    const Place& s = places_[i];
    const double dx = p.x - Clamp(p.x, s.x, s.x + s.w), dy = p.y - Clamp(p.y, s.y, s.y + s.h);
    if (p.x >= s.x && p.x < s.x + s.w && p.y >= s.y && p.y < s.y + s.h) return int(i);
    const double d = dx * dx + dy * dy;
    if (best < 0 || d < nearest) best = int(i), nearest = d;
  }
  return best;
}

Canvas::Point Canvas::Within(size_t place, Point p) const {
  const Place& s = places_[place];
  return {(p.x - s.x) * s.size.width() / std::max(s.w, 1.), (p.y - s.y) * s.size.height() / std::max(s.h, 1.)};
}

QPoint Canvas::Pixel(size_t place, Point p) const {
  const Point q = Within(place, p);
  return {int(std::floor(q.x + 0.5)), int(std::floor(q.y + 0.5))};
}

void Canvas::SetLook(const OverlayParams& look) {
  if (look == look_) return;
  look_ = look;
  hole_.kind = dot_.kind = frame_.kind = -1;
  areaShape_ = HoleShape();
  all_ = true;
}

// -------------------------------------------------------------------------- pictures, drawn once
const Canvas::Img& Canvas::Hole(size_t place) const {
  const double unit = places_[place].unit;
  if (hole_.kind != int(rect_) || hole_.unit != unit) {
    const HoleShape h = HoleFor(look_, rect_, float(unit));
    Img& i = hole_.img;
    i.w = HoleTileW(h), i.h = HoleTileH(h);
    i.px.resize(size_t(i.w) * size_t(i.h));
    DrawHoleTile(i.px.data(), h, uint32_t(DimAlpha(look_)) << 24);
    hole_.kind = rect_, hole_.unit = unit;
  }
  return hole_.img;
}

// For an area of any size, see SmallHole.
const Canvas::Img& Canvas::AreaTile(const HoleShape& large) const {
  const HoleShape h = SmallHole(large), &o = areaShape_;
  if (h.halfW != o.halfW || h.halfH != o.halfH || h.corner != o.corner || h.feather != o.feather) {
    Img& i = areaImg_;
    i.w = HoleTileW(h), i.h = HoleTileH(h);
    i.px.resize(size_t(i.w) * size_t(i.h));
    DrawHoleTile(i.px.data(), h, uint32_t(DimAlpha(look_)) << 24);
    areaShape_ = h;
  }
  return areaImg_;
}

const Canvas::Img& Canvas::Dot(size_t place) const {
  const double unit = places_[place].unit;
  if (dot_.kind != int(pen_) || dot_.unit != unit) {
    const DotShape s = DotFor(look_, pen_, float(unit));
    Img& i = dot_.img;
    i.w = i.h = s.Side();
    i.px.resize(size_t(i.w) * size_t(i.h));
    DrawDot(i.px.data(), s);
    dot_.kind = pen_, dot_.unit = unit;
  }
  return dot_.img;
}

const Canvas::Img& Canvas::Rim(size_t place) const {
  const double unit = places_[place].unit;
  if (frame_.kind != 0 || frame_.unit != unit) {
    const LensShape s = LensFor(look_, float(unit));
    Img& i = frame_.img;
    i.w = i.h = s.Side();
    i.px.resize(size_t(i.w) * size_t(i.h));
    DrawLensFrame(i.px.data(), s);
    frame_.kind = 0, frame_.unit = unit;
  }
  return frame_.img;
}

// -------------------------------------------------------------------------- frames
bool Canvas::Frame(double now, Point p, bool stalled) {
  if (places_.empty()) return hidden_ = false;
  const std::vector<Point> way = hand_.Frame(now, effect_, look_.steady, places_[size_t(PlaceAt(p))].h, std::exchange(trail_, {}), p);
  int at = PlaceAt(hand_.At());
  const bool draws = effect_ == Effect::Squarelight && area_.On();
  if (draws) {  // its place is the one where it began
    area_.Frame({hand_.At().x, hand_.At().y});
    at = PlaceAt({area_.From().x, area_.From().y});
  }
  Draw(way, p, at);
  if (effect_ == Effect::Magnifier && !live_ && wish_.Want(at, now)) ask_ = true, asked_ = at;
  Fades::Want want;
  want.dim = Dims(effect_);
  want.lens = effect_ == Effect::Magnifier && (live_ || wish_.Has(at));
  want.dot = effect_ == Effect::Laser || effect_ == Effect::Draw;
  if (inkOnly_) want = Fades::Want();
  if (want.dim) rect_ = effect_ == Effect::Squarelight;
  if (want.dot) pen_ = effect_ == Effect::Draw;
  hidden_ = hide_ && effect_ != Effect::None && (effect_ != Effect::Magnifier || want.lens);

  // The magnifier goes on looking also while nothing moves: the pointer may go to a place that has a picture.
  const bool more = fades_.Frame(now, want, at, stalled) || effect_ == Effect::Magnifier;
  const Point on = hand_.Pixel(at, [this, at](Point q) { return Within(size_t(at), q); });
  const QPoint px(int(on.x), int(on.y));
  if (want.lens) lensAt_ = px;
  if (want.dot) dotAt_ = px;
  if (fades_.Dim(size_t(at)) > 0.f && want.dim) {
    holeAt_[size_t(at)] = px;
    drawn_[size_t(at)] = HoleShape();
    if (draws) {
      const Place& s = places_[size_t(at)];
      const QPoint a = Pixel(size_t(at), {area_.From().x, area_.From().y}), b = Pixel(size_t(at), {area_.To().x, area_.To().y});
      const AreaHole h = HoleForArea(look_, a.x(), a.y(), Clamp(b.x(), 0, s.size.width()), Clamp(b.y(), 0, s.size.height()), float(s.unit));
      holeAt_[size_t(at)] = {h.x, h.y};
      drawn_[size_t(at)] = h.shape;
    }
  }
  if (!fades_.HasInk()) DropSheets();
  if (effect_ != Effect::Magnifier && fades_.Lens() <= 0.f && (!wish_.Idle() || !picture_.isNull())) {
    wish_.Forget();
    ask_ = false;
    picture_ = QImage();
  }

  for (size_t i = 0; i < places_.size(); ++i) {
    const Seen is = Look(i), was = std::exchange(seen_[i], is);
    const QRect whole(QPoint(), places_[i].size);
    QRegion& d = damage_[i] = QRegion();
    const auto part = [&d](const QRect& a, const QRect& b, bool changed) {
      if (changed || a != b) d += a, d += b;
    };
    if (all_ || is.dim != was.dim || is.ink != was.ink) {
      d = whole;
      inked_[i] = QRegion();
      continue;
    }
    part(was.hole, is.hole, false);
    part(was.lensAt, is.lensAt, is.lens != was.lens || is.lensNumber != was.lensNumber);
    part(was.dotAt, is.dotAt, is.dot != was.dot || is.dotKind != was.dotKind);
    part(was.toastAt, is.toastAt, is.toast != was.toast || is.toastNumber != was.toastNumber);
    part(was.clockAt, is.clockAt, is.clockNumber != was.clockNumber);
    d += std::exchange(inked_[i], QRegion());
    d &= whole;
  }
  all_ = false;

  Copy next;
  const auto fits = [this](int place, const QRect& r) {
    return place >= 0 && size_t(place) < places_.size() && !r.isEmpty() && QRect(QPoint(), places_[size_t(place)].size).contains(r);
  };
  if (copy_.from != copy_.to && fits(copy_.from, copy_.part) && fits(copy_.to, copy_.at) && fades_.Shown(size_t(copy_.from))) next = copy_;
  if (const Copy was = std::exchange(shown_, next); !(was == next)) {
    if (was.to >= 0) damage_[size_t(was.to)] += was.at;
    if (next.to >= 0) damage_[size_t(next.to)] += next.at;
  } else if (next.to >= 0) {
    const double sx = double(next.at.width()) / next.part.width(), sy = double(next.at.height()) / next.part.height();
    for (const QRect& r : damage_[size_t(next.from)] & next.part) {
      const QRectF f((r.x() - next.part.x()) * sx, (r.y() - next.part.y()) * sy, r.width() * sx, r.height() * sy);
      damage_[size_t(next.to)] += f.toAlignedRect().adjusted(-1, -1, 1, 1).translated(next.at.topLeft()) & next.at;
    }
  }
  return more;
}

Canvas::Seen Canvas::Look(size_t i) const {
  Seen s;
  const int n = int(i);
  s.dim = Smooth01(fades_.Dim(i));
  if (const HoleShape& h = drawn_[i]; s.dim > 0.f && h.halfW) s.hole = Around(holeAt_[i], HoleTileW(h), HoleTileH(h));
  else if (s.dim > 0.f) s.hole = Around(holeAt_[i], Hole(i).w, Hole(i).h);
  if (fades_.LensOn() == n && (s.lens = Smooth01(fades_.Lens())) > 0.f) s.lensAt = Around(lensAt_, Rim(i).w, Rim(i).h), s.lensNumber = lensNumber_;
  if (fades_.DotOn() == n && (s.dot = Smooth01(fades_.Dot())) > 0.f) s.dotAt = Around(dotAt_, Dot(i).w, Dot(i).h), s.dotKind = pen_;
  if (fades_.ToastOn() == n && (s.toast = Smooth01(fades_.Toast())) > 0.f) s.toastAt = toastAt_, s.toastNumber = toastNumber_;
  s.ink = fades_.HasInk() ? Smooth01(fades_.Ink()) : 1.f;  // appears at once
  if (clock_.on == n) s.clockAt = clock_.at, s.clockNumber = clock_.number;
  return s;
}

// -------------------------------------------------------------------------- ink
void Canvas::DropSheets() {
  bool any = false;
  for (const Sheet& s : sheets_)
    for (const auto& t : s.tiles) any |= bool(t);
  if (!any && sheets_.size() == places_.size()) return;
  sheets_.clear();
  for (const Place& p : places_) {
    Sheet s;
    s.across = (p.size.width() + kTile - 1) / kTile;
    s.tiles.resize(size_t(s.across) * size_t((p.size.height() + kTile - 1) / kTile));
    sheets_.push_back(std::move(s));
  }
  all_ = true;
}

void Canvas::Draw(const std::vector<Point>& way, Point p, int at) {
  const bool down = effect_ == Effect::Draw && at >= 0;
  const auto line = [this](PenStroke::Point a, PenStroke::Point b) { InkLine(a, b); };
  const double scale = at >= 0 ? places_[size_t(at)].size.width() / std::max(places_[size_t(at)].w, 1.) : 1;
  if (down && fades_.Clearing()) fades_.DropInk(), DropSheets();  // no time to fade
  if (down)
    for (const Point& q : way) stroke_.Add({q.x, q.y}, scale, line);
  if (!down && penDown_) {
    // Esc ends the pen and clears the drawing at once: the end of the stroke would bring it back.
    // Else the line, which trails a little behind the hand, ends where that really was.
    if (fades_.Clearing()) stroke_ = PenStroke();
    else if (std::hypot(penAt_.x - penInk_.x, penAt_.y - penInk_.y) * scale > 4) stroke_.Add({penAt_.x, penAt_.y}, scale, line);
    stroke_.End(line);
  }
  if (down) penAt_ = p, penInk_ = way.back();
  penDown_ = down;
}

void Canvas::InkLine(PenStroke::Point a, PenStroke::Point b) {
  for (size_t i = 0; i < places_.size(); ++i) {
    const Place& s = places_[i];
    const double sx = s.size.width() / std::max(s.w, 1.), sy = s.size.height() / std::max(s.h, 1.);
    const float x0 = float((a.x - s.x) * sx), y0 = float((a.y - s.y) * sy), x1 = float((b.x - s.x) * sx), y1 = float((b.y - s.y) * sy);
    const float half = float(look_.penWidth * s.unit * 0.5), pad = half + 1.5f;
    const QRect r = QRect(QPoint(int(std::floor(std::min(x0, x1) - pad)), int(std::floor(std::min(y0, y1) - pad))),
                          QPoint(int(std::ceil(std::max(x0, x1) + pad)), int(std::ceil(std::max(y0, y1) + pad)))) &
                    QRect(QPoint(), s.size);
    if (r.isEmpty()) continue;
    Sheet& sheet = sheets_[i];
    bool any = false;
    for (int ty = r.top() / kTile; ty <= r.bottom() / kTile; ++ty)
      for (int tx = r.left() / kTile; tx <= r.right() / kTile; ++tx) {
        auto& t = sheet.tiles[size_t(ty) * size_t(sheet.across) + size_t(tx)];
        if (!t) t = std::make_unique<Img>(Img{kTile, kTile, std::vector<uint32_t>(size_t(kTile) * kTile)});
        const float ox = float(tx * kTile), oy = float(ty * kTile);
        any |= DrawInk(t->px.data(), kTile, kTile, x0 - ox, y0 - oy, x1 - ox, y1 - oy, half, look_.penColor);
      }
    if (!any) continue;
    inked_[i] += r;
    fades_.Inked(i);
  }
}

// -------------------------------------------------------------------------- message and clock
void Canvas::Toast(const std::wstring& text, double now, Point p) {
  const int at = PlaceAt(p);
  if (text.empty() || at < 0) return fades_.EndToast();
  const Place& s = places_[size_t(at)];
  toast_ = signs::Toast(text, s.size, s.unit);
  toastAt_ = signs::ToastPlace(toast_.size(), s.size, s.unit);
  ++toastNumber_;
  fades_.ShowToast(at, now + signs::kToastMs);
}

void Canvas::ShowClock(const ClockView& v, int place) {
  if (place < 0 || size_t(place) >= places_.size()) return HideClock();
  const ClockView& o = clock_.view;
  const bool same = clock_.on == place;
  if (same && v.text == o.text && v.look == o.look && v.big == o.big && v.x == o.x && v.y == o.y) return;
  if (!same) clock_.moving = false;
  const QRect before = clock_.at;
  clock_.on = place;
  clock_.view = v;
  const Place& s = places_[size_t(place)];
  clock_.area = s.area.isEmpty() ? QRect(QPoint(), s.size) : s.area;
  QRect r = signs::ClockPlace(clock_.area, v, s.unit);
  if (clock_.moving) {  // it stays under the hand, whatever it shows
    r.moveTopLeft(before.topLeft());
    r = signs::KeepInside(r, clock_.area);
  }
  clock_.at = r;
  clock_.image = signs::Clock(r.size(), v.text, v.look);
  ++clock_.number;
}

void Canvas::HideClock() { clock_.on = -1, clock_.moving = false, clock_.image = QImage(); }

bool Canvas::GrabClock(Point p) {
  if (clock_.on < 0) return false;
  const QPoint q = Pixel(size_t(clock_.on), p);
  if (!clock_.at.contains(q)) return false;
  clock_.moving = true;
  clock_.grabbed = q;
  clock_.before = clock_.at;
  return true;
}

void Canvas::DragClock(Point p) {
  if (!clock_.moving) return;
  clock_.at.moveTopLeft(clock_.before.topLeft() + Pixel(size_t(clock_.on), p) - clock_.grabbed);
  clock_.at = signs::KeepInside(clock_.at, clock_.area);  // not onto the audience's screen
}

bool Canvas::DropClock(int* x, int* y) {
  if (!clock_.moving) return false;
  clock_.moving = false;
  if (clock_.at.topLeft() == clock_.before.topLeft()) return false;  // only clicked: rounding would let it creep
  signs::ClockNumbers(clock_.area, clock_.at, x, y);
  clock_.view.x = *x, clock_.view.y = *y;
  return true;
}

// -------------------------------------------------------------------------- magnifier
bool Canvas::WantsPicture(int* place, int* number) {
  if (!std::exchange(ask_, false)) return false;
  *place = asked_, *number = wish_.Number();
  return true;
}

void Canvas::PictureCame(int number, const QImage& picture) {
  const bool ok = !picture.isNull() && asked_ >= 0 && size_t(asked_) < places_.size();
  if (!wish_.Came(number, ok) || !ok) return;  // too late, the effect is over
  const QSize size = places_[size_t(asked_)].size;
  picture_ = (picture.size() == size ? picture : picture.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation))
                 .convertToFormat(QImage::Format_ARGB32_Premultiplied);
  // The ink belongs to the slide.
  const Sheet& s = sheets_[size_t(asked_)];
  const QRect whole(QPoint(), size);
  for (size_t i = 0; i < s.tiles.size(); ++i)
    if (s.tiles[i])
      Lay(s.tiles[i]->px.data(), kTile, kTile, QPoint(int(i) % s.across * kTile, int(i) / s.across * kTile), 1.f, whole,
          reinterpret_cast<uint32_t*>(picture_.bits()), int(picture_.bytesPerLine() / 4));
  ++lensNumber_;
}

bool Canvas::LensAt(size_t place, LensView* v) const {
  if (fades_.LensOn() != int(place) || fades_.Lens() <= 0.f) return false;
  *v = {double(lensAt_.x()), double(lensAt_.y()), LensFor(look_, float(places_[place].unit)), std::max(look_.zoomTenths / 10., 1.),
        Smooth01(fades_.Lens())};
  return true;
}

// The arithmetic of RenderLens in src/raster.cpp: between the pixels of the picture, and its edge goes on beyond the screen.
void Canvas::PaintLens(size_t place, const QRect& part, uint32_t* out, int stride) const {
  LensView v;
  if (!LensAt(place, &v)) return;
  const Img& f = Rim(place);
  const QRect at = Around(lensAt_, f.w, f.h), r = at & part;
  if (live_ || picture_.isNull()) return Lay(f.px.data(), f.w, f.h, at.topLeft(), v.opacity, part, out, stride);
  const int sw = picture_.width(), sh = picture_.height(), step = int(picture_.bytesPerLine() / 4);
  const uint32_t* px = reinterpret_cast<const uint32_t*>(picture_.constBits());
  const float inv = float(1 / v.zoom), ctr = float(f.w) * 0.5f, R = float(v.shape.radius);
  for (int y = r.top(); y <= r.bottom(); ++y) {
    const float dy = float(y - at.top()) + 0.5f - ctr, sy = float(v.y) + dy * inv - 0.5f;
    const int vy = int(std::floor(sy));
    const uint32_t fy = uint32_t((sy - float(vy)) * 256.f);
    const uint32_t *r0 = px + ptrdiff_t(Clamp(vy, 0, sh - 1)) * step, *r1 = px + ptrdiff_t(Clamp(vy + 1, 0, sh - 1)) * step;
    for (int x = r.left(); x <= r.right(); ++x) {
      uint32_t p = f.px[size_t(y - at.top()) * size_t(f.w) + size_t(x - at.left())];
      const float dx = float(x - at.left()) + 0.5f - ctr;
      const float d2 = dx * dx + dy * dy;
      if (d2 < (R + 0.5f) * (R + 0.5f)) {
        const float sx = float(v.x) + dx * inv - 0.5f;
        const int vx = int(std::floor(sx));
        const uint32_t fx = uint32_t((sx - float(vx)) * 256.f);
        const int xa = Clamp(vx, 0, sw - 1), xb = Clamp(vx + 1, 0, sw - 1);
        uint32_t c = 0xFF000000;
        for (int sh8 = 0; sh8 < 24; sh8 += 8) {
          const auto ch = [sh8](uint32_t q) { return (q >> sh8) & 255; };
          const uint32_t top = ch(r0[xa]) * (256 - fx) + ch(r0[xb]) * fx, bottom = ch(r1[xa]) * (256 - fx) + ch(r1[xb]) * fx;
          c |= ((top * (256 - fy) + bottom * fy) >> 16) << sh8;
        }
        const float cover = d2 < (R - 0.5f) * (R - 0.5f) ? 1.f : Clamp(R + 0.5f - std::sqrt(d2), 0.f, 1.f);
        p = cover >= 1.f ? c : Over(ScalePx(c, cover), p);
      }
      if (!p) continue;
      uint32_t& o = out[ptrdiff_t(y - part.top()) * stride + (x - part.left())];
      o = Over(ScalePx(p, v.opacity), o);
    }
  }
}

// -------------------------------------------------------------------------- pixels
void Canvas::Paint(size_t place, const QRect& part, uint32_t* out, int stride) const {
  if (place >= places_.size() || part.isEmpty()) return;
  const Seen s = Look(place);
  PaintEffects(place, s, part, out, stride);
  if (shown_.to == int(place) && shown_.at.intersects(part)) PaintCopy(part, out, stride);
  if (s.toast > 0.f) Lay(toast_, s.toastAt.topLeft(), s.toast, part, out, stride);
  if (!s.clockAt.isEmpty()) Lay(clock_.image, s.clockAt.topLeft(), 1.f, part, out, stride);
}

// Drawn in full size and then made smaller, each pixel from all those it covers.
void Canvas::PaintCopy(const QRect& part, uint32_t* out, int stride) const {
  const QRect r = shown_.at & part, from = shown_.part;
  struct Span {
    int first;                   // counted from the first pixel drawn
    std::vector<uint32_t> much;  // of 4096 together
  };
  const auto spans = [](int begin, int count, int small, int large, int* low, int* high) {
    std::vector<Span> all;
    const double step = double(large) / small;
    *low = large, *high = 0;
    for (int i = begin; i < begin + count; ++i) {
      const double a = i * step, b = a + step;
      Span s{std::min(int(a), large - 1), {}};
      uint32_t left = 4096;
      for (int k = s.first; k < large && (k < b - 1e-6 || k == s.first); ++k) {
        const uint32_t w = std::min(left, uint32_t(std::lround((std::min(b, k + 1.) - std::max(a, double(k))) / step * 4096)));
        s.much.push_back(w), left -= w;
      }
      s.much.back() += left;
      *low = std::min(*low, s.first), *high = std::max(*high, s.first + int(s.much.size()));
      all.push_back(std::move(s));
    }
    for (Span& s : all) s.first -= *low;
    return all;
  };
  int x0, x1, y0, y1;
  const std::vector<Span> across = spans(r.x() - shown_.at.x(), r.width(), shown_.at.width(), from.width(), &x0, &x1);
  const std::vector<Span> down = spans(r.y() - shown_.at.y(), r.height(), shown_.at.height(), from.height(), &y0, &y1);
  const QRect need(from.x() + x0, from.y() + y0, x1 - x0, y1 - y0);
  const int wide = need.width();
  large_.resize(size_t(wide) * size_t(need.height()));
  PaintEffects(size_t(shown_.from), Look(size_t(shown_.from)), need, large_.data(), wide);
  std::vector<uint32_t> sums(size_t(wide) * 4);
  for (int y = 0; y < r.height(); ++y) {
    const Span& rows = down[size_t(y)];
    std::fill(sums.begin(), sums.end(), 0u);
    for (size_t k = 0; k < rows.much.size(); ++k) {
      const uint32_t* px = large_.data() + (size_t(rows.first) + k) * size_t(wide);
      const uint32_t w = rows.much[k];
      for (size_t x = 0; x < size_t(wide); ++x)
        for (size_t c = 0; c < 4; ++c) sums[4 * x + c] += ((px[x] >> (8 * c)) & 255) * w;
    }
    uint32_t* to = out + ptrdiff_t(r.y() - part.y() + y) * stride + (r.x() - part.x());
    for (int x = 0; x < r.width(); ++x, ++to) {
      const Span& s = across[size_t(x)];
      uint32_t p = 0;
      for (size_t c = 0; c < 4; ++c) {
        uint64_t sum = 0;
        for (size_t k = 0; k < s.much.size(); ++k) sum += uint64_t(sums[4 * (size_t(s.first) + k) + c]) * s.much[k];
        p |= uint32_t((sum + (1u << 23)) >> 24) << (8 * c);
      }
      if (p) *to = Over(p, *to);
    }
  }
}

void Canvas::PaintEffects(size_t place, const Seen& s, const QRect& part, uint32_t* out, int stride) const {
  const uint32_t dim = ScalePx(uint32_t(DimAlpha(look_)) << 24, s.dim);
  for (int y = 0; y < part.height(); ++y) std::fill_n(out + ptrdiff_t(y) * stride, part.width(), dim);
  if (const QRect r = s.hole & part; !r.isEmpty()) {
    const Img& h = drawn_[place].halfW ? AreaTile(drawn_[place]) : Hole(place);
    for (int y = r.top(); y <= r.bottom(); ++y) {
      const uint32_t* from = h.px.data() + size_t(SmallAt(y - s.hole.top(), s.hole.height(), h.h)) * size_t(h.w);
      uint32_t* to = out + ptrdiff_t(y - part.top()) * stride + (r.left() - part.left());
      const int left = r.left() - s.hole.left();
      for (int x = 0; x < r.width(); ++x) to[x] = ScalePx(from[SmallAt(left + x, s.hole.width(), h.w)], s.dim);
    }
  }
  if (fades_.HasInk()) {
    const Sheet& ink = sheets_[place];
    for (int ty = part.top() / kTile; ty <= part.bottom() / kTile; ++ty)
      for (int tx = part.left() / kTile; tx <= part.right() / kTile; ++tx) {
        const size_t i = size_t(ty) * size_t(ink.across) + size_t(tx);
        if (tx < ink.across && i < ink.tiles.size() && ink.tiles[i])
          Lay(ink.tiles[i]->px.data(), kTile, kTile, QPoint(tx * kTile, ty * kTile), s.ink, part, out, stride);
      }
  }
  PaintLens(place, part, out, stride);
  if (s.dot > 0.f) Lay(Dot(place).px.data(), Dot(place).w, Dot(place).h, s.dotAt.topLeft(), s.dot, part, out, stride);
}
