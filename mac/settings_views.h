// SPDX-License-Identifier: MIT
// The parts of the settings window that macOS has no control for: pictures of the effects and of the
// remote, colours, the breathing circle, the field that waits for a key. Everything else in the window
// is a control of the system.
#pragma once
#include "settings_mac.h"

#import <AppKit/AppKit.h>

NSString* Ns(const std::wstring& t);
NSColor* Rgb(uint32_t rgb, CGFloat alpha = 1);
bool IsDark(NSView* v);

@interface FLFlipped : NSView  // from the top
@end

// The rounded box behind related settings, with lines between its rows.
@interface FLGroup : FLFlipped
- (void)lineAt:(CGFloat)y;
@end

// One effect to choose: a small picture of what it does to a slide, and its name.
@interface FLTile : NSButton
@property(nonatomic) Effect effect;
@property(nonatomic) uint32_t laser, pen;  // their colours
@end

@interface FLSwatch : NSButton
@property(nonatomic) uint32_t rgb;
@end

// The remote as seen from above. What is pressed lights up; a click chooses which button to set up.
@interface FLRemote : FLFlipped
@property(nonatomic) MacUiHost* host;
@property(nonatomic) Model model;
@property(nonatomic) int key;                    // the button whose settings are shown
@property(nonatomic, copy) void (^picked)(int key);
- (void)look;                                    // has anything changed?
- (int)keyAt:(NSPoint)p;                         // -1 = none
@end

@interface FLBreath : FLFlipped
@property(nonatomic) double ms;  // into the exercise, < 0 = off
@end

// Tells when the mouse holds it, moves in the steps of the Windows app, and reads its value out.
@interface FLSlider : NSSlider
@property(nonatomic) int step;
@property(nonatomic, copy) void (^held)(BOOL down);
@property(nonatomic, copy) NSString* (^text)(int value);
@end

// The menu must not be taken away while it is open.
@interface FLPopUp : NSPopUpButton <NSMenuDelegate>
@property(nonatomic, copy) void (^open)(BOOL open);
@end

// Waits for a key combination.
@interface FLRecorder : NSView
@property(nonatomic, copy) void (^pressed)(uint16_t code, NSEventModifierFlags flags);
@property(nonatomic, copy) void (^left)(void);  // the keyboard is needed elsewhere
@end
