// SPDX-License-Identifier: MIT
#include "ui.h"
#include "demo.h"
#include "talk.h"

#include <map>
#include <memory>

namespace Gdiplus {
using std::max;
using std::min;
}  // namespace Gdiplus
#include <gdiplus.h>

#include "../res/resource.h"

using Gdiplus::Color;
using Gdiplus::Font;
using Gdiplus::Graphics;
using Gdiplus::GraphicsPath;
using Gdiplus::Pen;
using Gdiplus::PointF;
using Gdiplus::RectF;
using Gdiplus::SolidBrush;
using Gdiplus::StringAlignment;
using Gdiplus::StringAlignmentCenter;
using Gdiplus::StringAlignmentFar;
using Gdiplus::StringAlignmentNear;
using Gdiplus::StringFormat;

namespace {

constexpr wchar_t kClass[] = L"FreelightSettings";
#ifndef DWMWA_CAPTION_COLOR
#define DWMWA_CAPTION_COLOR 35
#endif

// ---------------------------------------------------------------- theme
struct Theme {
  bool dark = false;
  Color bg, card, cardBorder, text, sub, track, accent, accentText, hover, pressed, ok, warn, idle;
};

Color Rgb(uint32_t rgb, BYTE a = 255) {
  return Color(a, BYTE(rgb >> 16), BYTE(rgb >> 8), BYTE(rgb));
}

uint32_t Mix(uint32_t a, uint32_t b, float t) {
  auto ch = [&](int s) {
    return uint32_t(((a >> s) & 255) * (1 - t) + ((b >> s) & 255) * t + 0.5f) << s;
  };
  return ch(16) | ch(8) | ch(0);
}

float Contrast(uint32_t a, uint32_t b) {  // WCAG contrast ratio
  auto lum = [](uint32_t c) {
    auto ch = [](uint32_t v) {
      const float f = float(v & 255) / 255.f;
      return f <= 0.03928f ? f / 12.92f : std::pow((f + 0.055f) / 1.055f, 2.4f);
    };
    return 0.2126f * ch(c >> 16) + 0.7152f * ch(c >> 8) + 0.0722f * ch(c);
  };
  const float x = lum(a), y = lum(b);
  return (std::max(x, y) + 0.05f) / (std::min(x, y) + 0.05f);
}

#ifdef FREELIGHT_UI_PREVIEW
int g_previewDark = -1, g_previewKey = 0;
double g_previewMs = 0;  // not 0: the demo stands at this moment
#endif

bool SystemDark() {
#ifdef FREELIGHT_UI_PREVIEW
  if (g_previewDark >= 0) return g_previewDark == 1;
#endif
  DWORD v = 1, sz = sizeof v;
  RegGetValueW(HKEY_CURRENT_USER,
               L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
               L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &v, &sz);
  return v == 0;
}

uint32_t SystemAccent() {
  DWORD c = 0;
  BOOL opaque = FALSE;
  if (SUCCEEDED(DwmGetColorizationColor(&c, &opaque))) return c & 0xFFFFFF;
  return 0x0067C0;
}

Theme MakeTheme() {
  Theme t;
  t.dark = SystemDark();
  uint32_t acc = SystemAccent();
  // Keep the accent readable: not too dark on dark, not too light on light.
  auto lum = [](uint32_t c) {
    return 0.2126f * ((c >> 16) & 255) + 0.7152f * ((c >> 8) & 255) + 0.0722f * (c & 255);
  };
  if (t.dark && lum(acc) < 110) acc = Mix(acc, 0xFFFFFF, 0.35f);
  if (!t.dark && lum(acc) > 170) acc = Mix(acc, 0x000000, 0.35f);
  if (t.dark) {
    t.bg = Rgb(0x202020);
    t.card = Rgb(0x2B2B2B);
    t.cardBorder = Rgb(0x363636);
    t.text = Rgb(0xFFFFFF);
    t.sub = Rgb(0xA8A8A8);
    t.track = Rgb(0x4E4E4E);
    t.hover = Rgb(0xFFFFFF, 14);
    t.pressed = Rgb(0xFFFFFF, 24);
  } else {
    t.bg = Rgb(0xF3F3F3);
    t.card = Rgb(0xFFFFFF);
    t.cardBorder = Rgb(0xE3E3E3);
    t.text = Rgb(0x1B1B1B);
    t.sub = Rgb(0x616161);
    t.track = Rgb(0xC9C9C9);
    t.hover = Rgb(0x000000, 10);
    t.pressed = Rgb(0x000000, 20);
  }
  t.accent = Rgb(acc);
  t.accentText = Contrast(acc, 0x000000) > Contrast(acc, 0xFFFFFF) ? Rgb(0x000000) : Rgb(0xFFFFFF);
  t.ok = Rgb(0x3CC86A);
  t.warn = Rgb(0xF2B233);
  t.idle = Rgb(0x8A8A8A);
  return t;
}

// ---------------------------------------------------------------- widgets
enum class W { Section, CardBegin, CardEnd, Segmented, Tiles, Slider, Toggle, Swatches, Buttons, Popup, Info, Head, Note, Remote, Breathe };

struct Widget {
  W type = W::Note;
  int col = 0;                        // 0 full width, 1 left column, 2 right column
  std::wstring label, sub;
  std::vector<std::wstring> options;  // segments / buttons / menu entries
  std::vector<uint32_t> colors;       // swatches
  std::vector<Effect> effects;        // tiles
  std::vector<KeyAction> actions;     // menu entries of a pop-up button
  bool stacked = false;               // label above the control instead of beside it
  std::wstring shown;                 // pop-up button: this instead of the chosen entry
  int minV = 0, maxV = 100;
  int step = 0;                       // slider: one press of an arrow key, 0 = a fortieth
  std::function<int()> get;
  std::function<void(int)> set;
  std::function<std::wstring(int)> fmt;
  std::function<bool()> enabled;
  std::function<std::wstring()> live;  // instead of sub: a text that changes by itself
  std::function<void(int)> click;     // buttons
  Effect preview = Effect::None;      // slider live preview
  int press = -1;                     // the press this sets, for the demo (Gesture, demo::kLight ...)
  // layout (DIP, content coordinates)
  float x = 0, y = 0, w = 0, h = 0;
  RectF ctrl;
  std::vector<RectF> parts;
};

enum Pane { PANE_BUTTONS = 0, PANE_EFFECTS, PANE_POINTER, PANE_TALK, PANE_GENERAL, PANE_HELP, PANE_COUNT };
constexpr int kTabs = -3;       // "widget index" of the pane tabs
constexpr int kScrollbar = -2;  // ... and of the scroll bar

struct Ui {
  HWND hwnd = nullptr;
  HINSTANCE inst = nullptr;
  UiHost* host = nullptr;
  Theme th;
  std::vector<Widget> ws;
  int pane = PANE_BUTTONS;
  Effect fx = Effect::Spotlight;  // effect shown in the Effects pane
  Model model = SPOTLIGHT_2;      // remote whose buttons are shown
  int key = 0;                    // button shown in the Buttons pane: highlight, back & next, action
  float dpi = 96.f;               // includes the Windows text size setting
  float contentH = 0;
  float scroll = 0, scrollTarget = 0;
  int hover = -1, hoverPart = -1;
  int row = -1;           // the widget the pointer is beside or on, for the demo
  float mouseX = -1, mouseY = -1;  // where the pointer was last, in the window (DIP)
  bool mouseIn = false;
  bool keysLead = false;  // the keyboard was used last: a pointer that rests does not count
  int pressed = -1, pressedPart = -1;
  int focus = kTabs, focusPart = 0;
  bool showFocus = false;  // only once the keyboard is used
  int dragging = -1;       // slider index
  bool draggingScroll = false;
  float scrollGrabY = 0, scrollGrabStart = 0;
  std::map<int, float> toggleAnim;  // widget index -> knob position 0..1
  bool animating = false;
  int capture = -1;        // gesture whose own key is being chosen: the next key press is it
  Model captureModel = SPOTLIGHT_2;
  WPARAM captured = 0;     // the key just chosen: held on, it must not do anything else
  bool eatSysChar = false;
  demo::What demo;         // what is shown in the left column right now
  double demoStart = 0;
  demo::What demoNext;     // what the pointer or the keyboard is on, since demoSince
  double demoSince = 0;
  bool demoTimer = false;
  demo::What told;         // what a button really pressed does, shown until then
  double toldUntil = 0;
  bool demoTold = false;   // the demo on show is that one
  // The open menu of a pop-up button. Kept by what it sets: the widgets may be rebuilt meanwhile.
  int menuPress = -1, menuEntry = -1;
  Model menuModel = SPOTLIGHT_2;
  std::vector<KeyAction> menuActions;
  bool stale = false;  // something changed while the widgets had to stay: rebuild when done
  HBITMAP back = nullptr;
  HDC backDc = nullptr;
  int backW = 0, backH = 0;
};

Ui* g_ui = nullptr;

constexpr float kWidth = 760.f;  // DIP
constexpr float kHeight = 660.f;
constexpr float kMargin = 24.f;
constexpr float kInner = kWidth - 2 * kMargin;
constexpr float kTop = 128.f;    // title, status and tabs: always visible
constexpr float kTabY = 76.f, kTabH = 36.f;
constexpr float kLeftCol = 172.f, kColGap = 16.f;
constexpr float kPad = 18.f;

float K() { return g_ui->dpi / 96.f; }

const wchar_t* kFont = L"Segoe UI";
const wchar_t* kFontSemi = L"Segoe UI Semibold";

const wchar_t* PaneName(int p) {
  switch (p) {
    case PANE_BUTTONS: return Tr(L"Buttons", L"Tasten");
    case PANE_EFFECTS: return Tr(L"Effects", L"Effekte");
    case PANE_POINTER: return Tr(L"Pointer", L"Zeiger");
    case PANE_TALK: return Tr(L"Talk", L"Vortrag");
    case PANE_GENERAL: return Tr(L"General", L"Allgemein");
    default: return Tr(L"Help", L"Hilfe");
  }
}
RectF TabRect(int p) {
  return RectF(kMargin + p * kInner / PANE_COUNT, kTabY, kInner / PANE_COUNT, kTabH);
}

std::unique_ptr<Font> MakeFont(const wchar_t* fam, float sizeDip, int style = Gdiplus::FontStyleRegular) {
  const float px = sizeDip * K();
  const bool semi = wcscmp(fam, kFontSemi) == 0;
  const wchar_t* chain[] = {fam, L"Segoe UI", L"Tahoma", L"Arial", L"DejaVu Sans"};
  for (const wchar_t* c : chain) {
    // Without a Semibold face, fall back to bold of the regular family.
    const int st = (semi && c != fam) ? (style | Gdiplus::FontStyleBold) : style;
    Gdiplus::FontFamily ff(c);
    if (ff.GetLastStatus() == Gdiplus::Ok && ff.IsStyleAvailable(st))
      return std::make_unique<Font>(&ff, px, st, Gdiplus::UnitPixel);
  }
  return std::make_unique<Font>(Gdiplus::FontFamily::GenericSansSerif(), px, style,
                                Gdiplus::UnitPixel);
}

void RoundPath(GraphicsPath& p, RectF r, float rad) {
  rad = std::min({rad, r.Width / 2, r.Height / 2});
  if (rad <= 0.5f) {
    p.AddRectangle(r);
    return;
  }
  const float d = rad * 2;
  p.AddArc(r.X, r.Y, d, d, 180, 90);
  p.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
  p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
  p.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
  p.CloseFigure();
}

void FillRound(Graphics& g, RectF r, float rad, const Color& c) {
  GraphicsPath p;
  RoundPath(p, r, rad);
  SolidBrush b(c);
  g.FillPath(&b, &p);
}

void StrokeRound(Graphics& g, RectF r, float rad, const Color& c, float w) {
  GraphicsPath p;
  RoundPath(p, r, rad);
  Pen pen(c, w);
  g.DrawPath(&pen, &p);
}

RectF Grow(RectF r, float d) { return RectF(r.X - d, r.Y - d, r.Width + 2 * d, r.Height + 2 * d); }
Color Fade(const Color& c, BYTE a) { return Color(a, c.GetR(), c.GetG(), c.GetB()); }

void Text(Graphics& g, const std::wstring& s, const Font& f, RectF r, const Color& c,
          StringAlignment h = StringAlignmentNear, StringAlignment v = StringAlignmentCenter,
          bool wrap = false) {
  StringFormat sf;
  sf.SetAlignment(h);
  sf.SetLineAlignment(v);
  if (!wrap) {
    sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
  }
  SolidBrush b(c);
  g.DrawString(s.c_str(), -1, &f, r, &sf, &b);
}

float MeasureW(Graphics& g, const std::wstring& s, const Font& f) {
  RectF out;
  g.MeasureString(s.c_str(), -1, &f, PointF(0, 0), &out);
  return out.Width;
}

// DIP rect -> pixel rect: Fix for the pinned top, Px for content (applies scroll)
RectF Fix(RectF r) {
  const float k = K();
  return RectF(r.X * k, r.Y * k, r.Width * k, r.Height * k);
}
RectF Px(RectF r) {
  r.Y -= g_ui->scroll;
  return Fix(r);
}

// ---------------------------------------------------------------- content
std::wstring Pct(int v) { return std::to_wstring(v) + Tr(L"%", L" %"); }
std::wstring Pxs(int v) { return std::to_wstring(v) + L" px"; }
std::wstring ZoomText(int v) {
  return std::to_wstring(v / 10) + Tr(L".", L",") + std::to_wstring(v % 10) + L"×";
}

const wchar_t* GestureName(Gesture g) {
  switch (g) {
    case G_TAP: return Tr(L"highlight, short", L"Highlight kurz");
    case G_TAP2: return Tr(L"highlight, twice", L"Highlight doppelt");
    case G_BACK: return Tr(L"back, short", L"Zurück kurz");
    case G_BACK2: return Tr(L"back, twice", L"Zurück doppelt");
    case G_BACK_HOLD: return Tr(L"back, held", L"Zurück halten");
    case G_NEXT: return Tr(L"next, short", L"Weiter kurz");
    case G_NEXT2: return Tr(L"next, twice", L"Weiter doppelt");
    case G_NEXT_HOLD: return Tr(L"next, held", L"Weiter halten");
    case G_ACTION: return Tr(L"action, short", L"Action kurz");
    default: return Tr(L"action, twice", L"Action doppelt");
  }
}

void Build() {
  Ui& u = *g_ui;
  UiHost* h = u.host;
  Settings& s = h->Prefs();
  std::vector<Widget> ws;
  int col = 0;
  auto add = [&](Widget w) {
    w.col = col;
    ws.push_back(std::move(w));
  };
  auto plain = [&](W type, const wchar_t* label = L"") {
    Widget w;
    w.type = type;
    w.label = label;
    add(w);
  };
  auto segmented = [&](const wchar_t* label, const wchar_t* sub, std::vector<std::wstring> options,
                       bool stacked, std::function<int()> get, std::function<void(int)> set,
                       std::function<bool()> enabled = nullptr) {
    Widget w;
    w.type = W::Segmented;
    w.label = label;
    w.sub = sub;
    w.options = std::move(options);
    w.stacked = stacked;
    w.get = std::move(get);
    w.set = [set, h](int i) { set(i); h->PrefsChanged(); };
    w.enabled = std::move(enabled);
    add(w);
  };
  auto slider = [&](const wchar_t* label, int mn, int mx, int* field,
                    std::function<std::wstring(int)> fmt, Effect prev,
                    std::function<bool()> enabled = nullptr) {
    Widget w;
    w.type = W::Slider;
    w.label = label;
    w.minV = mn;
    w.maxV = mx;
    w.get = [field] { return *field; };
    w.set = [field, h](int v) { *field = v; h->PrefsChanged(); };
    w.fmt = std::move(fmt);
    w.preview = prev;
    w.enabled = std::move(enabled);
    add(w);
  };
  auto swatches = [&](const wchar_t* label, std::vector<uint32_t> colors, uint32_t* field) {
    Widget w;
    w.type = W::Swatches;
    w.label = label;
    w.colors = std::move(colors);
    w.get = [field] { return int(*field); };
    w.set = [field, h](int v) { *field = uint32_t(v); h->PrefsChanged(); };
    add(w);
  };
  auto toggle = [&](const wchar_t* label, const wchar_t* sub, bool* field) {
    Widget w;
    w.type = W::Toggle;
    w.label = label;
    w.sub = sub;
    w.get = [field] { return *field ? 1 : 0; };
    w.set = [field, h](int v) { *field = v != 0; h->PrefsChanged(); };
    add(w);
  };
  // What a press does: a menu of all actions.
  auto action = [&](const wchar_t* label, Gesture g, std::function<bool()> enabled) {
    KeyAction* field = &s.keys[u.model].act[g];
    Widget w;
    w.type = W::Popup;
    w.label = label;
    for (int i = 0; i < int(KeyAction::Count); ++i)
      if (ActionOffered(g, KeyAction(i)) || *field == KeyAction(i)) {
        w.options.push_back(ActionLabel(g, KeyAction(i)));
        w.actions.push_back(KeyAction(i));
      }
    const std::vector<KeyAction> actions = w.actions;
    w.get = [field, actions] {
      for (size_t i = 0; i < actions.size(); ++i)
        if (actions[i] == *field) return int(i);
      return 0;
    };
    if (u.capture == g) w.shown = Tr(L"Press the key now…", L"Jetzt Taste drücken …");
    else if (*field == KeyAction::Custom) w.shown = ChordName(s.keys[u.model].chord[g]);
    const Model m = u.model;
    w.set = [field, actions, g, h, m](int i) {
      if (actions[size_t(i)] == KeyAction::Custom) {
        g_ui->captureModel = m;  // the other one may be shown by now
        g_ui->capture = g;  // set once a key has been pressed
        SetFocus(g_ui->hwnd);
        return;
      }
      *field = actions[size_t(i)];
      h->PrefsChanged();
    };
    w.enabled = std::move(enabled);
    w.press = g;
    add(w);
  };
  auto info = [&](const wchar_t* label, std::wstring text) {
    Widget w;
    w.type = W::Info;
    w.label = label;
    w.sub = std::move(text);
    add(w);
  };
  auto buttons = [&](const wchar_t* label, const wchar_t* sub, std::vector<std::wstring> options,
                     std::function<void(int)> click) {
    Widget w;
    w.type = W::Buttons;
    w.label = label;
    w.sub = sub;
    w.options = std::move(options);
    w.click = std::move(click);
    add(w);
  };

  // Only one remote is there: show that one. The switch is for both, or none yet.
  const bool has1 = h->RemoteConnected(SPOTLIGHT_1), has2 = h->RemoteConnected(SPOTLIGHT_2);
  const bool single = has1 != has2;
  if (single) u.model = has1 ? SPOTLIGHT_1 : SPOTLIGHT_2;
  if (u.model == SPOTLIGHT_1 && u.key == 2) u.key = 0;  // it has no action button
  if (u.capture >= 0 && u.captureModel != u.model) u.capture = -1;  // that remote has gone
  const Model model = u.model;
  const bool one = model == SPOTLIGHT_1;
  KeyPrefs& keys = s.keys[model];
  const wchar_t* lightName = one ? Tr(L"Hold", L"Halten") : Tr(L"Hold lightly", L"Leicht halten");
  const wchar_t* press = Tr(L"Press", L"Kurz drücken");
  const wchar_t* twice = Tr(L"Double-press", L"Doppelt drücken");
  const wchar_t* hold = Tr(L"Hold", L"Halten");

  if (u.pane == PANE_BUTTONS) {
    col = 1;
    if (!single) {
      Widget w;
      w.type = W::Segmented;
      w.options = {L"Spotlight 1", L"Spotlight 2"};
      w.stacked = true;
      w.get = [] { return g_ui->model == SPOTLIGHT_1 ? 0 : 1; };
      w.set = [&s, h](int i) {
        s.model = g_ui->model = i == 0 ? SPOTLIGHT_1 : SPOTLIGHT_2;
        g_ui->told = demo::What();
        if (g_ui->model == SPOTLIGHT_1 && g_ui->key == 2) g_ui->key = 0;
        h->PrefsChanged();
      };
      add(w);
    }
    plain(W::Remote);
    col = 2;
    plain(W::CardBegin);
    auto tiles = [&](const wchar_t* label, Effect* field, int press) {
      Widget w;
      w.type = W::Tiles;
      w.press = press;
      w.label = label;
      w.effects = {Effect::Spotlight, Effect::Squarelight, Effect::Magnifier,
                   Effect::Laser,     Effect::Draw,        Effect::None};
      w.get = [field] { return int(*field); };
      w.set = [field, h](int e) { *field = Effect(e); h->PrefsChanged(); };
      add(w);
    };
    {
      Widget w;
      w.type = W::Segmented;
      w.options = {L"Highlight", Tr(L"Back & Next", L"Zurück & Weiter")};
      if (!one) w.options.push_back(L"Action");  // the Spotlight 1 has no such button
      w.stacked = true;
      w.get = [] { return g_ui->key; };
      w.set = [](int i) { g_ui->key = i; };
      add(w);
    }
    if (u.key == 0) {
      tiles(lightName, &keys.light, demo::kLight);
      if (!one) tiles(Tr(L"Press hard", L"Fest drücken"), &keys.second, demo::kHard);
      if (!one) segmented(Tr(L"Force needed", L"Nötiger Druck"), Tr(L"for a hard press", L"für festes Drücken"),
                {Tr(L"Lightest", L"Sehr leicht"), Tr(L"Soft", L"Leicht"), Tr(L"Medium", L"Mittel"),
                 Tr(L"Firm", L"Fest")},
                false, [&s] { return Clamp(s.pressure, 0, 3); }, [&s](int i) { s.pressure = i; },
                [h] { return h->HasPressure(SPOTLIGHT_2); });
      if (!one) ws.back().press = demo::kHard;
      const auto on = [h, model] { return h->RemoteConnected(model); };
      action(press, G_TAP, on);
      action(twice, G_TAP2, on);
      if (HoldEffect(keys.act[G_TAP2]) != Effect::None)
        plain(W::Note, Tr(L"Changes what holding shows. Double-press again to go back.",
                          L"Wechselt, was Halten zeigt. Nochmal doppelt drücken: zurück."));
      else if (one && keys.act[G_TAP2] != KeyAction::Default && keys.act[G_TAP] != KeyAction::Nothing)
        plain(W::Note, Tr(L"A single press then takes effect a little later.",
                          L"Kurzes Drücken wirkt dann einen Moment später."));
    } else if (u.key == 1) {
      auto on = [h, model] { return h->RemoteConnected(model); };
      plain(W::Head, Tr(L"Back", L"Zurück"));
      action(press, G_BACK, on);
      action(twice, G_BACK2, on);
      action(hold, G_BACK_HOLD, on);
      plain(W::Head, Tr(L"Next", L"Weiter"));
      action(press, G_NEXT, on);
      action(twice, G_NEXT2, on);
      action(hold, G_NEXT_HOLD, on);
      if (keys.act[G_BACK2] != KeyAction::Default || keys.act[G_NEXT2] != KeyAction::Default)
        plain(W::Note, Tr(L"Paging quickly also counts as a double press.",
                          L"Auch schnelles Blättern zählt als doppelt gedrückt."));
    } else {
      const auto on = [h] { return h->HasActionButton(SPOTLIGHT_2); };
      action(press, G_ACTION, on);
      action(twice, G_ACTION2, on);
      info(hold, Tr(L"Real laser", L"Echter Laser"));
      ws.back().press = demo::kLaserHold;
      plain(W::Note, Tr(L"The remote does the laser itself. Never point it at eyes.",
                        L"Den Laser schaltet der Spotlight selbst. Nie auf Augen richten."));
    }
    plain(W::CardEnd);
  } else if (u.pane == PANE_EFFECTS) {
    plain(W::CardBegin);
    {
      Widget w;
      w.type = W::Tiles;
      w.effects = {Effect::Spotlight, Effect::Squarelight, Effect::Magnifier, Effect::Laser,
                   Effect::Draw};
      w.get = [] { return int(g_ui->fx); };
      w.set = [](int e) { g_ui->fx = Effect(e); };
      add(w);
    }
    plain(W::CardEnd);
    const Effect fx = u.fx;
    std::wstring used;
    for (int m : {int(SPOTLIGHT_2), int(SPOTLIGHT_1)}) {
      const KeyPrefs& k = s.keys[m];
      const bool first = m == SPOTLIGHT_1;
      if (single && m != model) continue;
      auto use = [&](const wchar_t* how) {
        used += (used.empty() ? L"" : L", ") + std::wstring(single ? L"" : first ? L"Spotlight 1 " : L"Spotlight 2 ") + how;
      };
      if (k.light == fx) use(first ? Tr(L"held", L"halten") : Tr(L"held lightly", L"leicht halten"));
      if (k.second == fx && !first) use(Tr(L"pressed hard", L"fest drücken"));
      for (int g = 0; g < (first ? int(G_ACTION) : int(G_COUNT)); ++g)
        if (HoldEffect(k.act[g]) == fx) {
          use(GestureName(Gesture(g)));
          break;
        }
    }
    if (used.empty()) used = Tr(L"not on a button yet", L"liegt noch auf keiner Taste");
    plain(W::Section, (std::wstring(EffectName(fx)) + L" · " + used).c_str());
    plain(W::CardBegin);
    const Settings d;
    std::function<void()> reset;
    if (fx == Effect::Spotlight) {
      slider(Tr(L"Size", L"Größe"), 80, 500, &s.spotRadius, Pxs, fx);
      slider(Tr(L"Dim the rest", L"Umgebung abdunkeln"), 20, 95, &s.dimPercent, Pct, fx);
      slider(Tr(L"Soft edge", L"Weicher Rand"), 0, 100, &s.softness, Pct, fx);
      reset = [&s, d] { s.spotRadius = d.spotRadius; s.dimPercent = d.dimPercent; s.softness = d.softness; };
    } else if (fx == Effect::Squarelight) {
      slider(Tr(L"Width", L"Breite"), 200, 1200, &s.squareWidth, Pxs, fx);
      slider(Tr(L"Dim the rest", L"Umgebung abdunkeln"), 20, 95, &s.dimPercent, Pct, fx);
      slider(Tr(L"Soft edge", L"Weicher Rand"), 0, 100, &s.softness, Pct, fx);
      reset = [&s, d] { s.squareWidth = d.squareWidth; s.dimPercent = d.dimPercent; s.softness = d.softness; };
    } else if (fx == Effect::Magnifier) {
      slider(Tr(L"Magnification", L"Vergrößerung"), 15, 50, &s.zoomTenths, ZoomText, fx);
      slider(Tr(L"Lens size", L"Größe der Lupe"), 80, 400, &s.lensRadius, Pxs, fx);
      reset = [&s, d] { s.zoomTenths = d.zoomTenths; s.lensRadius = d.lensRadius; };
    } else if (fx == Effect::Laser) {
      swatches(Tr(L"Colour", L"Farbe"), {0xFF2E2E, 0x2EE65A, 0x2E9BFF, 0xFFD52E, 0xFF2ED5, 0xFFFFFF},
               &s.laserColor);
      slider(Tr(L"Size", L"Größe"), 6, 30, &s.laserSize, Pxs, fx);
      reset = [&s, d] { s.laserColor = d.laserColor; s.laserSize = d.laserSize; };
    } else {
      swatches(Tr(L"Colour", L"Farbe"), {0xFF3B30, 0xFFCC00, 0x34C759, 0x0A84FF, 0xFFFFFF, 0x111111},
               &s.penColor);
      slider(Tr(L"Thickness", L"Strichstärke"), 2, 24, &s.penWidth, Pxs, Effect::None);
      toggle(Tr(L"Clear on slide change", L"Beim Folienwechsel löschen"), L"", &s.clearInkOnSlide);
      reset = [&s, d] { s.penColor = d.penColor; s.penWidth = d.penWidth; s.clearInkOnSlide = d.clearInkOnSlide; };
    }
    if (fx == Effect::Spotlight || fx == Effect::Squarelight)
      plain(W::Note, Tr(L"Spotlight and Squarelight share the dimming and the soft edge.",
                        L"Abdunkeln und Rand gelten für Spotlight und Rechteck gemeinsam."));
    plain(W::CardEnd);
    buttons(L"", L"", {Tr(L"Show on screen", L"Auf dem Bildschirm zeigen"), Tr(L"Reset", L"Zurücksetzen")},
            [h, fx, reset](int i) {
              if (i == 0) {
                h->TryEffect(fx);
              } else {
                reset();
                h->PrefsChanged();
              }
            });
  } else if (u.pane == PANE_POINTER) {
    plain(W::Section, Tr(L"Movement", L"Bewegung"));
    plain(W::CardBegin);
    slider(Tr(L"Speed", L"Geschwindigkeit"), 0, 9, &s.pointerSpeed,
           [](int v) { return std::to_wstring(v + 1) + Tr(L" of 10", L" von 10"); }, Effect::None,
           [h] { return h->HasPointerSpeed(); });
    segmented(Tr(L"Stabilizer", L"Stabilisator"), Tr(L"Calms a trembling hand", L"Beruhigt eine zittrige Hand"),
              {Tr(L"Off", L"Aus"), Tr(L"Light", L"Leicht"), Tr(L"Medium", L"Mittel"), Tr(L"Strong", L"Stark")}, false,
              [&s] { return s.steady; }, [&s](int i) { s.steady = i; });
    toggle(Tr(L"Start in the middle of the screen", L"In der Bildschirmmitte beginnen"),
           Tr(L"After a short pause", L"Nach einer kurzen Pause"), &s.recenter);
    toggle(Tr(L"Back to the middle on every slide", L"Bei jeder Folie zurück in die Mitte"),
           Tr(L"When you turn the slide with the remote", L"Wenn du mit dem Spotlight weiterblätterst"),
           &s.centerOnSlide);
    plain(W::CardEnd);
    plain(W::Section, Tr(L"While an effect is on", L"Während ein Effekt läuft"));
    plain(W::CardBegin);
    toggle(Tr(L"Hide the pointer", L"Mauszeiger ausblenden"),
           Tr(L"The effect shows where you point", L"Der Effekt zeigt, wohin du zeigst"), &s.hideCursor);
    toggle(Tr(L"Leave the effect on after letting go", L"Effekt nach dem Loslassen stehen lassen"),
           Tr(L"A short press or the next slide ends it", L"Kurzer Druck oder die nächste Folie beendet ihn"),
           &s.freeze);
    plain(W::CardEnd);
  } else if (u.pane == PANE_TALK) {
    plain(W::Section, Tr(L"Timer", L"Timer"));
    plain(W::CardBegin);
    toggle(Tr(L"Start with the first Next", L"Mit dem ersten „Weiter“ starten"),
           Tr(L"As soon as a presentation is running", L"Sobald eine Präsentation läuft"), &s.timerOn);
    const auto mins = [](int v) { return std::to_wstring(v) + Tr(L" min", L" Min."); };
    const auto before = [mins](int v) { return v ? mins(v) : std::wstring(Tr(L"Off", L"Aus")); };
    slider(Tr(L"Length of the talk", L"Länge des Vortrags"), 1, 120, &s.talkMinutes, mins, Effect::None);
    ws.back().step = 1;
    slider(Tr(L"First reminder", L"Erste Erinnerung vorher"), 0, 30, &s.remind1, before, Effect::None);
    slider(Tr(L"Second reminder", L"Zweite Erinnerung vorher"), 0, 30, &s.remind2, before, Effect::None);
    buttons(Tr(L"Vibrates twice as a reminder, four times at the end",
               L"Vibriert zweimal zur Erinnerung, viermal am Ende"), L"",
            {h->TimerRunning() ? Tr(L"Stop", L"Stoppen") : Tr(L"Start now", L"Jetzt starten")},
            [h](int) { h->ToggleTimer(); });
    ws.back().live = [h] { return h->TimerLine(); };
    segmented(Tr(L"Show on your own screen", L"Auf deinem Bildschirm zeigen"),
              Tr(L"With two screens, never to the audience", L"Bei zwei Bildschirmen, nie auf der Leinwand"),
              {Tr(L"Nothing", L"Nichts"), Tr(L"Timer", L"Timer"), Tr(L"Time of day", L"Uhrzeit")}, false,
              [&s] { return s.ownScreen; }, [&s](int i) { s.ownScreen = i; });
    plain(W::CardEnd);
    plain(W::Section, Tr(L"Take a breath", L"Durchatmen"));
    plain(W::CardBegin);
    buttons(Tr(L"Calm down before the talk", L"Vor dem Vortrag zur Ruhe kommen"),
            Tr(L"75 seconds. Two pulses: breathe in, one: out.",
               L"75 Sekunden. Zweimal vibrieren: einatmen, einmal: aus."),
            {h->BreathMs() >= 0 ? Tr(L"Stop", L"Stoppen") : Tr(L"Start", L"Starten")},
            [h](int) { h->ToggleBreath(); });
    ws.back().type = W::Breathe;
    plain(W::CardEnd);
  } else if (u.pane == PANE_GENERAL) {
    plain(W::Section, Tr(L"Vibration in the remote", L"Vibration im Spotlight"));
    plain(W::CardBegin);
    segmented(Tr(L"Vibrate", L"Vibrieren"), L"",
              {Tr(L"Never", L"Nie"), Tr(L"On hard press", L"Bei festem Druck"),
               Tr(L"On every press", L"Bei jedem Druck")},
              false, [&s] { return int(s.haptics); }, [&s](int i) { s.haptics = HapticMode(i); });
    // The Spotlight 2 only vibrates softly even at full strength: nothing to choose there.
    if (!single || one) {
      slider(Tr(L"Strength", L"Stärke"), 0, 100, &s.hapticStrength, Pct, Effect::None);
      if (!single) ws.back().sub = Tr(L"Spotlight 1 only", L"Nur Spotlight 1");
    }
    slider(Tr(L"Alarm at a time of day", L"Alarm zu einer Uhrzeit"), 0, 288, &s.alarmAt,
           [](int v) -> std::wstring {
             if (!v) return Tr(L"Off", L"Aus");
             wchar_t t[8];
             swprintf(t, 8, L"%d:%02d", (v - 1) * 5 / 60, (v - 1) * 5 % 60);
             return t;
           }, Effect::None);
    ws.back().sub = Tr(L"Vibrates four times, once", L"Vibriert viermal, danach wieder aus");
    ws.back().step = 1;
    ws.back().get = [&s] { return s.alarmAt < 0 ? 0 : s.alarmAt / 5 + 1; };
    ws.back().set = [&s, h](int v) { s.alarmAt = v ? (v - 1) * 5 : -1; h->PrefsChanged(); };
    toggle(Tr(L"Battery alarm", L"Akku-Alarm"),
           Tr(L"Vibrates three times below 15%", L"Vibriert dreimal, sobald unter 15 % übrig sind"), &s.batteryAlarm);
    plain(W::CardEnd);
    plain(W::Section, L"Freelight");
    plain(W::CardBegin);
    toggle(Tr(L"Pause effects", L"Effekte pausieren"),
           Tr(L"The remote then works as if Freelight was not running",
              L"Der Spotlight verhält sich dann wie ohne Freelight"), &s.paused);
    {
      Widget w;
      w.type = W::Toggle;
      w.label = Tr(L"Start with Windows", L"Mit Windows starten");
      w.sub = Tr(L"Runs quietly next to the clock", L"Läuft unauffällig neben der Uhr");
      w.get = [h] { return h->Autostart() ? 1 : 0; };
      w.set = [h](int v) { h->SetAutostartPref(v != 0); };
      add(w);
    }
    buttons(Tr(L"Factory settings", L"Werkseinstellungen"),
            Tr(L"Puts buttons, effects and everything else back", L"Setzt Tasten, Effekte und alles andere zurück"),
            {Tr(L"Reset…", L"Zurücksetzen …")}, [h](int) { h->ResetSettings(g_ui->hwnd); });
    plain(W::CardEnd);
  } else {
    auto shows = [&](Effect e) -> std::wstring {
      return e == Effect::None ? Tr(L"Nothing", L"Nichts") : EffectName(e);
    };
    plain(W::Section, one ? Tr(L"With the Spotlight 1", L"Mit dem Spotlight 1")
                          : Tr(L"With the Spotlight 2", L"Mit dem Spotlight 2"));
    plain(W::CardBegin);
    info(one ? Tr(L"Hold highlight", L"Highlight halten") : Tr(L"Hold highlight lightly", L"Highlight leicht halten"),
         shows(keys.light));
    if (!one) info(Tr(L"Press highlight hard", L"Highlight fest drücken"), shows(keys.second));
    for (int g = 0; g < (one ? int(G_ACTION) : int(G_COUNT)); ++g) {
      std::wstring name = GestureName(Gesture(g));
      name[0] = wchar_t(towupper(name[0]));
      if (IsShortPress(g) || keys.act[g] != KeyAction::Default)
        info(name.c_str(), ActionText(keys, Gesture(g)));
    }
    if (!one)
      info(Tr(L"Action, held", L"Action halten"),
           Tr(L"Real laser. Never point it at eyes.", L"Echter Laser. Nie auf Augen richten."));
    info(Tr(L"Esc on the keyboard", L"Esc auf der Tastatur"),
         Tr(L"Ends the effect, clears the drawing", L"Beendet den Effekt, löscht die Zeichnung"));
    plain(W::CardEnd);
    plain(W::CardBegin);
    buttons(Tr(L"A button does not react?", L"Eine Taste reagiert nicht?"),
            Tr(L"The diagnostics pauses Freelight while it is open",
               L"Die Diagnose pausiert Freelight, solange sie offen ist"),
            {Tr(L"Open diagnostics", L"Diagnose öffnen")}, [h](int) { h->OpenDiagnostics(); });
    plain(W::CardEnd);
    plain(W::Section, Tr(L"About Freelight", L"Über Freelight"));
    plain(W::CardBegin);
    info(Tr(L"Author", L"Autor"), L"naturian");
    info(Tr(L"Project", L"Projekt"), L"github.com/naturian/freelight");
    info(Tr(L"Based on", L"Baut auf"), Tr(L"Limelight by raganapa", L"Limelight von raganapa"));
    plain(W::CardEnd);
  }
  u.ws = std::move(ws);
}

constexpr float kColH = 512.f;  // the two cards of the Buttons pane
// Proportions as on the real remotes, seen from above.
RectF RemoteBody(const Widget& w) {
  const float bw = g_ui->model == SPOTLIGHT_1 ? 50.f : 54.f;
  return RectF(w.x + (w.w - bw) / 2, w.y + 24, bw, 210.f);
}
// Highlight, back, next, action (DIP). The Spotlight 1 has no action button.
std::vector<RectF> RemoteKeys(const Widget& w) {
  const RectF b = RemoteBody(w);
  auto round = [&](float cx, float cy, float d) { return RectF(b.X + cx - d / 2, b.Y + cy - d / 2, d, d); };
  if (g_ui->model == SPOTLIGHT_1) return {round(25, 31, 23), round(25, 100, 23), round(25, 65.5f, 39)};
  return {round(27, 39, 49), round(13.8f, 78.5f, 23), round(40.2f, 78.5f, 23),
          RectF(b.X + 51, b.Y + 26, 7, 27)};  // on the right-hand side, near the top
}

// Layout in DIP. Uses a scratch Graphics for text measurement.
void Layout(Graphics& g) {
  Ui& u = *g_ui;
  float ys[3] = {kTop, kTop, kTop};
  auto font = MakeFont(kFont, 13.f);
  for (auto& w : u.ws) {
    float& y = ys[w.col];
    w.x = w.col == 2 ? kMargin + kLeftCol + kColGap : kMargin;
    w.w = w.col == 1 ? kLeftCol : w.col == 2 ? kInner - kLeftCol - kColGap : kInner;
    w.y = y;
    const float left = w.x + kPad, right = w.x + w.w - kPad;
    switch (w.type) {
      case W::Section: w.h = 34; break;
      case W::CardBegin: w.h = 4; break;
      case W::CardEnd: w.h = 4 + 10; break;
      case W::Tiles: w.h = w.label.empty() ? 92.f : 118.f; break;
      case W::Segmented: w.h = w.col == 1 ? 40.f : 58.f; break;
      case W::Toggle: w.h = w.sub.empty() ? 48.f : 52.f; break;
      case W::Info: w.h = 32; break;
      case W::Head: w.h = 36; break;
      case W::Popup: w.h = 44; break;
      case W::Note: w.h = 32; break;
      case W::Buttons: w.h = 56; break;
      case W::Breathe: w.h = 100; break;
      case W::Remote: w.h = 0; break;  // as tall as the other column, see below
      default: w.h = 50; break;
    }
    const float cy = y + w.h / 2;
    w.parts.clear();
    switch (w.type) {
      case W::Segmented: {
        const float segH = 32, total = w.col == 1 ? w.w : w.stacked ? right - left : w.col == 2 ? 330.f : 390.f;
        const float x0 = w.col == 1 ? w.x : right - total, y0 = w.col == 1 ? y : cy - segH / 2;
        w.ctrl = RectF(x0, y0, total, segH);
        const float ow = total / float(w.options.size());
        for (size_t i = 0; i < w.options.size(); ++i)
          w.parts.push_back(RectF(x0 + ow * float(i), y0, ow, segH));
        break;
      }
      case W::Tiles: {
        const float gap = 6, th = 68, y0 = y + w.h - th - 12;
        const float tw = (right - left + gap) / float(w.effects.size()) - gap;
        w.ctrl = RectF(left, y0, right - left, th);
        for (size_t i = 0; i < w.effects.size(); ++i)
          w.parts.push_back(RectF(left + (tw + gap) * float(i), y0, tw, th));
        break;
      }
      case W::Popup:
        w.ctrl = RectF(right - 236, cy - 16, 236, 32);
        w.parts.push_back(w.ctrl);
        break;
      case W::Slider:
        w.ctrl = RectF(right - 64 - 330, cy - 14, 330, 28);
        w.parts.push_back(w.ctrl);
        break;
      case W::Toggle:
        w.ctrl = RectF(right - 44, cy - 11, 44, 22);
        w.parts.push_back(RectF(w.x + 6, y + 3, w.w - 12, w.h - 6));
        break;
      case W::Swatches: {
        const float d = 28, gap = 14;
        float x = right - 64 - 330;
        w.ctrl = RectF(x, cy - d / 2, w.colors.size() * (d + gap) - gap, d);
        for (size_t i = 0; i < w.colors.size(); ++i, x += d + gap)
          w.parts.push_back(RectF(x, cy - d / 2, d, d));
        break;
      }
      case W::Breathe:
      case W::Buttons: {
        float total = 0;
        std::vector<float> widths;
        for (auto& o : w.options) {
          widths.push_back(MeasureW(g, o, *font) / K() + 36);
          total += widths.back() + 10;
        }
        float x = w.label.empty() ? w.x : right - total + 10;
        for (float bw : widths) {
          w.parts.push_back(RectF(x, cy - 17, bw, 34));
          x += bw + 10;
        }
        break;
      }
      case W::Info:
        if (w.press >= 0) w.parts.push_back(RectF(w.x + 6, y, w.w - 12, w.h));  // only for its demo
        break;
      default:
        break;
    }
    y += w.h;
  }
  if (u.pane == PANE_BUTTONS && ys[2] < kTop + kColH) {  // both cards end at the same height
    for (auto& w : u.ws)
      if (w.col == 2 && w.type == W::CardEnd) w.y += kTop + kColH - ys[2];
    ys[2] = kTop + kColH;
  }
  for (auto& w : u.ws) {
    if (w.type != W::Remote) continue;
    w.h = ys[2] - 10 - w.y;
    for (const RectF& k : RemoteKeys(w)) w.parts.push_back(Grow(k, k.Width < 10 ? 7.f : k.Width < 30 ? 1.5f : 0.f));
  }
  u.contentH = std::max({ys[0], ys[1], ys[2]});
}

float ViewH() {
  RECT rc;
  GetClientRect(g_ui->hwnd, &rc);
  return (rc.bottom - rc.top) / K();
}

float MaxScroll() { return std::max(0.f, g_ui->contentH - ViewH()); }

bool Enabled(const Widget& w) { return !w.enabled || w.enabled(); }

bool Interactive(const Widget& w) {  // reachable with the keyboard
  return !w.parts.empty() && w.type != W::Remote && Enabled(w);
}

bool Animations() {
#ifdef FREELIGHT_UI_PREVIEW  // to try it without changing Windows
  if (GetEnvironmentVariableW(L"FREELIGHT_STILL", nullptr, 0)) return false;
#endif
  BOOL on = TRUE;
  SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0);
  return on != FALSE;
}

