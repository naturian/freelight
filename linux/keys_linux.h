// SPDX-License-Identifier: MIT
// Linux: which key is which. The app thinks in the virtual keys of Windows (settings.ini stores them);
// here they become the key codes of the kernel (KEY_* in linux/input-event-codes.h) and back. Plain C++
// without any call to the system.
#pragma once
#include "../src/engine.h"

constexpr char kOurKeyboard[] = "Freelight keyboard";  // the name of the device we send keys with

// Programs that show slides and want keys of their own. LibreOffice Impress and the PDF viewer of GNOME
// know F5 and Shift+F5 as on Windows, so they are "Other".
enum class ShowApp { Other = 0, Browser, GoogleSlides, Okular };
// app: the class of its window on X11 or its "app id" on Wayland; title: of the window, may be empty.
// Whoever cannot see the window in front (GNOME on Wayland) passes nothing and gets Other.
ShowApp ShowAppOf(const std::string& app, const std::string& title);

// Where a character is on the keyboard layout in use, see layout_linux.h.
struct KeySpot {
  bool found = false;
  uint16_t code = 0;
  bool shift = false;  // only with Shift (the digits on a French keyboard)
};
using FindKey = std::function<KeySpot(char)>;

// A key code, as far as the engine looks at it (Source::Other): Esc, what pages, B and W. 0 = not of
// interest. For whoever hears the keys of all devices: ask this first and forget the rest. find is asked for
// every key that is typed, so pass Find of a KeyLayout that is kept, not FindLetter.
uint16_t CodeToVk(uint16_t code, const FindKey& find);

// What to press on Linux for a virtual key with CHORD_* modifiers. Some programs get their own shortcut
// instead of F5; ShowApp::Other: exactly this key, as for an own key of the user.
struct LinuxKey {
  enum Kind { None = 0, Code, Letter } kind = None;
  uint16_t code = 0;  // a key code; for Letter the character (also + , - .)
  bool ctrl = false, alt = false, shift = false;
};
LinuxKey TranslateChord(uint16_t chord, ShowApp front);

// The same with the letter looked up: ready to be pressed. Kind None: there is no such key.
LinuxKey KeyToPress(uint16_t chord, ShowApp front, const FindKey& find);
