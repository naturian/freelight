// SPDX-License-Identifier: MIT
#include "layout_mac.h"

#import <Carbon/Carbon.h>

#include <map>

namespace {
std::map<char, LetterKey> g_known;

LetterKey Search(TISInputSourceRef source, char c) {
  LetterKey k;
  if (!source) return k;
  const auto data = static_cast<CFDataRef>(TISGetInputSourceProperty(source, kTISPropertyUnicodeKeyLayoutData));
  if (!data) return k;
  const auto* layout = reinterpret_cast<const UCKeyboardLayout*>(CFDataGetBytePtr(data));
  for (int shift = 0; shift < 2; ++shift)
    for (UInt16 code = 0; code < 0x40; ++code) {  // the keys that type; the number pad comes after them
      UInt32 dead = 0;
      UniChar out[4] = {};
      UniCharCount n = 0;
      if (UCKeyTranslate(layout, code, kUCKeyActionDown, shift ? shiftKey >> 8 : 0, LMGetKbdType(),
                         kUCKeyTranslateNoDeadKeysMask, &dead, 4, &n, out) != noErr || n != 1)
        continue;
      if (out[0] < 128 && toupper(int(out[0])) == c) return {true, code, shift != 0};
    }
  return k;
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

void LayoutChanged() { g_known.clear(); }
