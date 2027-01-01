// Freelight - a lightweight, local companion app for the Logitech Spotlight 1 and 2.
// SPDX-License-Identifier: MIT
#pragma once

#ifdef _WIN32

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WINVER
#define WINVER 0x0A00
#endif

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <dwmapi.h>
#include <shellscalingapi.h>
#else
#include "port.h"
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#define APP_NAME L"Freelight"
#define APP_VERSION L"1.2.0"
#define APP_MAIN_CLASS L"FreelightMainWindow"

#ifdef _WIN32
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

// Messages understood by the main (tray) window.
enum : UINT {
  WM_APP_TRAY = WM_APP + 1,      // tray icon callback
  WM_APP_PRESENTER,              // wParam = PresenterEvent, lParam = value
  WM_APP_SHOW_SETTINGS = WM_APP + 6,  // second instance asks us to show the window. The numbers stay: it may be another version
  WM_APP_SETTINGS_EDITED,        // the settings window changed something
  WM_APP_QUIT,                   // installer / --quit
};
#endif

// Marks key presses that Freelight sends, so that its own window can ignore them.
constexpr uintptr_t FREELIGHT_KEY = 0x46524545;

#ifdef _WIN32
// Keys that share their scan code with the number pad and need the "extended" mark.
inline bool IsExtendedKey(WORD vk) {
  return (vk >= VK_PRIOR && vk <= VK_DOWN) || vk == VK_INSERT || vk == VK_DELETE || vk == VK_DIVIDE ||
         vk == VK_NUMLOCK || vk == VK_SNAPSHOT || vk == VK_APPS || (vk >= VK_BROWSER_BACK && vk <= VK_LAUNCH_APP2);
}

#endif

// The two remotes Freelight knows. They can be used at the same time.
enum Model : int { SPOTLIGHT_2 = 0, SPOTLIGHT_1 = 1, MODEL_COUNT = 2 };

// WM_APP_PRESENTER: wParam = PresenterEvent | Model << 8.
enum PresenterEvent : WPARAM {
  PE_BUTTONS = 1,      // lParam = ButtonMask
  PE_CONNECTED,        // lParam = transport (1 = Bolt receiver, 2 = Bluetooth)
  PE_DISCONNECTED,
  PE_BATTERY,          // lParam = percent (0..100) | (charging << 8)
  PE_MOVE,             // back or next is held and the remote moves: MAKELPARAM(dx, dy), signed
  PE_STATUS,           // status text changed (read with Presenter::StatusText)
};

// Logical buttons reported by the presenter (bit mask).
enum ButtonMask : LPARAM {
  BTN_SOFT = 1 << 0,    // highlight button, light press   (CID 0x00D8)
  BTN_HARD = 1 << 1,    // highlight button, hard press    (CID 0x01A8)
  BTN_ACTION = 1 << 2,  // action button, double press     (CID 0x01B0, when diverted)
  BTN_BACK = 1 << 3,       // back, short press            (CID 0x00DB, when diverted)
  BTN_BACK_HOLD = 1 << 4,  // back, held                   (CID 0x00DC, when diverted)
  BTN_NEXT = 1 << 5,       // next, short press            (CID 0x00D9, when diverted)
  BTN_TAP = 1 << 7,        // highlight, short tap         (CID 0x0050, when diverted)
  BTN_DOUBLETAP = 1 << 8,  // highlight, very quick double tap (CID 0x00DF, Spotlight 1)
  BTN_ACTION_SHORT = 1 << 9,  // action button, short press (CID 0x00FB, when diverted)
  BTN_NEXT_HOLD = 1 << 6,  // next, held                   (CID 0x00DA, when diverted)
};

template <class T>
inline T Clamp(T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }

#ifdef _WIN32
inline double NowMs() {
  static LARGE_INTEGER freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f; }();
  LARGE_INTEGER c;
  QueryPerformanceCounter(&c);
  return double(c.QuadPart) * 1000.0 / double(freq.QuadPart);
}

inline std::wstring Widen(const std::string& s) {
  if (s.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
  return w;
}

inline std::string Narrow(const std::wstring& w) {
  if (w.empty()) return {};
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
  return s;
}
#else
// Goes on while the PC sleeps, as on Windows. CLOCK_MONOTONIC stands still then (on macOS it does not).
inline double NowMs() {
  timespec t{};
#ifdef CLOCK_BOOTTIME
  if (clock_gettime(CLOCK_BOOTTIME, &t) != 0)
#endif
    clock_gettime(CLOCK_MONOTONIC, &t);
  return double(t.tv_sec) * 1000.0 + double(t.tv_nsec) / 1e6;
}
// UTF-8 to and from wchar_t, which holds a whole character here.
std::wstring Widen(const std::string& s);
std::string Narrow(const std::wstring& w);
#endif

// %APPDATA%\Freelight, where the settings are, and %LOCALAPPDATA%\Freelight; on Linux
// ~/.config/freelight and ~/.local/state/freelight, on macOS in ~/Library. Makes the folder
std::wstring AppDataDir(bool roaming);

// Interface language: German on a German Windows, English everywhere else.
extern int g_german;  // -1 = ask Windows, 0 / 1 = fixed (tests)
bool German();
inline const wchar_t* Tr(const wchar_t* en, const wchar_t* de) { return German() ? de : en; }
inline const char* Tr(const char* en, const char* de) { return German() ? de : en; }

// Freelight keeps no log. Only builds for the automatic tests write one, for the tests to look into:
// with FREELIGHT_LOG, freelight.log in AppDataDir(false). In all others nothing is left of these calls.
#ifdef FREELIGHT_LOG
void LogInit();
void Log(const char* fmt, ...);
#else
inline void LogInit() {}
template <class... Args>
inline void Log(const char*, Args...) {}
#endif
// Up to 1.1.0 there was a log for everybody. Deletes what is left of it.
void RemoveOldLog();
