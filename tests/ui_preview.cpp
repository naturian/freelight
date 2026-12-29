// SPDX-License-Identifier: MIT
// Prints the settings window to PNG files without a remote and without touching settings.
//   ui_preview.exe <folder>
#include <cstdio>
#include <memory>

namespace Gdiplus {
using std::max;
using std::min;
}
#include "../src/ui.h"
#include "../src/timerwin.h"
#include <gdiplus.h>

void UiPreviewKey(int k);
void UiPreviewCapture(int gesture);
HWND UiPreviewSetup(int pane, Effect fx, int dpi, bool focus, bool dark);

struct FakeHost : UiHost {
  Settings s;
  LPARAM now = 0, seen = 0;
  bool connected = true, paused = false;
  int only = -1;  // the one remote that is connected, -1 = both
  Settings& Prefs() override { return s; }
  int tried = 0, changes = 0;
  void PrefsChanged() override {
    ++changes;
    RefreshSettingsWindow();  // like the real app
  }
  std::wstring StatusLine() override {
    return connected ? Tr(L"Spotlight 2 · USB receiver · battery 85%", L"Spotlight 2 · USB-Empfänger · Akku 85 %")
                     : Tr(L"Looking for your Spotlight 2… press a button on it",
                          L"Suche deinen Spotlight 2 … drück eine Taste daran");
  }
  int StatusLevel() override { return connected ? 1 : 0; }
  void TryEffect(Effect e) override { tried = int(e); }
  void Preview(Effect) override {}
  void OpenDiagnostics() override {}
  bool HasActionButton(Model m) override { return connected && m == SPOTLIGHT_2; }
  bool HasPointerSpeed() override { return connected; }
  bool HasPressure(Model m) override { return connected && m == SPOTLIGHT_2; }
  LPARAM RemoteButtons(Model) override { return now; }
  LPARAM RemoteSeen(Model) override { return seen; }
  bool RemoteConnected(Model m) override { return connected && (only < 0 || only == m); }
  bool timer = false;
  double breath = -1;
  int resets = 0;
  std::wstring TimerLine() override { return timer ? Tr(L"12:34 left", L"Noch 12:34") : Tr(L"Not running", L"Läuft gerade nicht"); }
  bool TimerRunning() override { return timer; }
  void ToggleTimer() override {
    timer = !timer;
    RefreshSettingsWindow();
  }
  double BreathMs() override { return breath; }
  void ToggleBreath() override {
    breath = breath < 0 ? 5000 : -1;
    RefreshSettingsWindow();
  }
  void ResetSettings(HWND) override { ++resets; }
  bool Autostart() override { return true; }
  void SetAutostartPref(bool) override {}
};

