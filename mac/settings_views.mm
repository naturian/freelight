// SPDX-License-Identifier: MIT
#include "settings_views.h"

#include "../src/options.h"
#include "../src/talk.h"
#include "settings_chord.h"

NSString* Ns(const std::wstring& t) { return [NSString stringWithUTF8String:Narrow(t).c_str()] ?: @""; }

NSColor* Rgb(uint32_t rgb, CGFloat alpha) {
  return [NSColor colorWithSRGBRed:((rgb >> 16) & 255) / 255. green:((rgb >> 8) & 255) / 255. blue:(rgb & 255) / 255. alpha:alpha];
}

bool IsDark(NSAppearance* a) {
  return [[a bestMatchFromAppearancesWithNames:@[ NSAppearanceNameAqua, NSAppearanceNameDarkAqua ]] isEqual:NSAppearanceNameDarkAqua];
}
bool IsDark(NSView* v) { return IsDark(v.effectiveAppearance); }

NSTextField* Label(const std::wstring& text, NSFont* font, NSColor* color) {
  NSTextField* l = [NSTextField wrappingLabelWithString:Ns(text)];
  l.selectable = NO;
  l.font = font;
  l.textColor = color;
  return l;
}
// A text field keeps two points free on both sides; the text itself shall stand at x.
CGFloat Place(NSTextField* l, CGFloat x, CGFloat y, CGFloat w) {
  const CGFloat h = ceil([l.cell cellSizeForBounds:NSMakeRect(0, 0, w + 4, 1000)].height);
  l.frame = NSMakeRect(x - 2, y, w + 4, h);
  return h;
}

