// SPDX-License-Identifier: MIT
#include "settings_mac.h"

#import <AppKit/AppKit.h>
#import <objc/runtime.h>

#include "../src/options.h"
#include "../src/talk.h"
#include "settings_chord.h"
#import "settings_views.h"
#include "settings_window.h"

// The app stays without a Dock icon while the window is open (activation policy "accessory"). Such an
// app can be in front and have the keyboard like any other; the window may then also open above
// a program that fills the screen, and neither the Dock nor the menu bar changes. What is missing is the
// entry in Cmd+Tab: a window that got lost behind others comes back with "Settings…" in our menu.

namespace {

constexpr CGFloat kWidth = 740, kMargin = 20, kFooter = 34;
constexpr CGFloat kLeftCol = 186, kGap = 14;  // text is a little wider on a screen that is not Retina
constexpr CGFloat kPad = 14, kRow = 42;
constexpr CGFloat kPopUp = 230, kSlider = 270, kValue = 72;

NSFont* Body() { return [NSFont systemFontOfSize:13]; }
NSFont* Small() { return [NSFont systemFontOfSize:11]; }
NSFont* Head() { return [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold]; }

NSImage* Symbol(NSString* name, CGFloat size) {
  NSImage* i = [NSImage imageWithSystemSymbolName:name accessibilityDescription:nil];
  return [i imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:size weight:NSFontWeightRegular]];
}
NSString* PaneSymbol(int p) {
  NSString* const names[PANE_COUNT] = {@"av.remote", @"camera.metering.center.weighted", @"cursorarrow", @"timer", @"gearshape", @"questionmark.circle"};
  return names[p];
}

}  // namespace

// What a control does when it is used.
@interface FLAction : NSObject
@property(nonatomic) std::function<void()> what;
- (void)run:(id)sender;
@end

@interface FLSettingsWindow : NSWindow
@end

@interface FLSettingsOwner : NSObject <NSWindowDelegate, NSToolbarDelegate>
@end

