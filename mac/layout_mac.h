// SPDX-License-Identifier: MIT
// macOS: where a letter is on the keyboard layout in use. Main thread only.
#pragma once
#include <cstdint>

struct LetterKey {
  bool found = false;
  uint16_t code = 0;
  bool shift = false;  // only with Shift (the digits on a French keyboard)
};
LetterKey FindLetter(char c);  // 'A'..'Z', '0'..'9'
void LayoutChanged();          // forgets what it knows (happens by itself when the user switches)
