// SPDX-License-Identifier: MIT
// macOS: start at login. The switch itself is a launch agent of the user (AutostartEnabled and
// SetAutostart in src/settings.cpp); here is what an app bundle needs besides.
#pragma once
#include "../src/settings.h"

bool LoginEnabled();
bool SetLogin(bool on);     // false: not possible, LoginNote says why
std::wstring LoginNote();   // why it does not work although it is switched on, or empty
// At every start: writes the agent again if the app has been moved since.
void RefreshLogin();
