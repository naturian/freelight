// SPDX-License-Identifier: MIT
// macOS: what must not stay behind should Freelight crash or hang in the middle of an effect. Its
// windows and the hidden pointer go with the process, by the window server. A mouse button that it
// holds down does not: that is let go of here. And a Freelight that no longer reacts while an effect
// is on has to become one that ends, or the effect would stay. Either way the remote would go on without the
// buttons that Freelight has taken over, so it is started again. Plain C++.
#pragma once

namespace guard {
void Effect(bool on);  // something is on the screen, and the pointer may be hidden
void Button(bool down);  // the left mouse button, by us
bool Holding();          // is it down?

// Once, from the app only. seconds: how long the main thread may be stuck while one of the two is on. young: after
// a crash within the first so many seconds it is not started again, or it might go on like that for ever.
void Start(int seconds, int young = 60);

// Opens this app again as soon as this process is gone. quietly: as at login, without the settings window.
bool OpenAgain(bool quietly);

// (The tests must not touch the real ones.)
extern void (*letGo)();  // releases the button
extern void (*again)();  // OpenAgain(true); null: do not
}  // namespace guard
