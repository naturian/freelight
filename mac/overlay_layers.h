// SPDX-License-Identifier: MIT
// What is inside the overlay windows: the Core Animation layers of the effects, and the little
// geometry they need. Knows no window, so it can be tested without showing anything.
// Everything is in points with y upwards, like NSScreen and NSEvent.mouseLocation: nothing has to
// be flipped. (Only CGEvent and IOKit count y downwards.)
#pragma once
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>

#include "../src/look.h"

struct ScreenBox {
  double x = 0, y = 0, w = 0, h = 0;  // in the common space of all screens
  double scale = 1;                   // pixels per point: 1, or 2 on Retina
  bool operator==(const ScreenBox& o) const {
    return x == o.x && y == o.y && w == o.w && h == o.h && scale == o.scale;
  }
};

// The screen with this point, else the nearest one; -1 if there is none.
int ScreenAt(const std::vector<ScreenBox>& screens, double x, double y);

// To the nearest edge between two pixels, so that nothing moved there gets blurred.
double SnapToPixel(double v, double scale);

// Core Animation fades and slides every change by itself, which would make the circle lag.
// While one of these lives, changes take effect at once and all together.
struct NoAnimation {
  NoAnimation() {
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
  }
  ~NoAnimation() { [CATransaction commit]; }
  NoAnimation(const NoAnimation&) = delete;
  NoAnimation& operator=(const NoAnimation&) = delete;
};

// The dimmed screen with a clear, soft-edged hole. The hole is a prerendered tile, the same pixels
// as on Windows, with four plain dark areas around it. They hang on one layer: following the
// pointer changes one position, and the GPU does the rest.
class DimLayers {
 public:
  DimLayers();
  CALayer* Root() const { return root_; }
  void Set(const ScreenBox& screen, const OverlayParams& look);
  void SetShape(bool rect);           // spotlight or squarelight
  void MoveTo(double x, double y);    // the middle of the hole, in points from the lower left
  void SetOpacity(float a) { root_.opacity = a; }

 private:
  void Build();
  CALayer* root_;
  CALayer* tile_;
  CALayer* side_[4];
  id image_[2] = {nil, nil};  // CGImage, per shape
  ScreenBox screen_;
  OverlayParams look_;
  bool rect_ = false, built_ = false;
};

// The short message low on the screen.
class ToastLayer {
 public:
  ToastLayer();
  CALayer* Root() const { return layer_; }
  void Set(NSString* text, const ScreenBox& screen);  // draws and places it
  void SetOpacity(float a) { layer_.opacity = a; }

 private:
  CALayer* layer_;
};
