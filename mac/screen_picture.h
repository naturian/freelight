// SPDX-License-Identifier: MIT
// Pictures of a screen for the magnifier, without the effects of Freelight in it. They only
// ever live in memory, and only as long as the lens is shown. Main thread only.
//
// Stills, not a stream, unless the user wants it live, as on Windows: slides stand still most of the time, and the engine asks for a
// new picture whenever the slide may have changed (RefreshLens). A stream would keep the GPU and the
// recording mark in the menu bar on all the time, and takes no less time to begin.
#pragma once
#import <AppKit/AppKit.h>

#include "../src/slide_watch.h"
#include "overlay_layers.h"

namespace screenpicture {
bool MayRecord();  // the permission "Screen Recording". Never asks the user for it.

// Looks up the screens ahead of time, which would otherwise delay the first lens.
void Prepare();
bool Prepared();  // it was done, or cannot be done
void Forget();    // the screens are others now

struct Order {
  NSScreen* screen = nil;
  std::vector<InkPiece> ink;  // is drawn into it: the ink belongs to the slide, as on Windows
  std::vector<uint32_t> own;  // windows of ours that shall be in it (settings)
  uint32_t effects = 0;       // the window of the effects if it shows, for macOS 12 and 13
};
// Only with the permission: else macOS would ask the user in the middle of a talk. done comes once, on
// the main thread and never before this returns, with an IOSurface of the size of the screen in
// pixels, or nil.
void Take(const Order& order, void (^done)(id surface));

// Live, from macOS 14 on: frame comes on the main thread whenever something on the screen has changed, until Unfollow or the next
// Follow. If it does not work it never comes, and the stills go on. The ink is not in it.
void Follow(const Order& order, void (^frame)(id surface));
void Unfollow();
bool Following();

// For the tests, which must not look at the screen: takes the place of Take, and of the permission.
extern void (*standIn)(const Order& order, void (^done)(id surface));

// The brightness of a part of such a surface, for LookForSlide. In fractions from the upper left corner; `wide` pixels across at most.
// Takes a while: not on the main thread.
slide::Gray Brightness(id surface, const SlideRect& part, int wide);

// The part that needs no permission: a surface with this image and the ink on it.
id Compose(CGImageRef image, const std::vector<InkPiece>& ink);
// The same with a frame of Follow. Takes a while on a large screen: not on the main thread.
id Compose(id surface, const std::vector<InkPiece>& ink);
}  // namespace screenpicture