namespace {

// Where a press is set, for its demo: the rectangle on the page and the control, or the box of the tiles.
struct Spot {
  NSRect r;
  int press;  // a Gesture, demo::kLight ...
  NSView* control;
};

struct Ui {
  MacUiHost* host = nullptr;
  FLSettingsWindow* window = nil;
  FLSettingsOwner* owner = nil;
  NSScrollView* scroll = nil;
  NSView* page = nil;
  NSImageView* dot = nil;
  NSTextField* status = nil;
  int pane = PANE_BUTTONS;
  Effect fx = Effect::Spotlight;  // effect shown in the Effects pane
  Model model = SPOTLIGHT_2;      // remote whose buttons are shown
  int key = 0;                    // button shown in the Buttons pane: highlight, back & next, action
  int capture = -1;               // gesture whose own key is being chosen: the next key press is it
  Model captureModel = SPOTLIGHT_2;
  std::wstring hint;              // why the last key was not taken
  std::vector<std::function<void()>> sync, live;  // puts the values into the controls
  std::wstring shape;             // every text of the page: it is only built again when they differ
  bool applying = false;
  int busy = 0;                   // a slider is held or a menu is open: nothing may be taken away
  bool stale = false;             // ... although something has changed
  NSTimer* watch = nil;           // looks after the live preview
  NSRunningApplication* before = nil;  // who had the keyboard last, besides us
  id others = nil;                // tells when another program gets it
  id scrolled = nil;
  int taken = -1;                 // the key that was just chosen as an own key
  std::vector<Spot> spots;
  FLRemote* remote = nil;         // nil on the other pages
  NSPoint mouse{};                // where the pointer was last, on the screen: the window changes its height
  bool mouseIn = false;
  bool keysLead = false;          // the keyboard was used last: a pointer that rests does not count
  bool byKeys = false;            // the keyboard was used since the last click
  int menuPress = -1;             // whose menu is open
  demo::What menuShows;           // ... and what is lit in it
  demo::What demo;                // what is shown in the left column right now
  double demoStart = 0;
  demo::What demoNext;            // what the pointer or the keyboard is on, since demoSince
  double demoSince = 0;
  NSTimer* demoTimer = nil;
  demo::What told;                // what a button really pressed does, shown until then
  double toldUntil = 0;
  bool demoTold = false;          // the demo on show is that one
};
Ui* g_ui = nullptr;

void Refresh();

void Later(std::function<void()> what) {
  dispatch_async(dispatch_get_main_queue(), ^{
    if (g_ui) what();
  });
}

// A setting was changed here.
void Changed() {
  g_ui->applying = true;  // the app will ask for a refresh, too
  g_ui->host->PrefsChanged();
  if (!g_ui) return;
  g_ui->applying = false;
  Refresh();
}

// The preview must not stay: besides the end of the drag this also looks whether the mouse is still down.
void EndPreview() {
  [g_ui->watch invalidate];
  g_ui->watch = nil;
  g_ui->host->Preview(Effect::None);
}
void BeginPreview(Effect fx) {
  if (fx == Effect::None) return;
  [g_ui->watch invalidate];
  g_ui->host->Preview(fx);
  g_ui->watch = [NSTimer timerWithTimeInterval:0.2 repeats:YES block:^(NSTimer* t) {
    if (!g_ui) return [t invalidate];
    if (!(NSEvent.pressedMouseButtons & 1)) EndPreview();
  }];
  [NSRunLoop.mainRunLoop addTimer:g_ui->watch forMode:NSRunLoopCommonModes];
}

void Hold(bool on) {
  if (!g_ui) return;
  g_ui->busy = std::max(0, g_ui->busy + (on ? 1 : -1));
  if (!g_ui->busy && g_ui->stale) Later([] { Refresh(); });
}

// ---------------------------------------------------------------- demo
// What the left column of the Buttons pane shows, as on Windows: the press the pointer or the keyboard is on, and
// what it does.
bool Animations() { return !NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion; }

demo::What DemoOfAction(Model m, int press, KeyAction a) {
  const KeyPrefs& k = g_ui->host->Prefs().keys[m];
  demo::What d;
  d.model = m;
  d.press = press;
  d.action = a;
  if (a == KeyAction::Custom && k.act[press] == a) d.chord = k.chord[press];
  return d;
}

demo::What DemoOf(int press, Effect* tile = nullptr) {
  const KeyPrefs& k = g_ui->host->Prefs().keys[g_ui->model];
  if (press >= 0 && press < G_COUNT) return DemoOfAction(g_ui->model, press, k.act[press]);
  demo::What d;
  d.model = g_ui->model;
  d.press = press;
  if (press == demo::kLight) d.effect = tile ? *tile : k.light;
  if (press == demo::kHard) d.effect = tile ? *tile : k.second;
  return d;
}

demo::What DemoAtPointer() {
  Ui& u = *g_ui;
  const NSPoint at = [u.window convertPointFromScreen:u.mouse];
  if (!NSPointInRect(at, [u.scroll convertRect:u.scroll.bounds toView:nil])) return {};
  if (const int press = [u.remote pressAt:[u.remote convertPoint:at fromView:nil]]; press >= 0) return DemoOf(press);
  for (const Spot& s : u.spots) {
    if (!NSPointInRect([u.page convertPoint:at fromView:nil], s.r)) continue;
    for (NSView* v in s.control.subviews)
      if ([v isKindOfClass:FLTile.class] && NSPointInRect([v convertPoint:at fromView:nil], v.bounds)) {
        Effect e = ((FLTile*)v).effect;
        return DemoOf(s.press, &e);
      }
    return DemoOf(s.press);
  }
  return {};
}

demo::What DemoAtKeyboard() {
  NSView* v = [g_ui->window.firstResponder isKindOfClass:NSView.class] ? (NSView*)g_ui->window.firstResponder : nil;
  for (const Spot& s : g_ui->spots) {
    if (!v || ![v isDescendantOf:s.control]) continue;
    Effect e = [v isKindOfClass:FLTile.class] ? ((FLTile*)v).effect : Effect::None;
    return DemoOf(s.press, [v isKindOfClass:FLTile.class] ? &e : nullptr);
  }
  return {};
}

bool Told() {
  const Ui& u = *g_ui;
  return u.told && u.remote && u.told.model == u.model && NowMs() < u.toldUntil;
}

demo::What DemoTarget() {
  Ui& u = *g_ui;
  if (Told()) return u.told;
  if (!u.remote || u.host->RemoteButtons(u.model)) return {};  // the real button lights up instead
  if (u.menuPress >= 0) return u.menuShows;
  if (u.mouseIn && !u.keysLead)
    if (const demo::What d = DemoAtPointer()) return d;
  return u.byKeys ? DemoAtKeyboard() : demo::What();
}

constexpr int kDemoRuns = 3;  // then it rests on one picture

bool DemoMoves(double now) {
  const Ui& u = *g_ui;
  return u.demo && Animations() && !u.demoTold && now - u.demoStart < kDemoRuns * demo::Length(u.demo, u.host->Prefs());
}

void ShowDemo() {
  Ui& u = *g_ui;
  if (!u.remote) return;
  const Settings& s = u.host->Prefs();
  const double now = NowMs();
  const bool moves = DemoMoves(now);
  DemoShow d;
  d.what = u.demo;
  d.told = u.demoTold;
  if (u.demoTold && Animations()) {
    const demo::Take t = demo::Once(u.demo, s);
    d.frame = demo::At(u.demo, s, std::min(t.from + now - u.demoStart, t.to));
  } else {
    d.frame = moves ? demo::At(u.demo, s, now - u.demoStart) : demo::Still(u.demo, s);
  }
  if (u.demoTold) {  // the real remote is in the hand: here only what comes of it
    d.frame.buttons = 0;
    d.frame.ring = -1;
    d.frame.swayX = d.frame.swayY = 0;
    d.frame.upDown = d.frame.around = d.frame.laser = false;
  }
  if (moves || (u.demoTold && Animations())) d.shake = std::sin(float(std::fmod(now, 60.0)) / 60 * 6.2832f);
  u.remote.show = d;
}

// Shows what the pointer or the keyboard is on by now. Runs by itself for as long as something moves.
void DemoTick() {
  Ui& u = *g_ui;
  const double now = NowMs();
  bool changed = false;
  if (u.demoTold) {
    const int press = u.told.press;
    const LPARAM hold = press == demo::kLight ? BTN_SOFT : press == demo::kHard ? BTN_HARD : press == G_BACK_HOLD ? BTN_BACK_HOLD
                        : press == G_NEXT_HOLD ? BTN_NEXT_HOLD : 0;
    if (Told() && (u.host->RemoteButtons(u.model) & hold)) u.toldUntil = std::max(u.toldUntil, now + 1000);  // still held
    if (!Told()) {
      u.demoTold = false;
      u.demo = u.demoNext = u.told = demo::What();
      changed = true;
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
    changed = true;
  }
  if (changed || u.demoTimer) ShowDemo();
  const bool runs = u.demo != u.demoNext || DemoMoves(now) || u.demoTold;
  if (runs == (u.demoTimer != nil)) return;
  [u.demoTimer invalidate];
  u.demoTimer = nil;
  if (!runs) return;
  u.demoTimer = [NSTimer timerWithTimeInterval:1 / 60. repeats:YES block:^(NSTimer* t) {
    if (g_ui && g_ui->demoTimer == t) DemoTick();
    else [t invalidate];
  }];
  [NSRunLoop.mainRunLoop addTimer:u.demoTimer forMode:NSRunLoopCommonModes];  // also while a menu is open
}

void NoDemo() {
  Ui& u = *g_ui;
  u.demo = u.demoNext = u.told = demo::What();
  u.demoTold = false;
  u.menuPress = -1;
}

void PointAt(NSPoint inWindow, bool inside) {
  Ui& u = *g_ui;
  const NSPoint p = [u.window convertPointToScreen:inWindow];
  if (!NSEqualPoints(p, u.mouse)) u.keysLead = false;
  u.mouse = p;
  u.mouseIn = inside;
  DemoTick();
}

// ---------------------------------------------------------------- one page
// Goes through a page from top to bottom. dry: only to see which texts it would have, which is all it
// takes to know whether the one that is shown still fits. No views are made then; everything that gets
// one of them has nil instead, and messages to nil do nothing.
class Page {
 public:
  explicit Page(bool only) : dry(only) {
    if (dry) return;
    view_ = [[FLPage alloc] initWithFrame:NSMakeRect(0, 0, kWidth, 100)];
    view_.pointer = ^(NSPoint at, BOOL inside) {
      if (g_ui) PointAt(at, inside);
    };
  }
  const bool dry;
  FLPage* view_ = nil;
  FLRemote* remote = nil;
  std::vector<Spot> spots;
  std::vector<std::function<void()>> sync, live;
  std::wstring shape;
  CGFloat x = kMargin, w = kWidth - 2 * kMargin, y = kMargin;

  void Section(const std::wstring& title) {
    Note(title);
    if (dry) return;
    if (y > kMargin) y += 8;
    NSTextField* l = Label(title, Head(), NSColor.labelColor);
    y += Place(l, x + kPad, y, w - 2 * kPad) + 8;
    [view_ addSubview:l];
  }
  FLGroup* Begin() {
    if (dry) return nil;
    group_ = [[FLGroup alloc] initWithFrame:NSMakeRect(x, y, w, 10)];
    [view_ addSubview:group_];
    gy_ = 0;
    line_ = false;
    return group_;
  }
  void End(CGFloat least = 0) {
    if (dry) return;
    group_.frame = NSMakeRect(x, y, w, std::max(gy_, least));
    y += group_.frame.size.height + 14;
  }

  // Everything since from (see Down) sets this press.
  CGFloat Down() const { return gy_; }
  void Sets(int press, CGFloat from, NSView* control) {
    if (!dry) spots.push_back({NSMakeRect(x, y + from, w, gy_ - from), press, control});
  }

  // Label and explanation on the left, the control on the right. Gives back what it consists of, for its tooltip.
  NSArray<NSView*>* Row(const std::wstring& label, const std::wstring& sub, NSView* control, const std::wstring& name,
           NSView* icon = nil, NSTextField* __strong* subField = nullptr) {
    Note(label);
    if (!subField) Note(sub);  // else it changes by itself
    if (dry) return nil;
    Line();
    const CGFloat left = kPad + (icon ? 30 : 0);
    const CGFloat room = w - left - kPad - (control ? control.frame.size.width + 14 : 0);
    NSTextField* l = Label(label, Body(), NSColor.labelColor);
    NSTextField* s = sub.empty() && !subField ? nil : Label(sub, Small(), NSColor.secondaryLabelColor);
    const CGFloat lh = Place(l, left, 0, room), sh = s ? Place(s, left, 0, room) + 1 : 0;
    const CGFloat h = std::max({kRow, lh + sh + 14, control ? control.frame.size.height + 14 : 0});
    const CGFloat top = gy_ + round((h - lh - sh) / 2);
    [l setFrameOrigin:NSMakePoint(l.frame.origin.x, top)];
    [s setFrameOrigin:NSMakePoint(s.frame.origin.x, top + lh + 1)];
    [group_ addSubview:l];
    if (s) [group_ addSubview:s];
    if (subField) *subField = s;
    if (icon) {
      [icon setFrameOrigin:NSMakePoint(kPad, gy_ + round((h - icon.frame.size.height) / 2))];
      [group_ addSubview:icon];
    }
    if (control) {
      // Since macOS 26 a small switch has the frame of a large one and stands in the middle of it.
      const CGFloat spare = [control isKindOfClass:NSSwitch.class] && control.frame.size.width > 50 ? 5 : 0;
      [control setFrameOrigin:NSMakePoint(w - kPad - control.frame.size.width + spare, gy_ + round((h - control.frame.size.height) / 2))];
      [group_ addSubview:control];
      Name(control, label, sub, name);
    }
    gy_ += h;
    NSMutableArray<NSView*>* parts = [NSMutableArray arrayWithObject:l];
    if (s) [parts addObject:s];
    if (control) [parts addObject:control];
    return parts;
  }
  void Wide(NSView* v, CGFloat above, CGFloat below) {
    if (dry) return;
    Line();
    [v setFrameOrigin:NSMakePoint(kPad, gy_ + above)];
    [group_ addSubview:v];
    gy_ += above + v.frame.size.height + below;
  }
  void Headline(const std::wstring& text) {
    Note(text);
    if (dry) return;
    Line();
    NSTextField* l = Label(text, Head(), NSColor.labelColor);
    gy_ += 11 + Place(l, kPad, gy_ + 11, w - 2 * kPad) + 2;
    [group_ addSubview:l];
    line_ = false;
  }
  void Hint(const std::wstring& text) {
    Note(text);
    if (dry || text.empty()) return;
    NSTextField* l = Label(text, Small(), NSColor.secondaryLabelColor);
    gy_ += Place(l, kPad, gy_ + (line_ ? 0 : 6), w - 2 * kPad) + 10;
    [group_ addSubview:l];
  }
  // link: the end of the text, an address without https://. A click opens it.
  void Info(const std::wstring& label, const std::wstring& text, CGFloat at, const std::wstring& link = L"") {
    Note(label);
    Note(text);
    if (dry) return;
    Line();
    NSTextField* l = Label(label, Body(), NSColor.labelColor);
    NSTextField* t = Label(text, Body(), NSColor.secondaryLabelColor);
    if (!link.empty()) {
      NSMutableAttributedString* s = [t.attributedStringValue mutableCopy];
      NSString* address = Ns(link);
      [s addAttribute:NSLinkAttributeName value:[NSURL URLWithString:[@"https://" stringByAppendingString:address]]
                range:[s.string rangeOfString:address options:NSBackwardsSearch]];
      t.allowsEditingTextAttributes = YES;  // both: else a click does nothing
      t.selectable = YES;
      t.attributedStringValue = s;
    }
    const CGFloat h = std::max(Place(l, kPad, gy_ + 7, at - 10), Place(t, kPad + at, gy_ + 7, w - 2 * kPad - at));
    [group_ addSubview:l];
    [group_ addSubview:t];
    gy_ += h + 14;
  }

  // ---- controls
  void Slider(const SliderOption& o, bool enabled, const std::wstring& name, const std::wstring& sub = L"",
              std::function<int()> get = nullptr, std::function<void(int)> set = nullptr) {
    Note(enabled ? L"on" : L"off");
    if (dry) return (void)Row(o.label, sub, nil, L"");
    Settings* s = &g_ui->host->Prefs();
    const auto field = o.field;
    if (!get) get = [s, field] { return s->*field; };
    if (!set) set = [s, field](int v) { s->*field = v; };
    const auto text = o.text;
    const Effect fx = o.preview;
    NSView* box = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, kSlider + kValue, 26)];
    FLSlider* c = [[FLSlider alloc] initWithFrame:NSMakeRect(0, 1, kSlider, 24)];
    c.minValue = o.min;
    c.maxValue = o.max;
    c.step = o.step ? o.step : std::max(1, (o.max - o.min) / 40);
    c.altIncrementValue = c.step;  // that is how far VoiceOver moves it
    c.continuous = YES;
    c.enabled = enabled;
    c.held = ^(BOOL down) {
      Hold(down);
      if (!g_ui) return;
      if (down) BeginPreview(fx);
      else if (fx != Effect::None) EndPreview();
    };
    NSTextField* v = [NSTextField labelWithString:@""];
    v.font = [NSFont monospacedDigitSystemFontOfSize:13 weight:NSFontWeightRegular];
    v.alignment = NSTextAlignmentRight;
    v.textColor = enabled ? NSColor.secondaryLabelColor : NSColor.disabledControlTextColor;
    v.frame = NSMakeRect(kSlider + 4, 5, kValue - 2, 16);
    v.accessibilityElement = NO;  // the slider says it
    [box addSubview:c];
    [box addSubview:v];
    auto show = [c, v, get, text] {
      const int now = get();
      if (!g_ui->busy && c.intValue != now) c.intValue = now;
      v.stringValue = Ns(text(now));
      c.cell.accessibilityValueDescription = v.stringValue;
    };
    Act(c, [c, get, set] {
      const int to = int(lround(c.doubleValue));
      if (to == get()) return;
      set(to);
      Changed();
    });
    show();
    sync.push_back(show);
    Tip(Row(o.label, sub, box, L""), TipOf(o.field));
    Name(c, o.label, sub, name);
  }
  void Toggle(const std::wstring& label, const std::wstring& sub, const std::wstring& name, std::function<bool()> get,
              std::function<void(bool)> set, bool enabled = true, const std::wstring& tip = L"") {
    Note(enabled ? L"on" : L"off");
    if (dry) return (void)Row(label, sub, nil, L"");
    NSSwitch* c = [[NSSwitch alloc] initWithFrame:NSZeroRect];
    c.controlSize = NSControlSizeSmall;
    [c sizeToFit];
    c.enabled = enabled;
    auto show = [c, get] {
      const NSControlStateValue on = get() ? NSControlStateValueOn : NSControlStateValueOff;
      if (c.state != on) c.state = on;
    };
    Act(c, [c, set] { set(c.state == NSControlStateValueOn); });
    show();
    sync.push_back(show);
    Tip(Row(label, sub, c, name), tip);
  }
  void Toggle(const ToggleOption& o, const std::wstring& name, bool enabled = true) {
    Settings* s = &g_ui->host->Prefs();
    const auto field = o.field;
    Toggle(o.label, o.sub, name, [s, field] { return s->*field; }, [s, field](bool on) {
      s->*field = on;
      Changed();
    }, enabled, TipOf(o.field));
  }
  NSSegmentedControl* Segments(const std::vector<std::wstring>& names, CGFloat width, std::function<int()> get,
                               std::function<void(int)> set, bool enabled = true) {
    for (const std::wstring& n : names) Note(n);
    Note(enabled ? L"on" : L"off");
    if (dry) return nil;
    NSMutableArray* labels = [NSMutableArray array];
    for (const std::wstring& n : names) [labels addObject:Ns(n)];
    NSSegmentedControl* c = [NSSegmentedControl segmentedControlWithLabels:labels trackingMode:NSSegmentSwitchTrackingSelectOne target:nil action:nil];
    if (width > 0) c.segmentDistribution = NSSegmentDistributionFillEqually;
    [c sizeToFit];
    if (width > 0) c.frame = NSMakeRect(0, 0, width, c.frame.size.height);
    c.enabled = enabled;
    auto show = [c, get] {
      if (c.selectedSegment != get()) c.selectedSegment = get();
    };
    Act(c, [c, set] { set(int(c.selectedSegment)); });
    show();
    sync.push_back(show);
    return c;
  }
  // A plain list to choose from. The page stays as it is while it is open.
  FLPopUp* List(const std::vector<std::wstring>& names, CGFloat width, std::function<int()> get, std::function<void(int)> set) {
    for (const std::wstring& n : names) Note(n);
    if (dry) return nil;
    FLPopUp* c = [[FLPopUp alloc] initWithFrame:NSMakeRect(0, 0, width, 26) pullsDown:NO];
    for (size_t i = 0; i < names.size(); ++i) [c.menu addItemWithTitle:Ns(names[i]) action:nil keyEquivalent:@""].tag = NSInteger(i);
    c.menu.delegate = c;
    c.frame = NSMakeRect(0, 0, width, ceil(c.intrinsicContentSize.height));
    c.open = ^(BOOL open) {
      Hold(open);
    };
    auto show = [c, get] { [c selectItemWithTag:get()]; };
    Act(c, [c, set] { set(int(c.selectedTag)); });
    show();
    sync.push_back(show);
    return c;
  }
  NSButton* Button(const std::wstring& title, std::function<void()> click) {
    Note(title);
    if (dry) return nil;
    NSButton* b = [NSButton buttonWithTitle:Ns(title) target:nil action:nil];
    [b sizeToFit];
    Act(b, std::move(click));
    return b;
  }
  NSView* Tiles(CGFloat width, bool withNone, const std::wstring& label, const std::wstring& name, std::function<Effect()> get,
                std::function<void(Effect)> set) {
    if (dry) return nil;
    const std::vector<Effect>& list = EffectChoices(withNone);
    const CGFloat gap = 6, tw = (width + gap) / CGFloat(list.size()) - gap;
    NSView* box = [[FLFlipped alloc] initWithFrame:NSMakeRect(0, 0, width, 68)];
    Settings* s = &g_ui->host->Prefs();
    for (size_t i = 0; i < list.size(); ++i) {
      const Effect e = list[i];
      FLTile* t = [[FLTile alloc] initWithFrame:NSMakeRect((tw + gap) * CGFloat(i), 0, tw, 68)];
      t.effect = e;
      const std::wstring tip = withNone ? L"" : TipOf(e);
      const std::wstring what = e == Effect::None ? Tr(L"Off", L"Aus") : EffectName(e);
      Name(t, label.empty() ? what : label + L": " + what, tip, name + L"." + Widen(EffectKey(e)));
      Tip(@[ t ], tip);
      auto show = [t, e, get, s] {
        t.state = get() == e ? NSControlStateValueOn : NSControlStateValueOff;
        if (t.laser != s->laserColor || t.pen != s->penColor) t.needsDisplay = YES;
        t.laser = s->laserColor;
        t.pen = s->penColor;
      };
      Act(t, [show, set, e] {
        show();  // a click on the chosen one does not switch it off
        set(e);
      });
      show();
      sync.push_back(show);
      [box addSubview:t];
    }
    return box;
  }
  void Swatches(const ColorOption& o, const std::wstring& name) {
    if (dry) return (void)Row(o.label, L"", nil, L"");
    Settings* s = &g_ui->host->Prefs();
    const auto field = o.field;
    const CGFloat d = 32, gap = 8;
    NSView* box = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, kSlider + kValue, d)];
    for (size_t i = 0; i < o.colors.size(); ++i) {
      const uint32_t rgb = o.colors[i];
      FLSwatch* c = [[FLSwatch alloc] initWithFrame:NSMakeRect((d + gap) * CGFloat(i) - 4, 0, d, d)];
      c.rgb = rgb;
      const std::wstring word = ColorName(rgb);
      wchar_t id[16];
      swprintf(id, 16, L".%06X", unsigned(rgb));
      Name(c, o.label + (L": " + word), L"", name + id);
      Tip(@[ c ], word);
      auto show = [c, s, field, rgb] { c.state = s->*field == rgb ? NSControlStateValueOn : NSControlStateValueOff; };
      Act(c, [s, field, rgb] {
        s->*field = rgb;
        Changed();
      });
      show();
      sync.push_back(show);
      [box addSubview:c];
    }
    Row(o.label, L"", box, L"");
  }

  static void Act(NSControl* c, std::function<void()> what) {
    FLAction* a = [[FLAction alloc] init];
    a.what = std::move(what);
    c.target = a;
    c.action = @selector(run:);
    objc_setAssociatedObject(c, &g_ui, a, OBJC_ASSOCIATION_RETAIN_NONATOMIC);  // a control does not keep its target
  }
  // For VoiceOver, and to find it again (after the page was built anew, and in the tests).
  static void Name(NSView* v, const std::wstring& label, const std::wstring& help, const std::wstring& id) {
    if (id.empty()) return;
    v.identifier = Ns(id);
    Tell(v, label, help);
  }
  // VoiceOver sees the cell of a control and not the control, except for those that have none.
  static void Tell(NSView* v, const std::wstring& label, const std::wstring& help) {
    NSCell* cell = [v isKindOfClass:NSControl.class] ? ((NSControl*)v).cell : nil;
    v.accessibilityLabel = cell.accessibilityLabel = Ns(label);
    if (!help.empty()) v.accessibilityHelp = cell.accessibilityHelp = Ns(help);
  }
  // Also on what stands in them: a slider and its value.
  static void Tip(NSArray<NSView*>* views, const std::wstring& text) {
    if (text.empty()) return;
    for (NSView* v in views) {
      v.toolTip = Ns(text);
      if (![v isKindOfClass:NSControl.class]) Tip(v.subviews, text);
    }
  }
  void Note(const std::wstring& t) { shape += t + L"\n"; }

 private:
  void Line() {
    if (line_) [group_ lineAt:gy_];
    line_ = true;
  }
  FLGroup* group_ = nil;
  CGFloat gy_ = 0;
  bool line_ = false;
};

