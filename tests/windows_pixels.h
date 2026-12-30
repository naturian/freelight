// SPDX-License-Identifier: MIT
// What the Windows version draws, for the tests of the other systems.
#pragma once
#include <cstdint>
#include <vector>

// Alpha from the middle to the right, from where it stops being 0. Written by the Windows code of
// version 1.2.0 (raster.cpp and overlay.cpp before look.h) with the default look.
struct Profile {
  bool rect;
  double scale;
  int from;
  std::vector<int> a;
};
static const Profile kWindows[] = {
    {false, 1, 166, {2,   5,   10,  15,  22,  30,  39,  49,  59,  70,  80,  91,  102,
                     112, 123, 133, 143, 152, 160, 167, 172, 177, 180, 183, 183, 183}},
    {false, 2, 331, {1,   2,   4,   5,   7,   10,  13,  16,  20,  23,  27,  31,  35,  40,  45,  50,  55,
                     60,  65,  70,  75,  80,  85,  91,  97,  102, 107, 112, 117, 122, 127, 132, 137, 142,
                     147, 151, 155, 159, 162, 166, 169, 172, 175, 177, 178, 180, 181, 182, 183, 183, 183}},
    {true, 1, 265, {4, 12, 22, 35, 50, 65, 82, 100, 117, 132, 147, 160, 170, 178, 182, 183, 183}},
    {true, 2, 528, {1,   2,   5,   9,   13,  18,  24,  30,  36,  43,  51,  58,  66,  75,  82,  91,  100,
                    107, 116, 124, 131, 139, 146, 152, 158, 164, 169, 173, 177, 180, 181, 183, 183, 183}},
};

// From the middle to the right, and the place on a 1280 x 800 screen with the pointer at (700, 420).
// Written by raster.cpp and overlay.cpp of version 1.2.0 with the default look.
struct WindowsDot {
  bool pen;
  int scale, side, left, top;
  std::vector<uint32_t> px;
};
static const WindowsDot kDots[] = {
    {false, 1, 94, 653, 333,
     {0xFFFFC1C1, 0xFFFFC1C1, 0xFFFFC1C1, 0xFFFFC1C1, 0xFFFFC1C1, 0xFBFB5959, 0xFAFA2D2D, 0xFAFA2D2D,
      0xF9F92D2D, 0xF9F92D2D, 0xF9F92D2D, 0xF9F92D2D, 0xF9F92D2D, 0xF7F72D2D, 0x5F5F1111, 0x5B5B1010,
      0x58581010, 0x54540F0F, 0x50500F0F, 0x4D4D0E0E, 0x49490D0D, 0x46460D0D, 0x42420C0C, 0x3F3F0B0B,
      0x3C3C0B0B, 0x39390A0A, 0x36360A0A, 0x33330909, 0x30300909, 0x2D2D0808, 0x2A2A0808, 0x27270707,
      0x24240707, 0x21210606, 0x1E1E0505, 0x1C1C0505, 0x19190404, 0x16160404, 0x13130303, 0x10100303,
      0x0D0D0202, 0x0A0A0202, 0x07070101, 0x04040101, 0x01010000, 0x00000000, 0x00000000}},
    {false, 2, 184, 1308, 668,
     {0xFFFFC1C1, 0xFFFFC1C1, 0xFFFFC1C1, 0xFFFFC1C1, 0xFFFFC1C1, 0xFFFFC1C1, 0xFFFFC1C1, 0xFFFFC1C1,
      0xFFFFC1C1, 0xFFFFC1C1, 0xFDFD8A8A, 0xFAFA2D2D, 0xFAFA2D2D, 0xFAFA2D2D, 0xFAFA2D2D, 0xFAFA2D2D,
      0xFAFA2D2D, 0xF9F92D2D, 0xF9F92D2D, 0xF9F92D2D, 0xF9F92D2D, 0xF9F92D2D, 0xF9F92D2D, 0xF9F92D2D,
      0xF9F92D2D, 0xF9F92D2D, 0xF9F92D2D, 0xF8F82D2D, 0x60601111, 0x5E5E1111, 0x5C5C1111, 0x5B5B1010,
      0x59591010, 0x57571010, 0x55550F0F, 0x53530F0F, 0x51510F0F, 0x50500E0E, 0x4E4E0E0E, 0x4C4C0E0E,
      0x4A4A0D0D, 0x48480D0D, 0x46460D0D, 0x45450C0C, 0x43430C0C, 0x41410C0C, 0x40400C0C, 0x3E3E0B0B,
      0x3D3D0B0B, 0x3B3B0B0B, 0x3A3A0A0A, 0x38380A0A, 0x37370A0A, 0x35350A0A, 0x34340909, 0x32320909,
      0x31310909, 0x30300909, 0x2E2E0808, 0x2D2D0808, 0x2B2B0808, 0x2A2A0808, 0x28280707, 0x27270707,
      0x25250707, 0x24240606, 0x22220606, 0x21210606, 0x1F1F0606, 0x1E1E0505, 0x1C1C0505, 0x1B1B0505,
      0x19190505, 0x18180404, 0x16160404, 0x15150404, 0x13130303, 0x12120303, 0x10100303, 0x0F0F0303,
      0x0D0D0202, 0x0C0C0202, 0x0B0B0202, 0x09090202, 0x08080101, 0x06060101, 0x05050101, 0x03030101,
      0x02020000, 0x00000000, 0x00000000, 0x00000000}},
    {true, 1, 17, 692, 372,
     {0xFEFE4237, 0xFEFE4237, 0xFEFE4237, 0xFEFE4237, 0xF4F49691, 0xEBEBEBEB, 0x46464646, 0x00000000,
      0x00000000}},
    {true, 2, 23, 1389, 749,
     {0xFEFE4237, 0xFEFE4237, 0xFEFE4237, 0xFEFE4237, 0xFEFE4237, 0xFEFE4237, 0xFEFE4237, 0xF4F49691,
      0xEBEBEBEB, 0x46464646, 0x00000000, 0x00000000}},
};

// Below and above the lens, where its picture ends: rim and shadow.
struct WindowsLens {
  int scale, side, left, top;
  std::vector<int> below, above;
};
static const WindowsLens kLenses[] = {
    {1, 382, 509, 189,
     {255, 255, 255, 86, 86, 86, 80, 70, 60, 51, 43, 36, 29, 23, 18, 13, 9, 6, 3, 1, 0},
     {255, 255, 255, 53, 45, 38, 31, 25, 19, 14, 10, 7, 4, 2, 0, 0, 0, 0, 0, 0, 0}},
    {2, 758, 1021, 381,
     {255, 255, 255, 255, 255, 86, 86, 86, 86, 86, 86, 82, 77, 72, 67, 62, 58, 54, 49, 45, 41, 38, 34, 31, 28,
      25, 22, 19, 17, 14, 12, 10, 8, 7, 5, 4, 3, 2, 1},
     {255, 255, 255, 255, 255, 56, 51, 47, 43, 40, 36, 32, 29, 26, 23, 20, 18, 15, 13, 11, 9, 8, 6, 5, 3, 2,
      1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
};
