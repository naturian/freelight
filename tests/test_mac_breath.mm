// SPDX-License-Identifier: MIT
// macOS: the picture of the breathing exercise. Opens no window. With a folder as argument it also
// writes some pictures there.
#include <cstdio>

#import "../mac/breath_mac.h"

static int Blue(double ms, const char* folder) {  // from the middle to the right, as far as the circle goes
  NSBitmapImageRep* b = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
                                                                pixelsWide:breath::kW
                                                                pixelsHigh:breath::kH
                                                             bitsPerSample:8
                                                           samplesPerPixel:4
                                                                  hasAlpha:YES
                                                                  isPlanar:NO
                                                            colorSpaceName:NSCalibratedRGBColorSpace
                                                               bytesPerRow:0
                                                              bitsPerPixel:0];
  [NSGraphicsContext saveGraphicsState];
  // As in a flipped view.
  NSGraphicsContext* c = [NSGraphicsContext graphicsContextWithBitmapImageRep:b];
  NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:c.CGContext flipped:YES];
  CGContextTranslateCTM(c.CGContext, 0, breath::kH);
  CGContextScaleCTM(c.CGContext, 1, -1);
  DrawBreath(ms, false);
  [NSGraphicsContext restoreGraphicsState];
  if (folder)
    [[b representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
        writeToFile:[NSString stringWithFormat:@"%s/breath-%d.png", folder, int(ms)] atomically:YES];
  int x = int(breath::kMidX) + 60;
  while (x < breath::kW && [b colorAtX:x y:long(breath::kMidY)].redComponent < 0.45) ++x;
  return x - int(breath::kMidX);
}

int main(int argc, char** argv) {
  @autoreleasepool {
    g_german = 1;
    const char* folder = argc > 1 ? argv[1] : nullptr;
    const int ready = Blue(2000, folder), in = Blue(9500, folder), full = Blue(11850, folder), out = Blue(21500, folder);
    const bool good = std::abs(ready - 75) <= 2 && std::abs(in - 112) <= 3 && std::abs(full - 142) <= 3 && std::abs(out - 75) <= 3;
    printf("  %s  the circle grows and shrinks: %d %d %d %d\n%s\n", good ? "ok  " : "FAIL", ready, in, full, out, good ? "PASSED" : "FAILED");
    return good ? 0 : 1;
  }
}