namespace {
NSBezierPath* Round(NSRect r, CGFloat rad) { return [NSBezierPath bezierPathWithRoundedRect:r xRadius:rad yRadius:rad]; }
NSBezierPath* Oval(NSPoint c, CGFloat r) { return [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(c.x - r, c.y - r, 2 * r, 2 * r)]; }
void Fill(NSBezierPath* p, NSColor* c) {
  [c setFill];
  [p fill];
}
void Stroke(NSBezierPath* p, NSColor* c, CGFloat w) {
  p.lineWidth = w;
  p.lineCapStyle = NSLineCapStyleRound;
  p.lineJoinStyle = NSLineJoinStyleRound;
  [c setStroke];
  [p stroke];
}
NSPoint Middle(NSRect r) { return NSMakePoint(NSMidX(r), NSMidY(r)); }
NSBezierPath* Lines(std::initializer_list<NSPoint> pts) {
  NSBezierPath* p = [NSBezierPath bezierPath];
  for (const NSPoint& q : pts) p.empty ? [p moveToPoint:q] : [p lineToPoint:q];
  return p;
}

void Text(const std::wstring& t, NSRect r, NSFont* f, NSColor* c, NSTextAlignment a) {
  NSMutableParagraphStyle* ps = [[NSMutableParagraphStyle alloc] init];
  ps.alignment = a;
  [Ns(t) drawWithRect:r
              options:NSStringDrawingUsesLineFragmentOrigin
           attributes:@{NSFontAttributeName : f, NSForegroundColorAttributeName : c, NSParagraphStyleAttributeName : ps}
              context:nil];
}

// White or black, whichever can be read on this colour.
NSColor* On(NSColor* back) {
  NSColor* c = [back colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
  const CGFloat light = 0.299 * c.redComponent + 0.587 * c.greenComponent + 0.114 * c.blueComponent;
  return light > 0.6 ? NSColor.blackColor : NSColor.whiteColor;
}

void Tick(NSPoint m, CGFloat r, NSColor* fill, NSColor* mark) {
  Fill(Oval(m, r), fill);
  Stroke(Lines({{m.x - r * 0.45, m.y + r * 0.02}, {m.x - r * 0.1, m.y + r * 0.38}, {m.x + r * 0.48, m.y - r * 0.34}}), mark, r * 0.28);
}

// A button that draws itself: one of several, of which one is chosen. VoiceOver asks its cell, which would otherwise
// call it "Button".
void BeChoice(NSButton* b) {
  [b setButtonType:NSButtonTypePushOnPushOff];
  b.bordered = NO;
  b.title = @"";
  b.cell.accessibilityRole = NSAccessibilityRadioButtonRole;
}

// The same small pictures as on Windows, 48 x 30 or a little less high.
void DrawEffect(Effect e, NSRect r, bool dark, uint32_t laser, uint32_t pen) {
  // What is drawn has to stand out: a white pen on dark, a black one on light.
  const bool onDark = e == Effect::Laser ? demo::OnDark(laser, dark) : e == Effect::Draw ? demo::OnDark(pen, dark) : dark;
  NSColor* paper = Rgb(onDark ? demo::kDarkPaper : demo::kLightPaper);
  NSColor* ink = Rgb(onDark ? 0x8E9AA9 : 0x98A3B1);
  NSColor* night = Rgb(dark ? 0x101215 : 0x353B44);
  const CGFloat cx = NSMidX(r), cy = NSMidY(r);
  if (e == Effect::None) {
    Stroke(Round(NSInsetRect(r, 0.75, 0.75), 4), ink, 1.5);
    Stroke(Lines({{r.origin.x + 15, NSMaxY(r) - 7}, {NSMaxX(r) - 15, r.origin.y + 7}}), ink, 1.5);
    return;
  }
  const bool dims = e == Effect::Spotlight || e == Effect::Squarelight;
  Fill(Round(r, 4), dims ? night : paper);
  if (e == Effect::Magnifier || e == Effect::Laser)
    for (int i = 0; i < 3; ++i) Fill(Round(NSMakeRect(r.origin.x + 6, r.origin.y + 6 + 7 * i, i == 2 ? 20 : 32, 3), 1.5), ink);
  if (e == Effect::Spotlight) {
    Fill(Oval({cx, cy}, 10), NSColor.whiteColor);
  } else if (e == Effect::Squarelight) {
    Fill(Round(NSMakeRect(cx - 14, cy - 8, 28, 16), 2), NSColor.whiteColor);
  } else if (e == Effect::Magnifier) {
    Fill(Oval({cx + 6, cy}, 11), dark ? Rgb(0x20262D) : NSColor.whiteColor);
    Fill(Round(NSMakeRect(cx, cy - 5, 12, 4), 2), ink);
    Fill(Round(NSMakeRect(cx, cy + 2, 9, 4), 2), ink);
    Stroke(Oval({cx + 6, cy}, 11), dark ? Rgb(0xE6EBF1) : night, 2);
  } else if (e == Effect::Laser) {
    Fill(Oval({cx + 9, cy}, 8), Rgb(laser, 0.33));
    Fill(Oval({cx + 9, cy}, 4), Rgb(laser));
  } else {
    NSBezierPath* p = [NSBezierPath bezierPath];
    [p moveToPoint:NSMakePoint(r.origin.x + 8, r.origin.y + 21)];
    [p curveToPoint:NSMakePoint(NSMaxX(r) - 8, r.origin.y + 9)
        controlPoint1:NSMakePoint(r.origin.x + 18, r.origin.y - 4)
        controlPoint2:NSMakePoint(r.origin.x + 28, r.origin.y + 38)];
    Stroke(p, Rgb(pen), 2.5);
  }
}

// ---------------------------------------------------------------- demo
// The small screen of a demo.
void DrawShapes(const std::vector<demo::Shape>& shapes, NSRect r) {
  using demo::Shape;
  NSGraphicsContext* now = NSGraphicsContext.currentContext;
  [now saveGraphicsState];
  NSAffineTransform* t = [NSAffineTransform transform];
  [t translateXBy:r.origin.x yBy:r.origin.y];
  [t scaleXBy:r.size.width / demo::kW yBy:r.size.height / demo::kH];
  [t concat];
  for (const Shape& s : shapes) {
    const NSRect b = NSMakeRect(s.x, s.y, s.w, s.h);
    NSColor* c = Rgb(s.rgb, Clamp(s.a, 0.f, 1.f));
    NSBezierPath* p = [NSBezierPath bezierPath];
    for (const demo::Point& q : s.pts) p.empty ? [p moveToPoint:NSMakePoint(q.x, q.y)] : [p lineToPoint:NSMakePoint(q.x, q.y)];
    switch (s.kind) {
      case Shape::Box:
      case Shape::Oval:
        p = s.kind == Shape::Box ? Round(b, s.r) : [NSBezierPath bezierPathWithOvalInRect:b];
        s.stroke > 0 ? Stroke(p, c, s.stroke) : Fill(p, c);
        break;
      case Shape::Line: Stroke(p, c, s.stroke); break;
      case Shape::Area: Fill(p, c); break;
      case Shape::Text: {
        NSDictionary* how = @{NSFontAttributeName : [NSFont systemFontOfSize:s.size weight:s.bold ? NSFontWeightSemibold : NSFontWeightRegular],
                              NSForegroundColorAttributeName : c};
        const NSSize z = [Ns(s.text) sizeWithAttributes:how];
        [Ns(s.text) drawAtPoint:NSMakePoint(NSMidX(b) - z.width / 2, NSMidY(b) - z.height / 2) withAttributes:how];
        break;
      }
      case Shape::Dim:
        [p appendBezierPathWithRect:NSMakeRect(-1, -1, demo::kW + 2, demo::kH + 2)];
        [p appendBezierPath:Round(b, s.r)];
        p.windingRule = NSWindingRuleEvenOdd;  // what is inside both stays free
        Fill(p, c);
        break;
      case Shape::Clip:
        [now saveGraphicsState];
        [[NSBezierPath bezierPathWithOvalInRect:b] addClip];
        break;
      case Shape::Unclip: [now restoreGraphicsState]; break;
    }
  }
  [now restoreGraphicsState];
}

void DrawScreen(const std::vector<demo::Shape>& shapes, NSRect r, CGFloat rad) {
  [NSGraphicsContext saveGraphicsState];
  [Round(r, rad) addClip];
  DrawShapes(shapes, r);
  [NSGraphicsContext restoreGraphicsState];
  Stroke(Round(NSInsetRect(r, 0.5, 0.5), rad - 0.5), [NSColor.labelColor colorWithAlphaComponent:0.2], 1);
}

// The own key a demo is about, 0 = none. Not set for twice, it is that of the single press.
uint16_t DemoChord(const demo::What& w, const Settings& s) {
  if (w.action == KeyAction::Custom) return w.chord;
  if (w.action != KeyAction::Default || (w.press != G_TAP2 && w.press != G_BACK2 && w.press != G_NEXT2)) return 0;
  const KeyPrefs& k = s.keys[w.model];
  return k.act[w.press - 1] == KeyAction::Custom ? k.chord[w.press - 1] : uint16_t(0);
}

}  // namespace

void MacKeys(std::vector<demo::Shape>& shapes, uint16_t chord) {
  if (!chord) return;
  const uint16_t vk = chord & 0xFF;
  std::wstring key = MacChordName(vk);
  if (vk >= VK_MULTIPLY && vk <= VK_DIVIDE) key = key.substr(key.rfind(L' ') + 1);  // what is printed on it, without "Keypad"
  const bool other = !key.empty() && key != ChordName(vk);
  for (demo::Shape& s : shapes) {
    if (s.kind != demo::Shape::Text) continue;
    for (const uint16_t m : {CHORD_CTRL, CHORD_ALT, CHORD_SHIFT})
      if (ChordName(uint16_t(m | vk)) == s.text + L" + " + ChordName(vk)) s.text = MacModifiers(m);
    if (!other || !s.bold || s.text.size() < 2) continue;  // a sign is right already
    s.text = key;
    if (key.size() < 3) s.size = std::max(s.size, s.h * 0.6f);  // a sign instead of a word
  }
}

namespace {
void DrawPicture(const demo::What& w, const Settings& s, NSRect r, CGFloat rad, bool dark) {
  std::vector<demo::Shape> shapes = demo::Picture(w, s, dark);
  if (!shapes.empty()) {
    MacKeys(shapes, DemoChord(w, s));
    return DrawScreen(shapes, r, rad);
  }
  [NSGraphicsContext saveGraphicsState];
  NSAffineTransform* t = [NSAffineTransform transform];
  [t translateXBy:r.origin.x yBy:r.origin.y];
  [t scaleXBy:r.size.width / 48 yBy:r.size.height / 27];
  [t concat];
  DrawEffect(demo::Held(w), NSMakeRect(0, 0, 48, 27), dark, s.laserColor, s.penColor);
  [NSGraphicsContext restoreGraphicsState];
}
}  // namespace

std::wstring DemoSays(const demo::What& w, const Settings& s) {
  std::wstring t = demo::Says(w, s);
  if (w.action == KeyAction::Custom && w.chord)
    if (const size_t at = t.find(ChordName(w.chord)); at != std::wstring::npos) t.replace(at, ChordName(w.chord).size(), MacChordName(w.chord));
  return t;
}

NSImage* DemoPicture(const demo::What& w, const Settings* s) {
  const demo::What what = w;
  NSImage* i = [NSImage imageWithSize:NSMakeSize(32, 18) flipped:YES drawingHandler:^(NSRect r) {
    DrawPicture(what, *s, r, 3, IsDark(NSAppearance.currentDrawingAppearance));
    return YES;
  }];
  i.cacheMode = NSImageCacheNever;  // it may be light now and dark later
  return i;
}

@implementation FLFlipped
- (BOOL)isFlipped {
  return YES;
}
@end

@implementation FLPage
- (instancetype)initWithFrame:(NSRect)f {
  if ((self = [super initWithFrame:f]))
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
                                                       options:NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved |
                                                               NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect
                                                         owner:self
                                                      userInfo:nil]];
  return self;
}
- (void)mouseEntered:(NSEvent*)e {
  if (self.pointer) self.pointer(e.locationInWindow, YES);
}
- (void)mouseMoved:(NSEvent*)e {
  if (self.pointer) self.pointer(e.locationInWindow, YES);
}
- (void)mouseExited:(NSEvent*)e {
  if (self.pointer) self.pointer(e.locationInWindow, NO);
}
@end

