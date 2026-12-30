// SPDX-License-Identifier: MIT
// The startup task of the app from the Store. Has to run inside the installed package (store/test.ps1 does that)
// and writes what it finds to the file it is given.
#include "../src/common.h"
#include "../src/startup_win.h"

int wmain(int argc, wchar_t** argv) {
  FILE* out = argc > 1 ? _wfopen(argv[1], L"wb") : stdout;
  if (!out) return 2;
  int bad = 0;
  const auto check = [&](const char* what, bool ok) {
    fprintf(out, "%s %s\n", ok ? "ok  " : "FAIL", what);
    bad += !ok;
  };
  check("runs in the package", Packaged());
  check("off after installing", !StartupTaskEnabled());
  check("can be switched on", SetStartupTask(true));
  check("is on", StartupTaskEnabled());
  Sleep(3200);
  StartupTaskEnabled();  // asks again in the background
  Sleep(1000);
  check("is still on when asked again", StartupTaskEnabled());
  check("can be switched off", SetStartupTask(false));
  check("is off", !StartupTaskEnabled());
  check("can be switched on again", SetStartupTask(true));
  fprintf(out, "%s\n", bad ? "FAILED" : "PASSED");
  fclose(out);
  return bad;
}
