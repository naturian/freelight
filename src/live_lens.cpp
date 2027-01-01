// SPDX-License-Identifier: MIT
#include "live_lens.h"

#include <cmath>

namespace {
// From magnification.h, which not every compiler brings along. The library is only loaded when it is needed.
constexpr wchar_t kMagnifier[] = L"Magnifier";  // WC_MAGNIFIER
constexpr DWORD kExclude = 0;                   // MW_FILTERMODE_EXCLUDE
struct Transform {
  float v[3][3];
};
using InitializeFn = BOOL(WINAPI*)();
using SetSourceFn = BOOL(WINAPI*)(HWND, RECT);
using SetTransformFn = BOOL(WINAPI*)(HWND, Transform*);
using SetFilterFn = BOOL(WINAPI*)(HWND, DWORD, int, HWND*);
using SetSmoothFn = BOOL(WINAPI*)(HWND, BOOL);

InitializeFn g_initialize, g_uninitialize;
SetSourceFn g_setSource;
SetTransformFn g_setTransform;
SetFilterFn g_setFilter;
SetSmoothFn g_setSmooth;  // not documented, may be missing
int g_running = 0;         // lenses: the last one ends it

template <class F>
bool Get(HMODULE dll, const char* name, F& f) {
  f = reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(dll, name)));
  return f != nullptr;
}

LRESULT CALLBACK HostProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
  if (msg == WM_NCHITTEST) return HTTRANSPARENT;
  if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
  if (msg == WM_DPICHANGED) return 0;  // sized in physical pixels
  if (msg == WM_ERASEBKGND) return 1;
  return DefWindowProcW(h, msg, w, l);
}
}  // namespace

bool LiveLens::Start() {
  if (mag_) return true;
  if (failed_) return false;
  failed_ = true;  // until all of it has worked
  const auto no = [this](const char* what) {
    Log("magnifier: not live, %s (%lu)", what, GetLastError());
    Stop();
    return false;
  };
  dll_ = LoadLibraryExW(L"Magnification.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!dll_ || !Get(dll_, "MagInitialize", g_initialize) || !Get(dll_, "MagUninitialize", g_uninitialize) ||
      !Get(dll_, "MagSetWindowSource", g_setSource) || !Get(dll_, "MagSetWindowTransform", g_setTransform) ||
      !Get(dll_, "MagSetWindowFilterList", g_setFilter))
    return no("Windows has no magnifier");
  Get(dll_, "MagSetLensUseBitmapSmoothing", g_setSmooth);
  if (!g_running && !g_initialize()) return no("the magnifier does not start");
  ++g_running;
  ready_ = true;
  const HINSTANCE inst = GetModuleHandleW(nullptr);
  static bool registered = false;
  if (!registered) {
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = HostProc;
    wc.hInstance = inst;
    wc.lpszClassName = L"FreelightLens";
    registered = RegisterClassExW(&wc) != 0;
  }
  host_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"FreelightLens",
                          L"", WS_POPUP | WS_CLIPCHILDREN, 0, 0, 1, 1, nullptr, nullptr, inst, nullptr);
  if (!host_) return no("no window");
  SetLayeredWindowAttributes(host_, 0, 0, LWA_ALPHA);
  mag_ = CreateWindowExW(0, kMagnifier, L"", WS_CHILD | WS_VISIBLE, 0, 0, 1, 1, host_, nullptr, inst, nullptr);
  if (!mag_) return no("no magnifier window");
  if (g_setSmooth) g_setSmooth(mag_, TRUE);
  failed_ = false;
  Log("magnifier: live%s", g_setSmooth ? "" : ", not smoothed");
  return true;
}

void LiveLens::Stop() {
  if (host_) DestroyWindow(host_);  // and what is in it
  host_ = mag_ = nullptr;
  if (ready_ && !--g_running) g_uninitialize();
  if (dll_) FreeLibrary(dll_);
  dll_ = nullptr;
  ready_ = visible_ = false;
  glass_ = Outline(), zoom_ = 0, alpha_ = -1;
  out_.clear();
}

void LiveLens::LeaveOut(const std::vector<HWND>& windows) {
  if (!mag_ || windows == out_) return;
  std::vector<HWND> all = windows;
  if (!g_setFilter(mag_, kExclude, int(all.size()), all.data())) Log("magnifier: cannot leave out our windows (%lu)", GetLastError());
  out_ = windows;
}

bool LiveLens::Show(POINT centre, const Outline& glass, float zoom, BYTE alpha) {
  if (!mag_) return false;
  zoom = std::max(zoom, 1.f);
  const int w = 2 * glass.halfW, h = 2 * glass.halfH;
  const bool other = glass.halfW != glass_.halfW || glass.halfH != glass_.halfH || glass.corner != glass_.corner;
  if (other || zoom != zoom_) {
    Transform t{};
    t.v[0][0] = t.v[1][1] = zoom;
    t.v[2][2] = 1.f;
    if (!g_setTransform(mag_, &t)) {
      Log("magnifier: cannot enlarge (%lu)", GetLastError());
      failed_ = true;
      Stop();
      return false;
    }
    if (other) {
      SetWindowPos(mag_, nullptr, 0, 0, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
      const bool round = glass.corner >= glass.halfW && glass.corner >= glass.halfH;
      SetWindowRgn(host_, round ? CreateEllipticRgn(0, 0, w + 1, h + 1) : CreateRoundRectRgn(0, 0, w + 1, h + 1, 2 * glass.corner, 2 * glass.corner),
                   FALSE);  // it belongs to the window now
    }
    glass_ = glass, zoom_ = zoom;
  }
  // The point below the pointer stays where it is, everything around it moves outwards.
  const auto part = [zoom](int whole) { return int(std::ceil(float(whole) / zoom)); };
  const LONG left = centre.x - int(std::lround(float(glass.halfW) / zoom)), top = centre.y - int(std::lround(float(glass.halfH) / zoom));
  const RECT from{left, top, left + part(w), top + part(h)};
  if (!g_setSource(mag_, from)) {
    Log("magnifier: no picture (%lu)", GetLastError());
    failed_ = true;
    Stop();
    return false;
  }
  if (alpha != alpha_) SetLayeredWindowAttributes(host_, 0, alpha, LWA_ALPHA), alpha_ = alpha;
  SetWindowPos(host_, visible_ ? nullptr : HWND_TOPMOST, centre.x - glass.halfW, centre.y - glass.halfH, w, h,
               SWP_NOACTIVATE | SWP_NOOWNERZORDER | (visible_ ? SWP_NOZORDER : SWP_SHOWWINDOW));
  visible_ = true;
  RedrawWindow(mag_, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);  // it only looks again when it is told to
  return true;
}

void LiveLens::Hide() {
  if (!visible_) return;
  ShowWindow(host_, SW_HIDE);
  visible_ = false;
}
