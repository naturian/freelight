// SPDX-License-Identifier: MIT
// The macOS overlay without a window: geometry, and the layers rendered into bitmaps in memory.
//   test_mac_overlay [folder]     also writes the pictures there as PNG
//   test_mac_overlay --ticks      counts the refresh callbacks of the main screen for a moment
#include "../mac/fades.h"
#import "../mac/overlay_layers.h"
#import "../mac/overlay_mac.h"
#import "../mac/ticker.h"

static int g_bad = 0;
#define CHECK(...) \
  do { \
    if (!(__VA_ARGS__)) printf("FAILED line %d: %s\n", __LINE__, #__VA_ARGS__), ++g_bad; \
  } while (0)

struct Bitmap {
  int w, h;
  std::vector<uint32_t> px;  // premultiplied 0xAARRGGBB, top row first
  int A(int x, int y) const { return int(px[size_t(y) * size_t(w) + size_t(x)] >> 24); }
};

static CGContextRef Context(Bitmap& p) {
  CGColorSpaceRef rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  CGContextRef c = CGBitmapContextCreate(p.px.data(), size_t(p.w), size_t(p.h), 8, size_t(p.w) * 4, rgb,
                                         uint32_t(kCGImageAlphaPremultipliedFirst) | uint32_t(kCGBitmapByteOrder32Little));
  CGColorSpaceRelease(rgb);
  return c;
}

// The layers as they would be on this screen, over nothing or over a test slide.
static Bitmap Render(const ScreenBox& b, std::initializer_list<CALayer*> layers, bool slide = false) {
  Bitmap p{int(b.w * b.scale), int(b.h * b.scale), {}};
  p.px.resize(size_t(p.w) * size_t(p.h));
  CGContextRef c = Context(p);
  CGContextScaleCTM(c, b.scale, b.scale);
  if (slide) {
    CGContextSetRGBFillColor(c, 1, 1, 1, 1);
    CGContextFillRect(c, CGRectMake(0, 0, b.w, b.h));
    for (int i = 0; i * 80 < b.w; ++i) {
      CGContextSetRGBFillColor(c, 0.2, 0.3 + 0.05 * (i % 10), 0.8, 1);
      CGContextFillRect(c, CGRectMake(i * 80 + 8, 60, 64, b.h * (0.2 + 0.07 * (i * 7 % 10))));
    }
  }
  CALayer* root = [CALayer layer];
  root.frame = CGRectMake(0, 0, b.w, b.h);
  for (CALayer* l : layers) [root addSublayer:l];
  [root renderInContext:c];
  for (CALayer* l : layers) [l removeFromSuperlayer];
  CGContextRelease(c);
  return p;
}

static void Save(const char* dir, const char* name, Bitmap p) {
  if (!dir) return;
  CGContextRef c = Context(p);
  CGImageRef img = CGBitmapContextCreateImage(c);
  NSData* d = [[[NSBitmapImageRep alloc] initWithCGImage:img] representationUsingType:NSBitmapImageFileTypePNG
                                                                           properties:@{}];
  CHECK([d writeToFile:[NSString stringWithFormat:@"%s/%s.png", dir, name] atomically:YES]);
  CGImageRelease(img);
  CGContextRelease(c);
}

static void Geometry() {
  // A Retina MacBook, a projector to its left and higher up, a third screen above.
  const std::vector<ScreenBox> s = {{0, 0, 1800, 1169, 2}, {-1920, 300, 1920, 1080, 1}, {100, 1169, 1280, 720, 1}};
  CHECK(ScreenAt(s, 0, 1169) == 0);     // top left pixel of the main screen
  CHECK(ScreenAt(s, 1799.5, 0.5) == 0);  // its lower right one
  CHECK(ScreenAt(s, -1, 500) == 1);
  CHECK(ScreenAt(s, -1920, 1380) == 1);
  CHECK(ScreenAt(s, 200, 1169.5) == 2);
  CHECK(ScreenAt(s, 200, 1169) == 0);
  CHECK(ScreenAt(s, 5000, 100) == 0);   // nowhere: the nearest one
  CHECK(ScreenAt(s, -5000, 100) == 1);
  CHECK(ScreenAt(s, 1700, 3000) == 2);
  CHECK(ScreenAt({}, 1, 1) == -1);
  CHECK(SnapToPixel(10.3, 1) == 10 && SnapToPixel(10.3, 2) == 10.5 && SnapToPixel(-10.3, 2) == -10.5);

  // The fade of the Windows app: 90 ms in, 150 ms out, and back from wherever it is.
  float a = 0;
  for (int i = 0; i < 3; ++i) a = FadeStep(a, 1, 30);
  CHECK(a > 0.999f);
  a = FadeStep(a, 0, 75);
  CHECK(std::fabs(a - 0.5f) < 0.001f && std::fabs(Smooth01(a) - 0.5f) < 0.001f);
  CHECK(FadeStep(a, 1, 1000) == 1.f && FadeStep(a, 0, 1000) == 0.f && FadeStep(1, 1, 5) == 1.f);
}

// Alpha from the middle to the right, from where it stops being 0. Written by the Windows code of
// version 1.2.0 (raster.cpp and overlay.cpp before look.h) with the default look.
struct Profile {
  bool rect;
  double scale;
  int from;
  std::vector<int> a;
};
static const Profile kWindows[] = {
    {false, 1, 166, {2,   5,   10,  15,  22,  30,  39,  49,  59,  70,  80,  91,  102,
                     112, 123, 133, 143, 152, 160, 167, 172, 177, 180, 183, 183, 183}},
    {false, 2, 331, {1,   2,   4,   5,   7,   10,  13,  16,  20,  23,  27,  31,  35,  40,  45,  50,  55,
                     60,  65,  70,  75,  80,  85,  91,  97,  102, 107, 112, 117, 122, 127, 132, 137, 142,
                     147, 151, 155, 159, 162, 166, 169, 172, 175, 177, 178, 180, 181, 182, 183, 183, 183}},
    {true, 1, 265, {4, 12, 22, 35, 50, 65, 82, 100, 117, 132, 147, 160, 170, 178, 182, 183, 183}},
    {true, 2, 528, {1,   2,   5,   9,   13,  18,  24,  30,  36,  43,  51,  58,  66,  75,  82,  91,  100,
                    107, 116, 124, 131, 139, 146, 152, 158, 164, 169, 173, 177, 180, 181, 183, 183, 183}},
};

static void Dimming(const char* dir) {
  const OverlayParams look;
  int worst = 0;
  for (const Profile& w : kWindows) {
    const ScreenBox b{0, 0, 1280, 800, w.scale};
    const int s = int(w.scale);
    DimLayers d;
    d.Set(b, look);
    d.SetShape(w.rect);
    d.SetOpacity(1);
    d.MoveTo(700.2, 420.1);
    const Bitmap p = Render(b, {d.Root()});
    const int cx = 700 * s, cy = (800 - 420) * s;  // rows are counted from the top
    int off = 0;
    for (int x = 0; cx + x < p.w; ++x) {
      const int at = x - w.from;
      const int want = at < 0 ? 0 : at < int(w.a.size()) ? w.a[size_t(at)] : 183;
      off = std::max(off, std::abs(p.A(cx + x, cy) - want));
      if (cx - 1 - x >= 0) off = std::max(off, std::abs(p.A(cx - 1 - x, cy) - want));  // and to the left
      if (!w.rect) {  // a circle: the same up and down
        if (cy + x < p.h) off = std::max(off, std::abs(p.A(cx, cy + x) - want));
        if (cy - 1 - x >= 0) off = std::max(off, std::abs(p.A(cx, cy - 1 - x) - want));
      }
    }
    printf("%s at %dx: differs from Windows by at most %d of 255\n", w.rect ? "squarelight" : "spotlight", s, off);
    worst = std::max(worst, off);
    char name[64];
    snprintf(name, sizeof name, "%s-%dx", w.rect ? "squarelight" : "spotlight", s);
    Save(dir, name, Render(b, {d.Root()}, true));
  }
  CHECK(worst <= 1);

  // No gap and no line where the parts meet, wherever the pointer is: outside the hole every
  // pixel has the same alpha.
  for (double scale : {1., 2.}) {
    const ScreenBox b{0, 0, 640, 400, scale};
    OverlayParams small;
    small.spotRadius = 80;
    DimLayers d;
    d.Set(b, small);
    d.SetShape(false);
    d.SetOpacity(1);
    const HoleShape h = HoleFor(small, false, float(scale));
    int bad = 0;
    const double at[][2] = {{0, 0}, {640, 400}, {0, 400}, {640, 0}, {320.25, 200.75}, {17.5, 390.1}, {900, -50}};
    for (const auto& m : at) {
      d.MoveTo(m[0], m[1]);
      const Bitmap p = Render(b, {d.Root()});
      const double cx = SnapToPixel(Clamp(m[0], 0., 640.), scale) * scale;
      const double cy = p.h - SnapToPixel(Clamp(m[1], 0., 400.), scale) * scale;
      for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x) {
          const double r = std::hypot(x + 0.5 - cx, y + 0.5 - cy);
          if (r > h.halfW + 1 && p.A(x, y) != 183) ++bad;
          if (r < h.halfW - h.feather - 1 && p.A(x, y) != 0) ++bad;
        }
    }
    CHECK(bad == 0);
  }

  // Half faded in, and a changed look.
  const ScreenBox b{0, 0, 640, 400, 2};
  DimLayers d;
  d.Set(b, look);
  d.SetShape(false);
  d.MoveTo(0, 0);
  d.SetOpacity(0.5f);
  CHECK(std::abs(Render(b, {d.Root()}).A(1270, 10) - 92) <= 1);
  d.SetOpacity(1);
  OverlayParams dark = look;
  dark.dimPercent = 95;
  d.Set(b, dark);
  d.SetShape(false);
  CHECK(Render(b, {d.Root()}).A(1270, 10) == 95 * 255 / 100);
}

