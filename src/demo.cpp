// SPDX-License-Identifier: MIT
#include "demo.h"

namespace demo {
std::wstring (*KeyNames)(uint16_t) = ChordName;

namespace {

constexpr uint32_t kPaper = 0xFFFFFF, kInk = 0xC6CDD6, kTitle = 0x3B4757, kNight = 0x15181C;
constexpr int kSlides = 9, kHere = 5;  // the show, and the slide it is on
constexpr double kLead = 500;          // before the first press
constexpr double kTurn = 380;          // a slide turns
constexpr double kReport = 450;        // a button counts as held after this
constexpr double kFade = 180;          // from the end of the demo to its beginning
constexpr float kPi = 3.14159265f;

float Ramp(double ms, double from, double len) { return Clamp(float((ms - from) / len), 0.f, 1.f); }
float Ease(float t) { return t * t * (3 - 2 * t); }
float Mix(float a, float b, float t) { return a + (b - a) * t; }

// Default, put as what it is. Starting and ending in turns stays Default.
KeyAction Meaning(const What& w) {
  if (w.action != KeyAction::Default) return w.action;
  switch (w.press) {
    case G_TAP: return KeyAction::MouseClick;
    case G_BACK: return KeyAction::PreviousSlide;
    case G_NEXT: return KeyAction::NextSlide;
    case G_ACTION: return KeyAction::Default;
    default: return KeyAction::Nothing;
  }
}

// Twice, and nothing is set for that: then it counts as two single presses.
bool CountsAsTwo(const What& w) {
  return w.action == KeyAction::Default && (w.press == G_TAP2 || w.press == G_BACK2 || w.press == G_NEXT2);
}

What Single(const What& w, const Settings& s) {
  What one = w;
  one.press = w.press - 1;
  one.action = s.keys[w.model].act[one.press];
  one.chord = one.action == KeyAction::Custom ? s.keys[w.model].chord[one.press] : uint16_t(0);
  return one;
}

// What happens on the small screen.
KeyAction Does(const What& w, const Settings& s) {
  if (!CountsAsTwo(w)) return Meaning(w);
  const KeyAction a = Meaning(Single(w, s));
  // The second press takes back what the first one did.
  return a == KeyAction::Breathe || HoldEffect(a) != Effect::None ? KeyAction::Nothing : a;
}

Effect AfterThat(Effect light) {  // KeyAction::NextEffect
  const int i = light == Effect::None ? 0 : int(light) - 1;
  return Effect((i + 1) % 5 + 1);
}

// The effect that is seen while highlight is held.
Effect Shown(const What& w, const Settings& s) {
  if (w.press == kLight || w.press == kHard) return w.effect;
  if (w.press >= G_COUNT) return Effect::None;
  if (w.after) return w.effect;
  const Effect light = s.keys[w.model].light;
  if (CountsAsTwo(w))
    return Single(w, s).action == KeyAction::NextEffect ? AfterThat(AfterThat(light)) : Effect::None;
  return w.action == KeyAction::NextEffect ? AfterThat(light) : HoldEffect(w.action);
}

// The remote's own laser instead: while action is held.
bool RealLaser(const What& w) { return w.press == kLaserHold; }

// ---------------------------------------------------------------- when
struct Beat {
  double on, off;
  LPARAM button;
};

struct Plan {
  std::vector<Beat> beats;
  std::vector<double> hits;     // when it takes effect
  double from = -1, to = -1;    // something goes on for as long as a button is held
  double length = 0, still = 0;
};

LPARAM ButtonOf(int press) {
  switch (press) {
    case G_TAP:
    case G_TAP2: return BTN_TAP;
    case G_BACK:
    case G_BACK2: return BTN_BACK;
    case G_BACK_HOLD: return BTN_BACK_HOLD;
    case G_NEXT:
    case G_NEXT2: return BTN_NEXT;
    case G_NEXT_HOLD: return BTN_NEXT_HOLD;
    case G_ACTION: return BTN_ACTION_SHORT;
    case kLight: return BTN_SOFT;
    case kHard: return BTN_HARD;
    default: return BTN_ACTION;
  }
}

bool Twice(int press) {
  return press == G_TAP2 || press == G_BACK2 || press == G_NEXT2 || press == G_ACTION2;
}

Plan MakePlan(const What& w, const Settings& s) {
  Plan p;
  const LPARAM button = ButtonOf(w.press);
  auto held = [&](double from, double len, LPARAM b, double after) {
    p.beats.push_back({from, from + len, b});
    p.from = from + after;
    p.to = from + len;
  };
  if (w.press >= G_COUNT) {
    const bool nothing = !RealLaser(w) && w.effect == Effect::None;
    if (w.press == kHard) p.beats.push_back({kLead - 150, kLead, BTN_SOFT});  // on the way down
    held(kLead, nothing ? 1300 : 3700, button, 120);
    p.length = p.to + 700;
    p.still = p.from + (nothing ? 300 : w.effect == Effect::Magnifier ? 2500 : 1300);
    return p;
  }
  // One press as this gesture has it, starting at t.
  auto press = [&](double t) {
    if (IsHold(w.press)) {
      p.beats.push_back({t, t + 900, button});
      p.hits.push_back(t + kReport);
    } else if (Twice(w.press)) {
      p.beats.push_back({t, t + 130, button});
      p.beats.push_back({t + 290, t + 420, button});
      p.hits.push_back(t + 420);
    } else {
      p.beats.push_back({t, t + 170, button});
      p.hits.push_back(t + 170);
    }
  };
  const KeyAction a = Does(w, s);
  if (CountsAsTwo(w)) {
    for (double t : {kLead, kLead + 330}) {
      p.beats.push_back({t, t + 150, button});
      p.hits.push_back(t + 150);
    }
    p.length = p.hits[1] + (a == KeyAction::RestartTimer ? 3100 : 1900);
    const Effect next = Shown(w, s);
    if (next != Effect::None) {
      held(p.hits[1] + 800, 2900, BTN_SOFT, 120);
      p.length = p.to + 700;
    }
    switch (a) {
      case KeyAction::NextEffect: p.still = p.from + (next == Effect::Magnifier ? 2500 : 1300); break;
      case KeyAction::BlackScreen:
      case KeyAction::WhiteScreen: p.still = p.hits[1] + 400; break;  // the slide is back
      case KeyAction::StartShow:
      case KeyAction::ContinueShow:
      case KeyAction::EndShow: p.still = p.hits[0] + 190; break;
      case KeyAction::ClearDrawing: p.still = p.hits[0] + 150; break;
      default: p.still = p.hits[1] + 90; break;
    }
    return p;
  }
  const bool volume = a == KeyAction::VolumeUp || a == KeyAction::VolumeDown;
  if (IsMove(a)) {
    held(kLead, 3900, button, kReport);
    p.length = p.to + 900;
    p.still = p.from + (p.to - p.from) * 0.3;
  } else if (IsHold(w.press) && (volume || a == KeyAction::PageBack || a == KeyAction::PageForward)) {
    held(kLead, 2600, button, kReport);  // again and again until it is let go
    for (double t = p.from; t < p.to; t += volume ? 220 : 480) p.hits.push_back(t);
    p.length = p.to + 1100;
    p.still = p.hits[2] + kTurn * 0.45;
  } else if (Shown(w, s) != Effect::None) {
    press(kLead);
    held(p.hits[0] + 800, 2900, BTN_SOFT, 120);
    p.length = p.to + 700;
    p.still = p.from + (Shown(w, s) == Effect::Magnifier ? 2500 : 1300);
  } else if (a == KeyAction::Default || a == KeyAction::BlackScreen || a == KeyAction::WhiteScreen ||
             a == KeyAction::Mute || a == KeyAction::PlayPause) {  // on and off again
    press(kLead);
    press(p.hits[0] + 1700);
    p.length = p.hits[1] + 1300;
    p.still = p.hits[0] + (a == KeyAction::Default ? 190 : 900);
  } else {
    press(kLead);
    const double hit = p.hits[0];
    p.length = hit + (a == KeyAction::Breathe ? 5200 : a == KeyAction::RestartTimer ? 3100 : 1900);
    switch (a) {
      case KeyAction::PreviousSlide:
      case KeyAction::NextSlide: p.still = hit + kTurn * 0.45; break;
      case KeyAction::StartShow:
      case KeyAction::ContinueShow:
      case KeyAction::EndShow: p.still = hit + 190; break;
      case KeyAction::MouseClick:
      case KeyAction::Custom: p.still = hit + 90; break;
      case KeyAction::ClearDrawing: p.still = hit + 150; break;
      case KeyAction::RestartTimer: p.still = hit + 90; break;
      case KeyAction::Breathe: p.still = hit + 560; break;
      default: p.still = hit + 900; break;
    }
  }
  return p;
}

// ---------------------------------------------------------------- what is on the screen
float PenWidth(const Settings& s) { return 1.5f + s.penWidth / 5.f; }

int Luma(uint32_t rgb) { return int((rgb >> 16 & 255) * 299 + (rgb >> 8 & 255) * 587 + (rgb & 255) * 114) / 1000; }
bool Pale(uint32_t rgb) { return Luma(rgb) > 190; }  // hard to see on a white slide

struct Scene {
  std::vector<Shape>& out;
  float ox = 0, oy = 0, k = 1;  // where the next shapes go, and how large

