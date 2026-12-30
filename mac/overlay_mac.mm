// SPDX-License-Identifier: MIT
#import "overlay_mac.h"

#include <memory>
#include <utility>

#include "../src/fades.h"
#include "../src/hand.h"
#import "overlay_layers.h"
#import "screen_picture.h"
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

bool Dims(Effect e) { return e == Effect::Spotlight || e == Effect::Squarelight; }

// Where the pointer was between two frames, so that fast strokes stay round. A copy of the motion that
// the other programs get, which needs no permission. On only while the pen is down.
class PointerTrail {
 public:
  ~PointerTrail() { Stop(); }
  void Start() {
    Stop();
    upTo_ = NSProcessInfo.processInfo.systemUptime;
    monitor_ = [NSEvent addGlobalMonitorForEventsMatchingMask:NSEventMaskMouseMoved | NSEventMaskLeftMouseDragged
                                                      handler:^(NSEvent* e) {
                                                        // Late ones: the frame before was already further.
                                                        if (e.timestamp > upTo_ && points_.size() < 256)
                                                          points_.push_back({e.locationInWindow.x, e.locationInWindow.y});
                                                      }];
  }
  void Stop() {
    if (monitor_) [NSEvent removeMonitor:monitor_];
    monitor_ = nil;
    points_.clear();
  }
  // Since the last call. Ask for the pointer itself after this.
  std::vector<Hand::Point> Take() {
    upTo_ = NSProcessInfo.processInfo.systemUptime;
    return std::exchange(points_, {});
  }

 private:
  id monitor_ = nil;
  std::vector<Hand::Point> points_;
  double upTo_ = 0;
};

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
  InkLayers ink;
  bool shown = false;
};
}  // namespace

struct MacOverlay::Impl {
  std::vector<std::unique_ptr<Screen>> screens;
  std::vector<ScreenBox> boxes;
  OverlayParams look;
  Effect effect = Effect::None;
  bool rect = false, pen = false;  // remembered shapes while fading out
  int ticksOn = -1;   // the screen whose refresh we follow

  Fades fades;
  Hand hand;
  LensLayer lens;  // these are in the window of the screen with the pointer
  DotLayer dot;
  ToastLayer toast;

  PictureWish wish;
  id picture = nil;  // IOSurface
  int followed = -1;      // the screen whose picture is live, or is about to be
  double cameLive = 0;    // when it last did
  bool inking = false;    // the ink is being put into one
  bool mayRecord = false, saidMissing = false;
  std::function<void()> needsScreenRecording;
  std::function<void(bool)> hidePointer;
  bool hide = false, hidden = false;  // the pointer: wanted, and done

  PenStroke stroke;
  bool penDown = false;
  Hand::Point penAt, penInk;  // when it was last down: the pointer, and the end of the line
  PointerTrail trail;
  std::shared_ptr<int> alive = std::make_shared<int>(0);  // for what comes back later

  FLTicker* ticker = nil;
  NSTimer* watch = nil;
  id activity = nil;
  bool ticking = false;
  double lastTick = 0;

  int frames = 0;  // for the log, one line per use
  double firstFrame = 0, lastFrame = 0, worstGap = 0;

  Impl() {
    // Above the dimming and the ink of whichever screen they are on, in this order.
    lens.Root().zPosition = 1;
    dot.Root().zPosition = 2;
    toast.Root().zPosition = 3;
  }
  ~Impl() {
    StopTicking();
    CloseWindows();
    hide = false;
    Pointer(-1);
  }

