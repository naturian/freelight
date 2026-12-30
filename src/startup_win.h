// SPDX-License-Identifier: MIT
#pragma once
// From the Microsoft Store, Freelight runs as a package. What it writes to HKCU\...\Run then stays in the
// package and starts nothing. Windows has a startup task for that, named in store/AppxManifest.xml.

// Is this the app from the Store?
bool Packaged();

bool StartupTaskEnabled();
// False if Windows does not let the app switch it on, because the user has switched it off in the settings
// of Windows or in the Task Manager: then only the user can switch it on again, in the same place.
bool SetStartupTask(bool on);