// ---------------------------------------------------------------- own key
void BeginCapture(Model m, Gesture g) {
  g_ui->captureModel = m;
  g_ui->capture = g;
  g_ui->hint.clear();
  Refresh();
}
void EndCapture() {
  if (g_ui->capture < 0) return;
  g_ui->capture = -1;
  g_ui->hint.clear();
  Refresh();
}
void OnChordKey(uint16_t code, NSEventModifierFlags flags) {
  if (g_ui->capture < 0) return;
  uint16_t chord = 0;
  switch (ChordFromKey(code, flags, &chord)) {
    case ChordResult::Waiting: return;
    case ChordResult::Cancel:  // leave it as it was
      g_ui->taken = code;
      return EndCapture();
    case ChordResult::ControlKey:
      g_ui->hint = Tr(L"Freelight cannot send ⌃. Use ⌘, ⌥ or ⇧.", L"⌃ kann Freelight nicht senden. Nimm ⌘, ⌥ oder ⇧.");
      return Refresh();
    case ChordResult::Unknown:
      g_ui->hint = Tr(L"Freelight cannot send this key. Try another one.", L"Diese Taste kann Freelight nicht senden. Nimm eine andere.");
      return Refresh();
    case ChordResult::Ok: break;
  }
  g_ui->taken = code;
  const Gesture g = Gesture(g_ui->capture);
  const bool there = g_ui->host->RemoteConnected(g_ui->captureModel);
  g_ui->capture = -1;
  g_ui->hint.clear();
  if (!there) return Refresh();
  KeyPrefs& k = g_ui->host->Prefs().keys[g_ui->captureModel];
  k.act[g] = KeyAction::Custom;
  k.chord[g] = chord;
  Changed();
}

// A picture of what a press does, to the left of its control.
constexpr CGFloat kPicture = 48;
FLPicture* PictureOf(const demo::What& w) {
  FLPicture* i = [[FLPicture alloc] initWithFrame:NSMakeRect(0, 0, kPicture, 27)];
  i.host = g_ui->host;
  i.what = w;
  return i;
}
NSView* WithPicture(FLPicture* i, NSView* control) {
  const NSSize z = control.frame.size;
  const CGFloat h = std::max(i.frame.size.height, z.height);
  NSView* box = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, kPicture + 12 + z.width, h)];
  [i setFrameOrigin:NSMakePoint(0, (h - i.frame.size.height) / 2)];
  [control setFrameOrigin:NSMakePoint(kPicture + 12, round((h - z.height) / 2))];
  [box addSubview:i];
  [box addSubview:control];
  return box;
}

