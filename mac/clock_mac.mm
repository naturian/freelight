// SPDX-License-Identifier: MIT
#import "clock_mac.h"

namespace {
constexpr double kW = 21, kH = 8;  // proportions, as on Windows

NSColor* Colour(int a, int r, int g, int b) {
  return [NSColor colorWithSRGBRed:r / 255. green:g / 255. blue:b / 255. alpha:a / 255.];
}
}  // namespace

// -------------------------------------------------------------------------- place and look
NSRect ClockArea(NSRect visible, NSRect whole, double notch) {
  whole.size.height -= notch;
  const NSRect r = NSIntersectionRect(visible, whole);
  return NSIsEmptyRect(r) ? whole : r;
}

NSRect KeepInside(NSRect r, NSRect a) {
  r.origin.x = std::max(NSMinX(a), std::min(r.origin.x, NSMaxX(a) - r.size.width));
  r.origin.y = std::min(NSMaxY(a) - r.size.height, std::max(r.origin.y, NSMinY(a)));
  return r;
}

NSRect DraggedClock(NSRect before, NSRect now, NSPoint from, NSPoint to, NSRect area) {
  now.origin.x = NSMinX(before) + to.x - from.x;
  now.origin.y = NSMaxY(before) + to.y - from.y - now.size.height;
  return KeepInside(now, area);  // not onto the audience's screen
}

NSRect ClockFrame(NSRect a, const ClockView& v) {
  // Readable from a step away: a good tenth of the screen's height.
  const double h = std::round(std::max(72., a.size.height / 9)) * (v.big ? 2 : 1), w = std::round(h * kW / kH);
  NSRect r = NSMakeRect(NSMidX(a) - w / 2 + v.x * a.size.width / 1000, NSMaxY(a) - h - v.y * a.size.height / 1000, w, h);
  r = KeepInside(r, a);
  r.origin.x = std::round(r.origin.x);
  r.origin.y = std::round(r.origin.y);
  return r;
}

void ClockPlace(NSRect a, NSRect r, int* x, int* y) {
  *x = int(std::lround((NSMidX(r) - NSMidX(a)) * 1000 / std::max(1., a.size.width)));
  *y = int(std::lround((NSMaxY(a) - NSMaxY(r)) * 1000 / std::max(1., a.size.height)));
}

void DrawClock(NSSize s, const std::wstring& text, ClockLook look) {
  // White on dark red, black on amber, white on near black: all readable from a step away.
  NSColor* back = look == ClockLook::Flash  ? Colour(250, 255, 255, 255)
                  : look == ClockLook::Over ? Colour(240, 176, 24, 24)
                  : look == ClockLook::Soon ? Colour(240, 255, 190, 60)
                                            : Colour(235, 28, 28, 32);
  NSColor* fore = look == ClockLook::Flash  ? Colour(255, 176, 24, 24)
                  : look == ClockLook::Soon ? Colour(255, 24, 24, 24)
                                            : Colour(255, 255, 255, 255);
  [back setFill];
  [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(0, 0, s.width, s.height) xRadius:s.height / 4 yRadius:s.height / 4] fill];
  NSString* t = [NSString stringWithUTF8String:Narrow(text).c_str()] ?: @"";
  // Digits of the same width, so that the text stands still while the seconds go by. Long texts
  // ("+1:02:15") get a smaller font instead of being cut off.
  for (double size = s.height * 0.56;; size *= 0.9) {
    NSFont* f = [NSFont monospacedDigitSystemFontOfSize:size weight:NSFontWeightSemibold];
    NSAttributedString* a = [[NSAttributedString alloc]
        initWithString:t
            attributes:@{NSFontAttributeName : f, NSForegroundColorAttributeName : fore}];
    const NSSize box = a.size;
    if (box.width > s.width * 0.9 && size > 8) continue;
    // By the height of the digits: the line has more room above them than below.
    [a drawAtPoint:NSMakePoint((s.width - box.width) / 2, (s.height - f.capHeight) / 2 + f.descender)];
    break;
  }
}

// -------------------------------------------------------------------------- the panel
@interface FLClockPanel : NSPanel
@end
@implementation FLClockPanel
- (BOOL)canBecomeKeyWindow {
  return NO;  // the show must keep the keyboard, also after a click on the clock
}
- (BOOL)canBecomeMainWindow {
  return NO;
}
- (NSRect)constrainFrameRect:(NSRect)r toScreen:(NSScreen*)s {
  return r;
}
@end