static int g_failures = 0;
#define CHECK(c)                                              \
  do {                                                        \
    const bool ok = (c);                                      \
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", #c);           \
    if (!ok) ++g_failures;                                    \
  } while (0)

// Drives the window with the messages a mouse and a keyboard send (100% scaling, DIP = pixels).
static void TestInput(FakeHost& host) {
  BYTE none[256] = {};  // whatever somebody is typing elsewhere meanwhile
  g_german = 1;
  HWND h = UiPreviewSetup(0, Effect::Spotlight, 96, false, false);
  auto press = [&](int x, int y) { SendMessageW(h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y)); };
  auto release = [&](int x, int y) { SendMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(x, y)); };
  auto click = [&](int x, int y) { press(x, y); release(x, y); };
  auto key = [&](WPARAM k) {
    SetKeyboardState(none);
    SendMessageW(h, WM_KEYDOWN, k, 0);
  };
  Settings& s = host.s;
  s = Settings();
  printf("mouse\n");
  click(350, 380);
  CHECK(s.keys[0].second == Effect::Squarelight && s.keys[0].light == Effect::Spotlight);
  click(680, 260);
  CHECK(s.keys[0].light == Effect::None);
  click(430, 455);
  CHECK(s.pressure == 0);
  press(350, 380);
  release(700, 20);  // let go somewhere else: nothing happens
  CHECK(s.keys[0].second == Effect::Squarelight);
  click(202, 94);
  CHECK(s.pane == 1);
  click(100, 170);
  press(322, 300);  // first slider, far left ... far right
  SendMessageW(h, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(300, 300));
  CHECK(s.spotRadius == 80);
  SendMessageW(h, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(750, 300));
  release(750, 300);
  CHECK(s.spotRadius == 500);
  click(100, 501);
  CHECK(host.tried == int(Effect::Spotlight));
  click(290, 501);
  CHECK(s.spotRadius == Settings().spotRadius);
  click(439, 94);
  CHECK(s.pane == 3);
  click(690, 190);
  CHECK(s.timerOn);
  click(690, 380);
  CHECK(host.timer);
  click(690, 585);
  CHECK(host.breath >= 0);
  click(690, 585);
  CHECK(host.breath < 0);
  click(321, 94);
  CHECK(s.pane == 2);
  click(690, 240);
  CHECK(!s.recenter);
  click(558, 94);
  CHECK(s.pane == 4);
  click(680, 561);
  CHECK(host.resets == 1);
  printf("Spotlight 1\n");
  UiPreviewSetup(0, Effect::Spotlight, 96, false, false);
  s = Settings();
  click(67, 144);
  CHECK(s.model == SPOTLIGHT_1);
  click(350, 380);
  CHECK(s.keys[0].second == Effect::Laser);  // no hard press here: nothing changed
  CHECK(s.keys[1].act[G_TAP2] == KeyAction::HoldMagnifier && s.keys[0].act[G_TAP2] == KeyAction::Default);
  click(350, 260);
  CHECK(s.keys[1].light == Effect::Squarelight && s.keys[0].light == Effect::Spotlight);
  click(110, 292);  // back, in the drawing
  for (int i = 0; i < 5; ++i) key(VK_TAB);  // show focus, which button, press, double-press, hold
  key(VK_RIGHT);
  CHECK(s.keys[1].act[G_BACK_HOLD] == KeyAction::LastSlide);
  CHECK(s.keys[0].act[G_BACK_HOLD] == KeyAction::FirstSlide);
  click(153, 144);
  CHECK(s.model == SPOTLIGHT_2);
  printf("own key\n");
  UiPreviewSetup(0, Effect::Spotlight, 96, false, false);
  s = Settings();
  UiPreviewCapture(G_NEXT_HOLD);
  key(VK_CONTROL);  // waits for the key itself
  CHECK(s.keys[0].act[G_NEXT_HOLD] == KeyAction::Default);
  key(VK_F9);
  CHECK(s.keys[0].act[G_NEXT_HOLD] == KeyAction::Custom && s.keys[0].chord[G_NEXT_HOLD] == VK_F9);
  UiPreviewCapture(G_NEXT_HOLD);
  key(VK_ESCAPE);  // given up: stays as it was, and the window stays open
  CHECK(IsWindow(h) && s.keys[0].chord[G_NEXT_HOLD] == VK_F9);
  UiPreviewCapture(G_NEXT_HOLD);
  SendMessageW(h, WM_KEYDOWN, VK_RETURN, 1 << 30);  // still held from choosing the menu entry
  SetKeyboardState(none);
  SendMessageW(h, WM_SYSKEYDOWN, VK_F4, 0);
  CHECK(s.keys[0].chord[G_NEXT_HOLD] == VK_F4);
  SendMessageW(h, WM_SYSKEYDOWN, VK_F4, 1 << 30);  // held on: must not close the window
  UiPreviewCapture(G_NEXT_HOLD);
  key(VK_ESCAPE);
  SendMessageW(h, WM_KEYDOWN, VK_ESCAPE, 1 << 30);
  CHECK(IsWindow(h));
  UiPreviewCapture(G_ACTION);
  host.only = SPOTLIGHT_1;  // the remote it was meant for has gone
  RefreshSettingsWindow();
  key(VK_F7);
  CHECK(s.keys[1].act[G_ACTION] == KeyAction::Default && s.keys[0].act[G_ACTION] == KeyAction::Default);
  host.only = -1;
  UiPreviewSetup(0, Effect::Spotlight, 96, false, false);
  UiPreviewCapture(G_BACK);
  click(202, 94);  // another page: no longer waiting
  key(VK_F8);
  CHECK(s.keys[0].act[G_BACK] == KeyAction::Default);
  s.keys[0].act[G_TAP] = KeyAction::MoveScroll;  // makes no sense for a short press
  s.keys[0].act[G_NEXT] = KeyAction::Custom;     // without a key
  s.alarmAt = 5000;
  s.Sanitize();
  CHECK(s.keys[0].act[G_TAP] == KeyAction::Default && s.keys[0].act[G_NEXT] == KeyAction::Default && s.alarmAt == -1);
  CHECK(ChordName(CHORD_CTRL | CHORD_SHIFT | VK_F5) == L"Strg + Umschalt + F5");
  printf("only one remote connected\n");
  UiPreviewSetup(0, Effect::Spotlight, 96, false, false);
  s = Settings();
  host.only = SPOTLIGHT_1;
  RefreshSettingsWindow();  // the Spotlight 2 was shown and has gone
  for (int i = 0; i < 40; ++i) SendMessageW(h, WM_TIMER, 1, 0);  // a switch was still moving
  click(350, 260);
  CHECK(s.keys[1].light == Effect::Squarelight);
  s = Settings();
  RefreshSettingsWindow();
  click(153, 144);  // no switch there any more
  CHECK(s.model == SPOTLIGHT_2);
  click(350, 260);
  CHECK(s.keys[1].light == Effect::Squarelight && s.keys[0].light == Effect::Spotlight);
  host.only = SPOTLIGHT_2;
  RefreshSettingsWindow();
  click(350, 260);
  CHECK(s.keys[0].light == Effect::Squarelight);
  host.only = -1;
  RefreshSettingsWindow();
  printf("keyboard\n");
  UiPreviewSetup(0, Effect::Spotlight, 96, false, false);
  s = Settings();
  key(VK_TAB);
  key(VK_TAB);  // which remote
  key(VK_TAB);  // which button
  key(VK_TAB);
  key(VK_RIGHT);
  CHECK(s.keys[0].light == Effect::Squarelight);
  key(VK_TAB);
  key(VK_LEFT);
  CHECK(s.keys[0].second == Effect::Magnifier);
  key(VK_TAB);
  key(VK_RIGHT);
  CHECK(s.pressure == 3);
  key(VK_TAB);
  key(VK_RIGHT);
  CHECK(s.keys[0].act[G_TAP] == KeyAction::Nothing);
  key(VK_TAB);
  key(VK_RIGHT);
  CHECK(s.keys[0].act[G_TAP2] == KeyAction::MouseClick);
  key(VK_TAB);  // past the end: back at the tabs
  key(VK_TAB);
  key(VK_TAB);
  key(VK_RIGHT);  // Back & Next
  key(VK_TAB);
  key(VK_RIGHT);
  CHECK(s.keys[0].act[G_BACK] == KeyAction::Nothing);
  click(140, 230);  // the action button in the drawing
  key(VK_TAB);
  key(VK_TAB);
  key(VK_TAB);
  key(VK_TAB);
  key(VK_RIGHT);
  CHECK(s.keys[0].act[G_ACTION2] == KeyAction::VolumeUp);
  key(VK_TAB);
  key(VK_RIGHT);
  key(VK_RIGHT);
  CHECK(s.pane == 2);
  key(VK_TAB);
  key(VK_RIGHT);
  CHECK(s.pointerSpeed == 5);
  key(VK_TAB);
  key(VK_SPACE);
  CHECK(!s.recenter);
  key(VK_TAB);
  key(VK_SPACE);
  CHECK(s.centerOnSlide);
  for (int p = 0; p < 6; ++p) {  // every pane: tab through everything, both languages
    UiPreviewSetup(p, Effect(1 + p % 5), 192, false, true);
    g_german = p & 1;
    for (int i = 0; i < 20; ++i) {
      key(VK_TAB);
      key(i & 1 ? VK_LEFT : VK_RIGHT);
    }
  }
  CHECK(IsWindow(h));
  key(VK_ESCAPE);
  CHECK(!IsWindow(h));
}