// What a press does: a menu of all actions.
void ActionRow(Page& p, const std::wstring& label, Gesture g, bool enabled) {
  const Model model = g_ui->model;
  KeyPrefs* k = &g_ui->host->Prefs().keys[model];
  const std::wstring name = L"act." + std::to_wstring(g);
  const CGFloat from = p.Down();
  if (g_ui->capture == g) {
    p.Note(L"recorder");
    FLRecorder* r = p.dry ? nil : [[FLRecorder alloc] initWithFrame:NSMakeRect(0, 0, kPopUp, 26)];
    r.pressed = ^(uint16_t code, NSEventModifierFlags flags) {
      if (g_ui) OnChordKey(code, flags);
    };
    r.left = ^{
      Later([g] {
        FLRecorder* now = [g_ui->window.firstResponder isKindOfClass:FLRecorder.class] ? (FLRecorder*)g_ui->window.firstResponder : nil;
        if (g_ui->capture == g && !now) EndCapture();
      });
    };
    const std::wstring sub = g_ui->hint.empty() ? Tr(L"Esc: leave it as it was", L"Esc: so lassen, wie es war") : g_ui->hint;
    p.Row(label, sub, p.dry ? nil : WithPicture(PictureOf(DemoOf(g)), r), L"");
    Page::Name(r, label, sub, name + L".key");
    return p.Sets(g, from, r);
  }
  p.Note(enabled ? L"on" : L"off");
  if (k->act[g] == KeyAction::Custom) p.Note(MacChordName(k->chord[g]));
  if (p.dry) return (void)p.Row(label, L"", nil, L"");
  FLPopUp* c = [[FLPopUp alloc] initWithFrame:NSMakeRect(0, 0, kPopUp, 26) pullsDown:NO];
  c.autoenablesItems = NO;
  c.menu.delegate = c;
  auto entry = [model, g](int tag) {
    demo::What d = DemoOfAction(model, g, tag == int(KeyAction::Count) ? KeyAction::Custom : KeyAction(tag));
    if (tag == int(KeyAction::Custom)) d.chord = 0;  // the way to another one
    return d;
  };
  const std::vector<KeyAction> actions = ActionChoices(g, k->act[g]);
  for (size_t i = 0; i < actions.size(); ++i) {
    if (i > 0 && ActionGroup(actions[i]) != ActionGroup(actions[i - 1])) [c.menu addItem:NSMenuItem.separatorItem];
    // The chosen key itself, and below it the way to another one.
    if (actions[i] == KeyAction::Custom && k->act[g] == KeyAction::Custom)
      [c.menu addItemWithTitle:Ns(MacChordName(k->chord[g])) action:nil keyEquivalent:@""].tag = int(KeyAction::Count);
    [c.menu addItemWithTitle:Ns(ActionLabel(g, actions[i])) action:nil keyEquivalent:@""].tag = int(actions[i]);
  }
  for (NSMenuItem* i in c.itemArray)
    if (!i.separatorItem) i.image = DemoPicture(entry(int(i.tag)), &g_ui->host->Prefs());
  NSPopUpButtonCell* cell = c.cell;
  cell.usesItemFromMenu = NO;  // the button shows only the name: the picture stands beside it
  c.frame = NSMakeRect(0, 0, kPopUp, ceil(c.intrinsicContentSize.height));
  c.enabled = enabled;
  FLPicture* picture = PictureOf(DemoOf(g));
  picture.alphaValue = enabled ? 1 : 0.43;
  // While the menu is open: what is lit in it, else what is set.
  auto lit = [picture, entry, g](NSMenuItem* i) {
    if (g_ui) picture.what = g_ui->menuShows = i && !i.separatorItem ? entry(int(i.tag)) : DemoOf(g);
  };
  c.open = ^(BOOL open) {
    Hold(open);
    if (!g_ui) return;
    g_ui->menuPress = open ? g : -1;
    lit(nil);
    if (!open && g_ui->window.visible) PointAt(g_ui->window.mouseLocationOutsideOfEventStream, true);  // nobody told us meanwhile
    DemoTick();
  };
  c.lit = ^(NSMenuItem* i) {
    lit(i);
    if (g_ui) DemoTick();
  };
  auto show = [c, cell, k, g, picture] {
    [c selectItemWithTag:k->act[g] == KeyAction::Custom ? int(KeyAction::Count) : int(k->act[g])];
    if (![cell.menuItem.title isEqual:c.titleOfSelectedItem] || cell.menuItem.image)
      cell.menuItem = [[NSMenuItem alloc] initWithTitle:c.titleOfSelectedItem ?: @"" action:nil keyEquivalent:@""];
    if (g_ui->menuPress != g) picture.what = DemoOf(g);
  };
  Page::Act(c, [c, k, g, model, show] {
    const int tag = int(c.selectedTag);
    if (tag == int(KeyAction::Count)) return;  // the key that is set already
    if (tag == int(KeyAction::Custom)) {
      show();
      return BeginCapture(model, g);
    }
    k->act[g] = KeyAction(tag);
    Changed();
  });
  show();
  p.sync.push_back(show);
  p.Row(label, L"", WithPicture(picture, c), L"");
  Page::Name(c, label, L"", name);
  p.Sets(g, from, c);
}

// ---------------------------------------------------------------- permissions
bool Missed(MacPermission p) { return !g_ui->host->Allowed(p) && (p != MacPermission::ScreenRecording || WantsMagnifier(g_ui->host)); }
constexpr MacPermission kPermissions[] = {MacPermission::InputMonitoring, MacPermission::Accessibility, MacPermission::ScreenRecording};

void PermissionRow(Page& p, MacPermission m, bool missed) {
  const bool ok = g_ui->host->Allowed(m);
  const wchar_t* name = PermissionName(m);
  const wchar_t* why = m == MacPermission::InputMonitoring
                           ? Tr(L"so that Freelight sees the remote", L"damit Freelight den Spotlight sieht")
                       : m == MacPermission::Accessibility
                           ? Tr(L"so that Freelight can press keys and click", L"damit Freelight Tasten drücken und klicken kann")
                           : Tr(L"only for the magnifier, nothing is stored", L"nur für die Lupe, gespeichert wird nichts");
  const std::wstring state = ok ? Tr(L"Allowed", L"Erlaubt") : missed ? Tr(L"Missing", L"Fehlt") : Tr(L"Not allowed", L"Nicht erlaubt");
  NSString* const sign = ok ? @"checkmark.circle.fill" : missed ? @"exclamationmark.triangle.fill" : @"minus.circle";
  NSImageView* icon = p.dry ? nil : [NSImageView imageViewWithImage:Symbol(sign, 16)];
  icon.contentTintColor = ok ? NSColor.systemGreenColor : missed ? NSColor.systemOrangeColor : NSColor.secondaryLabelColor;
  icon.frame = NSMakeRect(0, 0, 20, 20);
  icon.accessibilityElement = NO;
  NSButton* b = p.Button(ok ? Tr(L"Show…", L"Anzeigen …") : Tr(L"Allow…", L"Erlauben …"), [m] { g_ui->host->OpenPermission(m); });
  p.Row(name, state + L" · " + why, b, L"permission." + std::to_wstring(int(m)), icon);
  if (b) Page::Tell(b, std::wstring(name) + L": " + (ok ? Tr(L"Show…", L"Anzeigen …") : Tr(L"Allow…", L"Erlauben …")), L"");
}

void Permissions(Page& p, bool all) {
  MacUiHost* h = g_ui->host;
  bool missing = false;
  for (MacPermission m : kPermissions) missing |= Missed(m);
  if (!all && !missing && !h->NeedsRestart()) return;
  p.Section(missing ? Tr(L"Freelight still needs your permission", L"Freelight braucht noch deine Erlaubnis")
                    : Tr(L"Permissions of macOS", L"Erlaubnisse von macOS"));
  p.Begin();
  for (MacPermission m : kPermissions)
    if (all || Missed(m)) PermissionRow(p, m, Missed(m));
  // macOS tells some programs only after a new start that they were allowed something.
  if (missing || h->NeedsRestart()) {
    NSButton* b = p.Button(Tr(L"Start Freelight again", L"Freelight neu starten"), [] { g_ui->host->Restart(); });
    p.Row(h->NeedsRestart() ? Tr(L"Allowed, but Freelight has to be started again", L"Erlaubt, aber Freelight muss neu gestartet werden")
                            : Tr(L"Already allowed? Then start Freelight again", L"Schon erlaubt? Dann Freelight neu starten"),
          missing ? Tr(L"Switched on, but still missing? Remove Freelight there with “–”, then add it with “+”.",
                       L"Eingeschaltet und fehlt trotzdem? Freelight dort mit „–“ entfernen, dann mit „+“ neu hinzufügen.")
                  : L"",
          b, L"restart");
  }
  p.End();
}

