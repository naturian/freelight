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

id HoleImage(const OverlayParams& look, bool rect, double scale) {
  const HoleShape h = HoleFor(look, rect, float(scale));
  std::vector<uint32_t> px(size_t(HoleTileW(h)) * size_t(HoleTileH(h)));
  DrawHoleTile(px.data(), h, uint32_t(DimAlpha(look)) << 24);
  const FreeBitmap b{NewBitmap(px.data(), HoleTileW(h), HoleTileH(h))};
  return b.c ? CFBridgingRelease(CGBitmapContextCreateImage(b.c)) : nil;  // has its own copy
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

void DimLayers::Set(const ScreenBox& screen, const OverlayParams& look) {
  if (built_ && screen == screen_ && look == look_) return;
  screen_ = screen;
  look_ = look;
  image_[0] = image_[1] = nil;
  built_ = false;
}

void DimLayers::SetShape(bool rect) {
  if (built_ && rect == rect_) return;
  rect_ = rect;
  Build();
}

void DimLayers::Build() {
  id __strong& image = image_[rect_ ? 1 : 0];
  if (!image) image = HoleImage(look_, rect_, screen_.scale);
  const HoleShape h = HoleFor(look_, rect_, float(screen_.scale));
  // The sides are even, so the middle is between two pixels and all edges are as well.
  const double w2 = HoleTileW(h) / 2 / screen_.scale, h2 = HoleTileH(h) / 2 / screen_.scale;
  tile_.contentsScale = screen_.scale;
  tile_.contents = image;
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
  built_ = true;
}

void DimLayers::MoveTo(double x, double y) {
  // Never outside the screen, where the dark areas would no longer cover all of it.
  const CGPoint p = CGPointMake(SnapToPixel(Clamp(x, 0., screen_.w), screen_.scale),
                                SnapToPixel(Clamp(y, 0., screen_.h), screen_.scale));
  if (!CGPointEqualToPoint(p, root_.position)) root_.position = p;
}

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
