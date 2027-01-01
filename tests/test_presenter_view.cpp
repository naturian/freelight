// SPDX-License-Identifier: MIT
// The effects once more on the slide in the presenter view, on the real screen: two windows of this test have the names and the look
// of PowerPoint's. With one screen they are beside each other. Needs a desktop, and the pointer for some seconds.
#include "../src/overlay.h"
#include "../src/live_lens.h"
#include "../src/raster.h"
#include "../src/settings.h"
#include <functional>

static int g_bad = 0;
#define CHECK(x) \
  do { \
    if (!(x)) printf("FAIL line %d: %s\n", __LINE__, #x), ++g_bad; \
  } while (0)

static void Box(HDC dc, const RECT& in, int x, int y, int w, int h, COLORREF c) {  // in thousandths
  const int W = in.right - in.left, H = in.bottom - in.top;
  const RECT r{in.left + W * x / 1000, in.top + H * y / 1000, in.left + W * (x + w) / 1000, in.top + H * (y + h) / 1000};
  HBRUSH b = CreateSolidBrush(c);
  FillRect(dc, &r, b);
  DeleteObject(b);
}

static void Slide(HDC dc, const RECT& r) {
  Box(dc, r, 0, 0, 1000, 1000, RGB(240, 240, 240));
  Box(dc, r, 60, 80, 600, 100, RGB(30, 30, 90));
  for (int i = 0; i < 5; ++i) Box(dc, r, 80, 280 + 120 * i, 250 + (i * 97) % 200, 40, RGB(70, 70, 70));
  Box(dc, r, 620, 300, 300, 500, RGB(60, 150, 90));
  Box(dc, r, 700, 420, 120, 200, RGB(230, 180, 40));
}

static RECT g_slide{20, 90, 420, 315};  // in the presenter view

static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m != WM_PAINT) return DefWindowProcW(h, m, w, l);
  PAINTSTRUCT ps;
  HDC dc = BeginPaint(h, &ps);
  RECT r;
  GetClientRect(h, &r);
  wchar_t name[32] = {};
  GetClassNameW(h, name, 32);
  if (wcscmp(name, L"PodiumParent")) {
    Slide(dc, r);
  } else {
    Box(dc, r, 0, 0, 1000, 1000, RGB(26, 26, 26));
    Slide(dc, g_slide);
  }
  EndPaint(h, &ps);
  return 0;
}

static void Run(int ms) {
  const double end = NowMs() + ms;
  MSG m;
  while (NowMs() < end) {
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
    Sleep(5);
  }
}

// After an effect has ended. Wine takes about two seconds to hide a window.
static bool Wine() { return GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr; }
static void Gone() { Run(Wine() ? 3000 : 700); }

static COLORREF At(POINT p) {
  Image i;
  CaptureScreen(i, RECT{p.x, p.y, p.x + 1, p.y + 1});
  const uint32_t c = i.Valid() ? i.px[0] : 0;
  return RGB((c >> 16) & 255, (c >> 8) & 255, c & 255);
}

static bool Near(COLORREF a, COLORREF b) {
  const bool same = std::abs(GetRValue(a) - GetRValue(b)) < 24 && std::abs(GetGValue(a) - GetGValue(b)) < 24 && std::abs(GetBValue(a) - GetBValue(b)) < 24;
  if (!same) printf("      %06lx is not %06lx\n", a, b);
  return same;
}

// A slow computer needs longer for its fades.
static bool Turns(const std::function<POINT()>& where, COLORREF to) {
  const double begin = NowMs();
  for (;;) {
    const COLORREF c = At(where());
    if (std::abs(GetRValue(c) - GetRValue(to)) < 24 && std::abs(GetGValue(c) - GetGValue(to)) < 24 && std::abs(GetBValue(c) - GetBValue(to)) < 24) {
      if (NowMs() - begin > 1000) printf("      that took %.0f ms\n", NowMs() - begin);
      return true;
    }
    if (NowMs() - begin > 5000) return Near(c, to);
    Run(30);
  }
}

static HWND Window(const wchar_t* name, int x, int y, int w, int h) {
  WNDCLASSW wc{};
  wc.lpfnWndProc = Proc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = name;
  RegisterClassW(&wc);
  HWND win = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, name, L"", WS_POPUP, x, y, w, h, nullptr, nullptr, wc.hInstance, nullptr);
  ShowWindow(win, SW_SHOWNOACTIVATE);
  return win;
}

