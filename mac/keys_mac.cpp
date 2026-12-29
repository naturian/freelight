// SPDX-License-Identifier: MIT
#include "keys_mac.h"

namespace {
bool Has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

// Key codes of macOS (kVK_* in HIToolbox/Events.h): where a key is, whatever the layout says.
enum : uint16_t {
  MAC_RETURN = 0x24, MAC_TAB = 0x30, MAC_SPACE = 0x31, MAC_DELETE = 0x33, MAC_ESCAPE = 0x35,
  MAC_F5 = 0x60, MAC_ENTER = 0x4C, MAC_HELP = 0x72, MAC_HOME = 0x73, MAC_PAGE_UP = 0x74,
  MAC_FORWARD_DELETE = 0x75, MAC_END = 0x77, MAC_PAGE_DOWN = 0x79, MAC_LEFT = 0x7B, MAC_RIGHT = 0x7C,
  MAC_DOWN = 0x7D, MAC_UP = 0x7E,
};
const uint16_t kFunctionKeys[20] = {0x7A, 0x78, 0x63, 0x76, 0x60, 0x61, 0x62, 0x64, 0x65, 0x6D,
                                    0x67, 0x6F, 0x69, 0x6B, 0x71, 0x6A, 0x40, 0x4F, 0x50, 0x5A};

const struct {
  uint16_t vk, code;
} kKeys[] = {{VK_BACK, MAC_DELETE}, {VK_TAB, MAC_TAB}, {VK_RETURN, MAC_RETURN}, {VK_ESCAPE, MAC_ESCAPE},
             {VK_SPACE, MAC_SPACE}, {VK_PRIOR, MAC_PAGE_UP}, {VK_NEXT, MAC_PAGE_DOWN}, {VK_END, MAC_END},
             {VK_HOME, MAC_HOME}, {VK_LEFT, MAC_LEFT}, {VK_UP, MAC_UP}, {VK_RIGHT, MAC_RIGHT},
             {VK_DOWN, MAC_DOWN}, {VK_INSERT, MAC_HELP}, {VK_DELETE, MAC_FORWARD_DELETE},
             // the number pad
             {VK_DECIMAL, 0x41}, {VK_MULTIPLY, 0x43}, {VK_ADD, 0x45}, {VK_DIVIDE, 0x4B}, {VK_SUBTRACT, 0x4E},
             // What these type depends on the layout, so they go by their place: the one they have on an American
             // keyboard.
             {VK_OEM_1, 0x29}, {VK_OEM_2, 0x2C}, {VK_OEM_3, 0x32}, {VK_OEM_4, 0x21}, {VK_OEM_5, 0x2A}, {VK_OEM_6, 0x1E},
             {VK_OEM_7, 0x27}, {VK_OEM_102, 0x0A}};

// The keys that Windows calls by their sign, wherever the layout has it.
const struct {
  uint16_t vk;
  char sign;
} kSigns[] = {{VK_OEM_PLUS, '+'}, {VK_OEM_COMMA, ','}, {VK_OEM_MINUS, '-'}, {VK_OEM_PERIOD, '.'}};

// NX_KEYTYPE_* in IOKit/hidsystem/ev_keymap.h. There is no key for stop.
const struct {
  uint16_t vk, type;
} kMedia[] = {{VK_VOLUME_UP, 0}, {VK_VOLUME_DOWN, 1}, {VK_VOLUME_MUTE, 7}, {VK_MEDIA_PLAY_PAUSE, 16},
              {VK_MEDIA_NEXT_TRACK, 17}, {VK_MEDIA_PREV_TRACK, 18}};
}  // namespace

ShowApp ShowAppOf(const std::string& bundleId) {
  std::string id = bundleId;
  for (char& c : id) c = char(tolower(uint8_t(c)));
  if (Has(id, "com.microsoft.powerpoint")) return ShowApp::PowerPoint;
  if (Has(id, "com.apple.") && Has(id, "keynote")) return ShowApp::Keynote;
  for (const char* b : {"com.apple.safari", "com.google.chrome", "org.mozilla.firefox", "com.microsoft.edgemac"})
    if (Has(id, b)) return ShowApp::Browser;
  return ShowApp::Other;
}