// ---------------------------------------------------------------- group
@implementation FLGroup {
  std::vector<CGFloat> lines_;
}
- (void)lineAt:(CGFloat)y {
  lines_.push_back(y);
}
- (void)drawRect:(NSRect)dirty {
  // As the boxes in System Settings: a little lighter than the window in light mode, and in dark mode.
  const bool contrast = NSWorkspace.sharedWorkspace.accessibilityDisplayShouldIncreaseContrast;
  NSBezierPath* box = Round(NSInsetRect(self.bounds, 0.5, 0.5), 10);
  Fill(box, IsDark(self) ? [NSColor colorWithWhite:1 alpha:0.045] : [NSColor colorWithWhite:0 alpha:0.03]);
  Stroke(box, contrast ? NSColor.labelColor : [NSColor.separatorColor colorWithAlphaComponent:IsDark(self) ? 0.08 : 0.06], 1);
  [NSColor.separatorColor setFill];
  for (const CGFloat y : lines_) NSRectFillUsingOperation(NSMakeRect(14, y, self.bounds.size.width - 28, 1), NSCompositingOperationSourceOver);
}
@end

// ---------------------------------------------------------------- effect
@implementation FLTile {
  BOOL inside_;
}
- (instancetype)initWithFrame:(NSRect)f {
  if ((self = [super initWithFrame:f])) {
    BeChoice(self);
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect
                                                       options:NSTrackingMouseEnteredAndExited | NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect
                                                         owner:self
                                                      userInfo:nil]];
  }
  return self;
}
- (void)mouseEntered:(NSEvent*)e {
  inside_ = YES;
  self.needsDisplay = YES;
}
- (void)mouseExited:(NSEvent*)e {
  inside_ = NO;
  self.needsDisplay = YES;
}
- (void)drawRect:(NSRect)dirty {
  const NSRect b = self.bounds;
  const bool on = self.state == NSControlStateValueOn;
  if (on) {
    Fill(Round(b, 8), [NSColor.controlAccentColor colorWithAlphaComponent:IsDark(self) ? 0.24 : 0.13]);
    Stroke(Round(NSInsetRect(b, 1, 1), 7), NSColor.controlAccentColor, 2);
  } else if (inside_ || self.highlighted) {
    Fill(Round(b, 8), [NSColor.labelColor colorWithAlphaComponent:self.highlighted ? 0.1 : 0.05]);
  }
  DrawEffect(self.effect, NSMakeRect(round((b.size.width - 48) / 2), 9, 48, 30), IsDark(self), self.laser, self.pen);
  Text(self.effect == Effect::None ? Tr(L"Off", L"Aus") : EffectName(self.effect), NSMakeRect(0, 44, b.size.width, 18),
       [NSFont systemFontOfSize:12 weight:on ? NSFontWeightSemibold : NSFontWeightRegular], NSColor.labelColor, NSTextAlignmentCenter);
  if (on) Tick({b.size.width - 11, 11}, 7, NSColor.controlAccentColor, On(NSColor.controlAccentColor));
}
- (BOOL)isFlipped {
  return YES;
}
- (void)drawFocusRingMask {
  [Round(self.bounds, 8) fill];
}
- (NSRect)focusRingMaskBounds {
  return self.bounds;
}
@end

