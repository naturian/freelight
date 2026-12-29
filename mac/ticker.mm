// SPDX-License-Identifier: MIT
#import "ticker.h"

#import <CoreVideo/CoreVideo.h>
#import <QuartzCore/QuartzCore.h>

#include <algorithm>
#include <atomic>

@implementation FLTicker {
  void (^block_)(void);
  id link_;  // CADisplayLink. It holds on to us until it is invalidated.
  CVDisplayLinkRef old_;
  std::atomic<bool> queued_;  // a call is waiting for the main thread
}

- (instancetype)initWithBlock:(void (^)(void))block {
  if ((self = [super init])) block_ = block;
  return self;
}

- (void)dealloc {
  [self stop];
}

- (void)start:(NSScreen*)screen {
  if (@available(macOS 14.0, *)) {
    [self stop];
    CADisplayLink* link = [screen displayLinkWithTarget:self selector:@selector(tick)];
    // ProMotion screens slow down by themselves if nobody asks for more.
    const float hz = float(std::max<NSInteger>(screen.maximumFramesPerSecond, 60));
    link.preferredFrameRateRange = CAFrameRateRangeMake(60, hz, hz);
    [link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];  // also while a menu is open
    link_ = link;
  } else {
    [self startOld:screen];
  }
}

- (void)tick {
  if (link_ || old_) block_();
}

// CVDisplayLink is deprecated since macOS 15, which has the other one.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static CVReturn OldTick(CVDisplayLinkRef, const CVTimeStamp*, const CVTimeStamp*, CVOptionFlags, CVOptionFlags*,
                        void* ctx) {
  FLTicker* t = (__bridge FLTicker*)ctx;  // alive: stop waits for this function
  if (!t->queued_.exchange(true)) {       // a busy main thread must not find a pile of them
    __weak FLTicker* weak = t;
    dispatch_async(dispatch_get_main_queue(), ^{
      FLTicker* self = weak;
      if (!self) return;
      self->queued_ = false;
      [self tick];
    });
  }
  return kCVReturnSuccess;
}

- (void)startOld:(NSScreen*)screen {
  [self stop];
  const auto display = CGDirectDisplayID([screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue]);
  if (CVDisplayLinkCreateWithCGDisplay(display, &old_) != kCVReturnSuccess) {
    old_ = nullptr;
    return;
  }
  CVDisplayLinkSetOutputCallback(old_, OldTick, (__bridge void*)self);
  CVDisplayLinkStart(old_);
}

- (void)stop {
  if (@available(macOS 14.0, *)) [static_cast<CADisplayLink*>(link_) invalidate];
  link_ = nil;
  if (old_) {
    CVDisplayLinkStop(old_);
    CVDisplayLinkRelease(old_);
    old_ = nullptr;
  }
}
#pragma clang diagnostic pop
@end