// ---------------------------------------------------------------- demo
// What the left column of the Buttons pane shows: the press the pointer or the keyboard is on, and what it does.
demo::What DemoOfAction(Model m, int press, KeyAction a) {
  const KeyPrefs& k = g_ui->host->Prefs().keys[m];
  demo::What d;
  d.model = m;
  d.press = press;
  d.action = a;
  if (a == KeyAction::Custom && k.act[press] == a) d.chord = k.chord[press];
  return d;
}

bool MenuOpen(int press) { return g_ui->menuPress == press && g_ui->menuModel == g_ui->model; }

demo::What DemoOfMenu() {
  Ui& u = *g_ui;
  const bool on = u.menuEntry >= 0 && u.menuEntry < int(u.menuActions.size());
  return DemoOfAction(u.menuModel, u.menuPress,
                      on ? u.menuActions[size_t(u.menuEntry)] : u.host->Prefs().keys[u.menuModel].act[u.menuPress]);
}

demo::What DemoOf(int idx, int part) {
  Ui& u = *g_ui;
  demo::What d;
  if (idx < 0 || idx >= int(u.ws.size())) return d;
  const Widget& w = u.ws[size_t(idx)];
  const KeyPrefs& k = u.host->Prefs().keys[u.model];
  d.model = u.model;
  if (w.type == W::Remote) {
    const int press[] = {demo::kLight, G_BACK, G_NEXT, G_ACTION};
    if (part < 0 || part > 3) return d;
    d.press = press[part];
  } else {
    d.press = w.press;
  }
  if (d.press == demo::kLight) d.effect = k.light;
  else if (d.press == demo::kHard) d.effect = k.second;
  else if (d.press >= 0 && d.press < G_COUNT) return DemoOfAction(u.model, d.press, k.act[d.press]);
  if (w.type == W::Tiles && part >= 0 && part < int(w.effects.size())) d.effect = w.effects[size_t(part)];
  return d;
}

