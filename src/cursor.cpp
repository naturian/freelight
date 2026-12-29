// SPDX-License-Identifier: MIT
#include "cursor.h"

#include <cmath>

namespace syscursor {
namespace {
bool g_hidden = false;
const DWORD kIds[] = {32512 /*NORMAL*/, 32513 /*IBEAM*/,   32514 /*WAIT*/,     32515 /*CROSS*/,
                      32516 /*UP*/,     32642 /*SIZENWSE*/, 32643 /*SIZENESW*/, 32644 /*SIZEWE*/,
                      32645 /*SIZENS*/, 32646 /*SIZEALL*/,  32648 /*NO*/,       32649 /*HAND*/,
                      32650 /*APPSTARTING*/, 32651 /*HELP*/, 32671 /*PIN*/,     32672 /*PERSON*/};

std::wstring MarkerPath() { return AppDataDir(false) + L"\\cursor-hidden.marker"; }

HCURSOR MakeBlank() {
  BYTE andMask[32 * 32 / 8];
  BYTE xorMask[32 * 32 / 8];
  memset(andMask, 0xFF, sizeof andMask);
  memset(xorMask, 0x00, sizeof xorMask);
  return CreateCursor(GetModuleHandleW(nullptr), 0, 0, 32, 32, andMask, xorMask);
}
}  // namespace

void Hide() {
  if (g_hidden) return;
  HANDLE f = CreateFileW(MarkerPath().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
  HCURSOR blank = MakeBlank();
  if (!blank) return;
  for (DWORD id : kIds) {
    HCURSOR c = CopyCursor(blank);  // SetSystemCursor takes ownership
    if (c && !SetSystemCursor(c, id)) DestroyCursor(c);
  }
  DestroyCursor(blank);
  g_hidden = true;
}

void Restore() {
  if (!g_hidden) return;
  SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, 0);
  DeleteFileW(MarkerPath().c_str());
  g_hidden = false;
}

bool Hidden() { return g_hidden; }

void RepairAfterCrash() {
  if (GetFileAttributesW(MarkerPath().c_str()) != INVALID_FILE_ATTRIBUTES) {
    SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, 0);
    DeleteFileW(MarkerPath().c_str());
    Log("restored cursors left hidden by a previous run");
  }
}
}  // namespace syscursor

namespace pointerspeed {
namespace {
int g_before = 0;  // Windows' speed while ours is set, else 0
int g_level = -1;

std::wstring MarkerPath() { return AppDataDir(false) + L"\\pointer-speed.marker"; }
void Set(int speed) {
  SystemParametersInfoW(SPI_SETMOUSESPEED, 0, reinterpret_cast<void*>(INT_PTR(speed)), 0);
}
// What Windows multiplies the motion with at speeds 1 to 20 (10 = 1).
double Multiplier(int speed) {
  return speed <= 2 ? speed / 32. : speed <= 10 ? (speed - 2) / 8. : 1 + (speed - 10) / 4.;
}
}  // namespace

double Factor(int level) {
  static const double f[] = {.3, .45, .6, .8, 1, 1.25, 1.5, 1.8, 2.2, 2.7};
  return f[Clamp(level, 0, 9)];
}

int Adjusted(int windows, double by) {
  if (by == 1) return windows;
  const double want = Multiplier(windows) * by;
  int best = 1;
  for (int s = 2; s <= 20; ++s)
    if (std::fabs(Multiplier(s) - want) < std::fabs(Multiplier(best) - want)) best = s;
  // Always at least one step, or the setting would seem to do nothing.
  if (best == windows) best = Clamp(windows + (by > 1 ? 1 : -1), 1, 20);
  return best;
}

void Hold(int level) {
  if (g_before && level == g_level) return;
  Release();
  if (Factor(level) == 1) return;
  int now = 0;
  if (!SystemParametersInfoW(SPI_GETMOUSESPEED, 0, &now, 0) || now < 1 || now > 20) return;
  if (FILE* f = _wfopen(MarkerPath().c_str(), L"wb")) {
    fprintf(f, "%d", now);
    fclose(f);
  }
  g_before = now;
  g_level = level;
  Set(Adjusted(now, Factor(level)));
}

void Release() {
  if (!g_before) return;
  Set(g_before);
  g_before = 0;
  g_level = -1;
  DeleteFileW(MarkerPath().c_str());
}

void RepairAfterCrash() {
  int before = 0;
  if (FILE* f = _wfopen(MarkerPath().c_str(), L"rb")) {
    if (fscanf(f, "%d", &before) != 1) before = 0;
    fclose(f);
    if (before >= 1 && before <= 20) Set(before);
    DeleteFileW(MarkerPath().c_str());
    Log("restored the pointer speed left changed by a previous run");
  }
}
}  // namespace pointerspeed