static void Save(HWND h, const std::wstring& file) {
  RECT rc;
  GetClientRect(h, &rc);
  HDC sdc = GetDC(nullptr), dc = CreateCompatibleDC(sdc);
  HBITMAP bmp = CreateCompatibleBitmap(sdc, rc.right, rc.bottom);
  HGDIOBJ old = SelectObject(dc, bmp);
  SendMessageW(h, WM_PRINTCLIENT, WPARAM(dc), PRF_CLIENT);
  SelectObject(dc, old);
  {
    Gdiplus::Bitmap b(bmp, nullptr);
    CLSID png;
    CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &png);
    b.Save(file.c_str(), &png, nullptr);
  }
  DeleteObject(bmp);
  DeleteDC(dc);
  ReleaseDC(nullptr, sdc);
}

// The clock on the presenter's screen, in its three looks and with a long text.
static void SaveTimers(const std::wstring& file) {
  Gdiplus::Bitmap b(560, 480, PixelFormat32bppARGB);
  Gdiplus::Graphics g(&b);
  g.Clear(Gdiplus::Color(255, 90, 110, 130));
  const wchar_t* texts[] = {L"24:59", L"4:12", L"+1:08", L"+125:30", L"0:00"};
  for (int i = 0; i < 5; ++i) {
    g.ResetTransform();
    g.TranslateTransform(20.f + (i % 2) * 270.f, 30.f + (i / 2) * 150.f);
    DrawTimer(g, 252, 96, texts[i], i == 4 ? TimerWindow::Flash : TimerWindow::Look(i > 2 ? 2 : i));
  }
  CLSID png;
  CLSIDFromString(L"{557CF406-1A04-11D3-9A73-0000F81EF32E}", &png);
  b.Save(file.c_str(), &png, nullptr);
}