bool Told() {
  const Ui& u = *g_ui;
  return u.told && u.pane == PANE_BUTTONS && u.told.model == u.model && NowMs() < u.toldUntil;
}

demo::What DemoTarget() {
  Ui& u = *g_ui;
  if (Told()) return u.told;
  if (u.pane != PANE_BUTTONS || u.host->RemoteButtons(u.model)) return {};  // the real button lights up instead
  if (u.menuPress >= 0) return MenuOpen(u.menuPress) ? DemoOfMenu() : demo::What();
  if (u.hover >= 0)
    if (const demo::What d = DemoOf(u.hover, u.hoverPart)) return d;
  if (u.row >= 0) return DemoOf(u.row, -1);
  if (u.showFocus && u.focus >= 0 && GetFocus() == u.hwnd) return DemoOf(u.focus, -1);
  return {};
}

constexpr int kDemoRuns = 3;  // then it rests on one picture

bool DemoMoves(double now) {
  Ui& u = *g_ui;
  return u.demo && Animations() && !u.demoTold && now - u.demoStart < kDemoRuns * demo::Length(u.demo, u.host->Prefs());
}

demo::Frame DemoFrame() {
  Ui& u = *g_ui;
#ifdef FREELIGHT_UI_PREVIEW
  if (g_previewMs > 0) return demo::At(u.demo, u.host->Prefs(), g_previewMs);
  if (g_previewMs < 0) return demo::Still(u.demo, u.host->Prefs());
#endif
  const double now = NowMs();
  if (u.demoTold) {  // the real remote is in the hand: here only what comes of it
    const demo::Take t = demo::Once(u.demo, u.host->Prefs());
    demo::Frame f = Animations() ? demo::At(u.demo, u.host->Prefs(), std::min(t.from + now - u.demoStart, t.to))
                                 : demo::Still(u.demo, u.host->Prefs());
    f.buttons = 0;
    f.ring = -1;
    f.swayX = f.swayY = 0;
    f.upDown = f.around = f.laser = false;
    return f;
  }
  return DemoMoves(now) ? demo::At(u.demo, u.host->Prefs(), now - u.demoStart) : demo::Still(u.demo, u.host->Prefs());
}

void InvalidateDemo() {
  for (const Widget& w : g_ui->ws) {
    if (w.type != W::Remote) continue;
    const RectF r = Px(RectF(w.x, w.y, w.w, w.h));
    const RECT rc{LONG(r.X) - 1, LONG(r.Y) - 1, LONG(r.X + r.Width) + 2, LONG(r.Y + r.Height) + 2};
    InvalidateRect(g_ui->hwnd, &rc, FALSE);
  }
}

