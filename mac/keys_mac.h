// SPDX-License-Identifier: MIT
// macOS: which key is which. The app thinks in the virtual keys of Windows (settings.ini stores
// them); here they become keys of a Mac and back. Plain C++ without any call to the system.
#pragma once
#include "../src/engine.h"
#include "../src/report.h"  // SourceOf, UsageToVk

// Programs that show slides and want keys of their own.
enum class ShowApp { Other = 0, PowerPoint, Keynote, Browser };
ShowApp ShowAppOf(const std::string& bundleId);

// A key code of macOS, as far as the engine looks at it (B and W depend on the layout and are
// looked up in layout_mac.mm). 0 = not of interest.
uint16_t KeyCodeToVk(uint16_t code);

// What to press on a Mac for a virtual key with CHORD_* modifiers. PowerPoint, Keynote and the browsers get their
// own shortcut instead of F5; ShowApp::Other: exactly this key, as for an own key of the user.
struct MacKey {
  enum Kind { None = 0, Code, Letter, Media } kind = None;
  uint16_t code = 0;  // a key code; for Letter the character (also + , - .), for Media a NX_KEYTYPE_*
  bool command = false, option = false, shift = false;
};
MacKey TranslateChord(uint16_t chord, ShowApp front);