int main() {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  if (getenv("CI")) LogInit();  // how fast the frames were
  const int W = GetSystemMetrics(SM_CXSCREEN);
  const bool two = GetSystemMetrics(SM_CMONITORS) > 1;
  RECT at{0, 0, 480, 270};
  if (two) {  // the one that is not the main one
    static RECT other{};
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR, HDC, LPRECT r, LPARAM) -> BOOL { if (r->left || r->top) other = *r; return TRUE; }, 0);
    at = other;
  }
  printf("%d screens, the show is at %ld,%ld %ldx%ld\n", two ? 2 : 1, at.left, at.top, at.right - at.left, at.bottom - at.top);
  HWND show = Window(L"screenClass", at.left, at.top, at.right - at.left, at.bottom - at.top);
  HWND view = Window(L"PodiumParent", W - 500, 0, 480, 500);
  POINT before;
  GetCursorPos(&before);
  // From thousandths of the slide to the desktop.
  const auto inShow = [&](int x, int y) { return POINT{at.left + (at.right - at.left) * x / 1000, at.top + (at.bottom - at.top) * y / 1000}; };
  const auto inView = [&](int x, int y) {
    RECT r;
    GetWindowRect(view, &r);
    return POINT{r.left + g_slide.left + 400 * x / 1000, r.top + g_slide.top + 225 * y / 1000};
  };
  const auto to = [&](POINT p) { SetCursorPos(p.x, p.y); };
  Run(300);
  if (!Near(At(inShow(500, 230)), RGB(240, 240, 240)) || !Near(At(inView(500, 230)), RGB(240, 240, 240))) return printf("skipped: nothing of this can be seen here\n"), 0;

  Settings s;
  s.laserColor = 0xFF0000, s.laserSize = 30;
  s.penColor = 0x0000FF, s.penWidth = 24;
  s.spotRadius = 80, s.softness = 0, s.dimPercent = 80;
  s.steady = 0;
  s.zoomTenths = 20, s.lensRadius = 80;
  Overlay o;
  o.Start();
  o.SetParams(OverlayParams::From(s));
  Run(5000);
  RECT slide{}, part{};
  CHECK(o.View().At(slide, part));
  const POINT corner = inView(0, 0);
  printf("found at %ld,%ld %ldx%ld\n", slide.left - corner.x, slide.top - corner.y, slide.right - slide.left, slide.bottom - slide.top);
  CHECK(std::abs(slide.left - corner.x) <= 3 && std::abs(slide.top - corner.y) <= 3 && std::abs(slide.right - slide.left - 400) <= 4);
  CHECK(part.left == at.left && part.right == at.right && part.top == at.top && part.bottom == at.bottom);

  // Out of the presenter view, to the same place.
  POINT p = inView(500, 500);
  CHECK(two ? o.View().IntoShow(p) && std::abs(p.x - inShow(500, 500).x) < 16 && std::abs(p.y - inShow(500, 500).y) < 16 : true);

  // The laser dot.
  to(inShow(500, 230));
  o.SetEffect(Effect::Laser);
  Run(500);
  CHECK(GetRValue(At(inView(500, 230))) > 200 && GetBValue(At(inView(500, 230))) < 225);
  CHECK(Near(At(inView(950, 230)), RGB(240, 240, 240)));
  to(inShow(950, 230));  // it goes along
  Run(200);
  CHECK(!Near(At(inView(950, 230)), RGB(240, 240, 240)) && Near(At(inView(500, 230)), RGB(240, 240, 240)));
  o.SetEffect(Effect::None);
  Gone();
  CHECK(Near(At(inView(950, 230)), RGB(240, 240, 240)));

  // Everything around the spotlight gets dark. With one screen that is dark already, and here once more.
  to(inShow(500, 230));
  o.SetEffect(Effect::Spotlight);
  Run(900);
  CHECK(Near(At(inView(500, 230)), two ? RGB(240, 240, 240) : RGB(48, 48, 48)));
  CHECK(GetGValue(At(inView(950, 900))) < (two ? 60 : 24));
  if (two) CHECK(Near(At(POINT{corner.x + 200, corner.y - 30}), RGB(26, 26, 26)));
  CHECK(Near(At(inShow(950, 900)), RGB(48, 48, 48)));
  o.SetEffect(Effect::None);
  Gone();
  CHECK(Near(At(inView(950, 900)), RGB(240, 240, 240)));

  // As a flat rectangle it reaches further to the side, and less far down.
  s.spotForm = int(Form::Angular);
  o.SetParams(OverlayParams::From(s));
  o.SetEffect(Effect::Spotlight);
  Run(700);
  {
    const POINT m = inShow(500, 230);
    const int r = OutlineFor(0, 0, int(80 * GetDpiForSystem() / 96.f + 0.5f), 1).halfW;
    CHECK(Near(At({m.x + r * 5 / 4, m.y}), RGB(240, 240, 240)) && Near(At({m.x, m.y + r * 7 / 8}), RGB(48, 48, 48)));
  }
  o.SetEffect(Effect::None);
  s.spotForm = int(Form::Round);
  o.SetParams(OverlayParams::From(s));
  Gone();

  // An area that is drawn from one corner to the other: in the copy, too, and it stays when the pointer goes.
  to(inShow(200, 200));
  Run(50);
  o.SetArea(Area::Drag);
  o.SetEffect(Effect::Squarelight);
  Run(400);
  to(inShow(560, 420));
  Run(500);
  o.SetArea(Area::Stay);
  to(inShow(950, 900));
  Run(900);
  for (const POINT in : {POINT{240, 240}, POINT{520, 240}, POINT{520, 390}}) CHECK(Near(At(inShow(in.x, in.y)), RGB(240, 240, 240)));
  CHECK(Near(At(inShow(160, 240)), RGB(48, 48, 48)) && Near(At(inShow(620, 240)), RGB(48, 48, 48)) && Near(At(inShow(240, 200 - 10)), RGB(48, 48, 48)));
  CHECK(Near(At(inView(500, 230)), two ? RGB(240, 240, 240) : RGB(48, 48, 48)) && GetGValue(At(inView(950, 230))) < (two ? 60 : 24));
  o.SetEffect(Effect::None);
  Gone();
  CHECK(Near(At(inView(950, 230)), RGB(240, 240, 240)) && Near(At(inShow(160, 240)), RGB(240, 240, 240)));

  // The magnifier: from the middle of the yellow box one sees no green that is just outside it.
  to(inShow(760, 520));
  Run(50);
  const POINT edge = inView(832, 520);
  CHECK(Near(At(edge), RGB(60, 150, 90)));
  o.SetEffect(Effect::Magnifier);
  CHECK(Turns([&] { return edge; }, RGB(230, 180, 40)));
  SetWindowPos(view, nullptr, W - 500, 40, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);  // it goes along
  CHECK(Turns([&] { return inView(832, 520); }, RGB(230, 180, 40)));
  SetWindowPos(view, nullptr, W - 500, 0, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  CHECK(Turns([&] { return edge; }, RGB(230, 180, 40)));
  o.SetEffect(Effect::None);
  CHECK(Turns([&] { return edge; }, RGB(60, 150, 90)));
  Gone();

  {  // ... and live, where Windows can do that
    LiveLens can;
    if (!Wine() && can.Start()) {
      can.Stop();
      s.liveLens = true;
      o.SetParams(OverlayParams::From(s));
      Run(600);
      o.SetEffect(Effect::Magnifier);
      CHECK(Turns([&] { return edge; }, RGB(230, 180, 40)));
      CHECK(Turns([&] { return inShow(832, 520); }, RGB(230, 180, 40)));
      o.SetEffect(Effect::None);
      CHECK(Turns([&] { return edge; }, RGB(60, 150, 90)));
      Gone();
    } else {
      printf("no live magnifier here\n");
    }
  }

  // Ink stays, moves with the window, and goes.
  to(inShow(200, 230));
  Run(50);
  o.SetEffect(Effect::Draw);
  for (int x = 200; x <= 500; x += 10) to(inShow(x, 230)), Run(15);
  o.SetEffect(Effect::None);
  Gone();
  CHECK(Near(At(inShow(350, 230)), RGB(0, 0, 255)));
  CHECK(Near(At(inView(350, 230)), RGB(0, 0, 255)));
  const POINT old = inView(350, 230);
  SetWindowPos(view, nullptr, W - 500, 40, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  Run(1700);
  CHECK(Near(At(inView(350, 230)), RGB(0, 0, 255)) && !Near(At(old), RGB(0, 0, 255)));
  // Not on what lies over the presenter view.
  HWND cover = Window(L"FreelightTestCover", W - 500, 40, 480, 500);
  SetWindowPos(cover, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
  Run(1700);
  CHECK(!Near(At(inView(350, 230)), RGB(0, 0, 255)));
  DestroyWindow(cover);
  Run(1700);
  CHECK(Near(At(inView(350, 230)), RGB(0, 0, 255)));
  o.ClearInk();
  Gone();
  CHECK(Near(At(inView(350, 230)), RGB(240, 240, 240)));

  // The show gets smaller, as with a lower resolution: what was known of it is void.
  SetWindowPos(show, nullptr, 0, 0, 440, 248, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
  InvalidateRect(show, nullptr, TRUE);
  CHECK(!o.View().At(slide, part));
  Run(4000);
  CHECK(o.View().At(slide, part) && part.right - part.left == 440 && std::abs(slide.right - slide.left - 400) <= 4);

  // The presenter view closes.
  DestroyWindow(view);
  CHECK(!o.View().At(slide, part));
  o.Stop();
  SetCursorPos(before.x, before.y);
  DestroyWindow(show);
  printf(g_bad ? "%d failed\n" : "all good\n", g_bad);
  return g_bad != 0;
}
