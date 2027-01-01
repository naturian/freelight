// SPDX-License-Identifier: MIT
// The magnifier with the live picture, on the real screen: a window of this test changes its colours below the lens, and what the
// screen then shows is read back, as a program that shares the screen would see it. Needs a desktop, and the pointer for some seconds.
#include "../src/overlay.h"
#include "../src/live_lens.h"
#include "../src/settings.h"

static int g_bad = 0;
#define CHECK(x) \
  do { \
    if (!(x)) printf("FAIL line %d: %s\n", __LINE__, #x), ++g_bad; \
  } while (0)

static COLORREF g_left = RGB(200, 40, 40), g_right = RGB(40, 40, 200);

static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_PAINT) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT r;
    GetClientRect(h, &r);
    RECT a = r, b = r;
    a.right = b.left = r.right / 2;
    HBRUSH x = CreateSolidBrush(g_left), y = CreateSolidBrush(g_right);
    FillRect(dc, &a, x), FillRect(dc, &b, y);
    DeleteObject(x), DeleteObject(y);
    EndPaint(h, &ps);
    return 0;
  }
  return DefWindowProcW(h, m, w, l);
}

static void Run(int ms) {
  const double end = NowMs() + ms;
  MSG m;
  while (NowMs() < end) {
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
    Sleep(5);
  }
}

static COLORREF At(int x, int y) {
  HDC s = GetDC(nullptr), d = CreateCompatibleDC(s);
  HBITMAP b = CreateCompatibleBitmap(s, 1, 1);
  HGDIOBJ old = SelectObject(d, b);
  BitBlt(d, 0, 0, 1, 1, s, x, y, SRCCOPY | CAPTUREBLT);
  const COLORREF c = GetPixel(d, 0, 0);
  SelectObject(d, old);
  DeleteObject(b), DeleteDC(d), ReleaseDC(nullptr, s);
  return c;
}

// How many of these pixels are white, all of the same moment.
static int White(int x, int y, int w) {
  HDC s = GetDC(nullptr), d = CreateCompatibleDC(s);
  HBITMAP b = CreateCompatibleBitmap(s, w, 1);
  HGDIOBJ old = SelectObject(d, b);
  BitBlt(d, 0, 0, w, 1, s, x, y, SRCCOPY | CAPTUREBLT);
  int n = 0;
  for (int i = 0; i < w; ++i) n += GetGValue(GetPixel(d, i, 0)) > 200;
  SelectObject(d, old);
  DeleteObject(b), DeleteDC(d), ReleaseDC(nullptr, s);
  return n;
}

static bool Near(COLORREF a, COLORREF b) {
  const bool same = std::abs(GetRValue(a) - GetRValue(b)) < 24 && std::abs(GetGValue(a) - GetGValue(b)) < 24 && std::abs(GetBValue(a) - GetBValue(b)) < 24;
  if (!same) printf("      %06lx is not %06lx\n", a, b);
  return same;
}

int main() {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  {
    LiveLens l;
    if (!l.Start()) return printf("skipped: no live magnifier here\n"), 0;
  }
  WNDCLASSW wc{};
  wc.lpfnWndProc = Proc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"FreelightLiveTest";
  RegisterClassW(&wc);
  const int cx = GetSystemMetrics(SM_CXSCREEN) / 2, cy = GetSystemMetrics(SM_CYSCREEN) / 2;
  HWND w = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"", WS_POPUP, cx - 300, cy - 250, 600, 500, nullptr,
                           nullptr, wc.hInstance, nullptr);
  ShowWindow(w, SW_SHOWNOACTIVATE);
  POINT before;
  GetCursorPos(&before);
  SetCursorPos(cx, cy);
  Run(300);
  if (!Near(At(cx - 200, cy), g_left)) return printf("skipped: nothing of this can be seen here\n"), 0;

  Settings s;
  s.liveLens = true;
  s.lensRadius = 150;
  s.zoomTenths = 20;
  Overlay o;
  o.Start();
  o.SetParams(OverlayParams::From(s));
  o.SetEffect(Effect::Magnifier);
  Run(700);
  CHECK(Near(At(cx - 60, cy), RGB(200, 40, 40)) && Near(At(cx + 60, cy), RGB(40, 40, 200)));
  // What moves shows at once: nobody tells the overlay.
  int late = 0;
  for (int i = 0; i < 10; ++i) {
    g_left = i % 2 ? RGB(200, 40, 40) : RGB(40, 180, 60);
    InvalidateRect(w, nullptr, FALSE);
    Run(120);
    if (!Near(At(cx - 60, cy), g_left)) ++late;
  }
  printf("live: %d of 10 changes were late\n", late);
  CHECK(late <= 1);
  // Enlarged: 40 beside the middle shows what is 20 beside it. The border is at 30 now.
  SetWindowPos(w, nullptr, cx - 270, cy - 250, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  Run(300);
  CHECK(Near(At(cx + 45, cy), g_left) && Near(At(cx + 75, cy), g_right));
  // The ring is there, and the lens is not in its own picture: all of it is as smooth as the window.
  const float scale = float(GetDpiForSystem()) / 96.f;
  int white = 0;
  for (int i = 0; i < 5; ++i) {  // somebody may move the mouse
    SetCursorPos(cx, cy);
    Run(150);
    white = White(cx, cy, int(170 * scale));
    POINT p;
    if (GetCursorPos(&p) && p.x == cx && p.y == cy) break;
  }
  printf("the ring is %d pixels wide\n", white);
  CHECK(white >= 1 && white <= int(8 * scale));
  // As a flat rectangle it is wider and lower than the round one.
  s.lensForm = int(Form::Angular);
  o.SetParams(OverlayParams::From(s));
  Run(400);
  CHECK(Near(At(cx - int(190 * scale), cy), g_left) && White(cx, cy, int(240 * scale)) >= 1 && White(cx + int(100 * scale), cy, int(100 * scale)) == 0);
  CHECK(Near(At(cx, cy - int(107 * scale)), RGB(255, 255, 255)));
  s.lensForm = int(Form::Round);
  // Switched off, it is a still picture.
  s.liveLens = false;
  o.SetParams(OverlayParams::From(s));
  Run(400);
  const COLORREF was = g_left;
  g_left = RGB(220, 200, 30);
  InvalidateRect(w, nullptr, FALSE);
  Run(300);
  CHECK(Near(At(cx - 60, cy), was));
  o.SetEffect(Effect::None);
  Run(500);
  CHECK(Near(At(cx - 60, cy), g_left));  // gone
  s.liveLens = true;
  o.SetParams(OverlayParams::From(s));
  Run(400);  // it starts ahead of time, after a still picture
  o.SetEffect(Effect::Magnifier);  // and once more
  Run(600);
  g_left = RGB(40, 180, 60);
  InvalidateRect(w, nullptr, FALSE);
  Run(150);
  CHECK(Near(At(cx - 60, cy), g_left));
  o.SetEffect(Effect::None);
  Run(400);
  o.Stop();
  SetCursorPos(before.x, before.y);
  DestroyWindow(w);
  printf(g_bad ? "%d failed\n" : "all good\n", g_bad);
  return g_bad != 0;
}
