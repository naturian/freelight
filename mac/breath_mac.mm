// SPDX-License-Identifier: MIT
#import "breath_mac.h"

namespace {
NSColor* Colour(uint32_t c) {
  return [NSColor colorWithSRGBRed:(c >> 16 & 255) / 255. green:(c >> 8 & 255) / 255. blue:(c & 255) / 255. alpha:1];
}
void Disc(double x, double y, double r, uint32_t c) {
  [Colour(c) setFill];
  [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x - r, y - r, 2 * r, 2 * r)] fill];
}
void Words(const std::wstring& text, double size, bool bold, double y, uint32_t c) {
  NSFont* f = [NSFont systemFontOfSize:size weight:bold ? NSFontWeightSemibold : NSFontWeightRegular];
  NSAttributedString* a = [[NSAttributedString alloc] initWithString:[NSString stringWithUTF8String:Narrow(text).c_str()] ?: @""
                                                          attributes:@{NSFontAttributeName : f, NSForegroundColorAttributeName : Colour(c)}];
  const NSSize s = a.size;
  [a drawAtPoint:NSMakePoint(breath::kMidX - s.width / 2, y - s.height / 2)];
}
}  // namespace

void DrawBreath(double ms, bool still) {
  using namespace breath;
  const Look p = At(ms, still);
  [Colour(kBack) setFill];
  [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(0, 0, kW, kH) xRadius:12 yRadius:12] fill];
  Words(Title(), kTitle, true, kTitleY, kWhite);
  Words(Line(), kSmall, false, kLineY, kSoft);
  Disc(kMidX, kMidY, kOuter, kRing);
  Disc(kMidX, kMidY, p.middle, kMiddle);
  Disc(kMidX, kMidY, p.fill, kFill);
  Words(p.word, p.count ? kCount : kWord, true, kMidY, kDark);
  if (!p.lit) Words(Hint(), kSmall, false, kHintY, kSoft);
  for (int i = 0; p.lit && i < Breath::kRounds; ++i) Disc(DotX(i), kDotsY, kDotR, i < p.lit ? kFill : kRest);
  NSBezierPath* cross = [NSBezierPath bezierPath];
  const double x = kW - kClose / 2., y = kClose / 2.;
  [cross moveToPoint:NSMakePoint(x - 6, y - 6)];
  [cross lineToPoint:NSMakePoint(x + 6, y + 6)];
  [cross moveToPoint:NSMakePoint(x - 6, y + 6)];
  [cross lineToPoint:NSMakePoint(x + 6, y - 6)];
  cross.lineWidth = 1.6;
  [Colour(kSoft) setStroke];
  [cross stroke];
}

@interface FLBreathPanel : NSPanel
@end
@implementation FLBreathPanel
- (BOOL)canBecomeKeyWindow {
  return NO;
}
- (BOOL)canBecomeMainWindow {
  return NO;
}
@end

@interface FLBreathPage : NSView
@property(nonatomic) MacBreath* of;  // null when that is gone
@end
@implementation FLBreathPage {
  BOOL onCross_;
}
- (BOOL)isFlipped {
  return YES;
}
- (BOOL)acceptsFirstMouse:(NSEvent*)e {
  return YES;  // we are never the program in front
}
- (void)drawRect:(NSRect)dirty {
  if (!self.of) return;
  NSAffineTransform* t = [NSAffineTransform transform];
  [t scaleBy:self.bounds.size.width / breath::kW];
  [t concat];
  DrawBreath(self.of->Ms(), self.of->Still());
}
- (BOOL)cross:(NSEvent*)e {
  const NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
  const double k = self.bounds.size.width / breath::kW;
  return breath::OnCross(p.x / k, p.y / k);
}
- (void)mouseDown:(NSEvent*)e {
  onCross_ = [self cross:e];
  if (!onCross_) [self.window performWindowDragWithEvent:e];
}
- (void)mouseUp:(NSEvent*)e {
  if (onCross_ && [self cross:e] && self.of) self.of->ByHand();
}
@end

void MacBreath::Open() {
  if (panel_) return;
  NSScreen* screen = NSScreen.mainScreen;
  for (NSScreen* s in NSScreen.screens)
    if (NSMouseInRect(NSEvent.mouseLocation, s.frame, NO)) screen = s;
  if (!screen) return;
  const NSRect a = screen.visibleFrame;
  const double h = std::min<double>(breath::kH, a.size.height), w = std::round(h * breath::kW / breath::kH);
  const NSRect r = NSMakeRect(std::round(NSMidX(a) - w / 2), std::round(NSMidY(a) - h / 2), w, h);
  panel_ = [[FLBreathPanel alloc] initWithContentRect:r
                                            styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                                              backing:NSBackingStoreBuffered
                                                defer:YES];
  panel_.releasedWhenClosed = NO;
  panel_.opaque = NO;
  panel_.backgroundColor = NSColor.clearColor;
  panel_.hasShadow = YES;
  panel_.hidesOnDeactivate = NO;
  panel_.level = NSFloatingWindowLevel;
  panel_.restorable = NO;
  panel_.excludedFromWindowsMenu = YES;
  panel_.collectionBehavior = NSWindowCollectionBehaviorMoveToActiveSpace | NSWindowCollectionBehaviorFullScreenAuxiliary;
  panel_.title = [NSString stringWithUTF8String:Narrow(breath::Title()).c_str()] ?: @"";
  FLBreathPage* page = [[FLBreathPage alloc] initWithFrame:NSMakeRect(0, 0, w, h)];
  page.of = this;
  panel_.contentView = page;
  still_ = NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
  ticks_ = 0;
  run_.Begin();
  // The page is null once we are gone, so a late tick does nothing.
  timer_ = [NSTimer timerWithTimeInterval:1 / 30. repeats:YES block:^(NSTimer*) {
    if (page.of) page.of->Tick();
  }];
  [NSRunLoop.mainRunLoop addTimer:timer_ forMode:NSRunLoopCommonModes];
  [panel_ orderFrontRegardless];  // does not activate the app
}

void MacBreath::Tick() {
  if (++ticks_ % 15 == 0 && mayShow && !mayShow()) return Close();
  if (!run_.Tick(time ? time() : -1, NowMs())) return Close();
  panel_.contentView.needsDisplay = YES;
}

void MacBreath::ByHand() {
  if (!run_.Over() && stop) stop();
  Close();
}

void MacBreath::Close() {
  [timer_ invalidate];
  timer_ = nil;
  if (!panel_) return;
  static_cast<FLBreathPage*>(panel_.contentView).of = nullptr;
  [panel_ orderOut:nil];
  [panel_ close];
  panel_ = nil;
}