static void Toasts(const char* dir) {
  const ScreenBox b{0, 0, 1280, 800, 2};
  DimLayers d;
  d.Set(b, OverlayParams());
  d.SetShape(false);
  d.MoveTo(640, 420);
  d.SetOpacity(1);
  ToastLayer t;
  t.SetOpacity(1);
  t.Set(@"Spotlight  \u2013  Esc beendet", b);
  const CGRect one = t.Root().frame;
  printf("toast: %.1f x %.1f points\n", one.size.width, one.size.height);
  CHECK(one.origin.y == 110 && std::fabs(CGRectGetMidX(one) - 640) <= 0.5);
  CHECK(one.size.height > 36 && one.size.height < 50);
  const Bitmap p = Render(b, {t.Root()});
  CHECK(p.A(p.w / 2, p.h - int((one.origin.y + 4) * 2)) == 230);  // the box, below the text
  CHECK(p.A(p.w / 2, p.h - int((one.origin.y - 4) * 2)) == 0);
  int white = 0;
  for (uint32_t v : p.px) white += v == 0xFFFFFFFF;
  CHECK(white > 200);
  Save(dir, "toast-2x", Render(b, {d.Root(), t.Root()}, true));

  t.Set(@"Dies ist eine l\u00e4ngere Meldung, die nicht mehr in eine Zeile passt und deshalb umbrochen wird, "
        @"damit man sie auf jeder Leinwand noch lesen kann.", b);
  const CGRect many = t.Root().frame;
  printf("long toast: %.1f x %.1f points\n", many.size.width, many.size.height);
  CHECK(many.size.height > one.size.height + 15 && many.size.width <= 640 + 44 + 1);
  // Text in every line, and none too close to the edge.
  const Bitmap q = Render(b, {t.Root()});
  const int lines = int(std::lround((many.size.height - 22) / (one.size.height - 22)));
  const double line = (many.size.height - 22) / lines;
  for (int i = 0; i < lines; ++i) {
    int n = 0;
    for (int y = 0; y < int(line * 2); ++y)
      for (int x = 0; x < q.w; ++x)
        n += q.px[size_t(q.h - 1 - int((many.origin.y + 11 + i * line) * 2) - y) * size_t(q.w) + size_t(x)] == 0xFFFFFFFF;
    printf("  line %d from below: %d white pixels\n", i + 1, n);
    CHECK(n > 200);
  }
  int low = 0;
  for (int y = 0; y < 14; ++y)
    for (int x = 0; x < q.w; ++x) low += (q.px[size_t(q.h - 1 - int(many.origin.y * 2) - y) * size_t(q.w) + size_t(x)] & 255) > 60;
  CHECK(low == 0);
  Save(dir, "toast-long-2x", Render(b, {d.Root(), t.Root()}, true));
  NSMutableString* endless = [NSMutableString string];
  for (int i = 0; i < 2000; ++i) [endless appendString:@"Text "];
  const ScreenBox tiny{0, 0, 640, 480, 1};
  t.Set(endless, tiny);
  CHECK(CGRectGetMaxY(t.Root().frame) <= 480 && t.Root().frame.origin.x >= 0);
}

