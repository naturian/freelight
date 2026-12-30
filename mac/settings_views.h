// SPDX-License-Identifier: MIT
// The parts of the settings window that macOS has no control for: pictures of the effects and of the
// remote, the demo of a press, colours, the breathing circle, the field that waits for a key. Everything
// else in the window is a control of the system.
#pragma once
#include "../src/demo.h"
#include "settings_mac.h"

#import <AppKit/AppKit.h>

NSString* Ns(const std::wstring& t);
NSColor* Rgb(uint32_t rgb, CGFloat alpha = 1);
bool IsDark(NSAppearance* a);
bool IsDark(NSView* v);
NSTextField* Label(const std::wstring& text, NSFont* font, NSColor* color);
CGFloat Place(NSTextField* l, CGFloat x, CGFloat y, CGFloat w);  // its height

// demo::Says with the key as a Mac writes it.
std::wstring DemoSays(const demo::What& w, const Settings& s);
void MacKeys(std::vector<demo::Shape>& shapes, uint16_t chord);  // the names of keys as they are on a Mac
NSImage* DemoPicture(const demo::What& w, const Settings* s);  // for a menu, light or dark as that is

@interface FLFlipped : NSView  // from the top
@end

// A whole page. Tells where the pointer is, in the window.
@interface FLPage : FLFlipped
@property(nonatomic, copy) void (^pointer)(NSPoint p, BOOL inside);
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

// What an action does, as a small picture.
@interface FLPicture : FLFlipped
@property(nonatomic) MacUiHost* host;
@property(nonatomic) demo::What what;
@end

// What is shown of a press.
struct DemoShow {
  demo::What what;
  demo::Frame frame;
  bool told = false;  // a real one: the remote shows its real buttons
  float shake = 0;    // -1..1, while it vibrates
};

// The remote as seen from above. What is pressed lights up; a click chooses which button to set up. Below it the
// demo of a press: what it does, on a small screen.
@interface FLRemote : FLFlipped
@property(nonatomic) MacUiHost* host;
@property(nonatomic) Model model;
@property(nonatomic) int key;                    // the button whose settings are shown
@property(nonatomic, copy) void (^picked)(int key);
@property(nonatomic) DemoShow show;
@property(nonatomic, readonly) NSRect screen;    // where the small one is
- (void)look;                                    // has anything changed?
- (int)keyAt:(NSPoint)p;                         // -1 = none
- (int)pressAt:(NSPoint)p;                       // the press to show there, -1 = none
@end
extern const CGFloat kRemoteHeight;              // with the longest text

@interface FLBreath : FLFlipped
@property(nonatomic) double ms;  // into the exercise, < 0 = off
@end

// Tells when the mouse holds it, and moves in the steps of the Windows app.
@interface FLSlider : NSSlider
@property(nonatomic) int step;
@property(nonatomic, copy) void (^held)(BOOL down);
@end

// The menu must not be taken away while it is open.
@interface FLPopUp : NSPopUpButton <NSMenuDelegate>
@property(nonatomic, copy) void (^open)(BOOL open);
@property(nonatomic, copy) void (^lit)(NSMenuItem* item);  // the pointer or the keyboard is on it, nil = on none
@end

// Waits for a key combination.
@interface FLRecorder : NSView
@property(nonatomic, copy) void (^pressed)(uint16_t code, NSEventModifierFlags flags);
@property(nonatomic, copy) void (^left)(void);  // the keyboard is needed elsewhere
@end
