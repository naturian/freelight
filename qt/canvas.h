// SPDX-License-Identifier: MIT
// Linux: everything Freelight shows, as pixels, for X11 and KDE, which only give us a window to fill. (On GNOME our
// extension draws.) The same pixels as on Windows and the Mac, from src/look.h and src/overlay_look.h. It decides what is
// where, how it fades and when all is over, and says which part of which window has to be drawn again; how that
// gets onto the screen is up to X11Desktop and LayerDesktop. Knows neither of them, so it is tested without a screen.
//
// In use: tell it what is wanted (SetEffect, Toast ...), then once per frame of the screen, as long as Frame says so:
//   more = canvas.Frame(now, pointer);  for each place: show or hide its window (Shown), Paint what is in Damage.
#pragma once
#include <QtGui/QImage>
#include <QtGui/QRegion>

#include <memory>
#include <utility>

#include "../src/fades.h"
#include "../src/hand.h"
#include "../src/overlay_look.h"
#include "../src/platform.h"

class Canvas {
 public:
  struct Place {
    double x = 0, y = 0, w = 0, h = 0;  // on the map of the desktop, as in Desktop::Screens
    QSize size;                         // of the window in pixels
    double unit = 1;                    // pixels per unit of the settings: 1.5 at 150 %
    QRect area;                         // where the clock may be, in pixels: not below a panel. Empty: anywhere
    bool operator==(const Place& o) const {
      return x == o.x && y == o.y && w == o.w && h == o.h && size == o.size && unit == o.unit && area == o.area;
    }
  };
  using Point = Hand::Point;  // on the map

  // Other places: everything starts from the beginning, the ink is gone. The same ones: nothing happens.
  void SetPlaces(const std::vector<Place>& places);
  const std::vector<Place>& Places() const { return places_; }
  // live: the caller draws what is in the lens, see LensAt. Else it is a still picture, see WantsPicture.
  void SetLive(bool live) { live_ = live; }

  void SetLook(const OverlayParams& look);
  void SetEffect(Effect e) { effect_ = e; }
  void SetArea(Area a) { area_.Set(a); }  // see Platform
  void HideCursor(bool hide) { hide_ = hide; }
  void Toast(const std::wstring& text, double now, Point pointer);
  void ClearInk() { fades_.ClearInk(); }
  // For the ink alone, once more: draws nothing else, but otherwise does the same as the first one, so the line is the same.
  void SetInkOnly() { inkOnly_ = live_ = true; }
  bool HasInk() const { return fades_.HasInk() && !fades_.Clearing(); }
  void ShowClock(const ClockView& v, int place);
  void HideClock();

  // Where the pointer was since the last frame, so that fast strokes stay round.
  void Passed(Point p) {
    if (penDown_ && trail_.size() < 256) trail_.push_back(p);
  }
  // now: on any clock, in ms. stalled: the screen does not tick any more, go straight to the end of every fade. False: nothing
  // moves any more, and no further frame is needed until something changes.
  bool Frame(double now, Point pointer, bool stalled = false);
  // The effect has not come to rest yet, though the pointer may have: it needs further frames, even if this one has changed no pixel.
  bool Settling() const { return hand_.Settling(); }
  Point At() const { return hand_.At(); }  // where the effect is: the pointer without the tremble

  // After a frame.
  bool Shown(size_t place) const { return fades_.Shown(place) || clock_.on == int(place) || shown_.to == int(place); }
  QRegion Damage(size_t place) const { return damage_[place]; }  // since the frame before, in pixels of the window
  // Draws this part into out, which is where its upper left corner goes; stride in pixels. Premultiplied 0xAARRGGBB.
  void Paint(size_t place, const QRect& part, uint32_t* out, int stride) const;
  bool PointerHidden() const { return hidden_; }

  // The magnifier with a still picture. After a frame: is a new one needed, and of which place? Take it without our own window, then
  // call PictureCame, a null one if it did not work, and go on with the next frame. It lives only as long as the lens.
  bool WantsPicture(int* place, int* number);
  void RefreshLens() { wish_.Refresh(); }
  void PictureCame(int number, const QImage& picture);  // of the whole place, in any size

  // The live one: where the lens is on this place, or false. Paint has drawn the rim and a white plate.
  struct LensView {
    double x = 0, y = 0;  // its middle, in pixels of the window
    LensShape shape;
    double zoom = 1;
    float opacity = 0;
  };
  bool LensAt(size_t place, LensView* v) const;

