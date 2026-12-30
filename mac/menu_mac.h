// SPDX-License-Identifier: MIT
// The menu of the item in the menu bar: what the tray menu of the Windows app offers, and what macOS
// still has to allow.
#pragma once
#include "settings_mac.h"

#import <AppKit/AppKit.h>

void FillMenu(NSMenu* menu, MacUiHost* host);  // in menuNeedsUpdate:, every time it opens

// The icon of the app for the menu bar: the round light with the "next" arrow, in one colour.
NSImage* MenuBarIcon();