  Shape& Add(Shape::Kind kind, float x, float y, float w, float h, uint32_t rgb, float a) {
    Shape s;
    s.kind = kind;
    s.x = ox + x * k;
    s.y = oy + y * k;
    s.w = w * k;
    s.h = h * k;
    s.rgb = rgb;
    s.a = a;
    out.push_back(std::move(s));
    return out.back();
  }
  Shape& Box(float x, float y, float w, float h, uint32_t rgb, float r = 0, float a = 1) {
    Shape& s = Add(Shape::Box, x, y, w, h, rgb, a);
    s.r = r * k;
    return s;
  }
  Shape& Oval(float cx, float cy, float r, uint32_t rgb, float a = 1) {
    return Add(Shape::Oval, cx - r, cy - r, 2 * r, 2 * r, rgb, a);
  }
  void Path(Shape::Kind kind, const std::vector<Point>& pts, uint32_t rgb, float stroke, float a = 1) {
    Shape& s = Add(kind, 0, 0, 0, 0, rgb, a);
    s.stroke = stroke * k;
    for (const Point& p : pts) s.pts.push_back({ox + p.x * k, oy + p.y * k});
  }
  void Ink(const std::vector<Point>& pts, const Settings& s, float a) {
    if (a <= 0) return;
    if (Pale(s.penColor)) Path(Shape::Line, pts, kTitle, PenWidth(s) + 1.8f, 0.6f * a);
    Path(Shape::Line, pts, s.penColor, PenWidth(s), a);
  }
  void Text(const std::wstring& t, float x, float y, float w, float h, float size, uint32_t rgb, bool bold = false,
            float a = 1) {
    Shape& s = Add(Shape::Text, x, y, w, h, rgb, a);
    s.text = t;
    s.size = size * k;
    s.bold = bold;
  }
  void At(float x, float y, float scale) { ox = x; oy = y; k = scale; }