// ---------------------------------------------------------------- the pages
void ButtonsPage(Page& p, bool single) {
  Ui& u = *g_ui;
  MacUiHost* h = u.host;
  Settings& s = h->Prefs();
  const Model model = u.model;
  const bool one = model == SPOTLIGHT_1, there = h->RemoteConnected(model);
  KeyPrefs* keys = &s.keys[model];
  const wchar_t* press = Tr(L"Press", L"Kurz drücken");
  const wchar_t* twice = Tr(L"Double-press", L"Doppelt drücken");
  const wchar_t* hold = Tr(L"Hold", L"Halten");
  const CGFloat top = p.y;

  FLPopUp* remotes = nil;
  if (!single)
    remotes = p.List({L"Spotlight 1", L"Spotlight 2"}, kLeftCol, [] { return g_ui->model == SPOTLIGHT_1 ? 0 : 1; }, [&s](int i) {
      s.model = g_ui->model = i == 0 ? SPOTLIGHT_1 : SPOTLIGHT_2;
      Changed();
    });
  const CGFloat above = remotes ? remotes.frame.size.height + 10 : 0;

  // Right: what the chosen button does.
  p.x = kMargin + kLeftCol + kGap;
  p.w = kWidth - kMargin - p.x;
  FLGroup* right = p.Begin();
  std::vector<std::wstring> which = {L"Highlight", Tr(L"Back & Next", L"Zurück & Weiter")};
  if (!one) which.push_back(L"Action");  // the Spotlight 1 has no such button
  NSSegmentedControl* key = p.Segments(which, p.w - 2 * kPad, [] { return g_ui->key; }, [](int i) {
    g_ui->key = i;
    g_ui->capture = -1;
    Refresh();
  });
  Page::Name(key, Tr(L"Button to set up", L"Taste, die du einstellst"), L"", L"key");
  p.Wide(key, 12, 12);
  auto tiles = [&](const wchar_t* label, const wchar_t* name, Effect* field, int sets) {
    const CGFloat from = p.Down();
    p.Headline(label);
    NSView* box = p.Tiles(p.w - 2 * kPad, true, label, name, [field] { return *field; }, [field](Effect e) {
      *field = e;
      Changed();
    });
    p.Wide(box, 6, 12);
    p.Sets(sets, from, box);
  };
  if (u.key == 0) {
    tiles(one ? hold : Tr(L"Hold lightly", L"Leicht halten"), L"light", &keys->light, demo::kLight);
    if (!one) tiles(Tr(L"Press hard", L"Fest drücken"), L"second", &keys->second, demo::kHard);
    if (!one && (!there || h->HasPressure(model))) {
      const bool can = h->HasPressure(model);
      NSSegmentedControl* c = p.Segments(PressureNames(), 0, [&s] { return Clamp(s.pressure, 0, 3); }, [&s](int i) {
        s.pressure = i;
        Changed();
      }, can);
      const CGFloat from = p.Down();
      Page::Tip(p.Row(Tr(L"Force needed", L"Nötiger Druck"), Tr(L"for a hard press", L"für festes Drücken"), c, L"pressure"), TipOf(&Settings::pressure));
      p.Sets(demo::kHard, from, c);
    }
    ActionRow(p, press, G_TAP, there);
    ActionRow(p, twice, G_TAP2, there);
    p.Hint(HighlightNote(*keys, one));
  } else if (u.key == 1) {
    p.Headline(Tr(L"Back", L"Zurück"));
    ActionRow(p, press, G_BACK, there);
    ActionRow(p, twice, G_BACK2, there);
    ActionRow(p, hold, G_BACK_HOLD, there);
    p.Headline(Tr(L"Next", L"Weiter"));
    ActionRow(p, press, G_NEXT, there);
    ActionRow(p, twice, G_NEXT2, there);
    ActionRow(p, hold, G_NEXT_HOLD, there);
    p.Hint(PagingNote(*keys));
  } else {
    const bool has = h->HasActionButton(SPOTLIGHT_2);
    ActionRow(p, press, G_ACTION, has);
    ActionRow(p, twice, G_ACTION2, has);
    const CGFloat from = p.Down();
    NSTextField* laser = p.dry ? nil : Label(Tr(L"Real laser", L"Echter Laser"), Body(), NSColor.secondaryLabelColor);
    if (laser) Place(laser, 0, 0, kPopUp - 4);
    p.Row(hold, L"", p.dry ? nil : WithPicture(PictureOf(DemoOf(demo::kLaserHold)), laser), L"");
    p.Sets(demo::kLaserHold, from, laser);
    p.Hint(Tr(L"The remote does the laser itself. Never point it at eyes.",
              L"Den Laser schaltet der Spotlight selbst. Nie auf Augen richten."));
  }
  // As tall as the fullest one, so that nothing jumps when another button is chosen or a demo has more to say.
  p.End(std::max<CGFloat>(one ? 408 : 432, above + kRemoteHeight));
  const CGFloat bottom = p.y;

  // Left: the remote, live.
  p.x = kMargin;
  p.w = kLeftCol;
  p.y = top;
  if (remotes) {
    Page::Name(remotes, Tr(L"Remote to set up", L"Spotlight, den du einstellst"), ModelTip(), L"model");
    Page::Tip(@[ remotes ], ModelTip());
    [remotes setFrameOrigin:NSMakePoint(p.x, p.y)];
    [p.view_ addSubview:remotes];
    p.y += above;
  }
  FLGroup* left = p.Begin();
  p.End(NSMaxY(right.frame) - p.y);
  p.Note(std::to_wstring(u.key));
  if (p.dry) return;
  FLRemote* r = [[FLRemote alloc] initWithFrame:left.bounds];
  r.host = h;
  r.model = model;
  r.key = u.key;
  r.picked = ^(int k) {
    if (!g_ui || g_ui->key == k) return;
    g_ui->key = k;
    g_ui->capture = -1;
    Refresh();
  };
  r.identifier = @"remote";
  r.accessibilityHelp = Ns(RemoteTip());
  r.toolTip = r.accessibilityHelp;
  [r look];
  [left addSubview:r];
  p.remote = r;
  p.live.push_back([r] { [r look]; });
  p.sync.push_back([r] { [r look]; });
  p.y = bottom;
}

void EffectsPage(Page& p, bool single) {
  Ui& u = *g_ui;
  Settings& s = u.host->Prefs();
  const Effect fx = u.fx;
  p.Begin();
  p.Wide(p.Tiles(p.w - 2 * kPad, false, L"", L"fx", [] { return g_ui->fx; }, [](Effect e) {
    g_ui->fx = e;
    Refresh();
  }), 12, 12);
  p.End();
  p.Section(std::wstring(EffectName(fx)) + L" · " + EffectUse(s, fx, single ? int(u.model) : -1));
  p.Begin();
  if (const ColorOption c = EffectColors(fx); c.field) p.Swatches(c, L"color");
  if (const ChoiceOption c = EffectForms(fx); c.field)
    p.Row(c.label, L"", p.Segments(c.names, 0, [&s, f = c.field] { return s.*f; }, [&s, f = c.field](int v) {
      s.*f = v;
      Changed();
    }), L"form");
  if (HasRatio(s, fx)) p.Slider(FormRatio(fx), true, L"ratio");
  int i = 0;
  for (const SliderOption& o : EffectSliders(fx)) p.Slider(o, true, L"slider." + std::to_wstring(i++));
  for (const ToggleOption& o : EffectToggles(fx)) p.Toggle(o, L"toggle");
  p.Hint(EffectNote(s, fx));
  // If a button has the magnifier, it already stands at the top.
  const MacPermission screen = MacPermission::ScreenRecording;
  if (fx == Effect::Magnifier && !u.host->Allowed(screen) && !Missed(screen)) PermissionRow(p, screen, true);
  p.End();
  NSButton* show = p.Button(Tr(L"Show on screen", L"Auf dem Bildschirm zeigen"), [fx] { g_ui->host->TryEffect(fx); });
  Page::Name(show, Tr(L"Show on screen", L"Auf dem Bildschirm zeigen"), TryTip(), L"try");
  show.toolTip = Ns(TryTip());
  NSButton* reset = p.Button(Tr(L"Reset", L"Zurücksetzen"), [&s, fx] {
    ResetEffect(s, fx);
    Changed();
  });
  Page::Name(reset, Tr(L"Reset", L"Zurücksetzen"), EffectName(fx), L"reseteffect");
  reset.toolTip = Ns(ResetEffectTip());
  [show setFrameOrigin:NSMakePoint(p.x, p.y)];
  [reset setFrameOrigin:NSMakePoint(NSMaxX(show.frame) + 10, p.y)];
  [p.view_ addSubview:show];
  [p.view_ addSubview:reset];
  p.y += show.frame.size.height + 14;
}

void PointerPage(Page& p) {
  MacUiHost* h = g_ui->host;
  p.Section(Tr(L"Movement", L"Bewegung"));
  p.Begin();
  const bool any = h->RemoteConnected(SPOTLIGHT_1) || h->RemoteConnected(SPOTLIGHT_2);
  if (!any || h->HasPointerSpeed()) p.Slider(SpeedSlider(), h->HasPointerSpeed(), L"speed");
  Settings& s = h->Prefs();
  Page::Tip(p.Row(SteadyName(), SteadySub(), p.Segments(SteadyNames(), 0, [&s] { return s.steady; }, [&s](int i) {
    s.steady = i;
    Changed();
  }), L"steady"), TipOf(&Settings::steady));
  int i = 0;
  for (const ToggleOption& o : MovementToggles()) p.Toggle(o, L"movement." + std::to_wstring(i++));
  p.End();
  p.Section(Tr(L"While an effect is on", L"Während ein Effekt läuft"));
  p.Begin();
  i = 0;
  for (ToggleOption o : RunningToggles()) {
    const bool can = o.field != &Settings::hideCursor || h->CanHidePointer();
    if (!can) o.sub = Tr(L"This macOS does not allow it", L"Dieses macOS lässt es nicht zu");
    p.Toggle(o, L"running." + std::to_wstring(i++), can);
  }
  p.End();
}