  void CloseWindows() {
    hand = Hand();
    for (auto& s : screens) {
      [s->win orderOut:nil];
      [s->win close];
    }
    screens.clear();
    boxes.clear();
    ticksOn = -1;
    fades.Reset(0);
    ForgetPicture();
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
      screenpicture::Forget();  // the list of the screens is an old one now
      Log("overlay: %zu screen(s)", boxes.size());
      for (size_t i = 0; i < boxes.size(); ++i) {
        const ScreenBox& b = boxes[i];
        auto s = std::make_unique<Screen>();
        s->box = b;
        s->ns = all[i];
        s->win = NewWindow(all[i]);
        s->dim.Set(b, look);
        s->ink.Set(b);
        [s->win.contentView.layer addSublayer:s->dim.Root()];
        [s->win.contentView.layer addSublayer:s->ink.Root()];
        Log("  screen %.0f,%.0f %.0fx%.0f scale %.0f %ld Hz", b.x, b.y, b.w, b.h, b.scale,
            long(all[i].maximumFramesPerSecond));
        screens.push_back(std::move(s));
      }
      fades.Reset(screens.size());
    }
    ticksOn = -1;  // the next frame takes the refresh of the new screen
  }

  void Wake() {
    if (ticking || screens.empty()) return;
    ticking = true;
    fades.Start();
    lastTick = NowMs();
    frames = 0;
    worstGap = 0;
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
    ticksOn = -1;
  }

  void Tick() {
    lastTick = NowMs();
    Frame(false);
  }

  void Frame(bool stalled) {
    if (!ticking) return;
    const double now = NowMs();
    if (frames == 0) firstFrame = now;
    else worstGap = std::max(worstGap, now - lastFrame);
    lastFrame = now;
    ++frames;

    std::vector<Hand::Point> before = trail.Take();
    const NSPoint m = NSEvent.mouseLocation;
    const int below = ScreenAt(boxes, m.x, m.y);
    const std::vector<Hand::Point> way =
        hand.Frame(now, effect, look.steady, below >= 0 ? boxes[size_t(below)].h : 1080, std::move(before), {m.x, m.y});
    const int at = ScreenAt(boxes, hand.At().x, hand.At().y);
    Hand::Point p;  // from the lower left of that screen, in points
    if (at >= 0) {
      const ScreenBox& b = boxes[size_t(at)];
      p = hand.Pixel(at, [&b](Hand::Point q) { return Hand::Point{(q.x - b.x) * b.scale, (q.y - b.y) * b.scale}; });
      p = {p.x / b.scale, p.y / b.scale};
    }

    const NoAnimation na;
    Draw(way, {m.x, m.y}, at);
    if (effect == Effect::Magnifier && mayRecord && at >= 0 && wish.Want(at, now)) TakePicture(at);
    if (effect == Effect::Magnifier && mayRecord && look.live && at >= 0 && at != followed && wish.Has(at)) Follow(at);
    if (followed >= 0 && !look.live) Unfollow();
    Fades::Want want;
    want.dim = Dims(effect);
    want.lens = effect == Effect::Magnifier && wish.Has(at);
    want.dot = effect == Effect::Laser || effect == Effect::Draw;
    if (want.dim) rect = effect == Effect::Squarelight;
    if (want.dot) pen = effect == Effect::Draw;

    Pointer(at);

    // The magnifier goes on looking also while nothing moves: the pointer may go to a screen that has a picture.
    bool any = fades.Frame(now, want, at, stalled);  // decides, the rest only does it
    any |= effect == Effect::Magnifier && mayRecord;
    if (any && at >= 0 && at != ticksOn) {
      ticksOn = at;
      [ticker start:screens[size_t(at)]->ns];
    }
    if (want.lens) {
      Move(lens, at);
      lens.Set(boxes[size_t(at)], look);
      lens.SetPicture(picture);
      lens.MoveTo(p.x, p.y);
    }
    if (want.dot) {
      Move(dot, at);
      dot.Set(pen, boxes[size_t(at)], look);
      dot.MoveTo(p.x, p.y);
    }
    lens.SetOpacity(Smooth01(fades.Lens()));
    dot.SetOpacity(Smooth01(fades.Dot()));
    toast.SetOpacity(Smooth01(fades.Toast()));
    for (size_t i = 0; i < screens.size(); ++i) {
      Screen& s = *screens[i];
      const float dim = fades.Dim(i);
      if (int(i) == at && dim > 0.f) {  // a screen that the pointer has left fades out as it was
        s.dim.SetShape(rect);
        s.dim.MoveTo(p.x, p.y);
      }
      s.dim.SetOpacity(Smooth01(dim));
      s.ink.Show();
      s.ink.SetOpacity(Smooth01(fades.Ink()));

      const bool show = fades.Shown(i);
      if (show && !s.shown) [s.win orderFrontRegardless];  // does not activate the app
      if (!show && s.shown) [s.win orderOut:nil];
      s.shown = show;
    }
    if (!fades.HasInk()) ClearTiles();
    if (effect != Effect::Magnifier && fades.Lens() <= 0.f) ForgetPicture();
    if (!any) {
      if (frames > 1)
        Log("overlay: %d frames in %.0f ms (avg %.1f ms/frame, worst gap %.1f ms)", frames, now - firstFrame,
            (now - firstFrame) / (frames - 1), worstGap);
      StopTicking();
    }
  }

  int Here() const {
    const NSPoint p = NSEvent.mouseLocation;
    return ScreenAt(boxes, p.x, p.y);
  }

  void Pointer(int at) {
    const bool now = hide && effect != Effect::None && (effect != Effect::Magnifier || wish.Has(at));
    if (now != hidden && hidePointer) hidePointer(now);
    hidden = now;
  }

  template <class L>
  void Move(L& l, int screen) {
    CALayer* to = screens[size_t(screen)]->win.contentView.layer;
    if (l.Root().superlayer != to) [to addSublayer:l.Root()];  // leaves the other screen
  }

  // ---- ink
  void Draw(const std::vector<Hand::Point>& way, Hand::Point p, int at) {
    const bool down = effect == Effect::Draw && at >= 0;
    const auto line = [this](PenStroke::Point a, PenStroke::Point b) { InkLine(a, b); };
    const double scale = at >= 0 ? boxes[size_t(at)].scale : 1;
    if (down && fades.Clearing()) fades.DropInk(), ClearTiles();  // no time to fade
    if (down && !penDown) trail.Start();
    if (down)
      for (const Hand::Point& q : way) stroke.Add({q.x, q.y}, scale, line);
    if (!down && penDown) {
      // Esc ends the pen and clears the drawing at once: the end of the stroke would bring it back.
      // Else the line, which trails a little behind the hand, ends where that really was.
      if (fades.Clearing()) stroke = PenStroke();
      else if (std::hypot(penAt.x - penInk.x, penAt.y - penInk.y) * scale > 4) stroke.Add({penAt.x, penAt.y}, scale, line);
      stroke.End(line);
      trail.Stop();
    }
    if (down) penAt = p, penInk = way.back();
    penDown = down;
  }

  void InkLine(PenStroke::Point a, PenStroke::Point b) {
    const double pad = look.penWidth * 0.5 + 2;
    for (size_t i = 0; i < screens.size(); ++i) {
      const ScreenBox& s = boxes[i];
      if (std::max(a.x, b.x) + pad < s.x || std::min(a.x, b.x) - pad > s.x + s.w ||
          std::max(a.y, b.y) + pad < s.y || std::min(a.y, b.y) - pad > s.y + s.h)
        continue;
      screens[i]->ink.Line(a.x - s.x, a.y - s.y, b.x - s.x, b.y - s.y, look.penWidth, look.penColor);
      if (!screens[i]->ink.Empty()) fades.Inked(i);
    }
  }

  void ClearTiles() {
    for (auto& s : screens) s->ink.Clear();
  }

  // ---- the picture for the magnifier
  screenpicture::Order OrderFor(int at) {
    Screen& s = *screens[size_t(at)];
    screenpicture::Order o;
    o.screen = s.ns;
    o.ink = s.ink.Pieces();
    o.effects = s.shown ? uint32_t(s.win.windowNumber) : 0;
    for (NSWindow* w in NSApp.windows)  // the settings: whoever tries the magnifier there wants to see them
      if (w.visible && w.canBecomeMainWindow) o.own.push_back(uint32_t(w.windowNumber));
    return o;
  }

  void TakePicture(int at) {
    const screenpicture::Order o = OrderFor(at);
    const double asked = NowMs();
    const int number = wish.Number();
    const std::weak_ptr<int> still = alive;
    screenpicture::Take(o, ^(id surface) {
      if (still.expired() || !wish.Came(number, surface != nil)) return;  // too late, the effect is over
      if (surface && !(followed == at && cameLive > asked)) picture = surface;  // else there is a newer one already
      Wake();
    });
  }

  // The first picture is always a still: the live ones take longer to begin, and go on from there.
  void Follow(int at) {
    followed = at;
    cameLive = 0;
    const std::weak_ptr<int> still = alive;
    screenpicture::Follow(OrderFor(at), ^(id surface) {
      if (still.expired() || followed != at || !wish.Has(at)) return;
      const std::vector<InkPiece> ink = screens[size_t(at)]->ink.Pieces();
      if (ink.empty()) {
        cameLive = NowMs();
        picture = surface;
        return;
      }
      if (inking) return;  // the next one then
      inking = true;
      const double came = NowMs();
      dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ^{
        id with = screenpicture::Compose(surface, ink);
        dispatch_async(dispatch_get_main_queue(), ^{
          if (still.expired()) return;
          inking = false;
          if (!with || followed != at || !wish.Has(at)) return;
          cameLive = came;
          picture = with;
        });
      });
    });
  }

  void Unfollow() {
    if (followed < 0) return;
    followed = -1;
    screenpicture::Unfollow();
  }

  void ForgetPicture() {
    Unfollow();
    if (wish.Idle() && !picture) return;
    wish.Forget();
    picture = nil;
    lens.SetPicture(nil);
  }

  void SayMissing() {
    if (!saidMissing) Log("magnifier: needs the permission Screen Recording");
    const std::weak_ptr<int> still = alive;
    dispatch_async(dispatch_get_main_queue(), ^{
      if (still.expired()) return;
      if (std::exchange(saidMissing, true) || !needsScreenRecording) return;
      needsScreenRecording();
    });
  }
};

