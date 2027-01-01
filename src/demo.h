// SPDX-License-Identifier: MIT
// The demo in Settings: how a button is pressed, and on a small screen what that does. Here is what happens
// when, and what the small screen shows as a list of simple shapes. Each system only has to paint those.
#pragma once
#include "settings.h"

#include <vector>

namespace demo {

// The small screen: everything on it is in these units, whatever its size.
constexpr float kW = 160, kH = 90;

// The presses that are no Gesture, as they have an effect of their own.
enum : int { kLight = G_COUNT, kHard, kLaserHold };

struct What {
  Model model = SPOTLIGHT_2;
  int press = -1;                          // a Gesture or one of the above, -1 = nothing to show
  KeyAction action = KeyAction::Default;   // for a Gesture
  Effect effect = Effect::None;            // for kLight and kHard
  bool after = false;                      // for a Gesture just made: effect is what highlight shows from now on
  uint16_t chord = 0;                      // for KeyAction::Custom
  explicit operator bool() const { return press >= 0; }
  bool operator==(const What& o) const {
    return model == o.model && press == o.press && action == o.action && effect == o.effect && after == o.after &&
           chord == o.chord;
  }
  bool operator!=(const What& o) const { return !(*this == o); }
};

struct Point {
  float x, y;
};

struct Shape {
  enum Kind {
    Box,     // a rectangle with the corner radius r
    Oval,    // the ellipse in the rectangle
    Line,    // through pts, round ends and corners, as thick as stroke
    Area,    // the polygon pts, filled
    Text,    // in the middle of the rectangle, as high as size; one line
    Dim,     // everything outside the rectangle with the corner radius r (r = half the width: a circle)
    Clip,    // until Unclip only what is inside the rectangle with the corner radius r (r = half the width: a circle)
    Unclip
  } kind = Box;
  float x = 0, y = 0, w = 0, h = 0, r = 0;
  uint32_t rgb = 0;
  float a = 1;          // 0..1
  float stroke = 0;     // Box and Oval: 0 = filled, else only an outline as thick as that
  std::vector<Point> pts;
  std::wstring text;
  float size = 0;
  bool bold = false;
};

struct Frame {
  LPARAM buttons = 0;           // BTN_* pressed in this moment
  float ring = -1;              // 0..1: a ring that spreads from the button just pressed, < 0 = none
  LPARAM ringAt = 0;            // that button
  float swayX = 0, swayY = 0;   // -1..1: how far the remote is moved
  bool upDown = false, around = false;  // moving it is the point: arrows beside the remote say so
  float buzz = 0;               // 0..1: how much it vibrates
  bool laser = false;           // the real laser of the remote is on
  std::vector<Shape> shapes;    // the small screen, from back to front, clipped to 0,0..kW,kH
};

double Length(const What& w, const Settings& s);  // ms, then it starts again
Frame At(const What& w, const Settings& s, double ms);
// From when to when it only shows what one press does, for after a real one.
struct Take {
  double from, to;
};
Take Once(const What& w, const Settings& s);
Frame Still(const What& w, const Settings& s);    // the moment that says most, for those who want no animations

// What a press is set to, as one plain picture that can be told apart when it is small. Empty for an
// effect (see Held) and for nothing at all: those have pictures of their own.
std::vector<Shape> Picture(const What& w, const Settings& s, bool dark = false);
bool OnDark(uint32_t ink, bool dark);  // whether a picture with that colour gets the dark paper: it has to be seen
constexpr uint32_t kDarkPaper = 0x3B434E, kLightPaper = 0xDFE5EC;
Effect Held(const What& w);  // the effect it is about, if any

std::wstring Title(const What& w);  // "Highlight, twice"
std::wstring Says(const What& w, const Settings& s);  // what happens, in a sentence
extern std::wstring (*KeyNames)(uint16_t chord);  // what an own key is called: ChordName, or what the settings window calls it

}  // namespace demo
