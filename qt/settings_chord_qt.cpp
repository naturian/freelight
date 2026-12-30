// SPDX-License-Identifier: MIT
#include "settings_chord_qt.h"

#include "../linux/layout_linux.h"

#include <linux/input-event-codes.h>  // after common.h: its macro BTN_BACK is another one

namespace {
bool IsModifier(uint16_t code, int key) {
  switch (code) {  // 0 too: then only Qt knows
    case KEY_LEFTCTRL: case KEY_RIGHTCTRL: case KEY_LEFTSHIFT: case KEY_RIGHTSHIFT: case KEY_LEFTALT: case KEY_RIGHTALT:
    case KEY_LEFTMETA: case KEY_RIGHTMETA: case KEY_CAPSLOCK: case KEY_NUMLOCK: case KEY_SCROLLLOCK: case KEY_FN: return true;
  }
  switch (key) {  // a key that was given another meaning
    case Qt::Key_Shift: case Qt::Key_Control: case Qt::Key_Meta: case Qt::Key_Alt: case Qt::Key_AltGr: case Qt::Key_CapsLock:
    case Qt::Key_NumLock: case Qt::Key_ScrollLock: case Qt::Key_Super_L: case Qt::Key_Super_R: case Qt::Key_Hyper_L:
    case Qt::Key_Hyper_R: case Qt::Key_Mode_switch: case Qt::Key_Multi_key: return true;
  }
  return false;
}

// The number pad types digits, or moves around without Num Lock.
uint16_t FromPad(uint16_t code, int key) {
  static constexpr uint16_t pad[] = {KEY_KP0, KEY_KP1, KEY_KP2, KEY_KP3, KEY_KP4, KEY_KP5, KEY_KP6, KEY_KP7, KEY_KP8, KEY_KP9};
  if (code == KEY_KPENTER) return VK_RETURN;
  if (code == KEY_KPDOT) return key == Qt::Key_Delete ? VK_DELETE : VK_DECIMAL;
  for (int i = 0; i < 10; ++i) {
    if (pad[i] != code) continue;
    switch (key) {
      case Qt::Key_Insert: return VK_INSERT;
      case Qt::Key_End: return VK_END;
      case Qt::Key_Down: return VK_DOWN;
      case Qt::Key_PageDown: return VK_NEXT;
      case Qt::Key_Left: return VK_LEFT;
      case Qt::Key_Right: return VK_RIGHT;
      case Qt::Key_Home: return VK_HOME;
      case Qt::Key_Up: return VK_UP;
      case Qt::Key_PageUp: return VK_PRIOR;
      case Qt::Key_Clear: return 0;  // the 5 in the middle
      default: return uint16_t('0' + i);
    }
  }
  return 0;
}
}  // namespace

ChordResult ChordFromKey(uint16_t code, int key, Qt::KeyboardModifiers m, bool altGr, uint16_t* chord) {
  if (IsModifier(code, key)) return ChordResult::Waiting;
  if (code == KEY_ESC && !(m & ~Qt::KeypadModifier) && !altGr) return ChordResult::Cancel;
  if (m & Qt::MetaModifier) return ChordResult::SuperKey;
  if (altGr || !code) return ChordResult::Unknown;
  const uint16_t mods = uint16_t((m & Qt::ControlModifier ? CHORD_CTRL : 0) | (m & Qt::AltModifier ? CHORD_ALT : 0) |
                                 (m & Qt::ShiftModifier ? CHORD_SHIFT : 0));
  uint16_t vk = FromPad(code, key);
  // Letters, digits and + , - . depend on the layout: Z is where the layout has it.
  for (const char* c = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"; *c && !vk; ++c)
    if (const KeySpot k = FindLetter(*c); k.found && k.code == code) vk = uint16_t(*c);
  for (const uint16_t v : {VK_OEM_PLUS, VK_OEM_COMMA, VK_OEM_MINUS, VK_OEM_PERIOD})
    if (const KeySpot k = FindLetter(char(TranslateChord(v, ShowApp::Other).code)); !vk && k.found && k.code == code) vk = v;
  // The keys that are always at the same place: asked of the table that also sends them.
  for (uint16_t v = 1; v < 0xFF && !vk; ++v)
    if (const LinuxKey k = TranslateChord(v, ShowApp::Other); k.kind == LinuxKey::Code && k.code == code) vk = v;
  if (!vk) return ChordResult::Unknown;
  *chord = uint16_t(vk | mods);
  return ChordResult::Ok;
}

std::wstring LinuxModifiers(uint16_t chord) {
  std::wstring t;
  if (chord & CHORD_CTRL) t += Tr(L"Ctrl + ", L"Strg + ");
  if (chord & CHORD_ALT) t += L"Alt + ";
  if (chord & CHORD_SHIFT) t += Tr(L"Shift + ", L"Umschalt + ");
  return t;
}

// ChordName knows the names of most keys. Not what is printed on the others, which only the layout knows.
std::wstring LinuxChordName(uint16_t chord) {
  const uint16_t vk = chord & 0xFF;
  std::wstring sign;
  if (const LinuxKey k = TranslateChord(vk, ShowApp::Other); k.kind == LinuxKey::Letter) sign = std::wstring(1, wchar_t(k.code));
  else if (k.kind == LinuxKey::Code) sign = KeyLabel(k.code);
  const wchar_t* pad = nullptr;
  switch (vk) {
    case VK_MULTIPLY: pad = L"×"; break;
    case VK_ADD: pad = L"+"; break;
    case VK_SUBTRACT: pad = L"−"; break;
    case VK_DIVIDE: pad = L"÷"; break;
    case VK_DECIMAL: pad = Tr(L".", L","); break;
    case VK_MEDIA_NEXT_TRACK: return LinuxModifiers(chord) + Tr(L"Next track", L"Nächster Titel");
    case VK_MEDIA_PREV_TRACK: return LinuxModifiers(chord) + Tr(L"Previous track", L"Vorheriger Titel");
    case VK_MEDIA_STOP: return LinuxModifiers(chord) + Tr(L"Stop playing", L"Wiedergabe beenden");
    case VK_MEDIA_PLAY_PAUSE: return LinuxModifiers(chord) + Tr(L"Play or pause", L"Wiedergabe/Pause");
  }
  if (pad) return LinuxModifiers(chord) + Tr(L"Keypad ", L"Ziffernblock ") + pad;
  return vk >= VK_OEM_1 && !sign.empty() ? LinuxModifiers(chord) + sign : ChordName(chord);
}

std::wstring LinuxActionText(const KeyPrefs& k, Gesture g) {
  return k.act[g] == KeyAction::Custom ? LinuxChordName(k.chord[g]) : ActionLabel(g, k.act[g]);
}