  // The effects once more, smaller, on another place: on the slide in the presenter view. Without the message and the clock.
  // Before a frame; from the next one on it is shown while there is something on `from`. Paint draws it, too.
  struct Copy {
    int from = -1, to = -1;
    QRect part, at;  // what of `from`, and where that goes on `to`, both in pixels
    bool operator==(const Copy& o) const { return from == o.from && to == o.to && part == o.part && at == o.at; }
  };
  void SetCopy(const Copy& c) { copy_ = c; }
  bool Copied(size_t to, Copy* c) const {
    if (shown_.to != int(to)) return false;
    return *c = shown_, true;
  }

  // The clock is dragged with the mouse: Grab when the button goes down on it, Drop when it is let go of. True: it is somewhere else
  // now, x and y as in ClockView.
  QRect ClockOn(size_t place) const { return clock_.on == int(place) ? clock_.at : QRect(); }
  bool GrabClock(Point p);
  void DragClock(Point p);
  bool DropClock(int* x, int* y);

  // Back to the nearest point of this place. False: it is there already, or there is no such place.
  bool KeepOn(int place, Point* p) const;
  int PlaceAt(Point p) const;  // the nearest one, if it is on none; -1 without any

 private:
  struct Img {
    int w = 0, h = 0;
    std::vector<uint32_t> px;
  };
  // What is on a place, to see what has changed.
  struct Seen {
    float dim = 0, lens = 0, dot = 0, toast = 0, ink = 0;
    QRect hole, lensAt, dotAt, toastAt, clockAt;
    int lensNumber = 0, dotKind = 0, toastNumber = 0, clockNumber = 0;
  };
  struct Sheet {  // the ink of one place, in tiles that are made when they are drawn on
    int across = 0;
    std::vector<std::unique_ptr<Img>> tiles;
  };
  static constexpr int kTile = 256;

  Point Within(size_t place, Point p) const;
  QPoint Pixel(size_t place, Point p) const;
  void Draw(const std::vector<Point>& way, Point p, int at);
  void InkLine(PenStroke::Point a, PenStroke::Point b);
  void DropSheets();
  const Img& Hole(size_t place) const;
  const Img& AreaTile(const HoleShape& h) const;
  const Img& Dot(size_t place) const;
  const Img& Rim(size_t place) const;
  Seen Look(size_t place) const;
  void PaintEffects(size_t place, const Seen& s, const QRect& part, uint32_t* out, int stride) const;
  void PaintCopy(const QRect& part, uint32_t* out, int stride) const;
  void PaintLens(size_t place, const QRect& part, uint32_t* out, int stride) const;

  std::vector<Place> places_;
  OverlayParams look_;
  Effect effect_ = Effect::None;
  bool live_ = false, inkOnly_ = false, hide_ = false, hidden_ = false;
  bool rect_ = false, pen_ = false;  // remembered shapes while they fade out
  Fades fades_;
  Hand hand_;
  AreaCorners area_;
  std::vector<HoleShape> drawn_;  // of each place: an area of this size. halfW = 0: the usual shape
  std::vector<QPoint> holeAt_;  // a place that the pointer has left fades out as it was
  QPoint lensAt_, dotAt_;
  std::vector<Seen> seen_;
  std::vector<QRegion> damage_, inked_;
  std::vector<Sheet> sheets_;
  Copy copy_, shown_;  // as told, and as of the last frame; to = -1: none
  mutable std::vector<uint32_t> large_;
  bool all_ = true;  // everything has to be drawn again

  PenStroke stroke_;
  bool penDown_ = false;
  std::vector<Point> trail_;
  Point penAt_, penInk_;  // when it was last down: the pointer, and the end of the line

  PictureWish wish_;
  bool ask_ = false;
  int asked_ = -1, lensNumber_ = 0;
  QImage picture_;

  QImage toast_;
  QRect toastAt_;
  int toastNumber_ = 0;
  struct {
    int on = -1;
    ClockView view;
    QImage image;
    QRect at, area, before;
    int number = 0;
    bool moving = false;
    QPoint grabbed;
  } clock_;

  // Drawn once for each size.
  struct Cache {
    Img img;
    double unit = 0;
    int kind = -1;
  };
  mutable Cache hole_, dot_, frame_;
  mutable Img areaImg_;
  mutable HoleShape areaShape_;
};
