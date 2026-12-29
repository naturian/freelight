// SPDX-License-Identifier: MIT
// macOS: where a letter is on the keyboard layout in use. Main thread only.
#pragma once
#include <cstdint>
#include <string>

struct LetterKey {
  bool found = false;
  uint16_t code = 0;
  bool shift = false;  // only with Shift (the digits on a French keyboard)
};
LetterKey FindLetter(char c);  // 'A'..'Z', '0'..'9', and signs
std::wstring KeyLabel(uint16_t code);  // what is printed on this key, as far as the layout tells; or empty
void LayoutChanged();          // forgets what it knows (happens by itself when the user switches)