// What the mouse does to it.
struct ClockDrag {
  static void Begin(MacClock& c, NSPoint at) {
    if (!c.shown_) return;
    c.moving_ = true;
    c.grabbed_ = at;
    c.before_ = c.panel_.frame;
  }
  static void Move(MacClock& c, NSPoint at) {
    if (!c.moving_) return;
    [c.panel_ setFrameOrigin:DraggedClock(c.before_, c.panel_.frame, c.grabbed_, at, c.area_).origin];
  }
  static void End(MacClock& c) {
    if (!c.moving_) return;
    c.moving_ = false;
    const NSRect r = c.panel_.frame;
    // Only clicked: rounding would let it creep a little each time.
    if (NSMinX(r) == NSMinX(c.before_) && NSMaxY(r) == NSMaxY(c.before_)) return;
    ClockPlace(c.area_, r, &c.view_.x, &c.view_.y);
    if (c.moved) c.moved(c.view_.x, c.view_.y);
  }
  static const ClockView& What(const MacClock& c) { return c.view_; }
};

@interface FLClockView : NSView
@property(nonatomic) MacClock* clock;  // null when that is gone
@end
@implementation FLClockView
- (BOOL)isOpaque {
  return NO;
}
- (void)drawRect:(NSRect)dirty {
  if (!self.clock) return;
  const ClockView& v = ClockDrag::What(*self.clock);
  DrawClock(self.bounds.size, v.text, v.look);
}
- (BOOL)acceptsFirstMouse:(NSEvent*)e {
  return YES;  // we are never the program in front
}
- (void)mouseDown:(NSEvent*)e {
  if (self.clock) ClockDrag::Begin(*self.clock, NSEvent.mouseLocation);
}
- (void)mouseDragged:(NSEvent*)e {
  if (self.clock) ClockDrag::Move(*self.clock, NSEvent.mouseLocation);
}
- (void)mouseUp:(NSEvent*)e {
  if (self.clock) ClockDrag::End(*self.clock);
}
@end

MacClock::~MacClock() {
  if (!panel_) return;
  static_cast<FLClockView*>(panel_.contentView).clock = nullptr;
  [panel_ orderOut:nil];
  [panel_ close];
}

void MacClock::Show(NSScreen* screen, const ClockView& v) {
  if (!screen) return Hide();
  const NSRect area = ClockArea(screen.visibleFrame, screen.frame, screen.safeAreaInsets.top);
  const bool same = shown_ && NSEqualRects(area, area_);
  if (same && v.text == view_.text && v.look == view_.look && v.big == view_.big && v.x == view_.x && v.y == view_.y) return;
  if (!same && moving_) return Hide();  // its screen has changed under it
  if (!panel_) {
    panel_ = [[FLClockPanel alloc] initWithContentRect:NSMakeRect(0, 0, 10, 10)
                                             styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                                               backing:NSBackingStoreBuffered
                                                 defer:YES];
    panel_.releasedWhenClosed = NO;
    panel_.opaque = NO;
    panel_.backgroundColor = NSColor.clearColor;
    panel_.hasShadow = NO;
    panel_.hidesOnDeactivate = NO;
    panel_.canHide = NO;
    panel_.excludedFromWindowsMenu = YES;
    panel_.restorable = NO;
    panel_.animationBehavior = NSWindowAnimationBehaviorNone;
    panel_.accessibilityElement = NO;
    // Not in a shared screen or a recording either: it is for the presenter only. (Newer versions of
    // macOS leave it to the recording program whether it takes any notice of this.)
    panel_.sharingType = NSWindowSharingNone;
    // As high as the effects, see NewWindow in overlay_mac.mm: also above a full-screen show.
    panel_.level = CGShieldingWindowLevel() + 1;
    NSWindowCollectionBehavior b = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorStationary |
                                   NSWindowCollectionBehaviorIgnoresCycle |
                                   NSWindowCollectionBehaviorFullScreenAuxiliary;
    if (@available(macOS 13.0, *)) b |= NSWindowCollectionBehaviorCanJoinAllApplications;
    panel_.collectionBehavior = b;
    FLClockView* view = [[FLClockView alloc] initWithFrame:NSMakeRect(0, 0, 10, 10)];
    view.clock = this;
    panel_.contentView = view;
  }
  area_ = area;
  view_ = v;
  NSRect r = ClockFrame(area, v);
  if (moving_) {  // it stays under the hand, whatever it shows
    const NSRect now = panel_.frame;
    r.origin = NSMakePoint(NSMinX(now), NSMaxY(now) - r.size.height);
    r = KeepInside(r, area);
  }
  [panel_ setFrame:r display:NO];
  panel_.contentView.needsDisplay = YES;
  shown_ = true;
  [panel_ orderFrontRegardless];  // does not activate the app
}

void MacClock::Hide() {
  if (shown_) [panel_ orderOut:nil];
  shown_ = moving_ = false;
}