Source SourceOf(uint16_t vid, uint16_t pid) {
  if (pid == 0xB506) return Source::Spotlight2;
  if (pid == 0xB503) return Source::Spotlight1;
  if (vid == 0x046D && pid == 0xC548) return Source::SharedReceiver;
  if (vid == 0x046D && pid == 0xC53E) return Source::Spotlight1;
  return Source::Other;
}

uint16_t UsageToVk(uint16_t usage) {
  switch (usage) {
    case 0x29: return VK_ESCAPE;
    case 0x3E: return VK_F5;
    case 0x4A: return VK_HOME;
    case 0x4B: return VK_PRIOR;
    case 0x4D: return VK_END;
    case 0x4E: return VK_NEXT;
    case 0x4F: return VK_RIGHT;
    case 0x50: return VK_LEFT;
  }
  return 0;
}

uint16_t KeyCodeToVk(uint16_t code) {
  switch (code) {
    case MAC_ESCAPE: return VK_ESCAPE;
    case MAC_LEFT: return VK_LEFT;
    case MAC_RIGHT: return VK_RIGHT;
    case MAC_UP: return VK_UP;
    case MAC_DOWN: return VK_DOWN;
    case MAC_PAGE_UP: return VK_PRIOR;
    case MAC_PAGE_DOWN: return VK_NEXT;
    case MAC_HOME: return VK_HOME;
    case MAC_END: return VK_END;
    case MAC_SPACE: return VK_SPACE;
    case MAC_RETURN:
    case MAC_ENTER: return VK_RETURN;
    case MAC_F5: return VK_F5;
  }
  return 0;
}

// What is known about the keys of a show on a Mac (from the help pages of the makers, not tried):
//   the same as on Windows, in PowerPoint, Keynote and Google Slides: left, right, Home, End, Esc,
//   B, W. (PowerPoint's page writes Fn+Left and Fn+Right, which is Home and End.)
//   start the show          PowerPoint  Cmd+Shift+Return    Keynote  Option+Cmd+P    Google Slides  Cmd+Shift+Return
//   start from this slide   PowerPoint  Cmd+Return          Keynote  Option+Cmd+P    Google Slides  Cmd+Return
// Keynote always starts at the chosen slide; for the first one it knows no key, only a click.
// Every other program gets F5, as LibreOffice wants it. Neither maker says that F5 works.
MacKey TranslateChord(uint16_t chord, ShowApp front) {
  MacKey k;
  const uint16_t vk = chord & 0xFF;
  if (vk == VK_F5 && !(chord & (CHORD_CTRL | CHORD_ALT)) && front != ShowApp::Other) {
    k.command = true;
    if (front == ShowApp::Keynote) {
      k.kind = MacKey::Letter;
      k.code = 'P';
      k.option = true;
    } else {
      k.kind = MacKey::Code;
      k.code = MAC_RETURN;
      k.shift = !(chord & CHORD_SHIFT);
    }
    return k;
  }
  // Ctrl becomes Cmd: what is Ctrl+S or Ctrl+P on Windows is Cmd+S and Cmd+P here.
  k.command = chord & CHORD_CTRL;
  k.option = chord & CHORD_ALT;
  k.shift = chord & CHORD_SHIFT;
  if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
    k.kind = MacKey::Letter;
    k.code = vk;
    return k;
  }
  if (vk >= VK_F1 && vk < VK_F1 + 20) {
    k.kind = MacKey::Code;
    k.code = kFunctionKeys[vk - VK_F1];
    return k;
  }
  for (const auto& e : kSigns)
    if (e.vk == vk) {
      k.kind = MacKey::Letter;
      k.code = uint16_t(e.sign);
    }
  for (const auto& e : kKeys)
    if (e.vk == vk) {
      k.kind = MacKey::Code;
      k.code = e.code;
    }
  for (const auto& e : kMedia)
    if (e.vk == vk) {
      k.kind = MacKey::Media;
      k.code = e.type;
    }
  return k;
}
