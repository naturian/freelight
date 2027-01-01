// SPDX-License-Identifier: MIT
#include "breathwin.h"

#include <objidl.h>
#include <shellscalingapi.h>
#include <windowsx.h>

#include <algorithm>

#include "talk.h"

namespace Gdiplus {
using std::max;
using std::min;
}
#include <gdiplus.h>

namespace {
constexpr wchar_t kClass[] = L"FreelightBreath";
constexpr int kW = 460, kH = 540, kClose = 48;  // in dots at 96 dpi
constexpr double kDoneMs = 4000;
}  // namespace

void DrawBreath(Gdiplus::Graphics& g, int w, int h, double ms, bool still) {
  using namespace Gdiplus;
  const float k = float(w) / kW, cx = w / 2.f, cy = 290 * k, most = 150 * k;
  const bool done = ms >= Breath::kAll;
  const Breath b = Breath::At(ms);
  g.SetSmoothingMode(SmoothingModeAntiAlias);
  g.SetTextRenderingHint(TextRenderingHintAntiAlias);
  g.Clear(Color(255, 24, 24, 28));

  FontFamily semi(L"Segoe UI Semibold"), plain(L"Segoe UI");
  const FontFamily* bold = semi.GetLastStatus() == Ok ? &semi : FontFamily::GenericSansSerif();
  const FontFamily* thin = plain.GetLastStatus() == Ok ? &plain : FontFamily::GenericSansSerif();
  StringFormat f;
  f.SetAlignment(StringAlignmentCenter);
  f.SetLineAlignment(StringAlignmentCenter);
  const auto text = [&](const wchar_t* t, const FontFamily* fam, float size, float y, Color c) {
    Font font(fam, size * k, FontStyleRegular, UnitPixel);
    SolidBrush br(c);
    g.DrawString(t, -1, &font, RectF(20 * k, y - 30 * k, w - 40 * k, 60 * k), &f, &br);
  };
  const auto disc = [&](float r, Color c) {
    SolidBrush br(c);
    g.FillEllipse(&br, cx - r, cy - r, 2 * r, 2 * r);
  };
  const Color white(255, 255, 255, 255), soft(255, 176, 180, 190), dark(255, 16, 32, 48);

  text(Tr(L"Take a breath", L"Durchatmen"), bold, 24, 52 * k, white);
  text(Tr(L"Breathe in, a little more on top, then out slowly.", L"Einatmen, noch etwas mehr, dann lang ausatmen."),
       thin, 14, 86 * k, soft);

  // The outer rings show how far the first and the second breath go.
  const float low = 0.5f, size = still ? (b.Filling() ? 1.f : 0.f) : b.size;
  disc(most, Color(255, 205, 228, 255));
  disc(most * (low + (0.95f - low) * Breath::kFirst), Color(255, 150, 198, 255));
  disc(most * (low + (0.95f - low) * size), Color(255, 64, 156, 255));

  wchar_t count[8];
  swprintf(count, 8, L"%d", std::max(1, int((Breath::kLead - ms + 999) / 1000)));
  if (done) {
    text(Tr(L"Well done", L"Geschafft"), bold, 20, cy, dark);
  } else if (b.phase == Breath::Ready) {
    text(count, bold, 44, cy, dark);
    text(Tr(L"Hold the remote in your hand.", L"Nimm den Spotlight in die Hand."), thin, 14, 500 * k, soft);
  } else {
    text(b.phase == Breath::In     ? Tr(L"Breathe in", L"Einatmen")
         : b.phase == Breath::More ? Tr(L"A little more", L"Noch etwas")
                                   : Tr(L"Breathe out", L"Ausatmen"),
         bold, 20, cy, dark);
  }
  if (b.phase != Breath::Ready)
    for (int i = 0; i < Breath::kRounds; ++i) {
      const float r = 5 * k, x = cx + (i - (Breath::kRounds - 1) / 2.f) * 22 * k;
      SolidBrush br(done || i <= b.round ? Color(255, 64, 156, 255) : Color(255, 84, 88, 98));
      g.FillEllipse(&br, x - r, 480 * k - r, 2 * r, 2 * r);
    }

  Pen cross(soft, 1.6f * k);
  const float x = w - kClose * k / 2, y = kClose * k / 2, a = 6 * k;
  g.DrawLine(&cross, x - a, y - a, x + a, y + a);
  g.DrawLine(&cross, x - a, y + a, x + a, y - a);
}

LRESULT CALLBACK BreathWindow::Proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
  auto* self = reinterpret_cast<BreathWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
  const auto onClose = [&](int x, int y) {
    RECT r;
    GetClientRect(h, &r);
    const int c = MulDiv(kClose, r.right, kW);
    return x >= r.right - c && y < c;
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
      if (self->over_ < 0 && self->stop) self->stop();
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
          DrawBreath(g, r.right, r.bottom, self->ms_, self->still_);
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
  const double now = time ? time() : -1;
  if (now >= 0) {
    if (over_ >= 0) over_ = -1;  // started again
    ms_ = now;
  } else if (over_ < 0) {
    if (ms_ < Breath::kAll - 300) return Close();  // stopped before the end
    over_ = NowMs();
    ms_ = Breath::kAll;
  } else if (NowMs() - over_ > kDoneMs) {
    return Close();
  }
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
  const int h = std::min(MulDiv(kH, int(dx), 96), int(a.bottom - a.top)), w = MulDiv(h, kW, kH);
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
  ms_ = 0;
  over_ = -1;
  ticks_ = 0;
  SetTimer(hwnd_, 1, 33, nullptr);
  ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
}

void BreathWindow::Close() {
  if (hwnd_) DestroyWindow(hwnd_);
  hwnd_ = nullptr;
}