// ---------------------------------------------------------------- colour
@implementation FLSwatch
- (instancetype)initWithFrame:(NSRect)f {
  if ((self = [super initWithFrame:f])) {
    BeChoice(self);
  }
  return self;
}
- (BOOL)isFlipped {
  return YES;
}
- (void)drawRect:(NSRect)dirty {
  const NSPoint m = Middle(self.bounds);
  const CGFloat r = self.bounds.size.width / 2 - 4;
  NSColor* c = Rgb(self.rgb);
  Fill(Oval(m, r), c);
  Stroke(Oval(m, r - 0.5), [NSColor.labelColor colorWithAlphaComponent:0.25], 1);
  if (self.state == NSControlStateValueOn) {
    Tick(m, r - 3, c, On(c));
    Stroke(Oval(m, r + 2.5), NSColor.controlAccentColor, 2);
  }
}
- (void)drawFocusRingMask {
  [Oval(Middle(self.bounds), self.bounds.size.width / 2) fill];
}
- (NSRect)focusRingMaskBounds {
  return self.bounds;
}
@end

// ---------------------------------------------------------------- action
@implementation FLPicture
- (void)setWhat:(demo::What)w {
  _what = w;
  self.needsDisplay = YES;  // its colours may have changed as well
}
- (void)drawRect:(NSRect)dirty {
  DrawPicture(self.what, self.host->Prefs(), self.bounds, 4, IsDark(self));
}
@end

// ---------------------------------------------------------------- remote
constexpr CGFloat kDemoEdge = 14, kDemoTop = 244;
const CGFloat kRemoteHeight = 420;

