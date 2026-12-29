// SPDX-License-Identifier: MIT
#import "overlay_mac.h"

#include <memory>

#import "overlay_layers.h"
#import "ticker.h"

// Can never become the window that gets the keys, whatever is clicked or ordered.
@interface FLOverlayPanel : NSPanel
@end
@implementation FLOverlayPanel
- (BOOL)canBecomeKeyWindow {
  return NO;
}
- (BOOL)canBecomeMainWindow {
  return NO;
}
- (NSRect)constrainFrameRect:(NSRect)r toScreen:(NSScreen*)s {
  return r;  // the menu bar and the camera notch are covered too
}
@end

namespace {
constexpr double kToastMs = 1100;  // as on Windows

bool Built(Effect e) { return e == Effect::Spotlight || e == Effect::Squarelight; }

// Where the window has to be to show above everything:
// - PowerPoint and Keynote play in a full-screen space of their own, or (Keynote, and PowerPoint
//   without separate spaces per screen) in a window far above the normal ones. The highest level a
//   show can sensibly use is the one that covers a captured screen (CGShieldingWindowLevel), so
//   this is one above it. The pointer is higher still and stays visible unless the app hides it.
// - CanJoinAllSpaces and FullScreenAuxiliary let it appear in a full-screen space of another app;
//   macOS 13 has CanJoinAllApplications for system overlays like this one. A panel that does not
//   activate its app is the kind of window that is allowed there while another app is in front.
// - Stationary keeps it out of Mission Control, IgnoresCycle out of Cmd+`.
// Being that high is harmless: every click goes through, and the window is only ordered in while
// something is shown.
// It may be captured (sharingType): the audience of a video call has to see the circle when the
// screen is shared. If only the window of the show is shared, no overlay can be seen.
FLOverlayPanel* NewWindow(NSScreen* screen) {
  FLOverlayPanel* w =
      [[FLOverlayPanel alloc] initWithContentRect:screen.frame
                                        styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                                          backing:NSBackingStoreBuffered
                                            defer:YES];
  w.releasedWhenClosed = NO;
  w.opaque = NO;
  w.backgroundColor = NSColor.clearColor;
  w.hasShadow = NO;
  w.ignoresMouseEvents = YES;
  w.hidesOnDeactivate = NO;  // panels do that by default, and we are never active
  w.canHide = NO;
  w.excludedFromWindowsMenu = YES;
  w.restorable = NO;
  w.animationBehavior = NSWindowAnimationBehaviorNone;
  w.sharingType = NSWindowSharingReadOnly;
  w.accessibilityElement = NO;  // nothing in it for VoiceOver
  w.level = CGShieldingWindowLevel() + 1;
  NSWindowCollectionBehavior b = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorStationary |
                                 NSWindowCollectionBehaviorIgnoresCycle |
                                 NSWindowCollectionBehaviorFullScreenAuxiliary;
  if (@available(macOS 13.0, *)) b |= NSWindowCollectionBehaviorCanJoinAllApplications;
  w.collectionBehavior = b;

  // The view shows our layer and never draws by itself, so there is no full-screen bitmap.
  CALayer* root = [CALayer layer];
  root.masksToBounds = YES;
  root.contentsScale = screen.backingScaleFactor;
  NSView* v = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, screen.frame.size.width, screen.frame.size.height)];
  v.layer = root;  // before wantsLayer: that makes it ours
  v.wantsLayer = YES;
  w.contentView = v;
  [w setFrame:screen.frame display:NO];
  return w;
}

struct Screen {
  ScreenBox box;
  NSScreen* ns = nil;
  FLOverlayPanel* win = nil;
  DimLayers dim;
  float alpha = 0.f, target = 0.f;
  bool shown = false;
};
}  // namespace

struct MacOverlay::Impl {
  std::vector<std::unique_ptr<Screen>> screens;
  std::vector<ScreenBox> boxes;
  OverlayParams look;
  Effect effect = Effect::None;
  bool rect = false;  // remembered shape while fading out
  int cur = -1;       // the screen with the pointer

