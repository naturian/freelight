// SPDX-License-Identifier: MIT
// Linux: an own key combination, from the keyboard into the settings and back into a text. The settings keep the virtual keys of
// Windows. What is chosen here is what KeyToPress (linux/keys_linux.h) presses.
#pragma once
#include <QtGui/QKeyEvent>

#include "../src/settings.h"

enum class ChordResult {
  Waiting,   // only modifiers so far
  Ok,
  Cancel,    // Esc
  SuperKey,  // with the Windows key, which Freelight cannot send
  Unknown,   // a key Freelight does not know
};
// code: as in linux/input-event-codes.h, key: what Qt makes of it (the number pad depends on Num Lock).
ChordResult ChordFromKey(uint16_t code, int key, Qt::KeyboardModifiers mods, bool altGr, uint16_t* chord);
// X11 and Wayland both count from 8. 0: not known.
inline uint16_t KeyCode(const QKeyEvent& e) { return e.nativeScanCode() > 8 ? uint16_t(e.nativeScanCode() - 8) : uint16_t(0); }

std::wstring LinuxChordName(uint16_t chord);     // "Strg + Umschalt + F5", signs as the keyboard layout has them
std::wstring LinuxModifiers(uint16_t chord);     // "Strg + "
std::wstring LinuxActionText(const KeyPrefs& k, Gesture g);