@implementation FLRemote {
  LPARAM now_;
  BOOL on_;
  NSTextField *first_, *second_;  // below the picture
}
- (instancetype)initWithFrame:(NSRect)f {
  if ((self = [super initWithFrame:f])) {
    [self addSubview:first_ = Label(L"", [NSFont systemFontOfSize:13], NSColor.labelColor)];
    [self addSubview:second_ = Label(L"", [NSFont systemFontOfSize:11], NSColor.secondaryLabelColor)];
    first_.accessibilityElement = second_.accessibilityElement = NO;  // the picture says it
  }
  return self;
}
// Proportions as on the real remotes. The Spotlight 1 has no action button.
- (NSRect)body {
  const CGFloat w = self.model == SPOTLIGHT_1 ? 50 : 54;
  return NSMakeRect(round((self.bounds.size.width - w) / 2), 22, w, 210);
}
- (std::vector<NSRect>)keys {  // highlight, back, next, action
  const NSRect b = [self body];
  auto round = [&](CGFloat cx, CGFloat cy, CGFloat d) { return NSMakeRect(b.origin.x + cx - d / 2, b.origin.y + cy - d / 2, d, d); };
  if (self.model == SPOTLIGHT_1) return {round(25, 31, 23), round(25, 100, 23), round(25, 65.5, 39)};
  return {round(27, 39, 49), round(13.8, 78.5, 23), round(40.2, 78.5, 23), NSMakeRect(b.origin.x + 51, b.origin.y + 26, 7, 27)};
}
- (int)pressAt:(NSPoint)p {
  static const int presses[] = {demo::kLight, G_BACK, G_NEXT, G_ACTION};
  const std::vector<NSRect> keys = [self keys];
  for (size_t i = 0; i < keys.size(); ++i) {
    const CGFloat more = keys[i].size.width < 10 ? 7 : keys[i].size.width < 30 ? 1.5 : 0;
    if (NSPointInRect(p, NSInsetRect(keys[i], -more, -more))) return presses[i];
  }
  return -1;
}
- (int)keyAt:(NSPoint)p {
  const int press = [self pressAt:p];
  return press < 0 ? -1 : press == demo::kLight ? 0 : press == G_ACTION ? 2 : 1;
}
- (BOOL)acceptsFirstMouse:(NSEvent*)e {
  return YES;
}
- (void)mouseDown:(NSEvent*)e {
}
- (void)mouseUp:(NSEvent*)e {
  const int k = [self keyAt:[self convertPoint:e.locationInWindow fromView:nil]];
  if (k >= 0 && self.picked) self.picked(k);
}
- (void)resetCursorRects {
  for (NSRect r : [self keys]) [self addCursorRect:r cursor:NSCursor.pointingHandCursor];
}
- (void)look {
  const BOOL on = self.host->RemoteConnected(self.model);
  const LPARAM now = on ? self.host->RemoteButtons(self.model) : 0;
  if (on == on_ && now == now_ && second_.stringValue.length + first_.stringValue.length) return;
  on_ = on;
  now_ = now;
  self.needsDisplay = YES;
  [self words];
}
- (void)setShow:(DemoShow)show {
  const bool other = show.what != _show.what || show.told != _show.told;
  _show = std::move(show);
  self.needsDisplay = YES;
  if (other) [self words];
}
- (BOOL)plays {  // else what is really pressed comes first
  return _show.what && (_show.told || !now_);
}
- (NSRect)screen {
  const CGFloat w = self.bounds.size.width - 2 * kDemoEdge;
  return NSMakeRect(kDemoEdge, kDemoTop + 20, w, round(w * demo::kH / demo::kW));
}
- (void)words {
  const CGFloat w = self.bounds.size.width - 2 * kDemoEdge;
  auto put = [&](NSTextField* l, const std::wstring& t, NSTextAlignment a, CGFloat y) {
    l.stringValue = Ns(t);
    l.hidden = t.empty();
    l.alignment = a;
    return t.empty() ? 0 : Place(l, kDemoEdge, y, w);
  };
  NSFont* head = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
  if (self.plays) {
    first_.font = head;
    put(first_, demo::Title(_show.what), NSTextAlignmentLeft, kDemoTop - 2);
    put(second_, DemoSays(_show.what, self.host->Prefs()), NSTextAlignmentLeft, NSMaxY(self.screen) + 6);
    return;
  }
  // What is pressed right now, by its name: light and hard look much the same.
  const wchar_t* name = PressedName(now_, self.model == SPOTLIGHT_1);
  first_.font = name ? head : [NSFont systemFontOfSize:12];
  const CGFloat h = put(first_, name ? name : on_ ? L"" : Tr(L"Not connected. Press a button on the remote.", L"Nicht verbunden. Drück eine Taste am Spotlight."),
                        NSTextAlignmentCenter, kDemoTop - 2);
  put(second_, name ? L"" : Tr(L"Press a button on the remote or point at an action to see here what it does.",
                               L"Drück eine Taste am Spotlight oder zeig auf eine Aktion, dann siehst du hier, was passiert."),
      NSTextAlignmentCenter, kDemoTop + (h > 0 ? h + 8 : 0));
}
- (BOOL)isAccessibilityElement {
  return YES;
}
- (NSAccessibilityRole)accessibilityRole {
  return NSAccessibilityImageRole;
}
- (NSString*)accessibilityLabel {
  std::wstring t = self.model == SPOTLIGHT_1 ? L"Spotlight 1" : L"Spotlight 2";
  if (!on_) t += std::wstring(L", ") + Tr(L"not connected", L"nicht verbunden");
  if (const wchar_t* name = PressedName(now_, self.model == SPOTLIGHT_1)) t += std::wstring(L", ") + name + Tr(L": pressed", L": gedrückt");
  return Ns(t);
}
- (id)accessibilityValue {
  return self.plays ? [NSString stringWithFormat:@"%@: %@", first_.stringValue, second_.stringValue] : second_.stringValue;
}
- (void)drawRect:(NSRect)dirty {
  const bool demo = self.plays;
  const demo::Frame shown = demo ? _show.frame : demo::Frame();
  const LPARAM now = demo && !_show.told ? shown.buttons : now_;
  const bool dark = IsDark(self), one = self.model == SPOTLIGHT_1, hard = now & BTN_HARD, soft = (now & BTN_SOFT) && !hard;
  const CGFloat a = on_ ? 1 : 0.43;
  NSColor* accent = NSColor.controlAccentColor;
  NSColor* chosen = [NSColor colorWithWhite:1 alpha:on_ ? 0.94 : 0.6];  // the button whose settings are shown
  auto metal = [&](NSRect r, CGFloat rad, uint32_t edge, uint32_t middle) {
    NSGradient* g = [[NSGradient alloc] initWithColorsAndLocations:Rgb(edge, a), 0., Rgb(middle, a), 0.55, Rgb(edge, a), 1., nil];
    [g drawInBezierPath:Round(r, rad) angle:0];
    Stroke(Round(r, rad), Rgb(dark ? 0x8A8D92 : 0x55585C, a), 1);
  };
  auto roundKey = [&](NSRect r, uint32_t top, uint32_t bottom, bool lit, bool marked) {
    NSBezierPath* p = [NSBezierPath bezierPathWithOvalInRect:r];
    if (lit) return Fill(p, accent);
    [[[NSGradient alloc] initWithStartingColor:Rgb(top, a) endingColor:Rgb(bottom, a)] drawInBezierPath:p angle:90];
    Stroke([NSBezierPath bezierPathWithOvalInRect:marked ? NSInsetRect(r, 1, 1) : r], marked ? chosen : Rgb(0x1A1A1A, a * 0.75), marked ? 2 : 1);
  };
  auto arrow = [&](NSRect r, CGFloat d, CGFloat size, NSColor* c) {
    const NSPoint m = Middle(r);
    Stroke(Lines({{m.x - d * size * 0.5, m.y - size}, {m.x + d * size * 0.6, m.y}, {m.x - d * size * 0.5, m.y + size}}), c, 1.8);
  };

  const NSRect body = [self body];
  const std::vector<NSRect> keys = [self keys];
  [NSGraphicsContext saveGraphicsState];
  if (demo) {  // held at its lower end and moved
    [Round(self.bounds, 10) addClip];
    NSAffineTransform* t = [NSAffineTransform transform];
    [t translateXBy:NSMidX(body) + shown.swayX * 6 + (shown.buzz > 0 ? 1.6 * _show.shake : 0)
                yBy:NSMaxY(body) + shown.swayY * 7 - std::fabs(shown.swayX) * 2];
    [t rotateByDegrees:shown.swayX * 8];
    [t translateXBy:-NSMidX(body) yBy:-NSMaxY(body)];
    [t concat];
    if (shown.laser)
      for (const CGFloat width : {7., 2.})
        Stroke(Lines({{NSMidX(body), body.origin.y + 1}, {NSMidX(body), body.origin.y - 60}}), Rgb(0xFF2020, width > 3 ? 0.27 : 1), width);
  }
  if (one) {
    metal(body, 4, 0x5E6063, 0x8E9094);
  } else {
    const bool lit = now & (BTN_ACTION | BTN_ACTION_SHORT);
    Fill(Round(keys[3], 2), lit ? accent : Rgb(dark ? 0x9A9DA2 : 0x1C1C1C, a));  // sticks out of the side
    if (lit || self.key == 2) Stroke(Round(NSInsetRect(keys[3], -2.5, -2.5), 4), lit ? accent : NSColor.labelColor, 2);
    metal(body, 18, 0x262626, 0x4C4C4C);
    Fill(Round(NSMakeRect(NSMidX(body) - 2, body.origin.y + body.size.height * 0.752 - 1, 4, 2), 1), Rgb(0xFFFFFF, a));  // the status light
  }
  const NSRect pad = keys[0];
  if (hard)
    for (int i = 1; i <= 2; ++i)
      Stroke(Oval(Middle(pad), pad.size.width / 2 + (i == 1 ? 9 : 15)), [accent colorWithAlphaComponent:i == 1 ? 0.5 : 0.27], 2);
  roundKey(pad, one ? 0x7C7E82 : 0x2C2C2C, one ? 0x86888C : 0x7E7E7E, hard, self.key == 0);
  if (soft || (now & (BTN_TAP | BTN_DOUBLETAP))) {
    Fill([NSBezierPath bezierPathWithOvalInRect:pad], [accent colorWithAlphaComponent:0.47]);
    Stroke([NSBezierPath bezierPathWithOvalInRect:NSInsetRect(pad, 1.5, 1.5)], accent, 3);
  }
  if (one) {  // its symbol: a dot in a circle
    NSColor* c = hard || soft ? NSColor.whiteColor : Rgb(0x2E2F31, a);
    Stroke(Oval(Middle(pad), 4), c, 1.6);
    Fill(Oval(Middle(pad), 1.5), c);
  }
  const LPARAM bits[] = {0, BTN_BACK | BTN_BACK_HOLD, BTN_NEXT | BTN_NEXT_HOLD};
  for (size_t i = 1; i < 3; ++i) {
    const bool lit = now & bits[i], big = one && i == 2;
    if (one && !big) roundKey(keys[i], 0x7C7E82, 0x86888C, lit, self.key == 1);
    else roundKey(keys[i], 0x2A2A2A, big ? 0x3C3E40 : 0x333333, lit, self.key == 1);
    arrow(keys[i], i == 2 ? 1 : -1, big ? 6 : 4, lit ? On(accent) : one && !big ? Rgb(0x2E2F31, a) : Rgb(0xC8C8C8, a));
  }

  if (shown.ring >= 0) {
    const LPARAM at = shown.ringAt;
    const NSRect r = keys[at & (BTN_BACK | BTN_BACK_HOLD) ? 1 : at & (BTN_NEXT | BTN_NEXT_HOLD) ? 2 : at & (BTN_ACTION | BTN_ACTION_SHORT) && !one ? 3 : 0];
    Stroke(Oval(Middle(r), std::min(r.size.width, r.size.height) / 2 + 3 + 16 * shown.ring), [accent colorWithAlphaComponent:0.86 * (1 - shown.ring)], 2.5);
  }
  [NSGraphicsContext restoreGraphicsState];
  if (!demo) return;

  if (shown.buzz > 0)  // it vibrates: arcs on both sides
    for (int i = 0; i < 2; ++i)
      for (const CGFloat from : {-28., 152.}) {
        NSBezierPath* p = [NSBezierPath bezierPath];
        [p appendBezierPathWithArcWithCenter:Middle(body) radius:body.size.width / 2 + 13 + 9 * i startAngle:from endAngle:from + 56];
        Stroke(p, [accent colorWithAlphaComponent:i ? 0.51 : 0.94], 2.6);
      }
  if (shown.upDown) {  // beside it: which way it is moved
    const CGFloat cx = shown.around ? 24 : 30, cy = body.origin.y + body.size.height * 0.62;
    auto head = [&](CGFloat dx, CGFloat dy, float way) {
      const NSPoint m = NSMakePoint(cx + dx * 13, cy + dy * 13);
      const bool on = way > 0.12f;
      Stroke(Lines({{m.x - dx * 5 - dy * 5, m.y - dy * 5 - dx * 5}, m, {m.x - dx * 5 + dy * 5, m.y - dy * 5 + dx * 5}}),
             on ? accent : [NSColor.labelColor colorWithAlphaComponent:0.25], on ? 2.6 : 2);
    };
    head(0, -1, -shown.swayY);
    head(0, 1, shown.swayY);
    if (shown.around) {
      head(-1, 0, -shown.swayX);
      head(1, 0, shown.swayX);
    }
  }
  std::vector<demo::Shape> shapes = shown.shapes;
  MacKeys(shapes, DemoChord(_show.what, self.host->Prefs()));
  DrawScreen(shapes, self.screen, 5);
}
@end

