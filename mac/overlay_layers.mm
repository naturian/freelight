// SPDX-License-Identifier: MIT
#import "overlay_layers.h"

int ScreenAt(const std::vector<ScreenBox>& screens, double x, double y) {
  int best = -1;
  double bestD = 0;
  for (size_t i = 0; i < screens.size(); ++i) {
    const ScreenBox& s = screens[i];
    // The pointer is on pixels counted from the top: y == top edge is still on the screen,
    // y == bottom edge is already on the one below.
    if (x >= s.x && x < s.x + s.w && y > s.y && y <= s.y + s.h) return int(i);
    const double dx = std::max({s.x - x, 0., x - (s.x + s.w)});
    const double dy = std::max({s.y - y, 0., y - (s.y + s.h)});
    const double d = dx * dx + dy * dy;
    if (best < 0 || d < bestD) best = int(i), bestD = d;
  }
  return best;
}

double SnapToPixel(double v, double scale) { return std::floor(v * scale + 0.5) / scale; }

namespace {
struct FreeBitmap {
  CGContextRef c;
  ~FreeBitmap() { CGContextRelease(c); }
};

// Premultiplied 0xAARRGGBB pixels, as the shared drawing code makes them.
CGContextRef NewBitmap(void* px, int w, int h) {
  CGColorSpaceRef rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  CGContextRef c = CGBitmapContextCreate(px, size_t(w), size_t(h), 8, size_t(w) * 4, rgb,
                                         uint32_t(kCGImageAlphaPremultipliedFirst) | uint32_t(kCGBitmapByteOrder32Little));
  CGColorSpaceRelease(rgb);
  return c;
}

// A picture of its own, drawn by draw(pixels).
template <class Draw>
id ImageOf(int w, int h, Draw&& draw) {
  std::vector<uint32_t> px(size_t(w) * size_t(h));
  draw(px.data());
  const FreeBitmap b{NewBitmap(px.data(), w, h)};
  return b.c ? CFBridgingRelease(CGBitmapContextCreateImage(b.c)) : nil;  // has its own copy
}

// Shows pictures 1:1, on whole pixels.
CALayer* PixelLayer() {
  CALayer* l = [CALayer layer];
  l.magnificationFilter = l.minificationFilter = kCAFilterNearest;
  l.edgeAntialiasingMask = 0;
  return l;
}

id HoleImage(const OverlayParams& look, const HoleShape& h) {
  return ImageOf(HoleTileW(h), HoleTileH(h), [&](uint32_t* px) { DrawHoleTile(px, h, uint32_t(DimAlpha(look)) << 24); });
}
}  // namespace

DimLayers::DimLayers() {
  root_ = [CALayer layer];
  root_.opacity = 0;
  // The parts do not overlap. Fading each by itself gives the same picture without a detour over
  // a full-screen texture.
  root_.allowsGroupOpacity = NO;
  tile_ = [CALayer layer];
  tile_.magnificationFilter = tile_.minificationFilter = kCAFilterNearest;  // it is always shown 1:1
  tile_.edgeAntialiasingMask = 0;  // else a fine line could show where the parts meet
  [root_ addSublayer:tile_];
  for (CALayer* __strong& s : side_) {
    s = [CALayer layer];
    s.edgeAntialiasingMask = 0;
    [root_ addSublayer:s];
  }
}

void DimLayers::Shrunk() { tile_.minificationFilter = kCAFilterTrilinear; }

void DimLayers::Set(const ScreenBox& screen, const OverlayParams& look) {
  if (built_ && screen == screen_ && look == look_) return;
  screen_ = screen;
  look_ = look;
  image_[0] = image_[1] = areaImage_ = nil;
  built_ = false;
}

void DimLayers::SetShape(bool rect) {
  if (built_ && rect == rect_) return;
  rect_ = rect;
  Build();
}

void DimLayers::Build() {
  id __strong& image = image_[rect_ ? 1 : 0];
  const HoleShape h = HoleFor(look_, rect_, float(screen_.scale));
  if (!image) image = HoleImage(look_, h);
  tile_.contentsCenter = CGRectMake(0, 0, 1, 1);
  tile_.contents = image;
  Place(h);
  built_ = true;
}