void TalkPage(Page& p) {
  MacUiHost* h = g_ui->host;
  Settings& s = h->Prefs();
  p.Section(Tr(L"Timer", L"Timer"));
  p.Begin();
  p.Toggle(TimerToggle(), L"timerOn");
  int i = 0;
  for (const SliderOption& o : TimerSliders()) p.Slider(o, true, L"timer." + std::to_wstring(i++));
  NSButton* start = p.Button(h->TimerRunning() ? Tr(L"Stop", L"Stoppen") : Tr(L"Start now", L"Jetzt starten"), [] {
    g_ui->host->ToggleTimer();
    Refresh();
  });
  NSTextField* line = nil;
  p.Row(Tr(L"Vibrates twice as a reminder, four times at the end", L"Vibriert zweimal zur Erinnerung, viermal am Ende"), h->TimerLine(), start,
        L"timer", nil, &line);
  if (start) Page::Tip(@[ start ], TimerTip(h->TimerRunning()));
  line.font = [NSFont monospacedDigitSystemFontOfSize:11 weight:NSFontWeightRegular];
  auto show = [line, h] {
    NSString* now = Ns(h->TimerLine());
    if (![line.stringValue isEqual:now]) line.stringValue = now;
  };
  p.live.push_back(show);
  p.sync.push_back(show);
  p.Row(Tr(L"Show on your own screen", L"Auf deinem Bildschirm zeigen"),
        Tr(L"With two screens, never to the audience", L"Bei zwei Bildschirmen, nie auf der Leinwand"),
        p.Segments(OwnScreenNames(), 0, [&s] { return s.ownScreen; }, [&s](int v) {
          s.ownScreen = v;
          Changed();
        }), L"ownScreen");
  p.End();

  p.Section(Tr(L"Take a breath", L"Durchatmen"));
  p.Begin();
  NSButton* go = p.Button(h->BreathMs() >= 0 ? Tr(L"Stop", L"Stoppen") : Tr(L"Start", L"Starten"), [] {
    g_ui->host->ToggleBreath();
    Refresh();
  });
  if (p.dry) return;
  FLBreath* b = [[FLBreath alloc] initWithFrame:NSMakeRect(0, 0, 84, 84)];
  NSView* box = [[FLFlipped alloc] initWithFrame:NSMakeRect(0, 0, p.w - 2 * kPad, 84)];
  const CGFloat tx = 84 + 18, room = box.frame.size.width - tx - go.frame.size.width - 14;
  NSTextField* now = Label(L"X", Body(), NSColor.labelColor);
  NSTextField* sub = Label(Tr(L"In, a little more, then out slowly. Four times, guided by vibration.", L"Einatmen, noch etwas mehr, lang ausatmen. Viermal, mit Vibration."),
                           Small(), NSColor.secondaryLabelColor);
  Place(now, tx, 24, room);
  Place(sub, tx, 43, room);
  [go setFrameOrigin:NSMakePoint(box.frame.size.width - go.frame.size.width, round((84 - go.frame.size.height) / 2))];
  for (NSView* v in @[ b, now, sub, go ]) [box addSubview:v];
  Page::Name(go, Tr(L"Take a breath", L"Durchatmen"), L"", L"breath");
  p.Wide(box, 14, 14);
  auto breathe = [b, now, h] {
    const double ms = h->BreathMs();
    const Breath::Phase at = Breath::At(ms).phase;
    b.ms = ms;
    NSString* text = Ns(at == Breath::Ready  ? Tr(L"Get ready…", L"Gleich geht es los …")
                        : at == Breath::In   ? Tr(L"Breathe in", L"Einatmen")
                        : at == Breath::More ? Tr(L"A little more", L"Noch etwas mehr")
                        : at == Breath::Out  ? Tr(L"Breathe out", L"Ausatmen")
                                             : Tr(L"Calm down before the talk", L"Vor dem Vortrag zur Ruhe kommen"));
    if ([now.stringValue isEqual:text]) return;
    now.stringValue = text;
    now.font = ms >= 0 ? Head() : Body();
  };
  breathe();
  p.live.push_back(breathe);
  p.sync.push_back(breathe);
  p.End();
}

void ChooseFile(bool save) {
  NSSavePanel* panel = SettingsFilePanel(save);
  [panel beginSheetModalForWindow:g_ui->window completionHandler:^(NSModalResponse answer) {
    if (answer != NSModalResponseOK) return;
    NSURL* to = panel.URL;
    dispatch_async(dispatch_get_main_queue(), ^{  // only when that sheet has gone is there room for another
      NSAlert* say = SettingsFileChosen(save, to);
      if (say && g_ui) [say beginSheetModalForWindow:g_ui->window completionHandler:nil];
    });
  }];
}

void GeneralPage(Page& p, bool single) {
  MacUiHost* h = g_ui->host;
  Settings& s = h->Prefs();
  const bool one = g_ui->model == SPOTLIGHT_1;
  bool missing = false;
  for (MacPermission m : kPermissions) missing |= Missed(m);
  missing |= h->NeedsRestart();
  if (missing) Permissions(p, true);  // first of all

  p.Section(Tr(L"Vibration in the remote", L"Vibration im Spotlight"));
  p.Begin();
  Page::Tip(p.Row(Tr(L"Vibrate", L"Vibrieren"), L"", p.Segments(VibrateNames(), 0, [&s] { return int(s.haptics); }, [&s](int i) {
    s.haptics = HapticMode(i);
    Changed();
  }), L"haptics"), VibrateTip());
  if (!single || one) p.Slider(StrengthSlider(), true, L"strength", single ? L"" : Tr(L"Spotlight 1 only", L"Nur Spotlight 1"));
  if (!single || !one)
    p.Row(Tr(L"Strength", L"Stärke"), StepSub(single), p.Segments(StepNames(), 0, [&s] { return s.hapticStep; }, [&s](int i) {
      s.hapticStep = i;
      Changed();
    }), L"step");
  p.Slider({Tr(L"Alarm at a time of day", L"Alarm zu einer Uhrzeit"), 0, kAlarmSteps, &Settings::alarmAt, AlarmText, Effect::None, 1}, true, L"alarm",
           Tr(L"Vibrates four times, once", L"Vibriert viermal, danach wieder aus"), [&s] { return AlarmStep(s.alarmAt); },
           [&s](int v) { s.alarmAt = AlarmFromStep(v); });
  p.Toggle(BatteryToggle(), L"battery");
  p.End();

  p.Section(L"Freelight");
  p.Begin();
  p.Toggle(PauseToggle(), L"paused");
  const std::wstring note = h->AutostartNote();
  p.Toggle(Tr(L"Start at login", L"Beim Anmelden starten"),
           note.empty() ? Tr(L"Runs quietly in the menu bar", L"Läuft unauffällig in der Menüleiste") : note, L"autostart",
           [h] { return h->Autostart(); }, [h](bool on) {
             h->SetAutostartPref(on);
             Refresh();
           });
  NSButton* save = p.Button(FileSave(), [] { ChooseFile(true); });
  NSButton* load = p.Button(FileLoad(), [] { ChooseFile(false); });
  NSView* both = nil;
  if (!p.dry) {
    const NSSize a = save.frame.size, b = load.frame.size;
    both = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, a.width + 8 + b.width, std::max(a.height, b.height))];
    [save setFrameOrigin:NSMakePoint(0, 0)];
    [load setFrameOrigin:NSMakePoint(a.width + 8, 0)];
    [both addSubview:save];
    [both addSubview:load];
  }
  p.Row(FileName(), FileSub(), both, L"");
  if (!p.dry) {
    Page::Name(save, FileSaveTitle(), L"", L"savefile");
    Page::Name(load, FileLoadTitle(), FileSub(), L"loadfile");
    save.toolTip = Ns(FileSaveTip());
    load.toolTip = Ns(FileLoadTip());
  }
  NSButton* reset = p.Button(Tr(L"Reset…", L"Zurücksetzen …"), [] {
    [SettingsResetQuestion() beginSheetModalForWindow:g_ui->window completionHandler:^(NSModalResponse answer) {
      SettingsResetAnswer(answer);
    }];
  });
  reset.toolTip = Ns(FactoryTip());
  p.Row(Tr(L"Factory settings", L"Werkseinstellungen"),
        Tr(L"Puts buttons, effects and everything else back", L"Setzt Tasten, Effekte und alles andere zurück"), reset, L"reset");
  p.End();
  if (!missing) Permissions(p, true);
}

void HelpPage(Page& p) {
  const bool one = g_ui->model == SPOTLIGHT_1;
  p.Section(one ? Tr(L"With the Spotlight 1", L"Mit dem Spotlight 1") : Tr(L"With the Spotlight 2", L"Mit dem Spotlight 2"));
  p.Begin();
  for (const auto& line : ButtonList(g_ui->host->Prefs().keys[g_ui->model], one, MacActionText)) p.Info(line.first, line.second, 250);
  p.End();
  p.Section(Tr(L"About Freelight", L"Über Freelight"));
  p.Begin();
  p.Info(Tr(L"Author", L"Autor"), L"Feierabend Software (naturian)", 250);
  p.Info(Tr(L"Project", L"Projekt"), L"github.com/naturian/freelight", 250, L"github.com/naturian/freelight");
  const std::wstring limelight = L"github.com/raganapa/limelight";
  p.Info(Tr(L"Based on", L"Baut auf"), Tr(L"Limelight by raganapa, ", L"Limelight von raganapa, ") + limelight, 250, limelight);
  p.End();
}

Page BuildPage(bool dry) {
  Ui& u = *g_ui;
  Page p(dry);
  // Only one remote is there: show that one. The list is for both, or none yet.
  const bool has1 = u.host->RemoteConnected(SPOTLIGHT_1), has2 = u.host->RemoteConnected(SPOTLIGHT_2);
  const bool single = has1 != has2;
  if (single) u.model = has1 ? SPOTLIGHT_1 : SPOTLIGHT_2;
  if (u.model == SPOTLIGHT_1 && u.key == 2) u.key = 0;              // it has no action button
  if (u.capture >= 0 && u.captureModel != u.model) u.capture = -1;  // that remote has gone
  p.shape = std::to_wstring(u.pane) + L" " + std::to_wstring(u.model) + L" " + std::to_wstring(int(u.fx)) + L"\n";
  if (u.pane != PANE_GENERAL) Permissions(p, false);
  switch (u.pane) {
    case PANE_BUTTONS: ButtonsPage(p, single); break;
    case PANE_EFFECTS: EffectsPage(p, single); break;
    case PANE_POINTER: PointerPage(p); break;
    case PANE_TALK: TalkPage(p); break;
    case PANE_GENERAL: GeneralPage(p, single); break;
    default: HelpPage(p); break;
  }
  p.view_.frame = NSMakeRect(0, 0, kWidth, p.y + kMargin - 14);
  return p;
}

// ---------------------------------------------------------------- the window
void ShowStatus() {
  Ui& u = *g_ui;
  const int level = u.host->StatusLevel();
  u.dot.image = Symbol(level == 1 ? @"checkmark.circle.fill" : level == 2 ? @"exclamationmark.triangle.fill" : @"magnifyingglass", 12);
  u.dot.contentTintColor = level == 1 ? NSColor.systemGreenColor : level == 2 ? NSColor.systemOrangeColor : NSColor.secondaryLabelColor;
  u.status.stringValue = Ns(u.host->StatusLine());
  u.status.toolTip = u.status.stringValue;
}

// The page as tall as it needs to be; it only scrolls if the screen is too small.
void Fit(bool animate) {
  Ui& u = *g_ui;
  NSWindow* w = u.window;
  NSScreen* screen = w.screen ?: NSScreen.mainScreen;
  const CGFloat chrome = [w frameRectForContentRect:NSMakeRect(0, 0, kWidth, 0)].size.height;
  const CGFloat most = screen ? screen.visibleFrame.size.height - chrome - kFooter : 2000;
  const CGFloat want = std::min(u.page.frame.size.height, std::max(most, CGFloat(300)));
  NSRect f = [w frameRectForContentRect:NSMakeRect(0, 0, kWidth, want + kFooter)];
  f.origin = NSMakePoint(w.frame.origin.x, NSMaxY(w.frame) - f.size.height);
  if (screen && w.visible) f.origin.y = std::max(f.origin.y, screen.visibleFrame.origin.y);
  if (NSEqualRects(f, w.frame)) return;
  if (!animate || !w.visible || NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion) return [w setFrame:f display:YES];
  // Not setFrame:display:animate:, which would make the spotlight wait until it is done.
  [NSAnimationContext runAnimationGroup:^(NSAnimationContext* c) {
    c.duration = 0.2;
    [w.animator setFrame:f display:YES];
  }];
}

