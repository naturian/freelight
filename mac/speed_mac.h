// SPDX-License-Identifier: MIT
// How fast the pointer follows the remotes. Their own setting (Presenter) changes it only a little, so
// while the highlight button is held macOS' "tracking speed" is changed as well, as Windows' speed is
// there. macOS keeps it for each device: mice and the trackpad stay as they are, only what else is
// connected to the same receiver is faster or slower for that moment. Main thread only.
#pragma once

namespace macspeed {
// The tracking speed for a level of Freelight (0..9, 4 = unchanged) where the system has this one.
double Tracking(double system, int level);

void Hold(int level);     // the button is held
void Release();           // as it was
void RepairAfterCrash();  // call once at startup
}  // namespace macspeed
