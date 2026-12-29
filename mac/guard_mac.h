// SPDX-License-Identifier: MIT
// macOS: what must not stay behind should Freelight crash or hang in the middle of an effect. Its
// windows and the hidden pointer go with the process, by the window server. A mouse button that it
// holds down does not: that is let go of here. And a Freelight that no longer reacts while an effect
// is on has to become one that ends, or the effect would stay. Plain C++.
#pragma once

namespace guard {
void Effect(bool on);  // something is on the screen, and the pointer may be hidden
void Button(bool down);  // the left mouse button, by us
bool Holding();          // is it down?

// Once, from the app only. seconds: how long the main thread may be stuck while one of the two is on.
void Start(int seconds);

extern void (*letGo)();  // releases the button. (The tests must not touch the real one.)
}  // namespace guard