bool MacOverlay::Start() {
  if (impl_) return true;
  if (!NSApp) return false;
  impl_ = new Impl();
  Impl* i = impl_;
  i->needsScreenRecording = [this] {
    if (needsScreenRecording) needsScreenRecording();
  };
  i->hidePointer = [this](bool hide) {
    if (hidePointer) hidePointer(hide);
  };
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
  for (size_t i = 0; i < impl_->screens.size(); ++i) {
    Screen& sc = *impl_->screens[i];
    sc.dim.Set(sc.box, p);
    if (impl_->fades.Dim(i) > 0.f) sc.dim.SetShape(impl_->rect);
  }
}

bool MacOverlay::MayRecord() { return screenpicture::MayRecord(); }
bool MacOverlay::LensPrepared() { return screenpicture::Prepared(); }
void MacOverlay::PrepareLens() { screenpicture::Prepare(); }

void MacOverlay::HideCursor(bool hide) {
  if (!impl_) return;
  impl_->hide = hide;
  impl_->Pointer(impl_->Here());
}

void MacOverlay::SetEffect(Effect e) {
  if (!impl_ || e == impl_->effect) return;
  // The line ends where the pen is let go, not where the last picture was drawn.
  if (impl_->penDown && impl_->effect == Effect::Draw) {
    const NSPoint m = NSEvent.mouseLocation;
    impl_->penAt = {m.x, m.y};
  }
  impl_->effect = e;
  if (e == Effect::Magnifier && !(impl_->mayRecord = MayRecord())) impl_->SayMissing();
  impl_->Wake();
}

void MacOverlay::ClearInk() {
  if (!HasInk()) return;
  impl_->fades.ClearInk();
  impl_->Wake();
}

bool MacOverlay::HasInk() const { return impl_ && impl_->fades.HasInk(); }

void MacOverlay::RefreshLens() {
  if (!impl_ || impl_->effect != Effect::Magnifier) return;
  impl_->wish.Refresh();
  impl_->Wake();
}

void MacOverlay::Toast(const std::wstring& text) {
  if (!impl_ || impl_->screens.empty()) return;
  NSString* t = [NSString stringWithUTF8String:Narrow(text).c_str()];
  if (!t.length) return impl_->fades.EndToast();
  Impl& i = *impl_;
  const int on = i.Here();
  Screen& s = *i.screens[size_t(on)];
  const NoAnimation na;
  i.toast.Set(t, s.box);
  i.Move(i.toast, on);
  i.fades.ShowToast(on, NowMs() + kToastMs);
  i.Wake();
}

void MacOverlay::DisplayChanged() {
  if (!impl_) return;
  impl_->ReadScreens();
  if (impl_->effect != Effect::None) impl_->Wake();
}