// Shows what the pointer or the keyboard is on by now. Runs by itself for as long as something moves.
void DemoTick() {
  Ui& u = *g_ui;
  const double now = NowMs();
  if (u.demoTold) {
    const int press = u.told.press;
    const LPARAM hold = press == demo::kLight ? BTN_SOFT : press == demo::kHard ? BTN_HARD : press == G_BACK_HOLD ? BTN_BACK_HOLD
                        : press == G_NEXT_HOLD ? BTN_NEXT_HOLD : 0;
    if (Told() && (u.host->RemoteButtons(u.model) & hold)) u.toldUntil = std::max(u.toldUntil, now + 1000);  // still held
    if (!Told()) {
      u.demoTold = false;
      u.demo = u.demoNext = demo::What();
      InvalidateDemo();
    }
  }
  const demo::What want = DemoTarget();
  if (want != u.demoNext) {
    u.demoNext = want;
    u.demoSince = now;
  }
  // Not for everything the pointer passes on its way.
  const double wait = !Animations() || u.host->RemoteButtons(u.model) ? 0 : want ? 120 : 300;
  if (u.demo != u.demoNext && now - u.demoSince >= wait) {
    u.demo = u.demoNext;
    u.demoStart = now;
    InvalidateDemo();
  }
  const bool runs = u.demo != u.demoNext || DemoMoves(now) || u.demoTold;
  if (runs == u.demoTimer) return;  // setting it again would put it off, and again with every move of the mouse
  u.demoTimer = runs;
  if (runs) SetTimer(u.hwnd, 2, 15, nullptr);
  else KillTimer(u.hwnd, 2);
}

void PointAgain();

void StartAnim() {
  if (!Animations()) {
    g_ui->scroll = g_ui->scrollTarget;
    g_ui->toggleAnim.clear();
    PointAgain();
    InvalidateRect(g_ui->hwnd, nullptr, FALSE);
    return;
  }
  if (!g_ui->animating) {
    g_ui->animating = true;
    SetTimer(g_ui->hwnd, 1, 15, nullptr);
  }
}

// ---------------------------------------------------------------- paint
// A small picture of what the effect does to a slide.
void DrawEffect(Graphics& g, Effect e, RectF r, bool en) {
  const Theme& t = g_ui->th;
  const Settings& s = g_ui->host->Prefs();
  const float k = K();
  const BYTE a = en ? 255 : 110;
  // What is drawn has to stand out: a white pen on dark, a black one on light.
  const bool onDark = e == Effect::Laser ? demo::OnDark(s.laserColor, t.dark)
                      : e == Effect::Draw ? demo::OnDark(s.penColor, t.dark) : t.dark;
  const Color paper = Rgb(onDark ? demo::kDarkPaper : demo::kLightPaper, a), ink = Rgb(onDark ? 0x8E9AA9 : 0x98A3B1, a);
  const Color night = Rgb(t.dark ? 0x101215 : 0x353B44, a);
  auto lines = [&](float dx, float scale) {
    for (int i = 0; i < 3; ++i)
      FillRound(g, RectF(r.X + dx + 6 * k, r.Y + (6 + 7 * i * scale) * k,
                         (i == 2 ? 20 : 32) * scale * k, 3 * scale * k), 1.5f * k, ink);
  };
  const bool dims = e == Effect::Spotlight || e == Effect::Squarelight;
  if (e == Effect::None) {
    StrokeRound(g, Grow(r, -0.75f * k), 4 * k, ink, 1.5f * k);
    Pen p(ink, 1.5f * k);
    g.DrawLine(&p, r.X + 15 * k, r.Y + r.Height - 7 * k, r.X + r.Width - 15 * k, r.Y + 7 * k);
    return;
  }
  FillRound(g, r, 4 * k, dims ? night : paper);
  const float cx = r.X + r.Width / 2, cy = r.Y + r.Height / 2;
  SolidBrush light(Rgb(0xFFFFFF, a));
  if (e == Effect::Spotlight) {
    g.FillEllipse(&light, cx - 10 * k, cy - 10 * k, 20 * k, 20 * k);
  } else if (e == Effect::Squarelight) {
    FillRound(g, RectF(cx - 14 * k, cy - 8 * k, 28 * k, 16 * k), 2 * k, Rgb(0xFFFFFF, a));
  } else if (e == Effect::Magnifier) {
    lines(0, 1);
    SolidBrush lens(Rgb(t.dark ? 0x20262D : 0xFFFFFF, a));
    g.FillEllipse(&lens, cx - 5 * k, cy - 11 * k, 22 * k, 22 * k);
    FillRound(g, RectF(cx + 0 * k, cy - 5 * k, 12 * k, 4 * k), 2 * k, ink);
    FillRound(g, RectF(cx + 0 * k, cy + 2 * k, 9 * k, 4 * k), 2 * k, ink);
    Pen ring(t.dark ? Rgb(0xE6EBF1, a) : night, 2 * k);
    g.DrawEllipse(&ring, cx - 5 * k, cy - 11 * k, 22 * k, 22 * k);
  } else if (e == Effect::Laser) {
    lines(0, 1);
    SolidBrush glow(Rgb(s.laserColor, BYTE(a / 3))), dot(Rgb(s.laserColor, a));
    g.FillEllipse(&glow, cx + 1 * k, cy - 8 * k, 16 * k, 16 * k);
    g.FillEllipse(&dot, cx + 5 * k, cy - 4 * k, 8 * k, 8 * k);
  } else {
    Pen pen(Rgb(s.penColor, a), 2.5f * k);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    g.DrawBezier(&pen, r.X + 8 * k, r.Y + 21 * k, r.X + 18 * k, r.Y - 4 * k, r.X + 28 * k,
                 r.Y + 38 * k, r.X + r.Width - 8 * k, r.Y + 9 * k);
  }
}

void DrawTick(Graphics& g, float cx, float cy, float rad, const Color& fill, const Color& mark) {
  SolidBrush b(fill);
  g.FillEllipse(&b, cx - rad, cy - rad, 2 * rad, 2 * rad);
  Pen p(mark, rad * 0.28f);
  p.SetStartCap(Gdiplus::LineCapRound);
  p.SetEndCap(Gdiplus::LineCapRound);
  PointF pts[] = {PointF(cx - rad * 0.45f, cy + rad * 0.02f), PointF(cx - rad * 0.1f, cy + rad * 0.38f),
                  PointF(cx + rad * 0.48f, cy - rad * 0.34f)};
  g.DrawLines(&p, pts, 3);
}

// The small screen of a demo.
void DrawShapes(Graphics& g, const std::vector<demo::Shape>& shapes, RectF r) {
  using demo::Shape;
  const Gdiplus::GraphicsState outside = g.Save();
  g.SetClip(r, Gdiplus::CombineModeIntersect);
  g.TranslateTransform(r.X, r.Y);
  g.ScaleTransform(r.Width / demo::kW, r.Height / demo::kH);
  g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
  Gdiplus::GraphicsState inside = 0;
  for (const Shape& s : shapes) {
    const RectF b(s.x, s.y, s.w, s.h);
    const Color c = Rgb(s.rgb, BYTE(Clamp(s.a, 0.f, 1.f) * 255 + 0.5f));
    std::vector<PointF> pts;
    for (const demo::Point& p : s.pts) pts.push_back(PointF(p.x, p.y));
    SolidBrush fill(c);
    Pen pen(c, s.stroke);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    GraphicsPath p;
    switch (s.kind) {
      case Shape::Box:
        RoundPath(p, b, s.r);
        if (s.stroke > 0) g.DrawPath(&pen, &p);
        else g.FillPath(&fill, &p);
        break;
      case Shape::Oval:
        if (s.stroke > 0) g.DrawEllipse(&pen, b);
        else g.FillEllipse(&fill, b);
        break;
      case Shape::Line:
        if (pts.size() > 1) g.DrawLines(&pen, pts.data(), int(pts.size()));
        break;
      case Shape::Area:
        g.FillPolygon(&fill, pts.data(), int(pts.size()));
        break;
      case Shape::Text: {
        const std::unique_ptr<Font> f = MakeFont(s.bold ? kFontSemi : kFont, s.size / K());
        Text(g, s.text, *f, Grow(b, 4), c, StringAlignmentCenter);
        break;
      }
      case Shape::Dim:
        p.AddRectangle(RectF(-1, -1, demo::kW + 2, demo::kH + 2));
        RoundPath(p, b, s.r);
        g.FillPath(&fill, &p);  // what is inside both stays free
        break;
      case Shape::Clip:
        inside = g.Save();
        p.AddEllipse(b);
        g.SetClip(&p, Gdiplus::CombineModeIntersect);
        break;
      case Shape::Unclip:
        g.Restore(inside);
        break;
    }
  }
  g.Restore(outside);
}

// The same with smoothly rounded corners.
void DrawScreen(Graphics& g, const std::vector<demo::Shape>& shapes, RectF r, float rad, const Color& behind) {
  const Theme& t = g_ui->th;
  DrawShapes(g, shapes, r);
  GraphicsPath corners;
  corners.AddRectangle(Grow(r, 1));
  RoundPath(corners, r, rad);
  SolidBrush b(behind);
  g.FillPath(&b, &corners);
  StrokeRound(g, r, rad, t.track, 1.f);
}

// The remote, live: what is pressed lights up. Or a demo of one press.
void DrawRemote(Graphics& g, const Widget& w, const Font& fHead, const Font& fSmall) {
  Ui& u = *g_ui;
  const Theme& t = u.th;
  const float k = K();
  const bool one = u.model == SPOTLIGHT_1;
  const bool on = u.host->RemoteConnected(u.model);
  const LPARAM really = on ? u.host->RemoteButtons(u.model) : 0;
  const bool demo = u.demo && (u.demoTold || !really);
  const demo::Frame shown = demo ? DemoFrame() : demo::Frame();
  const LPARAM now = demo && !u.demoTold ? shown.buttons : really;
  const bool hard = (now & BTN_HARD) != 0, soft = (now & BTN_SOFT) && !hard;
  RectF card = Px(RectF(w.x, w.y, w.w, w.h));
  FillRound(g, card, 10 * k, t.card);
  StrokeRound(g, card, 10 * k, t.cardBorder, 1.f);

  const RectF body = RemoteBody(w);
  const std::vector<RectF> keys = RemoteKeys(w);
  const Gdiplus::GraphicsState still = g.Save();
  g.SetClip(card, Gdiplus::CombineModeIntersect);
  if (demo) {  // held at its lower end and moved
    const RectF b = Px(body);
    const float px = b.X + b.Width / 2, py = b.Y + b.Height;
    const float shake = shown.buzz > 0 && Animations() ? 1.6f * std::sin(float(std::fmod(NowMs(), 60.0)) / 60 * 6.2832f) : 0.f;
    g.TranslateTransform(px + (shown.swayX * 6 + shake) * k, py + (shown.swayY * 7 - std::fabs(shown.swayX) * 2) * k);
    g.RotateTransform(shown.swayX * 8);
    g.TranslateTransform(-px, -py);
    if (shown.laser) {
      const float top = b.Y + 1 * k;
      for (float width : {7.f, 2.f}) {
        Pen beam(Rgb(0xFF2020, width > 3 ? 70 : 255), width * k);
        g.DrawLine(&beam, px, top, px, top - 60 * k);
      }
    }
  }
  const BYTE a = on ? 255 : 110;
  const Color chosen = Rgb(0xFFFFFF, on ? 240 : 150);  // the button whose settings are shown
  const Color rim = Rgb(t.dark ? 0x8A8D92 : 0x55585C, a);
  auto centre = [](const RectF& r) { return PointF(r.X + r.Width / 2, r.Y + r.Height / 2); };
  // Metal: darker towards the edges.
  auto metal = [&](const RectF& r, float rad, uint32_t edge, uint32_t middle) {
    GraphicsPath p;
    RoundPath(p, r, rad);
    Gdiplus::LinearGradientBrush b(PointF(r.X - 1, 0), PointF(r.X + r.Width + 1, 0), Rgb(edge, a), Rgb(edge, a));
    const Color colors[] = {Rgb(edge, a), Rgb(middle, a), Rgb(edge, a)};
    const Gdiplus::REAL stops[] = {0.f, 0.55f, 1.f};
    b.SetInterpolationColors(colors, stops, 3);
    g.FillPath(&b, &p);
    Pen o(rim, 1.f * k);
    g.DrawPath(&o, &p);
  };
  // A round key; lit = pressed right now.
  auto roundKey = [&](const RectF& r, uint32_t top, uint32_t bottom, bool lit, bool marked) {
    if (lit) {
      SolidBrush b(t.accent);
      g.FillEllipse(&b, r);
    } else {
      Gdiplus::LinearGradientBrush b(PointF(0, r.Y - 1), PointF(0, r.Y + r.Height + 1), Rgb(top, a), Rgb(bottom, a));
      g.FillEllipse(&b, r);
      Pen o(marked ? chosen : Rgb(0x1A1A1A, BYTE(a * 3 / 4)), (marked ? 2.f : 1.f) * k);
      g.DrawEllipse(&o, marked ? Grow(r, -1 * k) : r);
    }
  };
  auto arrow = [&](const RectF& r, float d, float size, const Color& c) {
    const PointF m = centre(r);
    Pen p(c, 1.8f * k);
    p.SetStartCap(Gdiplus::LineCapRound);
    p.SetEndCap(Gdiplus::LineCapRound);
    PointF pts[] = {PointF(m.X - d * size * 0.5f * k, m.Y - size * k), PointF(m.X + d * size * 0.6f * k, m.Y),
                    PointF(m.X - d * size * 0.5f * k, m.Y + size * k)};
    g.DrawLines(&p, pts, 3);
  };

  const RectF bodyPx = Px(body);
  if (one) {
    metal(bodyPx, 4 * k, 0x5E6063, 0x8E9094);
  } else {
    const bool lit = (now & (BTN_ACTION | BTN_ACTION_SHORT)) != 0;
    const RectF side = Px(keys[3]);  // the action button sticks out of the side
    FillRound(g, side, 2 * k, lit ? t.accent : Rgb(t.dark ? 0x9A9DA2 : 0x1C1C1C, a));
    if (lit || u.key == 2) StrokeRound(g, Grow(side, 2.5f * k), 4 * k, lit ? t.accent : t.text, 2 * k);
    metal(bodyPx, 18 * k, 0x262626, 0x4C4C4C);
    FillRound(g, Px(RectF(body.X + body.Width / 2 - 2, body.Y + body.Height * 0.752f - 1, 4, 2)), 1 * k,
              Rgb(0xFFFFFF, a));  // the status light
  }

  const RectF pad = Px(keys[0]);
  if (hard)
    for (int i = 1; i <= 2; ++i) {
      Pen p(Fade(t.accent, i == 1 ? 130 : 70), 2 * k);
      g.DrawEllipse(&p, Grow(pad, (i == 1 ? 9 : 15) * k));
    }
  roundKey(pad, one ? 0x7C7E82 : 0x2C2C2C, one ? 0x86888C : 0x7E7E7E, hard, u.key == 0);
  if (soft || (now & (BTN_TAP | BTN_DOUBLETAP))) {
    SolidBrush b(Fade(t.accent, 120));
    g.FillEllipse(&b, pad);
    Pen p(t.accent, 3 * k);
    g.DrawEllipse(&p, Grow(pad, -1.5f * k));
  }
  if (one) {  // its symbol: a dot in a circle
    const PointF m = centre(pad);
    const Color c = hard || soft ? Rgb(0xFFFFFF) : Rgb(0x2E2F31, a);
    Pen p(c, 1.6f * k);
    g.DrawEllipse(&p, m.X - 4 * k, m.Y - 4 * k, 8 * k, 8 * k);
    SolidBrush b(c);
    g.FillEllipse(&b, m.X - 1.5f * k, m.Y - 1.5f * k, 3 * k, 3 * k);
  }
  const LPARAM bits[] = {0, BTN_BACK | BTN_BACK_HOLD, BTN_NEXT | BTN_NEXT_HOLD};
  for (size_t i = 1; i < 3; ++i) {
    const RectF r = Px(keys[i]);
    const bool lit = (now & bits[i]) != 0, big = one && i == 2;
    if (one && !big) roundKey(r, 0x7C7E82, 0x86888C, lit, u.key == 1);
    else roundKey(r, 0x2A2A2A, big ? 0x3C3E40 : 0x333333, lit, u.key == 1);
    arrow(r, i == 2 ? 1.f : -1.f, big ? 6.f : 4.f,
          lit ? t.accentText : one && !big ? Rgb(0x2E2F31, a) : Rgb(0xC8C8C8, a));
  }

  if (shown.ring >= 0) {
    const RectF& r = keys[(shown.ringAt & (BTN_BACK | BTN_BACK_HOLD)) ? 1 : (shown.ringAt & (BTN_NEXT | BTN_NEXT_HOLD)) ? 2
                          : (shown.ringAt & (BTN_ACTION | BTN_ACTION_SHORT)) && !one ? 3 : 0];
    const PointF m = centre(Px(r));
    const float rad = (std::min(r.Width, r.Height) / 2 + 3 + 16 * shown.ring) * k;
    Pen p(Fade(t.accent, BYTE(220 * (1 - shown.ring))), 2.5f * k);
    g.DrawEllipse(&p, m.X - rad, m.Y - rad, 2 * rad, 2 * rad);
  }
  g.Restore(still);

  if (shown.buzz > 0) {  // it vibrates: arcs on both sides
    for (int i = 0; i < 2; ++i) {
      Pen p(Fade(t.accent, i ? 130 : 240), 2.6f * k);
      p.SetStartCap(Gdiplus::LineCapRound);
      p.SetEndCap(Gdiplus::LineCapRound);
      const PointF m = centre(bodyPx);
      const float rad = (body.Width / 2 + 13 + 9 * i) * k;
      g.DrawArc(&p, m.X - rad, m.Y - rad, 2 * rad, 2 * rad, -28, 56);
      g.DrawArc(&p, m.X - rad, m.Y - rad, 2 * rad, 2 * rad, 152, 56);
    }
  }
  if (shown.upDown) {  // beside it: which way it is moved
    const float gap = 13, cx = w.x + (shown.around ? 22 : 28), cy = body.Y + body.Height * 0.62f;
    auto head = [&](float dx, float dy, float way) {
      const PointF m = centre(Px(RectF(cx + dx * gap, cy + dy * gap, 0, 0)));
      Pen p(way > 0.12f ? t.accent : t.track, (way > 0.12f ? 2.6f : 2.f) * k);
      p.SetStartCap(Gdiplus::LineCapRound);
      p.SetEndCap(Gdiplus::LineCapRound);
      p.SetLineJoin(Gdiplus::LineJoinRound);
      const float s = 5 * k;
      PointF pts[] = {PointF(m.X - dx * s - dy * s, m.Y - dy * s - dx * s), m, PointF(m.X - dx * s + dy * s, m.Y - dy * s + dx * s)};
      g.DrawLines(&p, pts, 3);
    };
    head(0, -1, -shown.swayY);
    head(0, 1, shown.swayY);
    if (shown.around) {
      head(-1, 0, -shown.swayX);
      head(1, 0, shown.swayX);
    }
  }

  const float ly = w.y + 24 + 210 + 12;
  if (demo) {
    const float left = w.x + 14, wide = w.w - 28, high = wide * demo::kH / demo::kW;
    Text(g, demo::Title(u.demo), fHead, Px(RectF(left - 2, ly - 3, wide + 12, 22)), t.text);
    const RectF screen = Px(RectF(left, ly + 23, wide, high));
    DrawScreen(g, shown.shapes, screen, 5 * k, t.card);
    Text(g, demo::Says(u.demo, u.host->Prefs()), fSmall, Px(RectF(left - 2, ly + 23 + high + 7, wide + 6, 74)), t.sub, StringAlignmentNear,
         StringAlignmentNear, true);
    return;
  }
  // Below it what is pressed right now, by its name: light and hard look much the same.
  const wchar_t* name = hard                                        ? Tr(L"Hard press", L"Fester Druck")
                        : soft                                      ? one ? Tr(L"Hold", L"Halten") : Tr(L"Light press", L"Leichter Druck")
                        : now & (BTN_TAP | BTN_DOUBLETAP)           ? Tr(L"Short press", L"Kurzer Druck")
                        : now & (BTN_BACK | BTN_BACK_HOLD)          ? Tr(L"Back", L"Zurück")
                        : now & (BTN_NEXT | BTN_NEXT_HOLD)          ? Tr(L"Next", L"Weiter")
                        : !one && now & (BTN_ACTION | BTN_ACTION_SHORT) ? L"Action" : nullptr;
  if (name) {
    Text(g, name, fHead, Px(RectF(w.x + 14, ly - 3, w.w - 28, 22)), t.text, StringAlignmentCenter);
    return;
  }
  const wchar_t* hint = Tr(L"Press a button on the remote or point at an action to see here what it does.",
                           L"Drück eine Taste am Spotlight oder zeig auf eine Aktion, dann siehst du hier, was passiert.");
  if (!on) {
    Text(g, Tr(L"Not connected. Press a button on the remote.", L"Nicht verbunden. Drück eine Taste am Spotlight."), fSmall,
         Px(RectF(w.x + 14, ly, w.w - 28, 54)), t.text, StringAlignmentCenter, StringAlignmentNear, true);
  }
  Text(g, hint, fSmall, Px(RectF(w.x + 14, on ? ly : ly + 60, w.w - 28, 90)), t.sub, StringAlignmentCenter, StringAlignmentNear, true);
}