int wmain(int argc, wchar_t** argv) {
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  const std::wstring dir = argc > 1 ? argv[1] : L".";
  ULONG_PTR tok;
  Gdiplus::GdiplusStartupInput in;
  Gdiplus::GdiplusStartup(&tok, &in, nullptr);
  SaveTimers(dir + L"\\29-uhr.png");
  FakeHost host;
  host.s.keys[0].second = Effect::Magnifier;
  ShowSettingsWindow(GetModuleHandleW(nullptr), &host);
  auto shot = [&](const wchar_t* name, int pane, Effect fx, int dpi, bool dark, bool de, bool focus = false) {
    g_german = de;
    Save(UiPreviewSetup(pane, fx, dpi, focus, dark), dir + L"\\" + name + L".png");
  };
  shot(L"1-tasten-hell", 0, Effect::Spotlight, 144, false, true);
  host.now = BTN_SOFT;
  host.seen = BTN_SOFT;
  shot(L"2-tasten-leicht-dunkel", 0, Effect::Spotlight, 144, true, true);
  host.now = BTN_HARD;
  host.seen = BTN_SOFT | BTN_HARD;
  shot(L"3-tasten-fest-hell", 0, Effect::Spotlight, 144, false, true);
  host.now = 0;
  shot(L"4-effekt-spotlight-hell", 1, Effect::Spotlight, 144, false, true);
  shot(L"5-effekt-stift-dunkel", 1, Effect::Draw, 144, true, true);
  host.s.alarmAt = 890;
  shot(L"27-zeiger-hell", 2, Effect::Spotlight, 144, false, true);
  shot(L"28-zeiger-dunkel", 2, Effect::Spotlight, 144, true, true);
  shot(L"20-vortrag-hell", 3, Effect::Spotlight, 144, false, true);
  host.timer = true;
  host.breath = 6200;
  shot(L"21-vortrag-dunkel", 3, Effect::Spotlight, 144, true, true);
  host.timer = false;
  host.breath = -1;
  shot(L"6-allgemein-hell", 4, Effect::Spotlight, 144, false, true);
  shot(L"7-hilfe-dunkel", 5, Effect::Spotlight, 144, true, true);
  shot(L"8-fokus-100-prozent", 0, Effect::Spotlight, 96, false, true, true);
  UiPreviewKey(1);
  host.now = BTN_BACK;
  host.seen |= BTN_BACK | BTN_NEXT;
  host.s.keys[0].act[G_NEXT_HOLD] = KeyAction::BlackScreen;
  shot(L"11-zurueck-weiter-hell", 0, Effect::Spotlight, 144, false, true);
  host.now = 0;
  host.s.keys[0].act[G_BACK2] = KeyAction::FirstSlide;
  shot(L"12-zurueck-weiter-dunkel", 0, Effect::Spotlight, 144, true, true, true);
  UiPreviewKey(2);
  host.s.keys[0].act[G_ACTION2] = KeyAction::BlackScreen;
  shot(L"13-action-hell", 0, Effect::Spotlight, 144, false, true);
  shot(L"14-hilfe-voll", 5, Effect::Spotlight, 144, false, true);
  UiPreviewKey(0);
  host.s.model = SPOTLIGHT_1;
  host.now = BTN_SOFT;
  host.seen |= BTN_TAP;
  shot(L"15-spotlight1-hell", 0, Effect::Spotlight, 144, false, true);
  host.now = 0;
  shot(L"16-spotlight1-dunkel", 0, Effect::Spotlight, 144, true, true);
  UiPreviewKey(1);
  host.s.keys[1].act[G_BACK_HOLD] = KeyAction::MoveScroll;
  host.s.keys[1].act[G_NEXT_HOLD] = KeyAction::Custom;
  host.s.keys[1].chord[G_NEXT_HOLD] = CHORD_CTRL | CHORD_SHIFT | VK_F5;
  shot(L"17-spotlight1-tasten", 0, Effect::Spotlight, 144, false, true);
  shot(L"18-spotlight1-hilfe", 5, Effect::Spotlight, 144, false, true);
  shot(L"19-effekt-lupe", 1, Effect::Magnifier, 144, false, true);
  UiPreviewKey(0);
  host.s = Settings();
  shot(L"9-englisch", 0, Effect::Spotlight, 96, true, false);
  shot(L"docs-settings", 0, Effect::Spotlight, 144, false, false);
  shot(L"docs-settings.de", 0, Effect::Spotlight, 144, false, true);
  host.breath = 6200;
  shot(L"docs-talk", 3, Effect::Spotlight, 144, false, false);
  shot(L"docs-talk.de", 3, Effect::Spotlight, 144, false, true);
  host.breath = -1;
  host.only = SPOTLIGHT_1;
  shot(L"24-nur-spotlight1", 0, Effect::Spotlight, 144, false, true);
  shot(L"25-nur-spotlight1-effekte", 1, Effect::Magnifier, 144, false, true);
  host.only = SPOTLIGHT_2;
  shot(L"30-nur-spotlight2-allgemein", 4, Effect::Spotlight, 144, false, true);
  shot(L"26-nur-spotlight2", 0, Effect::Spotlight, 144, true, true);
  host.only = -1;
  host.connected = false;
  shot(L"10-getrennt", 0, Effect::Spotlight, 96, false, true);
  host.connected = true;
  TestInput(host);
  Gdiplus::GdiplusShutdown(tok);
  printf("\n%s (%d failures)\n", g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures ? 1 : 0;
}