NSView* Find(NSView* in, NSString* id) {
  if ([in.identifier isEqual:id]) return in;
  for (NSView* v in in.subviews)
    if (NSView* f = Find(v, id)) return f;
  return nil;
}

// A page that is no longer shown. Its controls and what they do hold on to each other.
void Forget(NSView* v) {
  if ([v isKindOfClass:NSControl.class])
    if (FLAction* a = ((NSControl*)v).target; [a isKindOfClass:FLAction.class]) a.what = nullptr;
  for (NSView* s in v.subviews) Forget(s);
}

void Take(Page& p, bool animate) {
  Ui& u = *g_ui;
  NSResponder* first = u.window.firstResponder;
  NSString* focus = [first isKindOfClass:NSView.class] ? ((NSView*)first).identifier : nil;
  NSView* old = u.page;
  const NSPoint at = u.scroll.contentView.bounds.origin;
  const bool same = p.shape.substr(0, p.shape.find(L' ')) == u.shape.substr(0, u.shape.find(L' '));
  u.page = p.view_;
  u.sync = std::move(p.sync);
  u.live = std::move(p.live);
  u.spots = std::move(p.spots);
  u.remote = p.remote;
  u.shape = std::move(p.shape);
  u.scroll.documentView = u.page;
  Fit(animate);
  [u.scroll.contentView scrollToPoint:same ? at : NSZeroPoint];
  [u.scroll reflectScrolledClipView:u.scroll.contentView];
  [u.window recalculateKeyViewLoop];
  if (u.capture >= 0) focus = Ns(L"act." + std::to_wstring(u.capture) + L".key");
  else if ([focus hasSuffix:@".key"]) focus = [focus substringToIndex:focus.length - 4];  // back to its menu
  if (NSView* v = focus ? Find(u.page, focus) : nil) [u.window makeFirstResponder:v];
  ShowDemo();
  DemoTick();
  if (old) dispatch_async(dispatch_get_main_queue(), ^{
    Forget(old);  // only now: a control in it may be in the middle of telling us about a click
  });
}

void Refresh() {
  Ui& u = *g_ui;
  if (u.applying) return;
  ShowStatus();
  if (u.busy > 0) {
    u.stale = true;
  } else {
    u.stale = false;
    if (BuildPage(true).shape != u.shape) {
      Page p = BuildPage(false);
      return Take(p, true);
    }
  }
  for (const auto& f : u.sync) f();
  DemoTick();
}

void ShowPane(int pane) {
  Ui& u = *g_ui;
  u.pane = (pane + PANE_COUNT) % PANE_COUNT;
  u.capture = -1;
  u.busy = 0;
  NoDemo();
  EndPreview();
  u.window.title = Ns(PaneName(u.pane));
  u.window.toolbar.selectedItemIdentifier = Ns(L"pane." + std::to_wstring(u.pane));
  Settings& s = u.host->Prefs();
  if (s.pane != u.pane) {
    s.pane = u.pane;
    Changed();
  } else {
    Refresh();
  }
}

// What a press on the remote types is meant for the slides, not for this window.
bool FromRemote(NSEvent* e) {
  if (e.type != NSEventTypeKeyDown && e.type != NSEventTypeKeyUp) return false;
  if (CGEventRef c = e.CGEvent)
    if (CGEventGetIntegerValueField(c, kCGEventSourceUserData) == int64_t(FREELIGHT_KEY)) return true;
  const unsigned short k = e.keyCode;
  const bool paging = k == 0x7B || k == 0x7C || k == 0x74 || k == 0x79;  // left, right, page up and down
  return paging && ((g_ui->host->RemoteButtons(SPOTLIGHT_1) | g_ui->host->RemoteButtons(SPOTLIGHT_2)) & (BTN_BACK | BTN_NEXT));
}

// The key that was just chosen as an own key, held on: it must not do anything else.
bool StillHeld(NSEvent* e) {
  if (e.type != NSEventTypeKeyDown) return false;
  if (!e.isARepeat) g_ui->taken = -1;
  return e.isARepeat && e.keyCode == g_ui->taken;
}

void CameFrom(NSRunningApplication* a) {
  if (g_ui && a && ![a isEqual:NSRunningApplication.currentApplication]) g_ui->before = a;
}

void MakeWindow(MacUiHost* host) {
  g_ui = new Ui();
  Ui& u = *g_ui;
  u.host = host;
  u.pane = Clamp(host->Prefs().pane, 0, PANE_COUNT - 1);
  u.model = Model(Clamp(host->Prefs().model, 0, MODEL_COUNT - 1));  // the one shown last, unless only the other is there
  u.owner = [[FLSettingsOwner alloc] init];
  // Without the buttons for the Dock and for full size, as settings windows have it.
  u.window = [[FLSettingsWindow alloc] initWithContentRect:NSMakeRect(0, 0, kWidth, 500)
                                                 styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                                   backing:NSBackingStoreBuffered
                                                     defer:YES];
  u.others = [NSWorkspace.sharedWorkspace.notificationCenter addObserverForName:NSWorkspaceDidActivateApplicationNotification
                                                                         object:nil
                                                                          queue:nil
                                                                     usingBlock:^(NSNotification* n) {
                                                                       CameFrom(n.userInfo[NSWorkspaceApplicationKey]);
                                                                     }];
  NSWindow* w = u.window;
  w.releasedWhenClosed = NO;
  w.restorable = NO;
  w.delegate = u.owner;
  // Where the user is now, also above a program that fills the screen.
  w.collectionBehavior = NSWindowCollectionBehaviorMoveToActiveSpace | NSWindowCollectionBehaviorFullScreenAuxiliary;
  w.animationBehavior = NSWindowAnimationBehaviorDocumentWindow;
  NSToolbar* t = [[NSToolbar alloc] initWithIdentifier:@"settings"];
  t.delegate = u.owner;
  t.allowsUserCustomization = NO;
  t.displayMode = NSToolbarDisplayModeIconAndLabel;
  w.toolbarStyle = NSWindowToolbarStylePreference;
  w.toolbar = t;

  NSView* root = w.contentView;
  const NSRect b = root.bounds;
  u.scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, kFooter, b.size.width, b.size.height - kFooter)];
  u.scroll.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
  u.scroll.drawsBackground = NO;
  u.scroll.hasVerticalScroller = YES;
  u.scroll.autohidesScrollers = YES;
  u.scroll.scrollerStyle = NSScrollerStyleOverlay;  // does not take room from the page
  u.scroll.contentView.postsBoundsChangedNotifications = YES;
  u.scrolled = [NSNotificationCenter.defaultCenter addObserverForName:NSViewBoundsDidChangeNotification
                                                               object:u.scroll.contentView
                                                                queue:nil
                                                           usingBlock:^(NSNotification*) {
                                                             if (g_ui) DemoTick();  // something else is under the pointer
                                                           }];
  [root addSubview:u.scroll];

  NSBox* line = [[NSBox alloc] initWithFrame:NSMakeRect(0, kFooter - 1, b.size.width, 1)];
  line.boxType = NSBoxSeparator;
  line.autoresizingMask = NSViewWidthSizable;
  [root addSubview:line];
  NSTextField* saved = [NSTextField labelWithString:Ns(std::wstring(Tr(L"Saved automatically", L"Wird sofort gespeichert")) + L" · " +
                                                       Tr(L"Version ", L"Version ") + APP_VERSION)];
  saved.font = Small();
  saved.textColor = NSColor.secondaryLabelColor;
  [saved sizeToFit];
  const CGFloat sw = saved.frame.size.width, sh = saved.frame.size.height;
  saved.frame = NSMakeRect(kWidth - kMargin - sw, round((kFooter - 1 - sh) / 2), sw, sh);
  [root addSubview:saved];
  u.dot = [[NSImageView alloc] initWithFrame:NSMakeRect(kMargin, round((kFooter - 1 - 16) / 2), 16, 16)];
  u.dot.accessibilityElement = NO;
  [root addSubview:u.dot];
  u.status = [NSTextField labelWithString:@"X"];
  u.status.font = [NSFont systemFontOfSize:12];
  u.status.lineBreakMode = NSLineBreakByTruncatingTail;
  u.status.identifier = @"status";
  [u.status sizeToFit];
  const CGFloat th = u.status.frame.size.height;
  u.status.frame = NSMakeRect(kMargin + 20, round((kFooter - 1 - th) / 2), kWidth - 2 * kMargin - 20 - sw - 16, th);
  [root addSubview:u.status];

  BuildPage(true);  // finds out which remote is shown
  if (const Effect light = host->Prefs().keys[u.model].light; light != Effect::None) u.fx = light;
  Page p = BuildPage(false);
  w.title = Ns(PaneName(u.pane));
  t.selectedItemIdentifier = Ns(L"pane." + std::to_wstring(u.pane));
  ShowStatus();
  Take(p, false);
  w.initialFirstResponder = nil;
}

}  // namespace

// ---------------------------------------------------------------- Objective-C side
@implementation FLAction
- (void)run:(id)sender {
  if (!g_ui) return;
  const std::function<void()> f = self.what;  // the page may be gone before it returns
  if (f) f();
}
@end

