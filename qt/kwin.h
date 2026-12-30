// SPDX-License-Identifier: MIT
// What only KWin can do for LayerDesktop, all of it over D-Bus: the list of windows (a small script inside KWin), a picture of the
// screen, and Esc as a global shortcut.
#pragma once

namespace kwin {
// After a crash KWin would keep Esc for a program that is gone, and our script would go on. Gives Esc back and unloads the script.
// Waits for the answers, a second at most. Does nothing without KWin on the bus. Also at every start.
void CleanUp();
}  // namespace kwin