void DimLayers::SetArea(double x0, double y0, double x1, double y1) {
  const double s = screen_.scale;
  const auto px = [s](double v, double end) { return int(std::floor(Clamp(v, 0., end) * s + 0.5)); };
  const AreaHole a = HoleForArea(look_, px(x0, screen_.w), px(y0, screen_.h), px(x1, screen_.w), px(y1, screen_.h), float(s));
  const HoleShape h = SmallHole(a.shape), &o = areaShape_;
  if (!areaImage_ || h.halfW != o.halfW || h.halfH != o.halfH || h.corner != o.corner || h.feather != o.feather)
    areaImage_ = HoleImage(look_, h), areaShape_ = h;
  // The pixels in the middle are stretched, and there each is like the one beside it.
  const double w = HoleTileW(h), t = HoleTileH(h);
  tile_.contentsCenter = CGRectMake((w / 2 - 1) / w, (t / 2 - 1) / t, 2 / w, 2 / t);
  tile_.contents = areaImage_;
  Place(a.shape);
  root_.position = CGPointMake(a.x / s, a.y / s);
  built_ = false;  // the usual shapes begin anew
}

void DimLayers::Place(const HoleShape& h) {
  // The sides are even, so the middle is between two pixels and all edges are as well.
  const double w2 = HoleTileW(h) / 2 / screen_.scale, h2 = HoleTileH(h) / 2 / screen_.scale;
  tile_.contentsScale = screen_.scale;
  tile_.frame = CGRectMake(-w2, -h2, 2 * w2, 2 * h2);
  // Large enough to reach every edge of the screen with the hole in the opposite corner.
  const double W = std::ceil(screen_.w), H = std::ceil(screen_.h);
  side_[0].frame = CGRectMake(-w2 - W, -h2, W, 2 * h2);
  side_[1].frame = CGRectMake(w2, -h2, W, 2 * h2);
  side_[2].frame = CGRectMake(-w2 - W, h2, 2 * (w2 + W), H);
  side_[3].frame = CGRectMake(-w2 - W, -h2 - H, 2 * (w2 + W), H);
  CGColorRef dim = CGColorCreateSRGB(0, 0, 0, DimAlpha(look_) / 255.);
  for (CALayer* s : side_) s.backgroundColor = dim;
  CGColorRelease(dim);
}

void DimLayers::MoveTo(double x, double y) {
  // Never outside the screen, where the dark areas would no longer cover all of it.
  const CGPoint p = CGPointMake(SnapToPixel(Clamp(x, 0., screen_.w), screen_.scale),
                                SnapToPixel(Clamp(y, 0., screen_.h), screen_.scale));
  if (!CGPointEqualToPoint(p, root_.position)) root_.position = p;
}

// -------------------------------------------------------------------------- laser dot, pen tip
DotLayer::DotLayer() : layer_(PixelLayer()) { layer_.opacity = 0; }

void DotLayer::Set(bool pen, const ScreenBox& screen, const OverlayParams& look) {
  if (built_ && pen == pen_ && screen == screen_ && look == look_) return;
  pen_ = pen, screen_ = screen, look_ = look, built_ = true;
  const DotShape s = DotFor(look, pen, float(screen.scale));
  side_ = s.Side();
  layer_.contentsScale = screen.scale;
  layer_.contents = ImageOf(side_, side_, [&](uint32_t* px) { DrawDot(px, s); });
  layer_.bounds = CGRectMake(0, 0, side_ / screen.scale, side_ / screen.scale);
}

void DotLayer::MoveTo(double x, double y) {
  // An odd side puts the middle on a pixel: the one right below the point, as on Windows.
  const double half = side_ % 2 ? 0.5 / screen_.scale : 0;
  const CGPoint p = CGPointMake(SnapToPixel(x, screen_.scale) + half, SnapToPixel(y, screen_.scale) - half);
  if (!CGPointEqualToPoint(p, layer_.position)) layer_.position = p;
}

// -------------------------------------------------------------------------- magnifier
LensLayer::LensLayer() : root_(PixelLayer()) {
  root_.opacity = 0;
  root_.allowsGroupOpacity = YES;  // the white plate below the picture must not shine through a fade
  glass_ = [CALayer layer];
  glass_.masksToBounds = YES;
  glass_.contentsGravity = kCAGravityResize;
  glass_.magnificationFilter = kCAFilterLinear;
  [root_ addSublayer:glass_];
}

