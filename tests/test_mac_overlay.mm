// SPDX-License-Identifier: MIT
// The macOS overlay without a window: geometry, and the layers rendered into bitmaps in memory, by the
// CPU and by Core Animation's own renderer on the GPU. Nothing is shown, nothing is captured, and the
// pointer is left alone.
//   test_mac_overlay [folder]     also writes the pictures there as PNG
//   test_mac_overlay --ticks      counts the refresh callbacks of the main screen for a moment
#include "../mac/fades.h"
#import "../mac/overlay_layers.h"
#import "../mac/overlay_mac.h"
#import "../mac/screen_picture.h"
#import "../mac/ticker.h"

#import <Metal/Metal.h>
#include <dlfcn.h>
#include <objc/runtime.h>

static int g_bad = 0;
#define CHECK(...) \
  do { \
    if (!(__VA_ARGS__)) printf("FAILED line %d: %s\n", __LINE__, #__VA_ARGS__), ++g_bad; \
  } while (0)

struct Bitmap {
  int w, h;
  std::vector<uint32_t> px;  // premultiplied 0xAARRGGBB, top row first
  uint32_t At(int x, int y) const { return px[size_t(y) * size_t(w) + size_t(x)]; }
  int A(int x, int y) const { return int(At(x, y) >> 24); }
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

// The same by the GPU, with the code that draws the real screen. The only one that knows IOSurfaces.
// ms: also how long it takes. False: there is no GPU here (some build servers).
static bool Gpu(const ScreenBox& b, std::initializer_list<CALayer*> layers, Bitmap* out, double* ms = nullptr) {
  static id<MTLDevice> gpu = [] {  // not linked, so that the tests need nothing that the app does not
    void* lib = dlopen("/System/Library/Frameworks/Metal.framework/Metal", RTLD_NOW);
    auto make = reinterpret_cast<id<MTLDevice> (*)()>(lib ? dlsym(lib, "MTLCreateSystemDefaultDevice") : nullptr);
    return make ? make() : nil;
  }();
  static id<MTLCommandQueue> queue = [gpu newCommandQueue];
  if (!queue) return false;
  const int w = int(b.w * b.scale), h = int(b.h * b.scale);
  *out = Bitmap{w, h, {}};
  out->px.resize(size_t(w) * size_t(h));
  MTLTextureDescriptor* d = [NSClassFromString(@"MTLTextureDescriptor") texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                                     width:NSUInteger(w)
                                                                                                    height:NSUInteger(h)
                                                                                                 mipmapped:NO];
  d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
  d.storageMode = MTLStorageModePrivate;
  id<MTLTexture> tex = [gpu newTextureWithDescriptor:d];
  CGColorSpaceRef rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  CARenderer* r = [CARenderer rendererWithMTLTexture:tex
                                             options:@{kCARendererColorSpace : (__bridge id)rgb, kCARendererMetalCommandQueue : queue}];
  CGColorSpaceRelease(rgb);
  {
    const NoAnimation na;
    CALayer* outer = [CALayer layer];
    outer.frame = CGRectMake(0, 0, w, h);
    CALayer* root = [CALayer layer];
    root.anchorPoint = CGPointZero;
    root.bounds = CGRectMake(0, 0, b.w, b.h);
    root.transform = CATransform3DMakeScale(b.scale, b.scale, 1);
    root.masksToBounds = YES;
    [outer addSublayer:root];
    for (CALayer* l : layers) [root addSublayer:l];
    r.layer = outer;
    r.bounds = CGRectMake(0, 0, w, h);
  }
  [CATransaction flush];
  id<MTLBuffer> buffer = [gpu newBufferWithLength:out->px.size() * 4 options:MTLResourceStorageModeShared];
  auto wait = [&](bool copy) {
    id<MTLCommandBuffer> c = [queue commandBuffer];
    if (copy) {
      id<MTLBlitCommandEncoder> blit = [c blitCommandEncoder];
      [blit copyFromTexture:tex sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                 sourceSize:MTLSizeMake(NSUInteger(w), NSUInteger(h), 1) toBuffer:buffer destinationOffset:0
          destinationBytesPerRow:NSUInteger(w) * 4 destinationBytesPerImage:0];
      [blit endEncoding];
    }
    [c commit];
    [c waitUntilCompleted];
  };
  auto render = [&] {
    [r beginFrameAtTime:CACurrentMediaTime() timeStamp:nullptr];
    [r addUpdateRect:r.bounds];
    [r render];
    [r endFrame];
  };
  if (ms) {
    render();  // the first one loads the pictures
    wait(false);
    const double start = NowMs();
    for (int i = 0; i < 50; ++i) render();
    wait(false);
    *ms = (NowMs() - start) / 50;
  }
  // The renderer always fills the texture. Over black and over white tells how much shows through.
  std::vector<uint32_t> black;
  for (CGColorRef c : {CGColorGetConstantColor(kCGColorBlack), CGColorGetConstantColor(kCGColorWhite)}) {
    {
      const NoAnimation na;
      r.layer.backgroundColor = c;
    }
    [CATransaction flush];
    render();
    wait(true);
    for (int y = 0; y < h; ++y)  // here the lowest row comes first
      memcpy(&out->px[size_t(y) * size_t(w)], static_cast<uint32_t*>(buffer.contents) + size_t(h - 1 - y) * size_t(w), size_t(w) * 4);
    if (black.empty()) black = out->px;
  }
  for (size_t i = 0; i < black.size(); ++i)
    out->px[i] = (255 - (((out->px[i] >> 8) & 255) - ((black[i] >> 8) & 255))) << 24 | (black[i] & 0xFFFFFF);
  {
    const NoAnimation na;
    for (CALayer* l : layers) [l removeFromSuperlayer];
    r.layer = nil;
  }
  [CATransaction flush];  // else they still belong to this renderer when the next one comes
  return true;
}

static int Differ(uint32_t a, uint32_t b) {
  int most = 0;
  for (int sh = 0; sh < 32; sh += 8) most = std::max(most, std::abs(int((a >> sh) & 255) - int((b >> sh) & 255)));
  return most;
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

// From the middle to the right, and the place on a 1280 x 800 screen with the pointer at (700, 420).
// Written by raster.cpp and overlay.cpp of version 1.2.0 with the default look.
struct WindowsDot {
  bool pen;
  int scale, side, left, top;
  std::vector<uint32_t> px;
};
static const WindowsDot kDots[] = {
    {false, 1, 94, 653, 333,
     {0xFFFFC1C1, 0xFFFFC1C1, 0xFFFFC1C1, 0xFFFFC1C1, 0xFFFFC1C1, 0xFBFB5959, 0xFAFA2D2D, 0xFAFA2D2D,
      0xF9F92D2D, 0xF9F92D2D, 0xF9F92D2D, 0xF9F92D2D, 0xF9F92D2D, 0xF7F72D2D, 0x5F5F1111, 0x5B5B1010,
      0x58581010, 0x54540F0F, 0x50500F0F, 0x4D4D0E0E, 0x49490D0D, 0x46460D0D, 0x42420C0C, 0x3F3F0B0B,
      0x3C3C0B0B, 0x39390A0A, 0x36360A0A, 0x33330909, 0x30300909, 0x2D2D0808, 0x2A2A0808, 0x27270707,
      0x24240707, 0x21210606, 0x1E1E0505, 0x1C1C0505, 0x19190404, 0x16160404, 0x13130303, 0x10100303,
      0x0D0D0202, 0x0A0A0202, 0x07070101, 0x04040101, 0x01010000, 0x00000000, 0x00000000}},
    {false, 2, 184, 1308, 668,
     {0xFFFFC1C1, 0xFFFFC1C1, 0xFFFFC1C1, 0xFFFFC1C1, 0xFFFFC1C1, 0xFFFFC1C1, 0xFFFFC1C1, 0xFFFFC1C1,
      0xFFFFC1C1, 0xFFFFC1C1, 0xFDFD8A8A, 0xFAFA2D2D, 0xFAFA2D2D, 0xFAFA2D2D, 0xFAFA2D2D, 0xFAFA2D2D,
      0xFAFA2D2D, 0xF9F92D2D, 0xF9F92D2D, 0xF9F92D2D, 0xF9F92D2D, 0xF9F92D2D, 0xF9F92D2D, 0xF9F92D2D,
      0xF9F92D2D, 0xF9F92D2D, 0xF9F92D2D, 0xF8F82D2D, 0x60601111, 0x5E5E1111, 0x5C5C1111, 0x5B5B1010,
      0x59591010, 0x57571010, 0x55550F0F, 0x53530F0F, 0x51510F0F, 0x50500E0E, 0x4E4E0E0E, 0x4C4C0E0E,
      0x4A4A0D0D, 0x48480D0D, 0x46460D0D, 0x45450C0C, 0x43430C0C, 0x41410C0C, 0x40400C0C, 0x3E3E0B0B,
      0x3D3D0B0B, 0x3B3B0B0B, 0x3A3A0A0A, 0x38380A0A, 0x37370A0A, 0x35350A0A, 0x34340909, 0x32320909,
      0x31310909, 0x30300909, 0x2E2E0808, 0x2D2D0808, 0x2B2B0808, 0x2A2A0808, 0x28280707, 0x27270707,
      0x25250707, 0x24240606, 0x22220606, 0x21210606, 0x1F1F0606, 0x1E1E0505, 0x1C1C0505, 0x1B1B0505,
      0x19190505, 0x18180404, 0x16160404, 0x15150404, 0x13130303, 0x12120303, 0x10100303, 0x0F0F0303,
      0x0D0D0202, 0x0C0C0202, 0x0B0B0202, 0x09090202, 0x08080101, 0x06060101, 0x05050101, 0x03030101,
      0x02020000, 0x00000000, 0x00000000, 0x00000000}},
    {true, 1, 17, 692, 372,
     {0xFEFE4237, 0xFEFE4237, 0xFEFE4237, 0xFEFE4237, 0xF4F49691, 0xEBEBEBEB, 0x46464646, 0x00000000,
      0x00000000}},
    {true, 2, 23, 1389, 749,
     {0xFEFE4237, 0xFEFE4237, 0xFEFE4237, 0xFEFE4237, 0xFEFE4237, 0xFEFE4237, 0xFEFE4237, 0xF4F49691,
      0xEBEBEBEB, 0x46464646, 0x00000000, 0x00000000}},
};

static void Dots(const char* dir) {
  for (const WindowsDot& w : kDots) {
    const ScreenBox b{0, 0, 1280, 800, double(w.scale)};
    DotLayer d;
    d.Set(w.pen, b, OverlayParams());
    d.MoveTo(700.1, 419.9);
    d.SetOpacity(1);
    CHECK(DotFor(OverlayParams(), w.pen, float(w.scale)).Side() == w.side);
    Bitmap p = Render(b, {d.Root()});
    for (const char* by : {"CPU", "GPU"}) {
      if (*by == 'G' && !Gpu(b, {d.Root()}, &p)) break;
      int off = 0, outside = 0;
      const int cx = w.left + w.side / 2, cy = w.top + w.side / 2, odd = w.side % 2;
      for (int i = 0; i < int(w.px.size()); ++i)  // the same in all four directions
        for (const uint32_t v : {p.At(cx + i, cy), p.At(cx - 1 + odd - i, cy), p.At(cx, cy + i), p.At(cx, cy - 1 + odd - i)})
          off = std::max(off, Differ(v, w.px[size_t(i)]));
      for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x)
          outside += p.At(x, y) && (x < w.left || y < w.top || x >= w.left + w.side || y >= w.top + w.side);
      printf("%s at %dx, %s: differs from Windows by at most %d of 255\n", w.pen ? "pen" : "laser dot", w.scale, by, off);
      CHECK(off <= 2 && outside == 0);
    }
    char name[64];
    snprintf(name, sizeof name, "%s-%dx", w.pen ? "pen" : "laser", w.scale);
    Save(dir, name, Render(b, {d.Root()}, true));
  }
}

// Below and above the lens, where its picture ends: rim and shadow.
struct WindowsLens {
  int scale, side, left, top;
  std::vector<int> below, above;
};
static const WindowsLens kLenses[] = {
    {1, 382, 509, 189,
     {255, 255, 255, 86, 86, 86, 80, 70, 60, 51, 43, 36, 29, 23, 18, 13, 9, 6, 3, 1, 0},
     {255, 255, 255, 53, 45, 38, 31, 25, 19, 14, 10, 7, 4, 2, 0, 0, 0, 0, 0, 0, 0}},
    {2, 758, 1021, 381,
     {255, 255, 255, 255, 255, 86, 86, 86, 86, 86, 86, 82, 77, 72, 67, 62, 58, 54, 49, 45, 41, 38, 34, 31, 28,
      25, 22, 19, 17, 14, 12, 10, 8, 7, 5, 4, 3, 2, 1},
     {255, 255, 255, 255, 255, 56, 51, 47, 43, 40, 36, 32, 29, 26, 23, 20, 18, 15, 13, 11, 9, 8, 6, 5, 3, 2,
      1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
};

// A slide with fine lines, and an edge that shows what the lens does beyond the screen.
static uint32_t SlidePixel(int x, int y, int s) {
  if (y < 6 * s || x < 6 * s) return 0xFFC02020;
  if ((x / s) % 40 == 0) return 0xFF303030;
  if (y % 50 == 0) return 0xFF20A040;
  if ((x / (80 * s) + y / (90 * s)) % 3 == 0) return 0xFF3060D0;
  return 0xFFFFFFFF;
}

static CGImageRef SlideImage(const ScreenBox& b, CFStringRef space) CF_RETURNS_RETAINED {
  Bitmap p{int(b.w * b.scale), int(b.h * b.scale), {}};
  for (int y = 0; y < p.h; ++y)
    for (int x = 0; x < p.w; ++x) p.px.push_back(SlidePixel(x, y, int(b.scale)));
  CGColorSpaceRef cs = CGColorSpaceCreateWithName(space);
  CGContextRef c = CGBitmapContextCreate(p.px.data(), size_t(p.w), size_t(p.h), 8, size_t(p.w) * 4, cs,
                                         uint32_t(kCGImageAlphaPremultipliedFirst) | uint32_t(kCGBitmapByteOrder32Little));
  CGColorSpaceRelease(cs);
  CGImageRef img = CGBitmapContextCreateImage(c);
  CGContextRelease(c);
  return img;
}

// RenderLens of src/raster.cpp: this pixel of the picture, between four of the slide.
static uint32_t Enlarged(const ScreenBox& b, int cx, int cy, double dx, double dy, double zoom) {
  const int w = int(b.w * b.scale), h = int(b.h * b.scale), s = int(b.scale);
  const double u = cx + dx / zoom - 0.5, v = cy + dy / zoom - 0.5, fx = u - std::floor(u), fy = v - std::floor(v);
  auto at = [&](double x, double y) { return SlidePixel(Clamp(int(x), 0, w - 1), Clamp(int(y), 0, h - 1), s); };
  const uint32_t p[] = {at(std::floor(u), std::floor(v)), at(std::floor(u) + 1, std::floor(v)),
                        at(std::floor(u), std::floor(v) + 1), at(std::floor(u) + 1, std::floor(v) + 1)};
  uint32_t out = 0xFF000000;
  for (int sh = 0; sh < 24; sh += 8) {
    auto c = [&](int i) { return double((p[i] >> sh) & 255); };
    out |= uint32_t((c(0) * (1 - fx) + c(1) * fx) * (1 - fy) + (c(2) * (1 - fx) + c(3) * fx) * fy + 0.5) << sh;
  }
  return out;
}

// Changes the layers as a frame of the overlay does.
template <class F>
static void AtOnce(F&& f) {
  const NoAnimation na;
  f();
}

static void Lens(const char* dir) {
  for (const WindowsLens& w : kLenses) {
    const ScreenBox b{0, 0, 1280, 800, double(w.scale)};
    const OverlayParams look;
    LensLayer l;
    l.Set(b, look);
    l.SetOpacity(1);
    CHECK(LensFor(look, float(w.scale)).Side() == w.side);
    CGImageRef slide = SlideImage(b, kCGColorSpaceSRGB);
    const double start = NowMs();
    l.SetPicture(screenpicture::Compose(slide, {}));
    printf("magnifier at %dx: %.1f ms to prepare a picture of the screen\n", w.scale, NowMs() - start);
    const double at[][2] = {{700, 420}, {40, 770}, {1279, 1}, {0, 800}};  // also where the screen ends
    int shot = 0;
    for (const auto& m : at) {
      AtOnce([&] { l.MoveTo(m[0], m[1]); });
      Bitmap p;
      if (!Gpu(b, {l.Root()}, &p)) {
        printf("no GPU here: the picture in the lens is not checked\n");
        break;
      }
      const int cx = int(m[0] * w.scale), cy = int((800 - m[1]) * w.scale), R = look.lensRadius * w.scale;
      int off = 0, rim = 0;
      double sum = 0, n = 0;
      for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x) {
          const double dx = x + 0.5 - cx, dy = y + 0.5 - cy, r = std::hypot(dx, dy);
          if (r < R - 1.5) {
            const int d = Differ(p.At(x, y), Enlarged(b, cx, cy, dx, dy, look.zoomTenths / 10.));
            off = std::max(off, d);
            sum += d, ++n;
          } else if (r > R + 1 && r < R + LensFor(look, float(w.scale)).ring - 1) {
            rim = std::max(rim, Differ(p.At(x, y), 0xFFFFFFFF));
          }
        }
      printf("lens at %dx, pointer at %.0f,%.0f: differs from Windows by at most %d of 255, %.2f on average\n", w.scale,
             m[0], m[1], off, sum / n);
      CHECK(off <= 6 && sum / n < 1 && rim <= 1);
      if (shot == 0) {
        int shadow = 0;
        for (size_t i = 0; i < w.below.size(); ++i) {
          shadow = std::max(shadow, std::abs(p.A(cx, cy + R + int(i)) - w.below[i]));
          shadow = std::max(shadow, std::abs(p.A(cx, cy - 1 - R - int(i)) - w.above[i]));
        }
        printf("  its shadow: by at most %d\n", shadow);
        CHECK(shadow <= 2);
      }
      if (shot < 2) {
        for (int y = 0; y < p.h; ++y)
          for (int x = 0; x < p.w; ++x) p.px[size_t(y) * size_t(p.w) + size_t(x)] = Over(p.At(x, y), SlidePixel(x, y, w.scale));
        char name[64];
        snprintf(name, sizeof name, "magnifier%s-%dx", shot ? "-corner" : "", w.scale);
        Save(dir, name, p);
      }
      ++shot;
    }

    // Half faded in, all of it is half there: the white disc must not shine through.
    AtOnce([&] { l.MoveTo(700, 420); });
    Bitmap full, half;
    if (Gpu(b, {l.Root()}, &full)) {
      AtOnce([&] { l.SetOpacity(0.5f); });
      Gpu(b, {l.Root()}, &half);
      int off = 0;
      for (size_t i = 0; i < full.px.size(); ++i)
        for (int sh = 0; sh < 32; sh += 8)
          off = std::max(off, std::abs(int((half.px[i] >> sh) & 255) * 2 - int((full.px[i] >> sh) & 255)));
      CHECK(off <= 4);
      AtOnce([&] { l.SetOpacity(1); });
    }

    // Ink belongs to the slide: enlarged with it. And a Mac screen has other colours than sRGB.
    CGImageRef wide = SlideImage(b, kCGColorSpaceDisplayP3);
    InkLayers ink;
    ink.Set(b);
    ink.Line(700, 420, 700, 420, 20, 0x3060D0);
    ink.Show();
    AtOnce([&] { l.SetPicture(screenpicture::Compose(wide, ink.Pieces())); });
    Bitmap p;
    if (Gpu(b, {l.Root()}, &p)) {
      CHECK(Differ(p.At(700 * w.scale + 20 * w.scale, 380 * w.scale), 0xFF3060D0) <= 2);
      // The blue of P3 is stronger than that of sRGB, so here red is as good as gone.
      int blue = 0;
      for (int x = 560 * w.scale; x < 670 * w.scale; ++x) {
        const uint32_t v = p.At(x, 390 * w.scale);
        blue += (v & 255) > 200 && ((v >> 16) & 255) < 0x28;
      }
      CHECK(blue > 80 * w.scale);
    }
    CGImageRelease(wide);
    CGImageRelease(slide);
    l.SetPicture(nil);
  }
}

// The same strokes as on Windows: a slow start, large jumps as of a quick hand, a sharp turn, a dot.
static void Ink(const char* dir) {
  const PenStroke::Point line[] = {{200, 300}, {203, 310}, {215, 342}, {260, 420}, {340, 470}, {450, 430}, {520, 300},
                                   {620, 220}, {760, 260}, {880, 420}, {890, 520}, {890, 521}, {870, 600}};
  // All alphas added up, and how many pixels are not empty: written by Windows, as above.
  const struct { int scale; double sum; int count; } want[] = {{1, 1720313, 7865}, {2, 6879287, 29217}};
  for (const auto& w : want) {
    const ScreenBox b{0, 0, 1280, 800, double(w.scale)};
    const OverlayParams look;
    InkLayers ink;
    ink.Set(b);
    ink.SetOpacity(1);
    CHECK(ink.Empty());
    PenStroke s;
    const auto draw = [&](PenStroke::Point a, PenStroke::Point c) { ink.Line(a.x, a.y, c.x, c.y, look.penWidth, look.penColor); };
    for (const auto& p : line) {
      s.Add(p, w.scale, draw);
      ink.Show();  // a frame for every point
    }
    s.End(draw);
    s.Add({1000, 200}, w.scale, draw);
    s.End(draw);
    ink.Show();
    for (const char* by : {"CPU", "GPU"}) {
      Bitmap p;
      if (*by == 'C') p = Render(b, {ink.Root()});
      else if (!Gpu(b, {ink.Root()}, &p)) break;
      double sum = 0;
      int count = 0;
      for (const uint32_t v : p.px) sum += v >> 24, count += v != 0;
      printf("ink at %dx, %s: %.0f and %d pixels, on Windows %.0f and %d\n", w.scale, by, sum, count, w.sum, w.count);
      CHECK(std::fabs(sum - w.sum) < w.sum * 0.001 && std::abs(count - w.count) <= w.count / 200);
      CHECK(p.At(1000 * w.scale, 600 * w.scale) == 0xFFFF3B30);
    }
    DotLayer pen;
    pen.Set(true, b, look);
    pen.MoveTo(870, 600);
    pen.SetOpacity(1);
    char name[64];
    snprintf(name, sizeof name, "draw-%dx", w.scale);
    Save(dir, name, Render(b, {ink.Root(), pen.Root()}, true));
    CHECK(!ink.Pieces().empty());
    ink.Clear();
    CHECK(ink.Empty() && ink.Pieces().empty() && ink.Root().sublayers.count == 0);
    const Bitmap p = Render(b, {ink.Root()});
    CHECK(std::all_of(p.px.begin(), p.px.end(), [](uint32_t v) { return v == 0; }));
  }

  // Beyond the edges of the screen, also far away: nothing breaks, and only what is on it is drawn.
  const ScreenBox tiny{0, 0, 300, 200, 2};
  InkLayers ink;
  ink.Set(tiny);
  ink.Line(-5000, 100, -4000, 100, 6, 0);
  ink.Line(100, 1e7, 100, 2e7, 6, 0);
  CHECK(ink.Empty());
  ink.Line(-50, 100, 350, 100, 6, 0xFF0000);
  ink.Line(299, 0, 299, -20, 24, 0xFF0000);
  ink.Show();
  ink.SetOpacity(1);
  const Bitmap p = Render(tiny, {ink.Root()});
  CHECK(p.At(0, 200) == 0xFFFF0000 && p.At(599, 200) == 0xFFFF0000 && p.At(599, 399) == 0xFFFF0000 && p.At(300, 150) == 0);
}

// How long the work of a frame takes, on a large Retina screen.
static void Speed() {
  const ScreenBox b{0, 0, 1800, 1169, 2};
  const OverlayParams look;
  InkLayers ink;
  ink.Set(b);
  ink.SetOpacity(1);
  PenStroke s;
  double first = 0, last = 0, worst = 0;
  constexpr int kFrames = 2400;  // 20 s of scribbling at 120 Hz, 2000 points per second
  for (int i = 0; i < kFrames; ++i) {
    const double start = NowMs(), t = i / 12.;
    {
      const NoAnimation na;
      s.Add({900 + 800 * std::sin(t * 0.21), 580 + 500 * std::sin(t * 0.29)}, 2,
            [&](PenStroke::Point a, PenStroke::Point c) { ink.Line(a.x, a.y, c.x, c.y, look.penWidth, look.penColor); });
      ink.Show();
    }
    const double ms = NowMs() - start;
    worst = std::max(worst, ms);
    if (i < 200) first += ms / 200;
    if (i >= kFrames - 200) last += ms / 200;
  }
  printf("speed: ink %.2f ms per frame at first, %.2f ms after 20 s, at worst %.2f ms\n", first, last, worst);
  CHECK(last < 4 && last < first * 3 + 0.5);

  DimLayers d;
  LensLayer l;
  DotLayer dot;
  double start = NowMs();
  dot.Set(false, b, look);
  const double dotMs = NowMs() - start;
  start = NowMs();
  l.Set(b, look);
  const double lensMs = NowMs() - start;
  CGImageRef slide = SlideImage(b, kCGColorSpaceDisplayP3);
  start = NowMs();
  l.SetPicture(screenpicture::Compose(slide, {}));
  const double pictureMs = NowMs() - start;
  start = NowMs();
  l.SetPicture(screenpicture::Compose(slide, ink.Pieces()));
  const double inkMs = NowMs() - start;
  CGImageRelease(slide);
  printf("speed: once: laser dot %.1f ms, lens %.1f ms, picture %.1f ms, with ink %.1f ms (in the background)\n", dotMs, lensMs,
         pictureMs, inkMs);
  start = NowMs();
  for (int i = 0; i < 1000; ++i) {
    const NoAnimation na;
    l.MoveTo(300 + i, 400);
    dot.MoveTo(300 + i, 400);
  }
  printf("speed: following the pointer %.4f ms per frame\n", (NowMs() - start) / 1000);
  l.SetOpacity(1);
  Bitmap p;
  double ms = 0;
  if (Gpu(b, {l.Root()}, &p, &ms)) printf("speed: the GPU needs %.2f ms for the lens", ms);
  if (Gpu(b, {ink.Root()}, &p, &ms)) printf(", %.2f ms for the ink\n", ms);
}

// Asked for once, never lost, never shown on the wrong screen or after the end.
static void Pictures() {
  PictureWish w;
  CHECK(w.Idle() && w.Want(0, 100) && !w.Want(0, 108) && !w.Has(0) && !w.Idle());
  CHECK(w.Came(w.Number(), true) && w.Has(0) && !w.Has(1) && !w.Want(0, 200));
  CHECK(!w.Came(w.Number(), true));  // twice
  // The slide changes: the old picture stays until there is a new one.
  w.Refresh();
  CHECK(w.Has(0) && w.Want(0, 300) && w.Has(0) && !w.Want(0, 310));
  w.Refresh();  // and once more while that one is being taken
  CHECK(!w.Want(0, 320) && w.Came(w.Number(), true) && w.Has(0) && w.Want(0, 330));
  // The pointer goes to the other screen; the picture of the first one comes too late.
  const int old = w.Number();
  CHECK(w.Want(1, 340) && !w.Has(1) && !w.Came(old, true) && w.Came(w.Number(), true) && w.Has(1) && !w.Has(0));
  // The effect ends while a picture is on its way.
  w.Refresh();
  CHECK(w.Want(1, 400));
  w.Forget();
  CHECK(w.Idle() && !w.Came(w.Number(), true) && !w.Has(1));
  // It did not work: not again in every frame, only once the slide has changed.
  CHECK(w.Want(0, 500) && w.Came(w.Number(), false) && !w.Has(0) && !w.Want(0, 510) && !w.Want(0, 99999));
  w.Refresh();
  CHECK(w.Want(0, 520));
  CHECK(!w.Want(0, 3000) && w.Want(0, 3600));  // that one got lost
  CHECK(w.Want(1, 3610) && w.Came(w.Number(), false) && !w.Want(1, 3620) && w.Want(0, 3630));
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
      for (more = true; more && n < most; ++n) now += 8, more = f.Frame(now, {.dim = want}, at, stalled);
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
    r.f.Frame(r.now, {.dim = true}, 0, false);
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
    CHECK(r.f.Frame(r.now + 1, {}, 0, false) && r.f.Shown(0));
    const int n = r.Frames(false, 0, 1000);
    CHECK(!r.more && n * 8 > 1200 && n * 8 < 1300);
    r.f.ShowToast(0, r.now + 1100);
    r.Frames(false, 0, 30);
    CHECK(r.more && r.f.Toast() == 1.f);
    r.f.EndToast();
    CHECK(r.Frames(false, 0, 1000) <= 20 && !r.more && !r.f.Shown(0));
  }

  // The others, one after the other as when the user switches between them.
  Fades f;
  f.Reset(2), f.Start();
  double now = 1000;
  auto run = [&](Fades::Want want, int at, int n) {
    bool more = true;
    while (n-- > 0 && more) now += 8, more = f.Frame(now, want, at, false);
    return more;
  };
  CHECK(run({.dot = true}, 0, 30) && f.Dot() == 1.f && f.DotOn() == 0 && f.Shown(0) && !f.Shown(1));
  CHECK(run({.dot = true}, 1, 1) && f.Dot() == 1.f && f.DotOn() == 1 && !f.Shown(0) && f.Shown(1));  // goes along
  CHECK(run({.lens = true}, 0, 2) && f.DotOn() == 1 && f.Dot() < 1.f && f.LensOn() == 0 && f.Shown(0) && f.Shown(1));
  CHECK(run({.lens = true}, 0, 30) && f.Dot() == 0.f && f.Lens() == 1.f && !f.Shown(1));
  CHECK(!run({}, 1, 30) && f.Lens() == 0.f && !f.Shown(0) && !f.Shown(1));
  CHECK(run({.dot = true}, 0, 30) && !run({}, -1, 30) && !f.Shown(0));  // all screens gone
  CHECK(!run({}, 0, 30));
  // Ink stays without any frames, on every screen where there is some, until it is cleared.
  f.Inked(1);
  CHECK(f.HasInk() && !run({}, 0, 30) && f.Ink() == 1.f && f.Shown(1) && !f.Shown(0));
  CHECK(run({.dim = true}, 0, 30) && f.Shown(1) && !run({}, 0, 30) && f.Shown(1));
  f.ClearInk();
  CHECK(f.HasInk() && f.Clearing() && run({}, 0, 5) && f.Ink() < 1.f && f.Shown(1));
  CHECK(!run({}, 0, 30) && !f.HasInk() && !f.Clearing() && !f.Shown(1));
  f.Inked(0), f.ClearInk(), run({}, 0, 5), f.Inked(1);  // drawn on while it fades
  CHECK(f.Ink() == 1.f && !f.Clearing() && !run({}, 0, 30) && f.Shown(0) && f.Shown(1));
  f.ClearInk();
  CHECK(!f.Frame(now += 8, {}, 0, true) && !f.Shown(0) && !f.Shown(1));  // the screen does not tick
  f.ClearInk();
  CHECK(!f.Clearing() && !f.HasInk());
}

// Without an application the overlay stays off, and nothing in it may fall over that.
static void NoApp() {
  MacOverlay o;
  CHECK(!o.Start());
  o.SetLook(Settings());
  o.SetEffect(Effect::Spotlight);
  o.SetEffect(Effect::Draw);
  o.SetEffect(Effect::None);
  o.ClearInk();
  CHECK(!o.HasInk() && o.CanShow(Effect::Magnifier));
  o.RefreshLens();
  o.HideCursor(true);
  o.Toast(L"x");
  o.DisplayChanged();
  o.Stop();
}

// The whole overlay with its real windows, which are not allowed to appear: ordering one in or out only
// writes it down here.
static NSMutableSet<NSWindow*>* g_shown = [NSMutableSet set];

// A second screen to the right of the real one.
@interface BesideScreen : NSObject
@end
@implementation BesideScreen
- (NSRect)frame {
  const NSRect r = NSScreen.mainScreen.frame;
  return NSMakeRect(NSMaxX(r), 0, 1280, 720);
}
- (CGFloat)backingScaleFactor {
  return 1;
}
- (id)forwardingTargetForSelector:(SEL)s {
  return NSScreen.mainScreen;
}
@end

static NSPoint g_at;  // the pointer, as far as this program knows
static IMP Replace(Class c, SEL sel, id block) {
  return method_setImplementation(class_getClassMethod(c, sel), imp_implementationWithBlock(block));
}

// The magnifier with a made-up picture that comes late, never, or not at all. There is always the lens or the
// pointer to see.
static void Magnifier(MacOverlay& o) {
  static int asked;
  static void (^answer)(id);
  static bool hidden;
  screenpicture::standIn = [](const screenpicture::Order&, void (^done)(id)) { ++asked, answer = done; };
  o.hidePointer = [](bool hide) { hidden = hide; };
  const auto run = [](double s) { [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:s]]; };
  const auto on = [&](Effect e) { o.SetEffect(e), o.HideCursor(e != Effect::None); };  // as the engine does it
  CGImageRef slide = SlideImage({0, 0, 64, 40, 1}, kCGColorSpaceSRGB);
  const id picture = screenpicture::Compose(slide, {});
  CGImageRelease(slide);

  on(Effect::Spotlight);
  CHECK(hidden);
  on(Effect::Magnifier);
  run(0.5);
  CHECK(asked == 1 && !hidden && g_shown.count == 0);  // still waiting
  run(3);
  CHECK(asked == 2 && !hidden);  // it was lost: once more, without anybody moving anything
  answer(picture);
  run(0.3);
  CHECK(hidden && g_shown.count == 1);
  o.RefreshLens();
  run(0.1);
  CHECK(asked == 3 && hidden);
  answer(nil);  // the old one stays
  run(0.1);
  CHECK(hidden && g_shown.count == 1);
  on(Effect::None);
  CHECK(!hidden);
  run(0.6);
  CHECK(g_shown.count == 0);

  on(Effect::Magnifier);
  run(0.1);
  answer(nil);
  run(0.3);
  CHECK(asked == 4 && !hidden && g_shown.count == 0);
  on(Effect::Laser);
  CHECK(hidden);
  on(Effect::None);
  on(Effect::Magnifier);
  run(0.1);
  on(Effect::None);
  answer(picture);  // too late
  run(0.3);
  CHECK(!hidden && g_shown.count == 0);

  // Two screens, and the picture of the second one cannot be had: there the pointer shows, and back on the first one
  // the lens, without anything else happening.
  NSScreen* const first = NSScreen.mainScreen;
  NSArray* const two = @[ first, [[BesideScreen alloc] init] ];
  const auto at = [&](double x) { g_at = NSMakePoint(NSMaxX(first.frame) + x, 300), run(0.4); };
  g_at = NSMakePoint(NSMaxX(first.frame) - 300, 300);
  const IMP mouse = Replace(NSEvent.class, @selector(mouseLocation), ^(id) { return g_at; });
  const IMP screens = Replace(NSScreen.class, @selector(screens), ^(id) { return two; });
  o.DisplayChanged();
  asked = 0;
  on(Effect::Magnifier);
  run(0.1);
  answer(picture);
  run(0.3);
  CHECK(asked == 1 && hidden && g_shown.count == 1);
  at(300);
  CHECK(asked == 2 && !hidden && g_shown.count == 0);
  answer(nil);
  run(0.3);
  CHECK(!hidden && g_shown.count == 0);
  at(-300);
  CHECK(asked == 2 && hidden && g_shown.count == 1);
  on(Effect::None);
  method_setImplementation(class_getClassMethod(NSScreen.class, @selector(screens)), screens);
  method_setImplementation(class_getClassMethod(NSEvent.class, @selector(mouseLocation)), mouse);
  o.DisplayChanged();
  run(0.3);
  CHECK(!hidden && g_shown.count == 0);
  answer = nil;
}

static void Flow() {
  Class panel = NSClassFromString(@"FLOverlayPanel");
  const auto never = [panel](SEL sel, id block) {
    return class_addMethod(panel, sel, imp_implementationWithBlock(block), method_getTypeEncoding(class_getInstanceMethod(panel, sel)));
  };
  if (!panel || !never(@selector(orderFrontRegardless), ^(NSWindow* w) { [g_shown addObject:w]; }) ||
      !never(@selector(orderOut:), ^(NSWindow* w, id) { [g_shown removeObject:w]; })) {
    CHECK(!"the windows could appear");
    return;
  }
  if (!NSScreen.mainScreen) {
    printf("no screen here\n");
    return;
  }
  [NSApplication sharedApplication];
  const auto run = [](double s) { [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:s]]; };
  // How visible the layers of the first window that shows are, from below: dimming, ink, then the others.
  const auto layers = [] { return g_shown.anyObject.contentView.layer.sublayers; };
  MacOverlay o;
  int missing = 0;
  o.needsScreenRecording = [&] { ++missing; };
  CHECK(o.Start());
  o.SetLook(Settings());
  run(0.1);
  CHECK(g_shown.count == 0);
  o.SetEffect(Effect::Spotlight);
  run(0.6);
  CHECK(g_shown.count == 1 && layers().count == 2 && layers()[0].opacity == 1);
  o.SetEffect(Effect::Laser);
  run(0.6);
  CHECK(g_shown.count == 1 && layers().count == 3 && layers()[0].opacity == 0 && layers()[2].opacity == 1);
  CHECK(!o.HasInk());
  o.SetEffect(Effect::Draw);  // a dot, wherever the pointer is
  run(0.6);
  CHECK(o.HasInk() && layers()[1].opacity == 1 && layers()[1].sublayers.count >= 1);
  o.SetEffect(Effect::None);
  run(0.6);
  CHECK(o.HasInk() && g_shown.count >= 1 && layers()[2].opacity == 0 && layers()[1].opacity == 1);  // the ink stays
  o.ClearInk();
  run(0.05);
  CHECK(o.HasInk() && layers()[1].opacity < 1);
  run(0.6);
  CHECK(!o.HasInk() && g_shown.count == 0);
  o.SetEffect(Effect::Draw);
  run(0.1);
  o.ClearInk();  // with the pen still down: the old ink is gone at once
  run(0.1);
  o.SetEffect(Effect::None);
  run(0.6);
  CHECK(!o.HasInk() && g_shown.count == 0);
  // Esc: the pen is let go and the ink cleared before the next frame, in the middle of a stroke. The end of that
  // stroke must not bring it all back.
  g_at = NSMakePoint(NSMidX(NSScreen.mainScreen.frame), NSMidY(NSScreen.mainScreen.frame));
  const IMP real = Replace(NSEvent.class, @selector(mouseLocation), ^(id) { return g_at; });
  o.SetEffect(Effect::Draw);
  for (int i = 0; i < 5; ++i) g_at.x += 20, run(0.03);
  CHECK(o.HasInk());
  g_at.x += 5;
  o.SetEffect(Effect::None);
  o.ClearInk();
  run(0.6);
  CHECK(!o.HasInk() && g_shown.count == 0);
  method_setImplementation(class_getClassMethod(NSEvent.class, @selector(mouseLocation)), real);
  if (MacOverlay::MayRecord()) {
    printf("this program may record the screen: the magnifier is left out\n");
  } else {
    for (int i = 0; i < 2; ++i) {
      o.SetEffect(Effect::Magnifier);
      CHECK(missing == i);  // never from inside the call
      run(0.2);
      o.RefreshLens();
      run(0.1);
      CHECK(missing == 1 && g_shown.count == 0);
      o.SetEffect(Effect::None);
      run(0.1);
    }
    o.SetEffect(Effect::Spotlight);
    run(0.2);
    o.SetEffect(Effect::Magnifier);  // the dimming goes all the same
    run(0.6);
    CHECK(g_shown.count == 0);
  }
  Magnifier(o);
  o.Toast(L"x");
  o.SetEffect(Effect::Laser);
  run(0.1);
  o.DisplayChanged();
  run(0.1);
  CHECK(g_shown.count == 1);
  o.SetEffect(Effect::Draw);
  run(0.1);
  static bool back;
  back = false;
  o.hidePointer = [](bool hide) { back = !hide; };
  o.HideCursor(true);
  o.Stop();  // in the middle of it all
  CHECK(g_shown.count == 0 && back);
  run(0.2);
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
    Dots(dir);
    Lens(dir);
    Ink(dir);
    Toasts(dir);
    Endings();
    Pictures();
    Speed();
    NoApp();
    Flow();  // makes the application, so last
  }
  printf(g_bad ? "%d checks failed\n" : "all good\n", g_bad);
  return g_bad ? 1 : 0;
}