  void Slide(int n) {
    static const uint32_t kColours[] = {0x2F80ED, 0xE8833A, 0x2FA86B};
    const uint32_t c = kColours[n % 3];
    Box(0, 0, kW, kH, kPaper);
    Box(12, 11, 58, 8, kTitle, 2);
    for (int i = 0; i < 4; ++i) Box(12, 32 + 11.f * i, i == 3 ? 34.f : i == 1 ? 60.f : 54.f, 4, kInk, 2);
    if (n % 3 == 0) {  // a chart
      static const float kBars[] = {18, 30, 24, 42};
      for (int i = 0; i < 4; ++i) Box(90 + 14.f * i, 72 - kBars[i], 9, kBars[i], c, 1.5f, i == 3 ? 1.f : 0.55f);
      Box(86, 73, 60, 1.5f, kInk);
    } else if (n % 3 == 1) {  // a picture
      Box(86, 28, 60, 46, 0xD6E8FB, 3);
      Oval(130, 40, 6, 0xF7C948);
      Path(Shape::Area, {{88, 74}, {106, 46}, {118, 62}, {126, 53}, {144, 74}}, c, 0);
    } else {  // a ring
      Oval(116, 51, 18, c, 0.35f).stroke = 9;
      Shape& part = Oval(116, 51, 5, c);
      part.stroke = 0;
    }
    Text(std::to_wstring(n), 136, 76, 20, 12, 10, 0x5A6472);
  }
  // The slides side by side; pos = the one on the screen.
  void Slides(float pos) {
    const int i = int(std::floor(pos));
    const float f = pos - float(i);
    At(-kW * f, 0, 1);
    Slide(i);
    if (f > 0.001f) {
      At(kW * (1 - f), 0, 1);
      Slide(i + 1);
    }
    At(0, 0, 1);
  }
  // The program the slides are made in; full = how far one of them fills the screen by now.
  void Program(int chosen, int shown, float full) {
    At(0, 0, 1);
    Box(0, 0, kW, kH, 0xE3E7EC);
    Box(0, 0, kW, 9, 0x66717F);
    for (int i = 0; i < 3; ++i) Oval(6 + 6.f * i, 4.5f, 1.4f, 0xFFFFFF, 0.7f);
    for (int i = 0; i < 4; ++i) {
      const float y = 14 + 18.5f * i;
      if (i + 1 == chosen) Box(3.5f, y - 1.5f, 27, 16.5f, 0x2F80ED, 2);
      At(5, y, 24 / kW);
      Slide(i + 1);
      At(0, 0, 1);
    }
    At(Mix(36, 0, full), Mix(16, 0, full), Mix(118 / kW, 1, full));
    Slide(full > 0 ? shown : chosen);
    At(0, 0, 1);
  }
  void Pointer(float x, float y) {
    const std::vector<Point> p = {{x, y}, {x, y + 15}, {x + 3.6f, y + 11.8f}, {x + 6.2f, y + 17.4f},
                                  {x + 9, y + 16.1f}, {x + 6.5f, y + 10.7f}, {x + 11.2f, y + 10.4f}, {x, y}};
    Path(Shape::Area, p, 0xFFFFFF, 0);
    Path(Shape::Line, p, 0x1B1B1B, 1.2f);
  }
  void Toast(const std::wstring& t, float a) {
    const float w = 18 + 6.4f * float(t.size());
    Box((kW - w) / 2, 68, w, 17, kNight, 8.5f, 0.85f * a);
    Text(t, (kW - w) / 2, 68, w, 17, 11, 0xFFFFFF, false, a);
  }
  void Volume(float level, bool mute) {
    Box(26, 60, 108, 21, kNight, 10.5f, 0.92f);
    const uint32_t c = 0xFFFFFF;
    Box(36, 68, 4, 5, c, 0.5f);
    Path(Shape::Area, {{39, 68}, {45, 63.5f}, {45, 77.5f}, {39, 73}}, c, 0);
    if (mute) {
      Path(Shape::Line, {{49, 67.5f}, {55, 73.5f}}, c, 1.5f);
      Path(Shape::Line, {{55, 67.5f}, {49, 73.5f}}, c, 1.5f);
    } else {
      Path(Shape::Line, {{48.5f, 68}, {49.8f, 70.5f}, {48.5f, 73}}, c, 1.5f);
      if (level > 0.5f) Path(Shape::Line, {{52, 65.5f}, {54.5f, 70.5f}, {52, 75.5f}}, c, 1.5f);
    }
    Box(62, 69, 62, 3, 0x5C636C, 1.5f);
    if (level > 0.03f) Box(62, 69, 62 * level, 3, mute ? 0x8A94A1 : 0x4DA3FF, 1.5f);
  }
  void Video(double at, bool plays, float sign) {
    const float p = std::fmod(float(at) / 9000.f + 0.25f, 1.f);
    Box(0, 0, kW, kH, 0x24364B);
    Oval(24 + 110 * p, 34 - 14 * std::sin(p * kPi), 8, 0xF7C948);
    Path(Shape::Area, {{0, 78}, {38, 42}, {64, 64}, {98, 34}, {160, 78}}, 0x3F6D8F, 0);
    Box(0, 76, kW, 14, kNight);
    Box(10, 82, 140, 2.5f, 0x5C636C, 1.2f);
    Box(10, 82, 140 * p, 2.5f, 0xE5484D, 1.2f);
    if (sign <= 0) return;
    Oval(80, 42, 17, kNight, 0.75f * sign);
    if (plays) {
      Box(73.5f, 34, 4.5f, 16, 0xFFFFFF, 1, sign);
      Box(82, 34, 4.5f, 16, 0xFFFFFF, 1, sign);
    } else {
      Path(Shape::Area, {{75, 33}, {75, 51}, {90, 42}}, 0xFFFFFF, 0, sign);
    }
  }
  // A long page, rolled down by that much.
  void Page(float down) {
    Box(0, 0, kW, kH, 0xDCE1E7);
    At(0, -down, 1);
    Box(26, 8, 104, 236, kPaper, 2);
    for (int part = 0; part < 3; ++part) {
      const float y = 18 + 74.f * part;
      Box(36, y, 48, 7, kTitle, 2);
      for (int i = 0; i < 3; ++i) Box(36, y + 14 + 9.f * i, i == 2 ? 52.f : 84.f, 4, kInk, 2);
      Box(36, y + 42, 84, 22, part == 0 ? 0x9CC4F7 : part == 1 ? 0xF5C29E : 0x9AD8B8, 2);
    }
    At(0, 0, 1);
    Box(150, 4, 4, 82, 0xC3CAD3, 2);
    Box(150, 4 + down / 252 * 82, 4, 29, 0x7C8794, 2);
  }
  void Keys(const std::wstring& chord, bool pressed) {
    std::vector<std::wstring> caps;
    for (size_t i = 0;;) {
      const size_t j = chord.find(L" + ", i);
      caps.push_back(chord.substr(i, j == std::wstring::npos ? j : j - i));
      if (j == std::wstring::npos) break;
      i = j + 3;
    }
    float total = -6;
    auto width = [](const std::wstring& c) { return std::max(26.f, 12 + 6.4f * float(c.size())); };
    for (const auto& c : caps) total += width(c) + 6;
    const float scale = std::min(1.f, 148 / total);
    At((kW - total * scale) / 2, 45 - 14 * scale, scale);
    float x = 0;
    const float dy = pressed ? 2.5f : 0;
    for (const auto& c : caps) {
      const float w = width(c);
      Box(x, 3, w, 27, 0x7C8794, 5);
      Box(x, dy, w, 26, 0xF4F6F8, 5);
      Box(x, dy, w, 26, 0x7C8794, 5).stroke = 1;
      Text(c, x, dy, w, 26, 11, kTitle, true);
      x += w + 6;
    }
    At(0, 0, 1);
  }
};

// ---------------------------------------------------------------- effects
// Where it points while a button is held, and with it the remote: -1..1.
Point Aim(double held) {
  const float t = float(std::max(0.0, held)) / 1000.f;
  return {std::sin(t * 1.9f), std::sin(t * 2.9f)};
}
Point OnScreen(Point aim) { return {kW / 2 + aim.x * 42, kH / 2 + aim.y * 20}; }

// The magnifier goes along a line of text and on to the ring: there is nothing to enlarge in between.
Point AimToRead(double held) {
  const float t = float(std::max(0.0, held));
  const float line = Mix(24, 58, Ease(Ramp(t, 0, 1400))), over = Ease(Ramp(t, 1500, 500)), round = Ramp(t, 2000, 1700) * 2 * kPi;
  const Point p{Mix(line, 116, over) + 9 * std::sin(round), Mix(41, 51, over) + 5 * std::sin(round * 2)};
  return {(p.x - kW / 2) / 42, (p.y - kH / 2) / 20};
}

std::vector<Point> Drawn(double held) {
  std::vector<Point> pts;
  for (double t = 0; t < held; t += 40) pts.push_back(OnScreen(Aim(t)));
  pts.push_back(OnScreen(Aim(held)));
  return pts;
}

// Pixels of the settings are those of a screen with 1080 lines; a little larger here, to be seen.
constexpr float kPixel = kH / 1080;
float Seen(int pixels, float larger) { return std::min(pixels * kPixel * larger, std::max(36.f, pixels * kPixel)); }

// As OutlineFor, of which the corners are too fine here.
struct Half {
  float w, h, r;
};
Half HalfFor(int form, int ratio, float size) {
  if (form != int(Form::Angular)) return {size, size, size};
  const float wide = std::sqrt(float(ratio) / 10.f);
  return {size * wide, size / wide, 2.5f};
}

void ShowEffect(Scene& c, Effect e, const Settings& s, double held, Point p) {
  if (e == Effect::Spotlight || e == Effect::Squarelight) {
    const bool spot = e == Effect::Spotlight, round = spot && s.spotForm == int(Form::Round);
    const float wide = Seen(s.squareWidth / 2, 1.4f);
    const auto [w, h, r] = spot ? HalfFor(s.spotForm, s.spotRatio, Seen(s.spotRadius, 1.4f)) : Half{wide, wide * 0.5625f, 1.5f};
    const float soft = std::min(w, h) * s.softness / 100.f * (spot ? 0.45f : 0.35f);
    // The soft edge: several times a little darker.
    const int n = soft < 0.4f ? 1 : 6;
    const float a = 1 - std::pow(1 - s.dimPercent / 100.f, 1.f / n);
    for (int i = 0; i < n; ++i) {
      const float d = n == 1 ? 0 : soft * (float(i) / (n - 1) - 0.5f);
      c.Add(Shape::Dim, p.x - w - d, p.y - h - d, 2 * (w + d), 2 * (h + d), 0x000000, a).r = round ? w + d : r + soft / 2;
    }
  } else if (e == Effect::Magnifier) {
    const auto [w, h, r] = HalfFor(s.lensForm, s.lensRatio, Seen(s.lensRadius, 1.7f));
    const float z = s.zoomTenths / 10.f;
    c.Add(Shape::Clip, p.x - w, p.y - h, 2 * w, 2 * h, 0, 1).r = r;
    c.At(p.x - p.x * z, p.y - p.y * z, z);
    c.Slide(kHere);
    c.At(0, 0, 1);
    c.Add(Shape::Unclip, 0, 0, 0, 0, 0, 1);
    Shape& ring = c.Add(Shape::Box, p.x - w, p.y - h, 2 * w, 2 * h, kTitle, 1);
    ring.r = r, ring.stroke = 1.8f;
  } else if (e == Effect::Laser) {
    const float r = 1.6f + s.laserSize / 8.f;
    if (Pale(s.laserColor)) c.Oval(p.x, p.y, r + 1, kTitle, 0.6f);
    c.Oval(p.x, p.y, r * 2, Pale(s.laserColor) ? kTitle : s.laserColor, 0.3f);
    c.Oval(p.x, p.y, r, s.laserColor);
  } else if (e == Effect::Draw) {
    c.Ink(Drawn(held), s, 1);
  }
}

std::wstring Clock(int seconds) {
  const std::wstring s = std::to_wstring(seconds % 60);
  return std::to_wstring(seconds / 60) + (s.size() < 2 ? L":0" : L":") + s;
}

// still = the one picture for those who see no animation: the toast stays.
Frame Draw(const What& w, const Settings& s, double ms, bool still) {
  Frame f;
  if (!w) return f;
  const Plan p = MakePlan(w, s);
  ms = std::fmod(std::max(0.0, ms), p.length);
  for (const Beat& b : p.beats) {
    if (ms >= b.on && ms < b.off) f.buttons |= b.button;
    if (ms >= b.on && ms < b.on + 450) {
      f.ring = float((ms - b.on) / 450);
      f.ringAt = b.button;
    }
  }
  Scene c{f.shapes};
  // How often it has taken effect by now, and how long ago the last time was.
  int hits = 0;
  double since = -1;
  for (double h : p.hits)
    if (ms >= h) {
      ++hits;
      since = ms - h;
    }
  const double held = p.from < 0 || ms < p.from ? -1 : std::min(ms, p.to) - p.from;
  const bool holding = held >= 0 && ms < p.to;
  const float letGo = p.to < 0 ? 0 : 1 - Ease(Ramp(ms, p.to, 350));  // the hand goes back to where it was
  const Effect effect = Shown(w, s);
  const KeyAction a = w.press < G_COUNT ? Does(w, s) : KeyAction::Nothing;
  const bool laser = RealLaser(w);
  auto buzz = [&](double at) {
    if (ms >= at && ms < at + 170) f.buzz = 1;
  };

  if (effect != Effect::None || laser) {
    c.Slide(kHere);
    if (held >= 0) {
      const Point aim = effect == Effect::Magnifier && !laser ? AimToRead(held) : Aim(held), at = OnScreen(aim);
      f.swayX = aim.x * letGo;
      f.swayY = aim.y * letGo;
      if (laser) {
        f.laser = holding;
        if (holding) {
          c.Oval(at.x, at.y, 4, 0xFF2020, 0.3f);
          c.Oval(at.x, at.y, 1.8f, 0xFF2020);
        }
      } else if (holding || effect == Effect::Draw || s.freeze || (effect == Effect::Squarelight && s.squareDraw)) {  // what is drawn stays
        ShowEffect(c, effect, s, held, at);
      }
    }
    if (w.press < G_COUNT && hits) c.Toast(EffectName(effect), still ? 1 : 1 - Ramp(since, 1500, 250));
  } else if (IsMove(a)) {
    // Up and down, or around: from 0 to one side, then some of the way back.
    const float u = held < 0 ? 0 : float(held / (p.to - p.from));
    const float way = u < 0.55f ? Ease(u / 0.55f) : 1 - 0.6f * Ease((u - 0.55f) / 0.45f);
    f.upDown = true;
    f.around = a == KeyAction::MovePan;
    if (a == KeyAction::MoveScroll) {
      c.Page(150 * way);
      f.swayY = way * letGo;
    } else if (a == KeyAction::MoveVolume) {
      c.Slide(kHere);
      if (held >= 0) c.Volume(0.35f + 0.5f * way, false);
      f.swayY = -way * letGo;
    } else {
      const float x = std::sin(u * 2 * kPi) * (1 - 0.2f * u), y = std::sin(u * 3 * kPi) * 0.8f;
      c.At(-kW / 2 + x * 62, -kH / 2 + y * 34, 2);
      c.Slide(kHere);
      c.At(0, 0, 1);
      f.swayX = x * letGo;
      f.swayY = y * letGo;
    }
  } else {
    const bool two = CountsAsTwo(w);
    const float turn = hits ? Ease(Ramp(since, 0, two ? 300 : kTurn)) : 0;
    const float turned = hits ? hits - 1 + turn : 0;
    // For what a second press does not do again.
    const double begun = hits ? ms - p.hits[0] : -1;
    const float once = hits ? Ease(Ramp(begun, 0, kTurn)) : 0;
    switch (a) {
      case KeyAction::MouseClick: {
        c.Slide(kHere);
        if (hits && since < 500) {
          const float t = float(since / 500);
          c.Oval(108, 48, 4 + 14 * Ease(t), 0x2F80ED, 1 - t).stroke = 2.5f;
        }
        c.Pointer(108, 48);
        break;
      }
      case KeyAction::PreviousSlide: c.Slides(kHere - turned); break;
      case KeyAction::NextSlide: c.Slides(kHere + turned); break;
      case KeyAction::PageBack: c.Slides(7 - turned); break;
      case KeyAction::PageForward: c.Slides(2 + turned); break;
      case KeyAction::FirstSlide: c.Slides(Mix(kHere, 1, hits ? Ease(Ramp(begun, 0, 650)) : 0)); break;
      case KeyAction::LastSlide: c.Slides(Mix(kHere, kSlides, hits ? Ease(Ramp(begun, 0, 650)) : 0)); break;
      case KeyAction::Default: c.Program(3, 1, hits == 1 ? turn : hits ? 1 - turn : 0); break;
      case KeyAction::StartShow: c.Program(3, 1, once); break;
      case KeyAction::ContinueShow: c.Program(3, 3, once); break;
      case KeyAction::EndShow: c.Program(3, 3, 1 - once); break;
      case KeyAction::BlackScreen:
      case KeyAction::WhiteScreen: {
        c.Slide(kHere);
        const float t = hits ? Ramp(since, 0, 150) : 0;
        c.Box(0, 0, kW, kH, a == KeyAction::BlackScreen ? 0x000000 : 0xFFFFFF, 0, hits == 1 ? t : hits ? 1 - t : 0);
        break;
      }
      case KeyAction::ClearDrawing:
        c.Slide(kHere);
        c.Ink(Drawn(2600), s, 1 - (hits ? Ramp(begun, 0, 300) : 0));
        break;
      case KeyAction::RestartTimer: {
        const int all = Clamp(s.talkMinutes, 1, 120) * 60;
        const float t = hits ? Ramp(since, 0, 500) : 1;
        for (double h : p.hits) buzz(h);
        if (s.ownScreen != 1) {  // then it only tells by vibrating
          c.Slide(kHere);
          break;
        }
        // The speaker's own screen: the slide, the next one, notes and the time that is left.
        c.Box(0, 0, kW, kH, 0x262C34);
        c.At(8, 10, 0.55f);
        c.Slide(kHere);
        c.At(106, 52, 0.28f);
        c.Slide(kHere + 1);
        c.At(0, 0, 1);
        for (int i = 0; i < 2; ++i) c.Box(8, 68 + 8.f * i, i ? 52.f : 80.f, 3.5f, 0x5C6673, 1.7f);
        c.Box(102, 12, 53, 28, 0x11151A, 6);
        if (t < 1) c.Box(102, 12, 53, 28, 0x4DA3FF, 6, 1 - t).stroke = 3;
        c.Text(Clock(hits ? all - int(since / 1000) : all / 3 - int(ms / 1000)), 100, 12, 57, 28, all >= 6000 ? 15.f : 18.f, 0xFFFFFF, true);
        break;
      }
      case KeyAction::Breathe:
        c.Slide(kHere);  // nobody else notices
        for (double at : {500., 760., 3000.}) buzz(p.hits[0] + at);
        break;
      case KeyAction::VolumeUp:
      case KeyAction::VolumeDown: {
        const float dir = a == KeyAction::VolumeUp ? 1.f : -1.f;
        const float steps = hits ? hits - 1 + Ease(Ramp(since, 0, p.hits.size() > 1 ? 200 : 400)) : 0;
        c.Slide(kHere);
        if (hits) c.Volume(Clamp(0.5f - 0.2f * dir + dir * (p.hits.size() > 1 ? 0.06f : 0.12f) * steps, 0.f, 1.f), false);
        break;
      }
      case KeyAction::Mute:
        c.Slide(kHere);
        if (hits) c.Volume(0.6f, hits == 1);
        break;
      case KeyAction::PlayPause: {
        const double played = !hits ? 0 : hits == 1 ? since : p.hits[1] - p.hits[0];
        c.Video(played, hits == 1, hits == 1 ? 1 - Ramp(since, 500, 300) : 1);
        break;
      }
      case KeyAction::Custom:
        c.Slide(kHere);
        c.Box(0, 0, kW, kH, kPaper, 0, 0.75f);
      {
        const uint16_t chord = two ? Single(w, s).chord : w.chord;
        c.Keys(chord ? KeyNames(chord) : L"?", hits && since < (two ? 200 : 260));
      }
        break;
      default: c.Slide(kHere); break;
    }
  }
  // Softly back to the beginning.
  const float veil = std::max(1 - Ramp(ms, 0, kFade), Ramp(ms, p.length - kFade, kFade));
  if (veil > 0) c.Box(0, 0, kW, kH, kPaper, 0, veil);
  return f;
}

}  // namespace

Frame At(const What& w, const Settings& s, double ms) { return Draw(w, s, ms, false); }

double Length(const What& w, const Settings& s) { return w ? MakePlan(w, s).length : 0; }

Take Once(const What& w, const Settings& s) {
  if (!w) return {0, 0};
  const Plan p = MakePlan(w, s);
  if (p.hits.empty()) return {p.from, p.to - 1};
  if (p.to > 0) return {p.hits[0], p.to - 1};
  // Do not go on to the press that takes it back.
  return {p.hits[0], (p.hits.size() > 1 && !CountsAsTwo(w) ? p.hits[0] + 1700 : p.length - kFade) - 1};
}

Frame Still(const What& w, const Settings& s) {
  if (!w) return {};
  Frame f = Draw(w, s, MakePlan(w, s).still, true);
  f.ring = -1;
  if (w.press < G_COUNT && Shown(w, s) != Effect::None) {  // highlight is held by then: a ring marks what came first
    f.ring = 0;
    f.ringAt = ButtonOf(w.press);
  } else {
    f.buttons = ButtonOf(w.press);
  }
  switch (Does(w, s)) {  // these are over in a moment: their sign says more than any moment of them
    case KeyAction::PreviousSlide:
    case KeyAction::NextSlide:
    case KeyAction::FirstSlide:
    case KeyAction::LastSlide:
    case KeyAction::PageBack:
    case KeyAction::PageForward:
    case KeyAction::VolumeUp:
    case KeyAction::VolumeDown:
    case KeyAction::PlayPause: {
      What sign = w;
      sign.action = Does(w, s);
      f.shapes = Picture(sign, s);
      break;
    }
    default: break;
  }
  return f;
}

Effect Held(const What& w) { return w.press >= G_COUNT ? w.effect : HoldEffect(w.action); }

bool OnDark(uint32_t ink, bool dark) {
  auto light = [](uint32_t c) {  // as WCAG has it
    auto part = [](uint32_t v) {
      const float f = float(v & 255) / 255.f;
      return f <= 0.03928f ? f / 12.92f : std::pow((f + 0.055f) / 1.055f, 2.4f);
    };
    return 0.2126f * part(c >> 16) + 0.7152f * part(c >> 8) + 0.0722f * part(c);
  };
  const float a = light(ink), b = light(dark ? kDarkPaper : kLightPaper);
  const bool seen = (std::max(a, b) + 0.05f) / (std::min(a, b) + 0.05f) >= 2.1f;
  return seen ? dark : !dark;
}

// What is printed on a key, as short as can be.
std::wstring KeySign(uint16_t chord) {
  const int vk = chord & 0xFF;
  switch (vk) {  // Windows' key codes, everywhere
    case 0x08: return Tr(L"Back", L"Rück");
    case 0x0D: return L"Enter";
    case 0x20: return Tr(L"Space", L"Leer");
    case 0x21: return Tr(L"PgUp", L"Bild\u2191");
    case 0x22: return Tr(L"PgDn", L"Bild\u2193");
    case 0x25: return L"\u2190";
    case 0x26: return L"\u2191";
    case 0x27: return L"\u2192";
    case 0x28: return L"\u2193";
    case 0x2D: return Tr(L"Ins", L"Einfg");
    case 0x2E: return Tr(L"Del", L"Entf");
    case 0x6A: return L"*";
    case 0x6B: return L"+";
    case 0x6D: return L"\u2212";
    case 0x6E: return Tr(L".", L",");
    case 0x6F: return L"/";
    default: break;
  }
  if (vk >= 0x60 && vk <= 0x69) return std::wstring(1, wchar_t(L'0' + vk - 0x60));
  std::wstring key = KeyNames(uint16_t(vk));
  if (key.size() > 6) key = key.substr(0, 5) + L"\u2026";
  return key;
}

std::vector<Shape> Picture(const What& w, const Settings& s, bool dark) {
  const uint32_t kSoft = dark ? kDarkPaper : kLightPaper, kDark = dark ? 0xE6EBF1 : 0x33404F, kBlue = dark ? 0x6FB1FF : 0x2F80ED;
  const uint32_t kFace = dark ? 0x20262D : 0xFFFFFF, kRed = dark ? 0xFF7B7F : 0xD13438;
  std::vector<Shape> out;
  Scene c{out};
  const float cy = kH / 2;
  auto paper = [&] { c.Box(0, 0, kW, kH, kSoft); };
  // One corner of an arrow, pointing left (-1) or right (1), or up and down.
  auto chevron = [&](float x, float dir, uint32_t rgb) {
    c.Path(Shape::Line, {{x - dir * 11, cy - 22}, {x + dir * 11, cy}, {x - dir * 11, cy + 22}}, rgb, 10);
  };
  auto upDown = [&](float x) {
    c.Path(Shape::Line, {{x - 14, cy - 14}, {x, cy - 28}, {x + 14, cy - 14}}, kBlue, 8);
    c.Path(Shape::Line, {{x - 14, cy + 14}, {x, cy + 28}, {x + 14, cy + 14}}, kBlue, 8);
  };
  auto play = [&](float x) { c.Path(Shape::Area, {{x - 18, cy - 25}, {x - 18, cy + 25}, {x + 24, cy}}, kDark, 0); };
  auto speaker = [&](float x) {
    c.Box(x - 24, cy - 11, 16, 22, kDark, 2);
    c.Path(Shape::Area, {{x - 14, cy - 11}, {x + 8, cy - 28}, {x + 8, cy + 28}, {x - 14, cy + 11}}, kDark, 0);
  };
  if (w.press == kLaserHold) {
    c.Box(0, 0, kW, kH, kNight);
    c.Path(Shape::Line, {{18, 78}, {112, 36}}, 0xFF2020, 6, 0.55f);
    c.Oval(118, 33, 22, 0xFF2020, 0.35f);
    c.Oval(118, 33, 11, 0xFF2020);
    return out;
  }
  if (!w || w.press >= G_COUNT || Held(w) != Effect::None) return out;
  const KeyAction a = Meaning(w);
  switch (a) {
    case KeyAction::Nothing: return out;
    case KeyAction::MouseClick:
      paper();
      c.Oval(66, 26, 17, kBlue).stroke = 6;
      c.At(66, 26, 3.4f);
      c.Pointer(0, 0);
      break;
    case KeyAction::PreviousSlide: paper(); chevron(76, -1, kDark); break;
    case KeyAction::NextSlide: paper(); chevron(84, 1, kDark); break;
    case KeyAction::FirstSlide:
      paper();
      c.Box(52, cy - 26, 9, 52, kDark, 4);
      chevron(88, -1, kDark);
      break;
    case KeyAction::LastSlide:
      paper();
      c.Box(99, cy - 26, 9, 52, kDark, 4);
      chevron(72, 1, kDark);
      break;
    case KeyAction::PageBack: paper(); chevron(62, -1, kDark); chevron(94, -1, kDark); break;
    case KeyAction::PageForward: paper(); chevron(66, 1, kDark); chevron(98, 1, kDark); break;
    case KeyAction::Default:  // starts it and ends it
      paper();
      play(54);
      c.Box(94, cy - 20, 40, 40, kDark, 5);
      break;
    case KeyAction::StartShow: paper(); play(78); break;
    case KeyAction::ContinueShow:
      paper();
      c.Box(46, cy - 25, 10, 50, kDark, 4);
      play(88);
      break;
    case KeyAction::EndShow: paper(); c.Box(58, cy - 22, 44, 44, kDark, 5); break;
    case KeyAction::BlackScreen: c.Box(0, 0, kW, kH, 0x000000); break;
    case KeyAction::WhiteScreen: c.Box(0, 0, kW, kH, 0xFFFFFF); break;
    case KeyAction::NextEffect:
      c.Box(0, 0, kW, kH, dark ? 0x101215 : 0x33404F);
      c.Oval(38, cy, 20, 0xFFFFFF);
      chevron(80, 1, 0x7DB4FF);
      c.Box(104, cy - 15, 42, 30, 0xFFFFFF, 3);
      break;
    case KeyAction::ClearDrawing: {
      const bool night = OnDark(s.penColor, dark);
      const uint32_t cross = night ? 0xE6EBF1 : 0x33404F;
      c.Box(0, 0, kW, kH, night ? kDarkPaper : kLightPaper);
      c.Path(Shape::Line, {{20, 58}, {34, 32}, {50, 54}, {66, 30}, {82, 54}}, s.penColor, 7);
      c.Path(Shape::Line, {{104, 27}, {138, 63}}, cross, 9);
      c.Path(Shape::Line, {{138, 27}, {104, 63}}, cross, 9);
      break;
    }
    case KeyAction::RestartTimer:
      paper();
      c.Oval(80, cy, 30, kFace);
      c.Oval(80, cy, 30, kDark).stroke = 7;
      c.Path(Shape::Line, {{80, cy - 16}, {80, cy}, {92, cy + 8}}, kDark, 7);
      break;
    case KeyAction::Breathe:
      c.Box(0, 0, kW, kH, kNight);
      c.Oval(80, cy, 34, 0x4DA3FF, 0.35f);
      c.Oval(80, cy, 20, 0x4DA3FF);
      break;
    case KeyAction::VolumeUp:
    case KeyAction::VolumeDown:
      paper();
      speaker(62);
      c.Path(Shape::Line, {{88, cy}, {124, cy}}, kBlue, 9);
      if (a == KeyAction::VolumeUp) c.Path(Shape::Line, {{106, cy - 18}, {106, cy + 18}}, kBlue, 9);
      break;
    case KeyAction::Mute:
      paper();
      speaker(62);
      c.Path(Shape::Line, {{90, cy - 15}, {120, cy + 15}}, kRed, 9);
      c.Path(Shape::Line, {{120, cy - 15}, {90, cy + 15}}, kRed, 9);
      break;
    case KeyAction::PlayPause:
      paper();
      play(54);
      c.Box(96, cy - 24, 13, 48, kDark, 3);
      c.Box(120, cy - 24, 13, 48, kDark, 3);
      break;
    case KeyAction::MoveScroll:
      paper();
      c.Box(26, 10, 62, 90, kFace, 4);
      for (int i = 0; i < 4; ++i) c.Box(37, 24 + 17.f * i, i == 3 ? 26.f : 40.f, 8, 0x9AA5B2, 4);
      upDown(120);
      break;
    case KeyAction::MoveVolume: paper(); speaker(56); upDown(112); break;
    case KeyAction::MovePan:
      paper();
      c.Path(Shape::Line, {{80 - 13, cy - 19}, {80, cy - 32}, {80 + 13, cy - 19}}, kBlue, 8);
      c.Path(Shape::Line, {{80 - 13, cy + 19}, {80, cy + 32}, {80 + 13, cy + 19}}, kBlue, 8);
      c.Path(Shape::Line, {{47, cy - 13}, {34, cy}, {47, cy + 13}}, kBlue, 8);
      c.Path(Shape::Line, {{113, cy - 13}, {126, cy}, {113, cy + 13}}, kBlue, 8);
      break;
    case KeyAction::Custom: {
      const std::wstring key = w.chord ? KeySign(w.chord) : std::wstring(L"?");
      paper();
      c.Box(30, 13, 100, 70, 0x7C8794, 12);
      c.Box(30, 7, 100, 68, kFace, 12);
      c.Text(key, 30, 7, 100, 68, key.size() > 4 ? 25.f : key.size() > 2 ? 33.f : 44.f, kDark, true);
      break;
    }
    default: break;
  }
  return out;
}

std::wstring Title(const What& w) {
  switch (w.press) {
    case kLight:
      return w.model == SPOTLIGHT_1 ? Tr(L"Highlight, held", L"Highlight halten")
                                    : Tr(L"Highlight, held lightly", L"Highlight leicht halten");
    case kHard: return Tr(L"Highlight, pressed hard", L"Highlight fest drücken");
    case kLaserHold: return Tr(L"Action, held", L"Action halten");
    case G_TAP: return Tr(L"Highlight, short", L"Highlight kurz");
    case G_TAP2: return Tr(L"Highlight, twice", L"Highlight doppelt");
    case G_BACK: return Tr(L"Back, short", L"Zurück kurz");
    case G_BACK2: return Tr(L"Back, twice", L"Zurück doppelt");
    case G_BACK_HOLD: return Tr(L"Back, held", L"Zurück halten");
    case G_NEXT: return Tr(L"Next, short", L"Weiter kurz");
    case G_NEXT2: return Tr(L"Next, twice", L"Weiter doppelt");
    case G_NEXT_HOLD: return Tr(L"Next, held", L"Weiter halten");
    case G_ACTION: return Tr(L"Action, short", L"Action kurz");
    case G_ACTION2: return Tr(L"Action, twice", L"Action doppelt");
    default: return L"";
  }
}

std::wstring Says(const What& w, const Settings& s) {
  const wchar_t* nothing = Tr(L"Nothing happens here.", L"Hier passiert nichts.");
  if (!w) return L"";
  if (RealLaser(w))
    return Tr(L"The remote's real laser. Never point it at eyes.", L"Der echte Laser im Spotlight. Nie auf Augen richten.");
  if (w.press >= G_COUNT) {
    switch (w.effect) {
      case Effect::Spotlight: return Tr(L"Lights up a circle and dims the rest.", L"Ein Kreis bleibt hell, der Rest wird dunkel.");
      case Effect::Squarelight: return Tr(L"Lights up a wide area and dims the rest.", L"Ein breiter Bereich bleibt hell, der Rest wird dunkel.");
      case Effect::Magnifier: return Tr(L"Enlarges what you point at.", L"Vergrößert, worauf du zeigst.");
      case Effect::Laser: return Tr(L"A dot on the screen, everyone sees it.", L"Ein Punkt auf dem Bildschirm, für alle zu sehen.");
      case Effect::Draw: return Tr(L"Draws for as long as you hold it.", L"Zeichnet, solange du hältst.");
      default: return nothing;
    }
  }
  if (CountsAsTwo(w))
    return Meaning(Single(w, s)) == KeyAction::Nothing
               ? nothing
               : Tr(L"Not set: counts as two short presses.", L"Nicht belegt: zählt wie zweimal kurz drücken.");
  if (w.after)
    return w.effect == Effect::None ? std::wstring(Tr(L"Holding highlight then shows nothing.", L"Highlight halten zeigt danach nichts."))
                                    : Tr(L"Holding highlight then shows: ", L"Highlight halten zeigt danach: ") + std::wstring(EffectName(w.effect)) + L".";
  if (HoldEffect(w.action) != Effect::None)
    return std::wstring(Tr(L"Holding highlight then shows: ", L"Highlight halten zeigt danach: ")) + EffectName(HoldEffect(w.action)) + L".";
  switch (Meaning(w)) {
    case KeyAction::Default: return Tr(L"Starts the presentation. Press again to end it.", L"Startet die Präsentation. Nochmal drücken beendet sie.");
    case KeyAction::MouseClick: return Tr(L"Clicks where the pointer is.", L"Klickt, wo der Mauszeiger steht.");
    case KeyAction::PreviousSlide: return Tr(L"One slide back.", L"Eine Folie zurück.");
    case KeyAction::NextSlide: return Tr(L"One slide on.", L"Eine Folie weiter.");
    case KeyAction::FirstSlide: return Tr(L"Jumps to the first slide.", L"Springt zur ersten Folie.");
    case KeyAction::LastSlide: return Tr(L"Jumps to the last slide.", L"Springt zur letzten Folie.");
    case KeyAction::StartShow: return Tr(L"Starts with the first slide.", L"Startet mit der ersten Folie.");
    case KeyAction::ContinueShow: return Tr(L"Starts with the slide you are on.", L"Startet mit der Folie, auf der du gerade bist.");
    case KeyAction::EndShow: return Tr(L"Ends the presentation.", L"Beendet die Präsentation.");
    case KeyAction::BlackScreen: return Tr(L"The screen goes black. Press again: the slide is back.", L"Alles wird schwarz. Nochmal drücken: Folie ist wieder da.");
    case KeyAction::WhiteScreen: return Tr(L"The screen goes white. Press again: the slide is back.", L"Alles wird weiß. Nochmal drücken: Folie ist wieder da.");
    case KeyAction::NextEffect: return Tr(L"Holding highlight then shows the next effect.", L"Highlight halten zeigt danach den nächsten Effekt.");
    case KeyAction::ClearDrawing: return Tr(L"Wipes away everything drawn.", L"Wischt alles Gezeichnete weg.");
    case KeyAction::RestartTimer:
      return s.ownScreen == 1 ? Tr(L"The timer starts over. With two screens only you see it.",
                                     L"Der Timer beginnt von vorn. Bei zwei Bildschirmen siehst nur du ihn.")
                              : Tr(L"The timer starts over. A short vibration confirms it.",
                                   L"Der Timer beginnt von vorn. Kurzes Vibrieren bestätigt es.");
    case KeyAction::Breathe: return Tr(L"Calm breathing, guided by vibration.",
                                        L"Ruhig atmen, geführt durch Vibration.");
    case KeyAction::VolumeUp:
      return IsHold(w.press) ? Tr(L"Louder until you let go.", L"Wird lauter, bis du loslässt.") : Tr(L"A little louder.", L"Ein Stück lauter.");
    case KeyAction::VolumeDown:
      return IsHold(w.press) ? Tr(L"Quieter until you let go.", L"Wird leiser, bis du loslässt.") : Tr(L"A little quieter.", L"Ein Stück leiser.");
    case KeyAction::Mute: return Tr(L"Sound off. Press again: sound on.", L"Ton aus. Nochmal drücken: Ton an.");
    case KeyAction::PlayPause: return Tr(L"Plays a video or music. Press again to pause.", L"Spielt Video oder Musik ab. Nochmal drücken: Pause.");
    case KeyAction::PageBack: return Tr(L"Pages back until you let go.", L"Blättert zurück, bis du loslässt.");
    case KeyAction::PageForward: return Tr(L"Pages on until you let go.", L"Blättert weiter, bis du loslässt.");
    case KeyAction::MoveScroll: return Tr(L"Hold and move up or down: the page scrolls.", L"Halten und auf oder ab bewegen: Die Seite scrollt.");
    case KeyAction::MoveVolume: return Tr(L"Hold and move: up is louder, down is quieter.", L"Halten und bewegen: hoch wird lauter, runter leiser.");
    case KeyAction::MovePan: return Tr(L"Hold and move: shifts what is enlarged.", L"Halten und bewegen: verschiebt, was vergrößert ist.");
    case KeyAction::Custom:
      return w.chord ? Tr(L"Presses ", L"Drückt ") + KeyNames(w.chord) + L"."
                     : std::wstring(Tr(L"Presses a key of your choice.", L"Drückt eine Taste deiner Wahl."));
    default: return nothing;
  }
}

}  // namespace demo
