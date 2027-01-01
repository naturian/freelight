// SPDX-License-Identifier: MIT
#include "platform_mac.h"

#import <ApplicationServices/ApplicationServices.h>
#include <IOKit/hidsystem/IOLLEvent.h>

#include <unistd.h>

#include <ctime>

#include "cursor_mac.h"
#include "layout_mac.h"

namespace {
CGPoint Pointer() {
  CGEventRef e = CGEventCreate(nullptr);
  const CGPoint p = e ? CGEventGetLocation(e) : CGPointZero;
  if (e) CFRelease(e);
  return p;
}

std::vector<DisplayBox> Displays() {
  std::vector<DisplayBox> out;
  for (NSScreen* s in NSScreen.screens) {
    const auto id = CGDirectDisplayID([s.deviceDescription[@"NSScreenNumber"] unsignedIntValue]);
    const CGRect r = CGDisplayBounds(id);  // from the top, unlike NSScreen.frame
    DisplayBox b;
    b.x = r.origin.x, b.y = r.origin.y, b.w = r.size.width, b.h = r.size.height;
    b.notch = s.safeAreaInsets.top;
    b.builtin = CGDisplayIsBuiltin(id);
    b.main = CGDisplayIsMain(id);
    b.mirrored = CGDisplayIsInMirrorSet(id);
    out.push_back(b);
  }
  return out;
}

// Whose windows count. Asking macOS takes a millisecond for each program, which would cost the circle a frame, so
// it is remembered until that program starts, ends or comes to the front (it may only then get its icon in the Dock).
struct Program {
  bool regular = false, shows = false;
};
Program ProgramOf(pid_t pid) {
  static std::map<pid_t, Program> known;
  static bool watching = false;
  if (!watching) {
    watching = true;
    for (NSNotificationName n in @[ NSWorkspaceDidLaunchApplicationNotification, NSWorkspaceDidTerminateApplicationNotification,
                                    NSWorkspaceDidActivateApplicationNotification ])
      [NSWorkspace.sharedWorkspace.notificationCenter
          addObserverForName:n
                      object:nil
                       queue:nil
                  usingBlock:^(NSNotification* note) {
                    known.erase([note.userInfo[NSWorkspaceApplicationKey] processIdentifier]);
                  }];
  }
  const auto it = known.find(pid);
  if (it != known.end()) return it->second;
  Program p;
  if (NSRunningApplication* app = [NSRunningApplication runningApplicationWithProcessIdentifier:pid]) {
    p.regular = app.activationPolicy == NSApplicationActivationPolicyRegular;
    const ShowApp which = ShowAppOf(app.bundleIdentifier.UTF8String ?: "");
    p.shows = which == ShowApp::PowerPoint || which == ShowApp::Keynote;
  }
  return known[pid] = p;
}

double Get(NSDictionary* d, CFStringRef key) { return [d[(__bridge NSString*)key] doubleValue]; }

// Names of windows would need "Screen Recording"; owner, place and layer do not.
std::vector<WindowBox> Windows() {
  std::vector<WindowBox> out;
  NSArray* list = CFBridgingRelease(CGWindowListCopyWindowInfo(
      kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
  for (NSDictionary* d in list) {
    CGRect r{};
    if (!CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)d[(__bridge NSString*)kCGWindowBounds], &r)) continue;
    WindowBox w;
    w.x = r.origin.x, w.y = r.origin.y, w.w = r.size.width, w.h = r.size.height;
    w.layer = int(Get(d, kCGWindowLayer));
    w.alpha = Get(d, kCGWindowAlpha);
    w.pid = int(Get(d, kCGWindowOwnerPID));
    w.own = w.pid == getpid();
    if (w.layer == CGWindowLevelForKey(kCGMainMenuWindowLevelKey) &&
        [d[(__bridge NSString*)kCGWindowOwnerName] isEqual:@"Window Server"]) {
      w.menuBar = true;
    } else {
      const Program p = ProgramOf(w.pid);
      w.program = p.regular;
      w.shows = p.shows;
    }
    out.push_back(w);
  }
  return out;
}
}  // namespace

MacPlatform::MacPlatform() {
  overlay_.hidePointer = [](bool hide) { hide ? maccursor::Hide() : maccursor::Restore(); };
  overlay_.lookAround = [](std::vector<WindowBox>* windows, std::vector<DisplayBox>* screens) { *windows = Windows(), *screens = Displays(); };
  source_ = CGEventSourceCreate(kCGEventSourceStateHIDSystemState);
  if (!source_) return;
  CGEventSourceSetUserData(source_, int64_t(FREELIGHT_KEY));  // the event tap leaves them out
  // Else macOS ignores the real mouse, that is the remote, for a quarter of a second each time.
  CGEventSourceSetLocalEventsSuppressionInterval(source_, 0);
}

