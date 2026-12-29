// SPDX-License-Identifier: MIT
#include "timerwin.h"

#include <objidl.h>
#include <shellscalingapi.h>

#include <algorithm>
#include <memory>

namespace Gdiplus {
using std::max;
using std::min;
}
#include <gdiplus.h>

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

namespace {
constexpr wchar_t kClass[] = L"FreelightTimer";
constexpr int kW = 168, kH = 64;  // at 100 % scaling
}  // namespace

void DrawTimer(Gdiplus::Graphics& g, int w, int h, const std::wstring& text, TimerWindow::Look look) {
  using namespace Gdiplus;
  g.SetSmoothingMode(SmoothingModeAntiAlias);
  g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
  // White on dark red, black on amber, white on near black: all readable from a step away.
  const Color back = look == TimerWindow::Over ? Color(240, 176, 24, 24)
                     : look == TimerWindow::Soon ? Color(240, 255, 190, 60) : Color(235, 28, 28, 32);
  const Color fore = look == TimerWindow::Soon ? Color(255, 24, 24, 24) : Color(255, 255, 255, 255);
  const REAL d = REAL(h) * 0.5f, W = REAL(w) - 1, H = REAL(h) - 1;
  GraphicsPath p;
  p.AddArc(REAL(0), REAL(0), d, d, 180.f, 90.f);
  p.AddArc(W - d, REAL(0), d, d, 270.f, 90.f);
  p.AddArc(W - d, H - d, d, d, 0.f, 90.f);
  p.AddArc(REAL(0), H - d, d, d, 90.f, 90.f);
  p.CloseFigure();
  SolidBrush b(back);
  g.FillPath(&b, &p);
  FontFamily semi(L"Segoe UI Semibold");
  const bool have = semi.GetLastStatus() == Ok;
  const FontFamily* fam = have ? &semi : FontFamily::GenericSansSerif();
  StringFormat f;
  f.SetAlignment(StringAlignmentCenter);
  f.SetLineAlignment(StringAlignmentCenter);
  f.SetFormatFlags(StringFormatFlagsNoWrap);
  // Long texts ("+1:02:15") get a smaller font instead of being cut off.
  REAL size = REAL(h) * 0.56f;
  for (;; size *= 0.9f) {
    Font font(fam, size, have ? FontStyleRegular : FontStyleBold, UnitPixel);
    RectF box;
    g.MeasureString(text.c_str(), -1, &font, PointF(0, 0), &box);
    if (box.Width > W * 0.94f && size > 8) continue;
    SolidBrush t(fore);
    g.DrawString(text.c_str(), -1, &font, RectF(0, 0, W, H), &f, &t);
    break;
  }
}

LRESULT CALLBACK TimerWindow::Proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
  auto* self = reinterpret_cast<TimerWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
  switch (msg) {
    case WM_NCHITTEST: return HTCAPTION;  // can be dragged anywhere
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_NCLBUTTONDBLCLK:
    case WM_NCRBUTTONUP:
    case WM_SYSKEYDOWN: return 0;  // no maximizing, no window menu
    case WM_ENTERSIZEMOVE:
      if (self) self->moving_ = true;
      return 0;
    case WM_MOVING: {  // not onto the audience's screen
      if (!self) break;
      RECT& r = *reinterpret_cast<RECT*>(l);
      const RECT& a = self->area_;
      const LONG dx = r.left < a.left ? a.left - r.left : r.right > a.right ? a.right - r.right : 0;
      const LONG dy = r.top < a.top ? a.top - r.top : r.bottom > a.bottom ? a.bottom - r.bottom : 0;
      OffsetRect(&r, dx, dy);
      return TRUE;
    }
    case WM_EXITSIZEMOVE:
      if (self) self->moving_ = false;
      if (self && self->mon_ && self->dpi_) {
        RECT r;
        MONITORINFO mi{sizeof mi};
        GetWindowRect(h, &r);
        if (MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST) == self->mon_ && GetMonitorInfoW(self->mon_, &mi)) {
          self->offX_ = MulDiv(std::max(0L, mi.rcWork.right - r.right), 96, self->dpi_);
          self->offY_ = MulDiv(std::max(0L, mi.rcWork.bottom - r.bottom), 96, self->dpi_);
        }
        self->text_.clear();  // back onto its screen with the next update
      }
      return 0;
  }
  return DefWindowProcW(h, msg, w, l);
}

void TimerWindow::Show(HMONITOR mon, const std::wstring& text, Look look) {
  UINT dx = 96, dy = 96;
  GetDpiForMonitor(mon, MDT_EFFECTIVE_DPI, &dx, &dy);
  MONITORINFO mi{sizeof mi};
  if (!GetMonitorInfoW(mon, &mi)) return Hide();
  const bool same = hwnd_ && mon == mon_ && int(dx) == dpi_ && EqualRect(&area_, &mi.rcWork);
  if (same && text == text_ && look == look_) return;
  if (!same && moving_) return Hide();  // its screen has changed under it
  if (!hwnd_) {
    static const ATOM cls = [] {
      WNDCLASSEXW wc{sizeof wc};
      wc.lpfnWndProc = Proc;
      wc.hInstance = GetModuleHandleW(nullptr);
      wc.hCursor = LoadCursorW(nullptr, IDC_SIZEALL);
      wc.lpszClassName = kClass;
      return RegisterClassExW(&wc);
    }();
    (void)cls;
    hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClass,
                            L"Freelight", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr),
                            nullptr);
    if (!hwnd_) return;
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    // Not in a shared screen or a recording either: it is for the presenter only.
    SetWindowDisplayAffinity(hwnd_, WDA_EXCLUDEFROMCAPTURE);
  }
  mon_ = mon;
  text_ = text;
  look_ = look;
  dpi_ = int(dx);
  area_ = mi.rcWork;
  const int w = MulDiv(kW, dpi_, 96), h = MulDiv(kH, dpi_, 96);
  const RECT& a = mi.rcWork;
  POINT at{std::max(a.left, a.right - w - LONG(MulDiv(offX_, dpi_, 96))),
           std::max(a.top, a.bottom - h - LONG(MulDiv(offY_, dpi_, 96)))};
  BITMAPINFO bi{};
  bi.bmiHeader.biSize = sizeof bi.bmiHeader;
  bi.bmiHeader.biWidth = w;
  bi.bmiHeader.biHeight = -h;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  void* px = nullptr;
  HDC dc = CreateCompatibleDC(nullptr);
  HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &px, nullptr, 0);
  if (bmp) {
    memset(px, 0, size_t(w) * h * 4);
    {
      Gdiplus::Bitmap view(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(px));
      Gdiplus::Graphics g(&view);
      DrawTimer(g, w, h, text, look);
    }
    HGDIOBJ old = SelectObject(dc, bmp);
    SIZE size{w, h};
    POINT zero{0, 0};
    BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(hwnd_, nullptr, moving_ ? nullptr : &at, &size, dc, &zero, 0, &bf, ULW_ALPHA);
    SelectObject(dc, old);
    DeleteObject(bmp);
  }
  DeleteDC(dc);
  SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void TimerWindow::Hide() {
  if (hwnd_) DestroyWindow(hwnd_);
  hwnd_ = nullptr;
  mon_ = nullptr;
  moving_ = false;
  text_.clear();
}
