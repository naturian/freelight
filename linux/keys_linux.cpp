// SPDX-License-Identifier: MIT
#include "keys_linux.h"

#include <linux/input-event-codes.h>  // after common.h: its macro BTN_BACK is another one

namespace {
bool Has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }
std::string Lower(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = char(c + 32);
  return s;
}

const struct {
  uint16_t vk, code;
} kKeys[] = {{VK_BACK, KEY_BACKSPACE}, {VK_TAB, KEY_TAB}, {VK_RETURN, KEY_ENTER}, {VK_ESCAPE, KEY_ESC},
             {VK_SPACE, KEY_SPACE}, {VK_PRIOR, KEY_PAGEUP}, {VK_NEXT, KEY_PAGEDOWN}, {VK_END, KEY_END},
             {VK_HOME, KEY_HOME}, {VK_LEFT, KEY_LEFT}, {VK_UP, KEY_UP}, {VK_RIGHT, KEY_RIGHT},
             {VK_DOWN, KEY_DOWN}, {VK_INSERT, KEY_INSERT}, {VK_DELETE, KEY_DELETE}, {VK_SNAPSHOT, KEY_SYSRQ},
             // the number pad
             {VK_DECIMAL, KEY_KPDOT}, {VK_MULTIPLY, KEY_KPASTERISK}, {VK_ADD, KEY_KPPLUS}, {VK_DIVIDE, KEY_KPSLASH},
             {VK_SUBTRACT, KEY_KPMINUS},
             // What these type depends on the layout, so they go by their place: the one they have on an
             // American keyboard.
             {VK_OEM_1, KEY_SEMICOLON}, {VK_OEM_2, KEY_SLASH}, {VK_OEM_3, KEY_GRAVE}, {VK_OEM_4, KEY_LEFTBRACE},
             {VK_OEM_5, KEY_BACKSLASH}, {VK_OEM_6, KEY_RIGHTBRACE}, {VK_OEM_7, KEY_APOSTROPHE}, {VK_OEM_102, KEY_102ND},
             {VK_VOLUME_MUTE, KEY_MUTE}, {VK_VOLUME_DOWN, KEY_VOLUMEDOWN}, {VK_VOLUME_UP, KEY_VOLUMEUP},
             {VK_MEDIA_NEXT_TRACK, KEY_NEXTSONG}, {VK_MEDIA_PREV_TRACK, KEY_PREVIOUSSONG},
             {VK_MEDIA_STOP, KEY_STOPCD}, {VK_MEDIA_PLAY_PAUSE, KEY_PLAYPAUSE}};

// The keys that Windows calls by their sign, wherever the layout has it.
const struct {
  uint16_t vk;
  char sign;
} kSigns[] = {{VK_OEM_PLUS, '+'}, {VK_OEM_COMMA, ','}, {VK_OEM_MINUS, '-'}, {VK_OEM_PERIOD, '.'}};

const uint16_t kWatched[] = {VK_ESCAPE, VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN, VK_PRIOR,
                             VK_NEXT, VK_HOME, VK_END, VK_SPACE, VK_RETURN};
}  // namespace

ShowApp ShowAppOf(const std::string& app, const std::string& title) {
  const std::string a = Lower(app);
  if (Has(a, "okular")) return ShowApp::Okular;
  for (const char* b : {"firefox", "chrom", "microsoft-edge", "brave", "vivaldi", "opera", "librewolf", "epiphany"})
    if (Has(a, b)) return Has(title, "Google Slides") || Has(title, "Google Präsentationen") ? ShowApp::GoogleSlides : ShowApp::Browser;
  return ShowApp::Other;
}

uint16_t CodeToVk(uint16_t code, const FindKey& find) {
  if (code == KEY_F5) return VK_F5;
  if (code == KEY_KPENTER) return VK_RETURN;
  for (const uint16_t vk : kWatched)
    for (const auto& e : kKeys)
      if (e.vk == vk && e.code == code) return vk;
  for (const char c : {'B', 'W'}) {
    const KeySpot k = find ? find(c) : KeySpot();
    if (k.found && k.code == code) return uint16_t(c);
  }
  return 0;
}

// What is known about the keys of a show on Linux (from the help pages of the makers unless it says
// otherwise). Everywhere: left, right, Home, End, Esc; B for black.
//                       start the show      from this slide     white
//   Impress             F5                  Shift+F5            W
//   Evince (GNOME)      F5                  F5, Shift+F5        W
//   Okular (KDE)        Ctrl+Shift+P        the same            none
//   PowerPoint, web     Ctrl+F5             Ctrl+Shift+F5       not mentioned
//   Google Slides       Ctrl+Shift+F5 (*)   Ctrl+F5             W
// (*) only in its menu, not on its help page.
// F5 itself makes a browser load the page again, so it never gets that. What Keynote exports is a PDF, a
// PowerPoint file or web pages, so it is shown by one of these.
LinuxKey TranslateChord(uint16_t chord, ShowApp front) {
  LinuxKey k;
  const uint16_t vk = chord & 0xFF;
  k.ctrl = chord & CHORD_CTRL;
  k.alt = chord & CHORD_ALT;
  k.shift = chord & CHORD_SHIFT;
  if (vk == VK_F5 && !k.ctrl && !k.alt && front != ShowApp::Other) {
    const bool goOn = k.shift;
    k.ctrl = true;
    if (front == ShowApp::Okular) {
      k.kind = LinuxKey::Letter;
      k.code = 'P';
      k.shift = true;
    } else {
      k.kind = LinuxKey::Code;
      k.code = KEY_F5;
      k.shift = goOn == (front == ShowApp::Browser);
    }
    return k;
  }
  if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
    k.kind = LinuxKey::Letter;
    k.code = vk;
  } else if (vk >= VK_F1 && vk <= VK_F24) {
    const int n = vk - VK_F1;
    k.kind = LinuxKey::Code;
    k.code = uint16_t(n < 10 ? KEY_F1 + n : n < 12 ? KEY_F11 + n - 10 : KEY_F13 + n - 12);
  }
  for (const auto& e : kSigns)
    if (e.vk == vk) {
      k.kind = LinuxKey::Letter;
      k.code = uint16_t(e.sign);
    }
  for (const auto& e : kKeys)
    if (e.vk == vk) {
      k.kind = LinuxKey::Code;
      k.code = e.code;
    }
  return k;
}

LinuxKey KeyToPress(uint16_t chord, ShowApp front, const FindKey& find) {
  LinuxKey k = TranslateChord(chord, front);
  if (k.kind != LinuxKey::Letter) return k;
  const KeySpot s = find ? find(char(k.code)) : KeySpot();
  k.kind = s.found ? LinuxKey::Code : LinuxKey::None;
  k.code = s.code;
  k.shift |= s.shift;
  return k;
}
