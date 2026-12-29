// SPDX-License-Identifier: MIT
// Calls back once per refresh of a screen, on the main thread: CADisplayLink from macOS 14 on,
// CVDisplayLink before.
#pragma once
#import <AppKit/AppKit.h>

@interface FLTicker : NSObject
- (instancetype)initWithBlock:(void (^)(void))block;
- (void)start:(NSScreen*)screen;     // also to change the screen
- (void)startOld:(NSScreen*)screen;  // the way before macOS 14 (called by start, and by the test)
- (void)stop;                        // no call comes after this
@end
