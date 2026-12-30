// SPDX-License-Identifier: MIT
// Linux: where a letter is on the keyboard layout in use. What we send are keys, not letters: the layout
// of the desktop decides what they type. So the desktop is asked for it: on Wayland every program is
// told the layout of the keyboard, on X11 the server knows it. Works the same on GNOME, KDE and the rest.
#pragma once
#include <memory>

#include "keys_linux.h"

struct xkb_keymap;

class KeyLayout {
 public:
  KeyLayout() = default;  // knows nothing
  // As the desktop hands it over: the text of an XKB keymap. group: which of its layouts is in use, -1 =
  // not known.
  static KeyLayout FromText(const std::string& keymap, int group = -1);
  // Layouts by name, as in "de" or "us,ru". Empty: from XKB_DEFAULT_LAYOUT, or American.
  static KeyLayout FromNames(const std::string& layout, const std::string& variant = "", int group = -1);
  // Asks Wayland, then X11. Knows nothing if neither answers.
  static KeyLayout OfSession();

  explicit operator bool() const { return bool(map_); }
  const std::string& Name() const { return name_; }  // of the layout looked at first, for the log
  // 'A'..'Z', '0'..'9', and signs. First on the layout in use, then on the others: with Greek or Russian the
  // programs take the Latin one for their shortcuts, too.
  KeySpot Find(char c) const;
  std::wstring Label(uint16_t code) const;  // what is printed on this key if it types something, else empty

 private:
  static KeyLayout From(xkb_keymap* map, int group);
  std::shared_ptr<xkb_keymap> map_;
  int group_ = -1;
  std::string name_;
};

// The same for the layout of this session, which is asked for again when the last answer is a few
// seconds old. If nobody tells, the place on an American keyboard. One thread only.
KeySpot FindLetter(char c);
std::wstring KeyLabel(uint16_t code);
// Which of several layouts is in use, if the front end knows it better (KDE: org.kde.keyboard, GNOME: the
// setting mru-sources). Wayland itself only tells the program in front. -1 = not known.
void SetLayoutGroup(int group);