MacPlatform::~MacPlatform() {
  if (timer_) dispatch_source_cancel(timer_);
  if (source_) CFRelease(source_);
}

// -------------------------------------------------------------------------- time
int MacPlatform::LocalMinutes() const {
  const time_t now = time(nullptr);
  tm t{};
  localtime_r(&now, &t);
  return t.tm_hour * 60 + t.tm_min;
}

void MacPlatform::StartTimer(TimerId id, int ms) {
  timers_.Start(id, ms, Now());
  ArmTimers();
}

void MacPlatform::StopTimer(TimerId id) { timers_.Stop(id); }  // the wake-up finds nothing to do

// One timer of the system for all of ours, always for the next one. The main queue also runs while
// a menu is open.
void MacPlatform::ArmTimers() {
  const double due = timers_.NextDue();
  if (due < 0) return;
  if (!timer_) {
    timer_ = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, DISPATCH_TIMER_STRICT, dispatch_get_main_queue());
    dispatch_source_set_event_handler(timer_, ^{
      OnTimers();
    });
    dispatch_activate(timer_);
  }
  const double wait = std::max(due - Now(), 0.);
  dispatch_source_set_timer(timer_, dispatch_time(DISPATCH_TIME_NOW, int64_t(wait * 1e6)), DISPATCH_TIME_FOREVER, 0);
}

void MacPlatform::OnTimers() {
  // Its clock is not quite ours: what is not due by Now() waits for the next round.
  const double now = Now();
  TimerId id;
  while (timers_.TakeDue(now, &id))
    if (onTimer_) onTimer_(id);
  ArmTimers();
}

// -------------------------------------------------------------------------- keys and mouse
bool MacPlatform::MaySend() { return AXIsProcessTrusted() || CGPreflightPostEventAccess(); }

bool MacPlatform::Ready() {
  if (CanSend()) return true;
  if (!told_) {
    told_ = true;
    Log("platform: cannot send keys and clicks without the permission Accessibility");
    Notify(Tr(L"Freelight may not press keys", L"Freelight darf keine Tasten drücken"),
           Tr(L"Its menu at the top of the screen shows what to allow.",
              L"Was zu erlauben ist, steht in seinem Menü oben am Bildschirm."));
  }
  return false;
}

void MacPlatform::PostKey(uint16_t code, CGEventFlags flags, char letter) {
  for (const bool down : {true, false}) {
    CGEventRef e = CGEventCreateKeyboardEvent(source_, code, down);
    if (!e) return;
    // The arrows carry marks of their own. Modifiers that the user holds do not belong to it.
    CGEventSetFlags(e, (CGEventGetFlags(e) & (kCGEventFlagMaskNumericPad | kCGEventFlagMaskSecondaryFn)) | flags);
    if (letter) {  // so that it is this letter, whatever the layout makes of the key
      const UniChar c = UniChar(flags & kCGEventFlagMaskShift ? letter : tolower(letter));
      CGEventKeyboardSetUnicodeString(e, 1, &c);
    }
    Post(e);
    CFRelease(e);
  }
}

// Volume and play are no usual keys but events of the system.
void MacPlatform::PostMedia(int type) {
  for (const bool down : {true, false}) {
    NSEvent* n = [NSEvent otherEventWithType:NSEventTypeSystemDefined
                                    location:NSZeroPoint
                               modifierFlags:down ? 0xA00 : 0xB00
                                   timestamp:0
                                windowNumber:0
                                     context:nil
                                     subtype:NX_SUBTYPE_AUX_CONTROL_BUTTONS
                                       data1:type << 16 | (down ? 0xA : 0xB) << 8
                                       data2:-1];
    if (CGEventRef e = n.CGEvent) Post(e);
  }
}

void MacPlatform::SendChord(uint16_t chord) {
  Send(chord, ShowAppOf(NSWorkspace.sharedWorkspace.frontmostApplication.bundleIdentifier.UTF8String ?: ""));
}
void MacPlatform::SendOwnKey(uint16_t chord) { Send(chord, ShowApp::Other); }

