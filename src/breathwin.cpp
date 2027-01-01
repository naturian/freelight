// SPDX-License-Identifier: MIT
#include "breathwin.h"

#include <objidl.h>
#include <shellscalingapi.h>
#include <windowsx.h>

#include <algorithm>

namespace Gdiplus {
using std::max;
using std::min;
}
#include <gdiplus.h>

namespace {
constexpr wchar_t kClass[] = L"FreelightBreath";

Gdiplus::Color Rgb(uint32_t c) { return Gdiplus::Color(255, BYTE(c >> 16), BYTE(c >> 8), BYTE(c)); }
}  // namespace

void DrawBreath(Gdiplus::Graphics& g, int w, int h, double ms, bool still) {
  using namespace Gdiplus;
  using namespace breath;
  const float k = float(w) / kW;
  const Look p = At(ms, still);
  g.SetSmoothingMode(SmoothingModeAntiAlias);
  g.SetTextRenderingHint(TextRenderingHintAntiAlias);
  g.Clear(Rgb(kBack));

  FontFamily semi(L"Segoe UI Semibold"), plain(L"Segoe UI");
  const FontFamily* bold = semi.GetLastStatus() == Ok ? &semi : FontFamily::GenericSansSerif();
  const FontFamily* thin = plain.GetLastStatus() == Ok ? &plain : FontFamily::GenericSansSerif();
  StringFormat f;
  f.SetAlignment(StringAlignmentCenter);
  f.SetLineAlignment(StringAlignmentCenter);
  const auto text = [&](const wchar_t* t, const FontFamily* fam, double size, double y, uint32_t c) {
    Font font(fam, float(size) * k, FontStyleRegular, UnitPixel);
    SolidBrush br(Rgb(c));
    g.DrawString(t, -1, &font, RectF(20 * k, (float(y) - 30) * k, w - 40 * k, 60 * k), &f, &br);
  };
  const auto disc = [&](double x, double y, double r, uint32_t c) {
    SolidBrush br(Rgb(c));
    g.FillEllipse(&br, float(x - r) * k, float(y - r) * k, float(2 * r) * k, float(2 * r) * k);
  };
  text(Title(), bold, kTitle, kTitleY, kWhite);
  text(Line(), thin, kSmall, kLineY, kSoft);
  disc(kMidX, kMidY, kOuter, kRing);
  disc(kMidX, kMidY, p.middle, kMiddle);
  disc(kMidX, kMidY, p.fill, kFill);
  text(p.word.c_str(), bold, p.count ? kCount : kWord, kMidY, kDark);
  if (!p.lit) text(Hint(), thin, kSmall, kHintY, kSoft);
  for (int i = 0; p.lit && i < Breath::kRounds; ++i) disc(DotX(i), kDotsY, kDotR, i < p.lit ? kFill : kRest);

  Pen cross(Rgb(kSoft), 1.6f * k);
  const float x = (kW - kClose / 2.f) * k, y = kClose / 2.f * k, a = 6 * k;
  g.DrawLine(&cross, x - a, y - a, x + a, y + a);
  g.DrawLine(&cross, x - a, y + a, x + a, y - a);
}

LRESULT CALLBACK BreathWindow::Proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
  auto* self = reinterpret_cast<BreathWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
  const auto onClose = [&](int x, int y) {
    RECT r;
    GetClientRect(h, &r);
    const double k = std::max(1L, r.right) / double(breath::kW);
    return breath::OnCross(x / k, y / k);
  };
  switch (msg) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return 1;
    case WM_NCHITTEST: {  // can be dragged, except by the cross
      POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
      ScreenToClient(h, &p);
      return onClose(p.x, p.y) ? HTCLIENT : HTCAPTION;
    }
    case WM_NCLBUTTONDBLCLK:
    case WM_NCRBUTTONUP: return 0;  // no maximizing, no window menu
    case WM_LBUTTONUP:
      if (onClose(GET_X_LPARAM(l), GET_Y_LPARAM(l))) PostMessageW(h, WM_CLOSE, 0, 0);
      return 0;
    case WM_CLOSE:
      if (!self) break;
      if (!self->run_.Over() && self->stop) self->stop();
      self->Close();
      return 0;
    case WM_TIMER:
      if (self) self->Tick();
      return 0;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(h, &ps);
      RECT r;
      GetClientRect(h, &r);
      if (self && r.right > 0) {
        Gdiplus::Bitmap page(r.right, r.bottom, PixelFormat32bppPARGB);
        {
          Gdiplus::Graphics g(&page);
          DrawBreath(g, r.right, r.bottom, self->run_.Ms(), self->still_);
        }
        Gdiplus::Graphics(dc).DrawImage(&page, 0, 0, r.right, r.bottom);
      }
      EndPaint(h, &ps);
      return 0;
    }
  }
  return DefWindowProcW(h, msg, w, l);
}

void BreathWindow::Tick() {
  if (++ticks_ % 15 == 0 && mayShow && !mayShow()) return Close();
  if (!run_.Tick(time ? time() : -1, NowMs())) return Close();
  InvalidateRect(hwnd_, nullptr, FALSE);
}

void BreathWindow::Open() {
  if (hwnd_) return;
  static const ATOM cls = [] {
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = Proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    return RegisterClassExW(&wc);
  }();
  (void)cls;
  POINT at{};
  GetCursorPos(&at);
  const HMONITOR mon = MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST);
  UINT dx = 96, dy = 96;
  GetDpiForMonitor(mon, MDT_EFFECTIVE_DPI, &dx, &dy);
  MONITORINFO mi{sizeof mi};
  if (!GetMonitorInfoW(mon, &mi)) return;
  const RECT& a = mi.rcWork;
  const int h = std::min(MulDiv(breath::kH, int(dx), 96), int(a.bottom - a.top)), w = MulDiv(h, breath::kW, breath::kH);
  hwnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClass,
                          Tr(L"Breathing exercise", L"Durchatmen"), WS_POPUP, (a.left + a.right - w) / 2,
                          (a.top + a.bottom - h) / 2, w, h, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
  if (!hwnd_) return;
  SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
  const DWORD round = 2;  // rounded corners, Windows 11
  DwmSetWindowAttribute(hwnd_, 33, &round, sizeof round);
  BOOL moves = TRUE;
  SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &moves, 0);
  still_ = !moves;
  run_.Begin();
  ticks_ = 0;
  SetTimer(hwnd_, 1, 33, nullptr);
  ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
}

void BreathWindow::Close() {
  if (hwnd_) DestroyWindow(hwnd_);
  hwnd_ = nullptr;
}
