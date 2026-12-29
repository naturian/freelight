// SPDX-License-Identifier: MIT
#include "cursor_mac.h"

#import <AppKit/AppKit.h>
#include <dlfcn.h>

#include "../src/common.h"

// CGDisplayHideCursor only works for the program in front, which Freelight never is. The one known way
// around that is a private property of our connection to the window server, "SetsCursorInBackground";
// Synergy and others have used it for many years. It is looked up while running: should a macOS not
// have it any more, the pointer just stays visible.
//
// The window server counts how often the pointer was hidden, so there is always exactly one hide of
// ours or none. That count belongs to our connection and goes with it: nothing has to be repaired
// after a crash, unlike on Windows. (Apple does not promise that in writing.)
namespace maccursor {
namespace {
using Connection = int;
using MainConnection = Connection (*)();
using SetProperty = CGError (*)(Connection, Connection, CFStringRef, CFTypeRef);
using IsVisible = boolean_t (*)();

template <class F>
F Find(const char* name) {
  return reinterpret_cast<F>(dlsym(RTLD_DEFAULT, name));
}

bool hidden = false;
NSTimer* watch = nil;
double since = 0;
int again = 0;

bool AllowInBackground() {
  static const auto connection = Find<MainConnection>("CGSMainConnectionID");
  static const auto set = Find<SetProperty>("CGSSetConnectionProperty");
  if (!connection || !set) return false;
  const Connection c = connection();
  return c && set(c, c, CFSTR("SetsCursorInBackground"), kCFBooleanTrue) == kCGErrorSuccess;
}

// PowerPoint and Keynote hide and show the pointer as well, the Dock always shows it, and a change of
// the program in front may bring it back. So look now and then, and hide it once more if need be.
void Look() {
  // Public, but deprecated without a replacement, so it may be gone one day.
  static const auto visible = Find<IsVisible>("CGCursorIsVisible");
  if (!hidden || !visible || !visible()) return;
  ++again;
  CGDisplayShowCursor(kCGNullDirectDisplay);  // first, so that it stays one hide
  AllowInBackground();
  CGDisplayHideCursor(kCGNullDirectDisplay);
}

// Whatever becomes of the effect, nobody shall sit in front of a woken Mac without a pointer.
void WatchSleep() {
  static bool done = false;
  if (done) return;
  done = true;
  for (NSNotificationName n in @[ NSWorkspaceWillSleepNotification, NSWorkspaceScreensDidSleepNotification,
                                  NSWorkspaceSessionDidResignActiveNotification ])
    [NSWorkspace.sharedWorkspace.notificationCenter addObserverForName:n
                                                                object:nil
                                                                 queue:NSOperationQueue.mainQueue
                                                            usingBlock:^(NSNotification*) {
                                                              Restore();
                                                            }];
}
}  // namespace

bool Works() {
  static const bool works = AllowInBackground();
  return works;
}

void Hide() {
  if (hidden) return;
  static bool told = false;
  if (!Works()) {
    if (!told) Log("pointer: cannot be hidden on this macOS");
    told = true;
    return;
  }
  WatchSleep();
  AllowInBackground();
  if (CGDisplayHideCursor(kCGNullDirectDisplay) != kCGErrorSuccess) return;
  hidden = true;
  since = NowMs();
  again = 0;
  watch = [NSTimer timerWithTimeInterval:0.1 repeats:YES block:^(NSTimer*) { Look(); }];
  [NSRunLoop.mainRunLoop addTimer:watch forMode:NSRunLoopCommonModes];
}

void Restore() {
  if (!hidden) return;
  hidden = false;
  [watch invalidate];
  watch = nil;
  CGDisplayShowCursor(kCGNullDirectDisplay);
  Log("pointer: hidden for %.1f s, had come back %d times", (NowMs() - since) / 1000, again);
}
}  // namespace maccursor