void Paint(HDC dc, const RECT* only = nullptr) {
  Ui& u = *g_ui;
  RECT rc;
  GetClientRect(u.hwnd, &rc);
  const int W_ = rc.right, H_ = rc.bottom;
  if (W_ <= 0 || H_ <= 0) return;
  if (!u.back || u.backW != W_ || u.backH != H_) {
    if (u.back) {
      DeleteDC(u.backDc);
      DeleteObject(u.back);
    }
    u.back = CreateCompatibleBitmap(dc, W_, H_);
    u.backDc = CreateCompatibleDC(dc);
    SelectObject(u.backDc, u.back);
    u.backW = W_;
    u.backH = H_;
  }
  Graphics g(u.backDc);
  RECT part{0, 0, W_, H_};
  if (only) IntersectRect(&part, &part, only);
  g.SetClip(Gdiplus::Rect(part.left, part.top, part.right - part.left, part.bottom - part.top));
  g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
  g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
  g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
  const Theme& t = u.th;
  g.Clear(t.bg);

  const float k = K();
  auto fBody = MakeFont(kFont, 14.f);
  auto fSmall = MakeFont(kFont, 12.5f);
  auto fCtl = MakeFont(kFont, 13.f);
  auto fCtlB = MakeFont(kFontSemi, 13.f);
  auto fSection = MakeFont(kFontSemi, 14.f);
  auto fTitle = MakeFont(kFontSemi, 22.f);
  const Color well = t.dark ? Rgb(0x1F1F1F) : Rgb(0xE9E9EB);
  auto ring = [&](RectF r, float rad) { StrokeRound(g, Grow(r, 3 * k), rad + 3 * k, t.text, 2 * k); };
  auto focused = [&](int i, int p) {
    return u.showFocus && u.focus == i && (p < 0 || u.focusPart == p);
  };

  // cards: find begin/end pairs and paint backgrounds first
  for (size_t i = 0; i < u.ws.size(); ++i) {
    if (u.ws[i].type != W::CardBegin) continue;
    size_t j = i;
    while (j < u.ws.size() && u.ws[j].type != W::CardEnd) ++j;
    if (j >= u.ws.size()) break;
    const Widget& a = u.ws[i];
    RectF r = Px(RectF(a.x, a.y, a.w, u.ws[j].y + 4 - a.y));
    FillRound(g, r, 10 * k, t.card);
    StrokeRound(g, r, 10 * k, t.cardBorder, 1.f);
    for (size_t m = i + 1; m + 1 < j; ++m) {
      const Widget& b = u.ws[m];
      if (u.ws[m + 1].type == W::Note || b.type == W::Head) continue;
      Pen sep(t.cardBorder, 1.f);
      RectF l = Px(RectF(b.x + kPad, b.y + b.h, b.w - 2 * kPad, 0));
      g.DrawLine(&sep, l.X, l.Y, l.X + l.Width, l.Y);
    }
  }

  for (size_t i = 0; i < u.ws.size(); ++i) {
    Widget& w = u.ws[i];
    const int id = int(i);
    if ((w.y + w.h - u.scroll) * k < part.top - 8 * k || (w.y - u.scroll) * k > part.bottom + 8 * k ||
        w.x * k > part.right || (w.x + w.w) * k < part.left)
      continue;
    const bool en = Enabled(w);
    const Color& textC = en ? t.text : t.sub;
    const float lx = w.x + kPad, lw = w.w - 2 * kPad;
    const bool hoverHere = u.hover == id && en;

    // labels
    switch (w.type) {
      case W::Section:
        Text(g, w.label, *fSection, Px(RectF(w.x + 2, w.y + 4, w.w - 4, 26)), t.text);
        break;
      case W::Note:
        Text(g, w.label, *fSmall, Px(RectF(lx, w.y, lw, w.h - 4)), t.sub);
        break;
      case W::Info:
        {
          const float at = w.col == 2 ? lw - 236 + 12 : 280.f;
          Text(g, w.label, *fBody, Px(RectF(lx, w.y, at - 10, w.h)), t.text);
          Text(g, w.sub, *fBody, Px(RectF(lx + at, w.y, lw - at, w.h)), t.sub);
        }
        break;
      case W::Head:
        Text(g, w.label, *fSection, Px(RectF(lx, w.y + 8, lw, 24)), t.text);
        break;
      case W::Tiles:
        Text(g, w.label, *fSection, Px(RectF(lx, w.y + 9, lw, 24)), t.text);
        break;
      case W::Breathe: {
        const double ms = u.host->BreathMs();
        const Breath b = Breath::At(ms);
        const RectF o = Px(RectF(lx, w.y + 8, 84, 84));
        const float cx = o.X + o.Width / 2, cy = o.Y + o.Height / 2;
        // Without animations the circle only changes between breathing in and out.
        const float full = Animations() ? b.size : b.phase == Breath::In || b.phase == Breath::Hold ? 1.f : 0.f;
        const float rad = (14 + 28 * full) * k;
        Pen edge(t.track, 1.5f * k);
        g.DrawEllipse(&edge, o);
        SolidBrush halo(Fade(t.accent, 50)), core(t.accent);
        g.FillEllipse(&halo, cx - rad, cy - rad, 2 * rad, 2 * rad);
        g.FillEllipse(&core, cx - rad * .72f, cy - rad * .72f, 1.44f * rad, 1.44f * rad);
        const wchar_t* now = b.phase == Breath::Ready ? Tr(L"Get ready…", L"Gleich geht es los …")
                             : b.phase == Breath::In   ? Tr(L"Breathe in", L"Einatmen")
                             : b.phase == Breath::Hold ? Tr(L"Hold", L"Halten")
                             : b.phase == Breath::Out  ? Tr(L"Breathe out", L"Ausatmen") : w.label.c_str();
        const float tx = lx + 104, room = w.parts[0].X - tx - 8, ty = w.y + w.h / 2 - 21;
        Text(g, now, ms >= 0 ? *fSection : *fBody, Px(RectF(tx, ty, room, 22)), t.text);
        Text(g, w.sub, *fSmall, Px(RectF(tx, ty + 21, room, 19)), t.sub);
        break;
      }
      case W::Remote:
        DrawRemote(g, w, *fCtlB, *fSmall);
        break;
      case W::Segmented:
      case W::Slider:
      case W::Toggle:
      case W::Swatches:
      case W::Popup:
      case W::Buttons: {
        const std::wstring sub = w.live ? w.live() : w.sub;
        const float room = w.stacked ? lw : w.type == W::Segmented || w.type == W::Slider || w.type == W::Popup ||
                                                    w.type == W::Swatches
                                                ? w.ctrl.X - lx - (w.type == W::Popup ? 64 : 8) : w.type == W::Buttons && !w.parts.empty()
                                                ? w.parts[0].X - lx - 8 : lw - 60;
        const float ty = w.stacked ? w.y + 9 : w.y + w.h / 2 - (sub.empty() ? 11.f : 21.f);
        Text(g, w.label, w.stacked ? *fSection : *fBody, Px(RectF(lx, ty, room, 22)), textC);
        Text(g, sub, *fSmall, Px(RectF(lx, ty + 21, room, 19)), t.sub);
        break;
      }
      default:
        break;
    }

    if (w.type == W::Popup || (w.type == W::Info && w.press >= 0)) {  // a picture of what it is set to
      const RectF r = Px(RectF(w.x + w.w - kPad - 236 - 60, w.y + w.h / 2 - 13.5f, 48, 27));
      const demo::What d = w.type == W::Popup && MenuOpen(w.press) ? DemoOfMenu() : DemoOf(id, -1);
      const std::vector<demo::Shape> picture = demo::Picture(d, u.host->Prefs(), t.dark);
      if (picture.empty()) DrawEffect(g, demo::Held(d), r, en);
      else DrawScreen(g, picture, r, 4 * k, t.card);
      if (!en && !picture.empty()) FillRound(g, Grow(r, 0.5f * k), 4 * k, Fade(t.card, 145));
      if (w.type == W::Info && focused(id, -1)) ring(Px(w.parts[0]), 7 * k);
    }

    if (w.type == W::Segmented) {
      RectF r = Px(w.ctrl);
      FillRound(g, r, 8 * k, well);
      const int val = w.get();
      for (size_t p = 0; p < w.parts.size(); ++p) {
        RectF pr = Px(w.parts[p]), in = Grow(pr, -3 * k);
        const bool sel = int(p) == val;
        if (sel) FillRound(g, in, 6 * k, en ? t.accent : t.track);
        else if (hoverHere && u.hoverPart == int(p)) FillRound(g, in, 6 * k, t.hover);
        Text(g, w.options[p], sel ? *fCtlB : *fCtl, pr, sel ? (en ? t.accentText : t.text) : textC,
             StringAlignmentCenter);
      }
      if (focused(id, -1)) ring(r, 8 * k);
    } else if (w.type == W::Tiles) {
      const int val = w.get();
      for (size_t p = 0; p < w.parts.size(); ++p) {
        RectF pr = Px(w.parts[p]);
        const bool sel = int(w.effects[p]) == val;
        if (sel) {
          FillRound(g, pr, 8 * k, Fade(t.accent, t.dark ? 60 : 32));
          StrokeRound(g, Grow(pr, -1 * k), 7 * k, t.accent, 2 * k);
        } else if (hoverHere && u.hoverPart == int(p)) {
          FillRound(g, pr, 8 * k, t.hover);
        }
        DrawEffect(g, w.effects[p],
                   RectF(pr.X + (pr.Width - 48 * k) / 2, pr.Y + 9 * k, 48 * k, 30 * k), true);
        const std::wstring name =
            w.effects[p] == Effect::None ? Tr(L"Off", L"Aus") : EffectName(w.effects[p]);
        Text(g, name, sel ? *fCtlB : *fCtl, RectF(pr.X, pr.Y + 42 * k, pr.Width, 22 * k), t.text,
             StringAlignmentCenter);
        if (sel) DrawTick(g, pr.X + pr.Width - 11 * k, pr.Y + 11 * k, 7 * k, t.accent, t.accentText);
      }
      if (focused(id, -1)) ring(Px(w.ctrl), 8 * k);
    } else if (w.type == W::Slider) {
      const int v = w.get();
      const float frac = Clamp(float(v - w.minV) / float(std::max(1, w.maxV - w.minV)), 0.f, 1.f);
      RectF r = Px(w.ctrl);
      const float ty = r.Y + r.Height / 2, th = 4 * k;
      FillRound(g, RectF(r.X, ty - th / 2, r.Width, th), th / 2, t.track);
      FillRound(g, RectF(r.X, ty - th / 2, r.Width * frac, th), th / 2, en ? t.accent : t.sub);
      const float kx = r.X + r.Width * frac;
      const bool hot = hoverHere || u.dragging == id;
      const float kr = (hot ? 11.f : 10.f) * k;
      SolidBrush outer(t.dark ? Rgb(0x454545) : Rgb(0xFFFFFF));
      g.FillEllipse(&outer, kx - kr, ty - kr, 2 * kr, 2 * kr);
      Pen edge(t.track, 1.f);
      g.DrawEllipse(&edge, kx - kr, ty - kr, 2 * kr, 2 * kr);
      const float ir = (u.dragging == id ? 5.f : (hot ? 6.5f : 5.5f)) * k;
      SolidBrush inner(en ? t.accent : t.sub);
      g.FillEllipse(&inner, kx - ir, ty - ir, 2 * ir, 2 * ir);
      Text(g, w.fmt ? w.fmt(v) : std::to_wstring(v), *fCtl,
           Px(RectF(w.ctrl.X + w.ctrl.Width + 6, w.y, 58, w.h)), textC, StringAlignmentFar);
      if (focused(id, -1)) ring(r, 8 * k);
    } else if (w.type == W::Toggle) {
      float pos = float(w.get());
      auto it = u.toggleAnim.find(id);
      if (it != u.toggleAnim.end()) pos = it->second;
      if (hoverHere) FillRound(g, Px(w.parts[0]), 6 * k, t.hover);
      RectF r = Px(w.ctrl);
      if (pos > 0.01f) FillRound(g, r, r.Height / 2, en ? t.accent : t.track);
      if (pos < 0.99f) {
        const BYTE a = BYTE((1 - pos) * 255);
        FillRound(g, r, r.Height / 2, Fade(t.card, a));
        StrokeRound(g, r, r.Height / 2, Fade(t.sub, a), 1.2f * k);
      }
      const float kr = (hoverHere ? 7.f : 6.5f) * k;
      const float x0 = r.X + r.Height / 2, x1 = r.X + r.Width - r.Height / 2;
      const float kx = x0 + (x1 - x0) * pos, ky = r.Y + r.Height / 2;
      SolidBrush kb(pos > 0.5f ? (en ? t.accentText : t.card) : t.sub);
      g.FillEllipse(&kb, kx - kr, ky - kr, 2 * kr, 2 * kr);
      if (focused(id, -1)) ring(r, r.Height / 2);
    } else if (w.type == W::Swatches) {
      const uint32_t cur = uint32_t(w.get());
      for (size_t p = 0; p < w.parts.size(); ++p) {
        RectF pr = Px(w.parts[p]);
        const uint32_t c = w.colors[p];
        SolidBrush b(Rgb(c));
        g.FillEllipse(&b, pr);
        Pen edge(t.sub, 1.f);
        g.DrawEllipse(&edge, pr);
        if (c == cur)
          DrawTick(g, pr.X + pr.Width / 2, pr.Y + pr.Height / 2, 11 * k, Rgb(c),
                   Contrast(c, 0xFFFFFF) > Contrast(c, 0x000000) ? Rgb(0xFFFFFF) : Rgb(0x000000));
        if (c == cur || (hoverHere && u.hoverPart == int(p))) {
          Pen sp(c == cur ? t.accent : t.sub, (c == cur ? 2.f : 1.f) * k);
          g.DrawEllipse(&sp, Grow(pr, 3 * k));
        }
      }
      if (focused(id, -1)) ring(Grow(Px(w.ctrl), 4 * k), 8 * k);
    } else if (w.type == W::Popup) {
      RectF r = Px(w.ctrl);
      FillRound(g, r, 7 * k, t.dark ? Rgb(0x3A3A3A) : Rgb(0xFDFDFD));
      StrokeRound(g, r, 7 * k, t.track, 1.f);
      if (hoverHere) FillRound(g, r, 7 * k, t.hover);
      Text(g, w.shown.empty() ? w.options[size_t(w.get())] : w.shown, *fBody, Px(RectF(w.ctrl.X + 12, w.ctrl.Y, w.ctrl.Width - 40, 32)), textC);
      Pen p(textC, 1.6f * k);
      p.SetStartCap(Gdiplus::LineCapRound);
      p.SetEndCap(Gdiplus::LineCapRound);
      const float ax = r.X + r.Width - 18 * k, ay = r.Y + r.Height / 2;
      for (float d : {-1.f, 1.f}) {  // up and down: opens a list of choices
        PointF pts[] = {PointF(ax - 3.5f * k, ay + d * 3 * k), PointF(ax, ay + d * 6.5f * k),
                        PointF(ax + 3.5f * k, ay + d * 3 * k)};
        g.DrawLines(&p, pts, 3);
      }
      if (focused(id, -1)) ring(r, 7 * k);
    } else if (w.type == W::Buttons || w.type == W::Breathe) {
      for (size_t p = 0; p < w.parts.size(); ++p) {
        RectF pr = Px(w.parts[p]);
        const bool primary = p == 0 && w.label.empty();
        const bool hot = hoverHere && u.hoverPart == int(p);
        const bool down = u.pressed == id && u.pressedPart == int(p);
        FillRound(g, pr, 7 * k, primary ? t.accent : t.dark ? Rgb(0x3A3A3A) : Rgb(0xFDFDFD));
        if (!primary) StrokeRound(g, pr, 7 * k, t.track, 1.f);
        if (hot) FillRound(g, pr, 7 * k, down ? t.pressed : t.hover);
        Text(g, w.options[p], primary ? *fCtlB : *fCtl, pr, primary ? t.accentText : t.text,
             StringAlignmentCenter);
        if (focused(id, int(p))) ring(pr, 7 * k);
      }
    }
  }

  // pinned top: name, status, tabs
  if (part.top < kTop * k) {
    SolidBrush bg(t.bg);
    g.FillRectangle(&bg, 0.f, 0.f, float(W_), (kTop - 6) * k);
    RectF ir = Fix(RectF(kMargin, 16, 44, 44));
    HICON ico = static_cast<HICON>(LoadImageW(u.inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
                                               int(ir.Width), int(ir.Height), 0));
    if (ico) {
      HDC hdc = g.GetHDC();
      DrawIconEx(hdc, int(ir.X), int(ir.Y), ico, int(ir.Width), int(ir.Height), 0, nullptr, DI_NORMAL);
      g.ReleaseHDC(hdc);
      DestroyIcon(ico);
    }
    Text(g, L"Freelight", *fTitle, Fix(RectF(kMargin + 56, 12, 300, 30)), t.text);
    Text(g, std::wstring(Tr(L"Version ", L"Version ")) + APP_VERSION, *fSmall,
         Fix(RectF(kMargin + kInner - 220, 14, 218, 22)), t.sub, StringAlignmentFar);
    Text(g, Tr(L"Saved automatically", L"Wird sofort gespeichert"), *fSmall,
         Fix(RectF(kMargin + kInner - 220, 41, 218, 22)), t.sub, StringAlignmentFar);
    const int lvl = u.host->StatusLevel();
    SolidBrush db(lvl == 1 ? t.ok : (lvl == 2 ? t.warn : t.idle));
    g.FillEllipse(&db, Fix(RectF(kMargin + 58, 48, 9, 9)));
    Text(g, u.host->StatusLine(), *fCtl, Fix(RectF(kMargin + 74, 41, kInner - 230, 22)), t.sub);

    FillRound(g, Fix(RectF(kMargin, kTabY, kInner, kTabH)), 9 * k, t.dark ? Rgb(0x2D2D2D) : well);
    for (int p = 0; p < PANE_COUNT; ++p) {
      RectF pr = Fix(TabRect(p)), in = Grow(pr, -3 * k);
      const bool sel = p == u.pane;
      if (sel) {
        FillRound(g, in, 7 * k, t.dark ? Rgb(0x4A4A4A) : Rgb(0xFFFFFF));
        StrokeRound(g, in, 7 * k, t.cardBorder, 1.f);
      } else if (u.hover == kTabs && u.hoverPart == p) {
        FillRound(g, in, 7 * k, t.hover);
      }
      Text(g, PaneName(p), sel ? *fSection : *fBody, pr, t.text, StringAlignmentCenter);
      if (sel && focused(kTabs, -1)) ring(in, 7 * k);
    }
  }

  // overlay scrollbar
  const float maxS = MaxScroll();
  if (maxS > 0) {
    const float vh = ViewH(), room = vh - kTop;
    const float thumbH = std::max(40.f, room * vh / u.contentH);
    const float ty = kTop + (room - thumbH) * (u.scroll / maxS);
    const bool hot = u.draggingScroll || u.hover == kScrollbar;
    const float wdt = hot ? 8.f : 5.f;
    FillRound(g, Fix(RectF(kWidth - wdt - 4, ty + 2, wdt, thumbH - 4)), wdt * k / 2,
              Fade(t.sub, hot ? 200 : 130));
  }

  BitBlt(dc, part.left, part.top, part.right - part.left, part.bottom - part.top, u.backDc, part.left, part.top, SRCCOPY);
}

