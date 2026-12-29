// SPDX-License-Identifier: MIT
// Hides the mouse pointer system-wide while an effect is on screen by swapping
// the standard system cursors for a blank one, and restores the user's scheme
// afterwards. A marker file lets the next start repair things after a crash.
#pragma once
#include "common.h"

namespace syscursor {
void Hide();
void Restore();
bool Hidden();
void RepairAfterCrash();  // call once at startup
}  // namespace syscursor

// How fast the pointer follows a remote. The remotes' own setting only changes it by about a
// half, so while the highlight button is held Windows' pointer speed is changed as well, and
// put back right after. That is never stored: signing out would undo it, too.
namespace pointerspeed {
double Factor(int level);              // 0..9, 4 = 1.0
int Adjusted(int windows, double by);  // Windows' speed (1..20) that comes closest to this
void Hold(int level);                  // the button is held
void Release();
void RepairAfterCrash();
}  // namespace pointerspeed