void LensLayer::Set(const ScreenBox& screen, const OverlayParams& look) {
  if (built_ && screen == screen_ && look == look_) return;
  screen_ = screen, look_ = look, built_ = true;
  shape_ = LensFor(look, float(screen.scale));
  const double w = shape_.W() / screen.scale, h = shape_.H() / screen.scale;
  const double halfW = shape_.glass.halfW / screen.scale, halfH = shape_.glass.halfH / screen.scale;
  root_.contentsScale = glass_.contentsScale = screen.scale;
  root_.contents = ImageOf(shape_.W(), shape_.H(), [&](uint32_t* px) { DrawLensFrame(px, shape_); });
  root_.bounds = CGRectMake(0, 0, w, h);
  glass_.frame = CGRectMake(w / 2 - halfW, h / 2 - halfH, 2 * halfW, 2 * halfH);
  glass_.cornerRadius = shape_.glass.corner / screen.scale;
}

void LensLayer::SetPicture(id surface) {
  if (glass_.contents != surface) glass_.contents = surface;
}

void LensLayer::MoveTo(double x, double y) {
  const CGPoint p = CGPointMake(SnapToPixel(x, screen_.scale), SnapToPixel(y, screen_.scale));
  root_.position = p;
  // The point below the pointer stays where it is, everything around it moves outwards.
  const double zoom = std::max(look_.zoomTenths / 10., 1.);
  const double w = shape_.glass.halfW / screen_.scale / zoom, h = shape_.glass.halfH / screen_.scale / zoom;
  glass_.contentsRect = CGRectMake((p.x - w) / screen_.w, (p.y - h) / screen_.h, 2 * w / screen_.w, 2 * h / screen_.h);
}

// -------------------------------------------------------------------------- ink
InkLayers::InkLayers() : root_([CALayer layer]) {
  root_.allowsGroupOpacity = NO;  // the tiles do not overlap, see DimLayers
}

void InkLayers::Set(const ScreenBox& screen) {
  Clear();
  screen_ = screen;
  across_ = (int(std::ceil(screen.w * screen.scale)) + kTile - 1) / kTile;
  down_ = (int(std::ceil(screen.h * screen.scale)) + kTile - 1) / kTile;
}

void InkLayers::Line(double x0, double y0, double x1, double y1, double width, uint32_t rgb) {
  const double s = screen_.scale;
  x0 *= s, x1 *= s;
  y0 = (screen_.h - y0) * s, y1 = (screen_.h - y1) * s;  // rows are counted from the top
  const double halfW = std::max(1., width * s * 0.5), pad = halfW + 2;
  const auto tile = [&](double v, int n) { return int(Clamp(std::floor(v / kTile), -1., double(n))); };
  const int tx0 = std::max(tile(std::min(x0, x1) - pad, across_), 0), tx1 = std::min(tile(std::max(x0, x1) + pad, across_), across_ - 1);
  const int ty0 = std::max(tile(std::min(y0, y1) - pad, down_), 0), ty1 = std::min(tile(std::max(y0, y1) + pad, down_), down_ - 1);
  if (tx0 > tx1 || ty0 > ty1) return;
  if (tiles_.empty()) tiles_.resize(size_t(across_) * size_t(down_));
  for (int ty = ty0; ty <= ty1; ++ty)
    for (int tx = tx0; tx <= tx1; ++tx) {
      std::unique_ptr<Tile>& t = tiles_[size_t(ty) * size_t(across_) + size_t(tx)];
      if (!t) {
        t = std::make_unique<Tile>();
        t->px.resize(size_t(kTile) * kTile);
      }
      const double ox = tx * kTile, oy = ty * kTile;
      t->changed |= DrawInk(t->px.data(), kTile, kTile, float(x0 - ox), float(y0 - oy), float(x1 - ox), float(y1 - oy),
                            float(halfW), rgb);
    }
}

void InkLayers::Show() {
  for (size_t i = 0; i < tiles_.size(); ++i) {
    Tile* t = tiles_[i].get();
    if (!t || !t->changed) continue;
    t->changed = false;
    if (!t->layer) {
      t->layer = PixelLayer();
      t->layer.contentsScale = screen_.scale;
      const double side = kTile / screen_.scale;
      const int tx = int(i) % across_, ty = int(i) / across_;
      t->layer.frame = CGRectMake(tx * side, screen_.h - (ty + 1) * side, side, side);
      [root_ addSublayer:t->layer];
    }
    const FreeBitmap b{NewBitmap(t->px.data(), kTile, kTile)};
    if (b.c) t->layer.contents = CFBridgingRelease(CGBitmapContextCreateImage(b.c));  // a copy: we go on drawing
  }
}

