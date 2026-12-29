// SPDX-License-Identifier: MIT
// The few Windows names the shared part of the code uses, for Linux (and later macOS). Virtual
// keys keep their Windows numbers: they are what settings.ini stores for "own key".
#pragma once
#ifndef _WIN32

#include <strings.h>
#include <time.h>

#include <chrono>
#include <cstdint>
#include <cwchar>
#include <cwctype>
#include <string>
#include <thread>

using BYTE = uint8_t;
using WORD = uint16_t;
using DWORD = uint32_t;
using UINT = unsigned;
using LONG = int32_t;
using WPARAM = uintptr_t;
using LPARAM = intptr_t;
using HANDLE = void*;
#define INVALID_HANDLE_VALUE (reinterpret_cast<HANDLE>(intptr_t(-1)))

inline void Sleep(DWORD ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
constexpr WORD LOWORD(uint64_t v) { return WORD(v & 0xFFFF); }
constexpr WORD HIWORD(uint64_t v) { return WORD((v >> 16) & 0xFFFF); }
constexpr LPARAM MAKELPARAM(int lo, int hi) {
  return LPARAM(uint32_t(uint16_t(lo)) | uint32_t(uint16_t(hi)) << 16);
}
constexpr int GET_X_LPARAM(LPARAM v) { return int16_t(LOWORD(uint64_t(v))); }
constexpr int GET_Y_LPARAM(LPARAM v) { return int16_t(HIWORD(uint64_t(v))); }
inline int _stricmp(const char* a, const char* b) { return strcasecmp(a, b); }

enum : WORD {
  VK_BACK = 0x08, VK_TAB = 0x09, VK_RETURN = 0x0D, VK_SHIFT = 0x10, VK_CONTROL = 0x11, VK_MENU = 0x12,
  VK_ESCAPE = 0x1B, VK_SPACE = 0x20, VK_PRIOR = 0x21, VK_NEXT = 0x22, VK_END = 0x23, VK_HOME = 0x24,
  VK_LEFT = 0x25, VK_UP = 0x26, VK_RIGHT = 0x27, VK_DOWN = 0x28, VK_SNAPSHOT = 0x2C, VK_INSERT = 0x2D,
  VK_DELETE = 0x2E, VK_F1 = 0x70, VK_F5 = 0x74, VK_F12 = 0x7B, VK_F24 = 0x87, VK_VOLUME_MUTE = 0xAD,
  VK_VOLUME_DOWN = 0xAE, VK_VOLUME_UP = 0xAF, VK_MEDIA_NEXT_TRACK = 0xB0, VK_MEDIA_PREV_TRACK = 0xB1,
  VK_MEDIA_STOP = 0xB2, VK_MEDIA_PLAY_PAUSE = 0xB3, VK_MULTIPLY = 0x6A, VK_ADD = 0x6B, VK_SUBTRACT = 0x6D,
  VK_DECIMAL = 0x6E, VK_DIVIDE = 0x6F, VK_OEM_1 = 0xBA, VK_OEM_PLUS = 0xBB, VK_OEM_COMMA = 0xBC, VK_OEM_MINUS = 0xBD,
  VK_OEM_PERIOD = 0xBE, VK_OEM_2 = 0xBF, VK_OEM_3 = 0xC0, VK_OEM_4 = 0xDB, VK_OEM_5 = 0xDC, VK_OEM_6 = 0xDD,
  VK_OEM_7 = 0xDE, VK_OEM_102 = 0xE2,
};

// settings.ini, with the same layout as on Windows (see ini_posix.cpp).
UINT GetPrivateProfileIntW(const wchar_t* section, const wchar_t* key, int fallback, const wchar_t* file);
DWORD GetPrivateProfileStringW(const wchar_t* section, const wchar_t* key, const wchar_t* fallback,
                               wchar_t* out, DWORD size, const wchar_t* file);
bool WritePrivateProfileStringW(const wchar_t* section, const wchar_t* key, const wchar_t* value,
                                const wchar_t* file);

#endif