// ---------------------------------------------------------------- breathing
@implementation FLBreath
- (void)setMs:(double)ms {
  if (ms < 0 && _ms < 0) return;
  _ms = ms;
  self.needsDisplay = YES;
}
- (void)drawRect:(NSRect)dirty {
  const Breath b = Breath::At(self.ms);
  // Without animations the circle only changes between breathing in and out.
  const bool still = NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
  const CGFloat full = still ? (b.phase == Breath::In || b.phase == Breath::Hold ? 1 : 0) : CGFloat(b.size);
  const CGFloat most = self.bounds.size.width / 2 - 1, r = most * (14 + 28 * full) / 42;
  const NSPoint m = Middle(self.bounds);
  Stroke(Oval(m, most), [NSColor.labelColor colorWithAlphaComponent:0.18], 1.5);
  Fill(Oval(m, r), [NSColor.controlAccentColor colorWithAlphaComponent:0.2]);
  Fill(Oval(m, r * 0.72), NSColor.controlAccentColor);
}
@end

// ---------------------------------------------------------------- slider
@implementation FLSlider {
  BOOL holding_;
}
- (void)take {
  if (holding_ || !self.enabled) return;
  holding_ = YES;
  if (self.held) self.held(YES);
}
- (void)letGo {
  if (!holding_) return;
  if (NSEvent.pressedMouseButtons & 1)
    return [self performSelector:@selector(letGo) withObject:nil afterDelay:0.05 inModes:@[ NSRunLoopCommonModes ]];
  holding_ = NO;
  if (self.held) self.held(NO);
}
// So far mouseDown only comes back when the mouse is let go. It need not stay that way: letGo looks.
- (void)mouseDown:(NSEvent*)e {
  [self take];
  [super mouseDown:e];
  [self letGo];
}
- (BOOL)sendAction:(SEL)action to:(id)target {
  if (!holding_ && self.window.visible && (NSEvent.pressedMouseButtons & 1)) {
    [self take];
    [self letGo];
  }
  return [super sendAction:action to:target];
}
- (void)by:(int)steps {
  const int to = Clamp(self.intValue + steps * self.step, int(self.minValue), int(self.maxValue));
  if (to == self.intValue || !self.enabled) return;
  self.intValue = to;
  [self sendAction:self.action to:self.target];
}
- (void)keyDown:(NSEvent*)e {
  switch (e.keyCode) {
    case 0x7B: case 0x7D: return [self by:-1];  // left, down
    case 0x7C: case 0x7E: return [self by:1];
  }
  [super keyDown:e];
}
@end

