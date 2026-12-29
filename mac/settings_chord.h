// SPDX-License-Identifier: MIT
// macOS: an own key combination, from the keyboard into the settings and back into a text. The
// settings keep the virtual keys of Windows; CHORD_CTRL is the Command key here (see keys_mac.h).
#pragma once
#include "../src/settings.h"

#import <AppKit/AppKit.h>

enum class ChordResult {
  Waiting,     // only modifiers so far
  Ok,
  Cancel,      // Esc
  ControlKey,  // with ⌃, which Freelight cannot send
  Unknown,     // a key Freelight does not know
};
ChordResult ChordFromKey(uint16_t code, NSEventModifierFlags flags, uint16_t* chord);

// As in the menus of macOS: "⇧⌘F5". What is written here is what TranslateChord presses.
std::wstring MacChordName(uint16_t chord);
std::wstring MacModifiers(uint16_t chord);  // "⇧⌘"
std::wstring MacActionText(const KeyPrefs& k, Gesture g);
