// SPDX-License-Identifier: MIT
// Parts of the settings window for the tests: the window without showing it.
#pragma once
#include "settings_mac.h"

#import <AppKit/AppKit.h>

NSWindow* MakeSettingsWindow(MacUiHost* host);  // the one that is there, or a new one that is not on the screen
NSAlert* SettingsResetQuestion();
void SettingsResetAnswer(NSModalResponse answer);
