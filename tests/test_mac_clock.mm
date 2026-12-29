// SPDX-License-Identifier: MIT
// macOS: the presenter's clock without a screen: its place, dragging, and that every look can be
// read. Opens no window. With a folder as argument it also writes a picture of each look there.
#include <cstdio>

#import "../mac/clock_mac.h"

static int g_failures = 0;
#define CHECK(c)                                    \
  do {                                              \
    const bool ok = (c);                            \
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", #c); \
    if (!ok) ++g_failures;                          \
  } while (0)

namespace {

const NSRect kArea = NSMakeRect(0, 0, 1800, 1130), kLeft = NSMakeRect(-1920, 200, 1920, 1080);

ClockView At(int x, int y, bool big = false) {
  ClockView v;
  v.text = L"12:34";
  v.x = x, v.y = y, v.big = big;
  return v;
}

void TestPlace() {
  printf("where it is\n");
  NSRect r = ClockFrame(kArea, At(0, 15));
  CHECK(r.size.height == 126 && r.size.width == 331);  // a ninth of the height, 21 to 8
  CHECK(std::abs(NSMidX(r) - 900) <= 1 && NSMaxY(r) == 1113);
  CHECK(ClockFrame(kArea, At(0, 15, true)).size.height == 252);
  CHECK(ClockFrame(NSMakeRect(0, 0, 800, 600), At(0, 15)).size.height == 72);  // never tiny
  for (const NSRect a : {kArea, kLeft})
    for (const bool big : {false, true})
      for (const auto& v : {At(-500, 0, big), At(500, 1000, big), At(-500, 1000, big), At(500, 0, big)})
        if (!NSContainsRect(NSInsetRect(a, -1, -1), ClockFrame(a, v))) ++g_failures, printf("  FAIL  outside the screen\n");
  int x = 0, y = 0;
  bool back = true;
  for (int wx : {-380, -100, 0, 7, 250})
    for (int wy : {0, 15, 333, 800}) {
      ClockPlace(kArea, ClockFrame(kArea, At(wx, wy)), &x, &y);
      back = back && std::abs(x - wx) <= 1 && std::abs(y - wy) <= 1;
    }
  CHECK(back);
  // Below the camera, also while the menu bar is hidden and nothing is reserved for it.
  const NSRect whole = NSMakeRect(0, 0, 1800, 1169);
  CHECK(NSMaxY(ClockArea(whole, whole, 38)) == 1131);
  CHECK(NSMaxY(ClockArea(NSMakeRect(0, 0, 1800, 1100), whole, 38)) == 1100);
  CHECK(!NSIsEmptyRect(ClockArea(NSZeroRect, whole, 0)));
}

void TestDrag() {
  printf("dragging\n");
  const NSRect r = ClockFrame(kArea, At(0, 15));
  const NSPoint from = NSMakePoint(900, 1050);
  CHECK(NSEqualRects(DraggedClock(r, r, from, from, kArea), r));
  NSRect d = DraggedClock(r, r, from, NSMakePoint(700, 950), kArea);
  CHECK(NSMinX(d) == NSMinX(r) - 200 && NSMaxY(d) == NSMaxY(r) - 100);
  d = DraggedClock(r, r, from, NSMakePoint(5000, 5000), kArea);  // towards the other screen
  CHECK(NSMaxX(d) == 1800 && NSMaxY(d) == 1130);
  NSRect grown = r;  // time is up while it is in the hand: its upper left corner stays
  grown.size = ClockFrame(kArea, At(0, 15, true)).size;
  d = DraggedClock(r, grown, from, NSMakePoint(890, 1040), kArea);
  CHECK(NSMinX(d) == NSMinX(r) - 10 && NSMaxY(d) == NSMaxY(r) - 10 && d.size.height == 252);
}

NSBitmapImageRep* Picture(NSSize s, const std::wstring& text, ClockLook look, double back) {
  NSBitmapImageRep* b = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
                                                                pixelsWide:long(s.width * 2)
                                                                pixelsHigh:long(s.height * 2)
                                                             bitsPerSample:8
                                                           samplesPerPixel:4
                                                                  hasAlpha:YES
                                                                  isPlanar:NO
                                                            colorSpaceName:NSCalibratedRGBColorSpace
                                                               bytesPerRow:0
                                                              bitsPerPixel:0];
  b.size = s;
  [NSGraphicsContext saveGraphicsState];
  NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:b];
  if (back >= 0) {
    [[NSColor colorWithWhite:back alpha:1] setFill];
    NSRectFill(NSMakeRect(0, 0, s.width, s.height));
  }
  DrawClock(s, text, look);
  [NSGraphicsContext restoreGraphicsState];
  return b;
}

void TestLooks(const char* folder) {
  printf("what it looks like\n");
  const NSSize small = ClockFrame(kArea, At(0, 0)).size, big = ClockFrame(kArea, At(0, 0, true)).size;
  const struct {
    const char* name;
    const wchar_t* text;
    ClockLook look;
    bool large;
  } all[] = {{"plain", L"12:34", ClockLook::Plain, false}, {"soon", L"4:59", ClockLook::Soon, false},
             {"over", L"+0:42", ClockLook::Over, false}, {"flash", L"+0:42", ClockLook::Flash, false},
             {"long", L"+1:02:15", ClockLook::Over, false}, {"big-over", L"0:00", ClockLook::Over, true},
             {"big-flash", L"0:00", ClockLook::Flash, true}, {"big-soon", L"5:00", ClockLook::Soon, true}};
  for (const auto& a : all) {
    const NSSize s = a.large ? big : small;
    NSBitmapImageRep* b = Picture(s, a.text, a.look, -1);
    const long w = b.pixelsWide, h = b.pixelsHigh;
    // The text: what differs from the middle of the left edge. It has room on all sides and sits in
    // the middle.
    NSColor* back = [b colorAtX:6 y:h / 2];
    long l = w, r = -1, t = h, u = -1;
    for (long y = h / 10; y < h - h / 10; ++y)
      for (long x = h / 10; x < w - h / 10; ++x) {
        NSColor* c = [b colorAtX:x y:y];
        if (std::abs(c.greenComponent - back.greenComponent) < 0.3) continue;
        l = std::min(l, x), r = std::max(r, x), t = std::min(t, y), u = std::max(u, y);
      }
    const bool good = r > l && u > t && l > w / 40 && r < w - w / 40 && std::abs((l + r) / 2 - w / 2) < w / 30 &&
                      std::abs((t + u) / 2 - h / 2) < h / 25 && [b colorAtX:0 y:0].alphaComponent < 0.1 &&
                      back.alphaComponent > 0.9;
    printf("  %s  %s: text %ld..%ld of %ld, %ld..%ld of %ld\n", good ? "ok  " : "FAIL", a.name, l, r, w, t, u, h);
    if (!good) ++g_failures;
    if (!folder) continue;
    for (const double on : {1., 0.}) {
      NSData* png = [Picture(s, a.text, a.look, on) representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
      [png writeToFile:[NSString stringWithFormat:@"%s/clock-%s-%s.png", folder, a.name, on > 0 ? "light" : "dark"] atomically:YES];
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  @autoreleasepool {
    TestPlace();
    TestDrag();
    TestLooks(argc > 1 ? argv[1] : nullptr);
  }
  printf(g_failures ? "%d FAILED\n" : "all good\n", g_failures);
  return g_failures != 0;
}