void MacPlatform::Send(uint16_t chord, ShowApp front) {
  const uint16_t vk = chord & 0xFF;
  if (!vk || !Ready()) return;
  const MacKey k = TranslateChord(chord, front);
  CGEventFlags flags = (k.command ? kCGEventFlagMaskCommand : 0) | (k.option ? kCGEventFlagMaskAlternate : 0) |
                       (k.shift ? kCGEventFlagMaskShift : 0);
  switch (k.kind) {
    case MacKey::None: Log("platform: a Mac has no key %02X", vk); return;
    case MacKey::Media: PostMedia(k.code); break;
    case MacKey::Code: PostKey(k.code, flags, 0); break;
    case MacKey::Letter: {
      const LetterKey l = FindLetter(char(k.code));
      if (!l.found) {
        Log("platform: this keyboard layout has no key %02X", vk);
        return;
      }
      if (l.shift) flags |= kCGEventFlagMaskShift;
      // With Cmd the program looks at the key itself: leave the text to the system.
      PostKey(l.code, flags, k.command || k.option ? 0 : char(k.code));
      break;
    }
  }
  dispatch_async(dispatch_get_main_queue(), ^{
    if (!sentKey_) return;
    sentKey_(vk, true);
    if (sentKey_) sentKey_(vk, false);
  });
}

void MacPlatform::Came(const PointerReport& p) {
  const PointerReport copy = p;
  dispatch_async(dispatch_get_main_queue(), ^{
    if (sentPointer_) sentPointer_(copy);
  });
}

void MacPlatform::PostMouse(CGEventType type, CGPoint at, int clicks, int dx, int dy) {
  CGEventRef e = CGEventCreateMouseEvent(source_, type, at, kCGMouseButtonLeft);
  if (!e) return;
  CGEventSetFlags(e, 0);  // no Ctrl+click because of a key that happens to be held
  CGEventSetIntegerValueField(e, kCGMouseEventClickState, clicks);
  CGEventSetIntegerValueField(e, kCGMouseEventDeltaX, dx);
  CGEventSetIntegerValueField(e, kCGMouseEventDeltaY, dy);
  Post(e);
  CFRelease(e);
}

void MacPlatform::MouseClick() {
  if (!Ready()) return;
  // macOS leaves it to the sender to say that this is the second click of a double click.
  const CGPoint at = Pointer();
  const bool again = Now() - clickedAt_ < NSEvent.doubleClickInterval * 1000 && std::abs(at.x - clickAt_.x) < 5 &&
                     std::abs(at.y - clickAt_.y) < 5;
  clicks_ = again ? clicks_ + 1 : 1;
  clickedAt_ = Now();
  clickAt_ = at;
  PostMouse(kCGEventLeftMouseDown, at, clicks_);
  PostMouse(kCGEventLeftMouseUp, at, clicks_);
  PointerReport down, up;
  down.leftDown = up.leftUp = true;
  Came(down);
  Came(up);
}

void MacPlatform::MouseButton(bool down) {
  if (down == held_ || (down && !Ready())) return;
  held_ = down;
  if (down) guard::Button(true);
  // Our own moves may not have arrived yet, so let go where the last one went.
  const CGPoint at = !down && Now() - movedAt_ < 100 ? movedTo_ : Pointer();
  if (source_) PostMouse(down ? kCGEventLeftMouseDown : kCGEventLeftMouseUp, at, 1);
  if (!down) guard::Button(false);
  PointerReport p;
  (down ? p.leftDown : p.leftUp) = true;
  Came(p);
}

void MacPlatform::ReleaseMouse() {
  if (held_) MouseButton(false);
}

// It comes back too, but the engine does nothing with the motion of others: not worth telling.
void MacPlatform::MouseMove(int dx, int dy) {
  if (!Ready()) return;
  const CGPoint from = Now() - movedAt_ < 100 ? movedTo_ : Pointer();
  double x = from.x + dx, y = from.y + dy;
  ClampToScreens(Displays(), &x, &y);
  movedTo_ = CGPointMake(x, y);
  movedAt_ = Now();
  // While a button is down programs only listen to drags.
  PostMouse(held_ ? kCGEventLeftMouseDragged : kCGEventMouseMoved, movedTo_, held_ ? 1 : 0, dx, dy);
}

void MacPlatform::MouseWheel(int steps) {
  if (!Ready()) return;
  // Three lines, about what a notch of a wheel moves on Windows. (Whether that feels right has
  // to be tried. "Natural" scrolling should not turn it round: that is done by the mouse driver.)
  CGEventRef e = CGEventCreateScrollWheelEvent(source_, kCGScrollEventUnitLine, 1, steps * 3);
  if (!e) return;
  CGEventSetFlags(e, 0);
  Post(e);
  CFRelease(e);
  PointerReport p;
  p.wheel = true;
  Came(p);
}