// ---------------------------------------------------------------- input
struct Hit {
  int idx = -1, part = -1;
};

bool In(const RectF& r, float x, float y, float grow = 0) {
  return x >= r.X - grow && x <= r.X + r.Width + grow && y >= r.Y - grow && y <= r.Y + r.Height + grow;
}

Hit HitTest(float x, float yView) {
  Ui& u = *g_ui;
  if (yView < kTop - 6) {
    for (int p = 0; p < PANE_COUNT; ++p)
      if (In(TabRect(p), x, yView)) return Hit{kTabs, p};
    return Hit{};
  }
  if (MaxScroll() > 0 && x > kWidth - 16) return Hit{kScrollbar, 0};
  const float y = yView + u.scroll;
  for (size_t i = 0; i < u.ws.size(); ++i) {
    const Widget& w = u.ws[i];
    for (size_t p = 0; p < w.parts.size(); ++p)
      if (In(w.parts[p], x, y, w.type == W::Swatches ? 6.f : w.type == W::Slider ? 8.f : 0.f))
        return Hit{int(i), int(p)};
  }
  return Hit{};
}

// What the pointer is on. Again after anything moved under it: Windows only tells when the pointer moves.
void PointAgain() {
  Ui& u = *g_ui;
  Hit h;
  int row = -1;
  if (u.mouseIn && !u.keysLead) {
    h = HitTest(u.mouseX, u.mouseY);
    for (size_t i = 0; i < u.ws.size() && u.mouseY >= kTop - 6; ++i) {
      const Widget& w = u.ws[i];
      if (w.press >= 0 && In(RectF(w.x, w.y, w.w, w.h), u.mouseX, u.mouseY + u.scroll)) row = int(i);
    }
  }
  if (h.idx != u.hover || h.part != u.hoverPart) InvalidateRect(u.hwnd, nullptr, FALSE);
  u.hover = h.idx;
  u.hoverPart = h.part;
  u.row = row;
  DemoTick();
}

void SetSliderFromX(int idx, float xd) {
  Widget& w = g_ui->ws[size_t(idx)];
  const float f = Clamp((xd - w.ctrl.X) / w.ctrl.Width, 0.f, 1.f);
  const int v = w.minV + int(std::lround(f * (w.maxV - w.minV)));
  if (w.get() != v) w.set(v);
}

void ScrollTo(float target) {
  g_ui->scrollTarget = Clamp(target, 0.f, MaxScroll());
  StartAnim();
}

void Relayout() {
  HDC dc = GetDC(g_ui->hwnd);
  {
    Graphics g(dc);
    Layout(g);
  }
  ReleaseDC(g_ui->hwnd, dc);
  g_ui->scroll = Clamp(g_ui->scroll, 0.f, MaxScroll());
  g_ui->scrollTarget = Clamp(g_ui->scrollTarget, 0.f, MaxScroll());
}

void Rebuild() {
  g_ui->stale = false;
  Build();
  Relayout();
  InvalidateRect(g_ui->hwnd, nullptr, FALSE);
  PointAgain();
}

void ShowPane(int p) {
  Ui& u = *g_ui;
  if (GetCapture() == u.hwnd) ReleaseCapture();  // ends a drag while its slider still exists
  u.pane = (p + PANE_COUNT) % PANE_COUNT;
  u.capture = -1;
  u.scroll = u.scrollTarget = 0;
  u.toggleAnim.clear();
  u.hover = u.row = u.pressed = -1;
  u.demo = u.demoNext = u.told = demo::What();
  u.focus = kTabs;
  Settings& s = u.host->Prefs();
  if (s.pane != u.pane) {
    s.pane = u.pane;
    u.host->PrefsChanged();
  }
  if (g_ui) Rebuild();
}

// ---------------------------------------------------------------- menu
// The menu of a pop-up button: a window of its own, as Windows draws its menus light even when all else is dark.
// The settings window keeps the keyboard; OpenPopup hands the keys over.
struct Menu {
  HWND hwnd = nullptr;
  const Widget* w = nullptr;
  std::vector<RectF> items;   // DIP, one for each option
  std::vector<RectF> lines;   // between groups
  std::vector<int> column;    // of each option
  float width = 0, height = 0;
  int now = -1, chosen = -1;  // what is set, and what was picked
  bool done = false;
  POINT mouse{};              // where the pointer was last: one that rests picks nothing
};
Menu* g_menu = nullptr;
constexpr wchar_t kMenuClass[] = L"FreelightMenu";

void CloseMenu() {
  if (!g_menu || g_menu->done) return;
  g_menu->done = true;
  PostMessageW(g_menu->hwnd, WM_NULL, 0, 0);  // the loop waits for a message
}

int MenuGroup(KeyAction a) {
  return a <= KeyAction::MouseClick ? 0 : a <= KeyAction::HoldDraw ? 1 : a <= KeyAction::EndShow ? 2
         : a <= KeyAction::Breathe ? 3 : a <= KeyAction::PlayPause ? 4 : a <= KeyAction::MovePan ? 5 : 6;
}

// Two columns if there is much to choose from, with groups kept together.
void LayoutMenu(Menu& m, float roomH) {
  const Widget& w = *m.w;
  const int n = int(w.options.size());
  constexpr float kPadM = 6, kLine = 9, kPic = 40;
  int split = n;
  if (n > 12) {
    int best = n;
    for (int i = 1; i < n; ++i)
      if (MenuGroup(w.actions[size_t(i)]) != MenuGroup(w.actions[size_t(i - 1)]) && std::max(i, n - i) < best) {
        best = std::max(i, n - i);
        split = i;
      }
  }
  const int rows = std::max(split, n - split);
  const float rowH = Clamp((roomH - 2 * kPadM - 4 * kLine) / float(rows), 18.f, 31.f);
  HDC dc = GetDC(nullptr);
  Graphics g(dc);
  auto font = MakeFont(kFontSemi, 13.f);
  float x = kPadM;
  for (int from = 0; from < n; from = from == 0 && split < n ? split : n) {
    const int to = from == 0 ? split : n;
    float textW = 0;
    for (int i = from; i < to; ++i) textW = std::max(textW, MeasureW(g, w.options[size_t(i)], *font) / K());
    float colW = std::ceil(8 + kPic + 10 + textW + 14);
    if (split == n) colW = std::max(colW, w.ctrl.Width - 2 * kPadM);
    float y = kPadM;
    for (int i = from; i < to; ++i) {
      if (i > from && MenuGroup(w.actions[size_t(i)]) != MenuGroup(w.actions[size_t(i - 1)])) {
        m.lines.push_back(RectF(x + 8, y + kLine / 2 - 0.5f, colW - 16, 1));
        y += kLine;
      }
      m.items.push_back(RectF(x, y, colW, rowH));
      m.column.push_back(from == 0 ? 0 : 1);
      y += rowH;
    }
    m.height = std::max(m.height, y + kPadM);
    x += colW + kPadM;
  }
  m.width = x;
  ReleaseDC(nullptr, dc);
}