// Whatever happens, in the end nothing may be left on any screen.
static void Endings() {
  struct Run {
    Fades f;
    double now = 1000;
    bool more = true;
    explicit Run(size_t screens) { f.Reset(screens), f.Start(); }
    int Frames(bool want, int at, int most, bool stalled = false) {  // until it says that all is gone
      int n = 0;
      for (more = true; more && n < most; ++n) now += 8, more = f.Frame(now, want, at, stalled);
      return n;
    }
  };
  {  // let go: gone after 150 ms
    Run r(2);
    r.Frames(true, 0, 30);
    CHECK(r.more && r.f.Dim(0) == 1.f && r.f.Shown(0) && !r.f.Shown(1));
    const int n = r.Frames(false, 0, 1000);
    CHECK(!r.more && n >= 18 && n <= 20 && r.f.Dim(0) == 0.f && !r.f.Shown(0) && !r.f.Shown(1));
  }
  {  // the pointer goes to the other screen, then both end
    Run r(2);
    r.Frames(true, 0, 30);
    r.Frames(true, 1, 5);
    CHECK(r.f.Shown(0) && r.f.Shown(1));
    r.Frames(true, 1, 30);
    CHECK(!r.f.Shown(0) && r.f.Shown(1));
    r.Frames(false, 1, 1000);
    CHECK(!r.more && !r.f.Shown(1));
  }
  {  // the screen does not tick any more: at the next look by the timer
    Run r(1);
    r.f.ShowToast(0, 1100);
    r.Frames(true, 0, 30);
    r.now += 500;
    CHECK(r.Frames(false, 0, 1000, true) == 1 && !r.more && !r.f.Shown(0));
  }
  {  // a slow frame may not skip the fade, nor stretch it
    Run r(1);
    r.now += 5000;
    r.f.Frame(r.now, true, 0, false);
    CHECK(r.f.Dim(0) > 0.1f && r.f.Dim(0) < 0.3f);
  }
  {  // the screens are others now: from the beginning
    Run r(2);
    r.f.ShowToast(1, 1e9);
    r.Frames(true, 1, 30);
    r.f.Reset(1);
    CHECK(!r.f.Shown(0) && r.f.ToastOn() == -1);
    CHECK(r.Frames(false, 0, 1000) == 1 && !r.more);
  }
  {  // a message: by itself, or ended
    Run r(1);
    r.f.ShowToast(0, r.now + 1100);
    CHECK(r.f.Frame(r.now + 1, false, 0, false) && r.f.Shown(0));
    const int n = r.Frames(false, 0, 1000);
    CHECK(!r.more && n * 8 > 1200 && n * 8 < 1300);
    r.f.ShowToast(0, r.now + 1100);
    r.Frames(false, 0, 30);
    CHECK(r.more && r.f.Toast() == 1.f);
    r.f.EndToast();
    CHECK(r.Frames(false, 0, 1000) <= 20 && !r.more && !r.f.Shown(0));
  }
}

