// SPDX-License-Identifier: MIT
#include "layout_mac.h"

#import <Carbon/Carbon.h>

#include <map>

namespace {
std::map<char, LetterKey> g_known;

// What this key types there, 0 if it is not a single character.
UniChar Typed(TISInputSourceRef source, uint16_t code, bool shift) {
  const auto data = source ? static_cast<CFDataRef>(TISGetInputSourceProperty(source, kTISPropertyUnicodeKeyLayoutData)) : nullptr;
  if (!data) return 0;
  UInt32 dead = 0;
  UniChar out[4] = {};
  UniCharCount n = 0;
  return UCKeyTranslate(reinterpret_cast<const UCKeyboardLayout*>(CFDataGetBytePtr(data)), code, kUCKeyActionDown,
                        shift ? shiftKey >> 8 : 0, LMGetKbdType(), kUCKeyTranslateNoDeadKeysMask, &dead, 4, &n, out) == noErr && n == 1
             ? out[0]
             : 0;
}

LetterKey Search(TISInputSourceRef source, char c) {
  for (const bool shift : {false, true})
    for (uint16_t code = 0; code < 0x40; ++code) {  // the keys that type; the number pad comes after them
      const UniChar t = Typed(source, code, shift);
      if (t && t < 128 && toupper(int(t)) == c) return {true, code, shift};
    }
  return {};
}
}  // namespace

LetterKey FindLetter(char c) {
  static bool watching = false;
  if (!watching) {
    watching = true;
    // "Deliver immediately": for an app that is never in front it would otherwise wait for ever.
    CFNotificationCenterAddObserver(
        CFNotificationCenterGetDistributedCenter(), &g_known,
        [](CFNotificationCenterRef, void*, CFNotificationName, const void*, CFDictionaryRef) { LayoutChanged(); },
        kTISNotifySelectedKeyboardInputSourceChanged, nullptr, CFNotificationSuspensionBehaviorDeliverImmediately);
  }
  const auto it = g_known.find(c);
  if (it != g_known.end()) return it->second;
  LetterKey k;
  TISInputSourceRef now = TISCopyCurrentKeyboardLayoutInputSource();
  k = Search(now, c);
  if (now) CFRelease(now);
  if (!k.found) {  // Greek, Russian ...: the programs take the Latin layout for their shortcuts
    TISInputSourceRef latin = TISCopyCurrentASCIICapableKeyboardLayoutInputSource();
    k = Search(latin, c);
    if (latin) CFRelease(latin);
  }
  return g_known[c] = k;
}

std::wstring KeyLabel(uint16_t code) {
  TISInputSourceRef now = TISCopyCurrentKeyboardLayoutInputSource();
  const UniChar c = Typed(now, code, false);
  if (now) CFRelease(now);
  if (c <= ' ' || c == 0x7F) return L"";
  NSString* one = [NSString stringWithCharacters:&c length:1];
  NSString* large = one.uppercaseString;  // two letters for the German sharp s
  return std::wstring(1, wchar_t([large.length == 1 ? large : one characterAtIndex:0]));
}

void LayoutChanged() { g_known.clear(); }