// ---------------------------------------------------------------- pop-up button
@implementation FLPopUp
- (void)menuWillOpen:(NSMenu*)menu {
  if (self.open) self.open(YES);
}
- (void)menuDidClose:(NSMenu*)menu {
  if (self.open) self.open(NO);
}
- (void)menu:(NSMenu*)menu willHighlightItem:(NSMenuItem*)item {
  if (self.lit) self.lit(item);
}
@end

// ---------------------------------------------------------------- own key
@implementation FLRecorder {
  uint16_t mods_;
}
- (BOOL)acceptsFirstResponder {
  return YES;
}
- (BOOL)resignFirstResponder {
  if (self.left) self.left();
  return YES;
}
- (void)keyDown:(NSEvent*)e {
  if (!e.isARepeat && self.pressed) self.pressed(e.keyCode, e.modifierFlags);
}
// With Command it comes this way, before any menu gets it.
- (BOOL)performKeyEquivalent:(NSEvent*)e {
  if (self.window.firstResponder != self || e.type != NSEventTypeKeyDown) return NO;
  [self keyDown:e];
  return YES;
}
- (void)flagsChanged:(NSEvent*)e {
  mods_ = uint16_t((e.modifierFlags & NSEventModifierFlagCommand ? CHORD_CTRL : 0) | (e.modifierFlags & NSEventModifierFlagOption ? CHORD_ALT : 0) |
                   (e.modifierFlags & NSEventModifierFlagShift ? CHORD_SHIFT : 0));
  self.needsDisplay = YES;
}
- (BOOL)isAccessibilityElement {
  return YES;
}
- (NSAccessibilityRole)accessibilityRole {
  return NSAccessibilityTextFieldRole;
}
- (NSString*)accessibilityValue {
  return Ns(Tr(L"Press the key now…", L"Jetzt Taste drücken …"));
}
- (void)drawRect:(NSRect)dirty {
  NSBezierPath* p = Round(NSInsetRect(self.bounds, 1, 1), 6);
  Fill(p, [NSColor.controlAccentColor colorWithAlphaComponent:IsDark(self) ? 0.24 : 0.13]);
  Stroke(p, NSColor.controlAccentColor, 2);
  const std::wstring t = mods_ ? MacModifiers(mods_) + L" …" : Tr(L"Press the key now…", L"Jetzt Taste drücken …");
  Text(t, NSMakeRect(8, (self.bounds.size.height - 16) / 2, self.bounds.size.width - 16, 16), [NSFont systemFontOfSize:13], NSColor.labelColor,
       NSTextAlignmentCenter);
}
@end
