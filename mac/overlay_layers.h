// SPDX-License-Identifier: MIT
// What is inside the overlay windows: the Core Animation layers of the effects, and the little
// geometry they need. Knows no window, so it can be tested without showing anything.
// Everything is in points with y upwards, like NSScreen and NSEvent.mouseLocation: nothing has to
// be flipped. (Only CGEvent and IOKit count y downwards.)
#pragma once
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>

#include <memory>

#include "../src/overlay_look.h"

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
  // Instead of these two: the area from one corner to the other, in points from the lower left.
  void SetArea(double x0, double y0, double x1, double y1);
  void SetOpacity(float a) { root_.opacity = a; }
  void Shrunk();  // it is shown smaller than it is, in the presenter view

 private:
  void Build();
  void Place(const HoleShape& h);
  CALayer* root_;
  CALayer* tile_;
  CALayer* side_[4];
  id image_[2] = {nil, nil};  // CGImage, per shape
  ScreenBox screen_;
  OverlayParams look_;
  bool rect_ = false, built_ = false;
  id areaImage_ = nil;  // ... and of the last area
  HoleShape areaShape_;
};

// The laser dot or the tip of the pen: one small picture that is moved.
class DotLayer {
 public:
  DotLayer();
  CALayer* Root() const { return layer_; }
  void Set(bool pen, const ScreenBox& screen, const OverlayParams& look);  // does nothing if it is that already
  void MoveTo(double x, double y);
  void SetOpacity(float a) { layer_.opacity = a; }
  void Shrunk() { layer_.minificationFilter = kCAFilterTrilinear; }

 private:
  CALayer* layer_;
  ScreenBox screen_;
  OverlayParams look_;
  bool pen_ = false, built_ = false;
  int side_ = 0;
};

// The magnifier: shadow and rim, and in them a round window onto the picture of the screen. Following
// the pointer moves the layer and the part of the picture that shows. The GPU enlarges it, between
// pixels and beyond the edges of the screen just as the Windows version does.
class LensLayer {
 public:
  LensLayer();
  CALayer* Root() const { return root_; }
  void Set(const ScreenBox& screen, const OverlayParams& look);  // does nothing if it is that already
  void SetPicture(id surface);  // IOSurface or CGImage of the whole screen; nil lets go of it
  void MoveTo(double x, double y);
  void SetOpacity(float a) { root_.opacity = a; }
  void Shrunk() { root_.minificationFilter = kCAFilterTrilinear; }

 private:
  CALayer* root_;
  CALayer* disc_;
  ScreenBox screen_;
  OverlayParams look_;
  LensShape shape_;
  bool built_ = false;
};

// A part of the ink, in pixels from the upper left corner of the screen.
struct InkPiece {
  id image = nil;  // CGImage
  int x = 0, y = 0, w = 0, h = 0;
};

// What was drawn on one screen, in small tiles. Only the tiles that a new piece of a stroke touches are
// changed, so a frame costs the same however much has been drawn already.
class InkLayers {
 public:
  static constexpr int kTile = 256;
  InkLayers();
  CALayer* Root() const { return root_; }
  void Set(const ScreenBox& screen);  // an empty one
  void Line(double x0, double y0, double x1, double y1, double width, uint32_t rgb);  // points from the lower left
  void Show();  // what is new, once per frame
  void Same(const InkLayers& as);  // shows what those show, for the presenter view
  void Clear();
  bool Empty() const { return tiles_.empty(); }
  std::vector<InkPiece> Pieces() const;  // as shown
  void SetOpacity(float a) { root_.opacity = a; }

 private:
  struct Tile {
    std::vector<uint32_t> px;
    CALayer* layer = nil;
    bool changed = false;
  };
  CALayer* root_;
  ScreenBox screen_;
  int across_ = 0, down_ = 0;
  std::vector<std::unique_ptr<Tile>> tiles_;  // null: nothing there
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