  ToastLayer toast;
  int toastOn = -1;
  float toastAlpha = 0.f;
  double toastUntil = 0;

  FLTicker* ticker = nil;
  NSTimer* watch = nil;
  id activity = nil;
  bool ticking = false;
  double lastFrame = 0, lastTick = 0;

  int frames = 0;  // for the log, one line per use
  double firstFrame = 0, worstGap = 0;

  ~Impl() {
    StopTicking();
    CloseWindows();
  }

  void CloseWindows() {
    for (auto& s : screens) {
      [s->win orderOut:nil];
      [s->win close];
    }
    screens.clear();
    boxes.clear();
    cur = toastOn = -1;
    toastAlpha = 0.f;
    toastUntil = 0;
  }

  // The windows are made here and not when they are needed, so that the first press shows at once.
  void ReadScreens() {
    NSArray<NSScreen*>* all = NSScreen.screens;
    std::vector<ScreenBox> now;
    for (NSScreen* s in all) {
      const NSRect f = s.frame;
      now.push_back({f.origin.x, f.origin.y, f.size.width, f.size.height, s.backingScaleFactor});
    }
    if (now == boxes) {  // the message also comes when only the Dock has moved
      for (size_t i = 0; i < screens.size(); ++i) screens[i]->ns = all[i];
    } else {
      const NoAnimation na;
      CloseWindows();
      boxes = now;
      Log("overlay: %zu screen(s)", boxes.size());
      for (size_t i = 0; i < boxes.size(); ++i) {
        const ScreenBox& b = boxes[i];
        auto s = std::make_unique<Screen>();
        s->box = b;
        s->ns = all[i];
        s->win = NewWindow(all[i]);
        s->dim.Set(b, look);
        [s->win.contentView.layer addSublayer:s->dim.Root()];
        Log("  screen %.0f,%.0f %.0fx%.0f scale %.0f %ld Hz", b.x, b.y, b.w, b.h, b.scale,
            long(all[i].maximumFramesPerSecond));
        screens.push_back(std::move(s));
      }
    }
    if (ticking) cur = -1;  // the next frame takes the refresh of the new screen
  }

  void Wake() {
    if (ticking || screens.empty()) return;
    ticking = true;
    lastFrame = 0;
    lastTick = NowMs();
    frames = 0;
    worstGap = 0;
    cur = -1;
    // Else macOS may slow down an app that is never in front.
    activity = [NSProcessInfo.processInfo
        beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep | NSActivityLatencyCritical
                          reason:@"Freelight effect"];
    // A screen that sleeps or goes away stops ticking. What is shown must still go away then.
    watch = [NSTimer timerWithTimeInterval:0.1
                                   repeats:YES
                                     block:^(NSTimer*) {
                                       if (NowMs() - lastTick > 250) Frame(true);
                                     }];
    [NSRunLoop.mainRunLoop addTimer:watch forMode:NSRunLoopCommonModes];
    Frame(false);  // not one refresh later
  }

  void StopTicking() {
    [ticker stop];
    [watch invalidate];
    watch = nil;
    if (activity) [NSProcessInfo.processInfo endActivity:activity];
    activity = nil;
    ticking = false;
  }

  void Tick() {
    lastTick = NowMs();
    Frame(false);
  }