void PaintMenu(HDC to) {
  const Menu& m = *g_menu;
  const Ui& u = *g_ui;
  const Theme& t = u.th;
  const float k = K();
  RECT rc;
  GetClientRect(m.hwnd, &rc);
  HDC dc = CreateCompatibleDC(to);
  HBITMAP bmp = CreateCompatibleBitmap(to, rc.right, rc.bottom);
  HGDIOBJ old = SelectObject(dc, bmp);
  {
    Graphics g(dc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
    const Color back = Rgb(t.dark ? 0x2B2B2B : 0xFFFFFF), over = Rgb(t.dark ? 0x3D3D3D : 0xECEEF1);
    g.Clear(back);
    auto font = MakeFont(kFont, 13.f), bold = MakeFont(kFontSemi, 13.f);
    SolidBrush line(Rgb(t.dark ? 0x444444 : 0xE3E3E3));
    for (const RectF& r : m.lines) g.FillRectangle(&line, Fix(r));
    for (size_t i = 0; i < m.items.size(); ++i) {
      const RectF& r = m.items[i];
      const bool hot = int(i) == u.menuEntry, now = int(i) == m.now;
      if (hot) FillRound(g, Fix(r), 5 * k, over);
      // As in the rows of the settings, a little smaller.
      const float size = std::min(1.f, (r.Height - 6) / 22.5f), pw = 40 * size, ph = 22.5f * size;
      const RectF pic = Fix(RectF(r.X + 8 + (40 - pw) / 2, r.Y + (r.Height - ph) / 2, pw, ph));
      const demo::What d = DemoOfAction(u.menuModel, u.menuPress, m.w->actions[i]);
      const std::vector<demo::Shape> shapes = demo::Picture(d, u.host->Prefs(), t.dark);
      if (shapes.empty()) {
        const Gdiplus::GraphicsState outside = g.Save();
        g.TranslateTransform(pic.X, pic.Y);
        g.ScaleTransform(pic.Width / (48 * k), pic.Height / (27 * k));
        DrawEffect(g, demo::Held(d), RectF(0, 0, 48 * k, 27 * k), true);
        g.Restore(outside);
      } else {
        DrawScreen(g, shapes, pic, 3.5f * k, hot ? over : back);
      }
      if (now) {
        StrokeRound(g, Grow(pic, 1.5f * k), 5 * k, t.accent, 2 * k);
        DrawTick(g, pic.X + pic.Width, pic.Y + pic.Height, 6 * k, t.accent, t.accentText);
      }
      Text(g, m.w->options[i], now ? *bold : *font, Fix(RectF(r.X + 58, r.Y, r.Width - 62, r.Height)), t.text);
    }
  }
  BitBlt(to, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
  SelectObject(dc, old);
  DeleteObject(bmp);
  DeleteDC(dc);
}

void MenuTo(int i) {
  if (i == g_ui->menuEntry) return;
  g_ui->menuEntry = i;
  InvalidateRect(g_menu->hwnd, nullptr, FALSE);
  InvalidateRect(g_ui->hwnd, nullptr, FALSE);
  DemoTick();
}

LRESULT CALLBACK MenuProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  Menu* m = g_menu;
  if (!m || !g_ui || (m->hwnd && m->hwnd != hwnd)) return DefWindowProcW(hwnd, msg, wp, lp);
  auto at = [&] {
    const float x = GET_X_LPARAM(lp) / K(), y = GET_Y_LPARAM(lp) / K();
    for (size_t i = 0; i < m->items.size(); ++i)
      if (In(m->items[i], x, y)) return int(i);
    return -1;
  };
  switch (msg) {
    case WM_PAINT: {
      PAINTSTRUCT ps;
      PaintMenu(BeginPaint(hwnd, &ps));
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_PRINTCLIENT: PaintMenu(reinterpret_cast<HDC>(wp)); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_MOUSEMOVE: {
      POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
      ClientToScreen(hwnd, &p);
      if (p.x == m->mouse.x && p.y == m->mouse.y) return 0;
      m->mouse = p;
      const int i = at();
      if (i >= 0) MenuTo(i);
      return 0;
    }
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN: {
      RECT rc;
      GetClientRect(hwnd, &rc);
      if (!PtInRect(&rc, POINT{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)})) CloseMenu();
      return 0;
    }
    case WM_LBUTTONUP:
      if (at() >= 0 && !m->done) {
        m->chosen = at();
        CloseMenu();
      }
      return 0;
    case WM_CAPTURECHANGED:
    case WM_DESTROY: CloseMenu(); return 0;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

// A key while the menu is open. false: not one for the menu, which closes.
bool MenuKey(WPARAM key) {
  Menu& m = *g_menu;
  const int n = int(m.items.size()), i = g_ui->menuEntry;
  switch (key) {
    case VK_DOWN: MenuTo((i + 1) % n); return true;
    case VK_UP: MenuTo(i <= 0 ? n - 1 : i - 1); return true;
    case VK_HOME:
    case VK_PRIOR: MenuTo(0); return true;
    case VK_END:
    case VK_NEXT: MenuTo(n - 1); return true;
    case VK_LEFT:
    case VK_RIGHT: {  // to what is beside it
      const int from = std::max(i, 0), want = key == VK_LEFT ? 0 : 1;
      int best = from;
      float off = 1e6f;
      for (int j = 0; j < n && m.column[size_t(from)] != want; ++j)
        if (m.column[size_t(j)] == want && std::fabs(m.items[size_t(j)].Y - m.items[size_t(from)].Y) < off) {
          off = std::fabs(m.items[size_t(j)].Y - m.items[size_t(from)].Y);
          best = j;
        }
      MenuTo(best);
      return true;
    }
    case VK_RETURN:
    case VK_SPACE:
      m.chosen = i;
      CloseMenu();
      return true;
    case VK_ESCAPE:
    case VK_TAB: CloseMenu(); return true;
    default: return false;
  }
}

// What a press on the remote sends is meant for the slides, not for this window.
bool FromRemote(WPARAM key) {
  if (ULONG_PTR(GetMessageExtraInfo()) == FREELIGHT_KEY) return true;
  UiHost* h = g_ui->host;
  return (key == VK_LEFT || key == VK_RIGHT) &&
         ((h->RemoteButtons(SPOTLIGHT_1) | h->RemoteButtons(SPOTLIGHT_2)) & (BTN_BACK | BTN_NEXT)) != 0;
}

// Held on, these do nothing more: Esc would close the menu and then the window.
bool HeldOn(WPARAM key, LPARAM lp) {
  return (lp & (1 << 30)) && (key == VK_RETURN || key == VK_SPACE || key == VK_ESCAPE || key == VK_TAB);
}

// A letter: the next entry that begins with it.
void MenuLetter(wchar_t c) {
  const std::vector<std::wstring>& o = g_menu->w->options;
  const int n = int(o.size());
  for (int step = 1; step <= n; ++step) {
    const int j = (std::max(g_ui->menuEntry, 0) + step) % n;
    if (!o[size_t(j)].empty() && CompareStringOrdinal(&o[size_t(j)][0], 1, &c, 1, TRUE) == CSTR_EQUAL) return MenuTo(j);
  }
}

// What a screen reader can read out: the menu of Windows. WM_MENUSELECT tells which entry it is on.
int PlainMenu(const Widget& w, POINT pt) {
  HMENU m = CreatePopupMenu();
  for (int i = 0; i < int(w.options.size()); ++i) {
    if (i > 0 && MenuGroup(w.actions[size_t(i)]) != MenuGroup(w.actions[size_t(i - 1)])) AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (i == w.get() ? MF_CHECKED : 0), UINT_PTR(i + 1), w.options[size_t(i)].c_str());
  }
  const int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0, g_ui->hwnd, nullptr);
  DestroyMenu(m);
  return cmd - 1;
}

int OwnMenu(const Widget& w) {
  Ui& u = *g_ui;
  static bool registered = false;
  if (!registered) {
    WNDCLASSEXW wc{sizeof wc};
    wc.style = CS_DROPSHADOW;
    wc.lpfnWndProc = MenuProc;
    wc.hInstance = u.inst;
    wc.lpszClassName = kMenuClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    registered = RegisterClassExW(&wc) != 0;
  }
  RECT button;
  const RectF r = Px(w.ctrl);
  button = {LONG(r.X), LONG(r.Y), LONG(r.X + r.Width), LONG(r.Y + r.Height)};
  MapWindowPoints(u.hwnd, nullptr, reinterpret_cast<POINT*>(&button), 2);
  MONITORINFO mi{sizeof mi};
  GetMonitorInfoW(MonitorFromRect(&button, MONITOR_DEFAULTTONEAREST), &mi);
  const RECT& area = mi.rcWork;

  Menu m;
  m.w = &w;
  m.now = w.get();
  GetCursorPos(&m.mouse);
  LayoutMenu(m, float(area.bottom - area.top - 8) / K());
  const int wide = int(std::ceil(m.width * K())), high = int(std::ceil(m.height * K())), gap = int(4 * K());
  // Below the button, else above it, else where there is room. Never over the remote on the left if it can be helped.
  int x = button.right - wide, y = button.bottom + gap;
  if (y + high > area.bottom) y = button.top - gap - high;
  if (y < area.top) y = std::max<int>(area.top + 4, std::min<int>(button.bottom + gap, area.bottom - high - 4));
  x = std::max<int>(area.left, std::min<int>(x, area.right - wide));
  g_menu = &m;
  m.hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, kMenuClass, w.label.c_str(), WS_POPUP, x, y,
                           wide, high, u.hwnd, nullptr, u.inst, nullptr);
  if (!m.hwnd) {
    g_menu = nullptr;
    return -1;
  }
  const DWORD round = 2;  // DWMWCP_ROUND, from Windows 11 on
  DwmSetWindowAttribute(m.hwnd, 33, &round, sizeof round);  // DWMWA_WINDOW_CORNER_PREFERENCE
  const COLORREF edge = u.th.dark ? RGB(0x55, 0x55, 0x55) : RGB(0xC8, 0xC8, 0xC8);
  DwmSetWindowAttribute(m.hwnd, 34, &edge, sizeof edge);  // DWMWA_BORDER_COLOR
#ifndef FREELIGHT_UI_PREVIEW  // the preview tool only prints it
  ShowWindow(m.hwnd, SW_SHOWNOACTIVATE);
  SetCapture(m.hwnd);
#endif
  u.menuEntry = m.now;
  DemoTick();
  MSG msg;
  while (!m.done && g_ui) {
    const BOOL got = GetMessageW(&msg, nullptr, 0, 0);
    if (got <= 0) {
      if (got == 0) PostQuitMessage(int(msg.wParam));
      break;
    }
    if (msg.message == WM_KEYDOWN) {
      if (FromRemote(msg.wParam) || HeldOn(msg.wParam, msg.lParam)) continue;
      if (!MenuKey(msg.wParam)) TranslateMessage(&msg);  // a letter comes back as WM_CHAR
      continue;
    }
    if (msg.message == WM_CHAR) {
      MenuLetter(wchar_t(msg.wParam));
      continue;
    }
    if (msg.message == WM_MOUSEWHEEL) continue;
    if (msg.message == WM_SYSKEYDOWN) CloseMenu();
    DispatchMessageW(&msg);
  }
  m.done = true;
  g_menu = nullptr;
  if (IsWindow(m.hwnd)) {
    if (GetCapture() == m.hwnd) ReleaseCapture();
    DestroyWindow(m.hwnd);
  }
  return m.chosen;
}

void OpenPopup(const Widget& w) {
  Ui& u = *g_ui;
  u.menuPress = w.press;
  u.menuModel = u.model;
  u.menuActions = w.actions;
  u.menuEntry = -1;
  BOOL reader = FALSE;
  SystemParametersInfoW(SPI_GETSCREENREADER, 0, &reader, 0);
  const RectF r = Px(w.ctrl);
  POINT pt{LONG(r.X), LONG(r.Y + r.Height + 2)};
  ClientToScreen(u.hwnd, &pt);
  const int picked = reader ? PlainMenu(w, pt) : OwnMenu(w);
  if (!g_ui) return;
  g_ui->menuPress = -1;
  InvalidateRect(g_ui->hwnd, nullptr, FALSE);
  if (picked >= 0) w.set(picked);
}

void Activate(int idx, int part) {
  Ui& u = *g_ui;
  if (idx == kTabs) return ShowPane(part);
  // Copies: applying a setting may rebuild the widgets while this runs.
  Widget w = u.ws[size_t(idx)];
  switch (w.type) {
    case W::Segmented: w.set(part); break;
    case W::Swatches: w.set(int(w.colors[size_t(part)])); break;
    case W::Tiles: w.set(int(w.effects[size_t(part)])); break;
    case W::Toggle: {
      const int nv = w.get() ? 0 : 1;
      w.set(nv);
      u.toggleAnim[idx] = nv ? 0.f : 1.f;
      StartAnim();
      break;
    }
    case W::Breathe:
    case W::Buttons: w.click(part); break;
    case W::Popup: OpenPopup(w); break;
    case W::Remote: u.key = part == 0 ? 0 : part == 3 ? 2 : 1; break;
    default: break;
  }
  if (g_ui) Rebuild();
}

void MoveFocus(int dir) {
  Ui& u = *g_ui;
  u.keysLead = true;
  u.hover = u.row = -1;
  if (!u.showFocus) {
    u.showFocus = true;
    return;
  }
  if (u.focus >= 0 && u.ws[size_t(u.focus)].type == W::Buttons) {
    const int np = u.focusPart + dir;
    if (np >= 0 && np < int(u.ws[size_t(u.focus)].parts.size())) {
      u.focusPart = np;
      return;
    }
  }
  int i = u.focus == kTabs ? (dir > 0 ? -1 : int(u.ws.size())) : u.focus;
  for (i += dir; i >= 0 && i < int(u.ws.size()); i += dir)
    if (Interactive(u.ws[size_t(i)])) {
      const Widget& w = u.ws[size_t(i)];
      u.focus = i;
      u.focusPart = dir < 0 && w.type == W::Buttons ? int(w.parts.size()) - 1 : 0;
      if (w.y - u.scroll < kTop) ScrollTo(w.y - kTop - 8);
      else if (w.y + w.h - u.scroll > ViewH()) ScrollTo(w.y + w.h - ViewH() + 8);
      return;
    }
  u.focus = kTabs;
}

// Left/right on the focused control. Returns false if it has nothing to change.
bool StepFocused(int dir) {
  Ui& u = *g_ui;
  if (!u.showFocus) return false;
  u.keysLead = true;
  u.hover = u.row = -1;
  if (u.focus == kTabs) {
    ShowPane(u.pane + dir);
    return true;
  }
  if (u.focus < 0 || u.focus >= int(u.ws.size())) return false;
  Widget w = u.ws[size_t(u.focus)];
  if (!Enabled(w)) return false;
  if (w.type == W::Slider) {
    const int step = w.step ? w.step : std::max(1, (w.maxV - w.minV) / 40);
    w.set(Clamp(w.get() + dir * step, w.minV, w.maxV));
    if (g_ui) Rebuild();
    return true;
  }
  if (w.type == W::Popup) {
    const int next = Clamp(w.get() + dir, 0, int(w.options.size()) - 1);
    if (w.actions[size_t(next)] == KeyAction::Custom) return true;  // needs the menu: a key is asked for
    w.set(next);
    if (g_ui) Rebuild();
    return true;
  }
  int cur = w.type == W::Segmented ? w.get() : -1;
  for (size_t p = 0; p < w.parts.size(); ++p) {
    if (w.type == W::Tiles && int(w.effects[p]) == w.get()) cur = int(p);
    if (w.type == W::Swatches && w.colors[p] == uint32_t(w.get())) cur = int(p);
  }
  if (w.type != W::Segmented && w.type != W::Tiles && w.type != W::Swatches) return false;
  Activate(u.focus, Clamp(cur + dir, 0, int(w.parts.size()) - 1));
  return true;
}

void ApplyTheme() {
  g_ui->th = MakeTheme();
  BOOL dark = g_ui->th.dark;
  DwmSetWindowAttribute(g_ui->hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark);
  COLORREF cap = RGB(g_ui->th.bg.GetR(), g_ui->th.bg.GetG(), g_ui->th.bg.GetB());
  DwmSetWindowAttribute(g_ui->hwnd, DWMWA_CAPTION_COLOR, &cap, sizeof cap);
}