void InkLayers::Same(const InkLayers& as) {
  if (!(screen_ == as.screen_)) Set(as.screen_);
  if (as.tiles_.empty()) return Clear();
  tiles_.resize(as.tiles_.size());
  for (size_t i = 0; i < tiles_.size(); ++i) {
    const Tile* from = as.tiles_[i].get();
    if (!from || !from->layer) continue;
    std::unique_ptr<Tile>& t = tiles_[i];
    if (!t) {
      t = std::make_unique<Tile>();
      t->layer = PixelLayer();
      t->layer.minificationFilter = kCAFilterTrilinear;
      t->layer.contentsScale = screen_.scale;
      t->layer.frame = from->layer.frame;
      [root_ addSublayer:t->layer];
    }
    if (t->layer.contents != from->layer.contents) t->layer.contents = from->layer.contents;
  }
}

void InkLayers::Clear() {
  for (auto& t : tiles_)
    if (t) [t->layer removeFromSuperlayer];
  tiles_.clear();
}

std::vector<InkPiece> InkLayers::Pieces() const {
  std::vector<InkPiece> out;
  for (size_t i = 0; i < tiles_.size(); ++i)
    if (tiles_[i] && tiles_[i]->layer)
      out.push_back({tiles_[i]->layer.contents, int(i) % across_ * kTile, int(i) / across_ * kTile, kTile, kTile});
  return out;
}

// -------------------------------------------------------------------------- message
ToastLayer::ToastLayer() {
  layer_ = [CALayer layer];
  layer_.opacity = 0;
}

void ToastLayer::Set(NSString* text, const ScreenBox& screen) {
  // Sizes as on Windows at 100 %. New here: long texts are broken into lines.
  constexpr double kPadX = 22, kPadY = 11, kAbove = 110, kMaxText = 640;
  NSMutableParagraphStyle* para = [[NSMutableParagraphStyle alloc] init];
  para.alignment = NSTextAlignmentCenter;
  NSAttributedString* s = [[NSAttributedString alloc]
      initWithString:text
          attributes:@{
            NSFontAttributeName : [NSFont systemFontOfSize:16 weight:NSFontWeightSemibold],
            NSForegroundColorAttributeName : NSColor.whiteColor,
            NSParagraphStyleAttributeName : para,
          }];
  const NSStringDrawingOptions how = NSStringDrawingUsesLineFragmentOrigin |
                                     NSStringDrawingUsesFontLeading | NSStringDrawingTruncatesLastVisibleLine;
  const double maxW = std::max(40., std::min(kMaxText, screen.w - 2 * kPadX - 40));
  const double maxH = std::max(20., screen.h - kAbove - 2 * kPadY - 40);
  const NSSize box = [s boundingRectWithSize:NSMakeSize(maxW, maxH) options:how context:nil].size;
  const double tw = std::ceil(box.width), th = std::min(std::ceil(box.height), maxH);
  const double w = tw + 2 * kPadX, h = th + 2 * kPadY;
  const int pw = int(std::ceil(w * screen.scale)), ph = int(std::ceil(h * screen.scale));

  const FreeBitmap b{NewBitmap(nullptr, pw, ph)};
  if (!b.c) return;
  CGContextScaleCTM(b.c, screen.scale, screen.scale);
  const double r = std::min(h / 2, 22.);  // one line: round ends
  CGPathRef shape = CGPathCreateWithRoundedRect(CGRectMake(0, 0, w, h), r, r, nullptr);
  CGContextAddPath(b.c, shape);
  CGPathRelease(shape);
  CGContextSetRGBFillColor(b.c, 24 / 255., 24 / 255., 28 / 255., 230 / 255.);
  CGContextFillPath(b.c);
  [NSGraphicsContext saveGraphicsState];
  NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:b.c flipped:NO];
  // From the top down. With exactly the measured height the last line is taken for one too many
  // and cut off, so there is some room below.
  [s drawWithRect:NSMakeRect(kPadX, kPadY - 8, tw, th + 8) options:how context:nil];
  [NSGraphicsContext restoreGraphicsState];

  layer_.contentsScale = screen.scale;
  layer_.contents = CFBridgingRelease(CGBitmapContextCreateImage(b.c));
  layer_.frame = CGRectMake(SnapToPixel((screen.w - w) / 2, screen.scale), kAbove, pw / screen.scale,
                            ph / screen.scale);
}