  // stalled: the screen does not tick, so go straight to the end of every fade.
  void Frame(bool stalled) {
    if (!ticking) return;
    const double now = NowMs();
    float dt = float(now - lastFrame);
    if (frames == 0) firstFrame = now;
    else worstGap = std::max(worstGap, now - lastFrame);
    if (lastFrame == 0 || dt > 50.f) dt = 16.f;
    if (stalled) dt = 1000.f;
    lastFrame = now;
    ++frames;

    const NSPoint p = NSEvent.mouseLocation;
    const int at = ScreenAt(boxes, p.x, p.y);
    if (at != cur && at >= 0) {
      cur = at;
      [ticker start:screens[size_t(at)]->ns];
    }

    const bool want = Built(effect);
    if (want) rect = effect == Effect::Squarelight;
    if (toastOn < 0) toastAlpha = 0.f;
    else toastAlpha = FadeStep(toastAlpha, toastUntil > now ? 1.f : 0.f, dt);

    bool any = false;
    const NoAnimation na;
    for (size_t i = 0; i < screens.size(); ++i) {
      Screen& s = *screens[i];
      // Only the screen with the pointer is dimmed. The one it has left fades out as it was.
      const bool here = int(i) == cur;
      s.target = want && here ? 1.f : 0.f;
      if (here && (s.target > 0.f || s.alpha > 0.f)) {
        s.dim.SetShape(rect);
        s.dim.MoveTo(p.x - s.box.x, p.y - s.box.y);
      }
      s.alpha = FadeStep(s.alpha, s.target, dt);
      s.dim.SetOpacity(Smooth01(s.alpha));
      const bool toastHere = toastOn == int(i);
      if (toastHere) toast.SetOpacity(Smooth01(toastAlpha));

      const bool show = s.alpha > 0.f || (toastHere && (toastAlpha > 0.f || toastUntil > now));
      if (show && !s.shown) [s.win orderFrontRegardless];  // does not activate the app
      if (!show && s.shown) [s.win orderOut:nil];
      s.shown = show;
      any |= show;
    }
    if (!any) {
      if (frames > 1)
        Log("overlay: %d frames in %.0f ms (avg %.1f ms/frame, worst gap %.1f ms)", frames, now - firstFrame,
            (now - firstFrame) / (frames - 1), worstGap);
      StopTicking();
    }
  }
};

bool MacOverlay::Start() {
  if (impl_) return true;
  if (!NSApp) return false;
  impl_ = new Impl();
  Impl* i = impl_;
  i->ticker = [[FLTicker alloc] initWithBlock:^{
    i->Tick();  // stopped before i goes away
  }];
  i->ReadScreens();
  return true;
}

void MacOverlay::Stop() {
  delete impl_;
  impl_ = nullptr;
}

void MacOverlay::SetLook(const Settings& s) {
  if (!impl_) return;
  const OverlayParams p = OverlayParams::From(s);
  if (p == impl_->look) return;
  impl_->look = p;
  const NoAnimation na;
  for (auto& sc : impl_->screens) {
    sc->dim.Set(sc->box, p);
    if (sc->alpha > 0.f) sc->dim.SetShape(impl_->rect);
  }
}

void MacOverlay::SetEffect(Effect e) {
  if (!impl_ || e == impl_->effect) return;
  impl_->effect = e;
  if (e != Effect::None && !Built(e)) {
    static bool told[int(Effect::Count)] = {};
    if (!told[int(e)]) Log("overlay: %s is not built for macOS yet", EffectKey(e));
    told[int(e)] = true;
  }
  if (Built(e)) impl_->Wake();  // otherwise either nothing is shown, or the frames are coming
}

void MacOverlay::Toast(const std::wstring& text) {
  if (!impl_ || impl_->screens.empty()) return;
  NSString* t = [NSString stringWithUTF8String:Narrow(text).c_str()];
  if (!t.length) return;
  Impl& i = *impl_;
  const NSPoint p = NSEvent.mouseLocation;
  const int on = ScreenAt(i.boxes, p.x, p.y);
  Screen& s = *i.screens[size_t(on)];
  const NoAnimation na;
  i.toast.Set(t, s.box);
  if (on != i.toastOn) {
    [s.win.contentView.layer addSublayer:i.toast.Root()];  // leaves the other screen; above the dimming
    i.toastOn = on;
  }
  i.toastUntil = NowMs() + kToastMs;
  i.Wake();
}

void MacOverlay::DisplayChanged() {
  if (!impl_) return;
  impl_->ReadScreens();
  if (Built(impl_->effect)) impl_->Wake();
}