// Without an application the overlay stays off, and nothing in it may fall over that.
static void NoApp() {
  MacOverlay o;
  CHECK(!o.Start());
  o.SetLook(Settings());
  o.SetEffect(Effect::Spotlight);
  o.SetEffect(Effect::None);
  o.Toast(L"x");
  o.DisplayChanged();
  o.Stop();
}

static void Ticks() {
  NSScreen* s = NSScreen.mainScreen;
  if (!s) {
    printf("no screen here\n");
    return;
  }
  for (int old = 0; old < 2; ++old) {
    __block int n = 0;
    FLTicker* t = [[FLTicker alloc] initWithBlock:^{
      ++n;
    }];
    if (old) [t startOld:s];
    else [t start:s];
    [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:1]];
    [t stop];
    const int during = n;
    [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.3]];
    printf("%s: %d callbacks in 1 s (screen: up to %ld Hz), %d after stop\n",
           old ? "CVDisplayLink" : "CADisplayLink", during, long(s.maximumFramesPerSecond), n - during);
    CHECK(n == during);
  }
}

int main(int argc, char** argv) {
  @autoreleasepool {
    if (argc > 1 && !strcmp(argv[1], "--ticks")) {
      Ticks();
      return g_bad ? 1 : 0;
    }
    const char* dir = argc > 1 ? argv[1] : nullptr;
    Geometry();
    Dimming(dir);
    Toasts(dir);
    Endings();
    NoApp();
  }
  printf(g_bad ? "%d checks failed\n" : "all good\n", g_bad);
  return g_bad ? 1 : 0;
}
