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
  AreaCorners area;
  NSRect keep = NSZeroRect;  // see KeepIn
  bool drawn = false;  // the dimming shows such an area, also while it fades out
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

  // The same once more, small, on the slide in the presenter view: the layers are as large as the show, what they are in shrinks them.
  struct Copy {
    CALayer* root = [CALayer layer];
    DimLayers dim;
    InkLayers ink;
    LensLayer lens;
    DotLayer dot;
    int on = -1;  // the screen it is on, or -1
    bool shown = false;
  } copy;
  SlideWatch slides;
  std::function<void(std::vector<WindowBox>*, std::vector<DisplayBox>*)> lookAround;
  double lookedAt = -1e9;
  bool looksLater = false;

  int frames = 0;  // for the log, one line per use
  double firstFrame = 0, lastFrame = 0, worstGap = 0;

  Impl() {
    // Above the dimming and the ink of whichever screen they are on, in this order.
    lens.Root().zPosition = 1;
    dot.Root().zPosition = 2;
    toast.Root().zPosition = 3;
    copy.root.anchorPoint = CGPointZero;
    copy.root.masksToBounds = YES;
    copy.root.zPosition = 2.5;
    for (CALayer* l : {copy.dim.Root(), copy.ink.Root(), copy.lens.Root(), copy.dot.Root()}) [copy.root addSublayer:l];
    copy.dim.Shrunk(), copy.lens.Shrunk(), copy.dot.Shrunk();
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
    [copy.root removeFromSuperlayer];
    copy.on = -1, copy.shown = false;
    slides.Reset();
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
    NSPoint m = NSEvent.mouseLocation;
    if (keep.size.width > 0) m = NSMakePoint(Clamp(m.x, NSMinX(keep), NSMaxX(keep) - 1), Clamp(m.y, NSMinY(keep) + 1, NSMaxY(keep)));
    const int below = ScreenAt(boxes, m.x, m.y);
    const std::vector<Hand::Point> way =
        hand.Frame(now, effect, look.steady, below >= 0 ? boxes[size_t(below)].h : 1080, std::move(before), {m.x, m.y});
    int at = ScreenAt(boxes, hand.At().x, hand.At().y);
    const bool draws = effect == Effect::Squarelight && area.On();
    if (draws) {  // its screen is the one where it began
      area.Frame({hand.At().x, hand.At().y});
      at = ScreenAt(boxes, area.From().x, area.From().y);
    }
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
    if (want.dim) rect = effect == Effect::Squarelight, drawn = draws;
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
    LookAround(effect != Effect::None ? at : -1, now);
    PlaceCopy();
    lens.SetOpacity(Smooth01(fades.Lens()));
    dot.SetOpacity(Smooth01(fades.Dot()));
    toast.SetOpacity(Smooth01(fades.Toast()));
    for (size_t i = 0; i < screens.size(); ++i) {
      Screen& s = *screens[i];
      const float dim = fades.Dim(i);
      if (int(i) == at && dim > 0.f) {  // a screen that the pointer has left fades out as it was
        Shape(s.dim, boxes[i], p);
      }
      s.dim.SetOpacity(Smooth01(dim));
      s.ink.Show();
      s.ink.SetOpacity(Smooth01(fades.Ink()));

      const bool show = fades.Shown(i) || (int(i) == copy.on && copy.shown);
      if (show && !s.shown) [s.win orderFrontRegardless];  // does not activate the app
      if (!show && s.shown) [s.win orderOut:nil];
      s.shown = show;
    }
    if (copy.on >= 0 && copy.shown) DrawCopy(at, p);
    if (!fades.HasInk()) ClearTiles();
    if (effect != Effect::Magnifier && fades.Lens() <= 0.f) ForgetPicture();
    if (!any) {
      if (frames > 1)
        Log("overlay: %d frames in %.0f ms (avg %.1f ms/frame, worst gap %.1f ms)", frames, now - firstFrame,
            (now - firstFrame) / (frames - 1), worstGap);
      StopTicking();
      if (fades.HasInk() && copy.on >= 0) LookLater();
    }
  }

  // ---- the copy in the presenter view
  // at: the screen with an effect, or -1: then the ink stays where it was.
  void LookAround(int at, double now) {
    if (!lookAround || boxes.size() < 2) return;
    if (at < 0) at = slides.Show();
    if (at < 0 || (now - lookedAt < 250 && at == slides.Show())) return;
    lookedAt = now;
    std::vector<WindowBox> windows;
    std::vector<DisplayBox> displays;
    lookAround(&windows, &displays);
    if (displays.size() != boxes.size()) return;  // they are just changing
    slides.Update(windows, displays, at);
    if (!slides.Wants(now) || !MayRecord()) return;
    // Pictures of both screens, without anything of ours. Then the search, beside everything else.
    const int number = slides.Began(), view = slides.Screen();
    const DisplayBox& d = displays[size_t(view)];
    const SlideRect& w = slides.Window();
    const double x0 = std::max(w.x, d.x), y0 = std::max(w.y, d.y), x1 = std::min(w.x + w.w, d.x + d.w), y1 = std::min(w.y + w.h, d.y + d.h);
    const SlideRect seen{(x0 - d.x) / d.w, (y0 - d.y) / d.h, (x1 - x0) / d.w, (y1 - y0) / d.h};
    // What is found is told in fractions of the whole window, which may hang over the edge.
    const SlideRect in{(x0 - w.x) / w.w, (y0 - w.y) / w.h, (x1 - x0) / w.w, (y1 - y0) / w.h};
    SlideFound before = slides.Found();
    before.slide = {(before.slide.x - in.x) / in.w, (before.slide.y - in.y) / in.h, before.slide.w / in.w, before.slide.h / in.h};
    const int wide = int(std::lround(x1 - x0));
    const std::weak_ptr<int> still = alive;
    screenpicture::Order show = OrderFor(at), presenter = OrderFor(view);
    show.ink.clear(), presenter.ink.clear();
    const double start = NowMs();
    void (^failed)(void) = ^{
      if (!still.expired()) slides.Failed(number, NowMs());
    };
    screenpicture::Take(show, ^(id a) {
      if (still.expired()) return;
      if (!a) return failed();
      screenpicture::Take(presenter, ^(id b) {
        if (still.expired()) return;
        if (!b) return failed();
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
          SlideFound f = LookForSlide(screenpicture::Brightness(b, seen, wide), screenpicture::Brightness(a, {0, 0, 1, 1}, 1920), before);
          f.slide = {in.x + f.slide.x * in.w, in.y + f.slide.y * in.h, f.slide.w * in.w, f.slide.h * in.h};
          dispatch_async(dispatch_get_main_queue(), ^{
            if (still.expired()) return;
            const bool first = f.ok && !slides.Found().ok;
            slides.Came(number, f, NowMs());
            if (first) Log("presenter view: the slide was found after %.0f ms", NowMs() - start);
            if (first && fades.HasInk()) Wake();
          });
        });
      });
    });
  }

  // While ink stays there are no frames. But the presenter view may move, or something may be laid on it.
  void LookLater() {
    if (std::exchange(looksLater, true)) return;
    const std::weak_ptr<int> still = alive;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{
      if (still.expired()) return;
      looksLater = false;
      if (!ticking && fades.HasInk()) Wake();
    });
  }

  void PlaceCopy() {
    SlideRect slide, show;
    const int from = slides.Show(), on = slides.Screen();
    if (!slides.Where(&slide, &show) || size_t(from) >= boxes.size() || size_t(on) >= boxes.size() || !fades.Shown(size_t(from))) {
      if (copy.shown) copy.root.hidden = YES;
      copy.shown = false;
      if (copy.on >= 0 && !slides.Where(&slide, &show) && !fades.HasInk()) copy.on = -1;
      return;
    }
    // The list of windows counts from the top of the main screen downwards, the layers from the bottom.
    const double top = boxes[0].h;
    const ScreenBox &f = boxes[size_t(from)], &v = boxes[size_t(on)];
    const double k = slide.w / show.w;
    copy.root.bounds = CGRectMake(show.x - f.x, top - (show.y + show.h) - f.y, show.w, show.h);
    copy.root.affineTransform = CGAffineTransformMakeScale(k, slide.h / show.h);
    copy.root.position = CGPointMake(slide.x - v.x, top - (slide.y + slide.h) - v.y);
    CALayer* to = screens[size_t(on)]->win.contentView.layer;
    if (copy.root.superlayer != to) [to addSublayer:copy.root];
    copy.on = on;
    copy.root.hidden = NO;
    copy.shown = true;
  }

  void DrawCopy(int at, Hand::Point p) {
    const int from = slides.Show();
    const ScreenBox& b = boxes[size_t(from)];
    copy.dim.Set(b, look);
    if (at == from) {
      if (fades.Dim(size_t(from)) > 0.f) Shape(copy.dim, b, p);
      if (fades.LensOn() == from && effect == Effect::Magnifier) copy.lens.Set(b, look), copy.lens.SetPicture(picture), copy.lens.MoveTo(p.x, p.y);
      if (fades.DotOn() == from && (effect == Effect::Laser || effect == Effect::Draw)) copy.dot.Set(pen, b, look), copy.dot.MoveTo(p.x, p.y);
    }
    copy.dim.SetOpacity(Smooth01(fades.Dim(size_t(from))));
    copy.lens.SetOpacity(fades.LensOn() == from ? Smooth01(fades.Lens()) : 0.f);
    copy.dot.SetOpacity(fades.DotOn() == from ? Smooth01(fades.Dot()) : 0.f);
    copy.ink.Same(screens[size_t(from)]->ink);
    copy.ink.SetOpacity(Smooth01(fades.Ink()));
  }

  void Shape(DimLayers& d, const ScreenBox& b, Hand::Point p) {
    if (drawn) return d.SetArea(area.From().x - b.x, area.From().y - b.y, area.To().x - b.x, area.To().y - b.y);
    d.SetShape(rect);
    d.MoveTo(p.x, p.y);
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
    copy.ink.Clear();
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
    copy.lens.SetPicture(nil);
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
  if (lookAround)
    i->lookAround = [this](std::vector<WindowBox>* w, std::vector<DisplayBox>* d) { lookAround(w, d); };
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
    if (impl_->fades.Dim(i) <= 0.f) continue;
    if (impl_->drawn) impl_->Shape(sc.dim, sc.box, {});
    else sc.dim.SetShape(impl_->rect);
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

void MacOverlay::KeepIn(double x, double y, double w, double h) {
  if (!impl_ || impl_->boxes.empty()) return;
  impl_->keep = w > 0 ? NSMakeRect(x, impl_->boxes[0].h - y - h, w, h) : NSZeroRect;  // counted from the bottom of the main screen
}

void MacOverlay::SetArea(Area a) {
  if (!impl_) return;
  impl_->area.Set(a);
  if (impl_->effect == Effect::Squarelight) impl_->Wake();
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

bool MacOverlay::InShow(double* x, double* y) const {
  SlideRect slide, show;
  if (!impl_ || !impl_->slides.Where(&slide, &show) || !slide.Has(*x, *y)) return false;
  *x = show.x + (*x - slide.x) / slide.w * show.w;
  *y = show.y + (*y - slide.y) / slide.h * show.h;
  return true;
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