// Windows' "text size" setting (100-225%) scales the whole window, as far as it fits.
float TextScale(HMONITOR mon, UINT dpi) {
  DWORD v = 100, sz = sizeof v;
  RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Accessibility", L"TextScaleFactor",
               RRF_RT_REG_DWORD, nullptr, &v, &sz);
  MONITORINFO mi{sizeof mi};
  float fit = 1.f;
  if (GetMonitorInfoW(mon, &mi))
    fit = float(mi.rcWork.right - mi.rcWork.left - 40) / (kWidth * float(dpi) / 96.f);
  return std::max(1.f, std::min(float(Clamp<DWORD>(v, 100, 225)) / 100.f, fit));
}

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  Ui* u = g_ui;
  if (!u) return DefWindowProcW(hwnd, msg, wp, lp);
  switch (msg) {
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(hwnd, &ps);
      Paint(dc, &ps.rcPaint);
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_PRINTCLIENT:
      Paint(reinterpret_cast<HDC>(wp));
      return 0;
    case WM_ERASEBKGND:
      return 1;
    case WM_SIZE:
      CloseMenu();
      Relayout();
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    case WM_MOVE:
      CloseMenu();  // it would stay behind
      break;
    case WM_DPICHANGED: {
      CloseMenu();
      const RECT* r = reinterpret_cast<const RECT*>(lp);
      u->dpi = float(HIWORD(wp)) * TextScale(MonitorFromRect(r, MONITOR_DEFAULTTONEAREST), HIWORD(wp));
      SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                   SWP_NOZORDER | SWP_NOACTIVATE);
      Relayout();
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }
    case WM_GETMINMAXINFO: {
      auto* mm = reinterpret_cast<MINMAXINFO*>(lp);
      RECT r{0, 0, LONG(kWidth * K()), LONG(360 * K())};
      AdjustWindowRectExForDpi(&r, GetWindowLongW(hwnd, GWL_STYLE), FALSE, 0, GetDpiForWindow(hwnd));
      mm->ptMinTrackSize.x = mm->ptMaxTrackSize.x = r.right - r.left;
      mm->ptMinTrackSize.y = r.bottom - r.top;
      return 0;
    }
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
    case WM_DWMCOLORIZATIONCOLORCHANGED: {
      const bool dark = u->th.dark;
      const uint32_t accent = u->th.accent.GetValue();
      ApplyTheme();
      // An open menu would keep its old colours. Most of these messages are about something else, though.
      if (dark != u->th.dark || accent != u->th.accent.GetValue()) CloseMenu();
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }
    case WM_MOUSEWHEEL: {
      const float delta = float(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA;
      ScrollTo(u->scrollTarget - delta * 72.f);
      return 0;
    }
    case WM_SYSKEYDOWN:
    case WM_SYSCHAR:
      if (msg == WM_SYSCHAR) {
        if (!u->eatSysChar) break;
        u->eatSysChar = false;
        return 0;  // no beep, no window menu
      }
      if (wp == u->captured && (lp & (1 << 30))) return 0;
      if (u->capture < 0) break;
      [[fallthrough]];
    case WM_KEYDOWN: {
      if (FromRemote(wp)) return 0;
      if (wp != VK_TAB && HeldOn(wp, lp)) return 0;
      if (lp & (1 << 30)) {  // held on
        if (wp == u->captured || u->capture >= 0) return 0;
      } else {
        u->captured = 0;
      }
      if (u->capture >= 0) {
        if (wp == VK_SHIFT || wp == VK_CONTROL || wp == VK_MENU || wp == VK_LWIN || wp == VK_RWIN ||
            wp == VK_CAPITAL || wp == VK_PROCESSKEY || wp > 0xFE)
          return 0;  // the key itself is still to come
        const bool there = u->host->RemoteConnected(u->captureModel);
        const Gesture g = Gesture(u->capture);
        u->capture = -1;
        u->captured = wp;
        u->eatSysChar = msg == WM_SYSKEYDOWN;
        if (wp != VK_ESCAPE && there) {  // Esc: leave it as it was
          KeyPrefs& k = u->host->Prefs().keys[u->captureModel];
          k.act[g] = KeyAction::Custom;
          k.chord[g] = uint16_t(wp | (GetKeyState(VK_CONTROL) < 0 ? CHORD_CTRL : 0) |
                                (GetKeyState(VK_MENU) < 0 ? CHORD_ALT : 0) | (GetKeyState(VK_SHIFT) < 0 ? CHORD_SHIFT : 0));
          u->host->PrefsChanged();
        }
        if (g_ui) Rebuild();
        return 0;
      }
      const bool shift = GetKeyState(VK_SHIFT) < 0, ctrl = GetKeyState(VK_CONTROL) < 0;
      switch (wp) {
        case VK_ESCAPE: DestroyWindow(hwnd); return 0;
        case VK_TAB:
          if (ctrl) ShowPane(u->pane + (shift ? -1 : 1));
          else MoveFocus(shift ? -1 : 1);
          DemoTick();
          InvalidateRect(hwnd, nullptr, FALSE);
          return 0;
        case VK_LEFT: StepFocused(-1); return 0;
        case VK_RIGHT: StepFocused(1); return 0;
        case VK_SPACE:
        case VK_RETURN:
          if (u->showFocus && u->focus >= 0 && u->focus < int(u->ws.size())) {
            const Widget& w = u->ws[size_t(u->focus)];
            if (Enabled(w) && (w.type == W::Toggle || w.type == W::Buttons || w.type == W::Breathe || w.type == W::Popup))
              Activate(u->focus, u->focusPart);
          }
          return 0;
        case VK_DOWN: ScrollTo(u->scrollTarget + 48); return 0;
        case VK_UP: ScrollTo(u->scrollTarget - 48); return 0;
        case VK_NEXT: ScrollTo(u->scrollTarget + ViewH() * 0.7f); return 0;
        case VK_PRIOR: ScrollTo(u->scrollTarget - ViewH() * 0.7f); return 0;
        case VK_HOME: ScrollTo(0); return 0;
        case VK_END: ScrollTo(MaxScroll()); return 0;
      }
      break;
    }
    case WM_MOUSEMOVE: {
      const float k = K();
      const float xd = GET_X_LPARAM(lp) / k, yv = GET_Y_LPARAM(lp) / k;
      TRACKMOUSEEVENT tme{sizeof tme, TME_LEAVE, hwnd, 0};
      TrackMouseEvent(&tme);
      if (u->draggingScroll) {
        const float vh = ViewH(), room = vh - kTop;
        const float thumbH = std::max(40.f, room * vh / u->contentH);
        u->scroll = u->scrollTarget =
            Clamp(u->scrollGrabStart + (yv - u->scrollGrabY) * MaxScroll() / std::max(1.f, room - thumbH),
                  0.f, MaxScroll());
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
      }
      if (u->dragging >= 0) {
        SetSliderFromX(u->dragging, xd);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
      }
      const Hit h = HitTest(xd, yv);
      // Windows also sends this when a window over the pointer has closed: that is no move.
      if (xd != u->mouseX || yv != u->mouseY) u->keysLead = false;
      u->mouseX = xd;
      u->mouseY = yv;
      u->mouseIn = true;
      PointAgain();
      const bool hand = h.idx == kTabs || (h.idx >= 0 && Enabled(u->ws[size_t(h.idx)]) &&
                                           u->ws[size_t(h.idx)].type != W::Info);
      SetCursor(LoadCursorW(nullptr, hand ? IDC_HAND : IDC_ARROW));
      return 0;
    }
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT) return TRUE;  // set in WM_MOUSEMOVE
      break;
    case WM_MOUSELEAVE:
      u->mouseIn = false;
      PointAgain();
      return 0;
    case WM_MENUSELECT:
      if (u->menuPress >= 0 && lp) {
        u->menuEntry = (HIWORD(wp) & (MF_POPUP | MF_SEPARATOR)) ? -1 : int(LOWORD(wp)) - 1;
        InvalidateRect(hwnd, nullptr, FALSE);
        DemoTick();
      }
      return 0;
    case WM_SETFOCUS:
      DemoTick();
      break;
    case WM_KILLFOCUS:
#ifndef FREELIGHT_UI_PREVIEW  // several of its runs at once take the focus from each other
      CloseMenu();
#endif
      DemoTick();
      if (u->capture >= 0) {
        u->capture = -1;
        Rebuild();
      }
      break;
    case WM_LBUTTONDOWN: {
      if (u->capture >= 0) {  // changed their mind
        u->capture = -1;
        Rebuild();
      }
      const float k = K();
      const float xd = GET_X_LPARAM(lp) / k, yv = GET_Y_LPARAM(lp) / k;
      SetFocus(hwnd);
      u->showFocus = false;
      u->keysLead = false;  // the pointer leads again, even if it has not moved
      u->mouseX = xd;
      u->mouseY = yv;
      u->mouseIn = true;
      PointAgain();
      const Hit h = HitTest(xd, yv);
      InvalidateRect(hwnd, nullptr, FALSE);
      if (h.idx == kScrollbar) {
        u->draggingScroll = true;
        u->scrollGrabY = yv;
        u->scrollGrabStart = u->scroll;
        SetCapture(hwnd);
        return 0;
      }
      if (h.idx == -1 || (h.idx >= 0 && !Enabled(u->ws[size_t(h.idx)]))) return 0;
      u->pressed = u->focus = h.idx;
      u->pressedPart = u->focusPart = h.part;
      SetCapture(hwnd);
      if (h.idx >= 0 && u->ws[size_t(h.idx)].type == W::Slider) {
        u->dragging = h.idx;
        const Effect prev = u->ws[size_t(h.idx)].preview;
        SetSliderFromX(h.idx, xd);
        if (prev != Effect::None) u->host->Preview(prev);
      }
      return 0;
    }
    case WM_LBUTTONUP: {
      const float k = K();
      const float xd = GET_X_LPARAM(lp) / k, yv = GET_Y_LPARAM(lp) / k;
      const int pi = u->pressed, pp = u->pressedPart, drag = u->dragging;
      const bool scrolling = u->draggingScroll;
      u->pressed = u->dragging = -1;
      u->draggingScroll = false;
      ReleaseCapture();
      InvalidateRect(hwnd, nullptr, FALSE);
      if (drag >= 0) {
        u->host->Preview(Effect::None);
        if (u->stale) RefreshSettingsWindow();
        return 0;
      }
      if (scrolling) return 0;
      const Hit h = HitTest(xd, yv);
      if (pi != -1 && h.idx == pi && h.part == pp) Activate(pi, pp);
      else if (u->stale) RefreshSettingsWindow();
      return 0;
    }
    case WM_CAPTURECHANGED:
      if (u->dragging >= 0) {
        u->host->Preview(Effect::None);
        u->dragging = -1;
      }
      u->draggingScroll = false;
      return 0;
    case WM_TIMER: {
      if (wp == 2) {
        InvalidateDemo();
        DemoTick();
        return 0;
      }
      bool more = false;
      // smooth scrolling
      const float d = u->scrollTarget - u->scroll;
      if (std::fabs(d) > 0.5f) {
        u->scroll += d * 0.28f;
        more = true;
        PointAgain();
      } else {
        u->scroll = u->scrollTarget;
      }
      for (auto it = u->toggleAnim.begin(); it != u->toggleAnim.end();) {
        const Widget* w = it->first < int(u->ws.size()) ? &u->ws[size_t(it->first)] : nullptr;
        if (!w || w->type != W::Toggle) {
          it = u->toggleAnim.erase(it);
          continue;
        }
        const float target = w->get() ? 1.f : 0.f;
        float& p = it->second;
        p += (target > p ? 1.f : -1.f) * 0.14f;
        if ((target >= 1.f && p >= 1.f) || (target <= 0.f && p <= 0.f)) {
          it = u->toggleAnim.erase(it);
        } else {
          more = true;
          ++it;
        }
      }
      if (!more) {
        KillTimer(hwnd, 1);
        u->animating = false;
        if (u->stale) RefreshSettingsWindow();
      }
      InvalidateRect(hwnd, nullptr, FALSE);
      return 0;
    }
    case WM_CLOSE:
      DestroyWindow(hwnd);
      return 0;
    case WM_DESTROY: {
      u->host->Preview(Effect::None);
      if (u->back) {
        DeleteDC(u->backDc);
        DeleteObject(u->back);
      }
      g_ui = nullptr;
      delete u;
      return 0;
    }
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

void ShowSettingsWindow(HINSTANCE inst, UiHost* host) {
  if (g_ui) {
    Rebuild();
    ShowWindow(g_ui->hwnd, SW_SHOWNORMAL);
    SetForegroundWindow(g_ui->hwnd);
    return;
  }
  static bool registered = false;
  if (!registered) {
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = Proc;
    wc.hInstance = inst;
    wc.lpszClassName = kClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(IDI_APP));
    wc.hIconSm = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
                                               GetSystemMetrics(SM_CXSMICON),
                                               GetSystemMetrics(SM_CYSMICON), 0));
    RegisterClassExW(&wc);
    registered = true;
  }
  g_ui = new Ui();
  g_ui->inst = inst;
  g_ui->host = host;
  g_ui->pane = Clamp(host->Prefs().pane, 0, PANE_COUNT - 1);
  g_ui->model = Model(host->Prefs().model);  // the one shown last, unless only the other is there
  Build();
  const Effect light = host->Prefs().keys[g_ui->model].light;
  if (light != Effect::None && light != g_ui->fx) {
    g_ui->fx = light;
    Build();
  }

  // Place it on the monitor with the pointer, sized for its DPI.
  POINT pt;
  GetCursorPos(&pt);
  HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
  UINT dx = 96, dy = 96;
  GetDpiForMonitor(mon, MDT_EFFECTIVE_DPI, &dx, &dy);
  g_ui->dpi = float(dx) * TextScale(mon, dx);
  MONITORINFO mi{sizeof mi};
  GetMonitorInfoW(mon, &mi);
  const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_THICKFRAME;
  const int workH = mi.rcWork.bottom - mi.rcWork.top;
  RECT r{0, 0, LONG(kWidth * K()), std::min<LONG>(LONG(kHeight * K()), workH - 80)};
  AdjustWindowRectExForDpi(&r, style, FALSE, 0, dx);
  const int ww = r.right - r.left, wh = r.bottom - r.top;
  const int x = mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - ww) / 2;
  const int y = mi.rcWork.top + (workH - wh) / 2;
  HWND h = CreateWindowExW(0, kClass, Tr(L"Freelight Settings", L"Freelight – Einstellungen"), style,
                           x, y, ww, wh, nullptr, nullptr, inst, nullptr);
  if (!h) {
    delete g_ui;
    g_ui = nullptr;
    return;
  }
  g_ui->hwnd = h;
  const UINT real = GetDpiForWindow(h);
  g_ui->dpi = float(real) * TextScale(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), real);
  ApplyTheme();
  Relayout();
#ifndef FREELIGHT_UI_PREVIEW  // the preview tool only prints the window
  ShowWindow(h, SW_SHOWNORMAL);
  UpdateWindow(h);
  SetForegroundWindow(h);
#endif
}

#ifdef FREELIGHT_UI_PREVIEW
void UiPreviewKey(int k) { g_previewKey = k; }
void UiPreviewCapture(int gesture) {
  g_ui->captureModel = g_ui->model;
  g_ui->capture = gesture;
  Rebuild();
}
// A demo as it is at that moment, < 0 = its still picture.
void UiPreviewDemo(const demo::What& w, double ms) {
  g_ui->demo = g_ui->demoNext = w;
  g_previewMs = ms;
}
demo::What UiPreviewShown() { return g_ui->demo; }
float UiPreviewScroll() { return g_ui->scroll; }
HWND UiPreviewSetup(int pane, Effect fx, int dpi, bool focus, bool dark) {
  g_previewDark = dark;
  Ui& u = *g_ui;
  u.dpi = float(dpi);
  u.fx = fx;
  u.key = g_previewKey;
  u.model = Model(u.host->Prefs().model);
  SetWindowPos(u.hwnd, nullptr, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  RECT r{0, 0, LONG(kWidth * K()), LONG(kHeight * K())};
  AdjustWindowRectExForDpi(&r, GetWindowLongW(u.hwnd, GWL_STYLE), FALSE, 0, GetDpiForWindow(u.hwnd));
  SetWindowPos(u.hwnd, nullptr, 0, 0, r.right - r.left, r.bottom - r.top,
               SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  ApplyTheme();
  ShowPane(pane);
  u.showFocus = focus;
  if (focus) {
    MoveFocus(1);
    MoveFocus(1);
  }
  return u.hwnd;
}
#endif

void RefreshSettingsWindow() {
  if (!g_ui) return;
  if (g_ui->dragging >= 0 || g_ui->pressed >= 0 || g_ui->animating) {
    g_ui->stale = true;
    InvalidateRect(g_ui->hwnd, nullptr, FALSE);  // just repaint while the user is interacting
    return;
  }
  Rebuild();  // texts that depend on the device or on other settings
}

void RepaintSettingsWindow() {
  if (!g_ui) return;
  InvalidateRect(g_ui->hwnd, nullptr, FALSE);
  DemoTick();
}

void SettingsWindowPressed(const demo::What& w) {
  if (!g_ui) return;
  Ui& u = *g_ui;
  if (u.pane != PANE_BUTTONS || w.model != u.model) {  // not on show, and not to turn up later either
    u.told = demo::What();
    return;
  }
  u.told = u.demo = u.demoNext = w;
  u.demoStart = NowMs();
  u.toldUntil = u.demoStart + 3000;
  u.demoTold = true;
  InvalidateDemo();
  DemoTick();
}

void CloseSettingsWindow() {
  if (g_ui) DestroyWindow(g_ui->hwnd);
}

bool IsSettingsDialogMessage(MSG*) { return false; }
