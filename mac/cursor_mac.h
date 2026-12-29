// SPDX-License-Identifier: MIT
// Hides the mouse pointer everywhere while an effect is on the screen. Plain C++; main thread only.
#pragma once

namespace maccursor {
void Hide();     // calling it twice is the same as once
void Restore();
bool Works();    // false: this macOS offers no way, and the pointer stays visible
}  // namespace maccursor
