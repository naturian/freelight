// SPDX-License-Identifier: MIT
#include "settings_chord.h"

#include "keys_mac.h"
#include "layout_mac.h"

ChordResult ChordFromKey(uint16_t code, NSEventModifierFlags flags, uint16_t* chord) {
  if (code >= 0x36 && code <= 0x3F) return ChordResult::Waiting;  // the modifiers themselves, Caps Lock, fn
  const uint16_t mods = uint16_t((flags & NSEventModifierFlagCommand ? CHORD_CTRL : 0) |
                                 (flags & NSEventModifierFlagOption ? CHORD_ALT : 0) |
                                 (flags & NSEventModifierFlagShift ? CHORD_SHIFT : 0));
  if (code == 0x35 && !mods && !(flags & NSEventModifierFlagControl)) return ChordResult::Cancel;
  if (flags & NSEventModifierFlagControl) return ChordResult::ControlKey;
  uint16_t vk = 0;
  // Letters, digits and + , - . depend on the layout: Z is where the layout has it.
  for (const char* c = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"; *c && !vk; ++c) {
    const LetterKey k = FindLetter(*c);
    if (k.found && k.code == code) vk = uint16_t(*c);
  }
  for (const uint16_t v : {VK_OEM_PLUS, VK_OEM_COMMA, VK_OEM_MINUS, VK_OEM_PERIOD}) {
    const LetterKey k = FindLetter(char(TranslateChord(v, ShowApp::Other).code));
    if (!vk && k.found && k.code == code) vk = v;
  }
  // The keys that are always at the same place: asked of the table that also sends them.
  for (uint16_t v = 1; v < 0xFF && !vk; ++v) {
    const MacKey k = TranslateChord(v, ShowApp::Other);
    if (k.kind == MacKey::Code && k.code == code) vk = v;
  }
  // The number pad, which types the same digits (0x52..0x59, 0x5B, 0x5C), and its Enter.
  if (!vk && code >= 0x52 && code <= 0x5C && code != 0x5A) vk = uint16_t('0' + (code < 0x5A ? code - 0x52 : code - 0x53));
  if (!vk && code == 0x4C) vk = VK_RETURN;
  if (!vk) return ChordResult::Unknown;
  *chord = uint16_t(vk | mods);
  return ChordResult::Ok;
}

std::wstring MacModifiers(uint16_t chord) {
  std::wstring t;
  if (chord & CHORD_ALT) t += L"⌥";
  if (chord & CHORD_SHIFT) t += L"⇧";
  if (chord & CHORD_CTRL) t += L"⌘";
  return t;
}

std::wstring MacChordName(uint16_t chord) {
  const uint16_t vk = chord & 0xFF;
  std::wstring key, sign;
  if (const MacKey k = TranslateChord(vk, ShowApp::Other); k.kind == MacKey::Letter) sign = std::wstring(1, wchar_t(k.code));
  else if (k.kind == MacKey::Code) sign = KeyLabel(k.code);
  switch (vk) {
    case VK_LEFT: key = L"←"; break;
    case VK_RIGHT: key = L"→"; break;
    case VK_UP: key = L"↑"; break;
    case VK_DOWN: key = L"↓"; break;
    case VK_RETURN: key = L"↩"; break;
    case VK_TAB: key = L"⇥"; break;
    case VK_BACK: key = L"⌫"; break;
    case VK_DELETE: key = L"⌦"; break;
    case VK_INSERT: key = Tr(L"Help", L"Hilfe"); break;  // where a Mac keyboard has it
    case VK_MULTIPLY:
    case VK_ADD:
    case VK_SUBTRACT:
    case VK_DECIMAL:
    case VK_DIVIDE: key = Tr(L"Keypad ", L"Ziffernblock ") + sign; break;
    default: key = vk >= VK_OEM_1 && !sign.empty() ? sign : ChordName(vk);
  }
  const std::wstring mods = MacModifiers(chord);
  // A sign stands right behind the modifiers, a word needs a gap.
  return mods.empty() || key.size() < 4 ? mods + key : mods + L" " + key;
}

std::wstring MacActionText(const KeyPrefs& k, Gesture g) {
  return k.act[g] == KeyAction::Custom ? MacChordName(k.chord[g]) : ActionLabel(g, k.act[g]);
}