@implementation FLSettingsWindow
- (void)sendEvent:(NSEvent*)e {
  if (g_ui && (FromRemote(e) || StillHeld(e))) return;
  const bool click = e.type == NSEventTypeLeftMouseDown, key = e.type == NSEventTypeKeyDown;
  if (g_ui && (click || key)) g_ui->keysLead = g_ui->byKeys = key;
  if (g_ui && click) PointAt(e.locationInWindow, true);
  [super sendEvent:e];
  if (g_ui && key) DemoTick();  // it may be somewhere else now
}
- (BOOL)performKeyEquivalent:(NSEvent*)e {
  if (g_ui && (FromRemote(e) || StillHeld(e))) return YES;
  if (!g_ui || g_ui->capture >= 0) return [super performKeyEquivalent:e];
  const NSEventModifierFlags m = e.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagOption | NSEventModifierFlagControl | NSEventModifierFlagShift);
  if (e.keyCode == 0x30 && (m & ~NSEventModifierFlagShift) == NSEventModifierFlagControl) {  // Ctrl+Tab: the next page
    ShowPane(g_ui->pane + (m & NSEventModifierFlagShift ? -1 : 1));
    return YES;
  }
  if (m == NSEventModifierFlagCommand) {
    if ([e.charactersIgnoringModifiers isEqual:@"w"]) {
      [self performClose:nil];
      return YES;
    }
    if ([e.charactersIgnoringModifiers isEqual:@","]) return YES;  // it is open
    if ([e.charactersIgnoringModifiers isEqual:@"q"]) {  // as our menu says; it only works by itself while that is open
      g_ui->host->Quit();
      return YES;
    }
  }
  return [super performKeyEquivalent:e];
}
// Esc ends an effect that was switched on here; the window stays. The app only hears that by itself once it may watch the
// keyboard.
- (void)cancelOperation:(id)sender {
  if (g_ui) g_ui->host->Escape();
}
- (void)keyDown:(NSEvent*)e {
  if (e.keyCode == 0x35) return [self cancelOperation:nil];
  [super keyDown:e];
}
@end

@implementation FLSettingsOwner
- (NSArray<NSToolbarItemIdentifier>*)toolbarAllowedItemIdentifiers:(NSToolbar*)t {
  NSMutableArray* a = [NSMutableArray array];
  for (int i = 0; i < PANE_COUNT; ++i) [a addObject:Ns(L"pane." + std::to_wstring(i))];
  return a;
}
- (NSArray<NSToolbarItemIdentifier>*)toolbarDefaultItemIdentifiers:(NSToolbar*)t {
  return [self toolbarAllowedItemIdentifiers:t];
}
- (NSArray<NSToolbarItemIdentifier>*)toolbarSelectableItemIdentifiers:(NSToolbar*)t {
  return [self toolbarAllowedItemIdentifiers:t];
}
- (NSToolbarItem*)toolbar:(NSToolbar*)t itemForItemIdentifier:(NSToolbarItemIdentifier)id willBeInsertedIntoToolbar:(BOOL)flag {
  NSToolbarItem* i = [[NSToolbarItem alloc] initWithItemIdentifier:id];
  const int p = [id substringFromIndex:5].intValue;
  i.label = Ns(PaneName(p));
  i.image = [NSImage imageWithSystemSymbolName:PaneSymbol(p) accessibilityDescription:i.label];
  i.target = self;
  i.action = @selector(pane:);
  i.tag = p;
  return i;
}
- (void)pane:(NSToolbarItem*)i {
  if (g_ui) ShowPane(int(i.tag));
}
// Another window has the keyboard now: a key that is pressed there is not meant for us.
- (void)windowDidResignKey:(NSNotification*)n {
  if (!g_ui) return;
  EndCapture();
  g_ui->mouseIn = g_ui->byKeys = false;
  DemoTick();
}
// Dragged by its title bar the window takes the pointer along, and nobody tells where it is then.
- (void)windowDidMove:(NSNotification*)n {
  if (!g_ui || !g_ui->window.visible) return;
  g_ui->mouse = NSEvent.mouseLocation;
  DemoTick();
}
- (void)windowWillClose:(NSNotification*)n {
  if (!g_ui) return;
  EndPreview();
  [g_ui->demoTimer invalidate];
  // Without the window neither Esc nor its button could end the effect any more.
  if (!g_ui->host->HearsKeys()) g_ui->host->Escape();
  Ui* u = g_ui;
  g_ui = nullptr;
  u->window.delegate = nil;
  [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:u->others];
  [NSNotificationCenter.defaultCenter removeObserver:u->scrolled];
  // macOS leaves an app without windows in front. Whoever was there before gets the keyboard back.
  if (NSApp.active && u->before && !u->before.terminated) {
    if (@available(macOS 14.0, *)) {
      [NSApp yieldActivationToApplication:u->before];
      [u->before activateFromApplication:NSRunningApplication.currentApplication options:0];
    } else {
      [u->before activateWithOptions:0];
    }
  }
  dispatch_async(dispatch_get_main_queue(), ^{
    Forget(u->page);  // only now: the window may be in the middle of a click
    delete u;
  });
}
@end

// ---------------------------------------------------------------- outside
const wchar_t* PermissionName(MacPermission p) {
  if (p == MacPermission::InputMonitoring) return Tr(L"Input Monitoring", L"Eingabeüberwachung");
  if (p == MacPermission::Accessibility) {
    if (@available(macOS 27.0, *)) return Tr(L"Device Control and Data Access", L"Gerätesteuerung und Datenzugriff");
    return Tr(L"Accessibility", L"Bedienungshilfen");
  }
  if (@available(macOS 15.0, *)) return Tr(L"Screen & System Audio Recording", L"Aufnahme von Bildschirm & Systemaudio");
  return Tr(L"Screen Recording", L"Bildschirmaufnahme");
}

// Does a button of a connected remote show it, or has it been tried?
bool WantsMagnifier(MacUiHost* host) {
  if (host->MagnifierMissing()) return true;
  const Settings& s = host->Prefs();
  for (Model m : {SPOTLIGHT_2, SPOTLIGHT_1}) {
    if (!host->RemoteConnected(m)) continue;
    const KeyPrefs& k = s.keys[m];
    if (k.light == Effect::Magnifier || (m == SPOTLIGHT_2 && k.second == Effect::Magnifier)) return true;
    for (int g = 0; g < (m == SPOTLIGHT_1 ? int(G_ACTION) : int(G_COUNT)); ++g)
      if (HoldEffect(k.act[g]) == Effect::Magnifier) return true;
  }
  return false;
}

NSAlert* SettingsResetQuestion() {
  NSAlert* a = [[NSAlert alloc] init];
  a.alertStyle = NSAlertStyleWarning;
  a.messageText = Ns(Tr(L"Go back to the factory settings?", L"Auf Werkseinstellungen zurücksetzen?"));
  a.informativeText = Ns(Tr(L"Your buttons, effects, colours, timer and vibration are lost. This cannot be undone.",
                            L"Deine Tasten, Effekte, Farben, der Timer und die Vibration gehen verloren. "
                            L"Das lässt sich nicht rückgängig machen."));
  NSButton* reset = [a addButtonWithTitle:Ns(Tr(L"Reset", L"Zurücksetzen"))];
  NSButton* cancel = [a addButtonWithTitle:Ns(Tr(L"Cancel", L"Abbrechen"))];
  reset.hasDestructiveAction = YES;
  reset.keyEquivalent = @"";  // Return must not do it
  cancel.keyEquivalent = @"\033";
  a.window.preventsApplicationTerminationWhenModal = NO;  // the Mac may be shut down while it is open
  return a;
}

void SettingsResetAnswer(NSModalResponse answer) {
  if (!g_ui || answer != NSAlertFirstButtonReturn) return;
  g_ui->host->ResetSettings();
  if (g_ui) Refresh();
}

NSSavePanel* SettingsFilePanel(bool save) {
  NSSavePanel* p = save ? [NSSavePanel savePanel] : [NSOpenPanel openPanel];
  p.message = Ns(save ? FileSaveTitle() : FileLoadTitle());
  p.preventsApplicationTerminationWhenModal = NO;
  if (save) p.nameFieldStringValue = Ns(FileProposal());
  return p;
}

NSAlert* SettingsFileChosen(bool save, NSURL* to) {
  if (!g_ui || !to.fileURL) return nil;
  const std::wstring file = Widen(to.fileSystemRepresentation);
  Settings s = g_ui->host->Prefs();
  const bool ok = save ? s.Export(file) : s.Import(file);
  if (ok && save) return nil;
  if (ok) {
    g_ui->host->ReplaceSettings(s);
    if (g_ui) Refresh();
  }
  const FileMessage m = save ? FileNotSaved() : ok ? FileLoaded() : FileNotLoaded();
  NSAlert* a = [[NSAlert alloc] init];
  a.alertStyle = m.good ? NSAlertStyleInformational : NSAlertStyleWarning;
  a.messageText = Ns(m.title);
  a.informativeText = Ns(m.text);
  a.window.preventsApplicationTerminationWhenModal = NO;
  return a;
}

NSRunningApplication* SettingsCameFrom() { return g_ui ? g_ui->before : nil; }

NSWindow* MakeSettingsWindow(MacUiHost* host) {
  if (!g_ui) MakeWindow(host);
  return g_ui->window;
}

void ShowSettingsWindow(MacUiHost* host) {
  NSRunningApplication* front = NSWorkspace.sharedWorkspace.frontmostApplication;
  const bool fresh = !g_ui;
  NSWindow* w = MakeSettingsWindow(host);
  CameFrom(front);
  if (fresh) {
    // On the screen with the pointer, a little above the middle.
    NSScreen* s = NSScreen.mainScreen;
    for (NSScreen* o in NSScreen.screens)
      if (NSMouseInRect(NSEvent.mouseLocation, o.frame, NO)) s = o;
    const NSRect v = s.visibleFrame;
    const NSSize z = w.frame.size;
    [w setFrameOrigin:NSMakePoint(round(NSMidX(v) - z.width / 2), round(std::max(v.origin.y, NSMinY(v) + (v.size.height - z.height) * 0.6)))];
  } else {
    Refresh();
  }
  // The user has just asked for it, in our menu or by starting the app once more.
  [NSApp activateIgnoringOtherApps:YES];
  [w makeKeyAndOrderFront:nil];
  [w orderFrontRegardless];
  Fit(false);
}

void RefreshSettingsWindow() {
  if (g_ui) Refresh();
}

void RepaintSettingsWindow() {
  if (!g_ui) return;
  for (const auto& f : g_ui->live) f();
  DemoTick();
}

void SettingsWindowPressed(const demo::What& w) {
  if (!g_ui) return;
  Ui& u = *g_ui;
  if (!u.remote || w.model != u.model) {  // not on show, and not to turn up later either
    u.told = demo::What();
    return;
  }
  u.told = u.demo = u.demoNext = w;
  u.demoStart = NowMs();
  u.toldUntil = u.demoStart + 3000;
  u.demoTold = true;
  ShowDemo();
  DemoTick();
}

bool SettingsWindowOpen() { return g_ui != nullptr; }

void CloseSettingsWindow() {
  if (!g_ui) return;
  if (NSWindow* sheet = g_ui->window.attachedSheet) [g_ui->window endSheet:sheet];
  [g_ui->window close];
}
