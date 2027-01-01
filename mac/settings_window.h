// SPDX-License-Identifier: MIT
// Parts of the settings window for the tests: the window without showing it.
#pragma once
#include "settings_mac.h"

#import <AppKit/AppKit.h>

NSWindow* MakeSettingsWindow(MacUiHost* host);  // the one that is there, or a new one that is not on the screen
NSRunningApplication* SettingsCameFrom();       // gets the keyboard back when the window closes
NSAlert* SettingsResetQuestion();
void SettingsResetAnswer(NSModalResponse answer);
NSSavePanel* SettingsFilePanel(bool save);         // save, or open
NSAlert* SettingsFileChosen(bool save, NSURL* to);  // does it. What to say then, or nil