// -------------------------------------------------------------------------- presentation, pointer
void MacPlatform::Look(std::vector<WindowBox>* windows, std::vector<DisplayBox>* screens, int* front) const {
  *windows = Windows();
  *screens = Displays();
  *front = NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier;
}

ShowState MacPlatform::Show() const {
  std::vector<WindowBox> windows;
  std::vector<DisplayBox> screens;
  int front = 0;
  Look(&windows, &screens, &front);
  return FindShow(windows, screens, front);
}

// Without the names of windows PowerPoint or Keynote being edited in full screen looks like a show.
bool MacPlatform::PresentationRunning() { return Show().running; }
bool MacPlatform::ShowOpen() { return Show().open; }
bool MacPlatform::ShowInFront() { return Show().inFront; }
bool MacPlatform::ScreenFilled() { return Show().filled; }

bool MacPlatform::CanPan() {
  std::vector<WindowBox> windows;
  std::vector<DisplayBox> screens;
  int front = 0;
  Look(&windows, &screens, &front);
  const CGPoint at = Pointer();
  return !OnShow(windows, screens, at.x, at.y);
}

void MacPlatform::Recenter() {
  const std::vector<DisplayBox> screens = Displays();
  const int i = Show().screen;
  CGRect r = CGDisplayBounds(CGMainDisplayID());
  if (i >= 0 && size_t(i) < screens.size()) {
    const DisplayBox& s = screens[size_t(i)];
    r = CGRectMake(s.x, s.y, s.w, s.h);
  }
  CGWarpMouseCursorPosition(CGPointMake(CGRectGetMidX(r), CGRectGetMidY(r)));
  // Otherwise the pointer would not follow the remote for the next quarter of a second.
  CGAssociateMouseAndMouseCursorPosition(true);
  movedAt_ = -1e9;
}

// An effect that starts where the pointer is, but that is in the presenter view: the audience would not see it.
void MacPlatform::IntoShow() {
  std::vector<WindowBox> windows;
  std::vector<DisplayBox> screens;
  int front = 0;
  Look(&windows, &screens, &front);
  const int show = FindShow(windows, screens, front).screen, view = PresenterWindow(windows, screens, show);
  if (view < 0) return;
  const CGPoint p = Pointer();
  const WindowBox& w = windows[size_t(view)];
  if (DisplayAt(screens, p.x, p.y) != DisplayAt(screens, w.x + w.w / 2, w.y + w.h / 2)) return;
  double x = p.x, y = p.y;
  if (!overlay_.InShow(&x, &y)) return Recenter();
  CGWarpMouseCursorPosition(CGPointMake(x, y));
  CGAssociateMouseAndMouseCursorPosition(true);
  movedAt_ = -1e9;
}

// macOS cannot keep it there, so it is put back. The overlay does not even show it elsewhere in between.
void MacPlatform::KeepInShow(bool on) {
  if (!on) {
    boxed_ = false;
    box_ = DisplayBox();
    overlay_.KeepIn(0, 0, 0, 0);
    return;
  }
  if (!std::exchange(boxed_, true)) {
    const std::vector<DisplayBox> screens = Displays();
    const int i = screens.size() > 1 ? Show().screen : -1;
    if (i < 0 || size_t(i) >= screens.size()) return;
    box_ = screens[size_t(i)];
    overlay_.KeepIn(box_.x, box_.y, box_.w, box_.h);
    const CGPoint p = Pointer();
    if (DisplayAt(screens, p.x, p.y) != i) Recenter();
  }
  if (box_.w <= 0) return;
  const CGPoint p = Pointer();
  const CGPoint to = CGPointMake(Clamp(double(p.x), box_.x, box_.x + box_.w - 1), Clamp(double(p.y), box_.y, box_.y + box_.h - 1));
  if (std::abs(p.x - to.x) < 1 && std::abs(p.y - to.y) < 1) return;
  CGWarpMouseCursorPosition(to);
  CGAssociateMouseAndMouseCursorPosition(true);
  movedAt_ = -1e9;
}

// -------------------------------------------------------------------------- screen
// Only with a second screen, and never on one the audience sees.
void MacPlatform::ShowClock(const ClockView& v) {
  const std::vector<DisplayBox> screens = Displays();
  const int at = screens.size() < 2 ? -1 : ClockScreen(Windows(), screens);
  NSArray<NSScreen*>* all = NSScreen.screens;
  if (at < 0 || size_t(at) >= all.count) return clock_.Hide();
  clock_.Show(all[size_t(at)], v);
}

bool MacPlatform::AnimationsOn() { return !NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion; }
